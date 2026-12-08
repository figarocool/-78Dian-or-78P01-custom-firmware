/*
 * wa_crypto_ext.h - Estensioni crittografiche & WABinary per WhatsApp Z1010 (freestanding C)
 * Include: SHA-512, XEdDSA (firma Curve25519 Signal/WhatsApp), AES-256-CBC, WABinary codec.
 */
#ifndef WA_CRYPTO_EXT_H
#define WA_CRYPTO_EXT_H

#include <stdint.h>

/* ---- SHA-512 (per XEdDSA / Ed25519) ------------------------------------ */
typedef struct {
    uint64_t h[8];
    uint8_t  buf[128];
    uint32_t bpos;
    uint64_t total;
} wa_sha512_t;

static const uint64_t wa_sha512_k[80] = {
    0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
    0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
    0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
    0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
};

static inline uint64_t wa_rotr64(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }

static void wa_sha512_blk(wa_sha512_t *c, const uint8_t b[128]) {
    uint64_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint64_t)b[8*i]<<56)|((uint64_t)b[8*i+1]<<48)|((uint64_t)b[8*i+2]<<40)|((uint64_t)b[8*i+3]<<32)|
               ((uint64_t)b[8*i+4]<<24)|((uint64_t)b[8*i+5]<<16)|((uint64_t)b[8*i+6]<<8)|b[8*i+7];
    }
    for (int i = 16; i < 80; i++) {
        uint64_t s0 = wa_rotr64(w[i-15],1)^wa_rotr64(w[i-15],8)^(w[i-15]>>7);
        uint64_t s1 = wa_rotr64(w[i-2],19)^wa_rotr64(w[i-2],61)^(w[i-2]>>6);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint64_t a=c->h[0],b1=c->h[1],cc=c->h[2],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],h=c->h[7];
    for (int i = 0; i < 80; i++) {
        uint64_t S1 = wa_rotr64(e,14)^wa_rotr64(e,18)^wa_rotr64(e,41);
        uint64_t ch = (e&f)^((~e)&g);
        uint64_t t1 = h + S1 + ch + wa_sha512_k[i] + w[i];
        uint64_t S0 = wa_rotr64(a,28)^wa_rotr64(a,34)^wa_rotr64(a,39);
        uint64_t maj = (a&b1)^(a&cc)^(b1&cc);
        uint64_t t2 = S0 + maj;
        h=g; g=f; f=e; e=d+t1; d=cc; cc=b1; b1=a; a=t1+t2;
    }
    c->h[0]+=a; c->h[1]+=b1; c->h[2]+=cc; c->h[3]+=d;
    c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}

static void wa_sha512_init(wa_sha512_t *c) {
    c->h[0]=0x6a09e667f3bcc908ULL; c->h[1]=0xbb67ae8584caa73bULL;
    c->h[2]=0x3c6ef372fe94f82bULL; c->h[3]=0xa54ff53a5f1d36f1ULL;
    c->h[4]=0x510e527fade682d1ULL; c->h[5]=0x9b05688c2b3e6c1fULL;
    c->h[6]=0x1f83d9abfb41bd6bULL; c->h[7]=0x5be0cd19137e2179ULL;
    c->bpos = 0; c->total = 0;
}

static void wa_sha512_upd(wa_sha512_t *c, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    c->total += len;
    while (len--) {
        c->buf[c->bpos++] = *p++;
        if (c->bpos == 128) { wa_sha512_blk(c, c->buf); c->bpos = 0; }
    }
}

static void wa_sha512_fin(wa_sha512_t *c, uint8_t out[64]) {
    uint64_t bits = c->total * 8ULL;
    c->buf[c->bpos++] = 0x80u;
    if (c->bpos > 112) { while (c->bpos < 128) c->buf[c->bpos++] = 0; wa_sha512_blk(c, c->buf); c->bpos = 0; }
    while (c->bpos < 120) c->buf[c->bpos++] = 0;
    for (int i = 7; i >= 0; i--) c->buf[c->bpos++] = (uint8_t)(bits >> (i * 8));
    wa_sha512_blk(c, c->buf);
    for (int i = 0; i < 8; i++)
        for (int j = 7; j >= 0; j--) out[i*8 + (7-j)] = (uint8_t)(c->h[i] >> (j * 8));
}

