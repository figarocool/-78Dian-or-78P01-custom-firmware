/*
 * wa_jpeg_dc.h - Streaming 1/8-scale JPEG decoder for large photos.
 *
 * Reads the JPEG through a 2 KB buffer (callback), so memory use is about
 * 5 KB whatever the photo size. Each 8x8 block becomes one pixel from its DC
 * coefficient (the block average): a 1600x1200 photo gives 200x150, about
 * the size of the Z1010 screen, without any IDCT.
 * Supports baseline/extended (SOF0/SOF1) and progressive (SOF2: the first
 * DC scan is enough for 1/8 scale), 1 or 3 components, 4:4:4/4:2:2/4:2:0,
 * restart markers. Needs tg_jpeg.h (Huffman tables).
 */
#ifndef WA_JPEG_DC_H
#define WA_JPEG_DC_H

#include "tg_jpeg.h"

/* Returns bytes read (0 = end of file, < 0 = error). */
typedef int (*wjd_read_fn)(void *ctx, uint8_t *buf, uint32_t cap);

typedef struct {
    wjd_read_fn read;
    void *ctx;
    uint8_t buf[2048];
    uint32_t pos, len;
    int eof;
    uint32_t bitbuf;
    int bitcnt;
    int marker;              /* marker met inside entropy data (0 = none) */
    uint16_t width, height;
    uint8_t ncomp, max_hs, max_vs, progressive;
    uint16_t restart_interval;
    uint16_t q0[4];          /* DC quantizer of each table */
    tgj_huff_t huff[2][4];
    struct { uint8_t id, hs, vs, qt, td, ta; int32_t pred; } comp[3];
} wjd_ctx_t;

static int wjd_byte(wjd_ctx_t *j) {
    if (j->pos >= j->len) {
        if (j->eof) return -1;
        int n = j->read(j->ctx, j->buf, sizeof(j->buf));
        if (n <= 0) { j->eof = 1; return -1; }
        j->len = (uint32_t)n;
        j->pos = 0;
    }
    return j->buf[j->pos++];
}

static int wjd_u16(wjd_ctx_t *j) {
    int a = wjd_byte(j), b = wjd_byte(j);
    return (a < 0 || b < 0) ? -1 : ((a << 8) | b);
}

static int wjd_skip(wjd_ctx_t *j, int n) {
    while (n-- > 0) if (wjd_byte(j) < 0) return -1;
    return 0;
}

static void wjd_fill(wjd_ctx_t *j) {
    while (j->bitcnt <= 24) {
        int b = 0;
        if (!j->marker) {
            b = wjd_byte(j);
            if (b < 0) { b = 0; j->marker = 0xD9; }
            else if (b == 0xFF) {
                int n = wjd_byte(j);
                while (n == 0xFF) n = wjd_byte(j);
                if (n < 0) { j->marker = 0xD9; b = 0; }
                else if (n != 0) { j->marker = n; b = 0; }   /* real marker: pad with 0 */
            }
        }
        j->bitbuf = (j->bitbuf << 8) | (uint32_t)b;
        j->bitcnt += 8;
    }
}

static uint32_t wjd_bits(wjd_ctx_t *j, int n) {
    if (!n) return 0;
    if (j->bitcnt < n) wjd_fill(j);
    j->bitcnt -= n;
    return (j->bitbuf >> j->bitcnt) & ((1u << n) - 1u);
}

static int wjd_huff(wjd_ctx_t *j, const tgj_huff_t *h) {
    if (!h->valid) return -1;
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = (code << 1) | (int)wjd_bits(j, 1);
        if (code <= h->maxcode[l])
            return h->hval[((int)h->valptr[l] + code - (int)h->mincode[l]) & 0xFF];
    }
    return -1;
}

/* Restart marker: drop the remaining bits, find RSTn, reset predictors. */
static void wjd_restart(wjd_ctx_t *j) {
    j->bitcnt = 0;
    j->bitbuf = 0;
    if (j->marker >= 0xD0 && j->marker <= 0xD7) j->marker = 0;
    else if (!j->marker) {
        int b;
        while ((b = wjd_byte(j)) >= 0) {
            if (b != 0xFF) continue;
            int n = wjd_byte(j);
            while (n == 0xFF) n = wjd_byte(j);
            if (n >= 0xD0 && n <= 0xD7) break;
            if (n != 0) { j->marker = n; break; }
        }
    }
    for (int c = 0; c < 3; c++) j->comp[c].pred = 0;
}

/* DC of one block; baseline also skips the 63 AC coefficients. */
static int wjd_block_dc(wjd_ctx_t *j, int c, int al, int32_t *dc) {
    int t = wjd_huff(j, &j->huff[0][j->comp[c].td]);
    if (t < 0 || t > 16) return -1;
    int32_t diff = tgj_extend(wjd_bits(j, t), t);
    j->comp[c].pred += diff;
    *dc = j->comp[c].pred << al;
    if (j->progressive) return 0;
    const tgj_huff_t *ac = &j->huff[1][j->comp[c].ta];
    for (int k = 1; k < 64; k++) {
        int rs = wjd_huff(j, ac);
        if (rs < 0) return -1;
        int r = rs >> 4, s = rs & 15;
        if (!s) {
            if (r != 15) break;      /* EOB */
            k += 15;                 /* ZRL: 16 zeros */
        } else {
            k += r;
            (void)wjd_bits(j, s);
        }
    }
    return 0;
}

