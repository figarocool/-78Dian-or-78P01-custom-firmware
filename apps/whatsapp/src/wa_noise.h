/*
 * wa_noise.h - Motore WhatsApp Multi-Device nativo in C puro (freestanding, zero malloc)
 * Implementa: SHA-256, HMAC-SHA256, HKDF-SHA256, AES-256-GCM, Curve25519 (X25519),
 * Noise_XX_25519_AESGCM_SHA256, Protobuf e WABinary direttamente su g.whatsapp.net:5222!
 */
#ifndef WA_NOISE_H
#define WA_NOISE_H

#include <stdint.h>

#ifdef WA_HOST_DIAGNOSTIC
#define WA_RX_FRAME_CAP (16u * 1024u * 1024u)
#define WA_RX_INFLATE_CAP (16u * 1024u * 1024u)
#else
#define WA_RX_FRAME_CAP 20480u
#define WA_RX_INFLATE_CAP 16384u
#endif

static void wa_memset(void *d, int v, uint32_t n) {
    uint8_t *p = (uint8_t *)d;
    while (n--) *p++ = (uint8_t)v;
}
static void wa_memcpy(void *d, const void *s, uint32_t n) {
    uint8_t *dp = (uint8_t *)d; const uint8_t *sp = (const uint8_t *)s;
    while (n--) *dp++ = *sp++;
}
static uint32_t wa_strlen(const char *s) {
    uint32_t n = 0; while (s && s[n]) n++; return n;
}
static void wa_strlcpy(char *d, const char *s, uint32_t cap) {
    if (!cap) return;
    uint32_t i = 0;
    while (s && s[i] && i + 1 < cap) { d[i] = s[i]; i++; }
    d[i] = '\0';
}

/* ---- SHA-256 + HMAC-SHA256 + HKDF-SHA256 ------------------------------- */
typedef struct { uint32_t h[8]; uint8_t buf[64]; uint32_t bpos; uint64_t total; } wa_sha256_t;
static const uint32_t wa_sha256_k[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};
static inline uint32_t wa_rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static void wa_sha256_blk(wa_sha256_t *c, const uint8_t b[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)b[4*i]<<24)|((uint32_t)b[4*i+1]<<16)|((uint32_t)b[4*i+2]<<8)|b[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = wa_rotr(w[i-15],7)^wa_rotr(w[i-15],18)^(w[i-15]>>3);
        uint32_t s1 = wa_rotr(w[i-2],17)^wa_rotr(w[i-2],19)^(w[i-2]>>10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=c->h[0],b1=c->h[1],cc=c->h[2],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],h=c->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = wa_rotr(e,6)^wa_rotr(e,11)^wa_rotr(e,25);
        uint32_t ch = (e&f)^((~e)&g);
        uint32_t t1 = h + S1 + ch + wa_sha256_k[i] + w[i];
        uint32_t S0 = wa_rotr(a,2)^wa_rotr(a,13)^wa_rotr(a,22);
        uint32_t maj = (a&b1)^(a&cc)^(b1&cc);
        uint32_t t2 = S0 + maj;
        h=g; g=f; f=e; e=d+t1; d=cc; cc=b1; b1=a; a=t1+t2;
    }
    c->h[0]+=a; c->h[1]+=b1; c->h[2]+=cc; c->h[3]+=d; c->h[4]+=e; c->h[5]+=f; c->h[6]+=g; c->h[7]+=h;
}
static void wa_sha256_init(wa_sha256_t *c) {
    c->h[0]=0x6a09e667u; c->h[1]=0xbb67ae85u; c->h[2]=0x3c6ef372u; c->h[3]=0xa54ff53au;
    c->h[4]=0x510e527fu; c->h[5]=0x9b05688cu; c->h[6]=0x1f83d9abu; c->h[7]=0x5be0cd19u;
    c->bpos = 0; c->total = 0;
}
static void wa_sha256_upd(wa_sha256_t *c, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    c->total += len;
    while (len--) {
        c->buf[c->bpos++] = *p++;
        if (c->bpos == 64) { wa_sha256_blk(c, c->buf); c->bpos = 0; }
    }
}
static void wa_sha256_fin(wa_sha256_t *c, uint8_t out[32]) {
    uint64_t bits = c->total * 8u;
    c->buf[c->bpos++] = 0x80u;
    if (c->bpos > 56) { while (c->bpos < 64) c->buf[c->bpos++] = 0; wa_sha256_blk(c, c->buf); c->bpos = 0; }
    while (c->bpos < 56) c->buf[c->bpos++] = 0;
    for (int i = 7; i >= 0; i--) c->buf[c->bpos++] = (uint8_t)(bits >> (i * 8));
    wa_sha256_blk(c, c->buf);
    for (int i = 0; i < 8; i++) {
        out[4*i]=(uint8_t)(c->h[i]>>24); out[4*i+1]=(uint8_t)(c->h[i]>>16);
        out[4*i+2]=(uint8_t)(c->h[i]>>8); out[4*i+3]=(uint8_t)c->h[i];
    }
}
static void wa_hmac_sha256(const uint8_t *key, uint32_t klen, const uint8_t *msg, uint32_t mlen, uint8_t out[32]) {
    uint8_t kb[64], pad[64], inner[32];
    wa_memset(kb, 0, 64);
    if (klen > 64) { wa_sha256_t c; wa_sha256_init(&c); wa_sha256_upd(&c, key, klen); wa_sha256_fin(&c, kb); }
    else wa_memcpy(kb, key, klen);
    for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x36u;
    wa_sha256_t c; wa_sha256_init(&c); wa_sha256_upd(&c, pad, 64); wa_sha256_upd(&c, msg, mlen); wa_sha256_fin(&c, inner);
    for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x5cu;
    wa_sha256_init(&c); wa_sha256_upd(&c, pad, 64); wa_sha256_upd(&c, inner, 32); wa_sha256_fin(&c, out);
}
static void wa_hkdf_2(const uint8_t salt[32], const uint8_t *ikm, uint32_t ilen, uint8_t o1[32], uint8_t o2[32]) {
    uint8_t prk[32], b1 = 1u, b2[33];
    wa_hmac_sha256(salt, 32, ikm, ilen, prk);
    wa_hmac_sha256(prk, 32, &b1, 1, o1);
    wa_memcpy(b2, o1, 32); b2[32] = 2u;
    wa_hmac_sha256(prk, 32, b2, 33, o2);
}

/* ---- AES-256-GCM (freestanding, zero tables giganti) ------------------- */
static const uint8_t wa_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};
static inline uint8_t wa_xtime(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80u) ? 0x1bu : 0u)); }
static void wa_aes256_init(uint8_t rk[240], const uint8_t key[32]) {
    static const uint8_t rcon[8] = {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80};
    wa_memcpy(rk, key, 32);
    for (int i = 8; i < 60; i++) {
        uint8_t t[4];
        wa_memcpy(t, rk + (i - 1) * 4, 4);
        if ((i & 7) == 0) {
            uint8_t tmp = t[0];
            t[0] = wa_sbox[t[1]] ^ rcon[(i >> 3) - 1];
            t[1] = wa_sbox[t[2]]; t[2] = wa_sbox[t[3]]; t[3] = wa_sbox[tmp];
        } else if ((i & 7) == 4) {
            for (int j = 0; j < 4; j++) t[j] = wa_sbox[t[j]];
        }
        for (int j = 0; j < 4; j++) rk[i * 4 + j] = rk[(i - 8) * 4 + j] ^ t[j];
    }
}
static void wa_aes256_enc_blk(const uint8_t rk[240], const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 14; r++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) t[i] = wa_sbox[s[i]];
        /* ShiftRows */
        s[0]=t[0]; s[1]=t[5]; s[2]=t[10]; s[3]=t[15];
        s[4]=t[4]; s[5]=t[9]; s[6]=t[14]; s[7]=t[3];
        s[8]=t[8]; s[9]=t[13]; s[10]=t[2]; s[11]=t[7];
        s[12]=t[12]; s[13]=t[1]; s[14]=t[6]; s[15]=t[11];
        if (r < 14) {
            for (int c = 0; c < 4; c++) {
                uint8_t a0=s[4*c], a1=s[4*c+1], a2=s[4*c+2], a3=s[4*c+3], u=a0^a1^a2^a3;
                s[4*c]   ^= u ^ wa_xtime(a0^a1);
                s[4*c+1] ^= u ^ wa_xtime(a1^a2);
                s[4*c+2] ^= u ^ wa_xtime(a2^a3);
                s[4*c+3] ^= u ^ wa_xtime(a3^a0);
            }
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[r * 16 + i];
    }
    wa_memcpy(out, s, 16);
}
static void wa_ghash_mul(uint8_t x[16], const uint8_t h[16]) {
    uint8_t z[16], v[16];
    wa_memset(z, 0, 16); wa_memcpy(v, h, 16);
    for (int i = 0; i < 128; i++) {
        if ((x[i >> 3] >> (7 - (i & 7))) & 1u) {
            for (int j = 0; j < 16; j++) z[j] ^= v[j];
        }
        uint8_t lsb = v[15] & 1u;
        for (int j = 15; j > 0; j--) v[j] = (uint8_t)((v[j] >> 1) | (v[j - 1] << 7));
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xE1u;
    }
    wa_memcpy(x, z, 16);
}
static void wa_ghash_upd(uint8_t y[16], const uint8_t h[16], const uint8_t *d, uint32_t len) {
    while (len > 0) {
        uint32_t n = len >= 16 ? 16 : len;
        for (uint32_t i = 0; i < n; i++) y[i] ^= d[i];
        wa_ghash_mul(y, h);
        d += n; len -= n;
    }
}
static int wa_aes256_gcm(const uint8_t key[32], const uint8_t iv[12],
                         const uint8_t *aad, uint32_t alen,
                         const uint8_t *in, uint32_t len,
                         uint8_t *out, uint8_t tag[16], int encrypt) {
    uint8_t rk[240], H[16], J0[16], cb[16], ks[16], Y[16], zero[16];
    wa_aes256_init(rk, key);
    wa_memset(zero, 0, 16);
    wa_aes256_enc_blk(rk, zero, H);
    wa_memcpy(J0, iv, 12); J0[12]=0; J0[13]=0; J0[14]=0; J0[15]=1;
    wa_memcpy(cb, J0, 16);
    wa_memset(Y, 0, 16);
    if (alen) wa_ghash_upd(Y, H, aad, alen);
    uint32_t off = 0;
    while (off < len) {
        /* inc32(cb) */
        for (int i = 15; i >= 12; i--) { if (++cb[i]) break; }
        wa_aes256_enc_blk(rk, cb, ks);
        uint32_t n = (len - off >= 16) ? 16 : (len - off);
        if (encrypt) {
            for (uint32_t i = 0; i < n; i++) out[off + i] = in[off + i] ^ ks[i];
            wa_ghash_upd(Y, H, out + off, n);
        } else {
            wa_ghash_upd(Y, H, in + off, n);
            for (uint32_t i = 0; i < n; i++) out[off + i] = in[off + i] ^ ks[i];
        }
        off += n;
    }
    uint8_t lb[16];
    uint64_t ab = (uint64_t)alen * 8u, cb_bits = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++) { lb[i] = (uint8_t)(ab >> ((7-i)*8)); lb[8+i] = (uint8_t)(cb_bits >> ((7-i)*8)); }
    wa_ghash_upd(Y, H, lb, 16);
    wa_aes256_enc_blk(rk, J0, ks);
    for (int i = 0; i < 16; i++) Y[i] ^= ks[i];
    if (encrypt) { wa_memcpy(tag, Y, 16); return 0; }
    uint8_t diff = 0;
    for (int i = 0; i < 16; i++) diff |= (uint8_t)(Y[i] ^ tag[i]);
    return diff ? -1 : 0;
}

/* ---- Curve25519 (X25519) in C puro (TweetNaCl compact 16-limb) --------- */
typedef int64_t wa_gf[16];
static void wa_car25519(wa_gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}
static void wa_sel25519(wa_gf p, wa_gf q, int b) {
    int64_t c = ~(b - 1);
    for (int i = 0; i < 16; i++) { int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
}
static void wa_unpack25519(wa_gf o, const uint8_t n[32]) {
    for (int i = 0; i < 16; i++) o[i] = (int64_t)n[2*i] + ((int64_t)n[2*i+1] << 8);
    o[15] &= 0x7fff;
}
static void wa_pack25519(uint8_t o[32], const wa_gf n) {
    wa_gf m, t;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    wa_car25519(t); wa_car25519(t); wa_car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1); m[i-1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        wa_sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2*i] = (uint8_t)(t[i] & 0xff); o[2*i+1] = (uint8_t)(t[i] >> 8); }
}
static void wa_A(wa_gf o, const wa_gf a, const wa_gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void wa_Z(wa_gf o, const wa_gf a, const wa_gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void wa_M(wa_gf o, const wa_gf a, const wa_gf b) {
    int64_t t[31]; for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i+j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i+16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    wa_car25519(o); wa_car25519(o);
}
static void wa_S(wa_gf o, const wa_gf a) { wa_M(o, a, a); }
static void wa_inv25519(wa_gf o, const wa_gf i) {
    wa_gf c; for (int a = 0; a < 16; a++) c[a] = i[a];
    for (int a = 253; a >= 0; a--) {
        wa_S(c, c);
        if (a != 2 && a != 4) wa_M(c, c, i);
    }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}
static void wa_x25519(uint8_t q[32], const uint8_t n[32], const uint8_t p[32]) {
    uint8_t z[32]; wa_memcpy(z, n, 32);
    z[31] = (uint8_t)((z[31] & 127) | 64); z[0] &= 248;
    wa_gf x, a, b, c, d, e, f, _121665;
    wa_unpack25519(x, p);
    for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = _121665[i] = 0; }
    a[0] = d[0] = 1; _121665[0] = 0xdb41; _121665[1] = 1;
    for (int i = 254; i >= 0; --i) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        wa_sel25519(a, b, r); wa_sel25519(c, d, r);
        wa_A(e, a, c); wa_Z(a, a, c); wa_A(c, b, d); wa_Z(b, b, d);
        wa_S(d, e); wa_S(f, a); wa_M(a, c, a); wa_M(c, b, e);
        wa_A(e, a, c); wa_Z(a, a, c); wa_S(b, a); wa_Z(c, d, f);
        wa_M(a, c, _121665); wa_A(a, a, d); wa_M(c, c, a); wa_M(a, d, f);
        wa_M(d, b, x); wa_S(b, e);
        wa_sel25519(a, b, r); wa_sel25519(c, d, r);
    }
    wa_inv25519(c, c); wa_M(a, a, c); wa_pack25519(q, a);
}
static void wa_x25519_pub(uint8_t pub[32], const uint8_t priv[32]) {
    uint8_t base[32]; wa_memset(base, 0, 32); base[0] = 9;
    wa_x25519(pub, priv, base);
}