/* ---- Ed25519 / XEdDSA (Signal / WhatsApp Curve25519 Signing) ----------- */
/* Usa wa_gf (16 limbs x 16-bit) da wa_noise.h! */
typedef struct { wa_gf X, Y, Z, T; } wa_edpt_t;

static void wa_fe_0(wa_gf o) { for (int i = 0; i < 16; i++) o[i] = 0; }
static void wa_fe_1(wa_gf o) { wa_fe_0(o); o[0] = 1; }

/* d = -121665/121666 mod 2^255-19, 2*d */
static const uint8_t wa_ed_d2_bytes[32] = {
    0x59,0xf1,0xb2,0x26,0x94,0x9b,0xd6,0xeb,0x56,0xb1,0x83,0x82,0x9a,0x14,0xe0,0x00,
    0x30,0xd1,0xf3,0xee,0xf2,0x80,0x8e,0x19,0xe7,0xfc,0xdf,0x56,0xdc,0xd9,0x06,0x24
};
static const uint8_t wa_ed_bx_bytes[32] = {
    0x1a,0xd5,0x25,0x8f,0x60,0x2d,0x56,0xc9,0xb2,0xa7,0x25,0x95,0x60,0xc7,0x2c,0x69,
    0x5c,0xdc,0xd6,0xfd,0x31,0xe2,0xa4,0xc0,0xfe,0x53,0x6e,0xcd,0xd3,0x36,0x69,0x21
};
static const uint8_t wa_ed_by_bytes[32] = {
    0x58,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,
    0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66
};

static void wa_ed_add(wa_edpt_t *r, const wa_edpt_t *p, const wa_edpt_t *q) {
    wa_gf a, b, c, d, e, f, g, h, t0, t1, d2;
    wa_unpack25519(d2, wa_ed_d2_bytes);
    wa_Z(t0, p->Y, p->X); wa_Z(t1, q->Y, q->X); wa_M(a, t0, t1);
    wa_A(t0, p->Y, p->X); wa_A(t1, q->Y, q->X); wa_M(b, t0, t1);
    wa_M(t0, p->T, q->T); wa_M(c, t0, d2);
    wa_M(t0, p->Z, q->Z); wa_A(d, t0, t0);
    wa_Z(e, b, a); wa_Z(f, d, c); wa_A(g, d, c); wa_A(h, b, a);
    wa_M(r->X, e, f); wa_M(r->Y, g, h); wa_M(r->T, e, h); wa_M(r->Z, f, g);
}

static void wa_ed_scalarmult_base(wa_edpt_t *r, const uint8_t s[32]) {
    wa_edpt_t b, acc;
    wa_unpack25519(b.X, wa_ed_bx_bytes);
    wa_unpack25519(b.Y, wa_ed_by_bytes);
    wa_fe_1(b.Z);
    wa_M(b.T, b.X, b.Y);
    wa_fe_0(acc.X); wa_fe_1(acc.Y); wa_fe_1(acc.Z); wa_fe_0(acc.T);
    for (int i = 255; i >= 0; i--) {
        wa_ed_add(&acc, &acc, &acc);
        if ((s[i >> 3] >> (i & 7)) & 1u) wa_ed_add(&acc, &acc, &b);
    }
    *r = acc;
}

static void wa_ed_pack(uint8_t out[32], const wa_edpt_t *p) {
    wa_gf zi, x, y;
    uint8_t xb[32];
    wa_inv25519(zi, p->Z);
    wa_M(x, p->X, zi);
    wa_M(y, p->Y, zi);
    wa_pack25519(out, y);
    wa_pack25519(xb, x);
    out[31] ^= (uint8_t)((xb[0] & 1u) << 7);
}

/* Ordine del sottogruppo Ed25519 L = 2^252 + 27742317777372353535851937790883648493 */
static const uint8_t wa_ed_L[32] = {
    0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10
};

