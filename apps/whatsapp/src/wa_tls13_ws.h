/*
 * wa_tls13_ws.h - Client TLS 1.3 (TLS_AES_128_GCM_SHA256 + X25519) + WebSocket
 * 100% freestanding C puro (zero malloc, riusa SHA-256, HMAC, X25519 e GHASH da wa_noise.h)
 * Permette allo Z1010 di collegarsi direttamente a wss://web.whatsapp.com/ws/chat su 4G!
 */
#ifndef WA_TLS13_WS_H
#define WA_TLS13_WS_H

#include "wa_noise.h"

/* ---- AES-128-GCM (10 round, riusa wa_sbox / wa_xtime / wa_ghash_upd di wa_noise.h) */
static const uint8_t wa_tls_rcon[10] = {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36};
static void wa_aes128_enc(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    uint8_t rk[176];
    wa_memcpy(rk, key, 16);
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i-4], rk[i-3], rk[i-2], rk[i-1]};
        if ((i & 15) == 0) {
            uint8_t tmp = t[0];
            t[0] = wa_sbox[t[1]] ^ wa_tls_rcon[(i >> 4) - 1];
            t[1] = wa_sbox[t[2]]; t[2] = wa_sbox[t[3]]; t[3] = wa_sbox[tmp];
        }
        for (int j = 0; j < 4; j++) rk[i + j] = rk[i - 16 + j] ^ t[j];
    }
    uint8_t s[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 10; r++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) s[i] = wa_sbox[s[i]];
        t[0]=s[0]; t[1]=s[5]; t[2]=s[10]; t[3]=s[15];
        t[4]=s[4]; t[5]=s[9]; t[6]=s[14]; t[7]=s[3];
        t[8]=s[8]; t[9]=s[13]; t[10]=s[2]; t[11]=s[7];
        t[12]=s[12]; t[13]=s[1]; t[14]=s[6]; t[15]=s[11];
        if (r < 10) {
            for (int c = 0; c < 4; c++) {
                uint8_t *p = t + c * 4;
                uint8_t a0=p[0],a1=p[1],a2=p[2],a3=p[3];
                p[0]=wa_xtime(a0^a1)^a1^a2^a3;
                p[1]=a0^wa_xtime(a1^a2)^a2^a3;
                p[2]=a0^a1^wa_xtime(a2^a3)^a3;
                p[3]=wa_xtime(a3^a0)^a0^a1^a2;
            }
        }
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ rk[r * 16 + i];
    }
    wa_memcpy(out, s, 16);
}

static int wa_aes128_gcm(const uint8_t key[16], const uint8_t iv[12],
                         const uint8_t *aad, uint32_t alen,
                         const uint8_t *in, uint32_t len, uint8_t *out, uint8_t tag[16], int enc) {
    uint8_t H[16], J0[16], ctr[16], ks[16], S[16], zero[16];
    wa_memset(zero, 0, 16); wa_memset(S, 0, 16);
    wa_aes128_enc(key, zero, H);
    wa_memcpy(J0, iv, 12); J0[12]=0; J0[13]=0; J0[14]=0; J0[15]=1;
    wa_memcpy(ctr, J0, 16);
    if (aad && alen) wa_ghash_upd(S, H, aad, alen);
    if (!enc && len) wa_ghash_upd(S, H, in, len);
    for (uint32_t i = 0; i < len; i += 16) {
        for (int k = 15; k >= 12; k--) if (++ctr[k]) break;
        wa_aes128_enc(key, ctr, ks);
        uint32_t n = (len - i < 16) ? (len - i) : 16;
        for (uint32_t j = 0; j < n; j++) out[i + j] = in[i + j] ^ ks[j];
    }
    if (enc && len) wa_ghash_upd(S, H, out, len);
    uint8_t lb[16]; wa_memset(lb, 0, 16);
    uint64_t ab = (uint64_t)alen * 8u, cb = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++) { lb[7-i]=(uint8_t)(ab>>(i*8)); lb[15-i]=(uint8_t)(cb>>(i*8)); }
    wa_ghash_upd(S, H, lb, 16);
    wa_aes128_enc(key, J0, ks);
    uint8_t calc[16];
    for (int i = 0; i < 16; i++) calc[i] = S[i] ^ ks[i];
    if (enc) { wa_memcpy(tag, calc, 16); return 0; }
    uint8_t diff = 0;
    for (int i = 0; i < 16; i++) diff |= calc[i] ^ tag[i];
    return diff ? -1 : 0;
}

