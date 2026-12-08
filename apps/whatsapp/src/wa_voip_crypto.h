/*
 * wa_voip_crypto.h - Freestanding WhatsApp VoIP media crypto & STUN/WARP framing
 * (SHA-1, HMAC-SHA1, CRC-32 IEEE, CRC-32C Castagnoli, AES-128-CTR/ICM,
 *  E2E SRTP, HBH SRTP, WARP MI tag, SSRC derivation, STUN Allocate/Ping/Pong).
 * Zero malloc, zero float. Tested against meowcaller/whatsapp-rust KAT vectors.
 */
#ifndef WA_VOIP_CRYPTO_H
#define WA_VOIP_CRYPTO_H

#include <stdint.h>

/* ---- SHA-1 & HMAC-SHA1 ------------------------------------------------- */
typedef struct {
    uint32_t h[5];
    uint8_t  buf[64];
    uint32_t bpos;
    uint64_t total;
} wa_sha1_t;

static inline uint32_t wa_rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

static void wa_sha1_blk(wa_sha1_t *c, const uint8_t b[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)b[4*i]<<24)|((uint32_t)b[4*i+1]<<16)|((uint32_t)b[4*i+2]<<8)|b[4*i+3];
    for (int i = 16; i < 80; i++)
        w[i] = wa_rotl32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
    uint32_t a = c->h[0], b1 = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b1 & cc) | ((~b1) & d);           k = 0x5A827999u; }
        else if (i < 40) { f = b1 ^ cc ^ d;                       k = 0x6ED9EBA1u; }
        else if (i < 60) { f = (b1 & cc) | (b1 & d) | (cc & d);   k = 0x8F1BBCDCu; }
        else             { f = b1 ^ cc ^ d;                       k = 0xCA62C1D6u; }
        uint32_t t = wa_rotl32(a, 5) + f + e + k + w[i];
        e = d; d = cc; cc = wa_rotl32(b1, 30); b1 = a; a = t;
    }
    c->h[0] += a; c->h[1] += b1; c->h[2] += cc; c->h[3] += d; c->h[4] += e;
}

static void wa_sha1_init(wa_sha1_t *c) {
    c->h[0] = 0x67452301u; c->h[1] = 0xEFCDAB89u; c->h[2] = 0x98BADCFEu;
    c->h[3] = 0x10325476u; c->h[4] = 0xC3D2E1F0u;
    c->bpos = 0; c->total = 0;
}

static void wa_sha1_upd(wa_sha1_t *c, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    c->total += len;
    while (len--) {
        c->buf[c->bpos++] = *p++;
        if (c->bpos == 64u) { wa_sha1_blk(c, c->buf); c->bpos = 0; }
    }
}

static void wa_sha1_fin(wa_sha1_t *c, uint8_t out[20]) {
    uint64_t bits = c->total * 8u;
    c->buf[c->bpos++] = 0x80u;
    if (c->bpos > 56u) { while (c->bpos < 64u) c->buf[c->bpos++] = 0; wa_sha1_blk(c, c->buf); c->bpos = 0; }
    while (c->bpos < 56u) c->buf[c->bpos++] = 0;
    for (int i = 7; i >= 0; i--) c->buf[c->bpos++] = (uint8_t)(bits >> (i * 8));
    wa_sha1_blk(c, c->buf);
    for (int i = 0; i < 5; i++) {
        out[4*i]   = (uint8_t)(c->h[i] >> 24); out[4*i+1] = (uint8_t)(c->h[i] >> 16);
        out[4*i+2] = (uint8_t)(c->h[i] >> 8);  out[4*i+3] = (uint8_t)(c->h[i]);
    }
}

static void wa_hmac_sha1(const uint8_t *key, uint32_t klen,
                         const uint8_t *m1, uint32_t l1,
                         const uint8_t *m2, uint32_t l2,
                         uint8_t out[20]) {
    uint8_t kb[64], pad[64], inner[20];
    for (int i = 0; i < 64; i++) kb[i] = 0;
    if (klen > 64u) { wa_sha1_t s; wa_sha1_init(&s); wa_sha1_upd(&s, key, klen); wa_sha1_fin(&s, kb); }
    else { for (uint32_t i = 0; i < klen; i++) kb[i] = key[i]; }
    for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x36u;
    wa_sha1_t s; wa_sha1_init(&s); wa_sha1_upd(&s, pad, 64);
    if (m1 && l1) wa_sha1_upd(&s, m1, l1);
    if (m2 && l2) wa_sha1_upd(&s, m2, l2);
    wa_sha1_fin(&s, inner);
    for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x5Cu;
    wa_sha1_init(&s); wa_sha1_upd(&s, pad, 64); wa_sha1_upd(&s, inner, 20); wa_sha1_fin(&s, out);
}