/* ---- Base64 standard --------------------------------------------------- */
static uint32_t wa_b64_enc(const uint8_t *in, uint32_t len, char *out) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t i = 0, o = 0;
    while (i < len) {
        uint32_t a = in[i++];
        uint32_t b = i < len ? in[i++] : 0;
        uint32_t c = i < len ? in[i++] : 0;
        uint32_t t = (a << 16) | (b << 8) | c;
        out[o++] = T[(t >> 18) & 63];
        out[o++] = T[(t >> 12) & 63];
        out[o++] = (i > len + 1) ? '=' : T[(t >> 6) & 63];
        out[o++] = (i > len) ? '=' : T[t & 63];
    }
    /* Fix padding for exact length % 3 */
    if (len % 3 == 1) { out[o - 2] = '='; out[o - 1] = '='; }
    else if (len % 3 == 2) { out[o - 1] = '='; }
    out[o] = '\0';
    return o;
}

/* ---- Protobuf minimal writer/reader ------------------------------------ */
typedef struct { uint8_t *buf; uint32_t pos, cap; } wa_pb_t;
static void wa_pb_varint(wa_pb_t *p, uint64_t v) {
    while (v > 0x7fu && p->pos < p->cap) { p->buf[p->pos++] = (uint8_t)((v & 0x7fu) | 0x80u); v >>= 7; }
    if (p->pos < p->cap) p->buf[p->pos++] = (uint8_t)v;
}
static void wa_pb_u32(wa_pb_t *p, uint32_t f, uint64_t v) { wa_pb_varint(p, ((uint64_t)f << 3) | 0u); wa_pb_varint(p, v); }
static void wa_pb_bytes(wa_pb_t *p, uint32_t f, const void *d, uint32_t n) {
    wa_pb_varint(p, ((uint64_t)f << 3) | 2u); wa_pb_varint(p, n);
    if (p->pos + n <= p->cap) { wa_memcpy(p->buf + p->pos, d, n); p->pos += n; }
}
static void wa_pb_str(wa_pb_t *p, uint32_t f, const char *s) { wa_pb_bytes(p, f, s, wa_strlen(s)); }

static int wa_pb_find_bytes(const uint8_t *buf, uint32_t len, uint32_t field, const uint8_t **out_p, uint32_t *out_l) {
    uint32_t pos = 0;
    while (pos < len) {
        uint64_t tag = 0; int sh = 0;
        while (pos < len) { uint8_t b = buf[pos++]; tag |= (uint64_t)(b & 0x7fu) << sh; sh += 7; if (!(b & 0x80u)) break; }
        uint32_t fn = (uint32_t)(tag >> 3), wt = (uint32_t)(tag & 7u);
        if (wt == 2u) {
            uint64_t l = 0; sh = 0;
            while (pos < len) { uint8_t b = buf[pos++]; l |= (uint64_t)(b & 0x7fu) << sh; sh += 7; if (!(b & 0x80u)) break; }
            if (pos + l > len) return -1;
            if (fn == field) { *out_p = buf + pos; *out_l = (uint32_t)l; return 0; }
            pos += (uint32_t)l;
        } else if (wt == 0u) {
            while (pos < len && (buf[pos++] & 0x80u)) {}
        } else if (wt == 5u) pos += 4;
        else if (wt == 1u) pos += 8;
        else return -1;
    }
    return -1;
}

#include "wa_crypto_ext.h"

static void wa_pb_u64(wa_pb_t *p, uint32_t f, uint64_t v) { wa_pb_u32(p, f, v); }

/* ---- Noise_XX_25519_AESGCM_SHA256 Session ------------------------------ */
typedef struct {
    int32_t (*connect_tcp)(uint32_t ip_be, uint16_t port);
    int32_t (*send_tcp)(int32_t s, const void *b, int32_t l);
    int32_t (*recv_tcp)(int32_t s, void *b, int32_t l);
    void    (*close_tcp)(int32_t s);
    uint32_t (*rand32)(void);
    int (*save_prekeys)(void);
    int (*inflate_frame)(const uint8_t *, uint32_t, uint8_t *, uint32_t);
} wa_io_t;

/* 78P01: our ADVSignedDeviceIdentity (details, account key, account and
 * device signatures), from pairing; whatsapp_zap.c saves it to WA_ADV.DAT. */
static uint8_t wa_adv_blob[640];
static uint32_t wa_adv_len;
#define WA_SESS_MAGIC 0x57415A32u /* "WAZ2" */
typedef struct {
    uint32_t magic;
    uint8_t  paired;
    uint8_t  res0;
    uint16_t my_device;
    uint8_t  noise_priv[32];
    uint8_t  noise_pub[32];
    uint8_t  ident_priv[32];
    uint8_t  ident_pub[32];
    uint8_t  skey_priv[32];
    uint8_t  skey_pub[32];
    uint8_t  skey_sig[64];
    uint8_t  adv_key[32];
    uint8_t  account_sig_key[32];
    char     my_user[24];
    char     my_name[28];
    char     jid[48];
    uint8_t  prekeys_ready;
    uint8_t  prekey_private[10][32];
} wa_session_t;

typedef struct {
    wa_io_t      io;
    wa_session_t sess;
    int32_t      sock;
    uint8_t      h[32], salt[32], key[32];
    uint32_t     ctr;
    uint8_t      wkey[32], rkey[32];
    uint32_t     wctr, rctr;
    uint32_t     msg_seq;
    void (*status_read)(const char *, const char *);
    char         qr_ref[128];
    char         qr_string[280];
    char         last_err[48];
    char         picture_request_id[24];
    char         media_conn_id[24];
    char         set_request_id[24];   /* v406: own "Info" text / profile photo IQ */
    char         media_auth[256];
    char         media_host[64];
    char         text_ack_id[33];
    /* 78P01: one IQ whose whole answer the caller parses itself (usync,
     * prekey bundles): the node is copied to raw_iq_buf. */
    char         raw_iq_id[24];
    uint8_t      raw_iq_done;
    uint8_t     *raw_iq_buf;
    uint32_t     raw_iq_cap, raw_iq_len;
    /* defer_message_ack: the caller sends (or drops) the <ack> for a
     * <message> after processing it, so a message that could not be
     * handled now (history in background) is redelivered later. */
    uint8_t      defer_message_ack;
    char         pending_ack_id[36];
    char         pending_ack_from[48];
    char         pending_ack_participant[48];
    /* Native WhatsApp VoIP call relay/offer data (parsed from <call> and <ack class="call">). */
    struct {
        uint8_t  valid;
        uint8_t  has_enc;
        uint8_t  enc_is_pkmsg;
        uint8_t  is_call_ended;
        uint16_t enc_len;
        uint8_t  enc_buf[512];
        uint8_t  key_len;
        uint8_t  key_buf[64];
        uint8_t  token_cnt;
        uint8_t  token_len[8];
        uint8_t  token_buf[8][128];
        uint8_t  ep_cnt;
        struct {
            uint32_t ip_be;
            uint16_t port;
            uint8_t  token_id;
            uint8_t  auth_token_id;
            uint8_t  is_fna;
            char     relay_name[24];
        } ep[8];
        char     peer_jid[48];
        char     offer_from[48];
        uint8_t  rl_cnt;
        struct {
            uint32_t latency_ms;
            char     relay_name[24];
            uint8_t  addr_bytes[8];
            uint8_t  addr_len;
        } rl[4];
    } call_relay;
} wa_ctx_t;

#define WA_EV_NONE         0
#define WA_EV_QR_REFRESH   1
#define WA_EV_PAIR_SUCCESS 2
#define WA_EV_MESSAGE      3
#define WA_EV_RECONNECT    4
#define WA_EV_DISCONNECTED 5
#define WA_EV_AUTH_SUCCESS 6
#define WA_EV_AUTH_FAILURE 7
#define WA_EV_PROFILE_PICTURE 8
#define WA_EV_TEXT_ACK 9
#define WA_EV_TEXT_REJECTED 10
#define WA_EV_CALL_OFFER   11 /* incoming voice/video call: msg_id = call-id, from_jid = caller */
#define WA_EV_CALL_END     12 /* caller hung up, or answered/rejected on another device */
#define WA_EV_MEDIA_CONN   13 /* media_conn IQ result: c->media_auth + c->media_host ready */
#define WA_EV_CALL_RELAY   14 /* <relay> arrived in <offer>, <relaylatency>, <transport>, or <ack class="call"> */
#define WA_EV_CALL_MUTE    15 /* <mute_v2> arrived (triggers deferred callee <accept>) */
#define WA_EV_IQ_SET       16 /* reply to set_request_id: text = "ok" or "error" */
#define WA_EV_CALL_PREACCEPT 16 /* peer sent <preaccept> for our outgoing call */
#define WA_EV_CALL_ACCEPT  17 /* peer sent <accept> for our outgoing call */

typedef struct {
    int  type;
    uint32_t message_time;
    uint32_t frame_size;
    uint8_t compressed;
    /* Borrowed until the next wa_poll_frame call. */
    const uint8_t *prekey_payload;
    uint32_t prekey_size;
    const uint8_t *signal_payload;
    uint32_t signal_size;
    const uint8_t *device_identity;
    uint32_t device_identity_size;
    /* Group messages: <enc type="skmsg"> (Signal SenderKeyMessage) and the
     * sending member's device JID (participant attribute). */
    const uint8_t *skmsg_payload;
    uint32_t skmsg_size;
    char participant[48];
    char group_retry_id[36];
    char picture_url[512];
    char local_media_path[48];
    char from_jid[48];
    char push_name[28];
    char msg_id[36];
    char text[200];
    uint8_t is_audio;
    uint8_t is_photo, is_sticker;
} wa_event_t;

