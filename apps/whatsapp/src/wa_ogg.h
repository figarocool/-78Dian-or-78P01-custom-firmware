#ifndef WA_OGG_H
#define WA_OGG_H

#include "u32_zap.h"

/* Bounded Ogg demuxer for a single Opus logical stream. Packet data can
 * cross page boundaries. The caller owns the output buffer. */
typedef struct {
    const uint8_t *input;
    uint32_t size, page, payload, next_page, serial, sequence;
    uint8_t segment, segment_count, flags, opened;
} wa_ogg_t;

static uint32_t wa_ogg_le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t wa_ogg_crc(const uint8_t *p, uint32_t size) {
    uint32_t crc = 0;
    for (uint32_t i = 0; i < size; i++) {
        uint8_t byte = i >= 22 && i < 26 ? 0 : p[i];
        crc ^= (uint32_t)byte << 24;
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc << 1) ^ ((crc & 0x80000000u) ? 0x04c11db7u : 0);
    }
    return crc;
}

static int wa_ogg_page(wa_ogg_t *ogg, int continued) {
    uint32_t pos = ogg->next_page;
    /* End of data at a page boundary ends the stream: many phones (WhatsApp
     * Android voice notes) never set the end-of-stream flag on the last page. */
    if (pos == ogg->size) return !continued && ogg->opened ? 0 : -1;
    if ((ogg->flags & 4u) || pos > ogg->size || ogg->size - pos < 27) return -1;
    const uint8_t *p = ogg->input + pos;
    if (p[0] != 'O' || p[1] != 'g' || p[2] != 'g' || p[3] != 'S' ||
        p[4] || p[5] & ~7u || ((p[5] & 1u) != 0) != continued ||
        ((p[5] & 2u) != 0) == ogg->opened) return -1;
    uint32_t serial = wa_ogg_le32(p + 14), seq = wa_ogg_le32(p + 18);
    if (ogg->opened && (serial != ogg->serial || seq != ogg->sequence + 1u)) return -1;
    uint32_t header = 27u + p[26], size = header;
    if (header > ogg->size - pos) return -1;
    for (unsigned i = 0; i < p[26]; i++) size += p[27 + i];
    if (size > ogg->size - pos || wa_ogg_crc(p, size) != wa_ogg_le32(p + 22)) return -1;
    ogg->page = pos;
    ogg->payload = pos + header;
    ogg->next_page = pos + size;
    ogg->serial = serial;
    ogg->sequence = seq;
    ogg->segment = 0;
    ogg->segment_count = p[26];
    ogg->flags = p[5];
    ogg->opened = 1;
    return 1;
}

/* 1 = packet, 0 = end of logical stream, -1 = malformed or over capacity. */
static int wa_ogg_packet(wa_ogg_t *ogg, uint8_t *output, uint32_t cap, uint32_t *size) {
    *size = 0;
    int continued = 0;
    for (;;) {
        if (ogg->segment == ogg->segment_count) {
            int rc = wa_ogg_page(ogg, continued);
            if (rc <= 0) return rc;
            if (!ogg->segment_count) continue;
        }
        unsigned len = ogg->input[ogg->page + 27 + ogg->segment++];
        if (len > cap - *size) return -1;
        for (unsigned i = 0; i < len; i++)
            output[(*size)++] = ogg->input[ogg->payload++];
        if (len < 255) return 1;
        continued = 1;
    }
}

/* ---- Ogg writer for one Opus stream (voice notes we send, v405) ----
 * Packets are staged and written as pages of up to 50 packets. */
typedef struct {
    uint8_t *out;
    uint32_t cap, pos, serial, seq, nseg, stage_len;
    uint64_t granule;
    uint8_t seg[255];
    uint8_t stage[8192];
    int error;
} wa_oggw_t;

static void wa_oggw_flush(wa_oggw_t *w, uint8_t flags) {
    if (!w->nseg && !(flags & 4u)) return;
    uint32_t need = 27u + w->nseg + w->stage_len;
    if (w->pos + need > w->cap) { w->error = 1; w->nseg = w->stage_len = 0; return; }
    uint8_t *p = w->out + w->pos;
    p[0] = 'O'; p[1] = 'g'; p[2] = 'g'; p[3] = 'S'; p[4] = 0; p[5] = flags;
    for (unsigned i = 0; i < 8; i++) p[6 + i] = (uint8_t)(w->granule >> (8 * i));
    for (unsigned i = 0; i < 4; i++) {
        p[14 + i] = (uint8_t)(w->serial >> (8 * i));
        p[18 + i] = (uint8_t)(w->seq >> (8 * i));
        p[22 + i] = 0;
    }
    p[26] = (uint8_t)w->nseg;
    for (uint32_t i = 0; i < w->nseg; i++) p[27 + i] = w->seg[i];
    for (uint32_t i = 0; i < w->stage_len; i++) p[27 + w->nseg + i] = w->stage[i];
    uint32_t crc = wa_ogg_crc(p, need);
    for (unsigned i = 0; i < 4; i++) p[22 + i] = (uint8_t)(crc >> (8 * i));
    w->pos += need;
    w->seq++;
    w->nseg = w->stage_len = 0;
}

/* granule_after: 48 kHz position at the end of this packet. */
static void wa_oggw_packet(wa_oggw_t *w, const uint8_t *data, uint32_t len, uint64_t granule_after) {
    uint32_t segs = len / 255u + 1u;
    if (w->nseg + segs > 255u || w->stage_len + len > sizeof(w->stage) || w->nseg >= 50u)
        wa_oggw_flush(w, 0);
    if (segs > 255u || len > sizeof(w->stage)) { w->error = 1; return; }
    for (uint32_t i = 0; i < segs; i++) w->seg[w->nseg++] = (uint8_t)(i + 1u < segs ? 255u : len % 255u);
    for (uint32_t i = 0; i < len; i++) w->stage[w->stage_len++] = data[i];
    w->granule = granule_after;
}

/* OpusHead (own page, beginning of stream) + OpusTags (own page). */
static void wa_oggw_begin(wa_oggw_t *w, uint8_t *out, uint32_t cap, uint32_t serial,
                          uint16_t pre_skip, uint32_t rate) {
    w->out = out; w->cap = cap; w->pos = 0; w->serial = serial; w->seq = 0;
    w->nseg = w->stage_len = 0; w->granule = 0; w->error = 0;
    uint8_t head[19] = {'O','p','u','s','H','e','a','d', 1, 1,
                        (uint8_t)pre_skip, (uint8_t)(pre_skip >> 8),
                        (uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16), (uint8_t)(rate >> 24),
                        0, 0, 0};
    wa_oggw_packet(w, head, sizeof(head), 0);
    wa_oggw_flush(w, 2u);
    static const uint8_t tags[] = {'O','p','u','s','T','a','g','s', 5,0,0,0, 'Z','1','0','1','0', 0,0,0,0};
    wa_oggw_packet(w, tags, sizeof(tags), 0);
    wa_oggw_flush(w, 0);
}

static void wa_oggw_end(wa_oggw_t *w) { wa_oggw_flush(w, 4u); }

#endif