/* ---- CRC-32 IEEE (STUN) & CRC-32C Castagnoli (SCTP) -------------------- */
static uint32_t wa_crc32_poly(const uint8_t *data, uint32_t len, uint32_t poly) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (poly & (0u - (crc & 1u)));
    }
    return ~crc;
}
static inline uint32_t wa_crc32_ieee(const uint8_t *d, uint32_t n) { return wa_crc32_poly(d, n, 0xEDB88320u); }
static inline uint32_t wa_crc32c(const uint8_t *d, uint32_t n)     { return wa_crc32_poly(d, n, 0x82F63B78u); }

/* ---- Standalone AES-128 ECB + CTR / libsrtp AES-ICM -------------------- */
static void wa_aes128_kexp(const uint8_t key[16], uint8_t rk[176]) {
    static const uint8_t rcon[10] = {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1B,0x36};
    for (int i = 0; i < 16; i++) rk[i] = key[i];
    for (int r = 0; r < 10; r++) {
        uint8_t *prev = rk + r * 16;
        uint8_t *cur  = prev + 16;
        cur[0] = prev[0] ^ wa_sbox[prev[13]] ^ rcon[r];
        cur[1] = prev[1] ^ wa_sbox[prev[14]];
        cur[2] = prev[2] ^ wa_sbox[prev[15]];
        cur[3] = prev[3] ^ wa_sbox[prev[12]];
        for (int i = 4; i < 16; i++) cur[i] = prev[i] ^ cur[i - 4];
    }
}

static void wa_srtp_aes128_enc(const uint8_t rk[176], const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 10; r++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) t[i] = wa_sbox[s[i]];
        /* ShiftRows */
        s[0]=t[0];  s[4]=t[4];  s[8]=t[8];   s[12]=t[12];
        s[1]=t[5];  s[5]=t[9];  s[9]=t[13];  s[13]=t[1];
        s[2]=t[10]; s[6]=t[14]; s[10]=t[2];  s[14]=t[6];
        s[3]=t[15]; s[7]=t[3];  s[11]=t[7];  s[15]=t[11];
        if (r < 10) {
            for (int c = 0; c < 16; c += 4) {
                uint8_t a0=s[c], a1=s[c+1], a2=s[c+2], a3=s[c+3];
                uint8_t h = a0 ^ a1 ^ a2 ^ a3;
                s[c]   ^= h ^ wa_xtime(a0 ^ a1);
                s[c+1] ^= h ^ wa_xtime(a1 ^ a2);
                s[c+2] ^= h ^ wa_xtime(a2 ^ a3);
                s[c+3] ^= h ^ wa_xtime(a3 ^ a0);
            }
        }
        const uint8_t *k = rk + r * 16;
        for (int i = 0; i < 16; i++) s[i] ^= k[i];
    }
    for (int i = 0; i < 16; i++) out[i] = s[i];
}

/* Standard 128-bit big-endian AES-128-CTR (used by E2E SRTP) */
static void wa_aes128_ctr(const uint8_t key[16], const uint8_t iv[16],
                          const uint8_t *in, uint8_t *out, uint32_t len) {
    uint8_t rk[176], ctr[16], ks[16];
    wa_aes128_kexp(key, rk);
    for (int i = 0; i < 16; i++) ctr[i] = iv[i];
    for (uint32_t pos = 0; pos < len; ) {
        wa_srtp_aes128_enc(rk, ctr, ks);
        uint32_t n = (len - pos < 16u) ? (len - pos) : 16u;
        for (uint32_t i = 0; i < n; i++) out[pos + i] = in[pos + i] ^ ks[i];
        pos += n;
        for (int b = 15; b >= 0; b--) { if (++ctr[b] != 0) break; }
    }
}

/* libsrtp AES-ICM (2-byte carry on bytes 15..14, used by HBH SRTP) */
static void wa_aes128_icm(const uint8_t key[16], const uint8_t salt[14], const uint8_t iv16[16],
                          const uint8_t *in, uint8_t *out, uint32_t len) {
    uint8_t rk[176], ctr[16], ks[16];
    wa_aes128_kexp(key, rk);
    for (int i = 0; i < 14; i++) ctr[i] = salt[i] ^ iv16[i];
    ctr[14] = iv16[14]; ctr[15] = iv16[15];
    for (uint32_t pos = 0; pos < len; ) {
        wa_srtp_aes128_enc(rk, ctr, ks);
        uint32_t n = (len - pos < 16u) ? (len - pos) : 16u;
        for (uint32_t i = 0; i < n; i++) out[pos + i] = (in ? in[pos + i] : 0u) ^ ks[i];
        pos += n;
        if (++ctr[15] == 0) ctr[14]++;
    }
}