static void wa_rand_bytes(wa_ctx_t *c, uint8_t *b, uint32_t n) {
    for (uint32_t i = 0; i < n; i += 4) {
        uint32_t r = c->io.rand32();
        for (uint32_t j = 0; j < 4 && i + j < n; j++) b[i + j] = (uint8_t)(r >> (j * 8));
    }
}
static void wa_noise_mix_hash(wa_ctx_t *c, const uint8_t *d, uint32_t n) {
    wa_sha256_t s; wa_sha256_init(&s); wa_sha256_upd(&s, c->h, 32); wa_sha256_upd(&s, d, n); wa_sha256_fin(&s, c->h);
}
static void wa_noise_mix_key(wa_ctx_t *c, const uint8_t d[32]) {
    uint8_t ns[32], nk[32]; wa_hkdf_2(c->salt, d, 32, ns, nk);
    wa_memcpy(c->salt, ns, 32); wa_memcpy(c->key, nk, 32); c->ctr = 0;
}
static void wa_noise_iv(uint32_t ctr, uint8_t iv[12]) {
    wa_memset(iv, 0, 8);
    iv[8]=(uint8_t)(ctr>>24); iv[9]=(uint8_t)(ctr>>16); iv[10]=(uint8_t)(ctr>>8); iv[11]=(uint8_t)ctr;
}
static int wa_noise_enc(wa_ctx_t *c, const uint8_t *pt, uint32_t len, uint8_t *ct) {
    uint8_t iv[12]; wa_noise_iv(c->ctr++, iv);
    wa_aes256_gcm(c->key, iv, c->h, 32, pt, len, ct, ct + len, 1);
    wa_noise_mix_hash(c, ct, len + 16);
    return (int)(len + 16);
}
static int wa_noise_dec(wa_ctx_t *c, const uint8_t *ct, uint32_t clen, uint8_t *pt) {
    if (clen < 16) return -1;
    uint8_t iv[12], tag[16]; wa_noise_iv(c->ctr++, iv);
    wa_memcpy(tag, ct + clen - 16, 16);
    if (wa_aes256_gcm(c->key, iv, c->h, 32, ct, clen - 16, pt, tag, 0) != 0) return -2;
    wa_noise_mix_hash(c, ct, clen);
    return (int)(clen - 16);
}
static int wa_recv_exact(wa_ctx_t *c, uint8_t *buf, uint32_t n) {
    uint32_t got = 0;
    while (got < n) {
        int32_t r = c->io.recv_tcp(c->sock, buf + got, (int32_t)(n - got));
        if (r <= 0) return -1;
        got += (uint32_t)r;
    }
    return 0;
}
static void wa_fmt_diag(char *out, uint32_t cap, const char *pfx, int v1, int v2);
static int wa_recv_discard(wa_ctx_t *c, uint32_t n) {
    uint8_t scratch[512];
    while (n) {
        uint32_t part = n < sizeof(scratch) ? n : (uint32_t)sizeof(scratch);
        if (wa_recv_exact(c, scratch, part) < 0) return -1;
        n -= part;
    }
    return 0;
}
static int wa_send_frame(wa_ctx_t *c, const uint8_t *hdr, uint32_t hlen, const uint8_t *body, uint32_t blen) {
    uint8_t pre[8];
    if (hlen) wa_memcpy(pre, hdr, hlen);
    pre[hlen]   = (uint8_t)(blen >> 16);
    pre[hlen+1] = (uint8_t)(blen >> 8);
    pre[hlen+2] = (uint8_t)(blen);
    if (c->io.send_tcp(c->sock, pre, (int32_t)(hlen + 3)) != (int32_t)(hlen + 3)) return -1;
    if (c->io.send_tcp(c->sock, body, (int32_t)blen) != (int32_t)blen) return -2;
    return 0;
}
static int wa_recv_frame(wa_ctx_t *c, uint8_t *buf, uint32_t cap, uint32_t *out_len) {
    uint8_t lh[3];
    if (wa_recv_exact(c, lh, 3) < 0) return -1;
    uint32_t n = ((uint32_t)lh[0] << 16) | ((uint32_t)lh[1] << 8) | lh[2];
#ifdef WA_HOST_DIAGNOSTIC
    fprintf(stderr, "[wa-frame] len=%u cap=%u\n", (unsigned)n, (unsigned)cap);
#endif
    if (n > cap) {
        wa_fmt_diag(c->last_err, sizeof(c->last_err), "WA oversize ", (int)n, (int)cap);
        /* Before QR pairing, the server may flush a large stale sync node.
         * Drain it in small pieces and continue; never allocate it on-device. */
        /* Drain it in small pieces and continue (also when paired: refusing
         * it killed the connection, and the server redelivered it forever). */
        if (wa_recv_discard(c, n) == 0) {
            *out_len = 0;
            return 1;
        }
        return -2;
    }
    uint32_t got = 0;
    while (got < n) {
        int32_t r = c->io.recv_tcp(c->sock, buf + got, (int32_t)(n - got));
        if (r <= 0) {
            wa_fmt_diag(c->last_err, sizeof(c->last_err), "WA body ", (int)got, (int)n);
            return -3;
        }
        got += (uint32_t)r;
    }
    *out_len = n;
    return 0;
}
static int wa_transport_send(wa_ctx_t *c, const uint8_t *pt, uint32_t len) {
    static uint8_t ct[4096];
    if (len + 16 > sizeof(ct)) return -1;
    uint8_t iv[12]; wa_noise_iv(c->wctr++, iv);
    wa_aes256_gcm(c->wkey, iv, 0, 0, pt, len, ct, ct + len, 1);
    return wa_send_frame(c, 0, 0, ct, len + 16);
}
static int wa_transport_recv(wa_ctx_t *c, uint8_t *pt, uint32_t cap, uint32_t *out_len) {
    /* Decrypt in place to avoid a second frame-sized buffer on the handset. */
    uint32_t clen = 0;
    int frame_rc = wa_recv_frame(c, pt, cap, &clen);
    /* A drained frame still used one Noise nonce: skip it, or every later
     * frame fails authentication. */
    if (frame_rc == 1) { c->rctr++; *out_len = 0; return 0; }
    if (frame_rc < 0) {
        if (!c->last_err[0])
            wa_strlcpy(c->last_err, frame_rc == -1 ? "WA recv header" :
                       frame_rc == -2 ? "WA recv oversized" : "WA recv body", sizeof(c->last_err));
        return -1;
    }
    if (clen < 16) {
        wa_strlcpy(c->last_err, "WA frame length", sizeof(c->last_err));
        return -1;
    }
    uint8_t iv[12], tag[16]; wa_noise_iv(c->rctr++, iv);
    wa_memcpy(tag, pt + clen - 16, 16);
    if (wa_aes256_gcm(c->rkey, iv, 0, 0, pt, clen - 16, pt, tag, 0) != 0) {
        wa_strlcpy(c->last_err, "WA frame HMAC", sizeof(c->last_err));
        return -2;
    }
    *out_len = clen - 16;
    return 0;
}

static int wa_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

static int wa_send_iq_result(wa_ctx_t *c, const char *id) {
    uint8_t buf[128]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u); /* flags: uncompressed */
    wa_wb_list(&w, 7);     /* tag + 3 attrs = 1 + 6 */
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id");   wa_wb_str(&w, id);
    wa_wb_str(&w, "to");   wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "result");
    return wa_transport_send(c, buf, w.pos);
}

static int wa_send_ack_p(wa_ctx_t *c, const char *cls, const char *id, const char *to,
                         const char *participant) {
    uint8_t buf[256]; wa_wb_t w = {buf, 0, sizeof(buf)};
    int with_p = participant && participant[0];
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, with_p ? 9 : 7);
    wa_wb_str(&w, "ack");
    wa_wb_str(&w, "class"); wa_wb_str(&w, cls);
    wa_wb_str(&w, "id");    wa_wb_str(&w, id);
    wa_wb_str(&w, "to");    wa_wb_jid(&w, to);
    if (with_p) { wa_wb_str(&w, "participant"); wa_wb_jid_ad(&w, participant); }
    return wa_transport_send(c, buf, w.pos);
}
static int wa_send_ack(wa_ctx_t *c, const char *cls, const char *id, const char *to) {
    return wa_send_ack_p(c, cls, id, to, 0);
}

/* Ask the sending device to re-encrypt a group message for us one to one
 * (we have no sender key for it):
 * <receipt id to participant type="retry"><retry count id t v="1"/>
 * <registration>regid</registration></receipt> */
static int wa_send_retry_receipt(wa_ctx_t *c, const char *id, const char *to,
                                 const char *participant, uint32_t t, unsigned count) {
    if (!id[0] || !to[0] || c->sock < 0) return -1;   /* only while connected */
    char ts[12], cnt[4];
    int n = 0; char tmp[12];
    do { tmp[n++] = (char)('0' + t % 10u); t /= 10u; } while (t && n < 11);
    for (int i = 0; i < n; i++) ts[i] = tmp[n - 1 - i];
    ts[n] = 0;
    cnt[0] = (char)('0' + (count > 9 ? 9 : count)); cnt[1] = 0;
    int with_p = participant && participant[0];
    uint8_t buf[320]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, with_p ? 10 : 8);
    wa_wb_str(&w, "receipt");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    if (with_p) { wa_wb_str(&w, "participant"); wa_wb_jid_ad(&w, participant); }
    wa_wb_str(&w, "type"); wa_wb_str(&w, "retry");
    wa_wb_list(&w, 2);
    wa_wb_list(&w, 9);
    wa_wb_str(&w, "retry");
    wa_wb_str(&w, "count"); wa_wb_str(&w, cnt);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "t"); wa_wb_str(&w, ts);
    wa_wb_str(&w, "v"); wa_wb_str(&w, "1");
    uint8_t regid[4] = {0,0,0x30,0x39};
    wa_wb_list(&w, 2); wa_wb_str(&w, "registration"); wa_wb_bytes(&w, regid, 4);
    if (w.pos >= w.cap) return -1;
    return wa_transport_send(c, buf, w.pos);
}

/* <call to=creator id=..><reject call-id= call-creator= count="0"/></call> */
static int wa_reject_call(wa_ctx_t *c, const char *call_id, const char *creator) {
    if (!call_id[0] || !creator[0]) return -1;
    char id[16] = "rej";
    static const char hex[] = "0123456789abcdef";
    uint32_t seq = ++c->msg_seq;
    for (int i = 0; i < 8; i++) id[3 + i] = hex[(seq >> (28 - i * 4)) & 15u];
    id[11] = 0;
    uint8_t buf[256]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);                 /* call + 2 attrs + children */
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, creator);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 7);                 /* reject + 3 attrs */
    wa_wb_str(&w, "reject");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    wa_wb_str(&w, "count"); wa_wb_str(&w, "0");
    return wa_transport_send(c, buf, w.pos);
}

static void wa_call_gen_id(wa_ctx_t *c, const char *pfx, char out[16]) {
    static const char hex[] = "0123456789ABCDEF";
    uint32_t seq = ++c->msg_seq;
    int p = 0;
    while (pfx[p] && p < 4) { out[p] = pfx[p]; p++; }
    for (int i = 0; i < 8; i++) out[p + i] = hex[(seq >> (28 - i * 4)) & 15u];
    out[p + 8] = 0;
}

/* <call to= id=><preaccept call-id= call-creator=>
 *   <audio enc="opus" rate="8000"/>
 *   <encopt keygen="2"/>
 *   <capability ver="1">01 05 f7 09 e0 bb 07</capability>
 * </preaccept></call> */
static int wa_send_call_preaccept(wa_ctx_t *c, const char *call_id,
                                  const char *to, const char *creator) {
    static const uint8_t cap_pre[7] = {0x01, 0x05, 0xf7, 0x09, 0xe0, 0xbb, 0x07};
    if (!call_id[0] || !to[0] || !creator[0]) return -1;
    char id[16]; wa_call_gen_id(c, "pre", id);
    uint8_t buf[384]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "preaccept");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    wa_wb_list(&w, 3);
    /* child 1: <audio enc="opus" rate="8000"/> */
    wa_wb_list(&w, 5); wa_wb_str(&w, "audio");
    wa_wb_str(&w, "enc"); wa_wb_str(&w, "opus");
    wa_wb_str(&w, "rate"); wa_wb_str(&w, "8000");
    /* child 2: <encopt keygen="2"/> */
    wa_wb_list(&w, 3); wa_wb_str(&w, "encopt");
    wa_wb_str(&w, "keygen"); wa_wb_str(&w, "2");
    /* child 3: <capability ver="1">cap_pre</capability> */
    wa_wb_list(&w, 4); wa_wb_str(&w, "capability");
    wa_wb_str(&w, "ver"); wa_wb_str(&w, "1");
    wa_wb_bytes(&w, cap_pre, 7);
    return wa_transport_send(c, buf, w.pos);
}

/* <call to= id=><relaylatency call-id= call-creator=>
 *   <te latency= relay_name=>addr_bytes</te>
 * </relaylatency></call> */
static int wa_send_call_relaylatency(wa_ctx_t *c, const char *call_id,
                                     const char *to, const char *creator,
                                     uint32_t latency_ms, const char *relay_name,
                                     const uint8_t *addr, uint8_t addr_len) {
    if (!call_id[0] || !to[0] || !creator[0] || !addr_len) return -1;
    char id[16]; wa_call_gen_id(c, "rl", id);
    char lstr[16];
    uint32_t lval = 0x02000000u + latency_ms;
    int lp = 0; char tmp[16];
    do { tmp[lp++] = (char)('0' + (lval % 10u)); lval /= 10u; } while (lval);
    for (int i = 0; i < lp; i++) lstr[i] = tmp[lp - 1 - i];
    lstr[lp] = 0;
    uint8_t buf[384]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "relaylatency");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "te");
    wa_wb_str(&w, "latency"); wa_wb_str(&w, lstr);
    wa_wb_str(&w, "relay_name"); wa_wb_str(&w, relay_name);
    wa_wb_bytes(&w, addr, addr_len);
    return wa_transport_send(c, buf, w.pos);
}

/* <call to= id=><accept call-id= call-creator=>
 *   <audio enc="opus" rate="8000"/>
 *   <net medium="2"/>
 *   <encopt keygen="2"/>
 *   <metadata peer_abtest_bucket_id_list="125208,94276"/>
 * </accept></call> */
static int wa_send_call_accept(wa_ctx_t *c, const char *call_id,
                               const char *to, const char *creator) {
    if (!call_id[0] || !to[0] || !creator[0]) return -1;
    char id[16]; wa_call_gen_id(c, "acc", id);
    uint8_t buf[384]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "accept");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    wa_wb_list(&w, 4);
    wa_wb_list(&w, 5); wa_wb_str(&w, "audio");
    wa_wb_str(&w, "enc"); wa_wb_str(&w, "opus");
    wa_wb_str(&w, "rate"); wa_wb_str(&w, "8000");
    wa_wb_list(&w, 3); wa_wb_str(&w, "net");
    wa_wb_str(&w, "medium"); wa_wb_str(&w, "2");
    wa_wb_list(&w, 3); wa_wb_str(&w, "encopt");
    wa_wb_str(&w, "keygen"); wa_wb_str(&w, "2");
    wa_wb_list(&w, 3); wa_wb_str(&w, "metadata");
    wa_wb_str(&w, "peer_abtest_bucket_id_list"); wa_wb_str(&w, "125208,94276");
    return wa_transport_send(c, buf, w.pos);
}

/* <call to= id=><terminate call-id= call-creator=/></call> */
static int wa_send_call_terminate(wa_ctx_t *c, const char *call_id,
                                  const char *to, const char *creator) {
    if (!call_id[0] || !to[0] || !creator[0]) return -1;
    char id[16]; wa_call_gen_id(c, "trm", id);
    uint8_t buf[256]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 5);
    wa_wb_str(&w, "terminate");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    return wa_transport_send(c, buf, w.pos);
}