static inline int wjd_level(const wjd_ctx_t *j, int c, int32_t dc) {
    int32_t v = (dc * (int32_t)j->q0[j->comp[c].qt]) / 8 + 128;
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

static inline uint16_t wjd_rgb565(int y, int cb, int cr) {
    cb -= 128; cr -= 128;
    int r = y + ((359 * cr) >> 8), g = y - ((88 * cb + 183 * cr) >> 8), b = y + ((454 * cb) >> 8);
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

typedef struct {
    uint16_t *fb;
    int fb_w, fb_h, ox, oy, out_w, out_h, bw, bh;
} wjd_out_t;

/* Paint block (bx,by) of the 1/8 image into its scaled destination rect. */
static void wjd_put(const wjd_out_t *o, int bx, int by, uint16_t color) {
    if (bx >= o->bw || by >= o->bh) return;
    int x0 = bx * o->out_w / o->bw, x1 = (bx + 1) * o->out_w / o->bw;
    int y0 = by * o->out_h / o->bh, y1 = (by + 1) * o->out_h / o->bh;
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    for (int y = y0; y < y1 && y < o->out_h; y++) {
        int fy = o->oy + y;
        if (fy < 0 || fy >= o->fb_h) continue;
        for (int x = x0; x < x1 && x < o->out_w; x++) {
            int fx = o->ox + x;
            if (fx >= 0 && fx < o->fb_w) o->fb[fy * o->fb_w + fx] = color;
        }
    }
}

/* Decode the photo at 1/8 scale into fb, fitted (aspect kept) and centred in
 * the rectangle dx,dy,dw,dh. Returns 0 on success, < 0 on error. */
static int wjd_draw(wjd_ctx_t *j, uint16_t *fb, int fb_w, int fb_h,
                    int dx, int dy, int dw, int dh) {
    if (wjd_byte(j) != 0xFF || wjd_byte(j) != 0xD8) return -1;
    int have_frame = 0;
    for (;;) {
        int b = wjd_byte(j);
        if (b < 0) return -2;
        if (b != 0xFF) continue;
        int m = wjd_byte(j);
        while (m == 0xFF) m = wjd_byte(j);
        if (m < 0) return -2;
        if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (m == 0xD9) return -3;
        int len = wjd_u16(j);
        if (len < 2) return -4;
        len -= 2;
        if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            j->progressive = m == 0xC2;
            int prec = wjd_byte(j);
            int h = wjd_u16(j), w = wjd_u16(j), n = wjd_byte(j);
            if (prec != 8 || h <= 0 || w <= 0 || (n != 1 && n != 3)) return -5;
            j->height = (uint16_t)h; j->width = (uint16_t)w; j->ncomp = (uint8_t)n;
            j->max_hs = j->max_vs = 1;
            for (int c = 0; c < n; c++) {
                j->comp[c].id = (uint8_t)wjd_byte(j);
                int hv = wjd_byte(j);
                j->comp[c].hs = (uint8_t)((hv >> 4) & 15);
                j->comp[c].vs = (uint8_t)(hv & 15);
                j->comp[c].qt = (uint8_t)(wjd_byte(j) & 3);
                if (!j->comp[c].hs || !j->comp[c].vs) return -5;
                if (j->comp[c].hs > j->max_hs) j->max_hs = j->comp[c].hs;
                if (j->comp[c].vs > j->max_vs) j->max_vs = j->comp[c].vs;
            }
            if (j->max_hs > 2 || j->max_vs > 2) return -6;
            if (wjd_skip(j, len - 6 - 3 * n) < 0) return -2;
            have_frame = 1;
        } else if ((m >= 0xC3 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            return -7;                                /* lossless/arithmetic: unsupported */
        } else if (m == 0xC4) {
            while (len > 0) {
                int tcth = wjd_byte(j);
                if (tcth < 0) return -2;
                tgj_huff_t *h = &j->huff[(tcth >> 4) & 1][tcth & 3];
                int tot = 0;
                for (int i = 0; i < 16; i++) { h->bits[i] = (uint8_t)wjd_byte(j); tot += h->bits[i]; }
                if (tot > 256) return -8;
                for (int i = 0; i < tot; i++) h->hval[i] = (uint8_t)wjd_byte(j);
                tgj_huff_build(h);
                len -= 17 + tot;
            }
        } else if (m == 0xDB) {
            while (len > 0) {
                int pqtq = wjd_byte(j);
                if (pqtq < 0) return -2;
                int pq = pqtq >> 4, tq = pqtq & 3;
                int first = pq ? wjd_u16(j) : wjd_byte(j);
                j->q0[tq] = (uint16_t)(first < 1 ? 1 : first);
                if (wjd_skip(j, pq ? 126 : 63) < 0) return -2;
                len -= 1 + (pq ? 128 : 64);
            }
        } else if (m == 0xDD) {
            j->restart_interval = (uint16_t)wjd_u16(j);
            if (wjd_skip(j, len - 2) < 0) return -2;
        } else if (m == 0xDA) {
            if (!have_frame) return -9;
            int ns = wjd_byte(j);
            if (ns < 1 || ns > 3) return -9;
            int scan[3];
            for (int i = 0; i < ns; i++) {
                int cs = wjd_byte(j), tdta = wjd_byte(j);
                scan[i] = -1;
                for (int c = 0; c < j->ncomp; c++)
                    if (j->comp[c].id == cs) {
                        scan[i] = c;
                        j->comp[c].td = (uint8_t)((tdta >> 4) & 3);
                        j->comp[c].ta = (uint8_t)(tdta & 3);
                    }
                if (scan[i] < 0) return -9;
            }
            int ss = wjd_byte(j), se = wjd_byte(j), ahal = wjd_byte(j);
            if (j->progressive && (ss != 0 || (ahal >> 4) != 0)) return -10; /* need the first DC scan */
            (void)se;
            int al = j->progressive ? (ahal & 15) : 0;

            wjd_out_t o;
            o.fb = fb; o.fb_w = fb_w; o.fb_h = fb_h;
            o.bw = (j->width + 7) / 8; o.bh = (j->height + 7) / 8;
            o.out_w = dw; o.out_h = (int)((long)dw * j->height / j->width);
            if (o.out_h > dh) { o.out_h = dh; o.out_w = (int)((long)dh * j->width / j->height); }
            if (o.out_w < 1) o.out_w = 1;
            if (o.out_h < 1) o.out_h = 1;
            o.ox = dx + (dw - o.out_w) / 2;
            o.oy = dy + (dh - o.out_h) / 2;
            for (int c = 0; c < 3; c++) j->comp[c].pred = 0;
            j->bitcnt = 0; j->bitbuf = 0; j->marker = 0;

            if (ns == 1) {
                /* Non-interleaved scan: blocks of one component in raster order. */
                int c = scan[0];
                if (c != 0) return -11;
                int cw = ((j->width * j->comp[0].hs / j->max_hs) + 7) / 8;
                int ch = ((j->height * j->comp[0].vs / j->max_vs) + 7) / 8;
                long count = 0;
                for (int by = 0; by < ch; by++)
                    for (int bx = 0; bx < cw; bx++) {
                        if (j->restart_interval && count && !(count % j->restart_interval)) wjd_restart(j);
                        count++;
                        int32_t dc;
                        if (wjd_block_dc(j, 0, al, &dc) < 0) return -12;
                        int y = wjd_level(j, 0, dc);
                        wjd_put(&o, bx * j->max_hs / j->comp[0].hs, by * j->max_vs / j->comp[0].vs,
                                wjd_rgb565(y, 128, 128));
                    }
                return 0;
            }
            int mcus_x = (j->width + 8 * j->max_hs - 1) / (8 * j->max_hs);
            int mcus_y = (j->height + 8 * j->max_vs - 1) / (8 * j->max_vs);
            long count = 0;
            for (int my = 0; my < mcus_y; my++)
                for (int mx = 0; mx < mcus_x; mx++) {
                    if (j->restart_interval && count && !(count % j->restart_interval)) wjd_restart(j);
                    count++;
                    int lvl[3][4] = {{0}};
                    int present[3] = {0, 0, 0};
                    for (int i = 0; i < ns; i++) {
                        int c = scan[i];
                        present[c] = 1;
                        for (int v = 0; v < j->comp[c].vs; v++)
                            for (int h = 0; h < j->comp[c].hs; h++) {
                                int32_t dc;
                                if (wjd_block_dc(j, c, al, &dc) < 0) return -12;
                                lvl[c][v * 2 + h] = wjd_level(j, c, dc);
                            }
                    }
                    for (int v = 0; v < j->max_vs; v++)
                        for (int h = 0; h < j->max_hs; h++) {
                            int y = present[0] ? lvl[0][(v * j->comp[0].vs / j->max_vs) * 2 +
                                                         h * j->comp[0].hs / j->max_hs] : 128;
                            int cb = 128, cr = 128;
                            if (j->ncomp == 3) {
                                if (present[1]) cb = lvl[1][(v * j->comp[1].vs / j->max_vs) * 2 + h * j->comp[1].hs / j->max_hs];
                                if (present[2]) cr = lvl[2][(v * j->comp[2].vs / j->max_vs) * 2 + h * j->comp[2].hs / j->max_hs];
                            }
                            wjd_put(&o, mx * j->max_hs + h, my * j->max_vs + v, wjd_rgb565(y, cb, cr));
                        }
                }
            return 0;
        } else {
            if (wjd_skip(j, len) < 0) return -2;      /* APPn, COM, ... */
        }
    }
}

#endif /* WA_JPEG_DC_H */
