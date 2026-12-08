/*
 * psp_vdec_client.h - MT6592 hardware video decoder, client side.
 *
 * MPEG-4 Part 2 (DivX/Xvid) and H.264 (Annex B) up to 1920x1088 are decoded
 * by the VDEC block through psp_vdec_helper (Bionic, stock libvcodecdrv.so on
 * mt6592_vcodec.ko), a child process talking psp_vdec_proto.h. Pictures come
 * back in display order as I420 in memory shared with the helper.
 *
 * Plain C, also usable from C++, no FFmpeg: shared by the video player
 * (psp_vdec_hw.h), PPSSPP's PSMF/MPEG movies and the browser's GStreamer
 * element. Safe in multithreaded programs (only async-signal-safe calls
 * between fork and exec), several decoders may be open at once.
 * PSP_VIDEO_HW=0 disables it; PSP_VDEC_HELPER / PSP_VDEC_LIBPATH point to a
 * test helper and its libraries, PSP_VDEC_TRACE=1 makes the helper log.
 */
#ifndef PSP_VDEC_CLIENT_H
#define PSP_VDEC_CLIENT_H

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "psp_vdec_proto.h"

#define VDEC_HELPER "/system/bin/psp_vdec_helper"
#define VDEC_MODULE "/system/lib/modules/mt6592_vcodec.ko"
#define VDEC_LIBPATH "/system/lib/vdec:/system/lib"
#define VDEC_NO_TS INT64_MIN

typedef struct vdec_client {
	pid_t pid;
	int sock;                   /* requests and replies (helper fd 3 and 4) */
	int shm_fd;                 /* unlinked shared file (helper fd 5) */
	uint8_t *shm;
	int codec, need_init;
	uint32_t width, height;
	uint8_t *headers;           /* VOL / SPS+PPS to put in front of a keyframe after a seek */
	int headers_len;
	int64_t pending[32];        /* timestamps of packets not yet shown, any order */
	int npending;
	unsigned pics, repeats;     /* since the decoder (re)started */
	char helper[128], libs[192];
	int trace;
} vdec_client;

/* Whole send/receive; a helper silent for 3 s counts as dead (a stuck
 * decoder must never freeze the caller). */
static inline int vdec_io(int fd, void *p, size_t n, int out)
{
	uint8_t *b = (uint8_t *)p;
	while (n) {
		struct pollfd pfd;
		pfd.fd = fd;
		pfd.events = out ? POLLOUT : POLLIN;
		pfd.revents = 0;
		int ready = poll(&pfd, 1, 3000);
		if (ready < 0 && errno == EINTR) continue;
		if (ready <= 0) return -1;
		ssize_t r = out ? send(fd, b, n, MSG_NOSIGNAL) : recv(fd, b, n, 0);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) return -1;
		b += r;
		n -= (size_t)r;
	}
	return 0;
}

/* Stop the helper. It exits at once on QUIT (the MTK library can hang in
 * eVDecDrvDeInit mid-stream); the kernel driver releases the VDEC lock and
 * the buffers when its files close. */
static inline void vdec_client_stop(vdec_client *h)
{
	if (h->sock >= 0) {
		struct vdec_req q;
		memset(&q, 0, sizeof(q));
		q.cmd = VDEC_CMD_QUIT;
		vdec_io(h->sock, &q, sizeof(q), 1);
		close(h->sock);
		h->sock = -1;
	}
	if (h->pid > 0) {
		int status, i;
		for (i = 0; i < 30 && waitpid(h->pid, &status, WNOHANG) == 0; i++) usleep(10000);
		if (i == 30) { kill(h->pid, SIGKILL); waitpid(h->pid, &status, 0); }
	}
	h->pid = 0;
}

static inline int vdec_client_spawn(vdec_client *h)
{
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -1;
	char *argv[] = { h->helper, (char *)"/proc/self/fd/5", NULL };
	char *envp[] = { h->libs, h->trace ? (char *)"PSP_VDEC_TRACE=1" : NULL, NULL };
	h->pid = fork();
	if (h->pid == 0) {
		/* child: async-signal-safe calls only. Move the descriptors above
		 * 10 first: one of them may sit on 3, 4 or 5 already. */
		int sock = fcntl(sv[1], F_DUPFD, 10), shm = fcntl(h->shm_fd, F_DUPFD, 10);
		if (sock < 0 || shm < 0) _exit(127);
		dup2(sock, 3);
		dup2(sock, 4);
		dup2(shm, 5);
		for (int i = 6; i < 1024; i++) close(i);
		execve(h->helper, argv, envp);
		_exit(127);
	}
	close(sv[1]);
	h->sock = sv[0];
	if (h->pid < 0) { h->pid = 0; close(h->sock); h->sock = -1; return -1; }
	return 0;
}

