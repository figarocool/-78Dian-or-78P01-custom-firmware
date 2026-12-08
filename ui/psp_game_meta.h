/*
 * psp_game_meta.h - Freestanding PSP ISO / CSO / EBOOT.PBP / PBPX metadata & art extractor
 *   Extracts PARAM.SFO (TITLE), ICON0.PNG (144x80), and PIC1.PNG (480x272)
 *   with zero libc / zero malloc (static BSS buffers).
 *
 * Host test mode: #define PGM_HOST_TEST before including to use POSIX open/read/lseek/close.
 */
#ifndef PSP_GAME_META_H
#define PSP_GAME_META_H

#include <stdint.h>

#ifdef PGM_HOST_TEST
#include <fcntl.h>
#include <unistd.h>
static inline int  pgm_open_ro(const char *p) { return open(p, O_RDONLY); }
static inline long pgm_read_fd(int fd, void *b, unsigned n) { return read(fd, b, n); }
static inline long pgm_seek_fd(int fd, uint64_t off) { return lseek(fd, (off_t)off, SEEK_SET) < 0 ? -1 : 0; }
static inline void pgm_close_fd(int fd) { close(fd); }
#else
static inline int  pgm_open_ro(const char *p) { return (int)sc3(5, (long)p, 0, 0); }
static inline long pgm_read_fd(int fd, void *b, unsigned n) { return sc3(3, fd, (long)b, n); }
static inline long pgm_seek_fd(int fd, uint64_t off) {
    uint64_t res = 0;
    /* ARM EABI _llseek = syscall 140 */
    if (sc5(140, fd, (long)(off >> 32), (long)(off & 0xffffffffu), (long)&res, 0) < 0) return -1;
    return 0;
}
static inline void pgm_close_fd(int fd) { sc1(6, fd); }
#endif

static inline uint16_t pgm_le16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static inline uint32_t pgm_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint32_t pgm_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static inline uint16_t pgm_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* ============================================================================
 * 1. Minimal RFC 1951 Raw DEFLATE Decompressor (no malloc)
 * ============================================================================ */
typedef struct {
    uint16_t count[16];
    uint16_t sym[288];
} pgm_huff_t;

typedef struct {
    const uint8_t *src;
    unsigned src_len, src_pos;
    uint32_t bitbuf;
    int bitcnt;
} pgm_bits_t;

static inline uint32_t pgm_getbits(pgm_bits_t *b, int n) {
    while (b->bitcnt < n) {
        if (b->src_pos < b->src_len) b->bitbuf |= ((uint32_t)b->src[b->src_pos++]) << b->bitcnt;
        b->bitcnt += 8;
    }
    uint32_t v = b->bitbuf & ((1u << n) - 1u);
    b->bitbuf >>= n;
    b->bitcnt -= n;
    return v;
}

static int pgm_huff_build(pgm_huff_t *h, const uint8_t *lens, int n) {
    uint16_t offs[16];
    for (int i = 0; i < 16; i++) h->count[i] = 0;
    for (int i = 0; i < n; i++) if (lens[i] < 16) h->count[lens[i]]++;
    h->count[0] = 0;
    uint16_t sum = 0;
    for (int i = 1; i < 16; i++) { offs[i] = sum; sum = (uint16_t)(sum + h->count[i]); }
    for (int i = 0; i < n; i++) {
        uint8_t l = lens[i];
        if (l && l < 16) h->sym[offs[l]++] = (uint16_t)i;
    }
    return 0;
}

