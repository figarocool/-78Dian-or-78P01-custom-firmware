/*
 * tg_jpeg.h - Freestanding Baseline JPEG decoder -> RGB565 (zero malloc, zero float)
 * Ottimizzato per miniature/foto Telegram su Unisoc UMS9117 (ARM Cortex-R5, 240x320).
 * Supporta SOF0 (8-bit baseline), 1 o 3 componenti (Grayscale, YCbCr 4:4:4, 4:2:2, 4:2:0).
 */
#ifndef TG_JPEG_H
#define TG_JPEG_H

#include <stdint.h>

typedef struct {
    uint8_t  bits[16];
    uint8_t  hval[256];
    uint16_t mincode[17];
    int32_t  maxcode[17];
    uint16_t valptr[17];
    uint8_t  valid;
} tgj_huff_t;

typedef struct {
    uint8_t id, hs, vs, qt, td, ta;
    int16_t dc_pred;
} tgj_comp_t;

typedef struct {
    const uint8_t *data;
    uint32_t len, pos;
    uint32_t bitbuf;
    int      bitcnt;
    uint16_t width, height;
    uint8_t  ncomp, max_hs, max_vs;
    uint16_t restart_interval;
    uint16_t qt[4][64];
    tgj_huff_t huff[2][4]; /* [0=DC, 1=AC][id 0..3] */
    tgj_comp_t comp[3];
    /* MCU working block (max 16x16 per component) */
    uint8_t  mcu_y[256], mcu_cb[256], mcu_cr[256];
} tgj_ctx_t;

static const uint8_t tgj_zz[64] = {
     0, 1, 8,16, 9, 2, 3,10,
    17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34,
    27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,
    29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46,
    53,60,61,54,47,55,62,63
};

static inline uint8_t tgj_clamp8(int32_t v) {
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static void tgj_huff_build(tgj_huff_t *h) {
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        h->mincode[l] = (uint16_t)code;
        h->valptr[l] = (uint16_t)k;
        int cnt = h->bits[l - 1];
        if (cnt > 0) {
            h->maxcode[l] = code + cnt - 1;
            code += cnt;
            k += cnt;
        } else {
            h->maxcode[l] = -1;
        }
        code <<= 1;
    }
    h->valid = 1;
}

static inline void tgj_fill_bits(tgj_ctx_t *j) {
    while (j->bitcnt <= 24) {
        uint8_t b = 0;
        if (j->pos < j->len) {
            b = j->data[j->pos++];
            if (b == 0xFFu) {
                while (j->pos < j->len && j->data[j->pos] == 0xFFu) j->pos++;
                if (j->pos < j->len) {
                    uint8_t nxt = j->data[j->pos++];
                    if (nxt != 0x00u) {
                        /* Marker hit inside entropy stream -> step back & pad 0 */
                        j->pos -= 2;
                        b = 0;
                    }
                }
            }
        }
        j->bitbuf = (j->bitbuf << 8) | b;
        j->bitcnt += 8;
    }
}

static inline uint32_t tgj_get_bits(tgj_ctx_t *j, int n) {
    if (n == 0) return 0;
    if (j->bitcnt < n) tgj_fill_bits(j);
    j->bitcnt -= n;
    return (j->bitbuf >> j->bitcnt) & ((1u << n) - 1u);
}

static int tgj_huff_decode(tgj_ctx_t *j, const tgj_huff_t *h) {
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = (code << 1) | (int)tgj_get_bits(j, 1);
        if (code <= h->maxcode[l]) {
            int idx = (int)h->valptr[l] + (code - (int)h->mincode[l]);
            return h->hval[idx & 0xFF];
        }
    }
    return 0;
}

static inline int32_t tgj_extend(uint32_t v, int bits) {
    if (bits == 0) return 0;
    uint32_t half = 1u << (bits - 1);
    if (v < half) return (int32_t)v - (int32_t)((1u << bits) - 1u);
    return (int32_t)v;
}

