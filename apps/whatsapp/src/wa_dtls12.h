/*
 * wa_dtls12.h - Minimal freestanding DTLS 1.2 client (RFC 6347 + RFC 5289)
 * for WhatsApp VoIP relay transport (UDP -> DTLS 1.2 -> SCTP -> DataChannel).
 * Cipher suites: TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256 (0xC02B)
 *                TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256   (0xC02F)
 * Key exchange: X25519 (0x001D). Server cert skipped (media auth is HBH SRTP).
 * Reuses wa_x25519, wa_sha256_*, wa_hmac_sha256 (wa_noise.h) and wa_aes128_gcm (wa_tls13_ws.h).
 */
#ifndef WA_DTLS12_H
#define WA_DTLS12_H

#include <stdint.h>

typedef int (*wa_dtls_tx_fn)(void *ctx, const uint8_t *buf, uint32_t len);
typedef int (*wa_dtls_rx_fn)(void *ctx, uint8_t *buf, uint32_t cap);

typedef struct {
    wa_dtls_tx_fn tx_cb;
    wa_dtls_rx_fn rx_cb;
    void         *io_ctx;
    uint32_t    (*rand32)(void);

    uint8_t  cli_rand[32];
    uint8_t  srv_rand[32];
    uint8_t  eph_priv[32];
    uint8_t  eph_pub[32];
    uint8_t  srv_pub[32];
    uint8_t  cookie[32];
    uint8_t  cookie_len;
    uint8_t  got_srv_key;
    uint8_t  got_cert_req;
    uint8_t  ready;

    uint16_t tx_epoch;
    uint64_t tx_seq;
    uint16_t msg_seq;

    uint8_t  master_secret[48];
    uint8_t  cli_key[16];
    uint8_t  srv_key[16];
    uint8_t  cli_iv[4];
    uint8_t  srv_iv[4];

    wa_sha256_t hs_hash;
} wa_dtls12_t;

/* TLS 1.2 P_SHA256 PRF (RFC 5246 Section 5) */
static void wa_dtls_prf(const uint8_t *secret, uint32_t slen, const char *label,
                        const uint8_t *seed, uint32_t seed_len, uint8_t *out, uint32_t olen) {
    uint32_t llen = 0; while (label[llen]) llen++;
    uint8_t a[32], buf[160], tmp[32];
    /* A(1) = HMAC(secret, label + seed) */
    uint32_t ls = 0;
    for (uint32_t i = 0; i < llen && ls < sizeof(buf); i++) buf[ls++] = (uint8_t)label[i];
    for (uint32_t i = 0; i < seed_len && ls < sizeof(buf); i++) buf[ls++] = seed[i];
    wa_hmac_sha256(secret, slen, buf, ls, a);
    uint32_t pos = 0;
    while (pos < olen) {
        uint8_t cat[192];
        uint32_t cl = 0;
        for (int i = 0; i < 32; i++) cat[cl++] = a[i];
        for (uint32_t i = 0; i < ls && cl < sizeof(cat); i++) cat[cl++] = buf[i];
        wa_hmac_sha256(secret, slen, cat, cl, tmp);
        uint32_t take = (olen - pos < 32u) ? (olen - pos) : 32u;
        for (uint32_t i = 0; i < take; i++) out[pos++] = tmp[i];
        if (pos < olen) wa_hmac_sha256(secret, slen, a, 32, a);
    }
}

static void wa_dtls_write_rec_hdr(uint8_t h[13], uint8_t rtype, uint16_t epoch, uint64_t seq, uint16_t rlen) {
    h[0] = rtype;
    h[1] = 0xFEu; h[2] = 0xFDu; /* DTLS 1.2 */
    h[3] = (uint8_t)(epoch >> 8); h[4] = (uint8_t)epoch;
    h[5] = (uint8_t)(seq >> 40); h[6] = (uint8_t)(seq >> 32); h[7] = (uint8_t)(seq >> 24);
    h[8] = (uint8_t)(seq >> 16); h[9] = (uint8_t)(seq >> 8);  h[10] = (uint8_t)seq;
    h[11] = (uint8_t)(rlen >> 8); h[12] = (uint8_t)rlen;
}