static inline void vdec_client_close(vdec_client **hp)
{
	vdec_client *h = *hp;
	if (!h) return;
	vdec_client_stop(h);
	if (h->shm && h->shm != MAP_FAILED) munmap(h->shm, VDEC_SHM_SIZE);
	if (h->shm_fd >= 0) close(h->shm_fd);
	free(h->headers);
	free(h);
	*hp = NULL;
}

/* Insert mt6592_vcodec.ko if /dev/Vcodec is missing. */
static inline int vdec_client_module(void)
{
	if (access("/dev/Vcodec", F_OK) == 0) return 0;
	pid_t pid = fork();
	if (pid == 0) {
		execl("/bin/insmod", "insmod", VDEC_MODULE, (char *)NULL);
		_exit(127);
	}
	int status = 0;
	if (pid > 0) waitpid(pid, &status, 0);
	for (int i = 0; i < 50 && access("/dev/Vcodec", F_OK); i++) usleep(10000);
	return access("/dev/Vcodec", F_OK);
}

/* Is a hardware decoder there at all? (no process started) */
static inline int vdec_client_available(void)
{
	const char *env = getenv("PSP_VIDEO_HW");
	if (env && env[0] == '0') return 0;
	const char *helper = getenv("PSP_VDEC_HELPER") ? getenv("PSP_VDEC_HELPER") : VDEC_HELPER;
	return access(helper, X_OK) == 0 &&
	       (access("/dev/Vcodec", F_OK) == 0 || access(VDEC_MODULE, R_OK) == 0);
}

/* Start a decoder (codec VDEC_CODEC_*, size as far as known). NULL if the
 * hardware cannot be used: the caller decodes in software. */
static inline vdec_client *vdec_client_open(int codec, uint32_t width, uint32_t height)
{
	if (codec != VDEC_CODEC_MPEG4 && codec != VDEC_CODEC_H264) return NULL;
	if (width > VDEC_MAX_W || height > VDEC_MAX_H || !vdec_client_available()) return NULL;
	if (vdec_client_module()) { fprintf(stderr, "[vdec] mt6592_vcodec non caricato\n"); return NULL; }

	vdec_client *h = (vdec_client *)calloc(1, sizeof(*h));
	if (!h) return NULL;
	h->sock = h->shm_fd = -1;
	h->codec = codec;
	h->need_init = 1;
	h->width = width;
	h->height = height;
	h->trace = getenv("PSP_VDEC_TRACE") != NULL;
	snprintf(h->helper, sizeof(h->helper), "%s", getenv("PSP_VDEC_HELPER") ? getenv("PSP_VDEC_HELPER") : VDEC_HELPER);
	snprintf(h->libs, sizeof(h->libs), "LD_LIBRARY_PATH=%s",
		 getenv("PSP_VDEC_LIBPATH") ? getenv("PSP_VDEC_LIBPATH") : VDEC_LIBPATH);

	/* shared file, unlinked at once: nothing is left behind after a crash */
	static int counter;
	char path[64];
	snprintf(path, sizeof(path), "/tmp/psp_vdec.%d.%d", (int)getpid(), __sync_fetch_and_add(&counter, 1));
	h->shm_fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
	if (h->shm_fd >= 0) unlink(path);
	if (h->shm_fd < 0 || ftruncate(h->shm_fd, VDEC_SHM_SIZE) < 0) goto fail;
	h->shm = (uint8_t *)mmap(NULL, VDEC_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, h->shm_fd, 0);
	if (h->shm == MAP_FAILED) goto fail;
	if (vdec_client_spawn(h)) goto fail;
	return h;
fail:
	vdec_client_close(&h);
	return NULL;
}

/* Seek / error: restart the helper; the next packet must be a keyframe
 * sent with init = 1. */
static inline void vdec_client_restart(vdec_client *h)
{
	vdec_client_stop(h);
	vdec_client_spawn(h);
	h->npending = 0;
	h->need_init = 1;
	h->pics = h->repeats = 0;
}