/* Fast integer AAN/Loeffler 1D+1D 8x8 IDCT (fixed-point 12-bit) */
static void tgj_idct_8x8(const int32_t in[64], uint8_t *out, int stride) {
    int32_t tmp[64];
    /* Columns */
    for (int i = 0; i < 8; i++) {
        int32_t s0 = in[i + 0], s1 = in[i + 8], s2 = in[i + 16], s3 = in[i + 24];
        int32_t s4 = in[i + 32], s5 = in[i + 40], s6 = in[i + 48], s7 = in[i + 56];
        if ((s1 | s2 | s3 | s4 | s5 | s6 | s7) == 0) {
            int32_t dc = s0 << 2;
            for (int r = 0; r < 8; r++) tmp[r * 8 + i] = dc;
            continue;
        }
        int32_t p2 = s2, p3 = s6;
        int32_t p1 = (p2 + p3) * 2217;
        int32_t t2 = p1 + p3 * (-7567);
        int32_t t3 = p1 + p2 * 3135;
        p2 = s0; p3 = s4;
        int32_t t0 = (p2 + p3) << 12;
        int32_t t1 = (p2 - p3) << 12;
        int32_t x0 = t0 + t3 + 512;
        int32_t x3 = t0 - t3 + 512;
        int32_t x1 = t1 + t2 + 512;
        int32_t x2 = t1 - t2 + 512;

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int32_t p4 = t1 + t3;
        p1 = t0 + t3; p2 = t1 + t2;
        int32_t p5 = (p3 + p4) * 4816;
        t0 *= 1223; t1 *= 8410; t2 *= 12586; t3 *= 6149;
        p1 = p5 + p1 * (-3685);
        p2 = p5 + p2 * (-10497);
        p3 *= (-8034);
        p4 *= (-1597);
        t3 += p1 + p4;
        t2 += p2 + p3;
        t1 += p2 + p4;
        t0 += p1 + p3;

        tmp[0*8+i] = (x0 + t3) >> 10; tmp[7*8+i] = (x0 - t3) >> 10;
        tmp[1*8+i] = (x1 + t2) >> 10; tmp[6*8+i] = (x1 - t2) >> 10;
        tmp[2*8+i] = (x2 + t1) >> 10; tmp[5*8+i] = (x2 - t1) >> 10;
        tmp[3*8+i] = (x3 + t0) >> 10; tmp[4*8+i] = (x3 - t0) >> 10;
    }
    /* Rows */
    for (int r = 0; r < 8; r++) {
        const int32_t *row = tmp + r * 8;
        uint8_t *dst = out + r * stride;
        int32_t s0 = row[0], s1 = row[1], s2 = row[2], s3 = row[3];
        int32_t s4 = row[4], s5 = row[5], s6 = row[6], s7 = row[7];
        if ((s1 | s2 | s3 | s4 | s5 | s6 | s7) == 0) {
            uint8_t dc = tgj_clamp8(((s0 + 16) >> 5) + 128);
            for (int c = 0; c < 8; c++) dst[c] = dc;
            continue;
        }
        int32_t p2 = s2, p3 = s6;
        int32_t p1 = (p2 + p3) * 2217;
        int32_t t2 = p1 + p3 * (-7567);
        int32_t t3 = p1 + p2 * 3135;
        int32_t t0 = (s0 + s4) << 12;
        int32_t t1 = (s0 - s4) << 12;
        int32_t x0 = t0 + t3 + 65536 + (128 << 17);
        int32_t x3 = t0 - t3 + 65536 + (128 << 17);
        int32_t x1 = t1 + t2 + 65536 + (128 << 17);
        int32_t x2 = t1 - t2 + 65536 + (128 << 17);

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int32_t p4 = t1 + t3;
        p1 = t0 + t3; p2 = t1 + t2;
        int32_t p5 = (p3 + p4) * 4816;
        t0 *= 1223; t1 *= 8410; t2 *= 12586; t3 *= 6149;
        p1 = p5 + p1 * (-3685);
        p2 = p5 + p2 * (-10497);
        p3 *= (-8034);
        p4 *= (-1597);
        t3 += p1 + p4;
        t2 += p2 + p3;
        t1 += p2 + p4;
        t0 += p1 + p3;

        dst[0] = tgj_clamp8((x0 + t3) >> 17); dst[7] = tgj_clamp8((x0 - t3) >> 17);
        dst[1] = tgj_clamp8((x1 + t2) >> 17); dst[6] = tgj_clamp8((x1 - t2) >> 17);
        dst[2] = tgj_clamp8((x2 + t1) >> 17); dst[5] = tgj_clamp8((x2 - t1) >> 17);
        dst[3] = tgj_clamp8((x3 + t0) >> 17); dst[4] = tgj_clamp8((x3 - t0) >> 17);
    }
}