/* ---- HKDF-SHA256 variable output length (uses wa_hmac_sha256 from wa_noise.h) */
static void wa_hkdf_sha256_len(const uint8_t *salt, uint32_t slen,
                               const uint8_t *ikm, uint32_t ilen,
                               const uint8_t *info, uint32_t infolen,
                               uint8_t *out, uint32_t olen) {
    uint8_t prk[32], t[32], buf[160];
    wa_hmac_sha256(salt, slen, ikm, ilen, prk);
    uint32_t pos = 0;
    uint8_t ctr = 1;
    while (pos < olen) {
        uint32_t blen = 0;
        if (ctr > 1) { for (int i = 0; i < 32; i++) buf[blen++] = t[i]; }
        for (uint32_t i = 0; i < infolen && blen < sizeof(buf) - 1; i++) buf[blen++] = info[i];
        buf[blen++] = ctr++;
        wa_hmac_sha256(prk, 32, buf, blen, t);
        uint32_t take = (olen - pos < 32u) ? (olen - pos) : 32u;
        for (uint32_t i = 0; i < take; i++) out[pos++] = t[i];
    }
}

/* ---- E2E SRTP (1:1 calls) ---------------------------------------------- */
typedef struct {
    uint8_t cipher_key[16];
    uint8_t salt[14];
    uint8_t auth_key[20];
} wa_srtp_keys_t;

static void wa_srtp_aes_cm_kdf(const uint8_t mkey[16], const uint8_t msalt[14],
                               uint8_t label, uint8_t *out, uint32_t len) {
    uint8_t iv[16], zero[32];
    for (int i = 0; i < 14; i++) iv[i] = msalt[i];
    iv[14] = 0; iv[15] = 0;
    iv[7] ^= label;
    for (uint32_t i = 0; i < len && i < sizeof(zero); i++) zero[i] = 0;
    wa_aes128_ctr(mkey, iv, zero, out, len);
}

static void wa_srtp_derive_e2e(const uint8_t call_key[32], const char *participant_lid,
                               wa_srtp_keys_t *out) {
    uint8_t zero32[32], master[46];
    for (int i = 0; i < 32; i++) zero32[i] = 0;
    uint32_t llen = 0; while (participant_lid[llen]) llen++;
    wa_hkdf_sha256_len(zero32, 32, call_key, 32, (const uint8_t *)participant_lid, llen, master, 46);
    wa_srtp_aes_cm_kdf(master, master + 16, 0x00u, out->cipher_key, 16);
    wa_srtp_aes_cm_kdf(master, master + 16, 0x01u, out->auth_key, 20);
    wa_srtp_aes_cm_kdf(master, master + 16, 0x02u, out->salt, 14);
}

static void wa_srtp_build_e2e_iv(const uint8_t salt[14], uint32_t ssrc, uint32_t roc, uint16_t seq, uint8_t iv[16]) {
    for (int i = 0; i < 14; i++) iv[i] = salt[i];
    iv[14] = 0; iv[15] = 0;
    iv[4] ^= (uint8_t)(ssrc >> 24); iv[5] ^= (uint8_t)(ssrc >> 16);
    iv[6] ^= (uint8_t)(ssrc >> 8);  iv[7] ^= (uint8_t)(ssrc);
    uint64_t idx = ((uint64_t)roc << 16) | (uint64_t)seq;
    iv[8]  ^= (uint8_t)(idx >> 40); iv[9]  ^= (uint8_t)(idx >> 32);
    iv[10] ^= (uint8_t)(idx >> 24); iv[11] ^= (uint8_t)(idx >> 16);
    iv[12] ^= (uint8_t)(idx >> 8);  iv[13] ^= (uint8_t)(idx);
}

static void wa_srtp_crypt_e2e(const wa_srtp_keys_t *k, uint32_t ssrc, uint32_t roc, uint16_t seq,
                              const uint8_t *in, uint8_t *out, uint32_t len) {
    uint8_t iv[16];
    wa_srtp_build_e2e_iv(k->salt, ssrc, roc, seq, iv);
    wa_aes128_ctr(k->cipher_key, iv, in, out, len);
}

