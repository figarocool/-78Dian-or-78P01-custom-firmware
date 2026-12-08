/*
 * z1010_qr.h - Generatore QR Code freestanding in C puro (zero malloc, Versioni 1..11, ECC-L, Byte mode)
 * Supporta fino a 271 byte -> perfetto per Telegram (tg://login?token=...) e WhatsApp (ref,pub,id,adv)!
 */
#ifndef Z1010_QR_H
#define Z1010_QR_H

#include <stdint.h>

#define QR_MAX_VER  11
#define QR_MAX_SIZE (17 + 4 * QR_MAX_VER) /* 61x61 */

typedef struct {
    uint8_t size;
    uint8_t modules[QR_MAX_SIZE * QR_MAX_SIZE]; /* 1 = nero, 0 = bianco */
    uint8_t is_func[QR_MAX_SIZE * QR_MAX_SIZE];
} z1010_qr_t;

/* Tabelle QR ECC-L per Versioni 1..11:
 * { total_codewords, ec_per_block, num_blocks_g1, data_cw_g1, num_blocks_g2, data_cw_g2 } */
typedef struct {
    uint16_t total_cw;
    uint8_t  ec_cw;
    uint8_t  b1, d1, b2, d2;
} qr_spec_t;

static const qr_spec_t qr_specs_l[11] = {
    {  26,  7, 1, 19, 0,  0 }, /* V1  (21x21, max 17 B) */
    {  44, 10, 1, 34, 0,  0 }, /* V2  (25x25, max 32 B) */
    {  70, 15, 1, 55, 0,  0 }, /* V3  (29x29, max 53 B) */
    { 100, 20, 1, 80, 0,  0 }, /* V4  (33x33, max 78 B) */
    { 134, 26, 1,108, 0,  0 }, /* V5  (37x37, max 106 B) */
    { 172, 18, 2, 68, 0,  0 }, /* V6  (41x41, max 134 B) */
    { 196, 20, 2, 78, 0,  0 }, /* V7  (45x45, max 154 B) */
    { 242, 24, 2, 97, 0,  0 }, /* V8  (49x49, max 192 B) */
    { 292, 30, 2,116, 0,  0 }, /* V9  (53x53, max 230 B) */
    { 346, 18, 2, 68, 2, 69 }, /* V10 (57x57, max 271 B) */
    { 404, 20, 4, 81, 0,  0 }, /* V11 (61x61, max 321 B) */
};

static const uint8_t qr_align_pos[11][4] = {
    {0, 0, 0, 0},       /* V1 */
    {6, 18, 0, 0},      /* V2 */
    {6, 22, 0, 0},      /* V3 */
    {6, 26, 0, 0},      /* V4 */
    {6, 30, 0, 0},      /* V5 */
    {6, 34, 0, 0},      /* V6 */
    {6, 22, 38, 0},     /* V7 */
    {6, 24, 42, 0},     /* V8 */
    {6, 26, 46, 0},     /* V9 */
    {6, 28, 50, 0},     /* V10 */
    {6, 30, 54, 0},     /* V11 */
};

static const uint32_t qr_ver_bits[5] = {
    0x07C94u, /* V7 */
    0x085BCu, /* V8 */
    0x09A99u, /* V9 */
    0x0A4D3u, /* V10 */
    0x0BBF6u, /* V11 */
};

static uint8_t qr_gf_mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1u) r ^= a;
        uint8_t hi = a & 0x80u;
        a <<= 1;
        if (hi) a ^= 0x1Du;
        b >>= 1;
    }
    return r;
}

static void qr_rs_gen(int deg, uint8_t *gen) {
    for (int i = 0; i < deg; i++) gen[i] = 0;
    gen[deg - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < deg; i++) {
        for (int j = 0; j < deg; j++) {
            gen[j] = qr_gf_mul(gen[j], root);
            if (j + 1 < deg) gen[j] ^= gen[j + 1];
        }
        root = qr_gf_mul(root, 2);
    }
}