/* Riduzione scalare x (64 byte little-endian) mod L -> out (32 byte little-endian) */
static void wa_sc_reduce(uint8_t out[32], const uint8_t in[64]) {
    uint8_t x[65];
    for (int i = 0; i < 64; i++) x[i] = in[i];
    x[64] = 0;
    /* Divisione bit-a-bit semplice (512 step, zero errori, ~200us su ARM9!) */
    uint8_t rem[33];
    for (int i = 0; i < 33; i++) rem[i] = 0;
    for (int bit = 511; bit >= 0; bit--) {
        uint16_t carry = (x[bit >> 3] >> (bit & 7)) & 1u;
        for (int i = 0; i < 33; i++) {
            uint16_t v = ((uint16_t)rem[i] << 1) | carry;
            rem[i] = (uint8_t)(v & 0xFFu);
            carry = v >> 8;
        }
        /* Confronta rem >= L */
        int ge = 0;
        if (rem[32] > 0) ge = 1;
        else {
            ge = 1;
            for (int i = 31; i >= 0; i--) {
                if (rem[i] > wa_ed_L[i]) { ge = 1; break; }
                if (rem[i] < wa_ed_L[i]) { ge = 0; break; }
            }
        }
        if (ge) {
            int16_t borrow = 0;
            for (int i = 0; i < 32; i++) {
                int16_t d = (int16_t)rem[i] - (int16_t)wa_ed_L[i] - borrow;
                if (d < 0) { d += 256; borrow = 1; } else borrow = 0;
                rem[i] = (uint8_t)d;
            }
            rem[32] = (uint8_t)(rem[32] - borrow);
        }
    }
    for (int i = 0; i < 32; i++) out[i] = rem[i];
}

/* out = (a * b + c) mod L */
static void wa_sc_muladd(uint8_t out[32], const uint8_t a[32], const uint8_t b[32], const uint8_t c[32]) {
    uint8_t prod[64];
    for (int i = 0; i < 64; i++) prod[i] = 0;
    for (int i = 0; i < 32; i++) {
        uint32_t carry = 0;
        for (int j = 0; j < 32; j++) {
            uint32_t v = (uint32_t)prod[i + j] + (uint32_t)a[i] * (uint32_t)b[j] + carry;
            prod[i + j] = (uint8_t)(v & 0xFFu);
            carry = v >> 8;
        }
        prod[i + 32] = (uint8_t)(prod[i + 32] + carry);
    }
    uint32_t carry = 0;
    for (int i = 0; i < 32; i++) {
        uint32_t v = (uint32_t)prod[i] + (uint32_t)c[i] + carry;
        prod[i] = (uint8_t)(v & 0xFFu);
        carry = v >> 8;
    }
    for (int i = 32; i < 64 && carry; i++) {
        uint32_t v = (uint32_t)prod[i] + carry;
        prod[i] = (uint8_t)(v & 0xFFu);
        carry = v >> 8;
    }
    wa_sc_reduce(out, prod);
}

/* XEdDSA_Sign (Signal specification): firma msg con chiave privata Curve25519 */
static void wa_xeddsa_sign(uint8_t sig[64], const uint8_t priv[32],
                           const uint8_t *msg, uint32_t mlen, const uint8_t rnd64[64]) {
    uint8_t a64[64], a[32];
    for (int i = 0; i < 64; i++) a64[i] = 0;
    for (int i = 0; i < 32; i++) a64[i] = priv[i];
    a64[0] &= 248; a64[31] &= 127; a64[31] |= 64;
    wa_sc_reduce(a, a64);

    wa_edpt_t A_pt;
    uint8_t A[32];
    wa_ed_scalarmult_base(&A_pt, a);
    wa_ed_pack(A, &A_pt);

    /* Se bit segno di A e' 1, a = L - a e azzera bit segno di A */
    if (A[31] & 0x80u) {
        int16_t borrow = 0;
        for (int i = 0; i < 32; i++) {
            int16_t d = (int16_t)wa_ed_L[i] - (int16_t)a[i] - borrow;
            if (d < 0) { d += 256; borrow = 1; } else borrow = 0;
            a[i] = (uint8_t)d;
        }
        A[31] &= 0x7Fu;
    }

    /* r = SHA512(prefix_1 || a || msg || rnd64) mod L, prefix_1 = 0xFE || 31x0xFF */
    uint8_t pfx[32];
    pfx[0] = 0xFEu;
    for (int i = 1; i < 32; i++) pfx[i] = 0xFFu;
    wa_sha512_t sh;
    uint8_t h64[64], r[32], h[32], s[32], R[32];
    wa_sha512_init(&sh);
    wa_sha512_upd(&sh, pfx, 32);
    wa_sha512_upd(&sh, a, 32);
    wa_sha512_upd(&sh, msg, mlen);
    wa_sha512_upd(&sh, rnd64, 64);
    wa_sha512_fin(&sh, h64);
    wa_sc_reduce(r, h64);

    wa_edpt_t R_pt;
    wa_ed_scalarmult_base(&R_pt, r);
    wa_ed_pack(R, &R_pt);

    wa_sha512_init(&sh);
    wa_sha512_upd(&sh, R, 32);
    wa_sha512_upd(&sh, A, 32);
    wa_sha512_upd(&sh, msg, mlen);
    wa_sha512_fin(&sh, h64);
    wa_sc_reduce(h, h64);

    wa_sc_muladd(s, h, a, r);
    for (int i = 0; i < 32; i++) sig[i] = R[i];
    for (int i = 0; i < 32; i++) sig[32 + i] = s[i];
}