/* ---- HBH SRTP (relay hop-by-hop) --------------------------------------- */
static void wa_srtp_derive_hbh(const uint8_t hbh_key[30], int is_uplink, wa_srtp_keys_t *out) {
    const char *sl = is_uplink ? "uplink hbh srtcp salt" : "downlink hbh srtcp salt";
    const char *kl = is_uplink ? "uplink hbh srtcp key"  : "downlink hbh srtcp key";
    uint32_t sll = 0; while (sl[sll]) sll++;
    uint32_t kll = 0; while (kl[kll]) kll++;
    uint8_t zero32[32], srtcp_salt[32], crypto30[30], iv[16];
    for (int i = 0; i < 32; i++) zero32[i] = 0;
    wa_hkdf_sha256_len(zero32, 32, hbh_key + 16, 14, (const uint8_t *)sl, sll, srtcp_salt, 32);
    wa_hkdf_sha256_len(srtcp_salt, 32, hbh_key, 16, (const uint8_t *)kl, kll, crypto30, 30);
    for (int i = 0; i < 16; i++) iv[i] = 0;
    iv[7] = 0x00u; wa_aes128_icm(crypto30, crypto30 + 16, iv, 0, out->cipher_key, 16);
    iv[7] = 0x01u; wa_aes128_icm(crypto30, crypto30 + 16, iv, 0, out->auth_key, 20);
    iv[7] = 0x02u; wa_aes128_icm(crypto30, crypto30 + 16, iv, 0, out->salt, 14);
}

static void wa_srtp_crypt_hbh(const wa_srtp_keys_t *k, uint32_t ssrc, uint64_t pkt_idx,
                              const uint8_t *in, uint8_t *out, uint32_t len) {
    uint8_t iv[16];
    for (int i = 0; i < 16; i++) iv[i] = 0;
    iv[4] = (uint8_t)(ssrc >> 24); iv[5] = (uint8_t)(ssrc >> 16);
    iv[6] = (uint8_t)(ssrc >> 8);  iv[7] = (uint8_t)(ssrc);
    uint64_t shifted = pkt_idx << 16;
    for (int i = 0; i < 8; i++) iv[8 + i] = (uint8_t)(shifted >> (56 - i * 8));
    wa_aes128_icm(k->cipher_key, k->salt, iv, in, out, len);
}

/* ---- WARP MESSAGE-INTEGRITY tag (4 or 10 bytes) ------------------------ */
static void wa_warp_mi_tag(const uint8_t auth_key[20], const uint8_t *pkt, uint32_t plen,
                           uint32_t roc, uint8_t *tag_out, uint32_t tag_len) {
    uint8_t roc_be[4], mac[20];
    roc_be[0] = (uint8_t)(roc >> 24); roc_be[1] = (uint8_t)(roc >> 16);
    roc_be[2] = (uint8_t)(roc >> 8);  roc_be[3] = (uint8_t)(roc);
    wa_hmac_sha1(auth_key, 20, pkt, plen, roc_be, 4, mac);
    if (tag_len > 20) tag_len = 20;
    for (uint32_t i = 0; i < tag_len; i++) tag_out[i] = mac[i];
}

/* ---- STUN / WARP Relay Request Builder --------------------------------- */
static uint32_t wa_stun_encode(uint16_t msg_type, const uint8_t tid[12],
                               const uint8_t *attrs, uint32_t alen,
                               const uint8_t *mi_key, uint32_t mi_klen,
                               int add_fp, uint8_t *out, uint32_t cap) {
    uint32_t body_len = alen + (mi_key ? 24u : 0u) + (add_fp ? 8u : 0u);
    if (20u + body_len > cap) return 0u;
    out[0] = (uint8_t)(msg_type >> 8); out[1] = (uint8_t)msg_type;
    out[4] = 0x21u; out[5] = 0x12u; out[6] = 0xA4u; out[7] = 0x42u;
    for (int i = 0; i < 12; i++) out[8 + i] = tid[i];
    for (uint32_t i = 0; i < alen; i++) out[20u + i] = attrs[i];
    uint32_t pos = 20u + alen;
    if (mi_key && mi_klen) {
        uint16_t ml = (uint16_t)(alen + 24u);
        out[2] = (uint8_t)(ml >> 8); out[3] = (uint8_t)ml;
        uint8_t mac[20];
        wa_hmac_sha1(mi_key, mi_klen, out, pos, 0, 0, mac);
        out[pos++] = 0x00u; out[pos++] = 0x08u; out[pos++] = 0x00u; out[pos++] = 20u;
        for (int i = 0; i < 20; i++) out[pos++] = mac[i];
    }
    if (add_fp) {
        uint16_t ml = (uint16_t)((pos - 20u) + 8u);
        out[2] = (uint8_t)(ml >> 8); out[3] = (uint8_t)ml;
        uint32_t fp = wa_crc32_ieee(out, pos) ^ 0x5354554Eu;
        out[pos++] = 0x80u; out[pos++] = 0x28u; out[pos++] = 0x00u; out[pos++] = 4u;
        out[pos++] = (uint8_t)(fp >> 24); out[pos++] = (uint8_t)(fp >> 16);
        out[pos++] = (uint8_t)(fp >> 8);  out[pos++] = (uint8_t)fp;
    } else {
        uint16_t ml = (uint16_t)(pos - 20u);
        out[2] = (uint8_t)(ml >> 8); out[3] = (uint8_t)ml;
    }
    return pos;
}

#endif /* WA_VOIP_CRYPTO_H */
