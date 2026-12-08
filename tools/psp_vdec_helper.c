/*
 * psp_vdec_helper.c - hardware video decoding for psp_video.
 *
 * Bionic program (Android NDK, run by the stock /system/bin/linker) that
 * drives the stock MediaTek decoder library libvcodecdrv.so, which talks to
 * the VDEC block through mt6592_vcodec.ko (/dev/Vcodec, /dev/M4U_device).
 * Protocol and shared memory layout: psp_vdec_proto.h.
 *
 * The decoder writes "YUV420 MTK block" pictures: Y in 16x32 tiles, then
 * (at width * ALIGN(height, 32)) interleaved CbCr in 16x16-byte tiles. They
 * are untiled here into planar I420. The decoder returns pictures in
 * display order (also MPEG-4 with B-frames), each tagged with the
 * u4Timestamp of the packet it came from.
 */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "psp_vdec_proto.h"

/* ---- the subset of the MediaTek VAL/VDEC driver interface used here ---- */
typedef struct {
	uint32_t eMemType, u4MemSize;
	void *pvMemVa, *pvMemPa;
	uint32_t eAlignment;
	void *pvAlignMemVa, *pvAlignMemPa;
	uint32_t eMemCodec;
	void *pvReserved;
	uint32_t u4ReservedSize;
} val_memory;                                  /* VAL_MEMORY_T, 40 bytes */

typedef struct { uint32_t va, pa, size; } val_addr;

typedef struct {
	val_addr base;
	uint32_t read, write, timestamp, sec_handle;
	uint32_t pad;                          /* VDEC_DRV_RINGBUF_T (28 bytes) */
} vdec_ring;

typedef struct {
	val_addr base, postproc;
	uint32_t buf_w, buf_h, disp_w, disp_h, disp_pitch, timestamp;
	uint32_t aspect_w, aspect_h, fb_type, pic_struct, status, ufo;
	uint32_t reserved[3], sec_handle, ree_va, share_handle;
} vdec_fb;                                     /* VDEC_DRV_FRAMEBUF_T, 96 bytes */

typedef struct {
	uint32_t width, height, pic_width, pic_height;
	int32_t aspect_w, aspect_h;
	uint32_t thumbnail;
} vdec_seq;                                    /* VDEC_DRV_SEQINFO_T */

#define MTK_FORMAT_H264        256
#define MTK_FORMAT_MPEG4       64
#define MTK_SET_FRAMESIZE      19
#define MTK_GET_DISP_FB        2
#define MTK_GET_FREE_FB        3
#define MTK_GET_PIXEL_FORMAT   15
#define MTK_PIXEL_BLOCK        2               /* YUV_420_PLANER_MTK */
#define MTK_MEM_HW_CACHEABLE   1
#define MTK_MEM_ALIGN_512      512
#define MTK_MEM_CODEC_VDEC     1
#define MTK_FB_REPEAT_LAST     1u
#define MTK_FB_NOT_DISPLAY     2u
#define MTK_FB_NOT_USED        4u

typedef int (*mem_fn)(val_memory *, uint32_t);
typedef int (*cache_fn)(val_memory *, uint32_t, uint32_t);
typedef int (*create_fn)(uint32_t *, int);
typedef int (*init_fn)(uint32_t, vdec_ring *, vdec_seq *);
typedef int (*decode_fn)(uint32_t, vdec_ring *, vdec_fb *);
typedef int (*param_fn)(uint32_t, int, void *, void *);
typedef int (*handle_fn)(uint32_t);

static mem_fn mem_alloc, mem_free;
static cache_fn cache_flush, cache_inval;
static create_fn drv_create;
static init_fn drv_init;
static decode_fn drv_decode;
static param_fn drv_get, drv_set;
static handle_fn drv_deinit, drv_release;

/* ---- decoder state ---- */
#define NFB 14
static uint8_t *shm;
static uint32_t handle;
static int codec, opened;
static val_memory bs_mem, fb_mem[NFB];
static vdec_fb fb[NFB];
static int fb_busy[NFB], nfb;
static uint32_t buf_w, buf_h, pic_w, pic_h, fb_bytes;
static vdec_ring ring;
static int fails;

static uint32_t au_seq;          /* packet number, carried in u4Timestamp */
static unsigned next_slot;
/* tokens already handed out: an empty decode at end of stream makes the
 * VDEC return old pictures again */
static uint8_t shown[1024];
static int flushing;
static int trace;

static int read_full(int fd, void *p, size_t n)
{
	uint8_t *b = p;
	while (n) {
		ssize_t r = read(fd, b, n);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) return -1;
		b += r; n -= r;
	}
	return 0;
}