/* ---- WABinary Encoder (nodi compatti per iq/ack/presence/message) ------ */
/* Token single-byte ufficiali WhatsApp Multi-Device */
#define WA_TOK_LIST_EMPTY   0x00u
#define WA_TOK_DICT_0       0xECu
#define WA_TOK_JID_PAIR     0xFAu
#define WA_TOK_BINARY_8     0xFCu
#define WA_TOK_BINARY_20    0xFDu
#define WA_TOK_LIST_8       0xF8u
#define WA_TOK_LIST_16      0xF9u

/* Indici single-byte dictionary ufficiali WhatsApp MD (verificati da Baileys constants.ts) */
static uint8_t wa_find_token(const char *s) {
    static const struct { const char *str; uint8_t tok; } dict[] = {
        {"s.whatsapp.net", 3}, {"type", 4}, {"from", 6}, {"receipt", 7},
        {"id", 8}, {"notification", 9}, {"to", 17}, {"message", 19},
        {"result", 20}, {"class", 21}, {"xmlns", 22}, {"notify", 24},
        {"iq", 25}, {"ack", 27}, {"enc", 29}, {"presence", 31},
        {"get", 41}, {"text", 56}, {"v", 81}, {"set", 90},
        {"available", 136}, {"stream:error", 157},
        {0, 0}
    };
    for (int i = 0; dict[i].str; i++) {
        const char *a = s, *b = dict[i].str;
        while (*a && *a == *b) { a++; b++; }
        if (*a == 0 && *b == 0) return dict[i].tok;
    }
    return 0;
}

typedef struct { uint8_t *b; uint32_t pos, cap; } wa_wb_t;

static void wa_wb_byte(wa_wb_t *w, uint8_t v) { if (w->pos < w->cap) w->b[w->pos++] = v; }
static void wa_wb_list(wa_wb_t *w, uint32_t n) {
    if (n == 0) wa_wb_byte(w, WA_TOK_LIST_EMPTY);
    else if (n < 256) { wa_wb_byte(w, WA_TOK_LIST_8); wa_wb_byte(w, (uint8_t)n); }
    else { wa_wb_byte(w, WA_TOK_LIST_16); wa_wb_byte(w, (uint8_t)(n >> 8)); wa_wb_byte(w, (uint8_t)n); }
}
static void wa_wb_bytes(wa_wb_t *w, const uint8_t *d, uint32_t n) {
    if (n < 256) {
        wa_wb_byte(w, WA_TOK_BINARY_8); wa_wb_byte(w, (uint8_t)n);
    } else {
        wa_wb_byte(w, WA_TOK_BINARY_20);
        wa_wb_byte(w, (uint8_t)((n >> 16) & 0x0Fu));
        wa_wb_byte(w, (uint8_t)(n >> 8));
        wa_wb_byte(w, (uint8_t)n);
    }
    for (uint32_t i = 0; i < n && w->pos < w->cap; i++) w->b[w->pos++] = d[i];
}
static void wa_wb_str(wa_wb_t *w, const char *s) {
    uint8_t tok = wa_find_token(s);
    if (tok) { wa_wb_byte(w, tok); return; }
    uint32_t n = 0; while (s[n]) n++;
    wa_wb_bytes(w, (const uint8_t *)s, n);
}
static void wa_wb_jid(wa_wb_t *w, const char *jid) {
    /* Se contiene '@', codifica come JID_PAIR (0xFA, user, server) */
    int at = -1;
    for (int i = 0; jid[i]; i++) if (jid[i] == '@') { at = i; break; }
    if (at >= 0) {
        wa_wb_byte(w, WA_TOK_JID_PAIR);
        if (at == 0) wa_wb_byte(w, WA_TOK_LIST_EMPTY);
        else wa_wb_bytes(w, (const uint8_t *)jid, (uint32_t)at);
        wa_wb_str(w, jid + at + 1);
    } else {
        wa_wb_str(w, jid);
    }
}
/* Device JIDs "user:dev@server" as AD_JID (0xF7, domain type, device, user):
 * domain 0 = s.whatsapp.net, 1 = lid. Anything else is written as wa_wb_jid. */
