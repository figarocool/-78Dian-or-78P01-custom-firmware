/*
 * wa_voip_call.h - Native WhatsApp 1:1 Voice Call Engine for Sony Ericsson Z1010
 *
 * Full native stack (zero malloc, zero float):
 *   UDP -> DTLS 1.2 (wa_dtls12.h) -> SCTP DataChannel (wa_sctp.h)
 *   -> STUN Allocate (0x0003) & Consent Ping (0x0801)
 *   -> WARP RTP (PT 120, 0x90, ext 0xDEBE) + E2E SRTP + WARP MI (wa_voip_crypto.h)
 *   -> Opus 8 kHz (ABI v15) <-> Hardware VoLTE DSP full-duplex 8 kHz PCM (ABI v15).
 */
#ifndef WA_VOIP_CALL_H
#define WA_VOIP_CALL_H

#include "wa_voip_crypto.h"
#include "wa_dtls12.h"
#include "wa_sctp.h"

/* Format JID into device-qualified participant ID (e.g. "12345@lid" -> "12345:0@lid"). */
static void wa_voip_fmt_pid(const char *jid, char *out, uint32_t cap) {
    if (!jid || !cap) return;
    uint32_t at = 0, colon = 0, slash = 0, len = 0;
    while (jid[len]) {
        if (jid[len] == '/' && !slash) slash = len;
        len++;
    }
    if (slash) len = slash;
    for (uint32_t i = 0; i < len; i++) {
        if (jid[i] == '@' && !at) at = i;
        if (jid[i] == ':' && !at && !colon) colon = i;
    }
    uint32_t p = 0;
    if (at && !colon) {
        for (uint32_t i = 0; i < at && p + 1 < cap; i++) out[p++] = jid[i];
        if (p + 2 < cap) { out[p++] = ':'; out[p++] = '0'; }
        for (uint32_t i = at; i < len && p + 1 < cap; i++) out[p++] = jid[i];
    } else {
        for (uint32_t i = 0; i < len && p + 1 < cap; i++) out[p++] = jid[i];
    }
    out[p] = 0;
}

/* Build up to 3 candidate peer participant IDs for E2E SRTP recv key matching. */
static int wa_voip_peer_variants(const char *jid, char out[3][56]) {
    int n = 0;
    if (!jid || !jid[0]) return 0;
    /* 0: device-qualified (:0 if missing) */
    wa_voip_fmt_pid(jid, out[n], 56);
    if (out[n][0]) n++;
    /* 1: exact JID (without /resource) */
    uint32_t i = 0;
    while (jid[i] && jid[i] != '/' && i < 55) { out[n][i] = jid[i]; i++; }
    out[n][i] = 0;
    if (out[n][0] && !wa_streq(out[n], out[0])) n++;
    /* 2: if :N@ present, also try :0@ */
    const char *col = 0, *at = 0;
    for (const char *s = jid; *s && *s != '/'; s++) {
        if (*s == ':' && !at && !col) col = s;
        if (*s == '@' && !at) at = s;
    }
    if (col && at && n < 3) {
        uint32_t p = 0;
        for (const char *s = jid; s < col && p < 50; s++) out[n][p++] = *s;
        out[n][p++] = ':'; out[n][p++] = '0';
        for (const char *s = at; *s && *s != '/' && p < 55; s++) out[n][p++] = *s;
        out[n][p] = 0;
        if (!wa_streq(out[n], out[0]) && (n < 2 || !wa_streq(out[n], out[1]))) n++;
    }
    return n;
}

/* HKDF-SHA256(salt=slot_le32, ikm=call_id, info=participant_id, 4) -> LE u32 */
static uint32_t wa_voip_derive_ssrc(const char *call_id, const char *pid, uint32_t slot) {
    uint8_t salt[4];
    salt[0] = (uint8_t)(slot & 0xFFu);
    salt[1] = (uint8_t)((slot >> 8) & 0xFFu);
    salt[2] = (uint8_t)((slot >> 16) & 0xFFu);
    salt[3] = (uint8_t)((slot >> 24) & 0xFFu);
    uint8_t prk[32];
    wa_hmac_sha256(salt, 4, (const uint8_t *)call_id, wa_strlen(call_id), prk);
    uint8_t info_buf[80];
    uint32_t plen = wa_strlen(pid);
    if (plen > 78) plen = 78;
    wa_memcpy(info_buf, pid, plen);
    info_buf[plen] = 0x01u;
    uint8_t okm[32];
    wa_hmac_sha256(prk, 32, info_buf, plen + 1, okm);
    return (uint32_t)okm[0] | ((uint32_t)okm[1] << 8) |
           ((uint32_t)okm[2] << 16) | ((uint32_t)okm[3] << 24);
}