/* Outbound <call to= id=><offer call-id= call-creator=>
 *   <audio enc="opus" rate="8000"/>
 *   <net medium="3"/>
 *   <capability ver="1">01 05 f7 09 e0 bb 13</capability>
 *   <enc v="2" type="msg|pkmsg" count="0">ct</enc>
 *   <encopt keygen="2"/>
 * </offer></call> */
static int wa_send_call_offer(wa_ctx_t *c, const char *call_id,
                              const char *to, const char *creator,
                              const uint8_t *enc_ct, uint32_t enc_len, int is_pkmsg) {
    static const uint8_t cap_off[7] = {0x01, 0x05, 0xf7, 0x09, 0xe0, 0xbb, 0x13};
    if (!call_id[0] || !to[0] || !creator[0] || !enc_ct || enc_len == 0 || enc_len > 512) return -1;
    char id[16]; wa_call_gen_id(c, "off", id);
    uint8_t buf[1024]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "call");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, to);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6);
    wa_wb_str(&w, "offer");
    wa_wb_str(&w, "call-id"); wa_wb_str(&w, call_id);
    wa_wb_str(&w, "call-creator"); wa_wb_jid(&w, creator);
    wa_wb_list(&w, 5);
    /* 1: audio 8kHz */
    wa_wb_list(&w, 5); wa_wb_str(&w, "audio");
    wa_wb_str(&w, "enc"); wa_wb_str(&w, "opus");
    wa_wb_str(&w, "rate"); wa_wb_str(&w, "8000");
    /* 2: net */
    wa_wb_list(&w, 3); wa_wb_str(&w, "net");
    wa_wb_str(&w, "medium"); wa_wb_str(&w, "3");
    /* 3: capability */
    wa_wb_list(&w, 4); wa_wb_str(&w, "capability");
    wa_wb_str(&w, "ver"); wa_wb_str(&w, "1");
    wa_wb_bytes(&w, cap_off, 7);
    /* 4: enc */
    wa_wb_list(&w, 8); wa_wb_str(&w, "enc");
    wa_wb_str(&w, "v"); wa_wb_str(&w, "2");
    wa_wb_str(&w, "type"); wa_wb_str(&w, is_pkmsg ? "pkmsg" : "msg");
    wa_wb_str(&w, "count"); wa_wb_str(&w, "0");
    wa_wb_bytes(&w, enc_ct, enc_len);
    /* 5: encopt */
    wa_wb_list(&w, 3); wa_wb_str(&w, "encopt");
    wa_wb_str(&w, "keygen"); wa_wb_str(&w, "2");
    return wa_transport_send(c, buf, w.pos);
}

static int wa_send_presence(wa_ctx_t *c) {
    uint8_t buf[64]; wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 3);
    wa_wb_str(&w, "presence");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "available");
    return wa_transport_send(c, buf, w.pos);
}

/* Send an already encrypted peer operation to the primary device.
 * This function never accepts the plaintext protobuf. */
static int wa_send_peer_encrypted(wa_ctx_t *c, const char *target, const char *id,
                                  const uint8_t *ciphertext, uint32_t size) {
    if (!target[0] || wa_strlen(target) > 43 || !id[0] || wa_strlen(id) > 39 ||
        size <= 9 || size > 384 || (ciphertext[0] >> 4) != 3) return -1;
    uint8_t buffer[640];
    wa_wb_t w = {buffer, 0, sizeof(buffer)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 14);
    wa_wb_str(&w, "message");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, target);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "type"); wa_wb_str(&w, "text");
    wa_wb_str(&w, "category"); wa_wb_str(&w, "peer");
    wa_wb_str(&w, "push_priority"); wa_wb_str(&w, "high_force");
    wa_wb_str(&w, "privacy_sensitive"); wa_wb_str(&w, "1");
    wa_wb_list(&w, 2);
    wa_wb_list(&w, 6); wa_wb_str(&w, "enc");
    wa_wb_str(&w, "v"); wa_wb_str(&w, "2");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "msg");
    wa_wb_bytes(&w, ciphertext, size);
    wa_wb_list(&w, 3); wa_wb_str(&w, "meta");
    wa_wb_str(&w, "appdata"); wa_wb_str(&w, "default");
    return wa_transport_send(c, buffer, w.pos);
}



/* A direct reply uses the participants envelope for the known primary
 * recipient device. Other linked devices require separate Signal sessions. */
static int wa_send_contact_encrypted(wa_ctx_t *c, const char *jid, const char *id,
                                     const uint8_t *cipher, uint32_t size) {
    if (!jid[0] || wa_strlen(jid) > 43 || wa_strlen(id) != 32 ||
        size <= 9 || size > 768) return -1;
    uint8_t bytes[1024];
    wa_wb_t w = {bytes, 0, sizeof(bytes)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 8);
    wa_wb_str(&w, "message");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, jid);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "type"); wa_wb_str(&w, "text");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 2); wa_wb_str(&w, "participants");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 4); wa_wb_str(&w, "to");
    wa_wb_str(&w, "jid"); wa_wb_jid(&w, jid);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 6); wa_wb_str(&w, "enc");
    wa_wb_str(&w, "v"); wa_wb_str(&w, "2");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "msg");
    wa_wb_bytes(&w, cipher, size);
    if (wa_transport_send(c, bytes, w.pos) < 0) return -1;
    wa_strlcpy(c->text_ack_id, id, sizeof(c->text_ack_id));
    return 0;
}

static int wa_send_contact_media_encrypted(wa_ctx_t *c, const char *jid, const char *id,
                                           const char *mediatype, const uint8_t *cipher, uint32_t size) {
    if (!jid[0] || wa_strlen(jid) > 43 || wa_strlen(id) != 32 ||
        size <= 9 || size > 768) return -1;
    uint8_t bytes[1024];
    wa_wb_t w = {bytes, 0, sizeof(bytes)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 8);
    wa_wb_str(&w, "message");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, jid);
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "type"); wa_wb_str(&w, "media");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 2); wa_wb_str(&w, "participants");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 4); wa_wb_str(&w, "to");
    wa_wb_str(&w, "jid"); wa_wb_jid(&w, jid);
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 8); wa_wb_str(&w, "enc");
    wa_wb_str(&w, "v"); wa_wb_str(&w, "2");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "msg");
    wa_wb_str(&w, "mediatype"); wa_wb_str(&w, mediatype);
    wa_wb_bytes(&w, cipher, size);
    if (wa_transport_send(c, bytes, w.pos) < 0) return -1;
    wa_strlcpy(c->text_ack_id, id, sizeof(c->text_ack_id));
    return 0;
}

static int wa_send_media_conn_request(wa_ctx_t *c) {
    char id[24];
    uint32_t seq = ++c->msg_seq;
    id[0] = 'm'; id[1] = 'c';
    int p = 2;
    char d[10]; int n = 0;
    do { d[n++] = (char)('0' + (seq % 10u)); seq /= 10u; } while (seq && n < 9);
    while (n) id[p++] = d[--n];
    id[p] = '\0';
    uint8_t bytes[160];
    wa_wb_t w = {bytes, 0, sizeof(bytes)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 10);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "w:m");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "set");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "s.whatsapp.net");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 1); wa_wb_str(&w, "media_conn");
    if (wa_transport_send(c, bytes, w.pos) < 0) return -1;
    wa_strlcpy(c->media_conn_id, id, sizeof(c->media_conn_id));
    c->media_auth[0] = 0;
    c->media_host[0] = 0;
    return 0;
}

static void wa_parse_media_conn_result(wa_rd_t *r, wa_ctx_t *c) {
    int nch = wa_rd_list_size(r);
    if (nch <= 0) return;
    for (int ci = 0; ci < nch && r->pos < r->len; ci++) {
        int lsz = wa_rd_list_size(r);
        if (lsz <= 0) return;
        char tag[32]; tag[0] = 0;
        wa_rd_str_or_bytes(r, tag, sizeof(tag), 0, 0);
        int is_mc = wa_streq(tag, "media_conn");
        for (int a = 0; a < (lsz - 1) / 2; a++) {
            char k[32], v[256]; k[0] = v[0] = 0;
            wa_rd_str_or_bytes(r, k, sizeof(k), 0, 0);
            wa_rd_str_or_bytes(r, v, sizeof(v), 0, 0);
            if (is_mc && wa_streq(k, "auth")) wa_strlcpy(c->media_auth, v, sizeof(c->media_auth));
        }
        if (!(lsz & 1) && is_mc && r->pos < r->len && (r->b[r->pos] == 0xF8u || r->b[r->pos] == 0xF9u)) {
            int sub = wa_rd_list_size(r);
            for (int si = 0; si < sub && r->pos < r->len; si++) {
                int slsz = wa_rd_list_size(r);
                if (slsz <= 0) return;
                char stag[32]; stag[0] = 0;
                wa_rd_str_or_bytes(r, stag, sizeof(stag), 0, 0);
                int is_host = wa_streq(stag, "host");
                for (int sa = 0; sa < (slsz - 1) / 2; sa++) {
                    char sk[32], sv[96]; sk[0] = sv[0] = 0;
                    wa_rd_str_or_bytes(r, sk, sizeof(sk), 0, 0);
                    wa_rd_str_or_bytes(r, sv, sizeof(sv), 0, 0);
                    if (is_host && !c->media_host[0] && wa_streq(sk, "hostname"))
                        wa_strlcpy(c->media_host, sv, sizeof(c->media_host));
                }
                if (!(slsz & 1)) break;
            }
        }
    }
    if (!c->media_host[0]) wa_strlcpy(c->media_host, "mmg.whatsapp.net", sizeof(c->media_host));
}

static void wa_build_qr_string(wa_ctx_t *c) {
    char b1[48], b2[48], b3[48];
    wa_b64_enc(c->sess.noise_pub, 32, b1);
    wa_b64_enc(c->sess.ident_pub, 32, b2);
    wa_b64_enc(c->sess.adv_key, 32, b3);
    uint32_t pos = 0;
    const char *parts[4] = { c->qr_ref, b1, b2, b3 };
    for (int pi = 0; pi < 4; pi++) {
        if (pi > 0 && pos < sizeof(c->qr_string) - 1) c->qr_string[pos++] = ',';
        for (uint32_t j = 0; parts[pi][j] && pos < sizeof(c->qr_string) - 1; j++) c->qr_string[pos++] = parts[pi][j];
    }
    c->qr_string[pos] = '\0';
}

static uint64_t wa_atou64(const char *s) {
    uint64_t v = 0;
    while (s && *s >= '0' && *s <= '9') { v = v * 10ULL + (uint64_t)(*s - '0'); s++; }
    return v;
}

static int wa_key32_is_zero(const uint8_t k[32]) {
    uint8_t acc = 0;
    for (int i = 0; i < 32; i++) acc |= k[i];
    return acc == 0;
}
static void wa_ensure_keys(wa_ctx_t *c) {
    /* A session wiped by "Disconnetti" is saved with a valid magic but
     * all-zero keys: WhatsApp then closes the socket (1011) right after
     * the Noise handshake ("WA recv header"). Regenerate in that case. */
    if (c->sess.magic == WA_SESS_MAGIC &&
        !wa_key32_is_zero(c->sess.noise_priv) &&
        !wa_key32_is_zero(c->sess.ident_priv)) return;
    wa_memset(&c->sess, 0, sizeof(c->sess));
    c->sess.magic = WA_SESS_MAGIC;
    wa_rand_bytes(c, c->sess.noise_priv, 32); wa_x25519_pub(c->sess.noise_pub, c->sess.noise_priv);
    wa_rand_bytes(c, c->sess.ident_priv, 32); wa_x25519_pub(c->sess.ident_pub, c->sess.ident_priv);
    wa_rand_bytes(c, c->sess.skey_priv, 32);  wa_x25519_pub(c->sess.skey_pub, c->sess.skey_priv);
    wa_rand_bytes(c, c->sess.adv_key, 32);
    /* Firma XEdDSA reale di (0x05 || skey_pub) con ident_priv (richiesta da WhatsApp smartphone!) */
    uint8_t msg[33], rnd[64];
    msg[0] = 0x05u; wa_memcpy(msg + 1, c->sess.skey_pub, 32);
    wa_rand_bytes(c, rnd, 64);
    wa_xeddsa_sign(c->sess.skey_sig, c->sess.ident_priv, msg, 33, rnd);
}

