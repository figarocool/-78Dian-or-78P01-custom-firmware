#ifndef WA_JPEG_ENC_H
#define WA_JPEG_ENC_H
/* Small baseline JPEG encoder (v406): RGB565 -> JFIF, YCbCr 4:4:4, standard
 * Annex K Huffman and quantisation tables, integer DCT, no malloc, no float.
 * Used for the WhatsApp profile photo (640x640). */
#include <stdint.h>

/* quant table 0, quality 50 = Annex K, zigzag order */
static const uint8_t wje_q0[64] = {16, 11, 12, 14, 12, 10, 16, 14, 13, 14, 18, 17, 16, 19, 24, 40, 26, 24, 22, 22, 24, 49, 35, 37, 29, 40, 58, 51, 61, 60, 57, 51, 56, 55, 64, 72, 92, 78, 64, 68, 87, 69, 55, 56, 80, 109, 81, 87, 95, 98, 103, 104, 103, 62, 77, 113, 121, 112, 100, 120, 92, 101, 103, 99};
/* quant table 1, quality 50 = Annex K, zigzag order */
static const uint8_t wje_q1[64] = {17, 18, 18, 24, 21, 24, 47, 26, 26, 47, 99, 66, 56, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
static const uint8_t wje_dc0_bits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t wje_dc0_vals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t wje_ac0_bits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125};
static const uint8_t wje_ac0_vals[162] = {1, 2, 3, 0, 4, 17, 5, 18, 33, 49, 65, 6, 19, 81, 97, 7, 34, 113, 20, 50, 129, 145, 161, 8, 35, 66, 177, 193, 21, 82, 209, 240, 36, 51, 98, 114, 130, 9, 10, 22, 23, 24, 25, 26, 37, 38, 39, 40, 41, 42, 52, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250};
static const uint8_t wje_dc1_bits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
static const uint8_t wje_dc1_vals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const uint8_t wje_ac1_bits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119};
static const uint8_t wje_ac1_vals[162] = {0, 1, 2, 3, 17, 4, 5, 33, 49, 6, 18, 65, 81, 7, 97, 113, 19, 34, 50, 129, 8, 20, 66, 145, 161, 177, 193, 9, 35, 51, 82, 240, 21, 98, 114, 209, 10, 22, 36, 52, 225, 37, 241, 23, 24, 25, 26, 38, 39, 40, 41, 42, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 130, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 226, 227, 228, 229, 230, 231, 232, 233, 234, 242, 243, 244, 245, 246, 247, 248, 249, 250};
static const uint8_t wje_zigzag[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};  /* zigzag index -> natural index */
static const int16_t wje_cos[8][8] = {{2896, 2896, 2896, 2896, 2896, 2896, 2896, 2896}, {4017, 3406, 2276, 799, -799, -2276, -3406, -4017}, {3784, 1567, -1567, -3784, -3784, -1567, 1567, 3784}, {3406, -799, -4017, -2276, 2276, 4017, 799, -3406}, {2896, -2896, -2896, 2896, 2896, -2896, -2896, 2896}, {2276, -4017, 799, 3406, -3406, -799, 4017, -2276}, {1567, -3784, 3784, -1567, -1567, 3784, -3784, 1567}, {799, -2276, 3406, -4017, 4017, -3406, 2276, -799}};  /* c(u) cos((2x+1)u pi/16) * 8192 */

typedef struct {
    uint8_t *out;
    uint32_t cap, pos;
    uint32_t bits; int nbits;
    int error;
    uint16_t code[4][256]; uint8_t len[4][256];   /* dc0 ac0 dc1 ac1 */
    uint8_t q[2][64];                              /* zigzag order */
} wje_t;