static int tgj_decode_block(tgj_ctx_t *j, int ci, uint8_t *out, int stride) {
    int32_t blk[64];
    for (int i = 0; i < 64; i++) blk[i] = 0;
    tgj_comp_t *c = &j->comp[ci];
    const uint16_t *qt = j->qt[c->qt & 3];
    const tgj_huff_t *hdc = &j->huff[0][c->td & 3];
    const tgj_huff_t *hac = &j->huff[1][c->ta & 3];
    if (!hdc->valid || !hac->valid) return -1;

    int s = tgj_huff_decode(j, hdc);
    int32_t diff = s ? tgj_extend(tgj_get_bits(j, s), s) : 0;
    c->dc_pred = (int16_t)(c->dc_pred + diff);
    blk[0] = (int32_t)c->dc_pred * (int32_t)qt[0];

    int k = 1;
    while (k < 64) {
        int rs = tgj_huff_decode(j, hac);
        if (rs == 0) break;
        int r = (rs >> 4) & 0xF;
        int sz = rs & 0xF;
        if (sz == 0) {
            if (r == 15) { k += 16; continue; }
            break;
        }
        k += r;
        if (k >= 64) break;
        int32_t val = tgj_extend(tgj_get_bits(j, sz), sz);
        blk[tgj_zz[k]] = val * (int32_t)qt[k];
        k++;
    }
    tgj_idct_8x8(blk, out, stride);
    return 0;
}

/* Decodifica un JPEG baseline direttamente dentro il framebuffer RGB565 (centrato in [dx,dy,dw,dh]).
 * Ritorna 0 su successo, <0 su errore. */