static int wa_dtls_send_plain(wa_dtls12_t *d, uint8_t rtype, const uint8_t *body, uint32_t len) {
    uint8_t rec[1500];
    if (13u + len > sizeof(rec)) return -1;
    wa_dtls_write_rec_hdr(rec, rtype, d->tx_epoch, d->tx_seq++, (uint16_t)len);
    for (uint32_t i = 0; i < len; i++) rec[13u + i] = body[i];
    return d->tx_cb(d->io_ctx, rec, 13u + len);
}

static int wa_dtls_send_enc(wa_dtls12_t *d, uint8_t rtype, const uint8_t *pt, uint32_t plen) {
    uint8_t rec[1500];
    if (13u + 8u + plen + 16u > sizeof(rec)) return -1;
    uint64_t seq = d->tx_seq++;
    uint16_t rlen = (uint16_t)(8u + plen + 16u);
    wa_dtls_write_rec_hdr(rec, rtype, d->tx_epoch, seq, rlen);
    /* Explicit 8-byte nonce = epoch(2) || seq(6) */
    uint8_t nonce[12];
    for (int i = 0; i < 4; i++) nonce[i] = d->cli_iv[i];
    for (int i = 0; i < 8; i++) { nonce[4 + i] = rec[3 + i]; rec[13 + i] = rec[3 + i]; }
    /* AAD = epoch(2) || seq(6) || type(1) || 0xFE 0xFD || plen(2) */
    uint8_t aad[13];
    for (int i = 0; i < 8; i++) aad[i] = rec[3 + i];
    aad[8] = rtype; aad[9] = 0xFEu; aad[10] = 0xFDu;
    aad[11] = (uint8_t)(plen >> 8); aad[12] = (uint8_t)plen;
    wa_aes128_gcm(d->cli_key, nonce, aad, 13, pt, plen, rec + 21, rec + 21 + plen, 1);
    return d->tx_cb(d->io_ctx, rec, 13u + rlen);
}

static int wa_dtls_send_hs(wa_dtls12_t *d, uint8_t htype, const uint8_t *body, uint32_t blen, int hash_it, int enc) {
    uint8_t hs[512];
    if (12u + blen > sizeof(hs)) return -1;
    hs[0] = htype;
    hs[1] = (uint8_t)(blen >> 16); hs[2] = (uint8_t)(blen >> 8); hs[3] = (uint8_t)blen;
    hs[4] = (uint8_t)(d->msg_seq >> 8); hs[5] = (uint8_t)d->msg_seq;
    d->msg_seq++;
    hs[6] = 0; hs[7] = 0; hs[8] = 0; /* frag_offset = 0 */
    hs[9] = hs[1]; hs[10] = hs[2]; hs[11] = hs[3]; /* frag_len = len */
    for (uint32_t i = 0; i < blen; i++) hs[12u + i] = body[i];
    if (hash_it) wa_sha256_upd(&d->hs_hash, hs, 12u + blen);
    return enc ? wa_dtls_send_enc(d, 22u, hs, 12u + blen) : wa_dtls_send_plain(d, 22u, hs, 12u + blen);
}