/* ---- TLS 1.3 HKDF-Expand-Label (RFC 8446) ------------------------------ */
static void tls13_hkdf_expand_label(const uint8_t secret[32], const char *label,
                                    const uint8_t *ctx, uint32_t clen, uint8_t *out, uint32_t olen) {
    uint8_t info[128]; uint32_t p = 0;
    uint32_t llen = wa_strlen(label);
    info[p++] = (uint8_t)(olen >> 8);
    info[p++] = (uint8_t)(olen & 0xFFu);
    info[p++] = (uint8_t)(6u + llen);
    info[p++]='t'; info[p++]='l'; info[p++]='s'; info[p++]='1'; info[p++]='3'; info[p++]=' ';
    for (uint32_t i = 0; i < llen; i++) info[p++] = (uint8_t)label[i];
    info[p++] = (uint8_t)clen;
    for (uint32_t i = 0; i < clen; i++) info[p++] = ctx[i];
    info[p++] = 1u; /* counter = 1 (olen <= 32) */
    uint8_t tmp[32];
    wa_hmac_sha256(secret, 32, info, p, tmp);
    wa_memcpy(out, tmp, olen);
}

static void tls13_derive_secret(const uint8_t secret[32], const char *label,
                                const uint8_t thash[32], uint8_t out[32]) {
    tls13_hkdf_expand_label(secret, label, thash, 32, out, 32);
}

typedef struct {
    int32_t  raw_sock;
    int32_t (*raw_send)(int32_t s, const void *b, int32_t l);
    int32_t (*raw_recv)(int32_t s, void *b, int32_t l);
    uint32_t (*rand32)(void);

    uint8_t  ckey[16], civ[12];
    uint8_t  skey[16], siv[12];
    uint64_t cseq, sseq;

    /* Buffer decifrato TLS + buffer payload WebSocket */
    uint8_t  tls_buf[18432];
    uint32_t tls_pos, tls_len;
    uint8_t  ws_buf[8192];
    uint32_t ws_pos, ws_len;
} wa_tls_ws_t;

static int tls_raw_recv_exact(wa_tls_ws_t *t, uint8_t *b, uint32_t n) {
    uint32_t g = 0;
    while (g < n) {
        int32_t r = t->raw_recv(t->raw_sock, b + g, (int32_t)(n - g));
        if (r <= 0) return -1;
        g += (uint32_t)r;
    }
    return 0;
}

static int tls_raw_send_all(wa_tls_ws_t *t, const uint8_t *b, uint32_t n) {
    uint32_t s = 0;
    while (s < n) {
        int32_t r = t->raw_send(t->raw_sock, b + s, (int32_t)(n - s));
        if (r <= 0) return -1;
        s += (uint32_t)r;
    }
    return 0;
}

static void tls13_make_nonce(const uint8_t iv[12], uint64_t seq, uint8_t out[12]) {
    wa_memcpy(out, iv, 12);
    for (int i = 0; i < 8; i++) out[11 - i] ^= (uint8_t)(seq >> (i * 8));
}

static int tls13_send_rec(wa_tls_ws_t *t, uint8_t ctype, const uint8_t *pt, uint32_t len) {
    static uint8_t buf[8256], plain[8200];
    if (len > 8192) return -1;
    wa_memcpy(plain, pt, len);
    plain[len] = ctype;
    uint32_t plen = len + 1;
    uint32_t clen = plen + 16;
    buf[0] = 0x17u; buf[1] = 0x03u; buf[2] = 0x03u;
    buf[3] = (uint8_t)(clen >> 8); buf[4] = (uint8_t)(clen & 0xFFu);
    uint8_t nonce[12]; tls13_make_nonce(t->civ, t->cseq++, nonce);
    wa_aes128_gcm(t->ckey, nonce, buf, 5, plain, plen, buf + 5, buf + 5 + plen, 1);
    return tls_raw_send_all(t, buf, 5 + clen);
}