/* Handshake Noise_XX comune (logged_in=0 -> QR pairing, logged_in=1 -> sessione salvata) */
static int wa_handshake(wa_ctx_t *c, uint32_t ip_be, uint32_t web_rev, int logged_in) {
    wa_ensure_keys(c);
    c->sock = c->io.connect_tcp(ip_be, 5222u);
    if (c->sock == -1 || c->sock == 0) { wa_strlcpy(c->last_err, "TCP 443/5222 fallito", sizeof(c->last_err)); return -1; }

    static const uint8_t pat[32] = "Noise_XX_25519_AESGCM_SHA256\0\0\0";
    wa_memcpy(c->h, pat, 32); wa_memcpy(c->salt, pat, 32); wa_memcpy(c->key, pat, 32); c->ctr = 0;
    static const uint8_t hdr[4] = {'W','A',6,3};
    wa_noise_mix_hash(c, hdr, 4);

    uint8_t eph_priv[32], eph_pub[32];
    wa_rand_bytes(c, eph_priv, 32); wa_x25519_pub(eph_pub, eph_priv);
    wa_noise_mix_hash(c, eph_pub, 32);

    uint8_t ch_in[40], hm[64];
    wa_pb_t p1 = {ch_in, 0, sizeof(ch_in)}; wa_pb_bytes(&p1, 1, eph_pub, 32);
    wa_pb_t p2 = {hm, 0, sizeof(hm)}; wa_pb_bytes(&p2, 2, ch_in, p1.pos);
    if (wa_send_frame(c, hdr, 4, hm, p2.pos) < 0) { wa_strlcpy(c->last_err, "Invio Hello fallito", sizeof(c->last_err)); return -2; }

    static uint8_t rx[1024]; uint32_t rlen = 0;
    if (wa_recv_frame(c, rx, sizeof(rx), &rlen) < 0) { wa_strlcpy(c->last_err, "ServerHello timeout", sizeof(c->last_err)); return -3; }
    const uint8_t *sh = 0, *seph = 0, *sstat_e = 0, *spay_e = 0;
    uint32_t shl = 0, sephl = 0, sstatl = 0, spayl = 0;
    if (wa_pb_find_bytes(rx, rlen, 3, &sh, &shl) < 0 ||
        wa_pb_find_bytes(sh, shl, 1, &seph, &sephl) < 0 || sephl != 32 ||
        wa_pb_find_bytes(sh, shl, 2, &sstat_e, &sstatl) < 0 ||
        wa_pb_find_bytes(sh, shl, 3, &spay_e, &spayl) < 0) {
        wa_strlcpy(c->last_err, "ServerHello invalido", sizeof(c->last_err)); return -4;
    }
    wa_noise_mix_hash(c, seph, 32);
    uint8_t ss[32], srv_stat[64], srv_cert[512];
    wa_x25519(ss, eph_priv, seph); wa_noise_mix_key(c, ss);
    if (wa_noise_dec(c, sstat_e, sstatl, srv_stat) != 32) { wa_strlcpy(c->last_err, "Decrypt static err", sizeof(c->last_err)); return -5; }
    wa_x25519(ss, eph_priv, srv_stat); wa_noise_mix_key(c, ss);
    if (wa_noise_dec(c, spay_e, spayl, srv_cert) < 0) { wa_strlcpy(c->last_err, "Decrypt cert err", sizeof(c->last_err)); return -6; }

    uint8_t cstat_e[48];
    wa_noise_enc(c, c->sess.noise_pub, 32, cstat_e);
    wa_x25519(ss, c->sess.noise_priv, seph); wa_noise_mix_key(c, ss);

    uint8_t b_ver[24], b_ua[96], b_wi[16], b_dp[48], b_pair[260], b_pay[420], b_pay_e[440], b_cf[520];
    wa_pb_t wv = {b_ver, 0, sizeof(b_ver)}; wa_pb_u32(&wv, 1, 2); wa_pb_u32(&wv, 2, 3000); wa_pb_u32(&wv, 3, web_rev);
    wa_pb_t wu = {b_ua, 0, sizeof(b_ua)};
    wa_pb_u32(&wu, 1, 14); wa_pb_bytes(&wu, 2, b_ver, wv.pos);
    wa_pb_str(&wu, 3, "000"); wa_pb_str(&wu, 4, "000"); wa_pb_str(&wu, 5, "0.1");
    wa_pb_str(&wu, 7, "Desktop"); wa_pb_str(&wu, 8, "0.1");
    wa_pb_u32(&wu, 10, 0); wa_pb_str(&wu, 11, "en"); wa_pb_str(&wu, 12, "IT");
    wa_pb_t wwi = {b_wi, 0, sizeof(b_wi)}; wa_pb_u32(&wwi, 4, 0);
    wa_pb_t wpay = {b_pay, 0, sizeof(b_pay)};
    if (logged_in && c->sess.my_user[0]) {
        wa_pb_u64(&wpay, 1, wa_atou64(c->sess.my_user));
        wa_pb_u32(&wpay, 3, 1); /* passive = true (come Baileys generateLoginNode) */
        wa_pb_bytes(&wpay, 5, b_ua, wu.pos);
        wa_pb_bytes(&wpay, 6, b_wi, wwi.pos);
        wa_pb_u32(&wpay, 12, 1); wa_pb_u32(&wpay, 13, 1);
        wa_pb_u32(&wpay, 18, c->sess.my_device);
        wa_pb_u32(&wpay, 33, 1); /* pull = true */
        wa_pb_u32(&wpay, 41, 0); /* lidDbMigrated = false */
    } else {
        wa_pb_t wdp = {b_dp, 0, sizeof(b_dp)}; wa_pb_str(&wdp, 1, "PSP Phone 78P01"); wa_pb_u32(&wdp, 3, 1); wa_pb_u32(&wdp, 4, 0);
        uint8_t regid[4] = {0,0,0x30,0x39}, ktype[1] = {5}, skeyid[3] = {0,0,1};
        static const uint8_t bhash[16] = {
            0xf2,0xfb,0x34,0x57,0xf3,0x45,0xd7,0x48,0x1f,0x25,0xdc,0xbe,0xfc,0x6c,0x53,0xe0
        };
        wa_pb_t wp = {b_pair, 0, sizeof(b_pair)};
        wa_pb_bytes(&wp, 1, regid, 4); wa_pb_bytes(&wp, 2, ktype, 1); wa_pb_bytes(&wp, 3, c->sess.ident_pub, 32);
        wa_pb_bytes(&wp, 4, skeyid, 3); wa_pb_bytes(&wp, 5, c->sess.skey_pub, 32); wa_pb_bytes(&wp, 6, c->sess.skey_sig, 64);
        wa_pb_bytes(&wp, 7, bhash, 16); wa_pb_bytes(&wp, 8, b_dp, wdp.pos);
        wa_pb_u32(&wpay, 3, 0); wa_pb_bytes(&wpay, 5, b_ua, wu.pos); wa_pb_bytes(&wpay, 6, b_wi, wwi.pos);
        wa_pb_u32(&wpay, 12, 1); wa_pb_u32(&wpay, 13, 1); wa_pb_bytes(&wpay, 19, b_pair, wp.pos);
    }

    int pel = wa_noise_enc(c, b_pay, wpay.pos, b_pay_e);
    uint8_t cf_in[512];
    wa_pb_t wci = {cf_in, 0, sizeof(cf_in)}; wa_pb_bytes(&wci, 1, cstat_e, 48); wa_pb_bytes(&wci, 2, b_pay_e, (uint32_t)pel);
    wa_pb_t wcf = {b_cf, 0, sizeof(b_cf)}; wa_pb_bytes(&wcf, 4, cf_in, wci.pos);
    if (wa_send_frame(c, 0, 0, b_cf, wcf.pos) < 0) { wa_strlcpy(c->last_err, "ClientFinish err", sizeof(c->last_err)); return -7; }

    wa_hkdf_2(c->salt, 0, 0, c->wkey, c->rkey);
    c->wctr = 0; c->rctr = 0;
    return 0;
}

/* Estrae il primo "2@..." da un frame WABinary pair-device */
static int wa_extract_qr_ref(const uint8_t *tr, uint32_t tlen, char *out, uint32_t cap) {
    for (uint32_t i = 0; i + 20 < tlen; i++) {
        if (tr[i] == '2' && tr[i+1] == '@') {
            uint32_t k = 0;
            while (i + k < tlen && k + 1 < cap && tr[i+k] >= 0x21 && tr[i+k] <= 0x7E) {
                out[k] = (char)tr[i+k]; k++;
            }
            out[k] = '\0';
            return 1;
        }
    }
    return 0;
}

static int wa_pb_find_u32(const uint8_t *buf, uint32_t len, uint32_t field, uint32_t *out) {
    uint32_t pos = 0;
    while (pos < len) {
        uint64_t tag = 0; int sh = 0;
        while (pos < len) { uint8_t b = buf[pos++]; tag |= (uint64_t)(b & 0x7fu) << sh; sh += 7; if (!(b & 0x80u)) break; }
        uint32_t f = (uint32_t)(tag >> 3), wt = (uint32_t)(tag & 7u);
        if (wt == 0u) {
            uint64_t v = 0; sh = 0;
            while (pos < len) { uint8_t b = buf[pos++]; v |= (uint64_t)(b & 0x7fu) << sh; sh += 7; if (!(b & 0x80u)) break; }
            if (f == field) { *out = (uint32_t)v; return 0; }
        } else if (wt == 2u) {
            uint64_t l = 0; sh = 0;
            while (pos < len) { uint8_t b = buf[pos++]; l |= (uint64_t)(b & 0x7fu) << sh; sh += 7; if (!(b & 0x80u)) break; }
            if (pos + l > len) return -1;
            pos += (uint32_t)l;
        } else if (wt == 5u) pos += 4;
        else if (wt == 1u) pos += 8;
        else return -1;
    }
    return -1;
}

static void wa_fmt_diag(char *out, uint32_t cap, const char *pfx, int v1, int v2) {
    uint32_t p = 0;
    while (pfx && *pfx && p + 1 < cap) out[p++] = *pfx++;
    int vals[2] = {v1, v2};
    for (int vi = 0; vi < 2; vi++) {
        if (vi == 1 && p + 1 < cap) out[p++] = '/';
        int v = vals[vi];
        if (v < 0 && p + 1 < cap) { out[p++] = '-'; v = -v; }
        char d[12]; int dn = 0;
        if (v == 0) d[dn++] = '0';
        else while (v && dn < 10) { d[dn++] = (char)('0' + (v % 10)); v /= 10; }
        while (dn > 0 && p + 1 < cap) out[p++] = d[--dn];
    }
    if (cap) out[p] = '\0';
}

/* Gestisce pair-success: verifica HMAC, firma ADVSignedDeviceIdentity con XEdDSA e invia pair-device-sign */
static int wa_process_pair_success(wa_ctx_t *c, const char *iq_id, const uint8_t *tr, uint32_t tlen) {
    /* Cerca il JID dispositivo (es. 39333...:12@s.whatsapp.net) e il blocco ADVSignedDeviceIdentityHMAC.
     * Salva sempre la posizione prima di leggere blob/JID per non saltare mai oltre il blocco reale! */
    wa_rd_t r = {tr, 1, tlen};
    const uint8_t *dev_id_blob = 0; uint32_t dev_id_len = 0;
    while (r.pos < r.len) {
        uint32_t spos = r.pos;
        uint8_t b = r.b[r.pos];
        if (b == 0xF7u) { /* AD_JID: prendi SOLO il primo (device jid 39...@s.whatsapp.net, non il lid successivo!) */
            char jid[48]; jid[0] = 0;
            wa_rd_str_or_bytes(&r, jid, sizeof(jid), 0, 0);
            if (!c->sess.my_user[0] && jid[0] >= '0' && jid[0] <= '9' && wa_strlen(jid) >= 10) {
                wa_strlcpy(c->sess.jid, jid, sizeof(c->sess.jid));
                uint32_t ui = 0;
                while (jid[ui] >= '0' && jid[ui] <= '9' && ui + 1 < sizeof(c->sess.my_user)) {
                    c->sess.my_user[ui] = jid[ui]; ui++;
                }
                c->sess.my_user[ui] = '\0';
                c->sess.my_device = 0;
                if (jid[ui] == ':') {
                    ui++;
                    while (jid[ui] >= '0' && jid[ui] <= '9') {
                        c->sess.my_device = (uint16_t)(c->sess.my_device * 10u + (uint16_t)(jid[ui] - '0'));
                        ui++;
                    }
                }
            } else if (c->sess.my_user[0]) {
                /* gia' salvato il JID principale */
            } else {
                r.pos = spos + 1;
            }
        } else if (b == 0xFCu || b == 0xFDu) {
            const uint8_t *blob = 0; uint32_t blen = 0;
            wa_rd_str_or_bytes(&r, 0, 0, &blob, &blen);
            int matched = 0;
            if (blob && blen >= 80 && blen <= 900) {
                const uint8_t *det = 0, *hm = 0; uint32_t detl = 0, hml = 0;
                if (wa_pb_find_bytes(blob, blen, 1, &det, &detl) == 0 &&
                    wa_pb_find_bytes(blob, blen, 2, &hm, &hml) == 0 && hml == 32) {
                    uint8_t calc[32];
                    wa_hmac_sha256(c->sess.adv_key, 32, det, detl, calc);
                    int ok = 1;
                    for (int i = 0; i < 32; i++) if (calc[i] != hm[i]) { ok = 0; break; }
                    if (ok) { dev_id_blob = det; dev_id_len = detl; matched = 1; }
                }
            }
            if (!matched) r.pos = spos + 1;
        } else {
            r.pos++;
        }
    }
    /* Most IQ nodes are not pair-success responses. Absence of the signed
     * device identity is therefore a normal non-match, not a pairing error. */
    if (!dev_id_blob) return -1;

    /* Estrae details (f1), accountSignatureKey (f2), accountSignature (f3) da ADVSignedDeviceIdentity */
    const uint8_t *f_det = 0, *f_ask = 0, *f_asig = 0;
    uint32_t f_detl = 0, f_askl = 0, f_asigl = 0;
    if (wa_pb_find_bytes(dev_id_blob, dev_id_len, 1, &f_det, &f_detl) != 0 ||
        wa_pb_find_bytes(dev_id_blob, dev_id_len, 2, &f_ask, &f_askl) != 0 || f_askl != 32 ||
        wa_pb_find_bytes(dev_id_blob, dev_id_len, 3, &f_asig, &f_asigl) != 0) return -2;

    wa_memcpy(c->sess.account_sig_key, f_ask, 32);

    /* Estrae keyIndex (field 3 varint!) da ADVDeviceIdentity (f_det) */
    uint32_t key_idx = 0;
    (void)wa_pb_find_u32(f_det, f_detl, 3, &key_idx);
    char kidx_str[12];
    {
        char tmp[12]; int tn = 0, p = 0;
        uint32_t v = key_idx;
        if (v == 0) tmp[tn++] = '0';
        else while (v && tn < 10) { tmp[tn++] = (char)('0' + (v % 10u)); v /= 10u; }
        while (tn > 0) kidx_str[p++] = tmp[--tn];
        kidx_str[p] = '\0';
    }

    /* Firma XEdDSA ufficiale WhatsApp: "\x06\x01" || f_det || ident_pub || f_ask con ident_priv! */
    uint8_t to_sign[544], dev_sig[64], rnd[64];
    if (2 + f_detl + 32 + 32 > sizeof(to_sign)) return -3;
    to_sign[0] = 0x06u; to_sign[1] = 0x01u;
    wa_memcpy(to_sign + 2, f_det, f_detl);
    wa_memcpy(to_sign + 2 + f_detl, c->sess.ident_pub, 32);
    wa_memcpy(to_sign + 2 + f_detl + 32, f_ask, 32);
    wa_rand_bytes(c, rnd, 64);
    wa_xeddsa_sign(dev_sig, c->sess.ident_priv, to_sign, 2 + f_detl + 64, rnd);

    /* Costruisce ADVSignedDeviceIdentity di risposta (f1=details, f3=accountSig, f4=deviceSig) */
    uint8_t reply_pb[512]; wa_pb_t rp = {reply_pb, 0, sizeof(reply_pb)};
    wa_pb_bytes(&rp, 1, f_det, f_detl);
    wa_pb_bytes(&rp, 3, f_asig, f_asigl);
    wa_pb_bytes(&rp, 4, dev_sig, 64);
    {   /* 78P01: kept for <device-identity> in the first message to a new device */
        wa_pb_t ap = {wa_adv_blob, 0, sizeof(wa_adv_blob)};
        wa_pb_bytes(&ap, 1, f_det, f_detl);
        wa_pb_bytes(&ap, 2, f_ask, 32);
        wa_pb_bytes(&ap, 3, f_asig, f_asigl);
        wa_pb_bytes(&ap, 4, dev_sig, 64);
        wa_adv_len = ap.pos <= sizeof(wa_adv_blob) ? ap.pos : 0;
    }

    /* Invia <iq id=iq_id to="s.whatsapp.net" type="result"><pair-device-sign><device-identity key-index=...>reply_pb</device-identity></pair-device-sign></iq> */
    uint8_t out[720]; wa_wb_t w = {out, 0, sizeof(out)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 8);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id");   wa_wb_str(&w, iq_id);
    wa_wb_str(&w, "to");   wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "result");
    wa_wb_list(&w, 1); /* 1 child: pair-device-sign */
    wa_wb_list(&w, 2);
    wa_wb_str(&w, "pair-device-sign");
    wa_wb_list(&w, 1); /* 1 child: device-identity */
    wa_wb_list(&w, 4); /* tag + key-index attr + bytes */
    wa_wb_str(&w, "device-identity");
    wa_wb_str(&w, "key-index"); wa_wb_str(&w, kidx_str);
    wa_wb_bytes(&w, reply_pb, rp.pos);

    if (wa_transport_send(c, out, w.pos) < 0) return -4;
    c->sess.paired = 1u;
    return 0;
}