static int pgm_huff_dec(pgm_bits_t *b, const pgm_huff_t *h) {
    int code = 0, first = 0, idx = 0;
    for (int len = 1; len <= 15; len++) {
        code |= (int)pgm_getbits(b, 1);
        int cnt = h->count[len];
        if (code - cnt < first) return h->sym[idx + (code - first)];
        idx += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return -1;
}

static int pgm_inflate(const uint8_t *src, unsigned src_len, uint8_t *dst, unsigned dst_cap) {
    static const uint16_t len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t len_ext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
        1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dist_ext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const uint8_t cl_ord[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    pgm_bits_t b = { src, src_len, 0, 0, 0 };
    unsigned out = 0;
    static pgm_huff_t lit_h, dist_h, cl_h;
    uint8_t lens[320];

    for (;;) {
        uint32_t bfinal = pgm_getbits(&b, 1);
        uint32_t btype  = pgm_getbits(&b, 2);
        if (btype == 0) {
            /* Stored block */
            b.bitbuf = 0; b.bitcnt = 0;
            if (b.src_pos + 4 > b.src_len) return -1;
            uint16_t len = pgm_le16(b.src + b.src_pos);
            b.src_pos += 4;
            if (b.src_pos + len > b.src_len || out + len > dst_cap) return -1;
            for (unsigned i = 0; i < len; i++) dst[out++] = b.src[b.src_pos++];
        } else if (btype == 1 || btype == 2) {
            if (btype == 1) {
                for (int i = 0; i <= 143; i++) lens[i] = 8;
                for (int i = 144; i <= 255; i++) lens[i] = 9;
                for (int i = 256; i <= 279; i++) lens[i] = 7;
                for (int i = 280; i <= 287; i++) lens[i] = 8;
                pgm_huff_build(&lit_h, lens, 288);
                for (int i = 0; i < 32; i++) lens[i] = 5;
                pgm_huff_build(&dist_h, lens, 32);
            } else {
                int hlit  = (int)pgm_getbits(&b, 5) + 257;
                int hdist = (int)pgm_getbits(&b, 5) + 1;
                int hclen = (int)pgm_getbits(&b, 4) + 4;
                if (hlit > 286 || hdist > 30) return -1;
                uint8_t cl_lens[19];
                for (int i = 0; i < 19; i++) cl_lens[i] = 0;
                for (int i = 0; i < hclen; i++) cl_lens[cl_ord[i]] = (uint8_t)pgm_getbits(&b, 3);
                pgm_huff_build(&cl_h, cl_lens, 19);
                int idx = 0, total = hlit + hdist;
                while (idx < total) {
                    int s = pgm_huff_dec(&b, &cl_h);
                    if (s < 0) return -1;
                    if (s < 16) {
                        lens[idx++] = (uint8_t)s;
                    } else {
                        uint8_t rep_v = 0;
                        int rep_n = 0;
                        if (s == 16) {
                            if (idx == 0) return -1;
                            rep_v = lens[idx - 1];
                            rep_n = (int)pgm_getbits(&b, 2) + 3;
                        } else if (s == 17) {
                            rep_n = (int)pgm_getbits(&b, 3) + 3;
                        } else {
                            rep_n = (int)pgm_getbits(&b, 7) + 11;
                        }
                        if (idx + rep_n > total) return -1;
                        while (rep_n--) lens[idx++] = rep_v;
                    }
                }
                pgm_huff_build(&lit_h, lens, hlit);
                pgm_huff_build(&dist_h, lens + hlit, hdist);
            }
            for (;;) {
                int sym = pgm_huff_dec(&b, &lit_h);
                if (sym < 0) return -1;
                if (sym < 256) {
                    if (out >= dst_cap) return -1;
                    dst[out++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29) return -1;
                    unsigned length = len_base[li] + pgm_getbits(&b, len_ext[li]);
                    int di = pgm_huff_dec(&b, &dist_h);
                    if (di < 0 || di >= 30) return -1;
                    unsigned dist = dist_base[di] + pgm_getbits(&b, dist_ext[di]);
                    if (dist == 0 || dist > out || out + length > dst_cap) return -1;
                    for (unsigned k = 0; k < length; k++) dst[out + k] = dst[out - dist + k];
                    out += length;
                }
            }
        } else {
            return -1;
        }
        if (bfinal) break;
    }
    return (int)out;
}

/* ============================================================================
 * 2. Minimal PNG Decoder (8-bit RGB, RGBA, Gray, GrayA, Indexed PLTE+tRNS)
 * ============================================================================ */
#define PGM_RAW_CAP   (400 * 1024)       /* max PNG file size (PIC1 ~100-350 KB) */
#define PGM_IDAT_CAP  (400 * 1024)       /* max concatenated IDAT */
#define PGM_SCAN_CAP  (512 * 300 * 4 + 512) /* max uncompressed scanlines (up to 480x272 RGBA) */

static uint8_t pgm_raw_buf[PGM_RAW_CAP];
static uint8_t pgm_idat_buf[PGM_IDAT_CAP];
static uint8_t pgm_scan_buf[PGM_SCAN_CAP];

static inline uint8_t pgm_paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p - a; if (pa < 0) pa = -pa;
    int pb = p - b; if (pb < 0) pb = -pb;
    int pc = p - c; if (pc < 0) pc = -pc;
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

static int pgm_decode_png_rgb565(const uint8_t *png, unsigned png_len,
                                 uint16_t *out_px, int max_w, int max_h,
                                 int *out_w, int *out_h) {
    static const uint8_t sig[8] = { 137,80,78,71,13,10,26,10 };
    if (png_len < 33) return 0;
    for (int i = 0; i < 8; i++) if (png[i] != sig[i]) return 0;

    unsigned w = 0, h = 0;
    uint8_t bit_depth = 0, color_type = 0, interlace = 0;
    uint8_t pal[256 * 3];
    uint8_t trns[256];
    int has_pal = 0;
    for (int i = 0; i < 256; i++) { pal[i*3]=pal[i*3+1]=pal[i*3+2]=0; trns[i]=255; }

    unsigned idat_len = 0;
    unsigned pos = 8;
    while (pos + 12 <= png_len) {
        unsigned clen = pgm_be32(png + pos);
        const uint8_t *ct = png + pos + 4;
        const uint8_t *cd = png + pos + 8;
        if (clen > png_len - pos - 12) return 0;
        if (ct[0]=='I'&&ct[1]=='H'&&ct[2]=='D'&&ct[3]=='R' && clen >= 13) {
            w = pgm_be32(cd);
            h = pgm_be32(cd + 4);
            bit_depth  = cd[8];
            color_type = cd[9];
            interlace  = cd[12];
        } else if (ct[0]=='P'&&ct[1]=='L'&&ct[2]=='T'&&ct[3]=='E') {
            unsigned n = clen > sizeof(pal) ? sizeof(pal) : clen;
            for (unsigned i = 0; i < n; i++) pal[i] = cd[i];
            has_pal = 1;
        } else if (ct[0]=='t'&&ct[1]=='R'&&ct[2]=='N'&&ct[3]=='S') {
            unsigned n = clen > 256 ? 256 : clen;
            for (unsigned i = 0; i < n; i++) trns[i] = cd[i];
        } else if (ct[0]=='I'&&ct[1]=='D'&&ct[2]=='A'&&ct[3]=='T') {
            if (clen <= PGM_IDAT_CAP - idat_len) {
                for (unsigned i = 0; i < clen; i++) pgm_idat_buf[idat_len++] = cd[i];
            }
        } else if (ct[0]=='I'&&ct[1]=='E'&&ct[2]=='N'&&ct[3]=='D') {
            break;
        }
        pos += 12 + clen;
    }

    if (!w || !h || w > 512 || h > 300 || bit_depth != 8 || interlace != 0 || idat_len < 6) return 0;
    int bpp = 0;
    if (color_type == 0) bpp = 1;
    else if (color_type == 2) bpp = 3;
    else if (color_type == 3 && has_pal) bpp = 1;
    else if (color_type == 4) bpp = 2;
    else if (color_type == 6) bpp = 4;
    else return 0;

    unsigned stride = w * (unsigned)bpp;
    unsigned need = h * (stride + 1);
    if (need > PGM_SCAN_CAP) return 0;

    /* Zlib header: 2 bytes (CMF, FLG); if FDICT bit set, skip 4 more */
    unsigned zoff = 2 + ((pgm_idat_buf[1] & 0x20) ? 4 : 0);
    if (zoff >= idat_len) return 0;
    int dec = pgm_inflate(pgm_idat_buf + zoff, idat_len - zoff, pgm_scan_buf, need);
    if (dec < (int)need) return 0;

    /* Unfilter scanlines in-place */
    for (unsigned y = 0; y < h; y++) {
        uint8_t *row = pgm_scan_buf + y * (stride + 1);
        uint8_t f = row[0];
        uint8_t *cur = row + 1;
        uint8_t *prev = y ? (pgm_scan_buf + (y - 1) * (stride + 1) + 1) : (uint8_t *)0;
        if (f == 1) {
            for (unsigned x = (unsigned)bpp; x < stride; x++) cur[x] = (uint8_t)(cur[x] + cur[x - bpp]);
        } else if (f == 2 && prev) {
            for (unsigned x = 0; x < stride; x++) cur[x] = (uint8_t)(cur[x] + prev[x]);
        } else if (f == 3) {
            for (unsigned x = 0; x < stride; x++) {
                int a = x >= (unsigned)bpp ? cur[x - bpp] : 0;
                int bv = prev ? prev[x] : 0;
                cur[x] = (uint8_t)(cur[x] + ((a + bv) >> 1));
            }
        } else if (f == 4) {
            for (unsigned x = 0; x < stride; x++) {
                int a = x >= (unsigned)bpp ? cur[x - bpp] : 0;
                int bv = prev ? prev[x] : 0;
                int c = (prev && x >= (unsigned)bpp) ? prev[x - bpp] : 0;
                cur[x] = (uint8_t)(cur[x] + pgm_paeth(a, bv, c));
            }
        }
    }

    int dw = (int)w > max_w ? max_w : (int)w;
    int dh = (int)h > max_h ? max_h : (int)h;
    for (int y = 0; y < dh; y++) {
        unsigned sy = ((unsigned)y * h) / (unsigned)dh;
        const uint8_t *cur = pgm_scan_buf + sy * (stride + 1) + 1;
        for (int x = 0; x < dw; x++) {
            unsigned sx = ((unsigned)x * w) / (unsigned)dw;
            uint8_t r = 0, g = 0, bv = 0, a = 255;
            if (color_type == 2) {
                r = cur[sx*3]; g = cur[sx*3+1]; bv = cur[sx*3+2];
            } else if (color_type == 6) {
                r = cur[sx*4]; g = cur[sx*4+1]; bv = cur[sx*4+2]; a = cur[sx*4+3];
            } else if (color_type == 3) {
                uint8_t idx = cur[sx];
                r = pal[idx*3]; g = pal[idx*3+1]; bv = pal[idx*3+2]; a = trns[idx];
            } else if (color_type == 0) {
                r = g = bv = cur[sx];
            } else if (color_type == 4) {
                r = g = bv = cur[sx*2]; a = cur[sx*2+1];
            }
            if (a < 255) {
                /* Composite transparent icon pixels onto dark slate background */
                r = (uint8_t)((r * a + 16 * (255 - a)) / 255);
                g = (uint8_t)((g * a + 24 * (255 - a)) / 255);
                bv = (uint8_t)((bv * a + 38 * (255 - a)) / 255);
            }
            out_px[y * dw + x] = pgm_rgb565(r, g, bv);
        }
    }
    *out_w = dw;
    *out_h = dh;
    return 1;
}

/* ============================================================================
 * 3. PARAM.SFO Title & DISC_ID Parser
 * ============================================================================ */
static char pgm_disc_id[16] = "";

static void pgm_parse_sfo_title(const uint8_t *sfo, unsigned len, char *out, int cap) {
    pgm_disc_id[0] = 0;
    if (len < 20 || sfo[0] != 0 || sfo[1] != 'P' || sfo[2] != 'S' || sfo[3] != 'F') return;
    uint32_t key_off  = pgm_le32(sfo + 8);
    uint32_t data_off = pgm_le32(sfo + 12);
    uint32_t count    = pgm_le32(sfo + 16);
    if (count > 128) count = 128;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t ent = 20 + i * 16;
        if (ent + 16 > len) break;
        uint16_t koff = pgm_le16(sfo + ent);
        uint32_t dlen = pgm_le32(sfo + ent + 4);
        uint32_t doff = pgm_le32(sfo + ent + 12);
        if (key_off + koff + 6 > len) continue;
        const char *k = (const char *)(sfo + key_off + koff);
        if (k[0]=='D' && k[1]=='I' && k[2]=='S' && k[3]=='C' && k[4]=='_' && k[5]=='I' && k[6]=='D' && k[7]==0) {
            if (data_off + doff < len) {
                unsigned avail = len - (data_off + doff);
                if (dlen > avail) dlen = avail;
                const uint8_t *v = sfo + data_off + doff;
                int o = 0;
                for (unsigned j = 0; j < dlen && v[j] && o < (int)sizeof(pgm_disc_id) - 1; j++) {
                    uint8_t ch = v[j];
                    if (ch >= 33 && ch < 127) pgm_disc_id[o++] = (char)ch;
                }
                pgm_disc_id[o] = 0;
            }
            continue;
        }
        if (k[0]=='T' && k[1]=='I' && k[2]=='T' && k[3]=='L' && k[4]=='E' && k[5]==0) {
            if (data_off + doff >= len) continue;
            unsigned avail = len - (data_off + doff);
            if (dlen > avail) dlen = avail;
            const uint8_t *v = sfo + data_off + doff;
            int o = 0, alnum = 0;
            for (unsigned j = 0; j < dlen && v[j] && o < cap - 1; j++) {
                uint8_t ch = v[j];
                if (ch == '\n' || ch == '\r') ch = ' ';
                if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 32);
                if (ch == ' ' && o == 0) continue; /* trim leading spaces */
                if (ch >= 32 && ch < 127) {
                    if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) alnum++;
                    out[o++] = (char)ch;
                }
            }
            while (o > 0 && out[o - 1] == ' ') o--;
            out[alnum >= 2 ? o : 0] = 0;
        }
    }
}