static int tls13_recv_rec(wa_tls_ws_t *t, uint8_t *out, uint32_t cap, uint32_t *olen, uint8_t *ctype) {
    static uint8_t raw[18432];
    while (1) {
        uint8_t hdr[5];
        if (tls_raw_recv_exact(t, hdr, 5) < 0) return -1;
        uint32_t rlen = ((uint32_t)hdr[3] << 8) | hdr[4];
        if (rlen > sizeof(raw)) return -2;
        if (tls_raw_recv_exact(t, raw, rlen) < 0) return -3;
        if (hdr[0] == 0x14u) continue; /* ChangeCipherSpec dummy in TLS 1.3 */
        if (hdr[0] == 0x15u) return -4; /* Alert */
        if (hdr[0] != 0x17u) return -5;
        if (rlen < 17 || rlen - 16 > cap) return -6;
        uint8_t nonce[12], tag[16];
        tls13_make_nonce(t->siv, t->sseq++, nonce);
        wa_memcpy(tag, raw + rlen - 16, 16);
        if (wa_aes128_gcm(t->skey, nonce, hdr, 5, raw, rlen - 16, out, tag, 0) != 0) return -7;
        uint32_t plen = rlen - 16;
        while (plen > 0 && out[plen - 1] == 0) plen--;
        if (plen == 0) return -8;
        *ctype = out[plen - 1];
        *olen = plen - 1;
        return 0;
    }
}