static uint32_t wa_voip_pb_uvarint(uint8_t *dst, uint32_t v) {
    uint32_t n = 0;
    while (v >= 0x80u) { dst[n++] = (uint8_t)((v & 0x7Fu) | 0x80u); v >>= 7; }
    dst[n++] = (uint8_t)v;
    return n;
}

/* Append STUN TLV (type, len, value, 4-byte zero pad) */
static uint32_t wa_voip_stun_attr(uint8_t *dst, uint16_t type, const uint8_t *val, uint16_t vlen) {
    dst[0] = (uint8_t)(type >> 8); dst[1] = (uint8_t)type;
    dst[2] = (uint8_t)(vlen >> 8); dst[3] = (uint8_t)vlen;
    if (vlen) wa_memcpy(dst + 4, val, vlen);
    uint32_t pad = (4u - (vlen & 3u)) & 3u;
    for (uint32_t i = 0; i < pad; i++) dst[4 + vlen + i] = 0;
    return 4u + vlen + pad;
}

/* Build WASM/Web STUN Allocate (0x0003): 0x4000 token + 0x4024 stream desc + 0x0016 ep + MI. */
static uint32_t wa_voip_build_allocate(uint8_t *out, const uint8_t tid[12],
                                       const uint8_t *token, uint16_t tlen,
                                       uint32_t ip_be, uint16_t port,
                                       const uint32_t ssrcs[9],
                                       const uint8_t *mi_key, uint16_t mi_klen) {
    static const uint8_t plan_p[9] = {0, 0, 0, 1, 1, 1, 2, 2, 2};
    static const uint8_t plan_l[9] = {0, 1, 2, 0, 1, 2, 0, 1, 2};
    uint8_t sdesc[160]; uint32_t sd_len = 0;
    for (int i = 0; i < 9; i++) {
        if (!ssrcs[i]) continue;
        uint8_t inner[24]; uint32_t il = 0;
        if (plan_p[i]) { inner[il++] = 0x08u; inner[il++] = plan_p[i]; }
        if (plan_l[i]) { inner[il++] = 0x10u; inner[il++] = plan_l[i]; }
        inner[il++] = 0x18u;
        il += wa_voip_pb_uvarint(inner + il, ssrcs[i]);
        sdesc[sd_len++] = 0x0Au;
        sdesc[sd_len++] = (uint8_t)il;
        wa_memcpy(sdesc + sd_len, inner, il);
        sd_len += il;
    }
    uint8_t ep_attr[8];
    ep_attr[0] = 0x00u; ep_attr[1] = 0x01u;
    uint16_t xp = (uint16_t)(port ^ 0x2112u);
    ep_attr[2] = (uint8_t)(xp >> 8); ep_attr[3] = (uint8_t)xp;
    ep_attr[4] = (uint8_t)(((ip_be >> 24) & 0xFFu) ^ 0x21u);
    ep_attr[5] = (uint8_t)(((ip_be >> 16) & 0xFFu) ^ 0x12u);
    ep_attr[6] = (uint8_t)(((ip_be >> 8) & 0xFFu) ^ 0xA4u);
    ep_attr[7] = (uint8_t)((ip_be & 0xFFu) ^ 0x42u);

    uint8_t attrs[320]; uint32_t alen = 0;
    alen += wa_voip_stun_attr(attrs + alen, 0x4000u, token, tlen);
    alen += wa_voip_stun_attr(attrs + alen, 0x4024u, sdesc, (uint16_t)sd_len);
    alen += wa_voip_stun_attr(attrs + alen, 0x0016u, ep_attr, 8);
    return wa_stun_encode(0x0003u, tid, attrs, alen, mi_key, mi_klen, 0, out, 400);
}

static void wa_voip_build_stun20(uint8_t out[20], uint16_t msg_type, const uint8_t tid[12]) {
    out[0] = (uint8_t)(msg_type >> 8); out[1] = (uint8_t)msg_type;
    out[2] = 0; out[3] = 0;
    out[4] = 0x21u; out[5] = 0x12u; out[6] = 0xA4u; out[7] = 0x42u;
    wa_memcpy(out + 8, tid, 12);
}