/* ============================================================================
 * 4. ISO9660 + CSO + EBOOT.PBP Reader
 * ============================================================================ */
typedef struct {
    int fd;
    int is_cso;
    uint32_t cso_blocks;
    uint8_t  cso_align;
    uint16_t sector_stride, sector_offset;
} pgm_disc_t;

static int pgm_read_sector(pgm_disc_t *d, uint32_t lba, uint8_t *sec2048) {
    if (!d->is_cso) {
        uint64_t stride = d->sector_stride ? d->sector_stride : 2048;
        if (pgm_seek_fd(d->fd, (uint64_t)lba * stride + d->sector_offset) < 0) return 0;
        return pgm_read_fd(d->fd, sec2048, 2048) == 2048;
    }
    if (lba >= d->cso_blocks) return 0;
    uint8_t idx_raw[8];
    if (pgm_seek_fd(d->fd, 24ULL + (uint64_t)lba * 4ULL) < 0) return 0;
    if (pgm_read_fd(d->fd, idx_raw, 8) != 8) return 0;
    uint32_t e0 = pgm_le32(idx_raw);
    uint32_t e1 = pgm_le32(idx_raw + 4);
    int plain = (e0 & 0x80000000u) != 0;
    uint64_t off0 = (uint64_t)(e0 & 0x7fffffffu) << d->cso_align;
    uint64_t off1 = (uint64_t)(e1 & 0x7fffffffu) << d->cso_align;
    uint32_t csz = off1 > off0 ? (uint32_t)(off1 - off0) : 2048u;
    if (plain) {
        if (pgm_seek_fd(d->fd, off0) < 0) return 0;
        return pgm_read_fd(d->fd, sec2048, 2048) == 2048;
    }
    static uint8_t cbuf[4096];
    if (csz > sizeof(cbuf)) csz = sizeof(cbuf);
    if (pgm_seek_fd(d->fd, off0) < 0) return 0;
    long n = pgm_read_fd(d->fd, cbuf, csz);
    if (n <= 0) return 0;
    return pgm_inflate(cbuf, (unsigned)n, sec2048, 2048) == 2048;
}