/* Walk binary node content with a depth limit. Recognize only a direct
 * <enc type="pkmsg"> child of the message, not matches inside ciphertext. */
static int wa_scan_message_content(wa_rd_t *r, wa_event_t *ev, unsigned depth) {
    if (r->pos >= r->len || depth > 6) return -1;
    uint8_t token = r->b[r->pos];
    if (token != 0xf8u && token != 0xf9u)
        return wa_rd_str_or_bytes(r, 0, 0, 0, 0) < 0 ? -1 : 0;
    int children = wa_rd_list_size(r);
    for (int i = 0; i < children; i++) {
        int fields = wa_rd_list_size(r);
        char tag[16];
        int enc_type = 0;
        if (fields < 1 || wa_rd_str_or_bytes(r, tag, sizeof(tag), 0, 0) < 0) return -1;
        for (int attr = 0; attr < (fields - 1) / 2; attr++) {
            char key[16], value[16];
            if (wa_rd_str_or_bytes(r, key, sizeof(key), 0, 0) < 0 ||
                wa_rd_str_or_bytes(r, value, sizeof(value), 0, 0) < 0) return -1;
            if (wa_streq(key, "type")) {
                if (wa_streq(value, "pkmsg")) enc_type = 1;
                else if (wa_streq(value, "msg")) enc_type = 2;
                else if (wa_streq(value, "skmsg")) enc_type = 3;
            }
        }
        if (fields & 1) continue;
        if (!depth && enc_type == 1 && wa_streq(tag, "enc")) {
            if (wa_rd_str_or_bytes(r, 0, 0, &ev->prekey_payload, &ev->prekey_size) != 2)
                return -1;
        } else if (!depth && enc_type == 2 && wa_streq(tag, "enc")) {
            if (wa_rd_str_or_bytes(r, 0, 0, &ev->signal_payload, &ev->signal_size) != 2)
                return -1;
        } else if (!depth && enc_type == 3 && wa_streq(tag, "enc")) {
            if (wa_rd_str_or_bytes(r, 0, 0, &ev->skmsg_payload, &ev->skmsg_size) != 2)
                return -1;
        } else if (!depth && wa_streq(tag, "device-identity")) {
            if (wa_rd_str_or_bytes(r, 0, 0, &ev->device_identity,
                                   &ev->device_identity_size) != 2)
                return -1;
        } else if (wa_scan_message_content(r, ev, depth + 1) < 0) return -1;
    }
    return children < 0 ? -1 : 0;
}

/* Like wa_transport_send, for big nodes: encrypts in place, buf needs len + 16 bytes. */
static int wa_transport_send_inplace(wa_ctx_t *c, uint8_t *buf, uint32_t len, uint32_t cap) {
    if (len + 16 > cap || len > 0xFFFFF0u) return -1;
    uint8_t iv[12]; wa_noise_iv(c->wctr++, iv);
    wa_aes256_gcm(c->wkey, iv, 0, 0, buf, len, buf, buf + len, 1);
    return wa_send_frame(c, 0, 0, buf, len + 16);
}

static void wa_set_iq_id(wa_ctx_t *c, char id[24], const char *prefix) {
    static const char hex[] = "0123456789abcdef";
    uint32_t seq = ++c->msg_seq, n = 0;
    while (prefix[n] && n < 8) { id[n] = prefix[n]; n++; }
    for (unsigned i = 0; i < 8; i++) id[n + i] = hex[(seq >> (28 - 4 * i)) & 15u];
    id[n + 8] = 0;
}

/* v406: own "Info" line: <iq xmlns="status" type="set"><status>text</status></iq> */
static int wa_send_set_about(wa_ctx_t *c, const char *text) {
    uint32_t n = wa_strlen(text);
    if (n > 139) return -1;
    char id[24]; wa_set_iq_id(c, id, "st-");
    uint8_t buffer[400];
    wa_wb_t w = {buffer, 0, sizeof(buffer)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 9);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "set");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "status");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 2);
    wa_wb_str(&w, "status");
    wa_wb_bytes(&w, (const uint8_t *)text, n);
    if (w.pos >= w.cap || wa_transport_send(c, buffer, w.pos) < 0) return -1;
    wa_strlcpy(c->set_request_id, id, sizeof(c->set_request_id));
    return 0;
}

/* v406: block / unblock: <iq xmlns="blocklist" type="set"><item action="block|unblock" jid=".."/></iq> */
static int wa_send_blocklist(wa_ctx_t *c, const char *jid, int block) {
    if (!jid[0] || wa_strlen(jid) > 47) return -1;
    char id[24]; wa_set_iq_id(c, id, "bl-");
    uint8_t buffer[300];
    wa_wb_t w = {buffer, 0, sizeof(buffer)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 9);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "set");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "blocklist");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 5);
    wa_wb_str(&w, "item");
    wa_wb_str(&w, "action"); wa_wb_str(&w, block ? "block" : "unblock");
    wa_wb_str(&w, "jid"); wa_wb_jid(&w, jid);
    if (w.pos >= w.cap || wa_transport_send(c, buffer, w.pos) < 0) return -1;
    wa_strlcpy(c->set_request_id, id, sizeof(c->set_request_id));
    return 0;
}

/* v406: own profile photo: <iq xmlns="w:profile:picture" type="set"><picture type="image">JPEG</picture></iq>
 * The node is built in work (cap bytes), which must not overlap jpeg. */
static int wa_send_set_picture(wa_ctx_t *c, const uint8_t *jpeg, uint32_t n, uint8_t *work, uint32_t cap) {
    if (!n || n > 0xFFFFFu || n + 256u > cap) return -1;
    char id[24]; wa_set_iq_id(c, id, "pp-");
    wa_wb_t w = {work, 0, cap - 16u};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 9);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "set");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "w:profile:picture");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 4);
    wa_wb_str(&w, "picture");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "image");
    wa_wb_bytes(&w, jpeg, n);
    if (w.pos >= w.cap || wa_transport_send_inplace(c, work, w.pos, cap) < 0) return -1;
    wa_strlcpy(c->set_request_id, id, sizeof(c->set_request_id));
    return 0;
}

static int wa_request_profile_picture(wa_ctx_t *c, const char *jid) {
    if (!jid[0] || wa_strlen(jid) > 47) return -1;
    char id[24];
    static const char hex[] = "0123456789abcdef";
    uint32_t seq = ++c->msg_seq;
    wa_memcpy(id, "pic-", 4);
    for (unsigned i = 0; i < 8; i++) id[4 + i] = hex[(seq >> (28 - 4 * i)) & 15u];
    id[12] = 0;
    uint8_t buffer[256];
    wa_wb_t w = {buffer, 0, sizeof(buffer)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 12);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "target"); wa_wb_jid(&w, jid);
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "get");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "w:profile:picture");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 5);
    wa_wb_str(&w, "picture");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "preview");
    wa_wb_str(&w, "query"); wa_wb_str(&w, "url");
    if (wa_transport_send(c, buffer, w.pos) < 0) return -1;
    wa_strlcpy(c->picture_request_id, id, sizeof(c->picture_request_id));
    return 0;
}

static void wa_parse_picture_result(wa_rd_t *r, wa_event_t *ev) {
    int count = wa_rd_list_size(r);
    for (int i = 0; i < count; i++) {
        int fields = wa_rd_list_size(r);
        char tag[16];
        if (fields < 1 || wa_rd_str_or_bytes(r, tag, sizeof(tag), 0, 0) < 0) return;
        for (int attr = 0; attr < (fields - 1) / 2; attr++) {
            char key[16];
            const uint8_t *bytes;
            uint32_t size;
            if (wa_rd_str_or_bytes(r, key, sizeof(key), 0, 0) < 0 ||
                wa_rd_str_or_bytes(r, 0, 0, &bytes, &size) < 0) return;
            if (wa_streq(tag, "picture") && wa_streq(key, "url") &&
                bytes && size < sizeof(ev->picture_url)) {
                wa_memcpy(ev->picture_url, bytes, size);
                ev->picture_url[size] = 0;
                return;
            }
        }
        if (!(fields & 1) && wa_scan_message_content(r, ev, 1) < 0) return;
    }
}

/* Legge e processa il prossimo frame transport (ping, QR refresh, pair-success, messaggi!) */
#ifdef WA_HOST_DIAGNOSTIC
/* PC tools only: print a WABinary node tree (tags, attributes, binary sizes).
 * Used to study call offers; never compiled into the phone app. */
static void wa_dump_value(wa_rd_t *r) {
    char s[96]; const uint8_t *b = 0; uint32_t n = 0;
    int k = wa_rd_str_or_bytes(r, s, sizeof(s), &b, &n);
    int printable = 1;
    for (uint32_t i = 0; b && i < n; i++) if (b[i] < 32 || b[i] > 126) { printable = 0; break; }
    if (k == 2 && b && !printable) {
        fprintf(stderr, "<%u byte:", (unsigned)n);
        for (uint32_t i = 0; i < n && i < 24; i++) fprintf(stderr, "%02x", b[i]);
        fprintf(stderr, n > 24 ? "...>" : ">");
    } else fprintf(stderr, "\"%s\"", s);
}
static int wa_dump_node(wa_rd_t *r, int depth) {
    if (depth > 8 || r->pos >= r->len) return -1;
    int lsz = wa_rd_list_size(r);
    if (lsz <= 0) return -1;
    char tag[48]; tag[0] = 0;
    wa_rd_str_or_bytes(r, tag, sizeof(tag), 0, 0);
    fprintf(stderr, "%*s<%s", depth * 2, "", tag[0] ? tag : "?");
    for (int i = 0; i < (lsz - 1) / 2; i++) {
        char k[48]; k[0] = 0;
        wa_rd_str_or_bytes(r, k, sizeof(k), 0, 0);
        fprintf(stderr, " %s=", k[0] ? k : "?");
        wa_dump_value(r);
    }
    if (lsz & 1) { fprintf(stderr, "/>\n"); return 0; }
    if (r->pos < r->len && (r->b[r->pos] == 0xF8u || r->b[r->pos] == 0xF9u)) {
        fprintf(stderr, ">\n");
        int children = wa_rd_list_size(r);
        for (int i = 0; i < children; i++) if (wa_dump_node(r, depth + 1) < 0) return -1;
        fprintf(stderr, "%*s</%s>\n", depth * 2, "", tag);
    } else {
        fprintf(stderr, ">");
        wa_dump_value(r);
        fprintf(stderr, "</%s>\n", tag);
    }
    return 0;
}
#endif