static int write_full(int fd, const void *p, size_t n)
{
	const uint8_t *b = p;
	while (n) {
		ssize_t r = write(fd, b, n);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) return -1;
		b += r; n -= r;
	}
	return 0;
}

static int load_library(void)
{
	void *u = dlopen("libvcodec_utility.so", RTLD_NOW | RTLD_GLOBAL);
	void *d = dlopen("libvcodecdrv.so", RTLD_NOW | RTLD_GLOBAL);
	if (!u || !d) { fprintf(stderr, "psp_vdec: dlopen: %s\n", dlerror()); return -1; }
	mem_alloc = (mem_fn)dlsym(u, "eVideoMemAlloc");
	mem_free = (mem_fn)dlsym(u, "eVideoMemFree");
	cache_flush = (cache_fn)dlsym(u, "eVideoFlushCache");
	cache_inval = (cache_fn)dlsym(u, "eVideoInvalidateCache");
	drv_create = (create_fn)dlsym(d, "eVDecDrvCreate");
	drv_init = (init_fn)dlsym(d, "eVDecDrvInit");
	drv_decode = (decode_fn)dlsym(d, "eVDecDrvDecode");
	drv_get = (param_fn)dlsym(d, "eVDecDrvGetParam");
	drv_set = (param_fn)dlsym(d, "eVDecDrvSetParam");
	drv_deinit = (handle_fn)dlsym(d, "eVDecDrvDeInit");
	drv_release = (handle_fn)dlsym(d, "eVDecDrvRelease");
	if (!mem_alloc || !mem_free || !cache_flush || !cache_inval || !drv_create || !drv_init ||
	    !drv_decode || !drv_get || !drv_set || !drv_deinit || !drv_release) {
		fprintf(stderr, "psp_vdec: simboli mancanti in libvcodecdrv\n");
		return -1;
	}
	return 0;
}

static int alloc_mem(val_memory *m, uint32_t size)
{
	memset(m, 0, sizeof(*m));
	m->eMemType = MTK_MEM_HW_CACHEABLE;
	m->u4MemSize = size;
	m->eAlignment = MTK_MEM_ALIGN_512;
	m->eMemCodec = MTK_MEM_CODEC_VDEC;
	if (mem_alloc(m, sizeof(*m)) || !m->pvAlignMemVa) { m->pvMemVa = NULL; return -1; }
	return 0;
}

static void close_decoder(void)
{
	if (trace && (opened || handle)) fprintf(stderr, "vdec chiusura: deinit\n");
	if (opened) drv_deinit(handle);
	if (trace && handle) fprintf(stderr, "vdec chiusura: release\n");
	if (handle) drv_release(handle);
	opened = 0;
	handle = 0;
	if (trace && nfb) fprintf(stderr, "vdec chiusura: free %d buffer\n", nfb);
	for (int i = 0; i < nfb; i++) if (fb_mem[i].pvMemVa) mem_free(&fb_mem[i], sizeof(fb_mem[i]));
	if (trace && nfb) fprintf(stderr, "vdec chiusura: fatto\n");
	nfb = 0;
	fails = 0;
}

static void load_packet(uint32_t len)
{
	memcpy(bs_mem.pvAlignMemVa, shm + VDEC_SHM_IN_OFF, len);
	cache_flush(&bs_mem, sizeof(bs_mem), 1);
	ring.read = ring.base.va;
	ring.write = ring.base.va + len;
}

