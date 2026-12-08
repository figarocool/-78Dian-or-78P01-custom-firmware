/*
 * wa_sctp.h - Minimal freestanding SCTP (RFC 4960) + WebRTC DataChannel id=0
 * client for WhatsApp VoIP relay media transport (over DTLS 1.2).
 * Zero malloc, zero float. Uses wa_crc32c() from wa_voip_crypto.h.
 */
#ifndef WA_SCTP_H
#define WA_SCTP_H

#include <stdint.h>

#define WA_SCTP_PORT      5000u
#define WA_SCTP_PPID_BIN  53u   /* WebRTC Binary DataChannel PPID */

typedef int (*wa_sctp_tx_fn)(void *ctx, const uint8_t *buf, uint32_t len);

typedef struct {
    wa_sctp_tx_fn tx_cb;
    void         *tx_ctx;
    uint32_t      local_vtag;
    uint32_t      peer_vtag;
    uint32_t      tx_tsn;
    uint32_t      rx_tsn;
    uint8_t       rx_tsn_init;
    uint8_t       state; /* 0=closed, 1=init_sent, 2=cookie_sent, 3=open */
    uint16_t      pad;
} wa_sctp_t;

static inline void wa_be16_put(uint8_t *p, uint16_t v) { p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }
static inline void wa_be32_put(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }
static inline void wa_le32_put(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
static inline uint16_t wa_be16_get(const uint8_t *p) { return (uint16_t)(((uint16_t)p[0]<<8)|p[1]); }
static inline uint32_t wa_be32_get(const uint8_t *p) { return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3]; }

static int wa_sctp_emit(wa_sctp_t *s, uint32_t vtag, uint8_t *pkt, uint32_t total_len) {
    wa_be16_put(pkt + 0, WA_SCTP_PORT);
    wa_be16_put(pkt + 2, WA_SCTP_PORT);
    wa_be32_put(pkt + 4, vtag);
    pkt[8] = pkt[9] = pkt[10] = pkt[11] = 0u;
    uint32_t crc = wa_crc32c(pkt, total_len);
    wa_le32_put(pkt + 8, crc); /* RFC 4960: CRC32C stored little-endian */
    return s->tx_cb(s->tx_ctx, pkt, total_len);
}

static void wa_sctp_init(wa_sctp_t *s, wa_sctp_tx_fn tx_cb, void *tx_ctx, uint32_t local_vtag) {
    s->tx_cb = tx_cb; s->tx_ctx = tx_ctx;
    s->local_vtag = local_vtag ? local_vtag : 0x5A313031u;
    s->peer_vtag = 0u;
    s->tx_tsn = 1u;
    s->rx_tsn = 0u;
    s->rx_tsn_init = 0u;
    s->state = 0u;
}

static int wa_sctp_send_init(wa_sctp_t *s) {
    uint8_t pkt[32];
    /* Chunk type 1 (INIT), flags 0, length 20 */
    pkt[12] = 1u; pkt[13] = 0u; wa_be16_put(pkt + 14, 20u);
    wa_be32_put(pkt + 16, s->local_vtag); /* Initiate Tag */
    wa_be32_put(pkt + 20, 65536u);        /* a_rwnd */
    wa_be16_put(pkt + 24, 16u);           /* Outbound Streams */
    wa_be16_put(pkt + 26, 16u);           /* Inbound Streams */
    wa_be32_put(pkt + 28, s->tx_tsn);     /* Initial TSN */
    s->state = 1u;
    return wa_sctp_emit(s, 0u, pkt, 32u);
}

static int wa_sctp_send_sack(wa_sctp_t *s) {
    uint8_t pkt[28];
    /* Chunk type 3 (SACK), flags 0, length 16 */
    pkt[12] = 3u; pkt[13] = 0u; wa_be16_put(pkt + 14, 16u);
    wa_be32_put(pkt + 16, s->rx_tsn);
    wa_be32_put(pkt + 20, 65536u);
    wa_be16_put(pkt + 24, 0u);
    wa_be16_put(pkt + 26, 0u);
    return wa_sctp_emit(s, s->peer_vtag, pkt, 28u);
}