static int wa_tls13_handshake(wa_tls_ws_t *t, const char *host) {
    uint8_t eph_priv[32], eph_pub[32], rnd[32];
    for (int i = 0; i < 32; i += 4) {
        uint32_t r1 = t->rand32(), r2 = t->rand32();
        for (int j = 0; j < 4; j++) { eph_priv[i+j]=(uint8_t)(r1>>(j*8)); rnd[i+j]=(uint8_t)(r2>>(j*8)); }
    }
    wa_x25519_pub(eph_pub, eph_priv);

    /* Costruisce ClientHello TLS 1.3 */
    uint8_t ch[256]; uint32_t p = 0;
    uint32_t hlen = wa_strlen(host);
    ch[p++]=0x01; ch[p++]=0; ch[p++]=0; ch[p++]=0; /* Handshake header (len patched later) */
    ch[p++]=0x03; ch[p++]=0x03; /* legacy_version TLS 1.2 */
    wa_memcpy(ch + p, rnd, 32); p += 32;
    ch[p++]=0; /* session_id len = 0 */
    ch[p++]=0; ch[p++]=2; ch[p++]=0x13; ch[p++]=0x01; /* TLS_AES_128_GCM_SHA256 */
    ch[p++]=1; ch[p++]=0; /* compression null */

    uint32_t ext_len_pos = p; p += 2;
    /* 1) SNI (0x0000) */
    ch[p++]=0x00; ch[p++]=0x00;
    ch[p++]=(uint8_t)((hlen+5)>>8); ch[p++]=(uint8_t)(hlen+5);
    ch[p++]=(uint8_t)((hlen+3)>>8); ch[p++]=(uint8_t)(hlen+3);
    ch[p++]=0x00; ch[p++]=(uint8_t)(hlen>>8); ch[p++]=(uint8_t)hlen;
    wa_memcpy(ch + p, host, hlen); p += hlen;
    /* 2) supported_versions (0x002b): TLS 1.3 (0x0304) */
    ch[p++]=0x00; ch[p++]=0x2b; ch[p++]=0x00; ch[p++]=0x03; ch[p++]=0x02; ch[p++]=0x03; ch[p++]=0x04;
    /* 3) supported_groups (0x000a): x25519 (0x001d) */
    ch[p++]=0x00; ch[p++]=0x0a; ch[p++]=0x00; ch[p++]=0x04; ch[p++]=0x00; ch[p++]=0x02; ch[p++]=0x00; ch[p++]=0x1d;
    /* 4) signature_algorithms (0x000d) */
    /* every common scheme (the certificate signature is not verified here):
     * ECDSA P-256/P-384/P-521, RSA-PSS 256/384/512, RSA PKCS#1 256/384/512 */
    {
        static const uint8_t sigs[18] = {0x04,0x03, 0x05,0x03, 0x06,0x03, 0x08,0x04, 0x08,0x05, 0x08,0x06, 0x04,0x01, 0x05,0x01, 0x06,0x01};
        ch[p++]=0x00; ch[p++]=0x0d; ch[p++]=0x00; ch[p++]=20; ch[p++]=0x00; ch[p++]=18;
        for (int q = 0; q < 18; q++) ch[p++] = sigs[q];
    }
    /* 5) key_share (0x0033): x25519 + eph_pub */
    ch[p++]=0x00; ch[p++]=0x33; ch[p++]=0x00; ch[p++]=0x26; ch[p++]=0x00; ch[p++]=0x24;
    ch[p++]=0x00; ch[p++]=0x1d; ch[p++]=0x00; ch[p++]=0x20;
    wa_memcpy(ch + p, eph_pub, 32); p += 32;

    uint32_t ext_len = p - (ext_len_pos + 2);
    ch[ext_len_pos] = (uint8_t)(ext_len >> 8); ch[ext_len_pos + 1] = (uint8_t)ext_len;
    uint32_t hs_len = p - 4;
    ch[1]=(uint8_t)(hs_len>>16); ch[2]=(uint8_t)(hs_len>>8); ch[3]=(uint8_t)hs_len;

    wa_sha256_t tr; wa_sha256_init(&tr);
    wa_sha256_upd(&tr, ch, p);

    uint8_t rhdr[5] = {0x16u, 0x03u, 0x01u, (uint8_t)(p >> 8), (uint8_t)p};
    if (tls_raw_send_all(t, rhdr, 5) < 0 || tls_raw_send_all(t, ch, p) < 0) return -1;

    /* Riceve ServerHello */
    uint8_t sh[512];
    if (tls_raw_recv_exact(t, rhdr, 5) < 0 || rhdr[0] != 0x16u) return -2;
    uint32_t shlen = ((uint32_t)rhdr[3] << 8) | rhdr[4];
    if (shlen > sizeof(sh) || tls_raw_recv_exact(t, sh, shlen) < 0) return -3;
    wa_sha256_upd(&tr, sh, shlen);

    /* Estrae key_share x25519 (0x0033 -> 0x001d 0x0020 <32B>) dal ServerHello */
    uint8_t srv_pub[32]; int got_ks = 0;
    for (uint32_t i = 38; i + 40 <= shlen; i++) {
        if (sh[i]==0x00 && sh[i+1]==0x33 && sh[i+2]==0x00 && sh[i+3]==0x24 &&
            sh[i+4]==0x00 && sh[i+5]==0x1d && sh[i+6]==0x00 && sh[i+7]==0x20) {
            wa_memcpy(srv_pub, sh + i + 8, 32); got_ks = 1; break;
        }
    }
    if (!got_ks) return -4;

    /* Key Schedule TLS 1.3 (RFC 8446 Section 7.1) */
    uint8_t zero32[32], empty_h[32], early[32], derived[32], shared[32], hs_sec[32], th_sh[32];
    wa_memset(zero32, 0, 32);
    wa_sha256_t eh; wa_sha256_init(&eh); wa_sha256_fin(&eh, empty_h);
    wa_hmac_sha256(zero32, 32, zero32, 32, early);
    tls13_derive_secret(early, "derived", empty_h, derived);
    wa_x25519(shared, eph_priv, srv_pub);
    wa_hmac_sha256(derived, 32, shared, 32, hs_sec);

    wa_sha256_t tr_copy = tr; wa_sha256_fin(&tr_copy, th_sh);
    uint8_t c_hs[32], s_hs[32];
    tls13_derive_secret(hs_sec, "c hs traffic", th_sh, c_hs);
    tls13_derive_secret(hs_sec, "s hs traffic", th_sh, s_hs);
    tls13_hkdf_expand_label(c_hs, "key", 0, 0, t->ckey, 16);
    tls13_hkdf_expand_label(c_hs, "iv",  0, 0, t->civ,  12);
    tls13_hkdf_expand_label(s_hs, "key", 0, 0, t->skey, 16);
    tls13_hkdf_expand_label(s_hs, "iv",  0, 0, t->siv,  12);
    t->cseq = 0; t->sseq = 0;

    /* Legge i record handshake cifrati fino a Server Finished (type 20), gestendo frammentazione */
    int got_fin = 0;
    uint8_t hs_hdr[4]; uint32_t hs_hpos = 0, hs_rem = 0; uint8_t hs_cur_type = 0;
    int cert_requested = 0;          /* CertificateRequest (13): answer with an empty Certificate */
    while (!got_fin) {
        uint32_t rlen = 0; uint8_t ct = 0;
        if (tls13_recv_rec(t, t->tls_buf, sizeof(t->tls_buf), &rlen, &ct) < 0) return -5;
        if (ct != 0x16u) continue;
        wa_sha256_upd(&tr, t->tls_buf, rlen);
        uint32_t off = 0;
        while (off < rlen) {
            if (hs_rem > 0) {
                uint32_t skip = (rlen - off < hs_rem) ? (rlen - off) : hs_rem;
                off += skip; hs_rem -= skip;
                if (hs_rem == 0 && hs_cur_type == 20u) got_fin = 1;
            } else {
                hs_hdr[hs_hpos++] = t->tls_buf[off++];
                if (hs_hpos == 4) {
                    hs_cur_type = hs_hdr[0];
                    if (hs_cur_type == 13u) cert_requested = 1;
                    hs_rem = ((uint32_t)hs_hdr[1]<<16)|((uint32_t)hs_hdr[2]<<8)|hs_hdr[3];
                    hs_hpos = 0;
                    if (hs_rem == 0 && hs_cur_type == 20u) got_fin = 1;
                }
            }
        }
    }

    /* Deriva application traffic keys */
    uint8_t th_sf[32], d2[32], master[32], c_ap[32], s_ap[32];
    tr_copy = tr; wa_sha256_fin(&tr_copy, th_sf);
    tls13_derive_secret(hs_sec, "derived", empty_h, d2);
    wa_hmac_sha256(d2, 32, zero32, 32, master);
    tls13_derive_secret(master, "c ap traffic", th_sf, c_ap);
    tls13_derive_secret(master, "s ap traffic", th_sf, s_ap);

    /* Server asked for a client certificate (e.g. smtp.gmail.com): we have
     * none, so send an empty Certificate (handshake-time context is empty,
     * RFC 8446 4.3.2) and include it in the Finished transcript. */
    uint8_t th_cf[32];
    for (int q = 0; q < 32; q++) th_cf[q] = th_sf[q];
    if (cert_requested) {
        static const uint8_t empty_cert[8] = {11u, 0, 0, 4u, 0, 0, 0, 0};
        if (tls13_send_rec(t, 0x16u, empty_cert, 8) < 0) return -6;
        wa_sha256_upd(&tr, empty_cert, 8);
        tr_copy = tr; wa_sha256_fin(&tr_copy, th_cf);
    }
    /* Invia Client Finished (cifrato con c_hs_key/iv!) */
    uint8_t fk[32], fin[36];
    tls13_hkdf_expand_label(c_hs, "finished", 0, 0, fk, 32);
    fin[0] = 20u; fin[1] = 0; fin[2] = 0; fin[3] = 32u;
    wa_hmac_sha256(fk, 32, th_cf, 32, fin + 4);
    if (tls13_send_rec(t, 0x16u, fin, 36) < 0) return -6;

    /* Passa alle chiavi application */
    tls13_hkdf_expand_label(c_ap, "key", 0, 0, t->ckey, 16);
    tls13_hkdf_expand_label(c_ap, "iv",  0, 0, t->civ,  12);
    tls13_hkdf_expand_label(s_ap, "key", 0, 0, t->skey, 16);
    tls13_hkdf_expand_label(s_ap, "iv",  0, 0, t->siv,  12);
    t->cseq = 0; t->sseq = 0;
    t->tls_pos = 0; t->tls_len = 0;
    t->ws_pos = 0; t->ws_len = 0;
    return 0;
}