static int wa_dtls_send_client_hello(wa_dtls12_t *d) {
    uint8_t ch[160];
    uint32_t p = 0;
    ch[p++] = 0xFEu; ch[p++] = 0xFDu; /* DTLS 1.2 */
    for (int i = 0; i < 32; i++) ch[p++] = d->cli_rand[i];
    ch[p++] = 0u; /* session_id len = 0 */
    ch[p++] = d->cookie_len;
    for (uint8_t i = 0; i < d->cookie_len; i++) ch[p++] = d->cookie[i];
    /* Cipher suites: 0xC02B (ECDHE-ECDSA-AES128-GCM-SHA256), 0xC02F (ECDHE-RSA-AES128-GCM-SHA256) */
    ch[p++] = 0x00u; ch[p++] = 0x04u;
    ch[p++] = 0xC0u; ch[p++] = 0x2Bu;
    ch[p++] = 0xC0u; ch[p++] = 0x2Fu;
    ch[p++] = 0x01u; ch[p++] = 0x00u; /* compression: null */
    /* Extensions */
    uint32_t ext_len_pos = p; p += 2;
    /* supported_groups (0x000A): x25519 (0x001D) preferred, secp256r1 (0x0017) for ECDSA cert compat */
    ch[p++] = 0x00u; ch[p++] = 0x0Au; ch[p++] = 0x00u; ch[p++] = 0x06u;
    ch[p++] = 0x00u; ch[p++] = 0x04u; ch[p++] = 0x00u; ch[p++] = 0x1Du; ch[p++] = 0x00u; ch[p++] = 0x17u;
    /* ec_point_formats (0x000B): uncompressed (0) */
    ch[p++] = 0x00u; ch[p++] = 0x0Bu; ch[p++] = 0x00u; ch[p++] = 0x02u;
    ch[p++] = 0x01u; ch[p++] = 0x00u;
    /* signature_algorithms (0x000D): ecdsa_secp256r1_sha256, rsa_pss_rsae_sha256, rsa_pkcs1_sha256, ed25519 */
    ch[p++] = 0x00u; ch[p++] = 0x0Du; ch[p++] = 0x00u; ch[p++] = 0x0Au;
    ch[p++] = 0x00u; ch[p++] = 0x08u;
    ch[p++] = 0x04u; ch[p++] = 0x03u;
    ch[p++] = 0x08u; ch[p++] = 0x04u;
    ch[p++] = 0x04u; ch[p++] = 0x01u;
    ch[p++] = 0x08u; ch[p++] = 0x07u;
    uint32_t el = p - ext_len_pos - 2u;
    ch[ext_len_pos] = (uint8_t)(el >> 8); ch[ext_len_pos + 1] = (uint8_t)el;
    wa_sha256_init(&d->hs_hash); /* reset transcript for this ClientHello */
    return wa_dtls_send_hs(d, 1u, ch, p, 1, 0);
}