static void wa_wb_jid_ad(wa_wb_t *w, const char *jid) {
    int colon = -1, at = -1;
    for (int i = 0; jid[i]; i++) {
        if (jid[i] == ':' && colon < 0 && at < 0) colon = i;
        if (jid[i] == '@') { at = i; break; }
    }
    if (colon <= 0 || at < 0) { wa_wb_jid(w, jid); return; }
    const char *dom = jid + at + 1;
    static const char wa_dom_s[] = "s.whatsapp.net", wa_dom_l[] = "lid";
    uint8_t domain;
    int i0 = 0, i1 = 0;
    while (dom[i0] && dom[i0] == wa_dom_s[i0]) i0++;
    while (dom[i1] && dom[i1] == wa_dom_l[i1]) i1++;
    if (!dom[i0] && !wa_dom_s[i0]) domain = 0;
    else if (!dom[i1] && !wa_dom_l[i1]) domain = 1;
    else { wa_wb_jid(w, jid); return; }
    unsigned dev = 0;
    for (int i = colon + 1; i < at; i++) {
        if (jid[i] < '0' || jid[i] > '9') { wa_wb_jid(w, jid); return; }
        dev = dev * 10u + (unsigned)(jid[i] - '0');
    }
    if (dev > 255u) { wa_wb_jid(w, jid); return; }
    wa_wb_byte(w, 0xF7u);
    wa_wb_byte(w, domain);
    wa_wb_byte(w, (uint8_t)dev);
    wa_wb_bytes(w, (const uint8_t *)jid, (uint32_t)colon);
}

/* ---- WABinary Decoder leggero (per pair-device, pair-success, message, iq) */
/* Estrae stringhe/attributo/byte dopo un tag/chiave nel buffer decifrato WABinary */
#include "wa_tokens.h"
/* Single-byte tokens: the full official table (it had only 37 of 236
 * entries, so tags such as "call", "call-id", "terminate" read as ""). */
static const char *wa_single_tok(uint8_t t) {
    return t < sizeof(wa_tok1) / sizeof(wa_tok1[0]) && wa_tok1[t][0] ? wa_tok1[t] : 0;
}

typedef struct { const uint8_t *b; uint32_t pos, len; } wa_rd_t;

static uint8_t wa_rd_u8(wa_rd_t *r) { return r->pos < r->len ? r->b[r->pos++] : 0; }

static int wa_rd_list_size(wa_rd_t *r) {
    uint8_t t = wa_rd_u8(r);
    if (t == 0) return 0;
    if (t == 0xF8u) return (int)wa_rd_u8(r);
    if (t == 0xF9u) { int hi = wa_rd_u8(r); return (hi << 8) | wa_rd_u8(r); }
    return -1;
}

static void wa_rd_nibble(wa_rd_t *r, uint8_t tag, char *out, uint32_t cap) {
    static const char nib[16] = "0123456789-.\0\0\0";
    static const char hex[16] = "0123456789ABCDEF";
    const char *tbl = (tag == 0xFFu) ? nib : hex;
    uint8_t sb = wa_rd_u8(r);
    int nbytes = sb & 0x7Fu;
    int odd = (sb >> 7) & 1;
    uint32_t p = 0;
    for (int i = 0; i < nbytes && r->pos < r->len; i++) {
        uint8_t v = r->b[r->pos++];
        char c1 = tbl[(v >> 4) & 0xFu], c2 = tbl[v & 0xFu];
        if (c1 && p + 1 < cap) out[p++] = c1;
        if (!(odd && i == nbytes - 1) && c2 && p + 1 < cap) out[p++] = c2;
    }
    if (cap) out[p] = '\0';
}