static int open_decoder(int which, uint32_t w, uint32_t h, uint32_t len, struct vdec_reply *rep)
{
	close_decoder();
	codec = which;
	if (drv_create(&handle, which == VDEC_CODEC_H264 ? MTK_FORMAT_H264 : MTK_FORMAT_MPEG4)) {
		handle = 0;
		return -1;
	}
	if (which == VDEC_CODEC_MPEG4) {
		uint32_t size = (h << 16) | w;
		drv_set(handle, MTK_SET_FRAMESIZE, &size, NULL);
	}
	memset(&ring, 0, sizeof(ring));
	ring.base.va = (uint32_t)(uintptr_t)bs_mem.pvAlignMemVa;
	ring.base.pa = (uint32_t)(uintptr_t)bs_mem.pvAlignMemPa;
	ring.base.size = bs_mem.u4MemSize;
	load_packet(len);
	vdec_seq seq;
	memset(&seq, 0, sizeof(seq));
	if (drv_init(handle, &ring, &seq)) return -1;
	opened = 1;
	int format = 0;
	drv_get(handle, MTK_GET_PIXEL_FORMAT, NULL, &format);
	buf_w = seq.width;
	buf_h = seq.height;
	pic_w = seq.pic_width ? seq.pic_width : buf_w;
	pic_h = seq.pic_height ? seq.pic_height : buf_h;
	if (format != MTK_PIXEL_BLOCK || !buf_w || !buf_h || buf_w % 16 || buf_w > VDEC_MAX_W ||
	    buf_h > VDEC_MAX_H || pic_w > buf_w || pic_h > buf_h) {
		fprintf(stderr, "psp_vdec: formato %d %ux%u non gestito\n", format, buf_w, buf_h);
		return -1;
	}
	fb_bytes = buf_w * ((buf_h + 31) & ~31u) * 3 / 2;
	for (nfb = 0; nfb < NFB; nfb++) {
		if (alloc_mem(&fb_mem[nfb], fb_bytes + 4096)) return -1;
		memset(&fb[nfb], 0, sizeof(fb[nfb]));
		fb[nfb].base.va = (uint32_t)(uintptr_t)fb_mem[nfb].pvAlignMemVa;
		fb[nfb].base.pa = (uint32_t)(uintptr_t)fb_mem[nfb].pvAlignMemPa;
		fb[nfb].base.size = fb_bytes;
		fb[nfb].buf_w = buf_w;
		fb[nfb].buf_h = buf_h;
		fb_busy[nfb] = 0;
	}
	rep->width = pic_w;
	rep->height = pic_h;
	rep->linesize = buf_w;
	fprintf(stderr, "psp_vdec: %s %ux%u (buffer %ux%u)\n",
		which == VDEC_CODEC_H264 ? "H.264" : "MPEG-4", pic_w, pic_h, buf_w, buf_h);
	return 0;
}

/* Tiled MTK picture -> I420 in a shared slot (Y pitch buf_w, C pitch buf_w/2). */
static void untile(const uint8_t *src, unsigned slot)
{
	uint8_t *y = shm + VDEC_SHM_SLOT_OFF + slot * VDEC_SLOT_MAX;
	uint8_t *u = y + buf_w * pic_h, *v = u + (buf_w / 2) * ((pic_h + 1) / 2);
	unsigned tiles = buf_w / 16;
	for (unsigned ty = 0; ty * 32 < pic_h; ty++)
		for (unsigned tx = 0; tx < tiles; tx++) {
			const uint8_t *t = src + (ty * tiles + tx) * 512;
			for (unsigned r = 0; r < 32 && ty * 32 + r < pic_h; r++)
				memcpy(y + (ty * 32 + r) * buf_w + tx * 16, t + r * 16, 16);
		}
	const uint8_t *c = src + buf_w * ((buf_h + 31) & ~31u);
	unsigned ch = (pic_h + 1) / 2, cp = buf_w / 2;
	for (unsigned ty = 0; ty * 16 < ch; ty++)
		for (unsigned tx = 0; tx < tiles; tx++) {
			const uint8_t *t = c + (ty * tiles + tx) * 256;
			for (unsigned r = 0; r < 16 && ty * 16 + r < ch; r++) {
				const uint8_t *s = t + r * 16;
				uint8_t *du = u + (ty * 16 + r) * cp + tx * 8, *dv = v + (ty * 16 + r) * cp + tx * 8;
				for (int i = 0; i < 8; i++) { du[i] = s[2 * i]; dv[i] = s[2 * i + 1]; }
			}
		}
}

static void emit(struct vdec_reply *rep, unsigned slot, uint32_t flags)
{
	if (rep->npics >= VDEC_MAX_PICS) return;
	rep->pic[rep->npics].slot = slot;
	rep->pic[rep->npics].flags = flags;
	rep->npics++;
}

/* One picture handed back by the decoder, already in display order. */
static void picture_out(struct vdec_reply *rep, const vdec_fb *d)
{
	if (trace) fprintf(stderr, "vdec out #%u stato %u\n", d->timestamp, d->status);
	if (shown[d->timestamp & 1023]) return;
	shown[d->timestamp & 1023] = 1;
	if (d->status & MTK_FB_REPEAT_LAST) { emit(rep, 0, VDEC_PIC_REPEAT); return; }
	for (int i = 0; i < nfb; i++)
		if (fb[i].base.va == d->base.va) cache_inval(&fb_mem[i], sizeof(fb_mem[i]), 1);
	unsigned slot = next_slot++ % VDEC_NSLOTS;
	untile((const uint8_t *)(uintptr_t)d->base.va, slot);
	emit(rep, slot, 0);
}

static void collect(struct vdec_reply *rep)
{
	/* a reply carries at most VDEC_NSLOTS pictures, so none overwrites
	 * another before the player shows it; the rest wait in the decoder */
	while (rep->npics < VDEC_NSLOTS && rep->npics < VDEC_MAX_PICS) {
		vdec_fb *d = NULL;
		drv_get(handle, MTK_GET_DISP_FB, NULL, &d);
		if (!d) break;
		if (!(d->status & (MTK_FB_NOT_DISPLAY | MTK_FB_NOT_USED))) picture_out(rep, d);
	}
	for (;;) {
		vdec_fb *d = NULL;
		drv_get(handle, MTK_GET_FREE_FB, NULL, &d);
		if (!d) break;
		for (int i = 0; i < nfb; i++) if (fb[i].base.va == d->base.va) fb_busy[i] = 0;
	}
}