/* Sends one unordered binary message on WebRTC DataChannel id=0 (PPID 53). */
static int wa_sctp_send_dc(wa_sctp_t *s, const uint8_t *data, uint32_t len) {
    if (s->state != 3u || len == 0u || len > 1300u) return -1;
    uint8_t pkt[1360];
    uint16_t clen = (uint16_t)(16u + len);
    uint32_t pad = (4u - (clen & 3u)) & 3u;
    /* Chunk type 0 (DATA), flags 0x07 (U|B|E = unordered, complete message) */
    pkt[12] = 0u; pkt[13] = 0x07u; wa_be16_put(pkt + 14, clen);
    wa_be32_put(pkt + 16, s->tx_tsn++);
    wa_be16_put(pkt + 20, 0u);              /* Stream ID = 0 */
    wa_be16_put(pkt + 22, 0u);              /* Stream Seq = 0 (unordered) */
    wa_be32_put(pkt + 24, WA_SCTP_PPID_BIN);/* PPID = 53 (WebRTC Binary) */
    for (uint32_t i = 0; i < len; i++) pkt[28u + i] = data[i];
    for (uint32_t i = 0; i < pad; i++) pkt[28u + len + i] = 0u;
    return wa_sctp_emit(s, s->peer_vtag, pkt, 12u + clen + pad);
}

/* Processes one incoming SCTP packet from DTLS.
 * Returns > 0 (bytes written to dc_out) if a DataChannel DATA message arrived,
 * 0 if control chunk handled (INIT-ACK, COOKIE-ACK, SACK, HEARTBEAT), < 0 on error. */
static int wa_sctp_input(wa_sctp_t *s, const uint8_t *pkt, uint32_t plen,
                         uint8_t *dc_out, uint32_t dc_cap) {
    if (plen < 16u) return -1;
    uint32_t off = 12u;
    int got_data = 0;
    while (off + 4u <= plen) {
        uint8_t ctype = pkt[off];
        uint16_t clen = wa_be16_get(pkt + off + 2);
        if (clen < 4u || off + clen > plen) break;
        const uint8_t *cb = pkt + off + 4u;
        uint32_t cblen = (uint32_t)clen - 4u;

        if (ctype == 2u && cblen >= 16u) { /* INIT-ACK */
            s->peer_vtag = wa_be32_get(cb + 0);
            s->rx_tsn = wa_be32_get(cb + 12) - 1u;
            /* Scan optional TLV params for State Cookie (type 0x0007) */
            uint32_t po = 16u;
            while (po + 4u <= cblen) {
                uint16_t pt = wa_be16_get(cb + po);
                uint16_t pl = wa_be16_get(cb + po + 2);
                if (pl < 4u || po + pl > cblen) break;
                if (pt == 7u && pl - 4u <= 1200u) {
                    uint8_t ce[1240];
                    uint16_t cel = (uint16_t)pl; /* 4-byte chunk hdr + cookie bytes */
                    uint32_t pad = (4u - (cel & 3u)) & 3u;
                    ce[12] = 10u; ce[13] = 0u; wa_be16_put(ce + 14, cel);
                    for (uint32_t i = 0; i < (uint32_t)(pl - 4u); i++) ce[16u + i] = cb[po + 4u + i];
                    for (uint32_t i = 0; i < pad; i++) ce[16u + (pl - 4u) + i] = 0u;
                    s->state = 2u;
                    (void)wa_sctp_emit(s, s->peer_vtag, ce, 12u + cel + pad);
                    break;
                }
                po += (uint32_t)((pl + 3u) & ~3u);
            }
        } else if (ctype == 11u) { /* COOKIE-ACK */
            s->state = 3u;
        } else if (ctype == 4u && cblen <= 1200u) { /* HEARTBEAT -> HEARTBEAT-ACK */
            uint8_t ha[1240];
            uint32_t pad = (4u - (clen & 3u)) & 3u;
            ha[12] = 5u; ha[13] = 0u; wa_be16_put(ha + 14, clen);
            for (uint32_t i = 0; i < cblen; i++) ha[16u + i] = cb[i];
            for (uint32_t i = 0; i < pad; i++) ha[16u + cblen + i] = 0u;
            (void)wa_sctp_emit(s, s->peer_vtag, ha, 12u + clen + pad);
        } else if (ctype == 0u && cblen >= 12u) { /* DATA */
            uint32_t tsn = wa_be32_get(cb + 0);
            if (!s->rx_tsn_init || (int32_t)(tsn - s->rx_tsn) > 0) {
                s->rx_tsn = tsn;
                s->rx_tsn_init = 1u;
            }
            (void)wa_sctp_send_sack(s);
            uint32_t dlen = cblen - 12u;
            if (dc_out && dlen > 0u && dlen <= dc_cap && got_data == 0) {
                for (uint32_t i = 0; i < dlen; i++) dc_out[i] = cb[12u + i];
                got_data = (int)dlen;
            }
        }
        off += (uint32_t)((clen + 3u) & ~3u);
    }
    return got_data;
}

#endif /* WA_SCTP_H */
