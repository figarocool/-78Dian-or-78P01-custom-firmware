#ifndef WA_HISTORY_H
#define WA_HISTORY_H

#include "wa_noise.h"

/* WAProto HistorySync metadata. The caller supplies authenticated,
 * decompressed bytes received from the linked device. */
typedef void (*wa_history_chat_fn)(void *ctx, const char *jid, const char *name, const char *phone, int name_only, const uint8_t *identity);

static int wa_history_varint(const uint8_t *buf, uint32_t len,
                             uint32_t *pos, uint64_t *value) {
    *value = 0;
    for (unsigned shift = 0; shift <= 63 && *pos < len; shift += 7) {
        uint8_t byte = buf[(*pos)++];
        if (shift == 63 && byte > 1) return -1;
        *value |= (uint64_t)(byte & 127u) << shift;
        if (!(byte & 128u)) return 0;
    }
    return -1;
}

static int wa_history_field(const uint8_t *buf, uint32_t len, uint32_t *pos,
                            uint32_t *field, const uint8_t **data, uint32_t *size) {
    uint64_t tag, n;
    *data = 0;
    *size = 0;
    if (wa_history_varint(buf, len, pos, &tag) < 0 || tag < 8 || tag > 0xffffffffu)
        return -1;
    *field = (uint32_t)(tag >> 3);
    switch (tag & 7u) {
    case 0: return wa_history_varint(buf, len, pos, &n);
    case 1: n = 8; break;
    case 2:
        if (wa_history_varint(buf, len, pos, &n) < 0) return -1;
        break;
    case 5: n = 4; break;
    default: return -1;
    }
    if (n > len - *pos) return -1;
    if ((tag & 7u) == 2u) {
        *data = buf + *pos;
        *size = (uint32_t)n;
    }
    *pos += (uint32_t)n;
    return 0;
}

/* Extract Message.protocolMessage.historySyncNotification.
 * Returned bytes borrow the lifetime of the decrypted message. */
static int wa_history_find_notification(const uint8_t *message, uint32_t len,
                                        const uint8_t **notification, uint32_t *size) {
    static const uint32_t path[] = {12, 6};
    for (unsigned level = 0; level < sizeof(path) / sizeof(path[0]); level++) {
        uint32_t pos = 0;
        int found = 0;
        while (pos < len) {
            uint32_t field, n;
            const uint8_t *data;
            if (wa_history_field(message, len, &pos, &field, &data, &n) < 0)
                return -1;
            if (field == path[level] && data && n) {
                message = data;
                len = n;
                found = 1;
                break;
            }
        }
        if (!found) return 0;
    }
    *notification = message;
    *size = len;
    return 1;
}

static int wa_history_decode_chats(const uint8_t *buf, uint32_t len,
                                   wa_history_chat_fn emit, void *ctx, int name_only) {
    uint32_t pos = 0;
    while (pos < len) {
        uint32_t field, size;
        const uint8_t *data;
        if (wa_history_field(buf, len, &pos, &field, &data, &size) < 0) return -1;
        if (field != (name_only ? 7u : 2u) || !data) continue;
        char jid[44] = {0}, name[24] = {0}, phone[44] = {0};
        const uint8_t *identity = 0;
        uint32_t inner = 0;
        while (inner < size) {
            uint32_t key, n;
            const uint8_t *value;
            if (wa_history_field(data, size, &inner, &key, &value, &n) < 0) return -1;
            if (!value) continue;
            if (key == 1 && n < sizeof(jid)) {
                wa_memcpy(jid, value, n);
                jid[n] = 0;
            } else if (!name_only && key == 23) {
                identity = n == 32 ? value : n == 33 && value[0] == 5 ? value + 1 : 0;
            } else if (!name_only && key == 39 && n < sizeof(phone)) {
                wa_memcpy(phone, value, n);
                phone[n] = 0;
            } else if ((name_only && key == 2) ||
                       (!name_only && (key == 38 || (key == 13 && !name[0])))) {
                if (n >= sizeof(name)) n = sizeof(name) - 1;
                wa_memcpy(name, value, n);
                name[n] = 0;
            }
        }
        if (jid[0] && (!name_only || name[0])) emit(ctx, jid, name, phone, name_only, identity);
    }
    return 0;
}