static int wa_tls13_read_bytes(wa_tls_ws_t *t, uint8_t *out, uint32_t n) {
    uint32_t g = 0;
    while (g < n) {
        if (t->tls_pos >= t->tls_len) {
            uint8_t ct = 0;
            if (tls13_recv_rec(t, t->tls_buf, sizeof(t->tls_buf), &t->tls_len, &ct) < 0) return -1;
            t->tls_pos = 0;
            if (ct != 0x17u) { t->tls_len = 0; continue; } /* ignora NewSessionTicket (0x16) */
        }
        uint32_t avail = t->tls_len - t->tls_pos;
        uint32_t take = (n - g < avail) ? (n - g) : avail;
        wa_memcpy(out + g, t->tls_buf + t->tls_pos, take);
        t->tls_pos += take; g += take;
    }
    return 0;
}

static int wa_wss_upgrade(wa_tls_ws_t *t, const char *host, const char *path) {
    uint8_t kraw[16];
    for (int i = 0; i < 16; i += 4) {
        uint32_t r = t->rand32();
        for (int j = 0; j < 4; j++) kraw[i+j] = (uint8_t)(r >> (j * 8));
    }
    char kb64[32]; wa_b64_enc(kraw, 16, kb64);
    char req[320]; uint32_t p = 0;
    const char *parts[] = {
        "GET ", path, " HTTP/1.1\r\nHost: ", host,
        "\r\nOrigin: https://", host,
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ", kb64,
        "\r\nSec-WebSocket-Version: 13\r\n\r\n", 0
    };
    for (int i = 0; parts[i]; i++)
        for (const char *s = parts[i]; *s && p + 1 < sizeof(req); s++) req[p++] = *s;
    if (tls13_send_rec(t, 0x17u, (const uint8_t *)req, p) < 0) return -1;

    /* Legge risposta HTTP 101 fino a \r\n\r\n */
    uint8_t h[4] = {0,0,0,0};
    for (int i = 0; i < 2048; i++) {
        uint8_t c = 0;
        if (wa_tls13_read_bytes(t, &c, 1) < 0) return -2;
        h[0]=h[1]; h[1]=h[2]; h[2]=h[3]; h[3]=c;
        if (h[0]=='\r' && h[1]=='\n' && h[2]=='\r' && h[3]=='\n') return 0;
    }
    return -3;
}