static int wa_rd_str_or_bytes(wa_rd_t *r, char *sout, uint32_t scap, const uint8_t **bout, uint32_t *blen) {
    if (sout && scap) sout[0] = '\0';
    if (bout) *bout = 0;
    if (blen) *blen = 0;
    if (r->pos >= r->len) return -1;
    uint8_t t = wa_rd_u8(r);
    if (t == 0) return 0;
    if (t >= 1 && t <= 235) {
        const char *s = wa_single_tok(t);
        if (s && sout && scap) {
            uint32_t i = 0; while (s[i] && i + 1 < scap) { sout[i] = s[i]; i++; } sout[i] = '\0';
        }
        return 1;
    }
    if (t >= 0xECu && t <= 0xEFu) {               /* double-byte dictionary token */
        const char *s2 = wa_tok2(t - 0xECu, wa_rd_u8(r));
        if (s2 && sout && scap) {
            uint32_t i = 0; while (s2[i] && i + 1 < scap) { sout[i] = s2[i]; i++; } sout[i] = '\0';
        }
        return 1;
    }
    if (t == 0xFCu) {
        uint32_t n = wa_rd_u8(r);
        if (r->pos + n > r->len) n = r->len - r->pos;
        if (bout) *bout = r->b + r->pos;
        if (blen) *blen = n;
        if (sout && scap) {
            uint32_t m = n < scap - 1 ? n : scap - 1;
            for (uint32_t i = 0; i < m; i++) sout[i] = (char)r->b[r->pos + i];
            sout[m] = '\0';
        }
        r->pos += n;
        return 2;
    }
    if (t == 0xFDu) {
        uint32_t n = (((uint32_t)wa_rd_u8(r) & 0x0Fu) << 16) | ((uint32_t)wa_rd_u8(r) << 8) | wa_rd_u8(r);
        if (r->pos + n > r->len) n = r->len - r->pos;
        if (bout) *bout = r->b + r->pos;
        if (blen) *blen = n;
        if (sout && scap) {
            uint32_t m = n < scap - 1 ? n : scap - 1;
            for (uint32_t i = 0; i < m; i++) sout[i] = (char)r->b[r->pos + i];
            sout[m] = '\0';
        }
        r->pos += n;
        return 2;
    }
    if (t == 0xFEu) {
        uint32_t n = ((uint32_t)wa_rd_u8(r) << 24) | ((uint32_t)wa_rd_u8(r) << 16) | ((uint32_t)wa_rd_u8(r) << 8) | wa_rd_u8(r);
        if (r->pos + n > r->len) n = r->len - r->pos;
        if (bout) *bout = r->b + r->pos;
        if (blen) *blen = n;
        r->pos += n;
        return 2;
    }
    if (t == 0xFAu) { /* JID_PAIR */
        char u[40], dom[32]; u[0] = 0; dom[0] = 0;
        wa_rd_str_or_bytes(r, u, sizeof(u), 0, 0);
        wa_rd_str_or_bytes(r, dom, sizeof(dom), 0, 0);
        if (sout && scap) {
            uint32_t p = 0;
            for (uint32_t i = 0; u[i] && p + 1 < scap; i++) sout[p++] = u[i];
            if (p + 1 < scap) sout[p++] = '@';
            for (uint32_t i = 0; dom[i] && p + 1 < scap; i++) sout[p++] = dom[i];
            sout[p] = '\0';
        }
        return 3;
    }
    if (t == 0xF7u) { /* AD_JID: domain type(u8: 0 whatsapp, 1 lid), device(u8), user(str) */
        uint8_t domain_type = wa_rd_u8(r);
        uint8_t dev = wa_rd_u8(r);
        char u[40]; u[0] = 0;
        wa_rd_str_or_bytes(r, u, sizeof(u), 0, 0);
        if (sout && scap) {
            uint32_t p = 0;
            for (uint32_t i = 0; u[i] && p + 1 < scap; i++) sout[p++] = u[i];
            if (dev && p + 4 < scap) {
                sout[p++] = ':';
                if (dev >= 10) sout[p++] = (char)('0' + (dev / 10) % 10);
                sout[p++] = (char)('0' + dev % 10);
            }
            const char *dom = domain_type == 1u ? "@lid" : "@s.whatsapp.net";
            for (uint32_t i = 0; dom[i] && p + 1 < scap; i++) sout[p++] = dom[i];
            sout[p] = '\0';
        }
        return 3;
    }
    if (t == 0xFFu || t == 0xFBu) {
        wa_rd_nibble(r, t, sout, scap);
        return 2;
    }
    return -1;
}

#endif /* WA_CRYPTO_EXT_H */