static int pgm_name_eq_ci(const char *iso_name, int iso_len, const char *want) {
    /* Strip ISO9660 ";1" version suffix */
    for (int i = 0; i < iso_len; i++) if (iso_name[i] == ';') { iso_len = i; break; }
    int wlen = 0; while (want[wlen]) wlen++;
    if (iso_len != wlen) return 0;
    for (int i = 0; i < wlen; i++) {
        char a = iso_name[i], b = want[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return 1;
}

static int pgm_iso_find(pgm_disc_t *d, uint32_t dir_lba, uint32_t dir_sz,
                        const char *want, uint32_t *out_lba, uint32_t *out_sz) {
    static uint8_t sec[2048];
    uint32_t nsec = (dir_sz + 2047u) / 2048u;
    if (nsec > 16) nsec = 16;
    for (uint32_t s = 0; s < nsec; s++) {
        if (!pgm_read_sector(d, dir_lba + s, sec)) return 0;
        unsigned pos = 0;
        while (pos + 33 < 2048) {
            uint8_t rlen = sec[pos];
            if (rlen == 0) break;
            if (pos + rlen > 2048) break;
            uint8_t nlen = sec[pos + 32];
            if (pos + 33 + nlen <= 2048 && pgm_name_eq_ci((const char *)(sec + pos + 33), nlen, want)) {
                *out_lba = pgm_le32(sec + pos + 2);
                *out_sz  = pgm_le32(sec + pos + 10);
                return 1;
            }
            pos += rlen;
        }
    }
    return 0;
}

static int ps1_iso(int fd) {
    pgm_disc_t disc = { .fd = fd };
    static const uint16_t strides[] = { 2048, 2352, 2352 };
    static const uint16_t offsets[] = { 0, 16, 24 };
    uint8_t pvd[2048];
    for (unsigned i = 0; i < sizeof(strides) / sizeof(strides[0]); i++) {
        disc.sector_stride = strides[i];
        disc.sector_offset = offsets[i];
        if (!pgm_read_sector(&disc, 16, pvd) || pvd[0] != 1 ||
            pvd[1] != 'C' || pvd[2] != 'D' || pvd[3] != '0' || pvd[4] != '0' || pvd[5] != '1')
            continue;
        uint32_t root_lba = pgm_le32(pvd + 158), root_size = pgm_le32(pvd + 166);
        uint32_t lba, size;
        return pgm_iso_find(&disc, root_lba, root_size, "SYSTEM.CNF", &lba, &size) &&
               !pgm_iso_find(&disc, root_lba, root_size, "PSP_GAME", &lba, &size);
    }
    return 0;
}

static unsigned pgm_iso_read_file(pgm_disc_t *d, uint32_t lba, uint32_t sz, uint8_t *dst, unsigned cap) {
    if (sz > cap) return 0;
    static uint8_t sec[2048];
    unsigned done = 0;
    uint32_t s = 0;
    while (done < sz) {
        if (!pgm_read_sector(d, lba + s, sec)) return 0;
        unsigned chunk = sz - done;
        if (chunk > 2048) chunk = 2048;
        for (unsigned i = 0; i < chunk; i++) dst[done + i] = sec[i];
        done += chunk;
        s++;
    }
    return done;
}

/* ============================================================================
 * 5. Cached Selected-Game Metadata (ICON0 + PIC1 + TITLE)
 * ============================================================================ */
#define PGM_ICON_MAX_W 144
#define PGM_ICON_MAX_H 80
#define PGM_PIC1_MAX_W 480
#define PGM_PIC1_MAX_H 272

static char     pgm_cached_path[128];
static char     pgm_title[64];
static uint64_t pgm_preview_off;
static uint32_t pgm_preview_size;
static int      pgm_has_icon = 0, pgm_icon_w = 0, pgm_icon_h = 0;
static int      pgm_has_pic1 = 0, pgm_pic1_w = 0, pgm_pic1_h = 0;
static uint16_t pgm_icon_px[PGM_ICON_MAX_W * PGM_ICON_MAX_H];
static uint16_t pgm_pic1_px[PGM_PIC1_MAX_W * PGM_PIC1_MAX_H];

static void pgm_read_pbpx(int fd, const uint8_t *hdr) {
    for (unsigned i = 0; i < 32 && hdr[8 + i]; ++i) {
        pgm_title[i] = hdr[8 + i];
        pgm_title[i + 1] = 0;
    }

    uint64_t pos = (uint64_t)pgm_le32(hdr + 64) + pgm_le32(hdr + 68);
    uint8_t media[16];
    if (pos < 72 || pgm_seek_fd(fd, pos) != 0 ||
        pgm_read_fd(fd, media, sizeof(media)) != sizeof(media) ||
        pgm_le32(media) != 0x4d584250u) /* PBXM */
        return;

    uint32_t icon = pgm_le32(media + 4), cover = pgm_le32(media + 8);
    uint32_t preview = pgm_le32(media + 12);
    if (icon > PGM_RAW_CAP || cover > PGM_RAW_CAP || preview > 8u * 1024u * 1024u)
        return;

    pos += sizeof(media);
    if (icon && pgm_seek_fd(fd, pos) == 0 &&
        pgm_read_fd(fd, pgm_raw_buf, icon) == (long)icon)
        pgm_has_icon = pgm_decode_png_rgb565(pgm_raw_buf, icon, pgm_icon_px,
                                            PGM_ICON_MAX_W, PGM_ICON_MAX_H,
                                            &pgm_icon_w, &pgm_icon_h);
    pos += icon;
    if (cover && pgm_seek_fd(fd, pos) == 0 &&
        pgm_read_fd(fd, pgm_raw_buf, cover) == (long)cover)
        pgm_has_pic1 = pgm_decode_png_rgb565(pgm_raw_buf, cover, pgm_pic1_px,
                                            PGM_PIC1_MAX_W, PGM_PIC1_MAX_H,
                                            &pgm_pic1_w, &pgm_pic1_h);
    pgm_preview_off = pos + cover;
    pgm_preview_size = preview;
}

/* A same-name PNG is shared by the CUE and BIN of a PlayStation disc. */
static void pgm_load_disc_cover(const char *path) {
    char cover[136];
    int end = 0, dot = -1;
    while (path[end] && end < 127) {
        if (path[end] == '/') dot = -1;
        if (path[end] == '.') dot = end;
        cover[end] = path[end];
        end++;
    }
    if (path[end] || dot < 0) return;
    cover[dot] = '.'; cover[dot + 1] = 'p'; cover[dot + 2] = 'n';
    cover[dot + 3] = 'g'; cover[dot + 4] = 0;

    int fd = pgm_open_ro(cover);
    if (fd < 0) return;
    long size = pgm_read_fd(fd, pgm_raw_buf, PGM_RAW_CAP);
    pgm_close_fd(fd);
    if (size <= 0) return;
    pgm_has_pic1 = pgm_decode_png_rgb565(pgm_raw_buf, (unsigned)size, pgm_pic1_px,
                                       PGM_PIC1_MAX_W, PGM_PIC1_MAX_H,
                                       &pgm_pic1_w, &pgm_pic1_h);
    if (!pgm_has_pic1) return;
    pgm_icon_w = PGM_ICON_MAX_W;
    pgm_icon_h = PGM_ICON_MAX_H;
    for (int y = 0; y < pgm_icon_h; y++)
        for (int x = 0; x < pgm_icon_w; x++)
            pgm_icon_px[y * pgm_icon_w + x] =
                pgm_pic1_px[(y * pgm_pic1_h / pgm_icon_h) * pgm_pic1_w +
                            x * pgm_pic1_w / pgm_icon_w];
    pgm_has_icon = 1;
}

static void pgm_load_game_meta(const char *path) {
    if (!path || !path[0]) {
        pgm_preview_off = pgm_preview_size = 0;
        pgm_cached_path[0] = 0; pgm_title[0] = 0;
        pgm_has_icon = pgm_has_pic1 = 0;
        return;
    }
    /* Already loaded for this exact path? */
    int same = 1;
    for (int i = 0; i < 127; i++) {
        if (pgm_cached_path[i] != path[i]) { same = 0; break; }
        if (!path[i]) break;
    }
    if (same) return;

    int k = 0; while (path[k] && k < 127) { pgm_cached_path[k] = path[k]; k++; }
    pgm_cached_path[k] = 0;
    pgm_title[0] = 0;
    pgm_preview_off = pgm_preview_size = 0;
    pgm_has_icon = pgm_has_pic1 = 0;

    if (ps1_disc_extension(path) || (ps1_directory(path) && p_strend_ci(path, ".iso"))) {
        pgm_load_disc_cover(path);
        return;
    }

    int fd = pgm_open_ro(path);
    if (fd < 0) return;

    if (p_strend_ci(path, ".iso") && ps1_iso(fd)) {
        pgm_close_fd(fd);
        pgm_load_disc_cover(path);
        return;
    }
    pgm_seek_fd(fd, 0);
    uint8_t hdr[72];
    long hn = pgm_read_fd(fd, hdr, sizeof(hdr));
    if (hn < 24) { pgm_close_fd(fd); return; }

    if (hn == 72 && pgm_le32(hdr) == 0x58504250u && pgm_le32(hdr + 4) == 1) {
        pgm_read_pbpx(fd, hdr);
        pgm_close_fd(fd);
        return;
    }

    /* Case A: EBOOT.PBP ("\0PBP") */
    if (hn >= 40 && hdr[0] == 0 && hdr[1] == 'P' && hdr[2] == 'B' && hdr[3] == 'P') {
        uint32_t offs[8];
        for (int i = 0; i < 8; i++) offs[i] = pgm_le32(hdr + 8 + i * 4);
        /* PARAM.SFO = [0]..[1] */
        if (offs[1] > offs[0] && offs[1] - offs[0] <= PGM_RAW_CAP) {
            unsigned sz = offs[1] - offs[0];
            if (pgm_seek_fd(fd, offs[0]) == 0 && pgm_read_fd(fd, pgm_raw_buf, sz) == (long)sz)
                pgm_parse_sfo_title(pgm_raw_buf, sz, pgm_title, sizeof(pgm_title));
        }
        /* ICON0.PNG = [1]..[2] */
        if (offs[2] > offs[1] && offs[2] - offs[1] <= PGM_RAW_CAP) {
            unsigned sz = offs[2] - offs[1];
            if (pgm_seek_fd(fd, offs[1]) == 0 && pgm_read_fd(fd, pgm_raw_buf, sz) == (long)sz)
                pgm_has_icon = pgm_decode_png_rgb565(pgm_raw_buf, sz, pgm_icon_px,
                                                     PGM_ICON_MAX_W, PGM_ICON_MAX_H,
                                                     &pgm_icon_w, &pgm_icon_h);
        }
        /* PIC1.PNG = [4]..[5] */
        if (offs[5] > offs[4] && offs[5] - offs[4] <= PGM_RAW_CAP) {
            unsigned sz = offs[5] - offs[4];
            if (pgm_seek_fd(fd, offs[4]) == 0 && pgm_read_fd(fd, pgm_raw_buf, sz) == (long)sz)
                pgm_has_pic1 = pgm_decode_png_rgb565(pgm_raw_buf, sz, pgm_pic1_px,
                                                     PGM_PIC1_MAX_W, PGM_PIC1_MAX_H,
                                                     &pgm_pic1_w, &pgm_pic1_h);
        }
        pgm_close_fd(fd);
        return;
    }

    /* Case B: ISO9660 or CSO ("CISO") */
    pgm_disc_t d = { .fd = fd };
    if (hdr[0] == 'C' && hdr[1] == 'I' && hdr[2] == 'S' && hdr[3] == 'O') {
        uint64_t total_bytes = (uint64_t)pgm_le32(hdr + 8) | ((uint64_t)pgm_le32(hdr + 12) << 32);
        uint32_t blk_sz = pgm_le32(hdr + 16);
        if (blk_sz == 2048 && total_bytes >= 2048 * 17) {
            d.is_cso = 1;
            d.cso_blocks = (uint32_t)(total_bytes / 2048ULL);
            d.cso_align = hdr[21];
        } else {
            pgm_close_fd(fd);
            return;
        }
    }

    static uint8_t pvd[2048];
    if (!pgm_read_sector(&d, 16, pvd) || pvd[0] != 1 ||
        pvd[1] != 'C' || pvd[2] != 'D' || pvd[3] != '0' || pvd[4] != '0' || pvd[5] != '1') {
        pgm_close_fd(fd);
        return;
    }
    uint32_t root_lba = pgm_le32(pvd + 156 + 2);
    uint32_t root_sz  = pgm_le32(pvd + 156 + 10);
    uint32_t gdir_lba = 0, gdir_sz = 0;
    if (!pgm_iso_find(&d, root_lba, root_sz, "PSP_GAME", &gdir_lba, &gdir_sz)) {
        pgm_close_fd(fd);
        return;
    }

    uint32_t flba = 0, fsz = 0;
    if (pgm_iso_find(&d, gdir_lba, gdir_sz, "PARAM.SFO", &flba, &fsz)) {
        unsigned n = pgm_iso_read_file(&d, flba, fsz, pgm_raw_buf, PGM_RAW_CAP);
        if (n) pgm_parse_sfo_title(pgm_raw_buf, n, pgm_title, sizeof(pgm_title));
    }
    if (pgm_iso_find(&d, gdir_lba, gdir_sz, "ICON0.PNG", &flba, &fsz)) {
        unsigned n = pgm_iso_read_file(&d, flba, fsz, pgm_raw_buf, PGM_RAW_CAP);
        if (n) pgm_has_icon = pgm_decode_png_rgb565(pgm_raw_buf, n, pgm_icon_px,
                                                    PGM_ICON_MAX_W, PGM_ICON_MAX_H,
                                                    &pgm_icon_w, &pgm_icon_h);
    }
    if (pgm_iso_find(&d, gdir_lba, gdir_sz, "PIC1.PNG", &flba, &fsz)) {
        unsigned n = pgm_iso_read_file(&d, flba, fsz, pgm_raw_buf, PGM_RAW_CAP);
        if (n) pgm_has_pic1 = pgm_decode_png_rgb565(pgm_raw_buf, n, pgm_pic1_px,
                                                    PGM_PIC1_MAX_W, PGM_PIC1_MAX_H,
                                                    &pgm_pic1_w, &pgm_pic1_h);
    }
    pgm_close_fd(fd);
}

/* Any text field of a PARAM.SFO (SAVEDATA_TITLE, SAVEDATA_DETAIL, TITLE...),
 * printable ASCII only, upper case for the XMB font. */
static int pgm_sfo_get(const uint8_t *sfo, unsigned len, const char *key, char *out, int cap) {
    out[0] = 0;
    if (len < 20 || sfo[0] != 0 || sfo[1] != 'P' || sfo[2] != 'S' || sfo[3] != 'F') return 0;
    uint32_t key_off = pgm_le32(sfo + 8), data_off = pgm_le32(sfo + 12), count = pgm_le32(sfo + 16);
    if (count > 128) count = 128;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t ent = 20 + i * 16;
        if (ent + 16 > len) break;
        uint32_t ko = key_off + pgm_le16(sfo + ent), dlen = pgm_le32(sfo + ent + 4), doff = data_off + pgm_le32(sfo + ent + 12);
        int k = 0;
        while (key[k] && ko + k < len && sfo[ko + k] == (uint8_t)key[k]) k++;
        if (key[k] || ko + k >= len || sfo[ko + k] != 0 || doff >= len) continue;
        if (dlen > len - doff) dlen = len - doff;
        int o = 0;
        for (unsigned j = 0; j < dlen && sfo[doff + j] && o < cap - 1; j++) {
            uint8_t ch = sfo[doff + j];
            if (ch == '\n' || ch == '\r') ch = ' ';
            if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 32);
            if (ch >= 32 && ch < 127 && !(ch == ' ' && (o == 0 || out[o - 1] == ' '))) out[o++] = (char)ch;
        }
        while (o > 0 && out[o - 1] == ' ') o--;
        out[o] = 0;
        return o > 0;
    }
    return 0;
}