/* Recursively extract <enc>, <relay> (<key>, <token>, <te2>, <participant>),
 * and <relaylatency><te> from a <call> or <ack class="call"> node. */
static void wa_parse_call_tree(wa_ctx_t *c, wa_rd_t *r, int nch, const char *peer_pid, int depth) {
    if (depth > 4) return;
    for (int ci = 0; ci < nch && r->pos < r->len; ci++) {
        int lsz = wa_rd_list_size(r);
        if (lsz < 1) continue;
        char tag[24]; tag[0] = 0;
        if (wa_rd_str_or_bytes(r, tag, sizeof(tag), 0, 0) < 0) return;
        int nattr = (lsz - 1) / 2;
        char a_type[16] = "", a_id[12] = "", a_pid[16] = "", a_ppid[16] = "", a_jid[48] = "";
        char a_rname[24] = "", a_tid[8] = "", a_atid[8] = "", a_fna[4] = "", a_lat[16] = "";
        for (int a = 0; a < nattr; a++) {
            char k[24], v[48]; k[0] = 0; v[0] = 0;
            if (wa_rd_str_or_bytes(r, k, sizeof(k), 0, 0) < 0 ||
                wa_rd_str_or_bytes(r, v, sizeof(v), 0, 0) < 0) return;
            if (wa_streq(k, "type")) wa_strlcpy(a_type, v, sizeof(a_type));
            else if (wa_streq(k, "id")) wa_strlcpy(a_id, v, sizeof(a_id));
            else if (wa_streq(k, "pid")) wa_strlcpy(a_pid, v, sizeof(a_pid));
            else if (wa_streq(k, "peer_pid")) wa_strlcpy(a_ppid, v, sizeof(a_ppid));
            else if (wa_streq(k, "jid")) wa_strlcpy(a_jid, v, sizeof(a_jid));
            else if (wa_streq(k, "relay_name")) wa_strlcpy(a_rname, v, sizeof(a_rname));
            else if (wa_streq(k, "token_id")) wa_strlcpy(a_tid, v, sizeof(a_tid));
            else if (wa_streq(k, "auth_token_id")) wa_strlcpy(a_atid, v, sizeof(a_atid));
            else if (wa_streq(k, "is_fna")) wa_strlcpy(a_fna, v, sizeof(a_fna));
            else if (wa_streq(k, "latency")) wa_strlcpy(a_lat, v, sizeof(a_lat));
        }
        if (!(lsz & 1) && r->pos < r->len) {
            uint8_t nxt = r->b[r->pos];
            if (nxt == 0xF8u || nxt == 0xF9u || nxt == 0x00u) {
                int sub = wa_rd_list_size(r);
                const char *pp = a_ppid[0] ? a_ppid : peer_pid;
                if (wa_streq(tag, "relay")) {
                    c->call_relay.valid = 1;
                    c->call_relay.ep_cnt = 0;
                    c->call_relay.token_cnt = 0;
                    c->call_relay.key_len = 0;
                }
                if (sub > 0) wa_parse_call_tree(c, r, sub, pp, depth + 1);
            } else {
                const uint8_t *bp = 0; uint32_t bl = 0;
                char sv[64]; sv[0] = 0;
                int rt = wa_rd_str_or_bytes(r, sv, sizeof(sv), &bp, &bl);
                const uint8_t *raw = (rt == 2 && bp) ? bp : (const uint8_t *)sv;
                uint32_t rlen = (rt == 2 && bp) ? bl : wa_strlen(sv);
                if (wa_streq(tag, "enc") && rlen > 0 && rlen <= sizeof(c->call_relay.enc_buf)) {
                    wa_memcpy(c->call_relay.enc_buf, raw, rlen);
                    c->call_relay.enc_len = (uint16_t)rlen;
                    c->call_relay.enc_is_pkmsg = wa_streq(a_type, "pkmsg") ? 1u : 0u;
                    c->call_relay.has_enc = 1;
                } else if (wa_streq(tag, "key") && rlen > 0 && rlen <= sizeof(c->call_relay.key_buf)) {
                    wa_memcpy(c->call_relay.key_buf, raw, rlen);
                    c->call_relay.key_len = (uint8_t)rlen;
                    c->call_relay.valid = 1;
                } else if (wa_streq(tag, "token") && rlen > 0 && rlen <= 128u) {
                    uint32_t tid = a_id[0] ? (uint32_t)wa_atou64(a_id) : (uint32_t)c->call_relay.token_cnt;
                    if (tid < 8u) {
                        wa_memcpy(c->call_relay.token_buf[tid], raw, rlen);
                        c->call_relay.token_len[tid] = (uint8_t)rlen;
                        if (tid + 1u > c->call_relay.token_cnt) c->call_relay.token_cnt = (uint8_t)(tid + 1u);
                        c->call_relay.valid = 1;
                    }
                } else if (wa_streq(tag, "te2") && rlen == 6u && c->call_relay.ep_cnt < 8u) {
                    uint8_t ei = c->call_relay.ep_cnt++;
                    c->call_relay.ep[ei].ip_be = ((uint32_t)raw[0] << 24) | ((uint32_t)raw[1] << 16) |
                                                 ((uint32_t)raw[2] << 8) | (uint32_t)raw[3];
                    c->call_relay.ep[ei].port = (uint16_t)(((uint16_t)raw[4] << 8) | raw[5]);
                    c->call_relay.ep[ei].token_id = (uint8_t)wa_atou64(a_tid);
                    c->call_relay.ep[ei].auth_token_id = (uint8_t)wa_atou64(a_atid);
                    c->call_relay.ep[ei].is_fna = wa_streq(a_fna, "1") ? 1u : 0u;
                    wa_strlcpy(c->call_relay.ep[ei].relay_name, a_rname, sizeof(c->call_relay.ep[ei].relay_name));
                    c->call_relay.valid = 1;
                } else if (wa_streq(tag, "te") && a_lat[0] && rlen > 0 && rlen <= 8u && c->call_relay.rl_cnt < 4u) {
                    uint8_t ri = c->call_relay.rl_cnt++;
                    uint32_t lv = (uint32_t)wa_atou64(a_lat);
                    c->call_relay.rl[ri].latency_ms = lv >= 0x02000000u ? (lv - 0x02000000u) : 25u;
                    wa_strlcpy(c->call_relay.rl[ri].relay_name, a_rname, sizeof(c->call_relay.rl[ri].relay_name));
                    wa_memcpy(c->call_relay.rl[ri].addr_bytes, raw, rlen);
                    c->call_relay.rl[ri].addr_len = (uint8_t)rlen;
                }
            }
        }
        if (wa_streq(tag, "participant") && peer_pid && peer_pid[0] && wa_streq(a_pid, peer_pid) && a_jid[0]) {
            wa_strlcpy(c->call_relay.peer_jid, a_jid, sizeof(c->call_relay.peer_jid));
        }
    }
}