/* Find a bounded length-delimited field inside an authenticated message. */
static const uint8_t *wa_history_bytes(const uint8_t *buf, uint32_t len,
                                      uint32_t wanted, uint32_t *size) {
    uint32_t pos = 0;
    *size = 0;
    while (pos < len) {
        uint32_t field, n;
        const uint8_t *data;
        if (wa_history_field(buf, len, &pos, &field, &data, &n) < 0) break;
        if (field == wanted && data) {
            *size = n;
            return data;
        }
    }
    return 0;
}

static uint64_t wa_history_number(const uint8_t *buf, uint32_t len, uint32_t wanted) {
    uint32_t pos = 0;
    while (pos < len) {
        uint32_t start = pos, field, n;
        const uint8_t *data;
        if (wa_history_field(buf, len, &pos, &field, &data, &n) < 0) break;
        if (field == wanted) {
            uint64_t tag, value;
            if (wa_history_varint(buf, pos, &start, &tag) == 0 && !(tag & 7u) &&
                wa_history_varint(buf, pos, &start, &value) == 0) return value;
            break;
        }
    }
    return 0;
}

typedef struct {
    uint64_t timestamp_seconds;
    char id[64];
    uint8_t from_me;
} wa_history_anchor_t;

static void wa_history_consider_anchor(const uint8_t *info, uint32_t size,
                                       wa_history_anchor_t *anchor) {
    uint32_t key_size, id_size;
    const uint8_t *key = wa_history_bytes(info, size, 1, &key_size);
    if (!key) return;
    uint64_t stamp = wa_history_number(info, size, 3);
    if (!stamp || (anchor->timestamp_seconds && stamp >= anchor->timestamp_seconds)) return;
    const uint8_t *id = wa_history_bytes(key, key_size, 3, &id_size);
    if (!id || !id_size || id_size >= sizeof(anchor->id)) return;
    wa_memcpy(anchor->id, id, id_size);
    anchor->id[id_size] = 0;
    anchor->timestamp_seconds = stamp;
    anchor->from_me = wa_history_number(key, key_size, 2) != 0;
}

/* Serialize the peer operation. It must be sent through an authenticated
 * outbound Signal session to the primary device. */
static uint32_t wa_history_build_request(uint8_t out[256], const char *jid,
                                         const wa_history_anchor_t *anchor,
                                         unsigned count) {
    if (!jid[0] || wa_strlen(jid) > 43 || !anchor->id[0] ||
        wa_strlen(anchor->id) > 63 || !anchor->timestamp_seconds ||
        anchor->timestamp_seconds > 0x7fffffffffffffffULL / 1000u ||
        !count || count > 100) return 0;
    uint8_t payload[160], operation[184], protocol[224];
    wa_pb_t request = {payload, 0, sizeof(payload)};
    wa_pb_str(&request, 1, jid);
    wa_pb_str(&request, 2, anchor->id);
    wa_pb_u32(&request, 3, anchor->from_me != 0);
    wa_pb_u32(&request, 4, count);
    /* WhatsApp's field is named oldestMsgTimestampMs, but the protocol
     * expects Unix seconds here (as its linked-device implementation does).
     * Sending milliseconds can make the primary device ignore the cursor. */
    wa_pb_u64(&request, 5, anchor->timestamp_seconds);
    wa_pb_t op = {operation, 0, sizeof(operation)};
    wa_pb_u32(&op, 1, 3);
    wa_pb_bytes(&op, 4, payload, request.pos);
    wa_pb_t body = {protocol, 0, sizeof(protocol)};
    wa_pb_u32(&body, 2, 16);
    wa_pb_bytes(&body, 16, operation, op.pos);
    wa_pb_t message = {out, 0, 256};
    wa_pb_bytes(&message, 12, protocol, body.pos);
    return message.pos;
}

/* Streaming metadata reader. Skip message bodies without buffering the
 * whole conversation. Finish is checked before publishing the index. */
typedef struct {
    uint32_t left, skip, field;
    uint64_t value;
    unsigned shift, phase, record, sync_type;
    char jid[44], name[24], phone[44];
    uint8_t identity[33], identity_size;
    char *text;
    unsigned text_position;
    wa_history_chat_fn emit;
    void (*emit_anchor)(void *, const char *, const wa_history_anchor_t *);
    void (*emit_message)(void *, const char *, const uint8_t *, uint32_t);
    wa_history_anchor_t anchor;
    uint8_t item[16384]; /* one history message (was 4 KB: longer ones were skipped) */
    void (*emit_status)(const uint8_t *, uint32_t);
    unsigned capturing_item;
    void *context;
} wa_history_stream_t;