static int wa_dtls12_handshake(wa_dtls12_t *d) {
    d->tx_epoch = 0u; d->tx_seq = 0u; d->msg_seq = 0u;
    d->cookie_len = 0u; d->got_srv_key = 0u; d->got_cert_req = 0u; d->ready = 0u;
    for (int i = 0; i < 32; i += 4) {
        uint32_t r = d->rand32(), r2 = d->rand32();
        for (int j = 0; j < 4; j++) {
            d->cli_rand[i + j] = (uint8_t)(r >> (j * 8));
            d->eph_priv[i + j] = (uint8_t)(r2 >> (j * 8));
        }
    }
    static const uint8_t base9[32] = {9};
    wa_x25519(d->eph_pub, d->eph_priv, base9);

    if (wa_dtls_send_client_hello(d) < 0) return -1;

    static uint8_t pkt[1600];
    int got_shd = 0, got_srv_fin = 0;
    for (int iter = 0; iter < 40 && !got_srv_fin; iter++) {
        int n = d->rx_cb(d->io_ctx, pkt, sizeof(pkt));
        if (n <= 0) {
            if (!got_shd) (void)wa_dtls_send_client_hello(d);
            continue;
        }
        uint32_t off = 0;
        while (off + 13u <= (uint32_t)n) {
            uint8_t rtype = pkt[off];
            uint16_t epoch = (uint16_t)((pkt[off + 3] << 8) | pkt[off + 4]);
            uint16_t rlen  = (uint16_t)((pkt[off + 11] << 8) | pkt[off + 12]);
            if (off + 13u + rlen > (uint32_t)n) break;
            const uint8_t *rb = pkt + off + 13u;

            if (rtype == 22u && epoch == 0u && rlen >= 12u) {
                uint32_t hoff = 0;
                while (hoff + 12u <= rlen) {
                    const uint8_t *hm = rb + hoff;
                    uint8_t htype = hm[0];
                    uint32_t flen = ((uint32_t)hm[9] << 16) | ((uint32_t)hm[10] << 8) | hm[11];
                    if (hoff + 12u + flen > rlen) break;
                    const uint8_t *hb = hm + 12u;
                    if (htype == 3u && flen >= 3u) { /* HelloVerifyRequest */
                        uint8_t cl = hb[2];
                        if (cl <= 32u && 3u + cl <= flen) {
                            d->cookie_len = cl;
                            for (uint8_t i = 0; i < cl; i++) d->cookie[i] = hb[3u + i];
                            if (wa_dtls_send_client_hello(d) < 0) return -2;
                        }
                    } else if (!d->ready) {
                        uint32_t foff = ((uint32_t)hm[6] << 16) | ((uint32_t)hm[7] << 8) | hm[8];
                        if (foff == 0u) {
                            uint8_t norm[12];
                            for (int i = 0; i < 6; i++) norm[i] = hm[i];
                            norm[6] = 0; norm[7] = 0; norm[8] = 0;
                            norm[9] = hm[1]; norm[10] = hm[2]; norm[11] = hm[3];
                            wa_sha256_upd(&d->hs_hash, norm, 12u);
                        }
                        if (flen > 0u) wa_sha256_upd(&d->hs_hash, hb, flen);
                        if (foff == 0u && htype == 2u && flen >= 34u) { /* ServerHello */
                            for (int i = 0; i < 32; i++) d->srv_rand[i] = hb[2 + i];
                        } else if (foff == 0u && htype == 12u && flen >= 4u) { /* ServerKeyExchange */
                            if (hb[0] == 3u && hb[1] == 0x00u && hb[2] == 0x1Du && hb[3] == 32u && flen >= 36u) {
                                for (int i = 0; i < 32; i++) d->srv_pub[i] = hb[4 + i];
                                d->got_srv_key = 1u;
                            }
                        } else if (htype == 13u) { /* CertificateRequest */
                            d->got_cert_req = 1u;
                        } else if (htype == 14u) { /* ServerHelloDone */
                            got_shd = 1;
                        }
                    }
                    hoff += 12u + flen;
                }
            } else if (rtype == 22u && epoch == 1u && d->ready && rlen >= 24u) {
                /* Encrypted Server Finished -> verify GCM decrypt */
                uint8_t nonce[12], aad[13], pt[64], tag[16];
                uint32_t clen = rlen - 8u - 16u;
                if (clen <= sizeof(pt)) {
                    for (int i = 0; i < 4; i++) nonce[i] = d->srv_iv[i];
                    for (int i = 0; i < 8; i++) nonce[4 + i] = rb[i];
                    for (int i = 0; i < 8; i++) aad[i] = pkt[off + 3 + i];
                    aad[8] = 22u; aad[9] = 0xFEu; aad[10] = 0xFDu;
                    aad[11] = (uint8_t)(clen >> 8); aad[12] = (uint8_t)clen;
                    for (int i = 0; i < 16; i++) tag[i] = rb[8u + clen + i];
                    if (wa_aes128_gcm(d->srv_key, nonce, aad, 13, rb + 8u, clen, pt, tag, 0) == 0 && pt[0] == 20u) {
                        got_srv_fin = 1;
                    }
                }
            }
            off += 13u + rlen;
        }

        if (got_shd && !d->ready) {
            if (!d->got_srv_key) return -3;
            /* Optional empty Certificate if server sent CertificateRequest */
            if (d->got_cert_req) {
                uint8_t empty_cert[3] = {0, 0, 0};
                if (wa_dtls_send_hs(d, 11u, empty_cert, 3u, 1, 0) < 0) return -4;
            }
            /* ClientKeyExchange: len(1)=32 || eph_pub(32) */
            uint8_t cke[33];
            cke[0] = 32u;
            for (int i = 0; i < 32; i++) cke[1 + i] = d->eph_pub[i];
            if (wa_dtls_send_hs(d, 16u, cke, 33u, 1, 0) < 0) return -5;

            /* Derive master_secret + key_block (AES-128-GCM: 16+16+4+4 = 40 bytes) */
            uint8_t pms[32], seed[64], kb[40];
            wa_x25519(pms, d->eph_priv, d->srv_pub);
            for (int i = 0; i < 32; i++) { seed[i] = d->cli_rand[i]; seed[32 + i] = d->srv_rand[i]; }
            wa_dtls_prf(pms, 32, "master secret", seed, 64, d->master_secret, 48);
            for (int i = 0; i < 32; i++) { seed[i] = d->srv_rand[i]; seed[32 + i] = d->cli_rand[i]; }
            wa_dtls_prf(d->master_secret, 48, "key expansion", seed, 64, kb, 40);
            for (int i = 0; i < 16; i++) { d->cli_key[i] = kb[i]; d->srv_key[i] = kb[16 + i]; }
            for (int i = 0; i < 4; i++)  { d->cli_iv[i]  = kb[32 + i]; d->srv_iv[i] = kb[36 + i]; }

            /* ChangeCipherSpec */
            uint8_t ccs = 1u;
            if (wa_dtls_send_plain(d, 20u, &ccs, 1u) < 0) return -6;
            d->tx_epoch = 1u; d->tx_seq = 0u;

            /* Client Finished (encrypted, epoch 1) */
            wa_sha256_t hc = d->hs_hash;
            uint8_t hdig[32], vdata[12];
            wa_sha256_fin(&hc, hdig);
            wa_dtls_prf(d->master_secret, 48, "client finished", hdig, 32, vdata, 12);
            if (wa_dtls_send_hs(d, 20u, vdata, 12u, 0, 1) < 0) return -7;
            d->ready = 1u;
        }
    }
    return got_srv_fin ? 0 : -8;
}