/* ============================================================================
 * 6. Copy one PSP_GAME file (ICON1.PMF, SND0.AT3) out of an ISO, CSO or
 *    EBOOT.PBP into a plain file, for the XMB extras decoder.
 * ============================================================================ */
#define PGM_ASSET_MAX (4u * 1024u * 1024u)

static int pgm_write_all(int out, const uint8_t *b, unsigned n) {
    while (n) {
        long w = sc3(4, out, (long)b, n);
        if (w <= 0) return 0;
        b += w; n -= (unsigned)w;
    }
    return 1;
}

static int pgm_extract_asset(const char *path, const char *name, const char *out_path) {
    int pbp_index = -1;
    if (pgm_name_eq_ci(name, 9, "ICON1.PMF")) pbp_index = 2;
    else if (pgm_name_eq_ci(name, 8, "SND0.AT3")) pbp_index = 5;
    int fd = pgm_open_ro(path);
    if (fd < 0) return 0;
    uint8_t hdr[40];
    int ok = 0, out = -1;
    if (pgm_read_fd(fd, hdr, sizeof(hdr)) != (long)sizeof(hdr)) goto done;

    if (hdr[0] == 0 && hdr[1] == 'P' && hdr[2] == 'B' && hdr[3] == 'P') {
        if (pbp_index < 0) goto done;
        uint32_t a = pgm_le32(hdr + 8 + pbp_index * 4), b = pgm_le32(hdr + 12 + pbp_index * 4);
        if (b <= a || b - a > PGM_ASSET_MAX || pgm_seek_fd(fd, a) != 0) goto done;
        if (!out_path) { ok = 1; goto done; }  /* only asked whether it exists */
        out = (int)sc3(5, (long)out_path, 01101, 0600);
        if (out < 0) goto done;
        unsigned left = b - a;
        while (left) {
            unsigned chunk = left > PGM_RAW_CAP ? PGM_RAW_CAP : left;
            if (pgm_read_fd(fd, pgm_raw_buf, chunk) != (long)chunk || !pgm_write_all(out, pgm_raw_buf, chunk)) goto done;
            left -= chunk;
        }
        ok = 1;
        goto done;
    }

    pgm_disc_t d = { .fd = fd };
    if (hdr[0] == 'C' && hdr[1] == 'I' && hdr[2] == 'S' && hdr[3] == 'O') {
        uint64_t total = (uint64_t)pgm_le32(hdr + 8) | ((uint64_t)pgm_le32(hdr + 12) << 32);
        if (pgm_le32(hdr + 16) != 2048 || total < 2048 * 17) goto done;
        d.is_cso = 1;
        d.cso_blocks = (uint32_t)(total / 2048ULL);
        d.cso_align = hdr[21];
    }
    static uint8_t sec[2048];
    if (!pgm_read_sector(&d, 16, sec) || sec[0] != 1 || sec[1] != 'C') goto done;
    uint32_t root_lba = pgm_le32(sec + 158), root_sz = pgm_le32(sec + 166);
    uint32_t glba, gsz, flba, fsz;
    if (!pgm_iso_find(&d, root_lba, root_sz, "PSP_GAME", &glba, &gsz) ||
        !pgm_iso_find(&d, glba, gsz, name, &flba, &fsz) || !fsz || fsz > PGM_ASSET_MAX) goto done;
    if (!out_path) { ok = 1; goto done; }
    out = (int)sc3(5, (long)out_path, 01101, 0600);
    if (out < 0) goto done;
    for (uint32_t done_b = 0, s = 0; done_b < fsz; s++) {
        if (!pgm_read_sector(&d, flba + s, sec)) goto done;
        unsigned chunk = fsz - done_b > 2048 ? 2048 : fsz - done_b;
        if (!pgm_write_all(out, sec, chunk)) goto done;
        done_b += chunk;
    }
    ok = 1;
done:
    if (out >= 0) { sc1(6, out); if (!ok) sc1(10, (long)out_path); }
    (void)0;
    pgm_close_fd(fd);
    return ok;
}

#endif