static int wa_history_stream_byte(wa_history_stream_t *s, uint8_t byte) {
    int in_record = s->record != 0;
    if (in_record) {
        if (!s->left) return -1;
        s->left--;
    }
    if (s->skip) {
        if (s->text) s->text[s->text_position++] = (char)byte;
        if (!--s->skip) {
            if (s->capturing_item == 2) {
                s->emit_status(s->item, s->text_position);
                s->capturing_item = 0;
            } else if (s->capturing_item) {
                uint32_t info_size;
                const uint8_t *info = wa_history_bytes(s->item, s->text_position, 1, &info_size);
                if (info) {
                    wa_history_consider_anchor(info, info_size, &s->anchor);
                    if (s->emit_message && s->jid[0])
                        s->emit_message(s->context, s->jid, info, info_size);
                }
                s->capturing_item = 0;
            }
            s->text = 0;
            s->phase = 0;
        }
    } else {
        if (s->shift == 63 && byte > 1) return -1;
        s->value |= (uint64_t)(byte & 127u) << s->shift;
        if (byte & 128u) {
            s->shift += 7;
            goto finish;
        }
        uint64_t value = s->value;
        s->value = 0;
        s->shift = 0;
        if (!s->phase) {
            if (value < 8 || value > 0xffffffffu) return -1;
            s->field = (uint32_t)(value >> 3);
            switch (value & 7u) {
            case 0: s->phase = 1; break;
            case 1: s->skip = 8; break;
            case 2: s->phase = 2; break;
            case 5: s->skip = 4; break;
            default: return -1;
            }
        } else if (s->phase == 1) {
            if (!in_record && s->field == 1) s->sync_type = value <= 255 ? (unsigned)value : 255;
            s->phase = 0;
        } else {
            if (value > 16u * 1024u * 1024u || (in_record && value > s->left))
                return -1;
            s->phase = 0;
            if (!in_record && value && (s->field == 2 || s->field == 7)) {
                s->record = s->field;
                s->left = (uint32_t)value;
                wa_memset(s->jid, 0, sizeof(s->jid));
                wa_memset(s->name, 0, sizeof(s->name));
                wa_memset(s->phone, 0, sizeof(s->phone));
                s->identity_size = 0;
                wa_memset(&s->anchor, 0, sizeof(s->anchor));
            } else {
                s->skip = (uint32_t)value;
                if (!in_record && s->emit_status && s->field == 3 && value && value <= sizeof(s->item)) {
                    s->capturing_item = 2; s->text = (char *)s->item; s->text_position = 0;
                }
                if (in_record && value) {
                    if (s->field == 1 && value < sizeof(s->jid)) {
                        wa_memset(s->jid, 0, sizeof(s->jid));
                        s->text = s->jid;
                    } else if (s->record == 2 && s->field == 23 && (value == 32 || value == 33)) {
                        s->identity_size = (uint8_t)value;
                        s->text = (char *)s->identity;
                    } else if (s->emit_anchor && s->record == 2 && s->field == 2 &&
                               value <= sizeof(s->item)) {
                        s->capturing_item = 1;
                        s->text = (char *)s->item;
                    } else if (s->record == 2 && s->field == 39 && value < sizeof(s->phone)) {
                        wa_memset(s->phone, 0, sizeof(s->phone));
                        s->text = s->phone;
                    } else if (((s->record == 7 && s->field == 2) ||
                                (s->record == 2 && (s->field == 38 ||
                                 (s->field == 13 && !s->name[0])))) &&
                               value < sizeof(s->name)) {
                        wa_memset(s->name, 0, sizeof(s->name));
                        s->text = s->name;
                    }
                    s->text_position = 0;
                }
            }
        }
    }
finish:
    if (in_record && !s->left) {
        if (s->phase || s->skip || s->shift) return -1;
        if (s->jid[0] && (s->record == 2 || s->name[0])) {
            const uint8_t *identity = s->identity_size == 32 ? s->identity :
                s->identity_size == 33 && s->identity[0] == 5 ? s->identity + 1 : 0;
            s->emit(s->context, s->jid, s->name, s->phone, s->record == 7, identity);
            if (s->emit_anchor && s->record == 2 && s->anchor.timestamp_seconds)
                s->emit_anchor(s->context, s->jid, &s->anchor);
        }
        s->record = 0;
    }
    return 0;
}

#endif