static void wje_byte(wje_t *e, uint8_t b) { if (e->pos < e->cap) e->out[e->pos++] = b; else e->error = 1; }
static void wje_word(wje_t *e, uint16_t w) { wje_byte(e, (uint8_t)(w >> 8)); wje_byte(e, (uint8_t)w); }
static void wje_put(wje_t *e, uint32_t code, int n) {
    e->bits = (e->bits << n) | (code & ((1u << n) - 1u));
    e->nbits += n;
    while (e->nbits >= 8) {
        uint8_t b = (uint8_t)(e->bits >> (e->nbits - 8));
        wje_byte(e, b);
        if (b == 0xFFu) wje_byte(e, 0);   /* byte stuffing */
        e->nbits -= 8;
    }
}
static void wje_huff(wje_t *e, int t, const uint8_t *bits, const uint8_t *vals) {
    uint32_t code = 0; int k = 0;
    for (int l = 1; l <= 16; l++) {
        for (int i = 0; i < bits[l - 1]; i++, k++) { e->code[t][vals[k]] = (uint16_t)code; e->len[t][vals[k]] = (uint8_t)l; code++; }
        code <<= 1;
    }
}
static void wje_dht(wje_t *e, uint8_t id, const uint8_t *bits, const uint8_t *vals) {
    int n = 0; for (int i = 0; i < 16; i++) n += bits[i];
    wje_byte(e, 0xFF); wje_byte(e, 0xC4); wje_word(e, (uint16_t)(3 + 16 + n)); wje_byte(e, id);
    for (int i = 0; i < 16; i++) wje_byte(e, bits[i]);
    for (int i = 0; i < n; i++) wje_byte(e, vals[i]);
}
static int wje_cat(int v) { int a = v < 0 ? -v : v, n = 0; while (a) { n++; a >>= 1; } return n; }

/* blk: 64 samples (natural order, level-shifted). Returns new DC predictor. */
static int wje_block(wje_t *e, const int16_t *blk, int qi, int dct, int act, int pred) {
    int32_t tmp[64];
    for (int y = 0; y < 8; y++)
        for (int u = 0; u < 8; u++) {
            int32_t s = 0;
            for (int x = 0; x < 8; x++) s += (int32_t)wje_cos[u][x] * blk[y * 8 + x];
            tmp[y * 8 + u] = (s + (1 << 10)) >> 11;            /* scale x4 */
        }
    int zz[64];
    for (int k = 0; k < 64; k++) {
        int n = wje_zigzag[k], v = n >> 3, u = n & 7;
        int32_t s = 0;
        for (int y = 0; y < 8; y++) s += (int32_t)wje_cos[v][y] * tmp[y * 8 + u];
        int32_t c = (s + (1 << 12)) >> 13;                     /* coefficient x4 */
        int32_t qd = (int32_t)e->q[qi][k] * 4;
        zz[k] = c >= 0 ? (int)((c + qd / 2) / qd) : -(int)((-c + qd / 2) / qd);
    }
    int diff = zz[0] - pred, n = wje_cat(diff);
    wje_put(e, e->code[dct][n], e->len[dct][n]);
    if (n) wje_put(e, (uint32_t)(diff < 0 ? diff - 1 : diff), n);
    int run = 0;
    for (int k = 1; k < 64; k++) {
        if (!zz[k]) { run++; continue; }
        while (run > 15) { wje_put(e, e->code[act][0xF0], e->len[act][0xF0]); run -= 16; }
        n = wje_cat(zz[k]);
        int sym = (run << 4) | n;
        wje_put(e, e->code[act][sym], e->len[act][sym]);
        wje_put(e, (uint32_t)(zz[k] < 0 ? zz[k] - 1 : zz[k]), n);
        run = 0;
    }
    if (run) wje_put(e, e->code[act][0], e->len[act][0]);    /* EOB */
    return zz[0];
}