static int32_t wa_wss_send(wa_tls_ws_t *t, const void *buf, int32_t len) {
    static uint8_t frame[8200];
    if (len <= 0 || len > 8150) return -1;
    uint32_t p = 0;
    frame[p++] = 0x82u; /* FIN + Binary */
    if (len < 126) frame[p++] = (uint8_t)(0x80u | len);
    else { frame[p++] = 0x80u | 126u; frame[p++] = (uint8_t)(len >> 8); frame[p++] = (uint8_t)len; }
    uint32_t mk = t->rand32();
    uint8_t mask[4] = {(uint8_t)mk, (uint8_t)(mk>>8), (uint8_t)(mk>>16), (uint8_t)(mk>>24)};
    wa_memcpy(frame + p, mask, 4); p += 4;
    const uint8_t *src = (const uint8_t *)buf;
    for (int32_t i = 0; i < len; i++) frame[p++] = src[i] ^ mask[i & 3];
    if (tls13_send_rec(t, 0x17u, frame, p) < 0) return -1;
    return len;
}

static int32_t wa_wss_recv(wa_tls_ws_t *t, void *buf, int32_t len) {
    if (t->ws_pos >= t->ws_len) {
        while (1) {
            uint8_t fh[2];
            if (wa_tls13_read_bytes(t, fh, 2) < 0) {
#ifdef WA_HOST_DIAGNOSTIC
                fprintf(stderr, "[ws-header] read failed\n");
#endif
                return -1;
            }
            uint8_t op = fh[0] & 0x0Fu;
            uint32_t flen = fh[1] & 0x7Fu;
            if (flen == 126u) {
                uint8_t ex[2]; if (wa_tls13_read_bytes(t, ex, 2) < 0) {
#ifdef WA_HOST_DIAGNOSTIC
                    fprintf(stderr, "[ws-header] 16-bit length failed\n");
#endif
                    return -1;
                }
                flen = ((uint32_t)ex[0] << 8) | ex[1];
            } else if (flen == 127u) {
                uint8_t ex[8]; if (wa_tls13_read_bytes(t, ex, 8) < 0) {
#ifdef WA_HOST_DIAGNOSTIC
                    fprintf(stderr, "[ws-header] 64-bit length failed\n");
#endif
                    return -1;
                }
                flen = ((uint32_t)ex[4]<<24)|((uint32_t)ex[5]<<16)|((uint32_t)ex[6]<<8)|ex[7];
            }
#ifdef WA_HOST_DIAGNOSTIC
            fprintf(stderr, "[ws-frame] op=%u fin=%u len=%u\n", (unsigned)op,
                    (unsigned)(fh[0] >> 7), (unsigned)flen);
#endif
            if (flen > sizeof(t->ws_buf)) return -2;
            if (flen > 0 && wa_tls13_read_bytes(t, t->ws_buf, flen) < 0) return -1;
            /* WhatsApp sometimes tunnels its 1011 close control bytes in a
             * four-byte binary WSS message. Do not mistake them for a WA
             * Noise length prefix (0x880203 = 8,913,411 bytes). */
            if (op == 2u && flen == 4u && t->ws_buf[0] == 0x88u &&
                t->ws_buf[1] == 0x02u && t->ws_buf[2] == 0x03u &&
                t->ws_buf[3] == 0xF3u) {
#ifdef WA_HOST_DIAGNOSTIC
                fprintf(stderr, "[wa-server] tunneled WebSocket close 1011\n");
#endif
                return -1011;
            }
#ifdef WA_HOST_DIAGNOSTIC
            if (op == 2u && flen == 4u)
                fprintf(stderr, "[ws-short] %02X %02X %02X %02X\n",
                        t->ws_buf[0], t->ws_buf[1], t->ws_buf[2], t->ws_buf[3]);
#endif
            if (op == 8u) {
                unsigned code = flen >= 2 ? ((unsigned)t->ws_buf[0] << 8) | t->ws_buf[1] : 1005;
                return code >= 1000 ? -(int)code : -1;
            }
            if (op == 9u) { /* Ping -> Pong */
                uint8_t pong[136]; uint32_t pp = 0;
                uint32_t pl = flen < 125 ? flen : 125;
                pong[pp++] = 0x8Au; pong[pp++] = (uint8_t)(0x80u | pl);
                pong[pp++]=0; pong[pp++]=0; pong[pp++]=0; pong[pp++]=0;
                if (pl) { wa_memcpy(pong + pp, t->ws_buf, pl); pp += pl; }
                (void)tls13_send_rec(t, 0x17u, pong, pp);
                continue;
            }
            if (flen && (op == 0u || op == 1u || op == 2u)) { t->ws_pos = 0; t->ws_len = flen; break; }
        }
    }
    uint32_t avail = t->ws_len - t->ws_pos;
    uint32_t take = ((uint32_t)len < avail) ? (uint32_t)len : avail;
    wa_memcpy(buf, t->ws_buf + t->ws_pos, take);
    t->ws_pos += take;
    return (int32_t)take;
}

#endif /* WA_TLS13_WS_H */