static void qr_rs_rem(const uint8_t *data, int dlen, const uint8_t *gen, int deg, uint8_t *rem) {
    for (int i = 0; i < deg; i++) rem[i] = 0;
    for (int i = 0; i < dlen; i++) {
        uint8_t factor = data[i] ^ rem[0];
        for (int j = 0; j < deg - 1; j++) rem[j] = rem[j + 1];
        rem[deg - 1] = 0;
        for (int j = 0; j < deg; j++) rem[j] ^= qr_gf_mul(gen[j], factor);
    }
}

static inline void qr_set_func(z1010_qr_t *q, int x, int y, uint8_t v) {
    if (x >= 0 && y >= 0 && x < q->size && y < q->size) {
        q->modules[y * q->size + x] = v ? 1u : 0u;
        q->is_func[y * q->size + x] = 1u;
    }
}

static void qr_draw_finder(z1010_qr_t *q, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            int d = adx > ady ? adx : ady;
            qr_set_func(q, cx + dx, cy + dy, (d != 2 && d != 4) ? 1u : 0u);
        }
    }
}

static void qr_draw_align(z1010_qr_t *q, int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            int d = adx > ady ? adx : ady;
            qr_set_func(q, cx + dx, cy + dy, (d != 1) ? 1u : 0u);
        }
    }
}

static void qr_draw_format(z1010_qr_t *q, int mask) {
    /* ECC-L = 01 (bits 4..3), mask = bits 2..0 */
    uint32_t data = (1u << 3) | (uint32_t)(mask & 7);
    uint32_t rem = data;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    uint32_t bits = ((data << 10) | rem) ^ 0x5412u;
    int s = q->size;
    for (int i = 0; i <= 5; i++) qr_set_func(q, 8, i, (bits >> i) & 1u);
    qr_set_func(q, 8, 7, (bits >> 6) & 1u);
    qr_set_func(q, 8, 8, (bits >> 7) & 1u);
    qr_set_func(q, 7, 8, (bits >> 8) & 1u);
    for (int i = 9; i < 15; i++) qr_set_func(q, 14 - i, 8, (bits >> i) & 1u);
    for (int i = 0; i < 8; i++) qr_set_func(q, s - 1 - i, 8, (bits >> i) & 1u);
    for (int i = 8; i < 15; i++) qr_set_func(q, 8, s - 15 + i, (bits >> i) & 1u);
    qr_set_func(q, 8, s - 8, 1u);
}