/* Encode w x h RGB565 pixels. Returns the JPEG size, or -1 if out does not fit. */
static int wje_encode(wje_t *e, const uint16_t *px, int w, int h, int quality, uint8_t *out, uint32_t cap) {
    uint8_t *z = (uint8_t *)e; for (uint32_t i = 0; i < sizeof(*e); i++) z[i] = 0;
    e->out = out; e->cap = cap;
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    int scale = quality < 50 ? 5000 / quality : 200 - 2 * quality;
    for (int k = 0; k < 64; k++) {
        int a = (wje_q0[k] * scale + 50) / 100, b = (wje_q1[k] * scale + 50) / 100;
        e->q[0][k] = (uint8_t)(a < 1 ? 1 : a > 255 ? 255 : a);
        e->q[1][k] = (uint8_t)(b < 1 ? 1 : b > 255 ? 255 : b);
    }
    wje_huff(e, 0, wje_dc0_bits, wje_dc0_vals); wje_huff(e, 1, wje_ac0_bits, wje_ac0_vals);
    wje_huff(e, 2, wje_dc1_bits, wje_dc1_vals); wje_huff(e, 3, wje_ac1_bits, wje_ac1_vals);
    static const uint8_t jfif[18] = {0xFF,0xE0,0,16,'J','F','I','F',0,1,1,0,0,1,0,1,0,0};
    wje_byte(e, 0xFF); wje_byte(e, 0xD8);
    for (int i = 0; i < 18; i++) wje_byte(e, jfif[i]);
    for (int t = 0; t < 2; t++) {
        wje_byte(e, 0xFF); wje_byte(e, 0xDB); wje_word(e, 67); wje_byte(e, (uint8_t)t);
        for (int k = 0; k < 64; k++) wje_byte(e, e->q[t][k]);
    }
    wje_byte(e, 0xFF); wje_byte(e, 0xC0); wje_word(e, 17); wje_byte(e, 8);
    wje_word(e, (uint16_t)h); wje_word(e, (uint16_t)w); wje_byte(e, 3);
    for (int c = 0; c < 3; c++) { wje_byte(e, (uint8_t)(c + 1)); wje_byte(e, 0x11); wje_byte(e, c ? 1 : 0); }
    wje_dht(e, 0x00, wje_dc0_bits, wje_dc0_vals); wje_dht(e, 0x10, wje_ac0_bits, wje_ac0_vals);
    wje_dht(e, 0x01, wje_dc1_bits, wje_dc1_vals); wje_dht(e, 0x11, wje_ac1_bits, wje_ac1_vals);
    static const uint8_t sos[14] = {0xFF,0xDA,0,12,3,1,0x00,2,0x11,3,0x11,0,63,0};
    for (int i = 0; i < 14; i++) wje_byte(e, sos[i]);
    int py = 0, pcb = 0, pcr = 0;
    int16_t by[64], bcb[64], bcr[64];
    for (int my = 0; my < h; my += 8)
        for (int mx = 0; mx < w; mx += 8) {
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    int sx = mx + x < w ? mx + x : w - 1, sy = my + y < h ? my + y : h - 1;
                    uint16_t p = px[sy * w + sx];
                    int r = ((p >> 11) & 31) * 255 / 31, g = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
                    /* JFIF YCbCr, x65536 */
                    by[y * 8 + x]  = (int16_t)(((19595 * r + 38470 * g + 7471 * b + 32768) >> 16) - 128);
                    bcb[y * 8 + x] = (int16_t)((-11059 * r - 21709 * g + 32768 * b + 32768) >> 16);
                    bcr[y * 8 + x] = (int16_t)((32768 * r - 27439 * g - 5329 * b + 32768) >> 16);
                }
            py = wje_block(e, by, 0, 0, 1, py);
            pcb = wje_block(e, bcb, 1, 2, 3, pcb);
            pcr = wje_block(e, bcr, 1, 2, 3, pcr);
            if (e->error) return -1;
        }
    if (e->nbits) wje_put(e, 0x7Fu, 8 - e->nbits);   /* pad with 1 bits */
    wje_byte(e, 0xFF); wje_byte(e, 0xD9);
    return e->error ? -1 : (int)e->pos;
}

#endif