static int wa_dtls12_send(wa_dtls12_t *d, const uint8_t *pt, uint32_t plen) {
    if (!d->ready) return -1;
    return wa_dtls_send_enc(d, 23u, pt, plen);
}

/* Receives and decrypts one DTLS Application Data record (returns >0 bytes, 0 if non-appdata, <0 on err). */
static int wa_dtls12_recv(wa_dtls12_t *d, uint8_t *out, uint32_t cap) {
    if (!d->ready) return -1;
    static uint8_t pkt[1600];
    int n = d->rx_cb(d->io_ctx, pkt, sizeof(pkt));
    if (n <= 0) return n;
    if (n < 13 + 8 + 16) return 0;
    uint8_t rtype = pkt[0];
    uint16_t epoch = (uint16_t)((pkt[3] << 8) | pkt[4]);
    uint16_t rlen  = (uint16_t)((pkt[11] << 8) | pkt[12]);
    if (rtype != 23u || epoch != 1u || 13u + rlen > (uint32_t)n || rlen < 24u) return 0;
    uint32_t clen = rlen - 24u;
    if (clen > cap) return -2;
    uint8_t nonce[12], aad[13], tag[16];
    for (int i = 0; i < 4; i++) nonce[i] = d->srv_iv[i];
    for (int i = 0; i < 8; i++) nonce[4 + i] = pkt[13 + i];
    for (int i = 0; i < 8; i++) aad[i] = pkt[3 + i];
    aad[8] = 23u; aad[9] = 0xFEu; aad[10] = 0xFDu;
    aad[11] = (uint8_t)(clen >> 8); aad[12] = (uint8_t)clen;
    for (int i = 0; i < 16; i++) tag[i] = pkt[21u + clen + i];
    if (wa_aes128_gcm(d->srv_key, nonce, aad, 13, pkt + 21u, clen, out, tag, 0) != 0) return -3;
    return (int)clen;
}

#endif /* WA_DTLS12_H */