/* Extract Call.call_key (protobuf Message{ field 10 Call{ field 1 bytes call_key } }) */
static int wa_voip_extract_call_key(const uint8_t *pb, uint32_t len, uint8_t out32[32]) {
    /* Strip Signal PKCS7 padding if present, then scan protobuf field 10 (tag 0x52) -> field 1 (tag 0x0A) */
    uint32_t i = 0;
    while (i < len) {
        uint8_t tag = pb[i++];
        uint32_t wire = tag & 7u, field = tag >> 3;
        if (wire == 0) {
            while (i < len && (pb[i] & 0x80u)) i++;
            if (i < len) i++;
        } else if (wire == 2) {
            uint32_t l = 0, sh = 0;
            while (i < len) {
                uint8_t b = pb[i++];
                l |= (uint32_t)(b & 0x7Fu) << sh;
                if (!(b & 0x80u)) break;
                sh += 7;
            }
            if (i + l > len) break;
            if (field == 10u) {
                /* Inside Call message: look for field 1 (tag 0x0A), length 32 */
                uint32_t j = i, end = i + l;
                while (j < end) {
                    uint8_t t2 = pb[j++];
                    uint32_t w2 = t2 & 7u, f2 = t2 >> 3;
                    if (w2 == 0) {
                        while (j < end && (pb[j] & 0x80u)) j++;
                        if (j < end) j++;
                    } else if (w2 == 2) {
                        uint32_t l2 = 0, sh2 = 0;
                        while (j < end) {
                            uint8_t b2 = pb[j++];
                            l2 |= (uint32_t)(b2 & 0x7Fu) << sh2;
                            if (!(b2 & 0x80u)) break;
                            sh2 += 7;
                        }
                        if (j + l2 > end) break;
                        if (f2 == 1u && l2 == 32u) {
                            wa_memcpy(out32, pb + j, 32);
                            return 0;
                        }
                        j += l2;
                    } else break;
                }
            }
            i += l;
        } else if (wire == 5) {
            i += 4;
        } else if (wire == 1) {
            i += 8;
        } else {
            break;
        }
    }
    return -1;
}

typedef struct {
    const z1010_api_t *api;
    int32_t            udp;
    uint32_t           ip_be;
    uint16_t           port;
    wa_dtls12_t        dtls;
    wa_sctp_t          sctp;
    wa_srtp_keys_t     tx_keys;
    wa_srtp_keys_t     rx_keys[3];
    int                rx_key_cnt;
    int                rx_key_locked;
    uint32_t           tx_ssrc;
    uint32_t           tx_ts;
    uint32_t           tx_roc;
    uint16_t           tx_seq;
    uint8_t            tx_speech_started;
    uint32_t           rx_roc;
    uint16_t           rx_max_seq;
    uint8_t            rx_seq_init;
    uint8_t            allocate_pkt[400];
    uint16_t           allocate_len;
    int16_t            pcm_ul[160];
    int16_t            pcm_dl[160];
    uint8_t            opus_buf[256];
    uint8_t            rtp_buf[512];
    uint8_t            dtls_rx[1536];
    uint8_t            dc_msg[1536];
    uint32_t           tx_pkts;
    uint32_t           rx_pkts;
    uint8_t            relay_alive;
    uint8_t            speaker_on;
    uint8_t            muted;
    uint8_t            active;
} wa_voip_state_t;

static wa_voip_state_t g_wa_voip;

static int wa_voip_udp_tx(void *ctx, const uint8_t *buf, uint32_t len) {
    wa_voip_state_t *v = (wa_voip_state_t *)ctx;
    int32_t r = v->api->sock_sendto_ipv4(v->udp, buf, (int32_t)len, v->ip_be, v->port);
    return r > 0 ? (int)r : -1;
}
static int wa_voip_udp_rx(void *ctx, uint8_t *buf, uint32_t cap) {
    wa_voip_state_t *v = (wa_voip_state_t *)ctx;
    uint32_t rip = 0; uint16_t rport = 0;
    int32_t r = v->api->sock_recvfrom_ipv4(v->udp, buf, (int32_t)cap, &rip, &rport);
    return r > 0 ? (int)r : -1;
}
static int wa_voip_sctp_tx(void *ctx, const uint8_t *buf, uint32_t len) {
    wa_voip_state_t *v = (wa_voip_state_t *)ctx;
    return wa_dtls12_send(&v->dtls, buf, len);
}