/* Codifica una stringa di lunghezza len (1..321 byte) in QR ECC-L. Ritorna 0 su successo. */
static int z1010_qr_encode(z1010_qr_t *q, const uint8_t *text, int len) {
    int ver = 0;
    for (int v = 1; v <= QR_MAX_VER; v++) {
        const qr_spec_t *sp = &qr_specs_l[v - 1];
        int cap = sp->b1 * sp->d1 + sp->b2 * sp->d2;
        int hdr_bytes = (v <= 9) ? 2 : 3; /* 4-bit mode + 8/16-bit len + 4-bit term */
        if (len + hdr_bytes <= cap) { ver = v; break; }
    }
    if (ver == 0) return -1;

    const qr_spec_t *sp = &qr_specs_l[ver - 1];
    int total_data = sp->b1 * sp->d1 + sp->b2 * sp->d2;
    uint8_t dcw[340];
    for (int i = 0; i < total_data; i++) dcw[i] = 0;

    /* Bitstream: mode 0100 (byte), count (8 or 16 bits), payload, terminator */
    int bitpos = 0;
    #define QR_PUT_BITS(val, nbits) do { \
        for (int _b = (nbits) - 1; _b >= 0; _b--) { \
            if (((val) >> _b) & 1u) dcw[bitpos >> 3] |= (uint8_t)(1u << (7 - (bitpos & 7))); \
            bitpos++; \
        } \
    } while (0)
    QR_PUT_BITS(0x4u, 4);
    QR_PUT_BITS((uint32_t)len, ver <= 9 ? 8 : 16);
    for (int i = 0; i < len; i++) QR_PUT_BITS(text[i], 8);
    int rem_bits = total_data * 8 - bitpos;
    if (rem_bits > 4) rem_bits = 4;
    bitpos += rem_bits;
    while (bitpos & 7) bitpos++;
    int bytepos = bitpos >> 3;
    uint8_t pad = 0xECu;
    while (bytepos < total_data) { dcw[bytepos++] = pad; pad = (pad == 0xECu) ? 0x11u : 0xECu; }
    #undef QR_PUT_BITS

    /* Reed-Solomon ECC & interleaving */
    uint8_t gen[32], ecc[4][32];
    qr_rs_gen(sp->ec_cw, gen);
    int nblocks = sp->b1 + sp->b2;
    int boff[4], blen[4];
    int pos = 0;
    for (int b = 0; b < nblocks; b++) {
        boff[b] = pos;
        blen[b] = (b < sp->b1) ? sp->d1 : sp->d2;
        qr_rs_rem(dcw + pos, blen[b], gen, sp->ec_cw, ecc[b]);
        pos += blen[b];
    }
    uint8_t final_cw[420];
    int fcw = 0;
    int max_d = sp->b2 ? sp->d2 : sp->d1;
    for (int i = 0; i < max_d; i++) {
        for (int b = 0; b < nblocks; b++) {
            if (i < blen[b]) final_cw[fcw++] = dcw[boff[b] + i];
        }
    }
    for (int i = 0; i < sp->ec_cw; i++) {
        for (int b = 0; b < nblocks; b++) final_cw[fcw++] = ecc[b][i];
    }

    /* Setup matrice */
    int s = 17 + 4 * ver;
    q->size = (uint8_t)s;
    for (int i = 0; i < s * s; i++) { q->modules[i] = 0; q->is_func[i] = 0; }

    /* Timing patterns */
    for (int i = 0; i < s; i++) {
        qr_set_func(q, 6, i, (i & 1) == 0);
        qr_set_func(q, i, 6, (i & 1) == 0);
    }
    /* Finder patterns */
    qr_draw_finder(q, 3, 3);
    qr_draw_finder(q, s - 4, 3);
    qr_draw_finder(q, 3, s - 4);
    /* Alignment patterns (salta SOLO i 3 angoli dei finder, NON la timing line a x=6 o y=6!) */
    for (int i = 0; i < 4 && qr_align_pos[ver - 1][i]; i++) {
        for (int j = 0; j < 4 && qr_align_pos[ver - 1][j]; j++) {
            int ax = qr_align_pos[ver - 1][i], ay = qr_align_pos[ver - 1][j];
            if ((ax == 6 && ay == 6) || (ax == 6 && ay == s - 7) || (ax == s - 7 && ay == 6)) continue;
            qr_draw_align(q, ax, ay);
        }
    }
    /* Reserve format + version info */
    qr_draw_format(q, 0);
    if (ver >= 7) {
        uint32_t vb = qr_ver_bits[ver - 7];
        for (int i = 0; i < 18; i++) {
            uint8_t bit = (vb >> i) & 1u;
            int a = s - 11 + (i % 3), b = i / 3;
            qr_set_func(q, a, b, bit);
            qr_set_func(q, b, a, bit);
        }
    }

    /* Posiziona i bit dei codeword a zig-zag */
    int bi = 0, total_bits = fcw * 8;
    for (int right = s - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < s; vert++) {
            int y = (((right + 1) & 2) == 0) ? (s - 1 - vert) : vert;
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                if (!q->is_func[y * s + x]) {
                    uint8_t bit = 0;
                    if (bi < total_bits) bit = (final_cw[bi >> 3] >> (7 - (bi & 7))) & 1u;
                    /* Applica mask 0: (x + y) % 2 == 0 */
                    if (((x + y) & 1) == 0) bit ^= 1u;
                    q->modules[y * s + x] = bit;
                    bi++;
                }
            }
        }
    }
    qr_draw_format(q, 0);
    return 0;
}

#endif /* Z1010_QR_H */