/* Next H.264 NAL unit at or after *pos: [*begin, *end), the start code
 * (3 or 4 bytes) included. Returns its type, -1 at the end. */
static inline int vdec_nal_next(const uint8_t *d, int size, int *pos, int *begin, int *end)
{
	int i = *pos;
	while (i + 3 < size && !(d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1)) i++;
	if (i + 3 >= size) return -1;
	*begin = i > 0 && d[i - 1] == 0 && i - 1 >= *pos ? i - 1 : i;
	int type = d[i + 3] & 0x1f, j = i + 3;
	while (j + 2 < size && !(d[j] == 0 && d[j + 1] == 0 && d[j + 2] == 1)) j++;
	if (j + 2 >= size) j = size;
	else if (d[j - 1] == 0) j--;
	*end = *pos = j;
	return type;
}

static inline int vdec_append(vdec_client *h, uint32_t *n, const uint8_t *p, int len)
{
	if (*n + (uint32_t)len > VDEC_SHM_IN_MAX) return -1;
	memcpy(h->shm + VDEC_SHM_IN_OFF + *n, p, (size_t)len);
	*n += (uint32_t)len;
	return 0;
}

/* Copy a packet into the input area; returns its length, 0 if it does not
 * fit. A first (init) packet must start with the stream headers: MPEG-4
 * VOS/VOL, H.264 SPS+PPS (the MTK parser refuses an SEI or access unit
 * delimiter in front of them). AUDs are dropped. */
static inline uint32_t vdec_client_put(vdec_client *h, const uint8_t *data, int size, int init)
{
	uint32_t n = 0;
	int pos, b, e, t, has = 0;
	if (h->codec != VDEC_CODEC_H264) {
		if (init) {
			for (int i = 0; i + 4 < size && !has; i++)
				has = !data[i] && !data[i + 1] && data[i + 2] == 1 && (data[i + 3] & 0xf0) == 0x20;
			if (!has && h->headers_len && vdec_append(h, &n, h->headers, h->headers_len)) return 0;
		}
		return vdec_append(h, &n, data, size) ? 0 : n;
	}
	if (init) {
		for (pos = 0; (t = vdec_nal_next(data, size, &pos, &b, &e)) >= 0;)
			if (t == 7 || t == 8) { has = 1; if (vdec_append(h, &n, data + b, e - b)) return 0; }
		if (!has && h->headers_len && vdec_append(h, &n, h->headers, h->headers_len)) return 0;
	}
	for (pos = 0; (t = vdec_nal_next(data, size, &pos, &b, &e)) >= 0;)
		if (t != 9 && !(init && (t == 7 || t == 8)) && vdec_append(h, &n, data + b, e - b)) return 0;
	return n;
}

/* Does the packet carry the headers the decoder needs to start? */
static inline int vdec_client_has_headers(const vdec_client *h, const uint8_t *p, int size)
{
	for (int i = 0; i + 4 < size; i++) {
		if (p[i] || p[i + 1] || p[i + 2] != 1) continue;
		if (h->codec == VDEC_CODEC_MPEG4 && (p[i + 3] & 0xf0) == 0x20) return 1;  /* VOL */
		if (h->codec == VDEC_CODEC_H264 && (p[i + 3] & 0x1f) == 7) return 1;      /* SPS */
	}
	return 0;
}

/* H.264: does the access unit hold an IDR slice? */
static inline int vdec_client_h264_idr(const uint8_t *p, int size)
{
	int pos = 0, b, e, t;
	while ((t = vdec_nal_next(p, size, &pos, &b, &e)) >= 0)
		if (t == 5) return 1;
	return 0;
}

/* Does the packet hold a picture? (MPEG-4: a VOP; headers-only packets and
 * the like give none) */
static inline int vdec_client_has_picture(const vdec_client *h, const uint8_t *p, int size)
{
	if (h->codec != VDEC_CODEC_MPEG4) return 1;
	for (int i = 0; i + 3 < size; i++)
		if (!p[i] && !p[i + 1] && p[i + 2] == 1 && p[i + 3] == 0xb6) return 1;
	return 0;
}

/* Store the stream headers in a copy, also given separately (e.g. MP4
 * extradata in Annex B form). */