static int wa_poll_frame(wa_ctx_t *c, wa_event_t *ev) {
    wa_memset(ev, 0, sizeof(*ev));
    static uint8_t wire[WA_RX_FRAME_CAP], inflated[WA_RX_INFLATE_CAP];
    uint8_t *tr = wire;
    uint32_t tlen = 0;
    if (wa_transport_recv(c, wire, sizeof(wire), &tlen) < 0) {
        ev->type = WA_EV_DISCONNECTED;
        return -1;
    }
    ev->frame_size = tlen;
    if (tlen < 3) return 0;
    /* Salta byte flags (0x00 = non compresso; 0x02 = zlib compresso) */
    if (tr[0] & 0x02u) {
        ev->compressed = 1;
        int n = c->io.inflate_frame
            ? c->io.inflate_frame(wire + 1, tlen - 1, inflated + 1, sizeof(inflated) - 1)
            : -1;
        if (n <= 0) {
            wa_fmt_diag(c->last_err, sizeof(c->last_err), "zlib ", (int)tlen, n);
            return 0;
        }
        inflated[0] = 0;
        tr = inflated;
        tlen = (uint32_t)n + 1;
    }

    wa_rd_t r = {tr, 1, tlen};
    int lsz = wa_rd_list_size(&r);
    if (lsz <= 0) return 0;
    char tag[32]; tag[0] = 0;
    wa_rd_str_or_bytes(&r, tag, sizeof(tag), 0, 0);

    /* Legge gli attributi del nodo radice */
    int nattr = (lsz - 1) / 2;
    char a_id[40], a_type[24], a_from[48], a_xmlns[24], a_notify[28], a_code[24];
    char ack_class[16] = {0}, participant[48] = {0};
    a_id[0]=0; a_type[0]=0; a_from[0]=0; a_xmlns[0]=0; a_notify[0]=0; a_code[0]=0;
    for (int i = 0; i < nattr; i++) {
        char k[24], v[48]; k[0]=0; v[0]=0;
        wa_rd_str_or_bytes(&r, k, sizeof(k), 0, 0);
        wa_rd_str_or_bytes(&r, v, sizeof(v), 0, 0);
        if (wa_streq(k, "id")) wa_strlcpy(a_id, v, sizeof(a_id));
        else if (wa_streq(k, "type")) wa_strlcpy(a_type, v, sizeof(a_type));
        else if (wa_streq(k, "from")) wa_strlcpy(a_from, v, sizeof(a_from));
        else if (wa_streq(k, "xmlns")) wa_strlcpy(a_xmlns, v, sizeof(a_xmlns));
        else if (wa_streq(k, "notify") || wa_streq(k, "pushname")) wa_strlcpy(a_notify, v, sizeof(a_notify));
        else if (wa_streq(k, "t")) ev->message_time = (uint32_t)wa_atou64(v);
        else if (wa_streq(k, "participant")) wa_strlcpy(participant, v, sizeof(participant));
        else if (wa_streq(k, "class")) wa_strlcpy(ack_class, v, sizeof(ack_class));
        else if (wa_streq(k, "code") || wa_streq(k, "reason") || wa_streq(k, "error")) wa_strlcpy(a_code, v, sizeof(a_code));
    }

#ifdef WA_HOST_DIAGNOSTIC
    /* Host test reports protocol node classes without exposing message data. */
    fprintf(stderr, "[wa-node] tag=%s type=%s xmlns=%s code=%s\n", tag, a_type, a_xmlns, a_code);
#endif

    if (wa_streq(tag, "ack") && wa_streq(ack_class, "call")) {
        if (!(lsz & 1) && r.pos < r.len && (r.b[r.pos] == 0xf8u || r.b[r.pos] == 0xf9u)) {
            int nch = wa_rd_list_size(&r);
            uint8_t had = c->call_relay.valid;
            if (nch > 0) wa_parse_call_tree(c, &r, nch, 0, 0);
            if (c->call_relay.valid && (!had || c->call_relay.ep_cnt > 0)) {
                ev->type = WA_EV_CALL_RELAY;
                return 0;
            }
        }
        return 0;
    }
    if (wa_streq(tag, "ack") && wa_streq(ack_class, "message") && c->text_ack_id[0] &&
        wa_streq(a_id, c->text_ack_id)) {
        ev->type = a_code[0] || wa_streq(a_type, "error") ? WA_EV_TEXT_REJECTED : WA_EV_TEXT_ACK;
        c->text_ack_id[0] = 0;
        return 0;
    }

    if (wa_streq(tag, "success")) {
        ev->type = WA_EV_AUTH_SUCCESS;
    } else if (wa_streq(tag, "failure") || wa_streq(tag, "stream:error")) {
        ev->type = WA_EV_AUTH_FAILURE;
        if (a_code[0]) wa_fmt_diag(c->last_err, sizeof(c->last_err), "WA auth ", (int)wa_atou64(a_code), (int)tlen);
        else wa_strlcpy(c->last_err, "WhatsApp ha rifiutato la sessione", sizeof(c->last_err));
    } else if (wa_streq(tag, "iq")) {
        if (c->raw_iq_id[0] && wa_streq(a_id, c->raw_iq_id) && c->raw_iq_buf) {
            uint32_t n = tlen - 1 < c->raw_iq_cap ? tlen - 1 : 0;
            wa_memcpy(c->raw_iq_buf, tr + 1, n);
            c->raw_iq_len = n;
            c->raw_iq_id[0] = 0;
            c->raw_iq_done = wa_streq(a_type, "result") ? 1 : 2;
            return 0;
        }
        if (c->picture_request_id[0] && wa_streq(a_id, c->picture_request_id) &&
            (wa_streq(a_type, "result") || wa_streq(a_type, "error"))) {
            ev->type = WA_EV_PROFILE_PICTURE;
            c->picture_request_id[0] = 0;
            if (wa_streq(a_type, "result") && !(lsz & 1))
                wa_parse_picture_result(&r, ev);
            return 0;
        }
        if (c->set_request_id[0] && wa_streq(a_id, c->set_request_id) &&
            (wa_streq(a_type, "result") || wa_streq(a_type, "error"))) {
            ev->type = WA_EV_IQ_SET;
            wa_strlcpy(ev->text, wa_streq(a_type, "result") ? "ok" : "error", sizeof(ev->text));
            c->set_request_id[0] = 0;
            return 0;
        }
        if (c->media_conn_id[0] && wa_streq(a_id, c->media_conn_id) &&
            (wa_streq(a_type, "result") || wa_streq(a_type, "error"))) {
            ev->type = WA_EV_MEDIA_CONN;
            c->media_conn_id[0] = 0;
            if (wa_streq(a_type, "result") && !(lsz & 1))
                wa_parse_media_conn_result(&r, c);
            return 0;
        }
        if (wa_streq(a_xmlns, "w:p") && a_id[0]) {
            (void)wa_send_iq_result(c, a_id);
            return 0;
        }
        /* Cerca pair-device (nuovo QR ref) o pair-success */
        if (wa_extract_qr_ref(tr, tlen, c->qr_ref, sizeof(c->qr_ref))) {
            if (a_id[0]) (void)wa_send_iq_result(c, a_id);
            wa_build_qr_string(c);
            ev->type = WA_EV_QR_REFRESH;
            return 0;
        }
        /* Verifica se contiene pair-success */
        int psrc = wa_process_pair_success(c, a_id[0] ? a_id : "1", tr, tlen);
        if (psrc == 0) {
            ev->type = WA_EV_PAIR_SUCCESS;
            return 0;
        }
        if (psrc < -1) wa_fmt_diag(c->last_err, sizeof(c->last_err), "ps-err ", psrc, (int)tlen);
        /* Answer every server IQ request. Some servers omit xmlns on the
         * generic ping/get node; leaving it unanswered closes the stream. */
        if (a_id[0] && (wa_streq(a_type, "set") || wa_streq(a_type, "get")))
            (void)wa_send_iq_result(c, a_id);
    } else if (wa_streq(tag, "message")) {
        if (a_id[0] && a_from[0]) {
            if (c->defer_message_ack) {
                wa_strlcpy(c->pending_ack_id, a_id, sizeof(c->pending_ack_id));
                wa_strlcpy(c->pending_ack_from, a_from, sizeof(c->pending_ack_from));
                wa_strlcpy(c->pending_ack_participant, participant, sizeof(c->pending_ack_participant));
            } else (void)wa_send_ack_p(c, "message", a_id, a_from, participant);
        }
        wa_strlcpy(ev->participant, participant, sizeof(ev->participant));
        ev->type = WA_EV_MESSAGE;
        wa_strlcpy(ev->from_jid, a_from, sizeof(ev->from_jid));
        wa_strlcpy(ev->push_name, a_notify[0] ? a_notify : a_from, sizeof(ev->push_name));
        wa_strlcpy(ev->msg_id, a_id, sizeof(ev->msg_id));
        if (!(lsz & 1)) {
            wa_rd_t content = r;
            if (wa_scan_message_content(&content, ev, 0) < 0) {
                ev->prekey_payload = 0;
                ev->prekey_size = 0;
                ev->signal_payload = 0;
                ev->signal_size = 0;
                ev->device_identity = 0;
                ev->device_identity_size = 0;
            }
        }
        /* Cerca contenuto testuale o tipo media nel payload */
        ev->text[0] = '\0';
        for (uint32_t i = r.pos; i + 4 < tlen; i++) {
            if (tr[i] == 'a' && tr[i+1] == 'u' && tr[i+2] == 'd' && tr[i+3] == 'i' && tr[i+4] == 'o') ev->is_audio = 1;
            if (tr[i] == 'i' && tr[i+1] == 'm' && tr[i+2] == 'a' && tr[i+3] == 'g' && tr[i+4] == 'e') ev->is_photo = 1;
        }
        if (ev->is_audio) wa_strlcpy(ev->text, "[Messaggio vocale WhatsApp]", sizeof(ev->text));
        else if (ev->is_photo) wa_strlcpy(ev->text, "[Foto WhatsApp]", sizeof(ev->text));
        else wa_strlcpy(ev->text, "[Nuovo messaggio cifrato E2E]", sizeof(ev->text));
    } else if (wa_streq(tag, "call")) {
#ifdef WA_HOST_DIAGNOSTIC
        { wa_rd_t d = {tr, 1, tlen}; fprintf(stderr, "===== NODO CALL =====\n"); (void)wa_dump_node(&d, 0); }
#endif
        if (a_id[0] && a_from[0]) (void)wa_send_ack(c, "call", a_id, a_from);
        wa_strlcpy(ev->from_jid, a_from, sizeof(ev->from_jid));
        wa_strlcpy(ev->push_name, a_notify[0] ? a_notify : a_from, sizeof(ev->push_name));
        if (!(lsz & 1) && r.pos < r.len && (r.b[r.pos] == 0xf8u || r.b[r.pos] == 0xf9u)) {
            int children = wa_rd_list_size(&r);
            if (children > 0) {
                int fields = wa_rd_list_size(&r);
                char ctag[20]; ctag[0] = 0;
                if (fields >= 1 && wa_rd_str_or_bytes(&r, ctag, sizeof(ctag), 0, 0) >= 0) {
                    int ended = 0;
                    for (int at = 0; at < (fields - 1) / 2; at++) {
                        char k[24], v[48]; k[0] = 0; v[0] = 0;
                        if (wa_rd_str_or_bytes(&r, k, sizeof(k), 0, 0) < 0 ||
                            wa_rd_str_or_bytes(&r, v, sizeof(v), 0, 0) < 0) break;
                        if (wa_streq(k, "call-id")) wa_strlcpy(ev->msg_id, v, sizeof(ev->msg_id));
                        else if (wa_streq(k, "call-creator")) wa_strlcpy(ev->from_jid, v, sizeof(ev->from_jid));
                        else if (wa_streq(k, "is_call_ended") && wa_streq(v, "1")) ended = 1;
                        else if (wa_streq(k, "terminate_reason") && v[0]) ended = 1;
                    }
                    if (wa_streq(ctag, "offer")) {
                        wa_memset(&c->call_relay, 0, sizeof(c->call_relay));
                        c->call_relay.is_call_ended = (uint8_t)ended;
                        wa_strlcpy(c->call_relay.offer_from, a_from, sizeof(c->call_relay.offer_from));
                    } else if (wa_streq(ctag, "relaylatency")) {
                        c->call_relay.rl_cnt = 0;
                    }
                    if (!(fields & 1) && r.pos < r.len && (r.b[r.pos] == 0xf8u || r.b[r.pos] == 0xf9u)) {
                        int sub = wa_rd_list_size(&r);
                        if (sub > 0) wa_parse_call_tree(c, &r, sub, 0, 0);
                    }
                    if (wa_streq(ctag, "offer")) {
                        ev->type = ended ? WA_EV_CALL_END : WA_EV_CALL_OFFER;
                    } else if (wa_streq(ctag, "terminate") || wa_streq(ctag, "reject")) {
                        ev->type = WA_EV_CALL_END;
                    } else if (wa_streq(ctag, "accept")) {
                        ev->type = WA_EV_CALL_ACCEPT;
                    } else if (wa_streq(ctag, "preaccept")) {
                        ev->type = WA_EV_CALL_PREACCEPT;
                    } else if (wa_streq(ctag, "mute_v2")) {
                        ev->type = WA_EV_CALL_MUTE;
                    } else if (wa_streq(ctag, "relaylatency") || wa_streq(ctag, "transport")) {
                        ev->type = WA_EV_CALL_RELAY;
                    }
                    wa_strlcpy(ev->text, ctag, sizeof(ev->text));
                }
            }
        }
    } else if (wa_streq(tag, "notification") || wa_streq(tag, "receipt")) {
        if (c->status_read && wa_streq(tag,"receipt") && wa_streq(a_type,"read") &&
            wa_streq(a_from,"status@broadcast") && participant[0] && a_id[0])
            c->status_read(a_id, participant);
        if (a_id[0] && a_from[0]) (void)wa_send_ack(c, tag, a_id, a_from);
    } else {
        /* Controlla stream:error 515 (riavvio normale dopo pairing) */
        for (uint32_t i = 0; i + 3 < tlen; i++) {
            if (tr[i]=='5' && tr[i+1]=='1' && tr[i+2]=='5') { ev->type = WA_EV_RECONNECT; return 0; }
        }
    }
    return 0;
}

/* Connette a g.whatsapp.net:5222, completa Noise_XX e riceve il QR ref live di WhatsApp! */
static int wa_connect_for_qr(wa_ctx_t *c, uint32_t ip_be, uint32_t web_rev) {
    c->last_err[0] = 0;
    int rc = wa_handshake(c, ip_be, web_rev, 0);
    if (rc != 0) return rc;
    wa_event_t ev;
    for (int tries = 0; tries < 20; tries++) {
        if (wa_poll_frame(c, &ev) < 0) {
            if (!c->last_err[0]) wa_strlcpy(c->last_err, "Attesa QR fallita", sizeof(c->last_err));
            return -8;
        }
        if (ev.type == WA_EV_QR_REFRESH) return 0;
    }
    wa_strlcpy(c->last_err, "QR ref non trovato", sizeof(c->last_err));
    return -9;
}

static int wa_send_prekeys(wa_ctx_t *c) {
    /* Carica il bundle PreKey iniziale (richiesto da WhatsApp subito dopo il primo login 515!) */
    if (!c->sess.prekeys_ready) {
        wa_rand_bytes(c, &c->sess.prekey_private[0][0], sizeof(c->sess.prekey_private));
        c->sess.prekeys_ready = 1;
    }
    if (c->io.save_prekeys && c->io.save_prekeys() != 0) return -1;
    static uint8_t buf[2048];
    wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0x00u);
    wa_wb_list(&w, 10); /* iq + 4 attrs (id, to, type, xmlns) + children */
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id");    wa_wb_str(&w, "pk1");
    wa_wb_str(&w, "to");    wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "type");  wa_wb_str(&w, "set");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "encrypt");
    wa_wb_list(&w, 5); /* 5 children: registration, type, identity, skey, list */

    uint8_t regid[4] = {0,0,0x30,0x39};
    wa_wb_list(&w, 2); wa_wb_str(&w, "registration"); wa_wb_bytes(&w, regid, 4);

    uint8_t ktype[1] = {5};
    wa_wb_list(&w, 2); wa_wb_str(&w, "type"); wa_wb_bytes(&w, ktype, 1);

    wa_wb_list(&w, 2); wa_wb_str(&w, "identity"); wa_wb_bytes(&w, c->sess.ident_pub, 32);

    /* <skey><id>000001</id><value>skey_pub</value><signature>skey_sig</signature></skey> */
    uint8_t sk_id[3] = {0,0,1};
    wa_wb_list(&w, 2); wa_wb_str(&w, "skey");
    wa_wb_list(&w, 3);
    wa_wb_list(&w, 2); wa_wb_str(&w, "id");        wa_wb_bytes(&w, sk_id, 3);
    wa_wb_list(&w, 2); wa_wb_str(&w, "value");     wa_wb_bytes(&w, c->sess.skey_pub, 32);
    wa_wb_list(&w, 2); wa_wb_str(&w, "signature"); wa_wb_bytes(&w, c->sess.skey_sig, 64);

    /* <list> con 10 prekey one-time */
    wa_wb_list(&w, 2); wa_wb_str(&w, "list");
    wa_wb_list(&w, 10);
    for (int i = 1; i <= 10; i++) {
        uint8_t pk_pub[32], pk_id[3] = {0, 0, (uint8_t)i};
        wa_x25519_pub(pk_pub, c->sess.prekey_private[i - 1]);
        wa_wb_list(&w, 2); wa_wb_str(&w, "key");
        wa_wb_list(&w, 2);
        wa_wb_list(&w, 2); wa_wb_str(&w, "id");    wa_wb_bytes(&w, pk_id, 3);
        wa_wb_list(&w, 2); wa_wb_str(&w, "value"); wa_wb_bytes(&w, pk_pub, 32);
    }
    return wa_transport_send(c, buf, w.pos);
}

static int wa_enable_delivery(wa_ctx_t *c) {
    uint8_t buf[128];
    wa_wb_t w = {buf, 0, sizeof(buf)};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 10);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, "active1");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "@s.whatsapp.net");
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "passive");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "set");
    wa_wb_list(&w, 1);
    wa_wb_list(&w, 1); wa_wb_str(&w, "active");
    return wa_transport_send(c, buf, w.pos);
}

static int wa_connect_logged_in(wa_ctx_t *c, uint32_t ip_be, uint32_t web_rev) {
    c->last_err[0] = 0;
    int rc = wa_handshake(c, ip_be, web_rev, 1);
    if (rc != 0) return rc;

    /* A completed Noise handshake is not an authenticated WhatsApp session.
     * Wait for the server's <success/> before uploading keys or showing online. */
    int authenticated = 0;
    for (int tries = 0; tries < 8; tries++) {
        wa_event_t ev;
        rc = wa_poll_frame(c, &ev);
        if (rc < 0) {
            if (!c->last_err[0]) wa_strlcpy(c->last_err, "Connessione chiusa prima di <success>", sizeof(c->last_err));
            return -10;
        }
        if (ev.type == WA_EV_AUTH_SUCCESS) { authenticated = 1; break; }
        if (ev.type == WA_EV_AUTH_FAILURE || ev.type == WA_EV_RECONNECT) {
            if (!c->last_err[0]) wa_strlcpy(c->last_err, "WhatsApp non ha confermato l'accesso", sizeof(c->last_err));
            return -11;
        }
    }
    if (!authenticated) {
        wa_strlcpy(c->last_err, "Timeout: manca conferma <success> WhatsApp", sizeof(c->last_err));
        return -12;
    }

    if (wa_send_prekeys(c) < 0 || wa_enable_delivery(c) < 0) {
        wa_strlcpy(c->last_err, "Attivazione consegna fallita", sizeof(c->last_err));
        return -13;
    }
    (void)wa_send_presence(c);
    return 0;
}

#endif /* WA_NOISE_H */