/* MPEG-4: coding type of the first VOP in the packet (0 I, 1 P, 2 B, 3 S). */
static int vop_type(const uint8_t *p, uint32_t len)
{
	for (uint32_t i = 0; i + 4 < len; i++)
		if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && p[i + 3] == 0xb6) return p[i + 4] >> 6;
	return -1;
}

static int decode(uint32_t len, struct vdec_reply *rep)
{
	int slot = -1;
	for (int i = 0; i < nfb; i++) if (!fb_busy[i]) { slot = i; break; }
	if (slot < 0) { fprintf(stderr, "psp_vdec: nessun buffer libero\n"); return -1; }
	int type = codec == VDEC_CODEC_MPEG4 ? vop_type(shm + VDEC_SHM_IN_OFF, len) : 1;
	if (type < 0) return 0;                                 /* headers only */
	load_packet(len);
	au_seq++;
	shown[au_seq & 1023] = 0;
	ring.timestamp = au_seq;
	fb[slot].timestamp = au_seq;
	if (trace) fprintf(stderr, "vdec in  #%u tipo %d\n", au_seq, type);
	fb_busy[slot] = 1;
	fb[slot].status = 0;
	int r = drv_decode(handle, &ring, &fb[slot]);
	if (r == 2) return -1;                                  /* FATAL */
	fails = r ? fails + 1 : 0;
	if (fails >= 8) { fprintf(stderr, "psp_vdec: troppi errori di decodifica\n"); return -1; }
	collect(rep);
	return 0;
}

int main(int argc, char **argv)
{
	/* the MTK libraries printf(): keep fd 1 away from the protocol */
	dup2(2, 1);
	trace = getenv("PSP_VDEC_TRACE") != NULL;
	if (argc < 2) return 2;
	int fd = open(argv[1], O_RDWR);
	if (fd < 0) return 2;
	shm = mmap(NULL, VDEC_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (shm == MAP_FAILED) return 2;
	int lib_ok = load_library() == 0 && alloc_mem(&bs_mem, VDEC_SHM_IN_MAX) == 0;

	struct vdec_req req;
	while (read_full(3, &req, sizeof(req)) == 0) {
		struct vdec_reply rep;
		memset(&rep, 0, sizeof(rep));
		if (trace && req.cmd != VDEC_CMD_DECODE) fprintf(stderr, "vdec comando %u (%u byte)\n", req.cmd, req.len);
		/* exit without eVDecDrvDeInit, which can hang mid-stream: closing
		 * /dev/Vcodec and the M4U device frees the VDEC and the buffers */
		if (req.cmd == VDEC_CMD_QUIT) _exit(0);
		if (req.len > VDEC_SHM_IN_MAX) req.len = VDEC_SHM_IN_MAX;
		if (!lib_ok) {
			rep.status = -1;
		} else if (req.cmd == VDEC_CMD_INIT) {
			rep.status = open_decoder((int)req.arg0, req.arg1, req.arg2, req.len, &rep);
			if (rep.status == 0 && decode(req.len, &rep)) rep.status = -1;
		} else if (req.cmd == VDEC_CMD_DECODE) {
			rep.status = opened ? decode(req.len, &rep) : -1;
		} else if (req.cmd == VDEC_CMD_FLUSH) {
			if (opened) {
				ring.read = ring.write = ring.base.va;
				int slot = -1;
				for (int i = 0; i < nfb; i++) if (!fb_busy[i]) { slot = i; break; }
				/* first FLUSH: no bitstream, as the MTK OMX component does at
				 * end of stream, to release the pictures kept for reordering
				 * (H.264; MPEG-4 keeps its very last picture regardless) */
				if (slot >= 0) {
					fb_busy[slot] = 1;
					drv_decode(handle, flushing ? &ring : NULL, &fb[slot]);
					collect(&rep);
					flushing = 1;
				}
			}
		} else if (req.cmd == VDEC_CMD_RESET) {
			close_decoder();
		}
		rep.width = pic_w;
		rep.height = pic_h;
		rep.linesize = buf_w;
		if (trace && req.cmd != VDEC_CMD_DECODE) fprintf(stderr, "vdec risposta %d\n", rep.status);
		if (write_full(4, &rep, sizeof(rep))) break;
	}
	close_decoder();
	if (bs_mem.pvMemVa) mem_free(&bs_mem, sizeof(bs_mem));
	return 0;
}