static int tg_jpeg_draw_rgb565(tgj_ctx_t *j, const uint8_t *jpg, uint32_t jpg_len,
                               uint16_t *fb, int fb_w, int fb_h,
                               int dx, int dy, int dw, int dh) {
    uint8_t *jp = (uint8_t *)j;
    for (uint32_t i = 0; i < sizeof(*j); i++) jp[i] = 0;
    j->data = jpg; j->len = jpg_len;
    if (jpg_len < 4 || jpg[0] != 0xFFu || jpg[1] != 0xD8u) return -1;
    j->pos = 2;

    int sos_found = 0;
    while (j->pos + 2 <= j->len) {
        if (j->data[j->pos++] != 0xFFu) continue;
        while (j->pos < j->len && j->data[j->pos] == 0xFFu) j->pos++;
        if (j->pos >= j->len) break;
        uint8_t m = j->data[j->pos++];
        if (m == 0xD9u) break; /* EOI */
        if (m == 0x01u || (m >= 0xD0u && m <= 0xD7u)) continue;
        if (j->pos + 2 > j->len) break;
        uint16_t seg_len = (uint16_t)((j->data[j->pos] << 8) | j->data[j->pos + 1]);
        if (seg_len < 2 || j->pos + seg_len > j->len) break;
        uint32_t seg_end = j->pos + seg_len;
        j->pos += 2;

        if (m == 0xDBu) { /* DQT */
            while (j->pos < seg_end) {
                uint8_t pq_tq = j->data[j->pos++];
                uint8_t pq = pq_tq >> 4, tq = pq_tq & 3;
                for (int i = 0; i < 64 && j->pos < seg_end; i++) {
                    if (pq == 0) j->qt[tq][i] = j->data[j->pos++];
                    else { j->qt[tq][i] = (uint16_t)((j->data[j->pos] << 8) | j->data[j->pos + 1]); j->pos += 2; }
                }
            }
        } else if (m == 0xC4u) { /* DHT */
            while (j->pos < seg_end) {
                uint8_t tc_th = j->data[j->pos++];
                uint8_t tc = (tc_th >> 4) & 1, th = tc_th & 3;
                tgj_huff_t *h = &j->huff[tc][th];
                int tot = 0;
                for (int i = 0; i < 16 && j->pos < seg_end; i++) { h->bits[i] = j->data[j->pos++]; tot += h->bits[i]; }
                for (int i = 0; i < tot && i < 256 && j->pos < seg_end; i++) h->hval[i] = j->data[j->pos++];
                tgj_huff_build(h);
            }
        } else if (m == 0xDDu) { /* DRI */
            if (j->pos + 2 <= seg_end) j->restart_interval = (uint16_t)((j->data[j->pos] << 8) | j->data[j->pos + 1]);
        } else if (m == 0xC0u) { /* SOF0 Baseline */
            if (j->pos + 6 > seg_end) return -2;
            uint8_t prec = j->data[j->pos++];
            if (prec != 8) return -3;
            j->height = (uint16_t)((j->data[j->pos] << 8) | j->data[j->pos + 1]); j->pos += 2;
            j->width  = (uint16_t)((j->data[j->pos] << 8) | j->data[j->pos + 1]); j->pos += 2;
            j->ncomp  = j->data[j->pos++];
            if (j->ncomp != 1 && j->ncomp != 3) return -4;
            j->max_hs = 1; j->max_vs = 1;
            for (int i = 0; i < j->ncomp; i++) {
                j->comp[i].id = j->data[j->pos++];
                uint8_t hv = j->data[j->pos++];
                j->comp[i].hs = (hv >> 4) & 0xF;
                j->comp[i].vs = hv & 0xF;
                j->comp[i].qt = j->data[j->pos++] & 3;
                if (j->comp[i].hs > j->max_hs) j->max_hs = j->comp[i].hs;
                if (j->comp[i].vs > j->max_vs) j->max_vs = j->comp[i].vs;
            }
            if (j->max_hs > 2 || j->max_vs > 2) return -5;
        } else if (m == 0xC2u) {
            return -6; /* Progressive not supported */
        } else if (m == 0xDAu) { /* SOS */
            uint8_t ns = j->data[j->pos++];
            for (int i = 0; i < ns && j->pos + 2 <= seg_end; i++) {
                uint8_t cs = j->data[j->pos++];
                uint8_t td_ta = j->data[j->pos++];
                for (int c = 0; c < j->ncomp; c++) {
                    if (j->comp[c].id == cs) {
                        j->comp[c].td = (td_ta >> 4) & 3;
                        j->comp[c].ta = td_ta & 3;
                    }
                }
            }
            j->pos = seg_end;
            sos_found = 1;
            break;
        }
        j->pos = seg_end;
    }
    if (!sos_found || j->width == 0 || j->height == 0) return -7;

    /* Calcola rettangolo di destinazione preservando le proporzioni */
    int out_w = dw, out_h = (int)((uint32_t)dw * j->height / j->width);
    if (out_h > dh) { out_h = dh; out_w = (int)((uint32_t)dh * j->width / j->height); }
    if (out_w < 1) out_w = 1;
    if (out_h < 1) out_h = 1;
    int ox = dx + (dw - out_w) / 2;
    int oy = dy + (dh - out_h) / 2;

    int mcu_w = j->max_hs * 8, mcu_h = j->max_vs * 8;
    int mcus_x = (j->width + mcu_w - 1) / mcu_w;
    int mcus_y = (j->height + mcu_h - 1) / mcu_h;
    int mcu_cnt = 0;

    for (int my = 0; my < mcus_y; my++) {
        for (int mx = 0; mx < mcus_x; mx++) {
            if (j->restart_interval && mcu_cnt > 0 && (mcu_cnt % j->restart_interval) == 0) {
                j->bitcnt = 0; j->bitbuf = 0;
                j->comp[0].dc_pred = 0; j->comp[1].dc_pred = 0; j->comp[2].dc_pred = 0;
                while (j->pos + 1 < j->len && !(j->data[j->pos] == 0xFFu && (j->data[j->pos + 1] & 0xF8u) == 0xD0u)) j->pos++;
                if (j->pos + 2 <= j->len) j->pos += 2;
            }
            mcu_cnt++;

            /* Decodifica tutti i blocchi 8x8 della MCU */
            for (int c = 0; c < j->ncomp; c++) {
                uint8_t *dst_c = (c == 0) ? j->mcu_y : (c == 1 ? j->mcu_cb : j->mcu_cr);
                int stride = j->comp[c].hs * 8;
                for (int vy = 0; vy < j->comp[c].vs; vy++) {
                    for (int hx = 0; hx < j->comp[c].hs; hx++) {
                        if (tgj_decode_block(j, c, dst_c + vy * 8 * stride + hx * 8, stride) < 0) return -8;
                    }
                }
            }

            /* Proietta i pixel di questa MCU nel framebuffer scalato */
            int x0 = mx * mcu_w, y0 = my * mcu_h;
            int dx0 = (int)((uint32_t)x0 * (uint32_t)out_w / j->width);
            int dx1 = (int)((uint32_t)(x0 + mcu_w) * (uint32_t)out_w / j->width);
            int dy0 = (int)((uint32_t)y0 * (uint32_t)out_h / j->height);
            int dy1 = (int)((uint32_t)(y0 + mcu_h) * (uint32_t)out_h / j->height);
            if (dx1 >= out_w) dx1 = out_w - 1;
            if (dy1 >= out_h) dy1 = out_h - 1;

            for (int py = dy0; py <= dy1; py++) {
                int sy = (int)((uint32_t)py * j->height / (uint32_t)out_h) - y0;
                if (sy < 0 || sy >= mcu_h) continue;
                int fby = oy + py;
                if (fby < 0 || fby >= fb_h) continue;
                for (int px = dx0; px <= dx1; px++) {
                    int sx = (int)((uint32_t)px * j->width / (uint32_t)out_w) - x0;
                    if (sx < 0 || sx >= mcu_w) continue;
                    int fbx = ox + px;
                    if (fbx < 0 || fbx >= fb_w) continue;

                    int Y = j->mcu_y[sy * mcu_w + sx];
                    int R = Y, G = Y, B = Y;
                    if (j->ncomp == 3) {
                        int c1x = sx * j->comp[1].hs / j->max_hs;
                        int c1y = sy * j->comp[1].vs / j->max_vs;
                        int c2x = sx * j->comp[2].hs / j->max_hs;
                        int c2y = sy * j->comp[2].vs / j->max_vs;
                        int Cb = (int)j->mcu_cb[c1y * (j->comp[1].hs * 8) + c1x] - 128;
                        int Cr = (int)j->mcu_cr[c2y * (j->comp[2].hs * 8) + c2x] - 128;
                        R = Y + ((359 * Cr) >> 8);
                        G = Y - ((88 * Cb + 183 * Cr) >> 8);
                        B = Y + ((454 * Cb) >> 8);
                        if (R < 0) R = 0; else if (R > 255) R = 255;
                        if (G < 0) G = 0; else if (G > 255) G = 255;
                        if (B < 0) B = 0; else if (B > 255) B = 255;
                    }
                    fb[fby * fb_w + fbx] = (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
                }
            }
        }
    }
    return 0;
}

#endif /* TG_JPEG_H */