static inline void vdec_client_set_headers(vdec_client *h, const uint8_t *p, int n)
{
	if (n <= 0 || n > 4096) return;
	uint8_t *copy = (uint8_t *)malloc((size_t)n);
	if (!copy) return;
	memcpy(copy, p, (size_t)n);
	free(h->headers);
	h->headers = copy;
	h->headers_len = n;
}

/* Remember the stream headers for keyframes without them (after a seek):
 * MPEG-4 everything before the first VOP, H.264 the SPS and PPS units. */
static inline void vdec_client_keep_headers(vdec_client *h, const uint8_t *p, int size)
{
	uint8_t buf[4096];
	int n = 0;
	if (h->codec == VDEC_CODEC_H264) {
		int pos = 0, b, e, t;
		while ((t = vdec_nal_next(p, size, &pos, &b, &e)) >= 0)
			if ((t == 7 || t == 8) && n + e - b <= (int)sizeof(buf)) { memcpy(buf + n, p + b, (size_t)(e - b)); n += e - b; }
	} else {
		for (int i = 0; i + 4 < size; i++)
			if (!p[i] && !p[i + 1] && p[i + 2] == 1 && p[i + 3] == 0xb6) { n = i; break; }
		if (n > (int)sizeof(buf)) n = 0;
		memcpy(buf, p, (size_t)n);
	}
	vdec_client_set_headers(h, buf, n);
}

/* One request; -1 if the helper died or the decoder failed (the caller goes
 * on in software, or restarts and waits for a keyframe). */
static inline int vdec_client_call(vdec_client *h, uint32_t cmd, uint32_t len, struct vdec_reply *rep)
{
	struct vdec_req q;
	q.cmd = cmd;
	q.len = len;
	q.arg0 = (uint32_t)h->codec;
	q.arg1 = h->width;
	q.arg2 = h->height;
	memset(rep, 0, sizeof(*rep));
	if (h->sock < 0 || vdec_io(h->sock, &q, sizeof(q), 1) || vdec_io(h->sock, rep, sizeof(*rep), 0)) {
		fprintf(stderr, "[vdec] decoder hardware terminato\n");
		return -1;
	}
	if (rep->status < 0) return -1;
	if (rep->npics > VDEC_MAX_PICS) rep->npics = VDEC_MAX_PICS;
	if (rep->width < 2 || rep->height < 2 || rep->width > VDEC_MAX_W || rep->height > VDEC_MAX_H ||
	    rep->linesize < rep->width || rep->linesize > VDEC_MAX_W) rep->npics = 0;
	if (cmd == VDEC_CMD_INIT) h->need_init = 0;
	return 0;
}

/* Smallest pending timestamp: the next picture in display order shows it. */
static inline int64_t vdec_client_pop_ts(vdec_client *h, int64_t fallback)
{
	if (!h->npending) return fallback;
	int best = 0;
	for (int i = 1; i < h->npending; i++) if (h->pending[i] < h->pending[best]) best = i;
	int64_t ts = h->pending[best];
	h->pending[best] = h->pending[--h->npending];
	return ts;
}

static inline void vdec_client_push_ts(vdec_client *h, int64_t ts)
{
	if (h->npending == 32) vdec_client_pop_ts(h, 0);   /* decoder swallowed pictures */
	h->pending[h->npending++] = ts;
}

/* Count a returned picture; 1 if the stream repeats so many pictures (frames
 * the VDEC cannot decode, e.g. MPEG-4 B-frames from some encoders) that
 * software decoding plays it better. */
static inline int vdec_client_too_many_repeats(vdec_client *h, int repeat)
{
	h->pics++;
	h->repeats += repeat != 0;
	return h->pics >= 50 && h->repeats * 5 > h->pics;
}

/* Planes of picture i of a reply (valid until the next request). */
static inline void vdec_client_planes(const vdec_client *h, const struct vdec_reply *rep, int i,
			       uint8_t *data[3], int linesize[3])
{
	uint8_t *y = h->shm + VDEC_SHM_SLOT_OFF + rep->pic[i].slot % VDEC_NSLOTS * VDEC_SLOT_MAX;
	data[0] = y;
	data[1] = y + rep->linesize * rep->height;
	data[2] = data[1] + (rep->linesize / 2) * ((rep->height + 1) / 2);
	linesize[0] = (int)rep->linesize;
	linesize[1] = linesize[2] = (int)rep->linesize / 2;
}

#endif