static uint32_t wa_voip_rand32(void) {
    static uint32_t s = 0x5A101042u;
    if (g_wa_voip.api && g_wa_voip.api->get_tick) s ^= g_wa_voip.api->get_tick() * 2654435761u;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

static void wa_voip_rand_bytes(uint8_t *dst, uint32_t n) {
    for (uint32_t i = 0; i < n; i += 4) {
        uint32_t r = wa_voip_rand32();
        for (uint32_t j = 0; j < 4 && i + j < n; j++) dst[i + j] = (uint8_t)(r >> (j * 8));
    }
}

static void wa_voip_draw_screen(const z1010_api_t *api, const char *name,
                                const char *status, uint32_t elapsed_sec,
                                uint8_t speaker, uint8_t muted,
                                uint32_t tx_pkts, uint32_t rx_pkts) {
    api->clear(0x0924u); /* deep WhatsApp dark green */
    api->rect(0, 0, 240, 32, 0x04A3u);
    api->draw_text(8, 8, "Chiamata WhatsApp", 0xFFFFu, 1);
    api->rect(14, 48, 212, 128, 0x11A6u);
    api->draw_text(22, 62, name && name[0] ? name : "Contatto", 0xFFFFu, 1);
    api->draw_text(22, 92, status, 0x9FF3u, 1);
    if (elapsed_sec > 0 || rx_pkts > 0) {
        char tm[16];
        uint32_t mm = elapsed_sec / 60u, ss = elapsed_sec % 60u;
        tm[0] = (char)('0' + (mm / 10u) % 10u); tm[1] = (char)('0' + (mm % 10u));
        tm[2] = ':';
        tm[3] = (char)('0' + (ss / 10u) % 10u); tm[4] = (char)('0' + (ss % 10u));
        tm[5] = 0;
        api->draw_text(22, 122, tm, 0xFFFFu, 2);
    }
    char dbg[32];
    int p = 0;
    dbg[p++] = 'T'; dbg[p++] = 'X'; dbg[p++] = ':';
    uint32_t v = tx_pkts; char tmp[12]; int tp = 0;
    do { tmp[tp++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    while (tp--) dbg[p++] = tmp[tp];
    dbg[p++] = ' '; dbg[p++] = 'R'; dbg[p++] = 'X'; dbg[p++] = ':';
    v = rx_pkts; tp = 0;
    do { tmp[tp++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    while (tp--) dbg[p++] = tmp[tp];
    dbg[p] = 0;
    api->draw_text(22, 156, dbg, 0xAD55u, 1);

    api->draw_text(16, 194, speaker ? "OK: Vivavoce [ON]" : "OK: Vivavoce [OFF]",
                   speaker ? 0xFFE0u : 0xDEFBu, 1);
    api->draw_text(16, 218, muted ? "*: Microfono [MUTO]" : "*: Microfono [ATTIVO]",
                   muted ? 0xF800u : 0xDEFBu, 1);
    api->rect(0, 294, 240, 26, 0x04A3u);
    api->draw_text(8, 300, muted ? "Attiva" : "Muto", 0xFFFFu, 1);
    api->draw_text(168, 300, "Chiudi", 0xFFFFu, 1);
    api->present();
}

/* Handle one DataChannel payload received from WhatsApp relay */
static void wa_voip_handle_dc(wa_voip_state_t *v, const uint8_t *buf, uint32_t len) {
    if (len < 2) return;
    if ((buf[0] & 0xC0u) == 0u) {
        /* STUN packet */
        if (len < 20) return;
        uint16_t mt = (uint16_t)(((uint16_t)(buf[0] & 0x3Fu) << 8) | buf[1]);
        if (mt == 0x0001u) {
            /* Relay ICE Binding Request -> reply immediately with Binding Success */
            uint8_t resp[20];
            wa_voip_build_stun20(resp, 0x0101u, buf + 8);
            (void)wa_sctp_send_dc(&v->sctp, resp, 20);
        } else if (mt == 0x0103u || mt == 0x0802u || mt == 0x0101u) {
            v->relay_alive = 1;
        }
        return;
    }
    /* RTCP: PT 192..223 -> ignore */
    if (buf[1] >= 192u && buf[1] <= 223u) return;
    /* RTP v2 */
    if ((buf[0] >> 6) != 2u || len < 26) return;
    uint8_t pt = buf[1] & 0x7Fu;
    if (pt != 120u && pt != 121u) return;
    uint32_t cc = buf[0] & 0x0Fu;
    uint32_t hlen = 12u + cc * 4u;
    if (buf[0] & 0x10u) {
        if (hlen + 4u > len) return;
        uint32_t ewords = ((uint32_t)buf[hlen + 2] << 8) | buf[hlen + 3];
        hlen += 4u + ewords * 4u;
    }
    if (hlen + 10u > len) return;
    uint16_t seq = (uint16_t)(((uint16_t)buf[2] << 8) | buf[3]);
    uint32_t ssrc = ((uint32_t)buf[8] << 24) | ((uint32_t)buf[9] << 16) |
                    ((uint32_t)buf[10] << 8) | buf[11];

    /* Track ROC */
    uint32_t roc = v->rx_roc;
    if (!v->rx_seq_init) {
        v->rx_max_seq = seq;
        v->rx_seq_init = 1;
    } else {
        int32_t diff = (int32_t)seq - (int32_t)v->rx_max_seq;
        if (diff < -32768) { roc++; v->rx_roc = roc; v->rx_max_seq = seq; }
        else if (diff > 0 && diff < 32768) { v->rx_max_seq = seq; }
        else if (diff > 32768 && roc > 0) { roc--; }
    }

    /* Verify WARP MI tag (10 bytes, or 4 bytes short tag for DTX) across candidate peer keys */
    int matched = -1;
    uint32_t tag_len = 10u;
    int start_k = v->rx_key_locked >= 0 ? v->rx_key_locked : 0;
    int end_k   = v->rx_key_locked >= 0 ? v->rx_key_locked + 1 : v->rx_key_cnt;
    for (int ttry = 0; ttry < 2 && matched < 0; ttry++) {
        uint32_t tl = ttry == 0 ? 10u : 4u;
        if (hlen + tl >= len) continue;
        uint32_t auth_len = len - tl;
        for (int k = start_k; k < end_k; k++) {
            uint8_t tag[10];
            wa_warp_mi_tag(v->rx_keys[k].auth_key, buf, auth_len, roc, tag, tl);
            int ok = 1;
            for (uint32_t i = 0; i < tl; i++) if (tag[i] != buf[auth_len + i]) { ok = 0; break; }
            if (ok) { matched = k; tag_len = tl; v->rx_key_locked = k; break; }
        }
    }
    if (matched < 0) return;

    uint32_t plen = len - hlen - tag_len;
    if (plen == 0 || plen > sizeof(v->opus_buf)) return;
    wa_memcpy(v->opus_buf, buf + hlen, plen);
    wa_srtp_crypt_e2e(&v->rx_keys[matched], ssrc, roc, seq, v->opus_buf, v->opus_buf, plen);

    v->rx_pkts++;
    /* Skip 1-byte DTX comfort noise frames */
    if (plen <= 2) return;
    int decoded = v->api->opus_8k_decode(v->opus_buf, (int)plen, v->pcm_dl, 160);
    if (decoded > 0) {
        if (decoded < 160) wa_memset(v->pcm_dl + decoded, 0, (uint32_t)(160 - decoded) * 2u);
        (void)v->api->volte_write_pcm(v->pcm_dl);
    }
}

/* Run a live 1:1 WhatsApp VoIP call (inbound after Answer, or outbound after Offer).
 * Returns 0 on normal hangup, <0 on setup failure. */
static int wa_voip_call_run(wa_ctx_t *wa_c, const z1010_api_t *api,
                            const char *call_id, const char *peer_jid,
                            const char *creator_jid, const char *peer_name,
                            const uint8_t call_key[32], int is_inbound) {
    if (!api || api->abi_version < 15u || !api->volte_start || !api->opus_8k_begin ||
        !api->sock_open_udp || !api->sock_sendto_ipv4 || !api->sock_recvfrom_ipv4) {
        api->popup_message("WhatsApp Voce", "Serve firmware v271+", "Aggiorna il firmware", 1);
        return -1;
    }
    wa_memset(&g_wa_voip, 0, sizeof(g_wa_voip));
    g_wa_voip.api = api;
    g_wa_voip.udp = -1;
    g_wa_voip.rx_key_locked = -1;
    g_wa_voip.tx_seq = 1;

    const char *sig_to = wa_c->call_relay.offer_from[0] ? wa_c->call_relay.offer_from : peer_jid;
    uint32_t t0 = api->get_tick();
    int accepted_sent = 0, peer_accepted = is_inbound ? 1 : 0;

    /* 1. Signaling handshake: wait for <relay> (and <mute_v2> if inbound, or <accept> if outbound). */
    wa_voip_draw_screen(api, peer_name, is_inbound ? "Connessione..." : "Chiamata in corso...", 0, 0, 0, 0, 0);
    uint32_t wait_ms = is_inbound ? 4000u : 35000u;
    if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 120);

    while ((uint32_t)(api->get_tick() - t0) < wait_ms) {
        uint32_t k = api->poll_key();
        if (k == KEY_SOFTR || k == KEY_END) {
            (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
            if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
            return 0;
        }
        wa_event_t ev;
        if (wa_poll_frame(wa_c, &ev) == 0) {
            if (ev.type == WA_EV_CALL_END && (!ev.msg_id[0] || wa_streq(ev.msg_id, call_id))) {
                if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
                api->popup_message("Chiamata WhatsApp", "Chiamata terminata", "", 0);
                return 0;
            }
            if (ev.type == WA_EV_CALL_PREACCEPT && !is_inbound) {
                wa_voip_draw_screen(api, peer_name, "Squilla...", 0, 0, 0, 0, 0);
            }
            if (ev.type == WA_EV_CALL_ACCEPT && !is_inbound) {
                peer_accepted = 1;
                wa_voip_draw_screen(api, peer_name, "Risposto! Connessione...", 0, 0, 0, 0, 0);
            }
            if (ev.type == WA_EV_CALL_RELAY && is_inbound && wa_c->call_relay.rl_cnt > 0) {
                for (uint8_t ri = 0; ri < wa_c->call_relay.rl_cnt; ri++) {
                    (void)wa_send_call_relaylatency(wa_c, call_id, sig_to, creator_jid,
                                                    wa_c->call_relay.rl[ri].latency_ms,
                                                    wa_c->call_relay.rl[ri].relay_name,
                                                    wa_c->call_relay.rl[ri].addr_bytes,
                                                    wa_c->call_relay.rl[ri].addr_len);
                }
                wa_c->call_relay.rl_cnt = 0;
            }
            if (ev.type == WA_EV_CALL_MUTE && is_inbound && !accepted_sent) {
                (void)wa_send_call_accept(wa_c, call_id, sig_to, creator_jid);
                accepted_sent = 1;
            }
        }
        if (is_inbound && !accepted_sent && (uint32_t)(api->get_tick() - t0) > 1200u) {
            (void)wa_send_call_accept(wa_c, call_id, sig_to, creator_jid);
            accepted_sent = 1;
        }
        if (wa_c->call_relay.valid && wa_c->call_relay.ep_cnt > 0 &&
            wa_c->call_relay.key_len > 0 && peer_accepted && (!is_inbound || accepted_sent)) {
            break;
        }
    }

    if (!wa_c->call_relay.valid || wa_c->call_relay.ep_cnt == 0 || wa_c->call_relay.key_len == 0) {
        (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
        if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
        return -2;
    }

    /* 2. Select relay endpoint (inbound prefers is_fna==1; outbound prefers !is_fna && auth_token_id!=0). */
    int epi = -1;
    if (is_inbound) {
        for (int i = 0; i < (int)wa_c->call_relay.ep_cnt; i++)
            if (wa_c->call_relay.ep[i].is_fna) { epi = i; break; }
    }
    if (epi < 0) {
        for (int i = 0; i < (int)wa_c->call_relay.ep_cnt; i++)
            if (!wa_c->call_relay.ep[i].is_fna && wa_c->call_relay.ep[i].auth_token_id) { epi = i; break; }
    }
    if (epi < 0) epi = 0;

    g_wa_voip.ip_be = wa_c->call_relay.ep[epi].ip_be;
    g_wa_voip.port  = wa_c->call_relay.ep[epi].port;
    uint8_t tid_idx = wa_c->call_relay.ep[epi].token_id;
    if (tid_idx >= 8u || wa_c->call_relay.token_len[tid_idx] == 0) tid_idx = 0;

    /* 3. Open UDP + DTLS 1.2 handshake */
    wa_voip_draw_screen(api, peer_name, "Handshake DTLS...", 0, 0, 0, 0, 0);
    g_wa_voip.udp = api->sock_open_udp();
    if (g_wa_voip.udp < 0) {
        (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
        if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
        return -3;
    }
    if (api->sock_io_timeout) api->sock_io_timeout(g_wa_voip.udp, 600);
    g_wa_voip.dtls.tx_cb  = wa_voip_udp_tx;
    g_wa_voip.dtls.rx_cb  = wa_voip_udp_rx;
    g_wa_voip.dtls.io_ctx = &g_wa_voip;
    g_wa_voip.dtls.rand32 = wa_voip_rand32;
    if (wa_dtls12_handshake(&g_wa_voip.dtls) != 0) {
        api->sock_close(g_wa_voip.udp);
        (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
        if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
        return -4;
    }

    /* 4. SCTP DataChannel association over DTLS */
    wa_voip_draw_screen(api, peer_name, "Apertura canale...", 0, 0, 0, 0, 0);
    wa_sctp_init(&g_wa_voip.sctp, wa_voip_sctp_tx, &g_wa_voip, wa_voip_rand32() | 1u);
    (void)wa_sctp_send_init(&g_wa_voip.sctp);
    uint32_t st0 = api->get_tick();
    while (g_wa_voip.sctp.state != 3u && (uint32_t)(api->get_tick() - st0) < 4000u) {
        int n = wa_dtls12_recv(&g_wa_voip.dtls, g_wa_voip.dtls_rx, sizeof(g_wa_voip.dtls_rx));
        if (n > 0) {
            (void)wa_sctp_input(&g_wa_voip.sctp, g_wa_voip.dtls_rx, (uint32_t)n,
                                g_wa_voip.dc_msg, sizeof(g_wa_voip.dc_msg));
        }
    }
    if (g_wa_voip.sctp.state != 3u) {
        api->sock_close(g_wa_voip.udp);
        (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
        if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
        return -5;
    }

    /* 5. Derive SSRCs & E2E SRTP keys */
    char self_pid[56];
    wa_voip_fmt_pid(wa_c->sess.jid, self_pid, sizeof(self_pid));
    static const uint32_t slots[9] = {0, 1, 4, 2, 3, 5, 7, 8, 6};
    uint32_t ssrcs[9];
    for (int i = 0; i < 9; i++) ssrcs[i] = wa_voip_derive_ssrc(call_id, self_pid, slots[i]);
    g_wa_voip.tx_ssrc = ssrcs[0];

    wa_srtp_derive_e2e(call_key, self_pid, &g_wa_voip.tx_keys);
    const char *peer_eff = wa_c->call_relay.peer_jid[0] ? wa_c->call_relay.peer_jid : peer_jid;
    char pvars[3][56];
    g_wa_voip.rx_key_cnt = wa_voip_peer_variants(peer_eff, pvars);
    for (int i = 0; i < g_wa_voip.rx_key_cnt; i++) {
        wa_srtp_derive_e2e(call_key, pvars[i], &g_wa_voip.rx_keys[i]);
    }

    /* 6. Send STUN Allocate (0x0003) + Consent Ping (0x0801) BEFORE any RTP */
    uint8_t alloc_tid[12], ping_tid[12], ping20[20];
    wa_voip_rand_bytes(alloc_tid, 12);
    g_wa_voip.allocate_len = (uint16_t)wa_voip_build_allocate(
        g_wa_voip.allocate_pkt, alloc_tid,
        wa_c->call_relay.token_buf[tid_idx], wa_c->call_relay.token_len[tid_idx],
        g_wa_voip.ip_be, g_wa_voip.port, ssrcs,
        wa_c->call_relay.key_buf, wa_c->call_relay.key_len);
    (void)wa_sctp_send_dc(&g_wa_voip.sctp, g_wa_voip.allocate_pkt, g_wa_voip.allocate_len);
    wa_voip_rand_bytes(ping_tid, 12);
    wa_voip_build_stun20(ping20, 0x0801u, ping_tid);
    (void)wa_sctp_send_dc(&g_wa_voip.sctp, ping20, 20);

    /* 7. Start Opus 8 kHz + Hardware VoLTE full-duplex audio */
    int opus_ok  = (api->opus_8k_begin() == 0);
    int volte_ok = (api->volte_start() == 0);
    if (api->sock_io_timeout) api->sock_io_timeout(g_wa_voip.udp, 6);
    if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 2);

    uint32_t call_start = api->get_tick();
    uint32_t next_tx = call_start;
    uint32_t next_ka = call_start + 1000u;
    uint32_t next_ui = call_start;
    uint32_t next_sig = call_start + 250u;
    g_wa_voip.active = 1;

    while (g_wa_voip.active) {
        uint32_t now = api->get_tick();

        /* TX: 20 ms Opus 8 kHz -> WARP RTP -> E2E SRTP -> WARP MI -> SCTP/DTLS */
        if ((int32_t)(now - next_tx) >= 0) {
            next_tx += 20u;
            if ((int32_t)(now - next_tx) > 100) next_tx = now + 20u;
            int got_mic = (!g_wa_voip.muted && volte_ok) ? api->volte_read_pcm(g_wa_voip.pcm_ul) : 0;
            if (got_mic <= 0) wa_memset(g_wa_voip.pcm_ul, 0, sizeof(g_wa_voip.pcm_ul));
            if (opus_ok) {
                int olen = api->opus_8k_encode(g_wa_voip.pcm_ul, 160, g_wa_voip.opus_buf, sizeof(g_wa_voip.opus_buf));
                if (olen > 0 && olen + 26 <= (int)sizeof(g_wa_voip.rtp_buf)) {
                    uint8_t *rp = g_wa_voip.rtp_buf;
                    uint8_t marker = !g_wa_voip.tx_speech_started ? 0x80u : 0x00u;
                    g_wa_voip.tx_speech_started = 1;
                    uint16_t seq = g_wa_voip.tx_seq++;
                    if (seq == 0 && g_wa_voip.tx_pkts > 0) g_wa_voip.tx_roc++;
                    uint32_t ts = g_wa_voip.tx_ts;
                    g_wa_voip.tx_ts += 160u;
                    rp[0] = 0x90u; /* V=2, X=1 */
                    rp[1] = (uint8_t)(120u | marker);
                    rp[2] = (uint8_t)(seq >> 8); rp[3] = (uint8_t)seq;
                    rp[4] = (uint8_t)(ts >> 24); rp[5] = (uint8_t)(ts >> 16);
                    rp[6] = (uint8_t)(ts >> 8);  rp[7] = (uint8_t)ts;
                    rp[8] = (uint8_t)(g_wa_voip.tx_ssrc >> 24);
                    rp[9] = (uint8_t)(g_wa_voip.tx_ssrc >> 16);
                    rp[10] = (uint8_t)(g_wa_voip.tx_ssrc >> 8);
                    rp[11] = (uint8_t)g_wa_voip.tx_ssrc;
                    rp[12] = 0xDEu; rp[13] = 0xBEu; rp[14] = 0x00u; rp[15] = 0x00u;
                    wa_memcpy(rp + 16, g_wa_voip.opus_buf, (uint32_t)olen);
                    wa_srtp_crypt_e2e(&g_wa_voip.tx_keys, g_wa_voip.tx_ssrc, g_wa_voip.tx_roc,
                                      seq, rp + 16, rp + 16, (uint32_t)olen);
                    wa_warp_mi_tag(g_wa_voip.tx_keys.auth_key, rp, 16u + (uint32_t)olen,
                                   g_wa_voip.tx_roc, rp + 16 + olen, 10u);
                    (void)wa_sctp_send_dc(&g_wa_voip.sctp, rp, 16u + (uint32_t)olen + 10u);
                    g_wa_voip.tx_pkts++;
                }
            }
        }

        /* RX: drain UDP -> DTLS -> SCTP -> STUN/RTP -> Opus decode -> VoLTE speaker */
        for (int burst = 0; burst < 4; burst++) {
            int n = wa_dtls12_recv(&g_wa_voip.dtls, g_wa_voip.dtls_rx, sizeof(g_wa_voip.dtls_rx));
            if (n <= 0) break;
            int dcl = wa_sctp_input(&g_wa_voip.sctp, g_wa_voip.dtls_rx, (uint32_t)n,
                                    g_wa_voip.dc_msg, sizeof(g_wa_voip.dc_msg));
            if (dcl > 0) {
                wa_voip_handle_dc(&g_wa_voip, g_wa_voip.dc_msg, (uint32_t)dcl);
            }
        }

        /* 1 Hz keepalive: re-send Allocate + Consent Ping */
        if ((int32_t)(now - next_ka) >= 0) {
            next_ka = now + 1000u;
            (void)wa_sctp_send_dc(&g_wa_voip.sctp, g_wa_voip.allocate_pkt, g_wa_voip.allocate_len);
            wa_voip_rand_bytes(ping_tid, 12);
            wa_voip_build_stun20(ping20, 0x0801u, ping_tid);
            (void)wa_sctp_send_dc(&g_wa_voip.sctp, ping20, 20);
        }

        /* Poll WhatsApp signaling for remote hangup */
        if ((int32_t)(now - next_sig) >= 0) {
            next_sig = now + 250u;
            wa_event_t ev;
            if (wa_poll_frame(wa_c, &ev) == 0 && ev.type == WA_EV_CALL_END &&
                (!ev.msg_id[0] || wa_streq(ev.msg_id, call_id))) {
                g_wa_voip.active = 0;
                break;
            }
        }

        /* Keys */
        uint32_t k = api->poll_key();
        if (k == KEY_SOFTR || k == KEY_END) {
            (void)wa_send_call_terminate(wa_c, call_id, sig_to, creator_jid);
            g_wa_voip.active = 0;
            break;
        } else if (k == KEY_OK) {
            g_wa_voip.speaker_on ^= 1u;
            if (api->audio_route_speaker) api->audio_route_speaker(g_wa_voip.speaker_on);
            next_ui = now;
        } else if (k == KEY_SOFTL || k == KEY_STAR) {
            g_wa_voip.muted ^= 1u;
            next_ui = now;
        }

        /* UI refresh every 250 ms */
        if ((int32_t)(now - next_ui) >= 0) {
            next_ui = now + 250u;
            const char *st = g_wa_voip.rx_pkts > 0 ? "In chiamata (Opus 8k)"
                           : (g_wa_voip.relay_alive ? "Relay connesso..." : "Attesa audio...");
            wa_voip_draw_screen(api, peer_name, st, (now - call_start) / 1000u,
                                g_wa_voip.speaker_on, g_wa_voip.muted,
                                g_wa_voip.tx_pkts, g_wa_voip.rx_pkts);
        }
    }

    if (volte_ok) api->volte_stop();
    if (g_wa_voip.speaker_on && api->audio_route_speaker) api->audio_route_speaker(0);
    if (g_wa_voip.udp >= 0) api->sock_close(g_wa_voip.udp);
    if (api->sock_io_timeout) api->sock_io_timeout(wa_c->sock, 6000);
    return 0;
}

#endif /* WA_VOIP_CALL_H */
