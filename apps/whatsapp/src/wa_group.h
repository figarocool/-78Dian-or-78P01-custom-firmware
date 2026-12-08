#ifndef WA_GROUP_H
#define WA_GROUP_H
/* Signal group cipher (libsignal "sender keys"), as used by WhatsApp groups.
 *
 * SenderKeyDistributionMessage (inside Message field 2, sent one to one):
 *   version byte (0x33) + protobuf {1 id, 2 iteration, 3 chainKey[32], 4 signingKey[33]}
 * SenderKeyMessage (<enc type="skmsg">):
 *   version byte + protobuf {1 id, 2 iteration, 3 ciphertext} + XEdDSA signature[64]
 * Chain:   message seed = HMAC(chain, 0x01), next chain = HMAC(chain, 0x02)
 * Message: HKDF(seed, salt 0, "WhisperGroup", 48) -> iv[16] | AES-256-CBC key[32]
 * One record per (group, sending device). Pure functions: the caller loads
 * and saves the record, and commits it only when a decrypt succeeds. */
#include "wa_signal.h"

#define WA_SK_MAGIC    0x314B5357u /* "WSK1" */
#define WA_SK_STATES   3
#define WA_SK_SKIPPED  12
#define WA_SK_MAX_JUMP 2000u

typedef struct {
    uint32_t key_id, iteration;     /* iteration of `chain` */
    uint8_t  chain[32], signing[32];
    uint8_t  used, pad[3];
} wa_sk_state_t;

typedef struct {
    uint32_t key_id, iteration;
    uint8_t  seed[32];
} wa_sk_skipped_t;

typedef struct {
    uint32_t magic;
    char     group[48], sender[48];
    uint8_t  owner[32];             /* our identity: data from an old pairing is ignored */
    wa_sk_state_t   st[WA_SK_STATES];   /* st[0] = newest */
    wa_sk_skipped_t skip[WA_SK_SKIPPED];
    uint32_t skip_next;
} wa_sk_record_t;

static int wa_sk_varint_field(const uint8_t *b, uint32_t n, uint32_t want, uint32_t *out) {
    uint32_t pos = 0;
    while (pos < n) {
        uint32_t start = pos, field, size;
        const uint8_t *data;
        if (wa_history_field(b, n, &pos, &field, &data, &size) < 0) return -1;
        if (field == want) {
            uint64_t tag, v;
            if (wa_history_varint(b, pos, &start, &tag) < 0 || (tag & 7u)) return -1;
            if (wa_history_varint(b, pos, &start, &v) < 0 || v > 0xffffffffu) return -1;
            *out = (uint32_t)v;
            return 0;
        }
    }
    return -1;
}

static void wa_sk_record_init(wa_sk_record_t *r, const char *group, const char *sender,
                              const uint8_t owner[32]) {
    wa_memset(r, 0, sizeof(*r));
    r->magic = WA_SK_MAGIC;
    wa_strlcpy(r->group, group, sizeof(r->group));
    wa_strlcpy(r->sender, sender, sizeof(r->sender));
    wa_memcpy(r->owner, owner, 32);
}

static int wa_sk_record_valid(const wa_sk_record_t *r, const char *group, const char *sender,
                              const uint8_t owner[32]) {
    return r->magic == WA_SK_MAGIC && wa_streq(r->group, group) && wa_streq(r->sender, sender) &&
           wa_signal_equal(r->owner, owner, 32);
}

/* Returns 1 if the record changed, 0 if nothing to do, -1 on a bad message. */
static int wa_sk_process_distribution(wa_sk_record_t *r, const uint8_t *msg, uint32_t len) {
    if (len < 2 || (msg[0] >> 4) != 3u) return -1;
    const uint8_t *pb = msg + 1;
    uint32_t n = len - 1, id, iteration, chain_len = 0, sign_len = 0;
    const uint8_t *chain = wa_history_bytes(pb, n, 3, &chain_len);
    const uint8_t *sign = wa_history_bytes(pb, n, 4, &sign_len);
    if (wa_sk_varint_field(pb, n, 1, &id) < 0) return -1;
    if (wa_sk_varint_field(pb, n, 2, &iteration) < 0) iteration = 0;
    if (!chain || chain_len != 32 || !sign) return -1;
    if (sign_len == 33 && sign[0] == 5u) { sign++; sign_len = 32; }
    if (sign_len != 32) return -1;
    for (int i = 0; i < WA_SK_STATES; i++) {
        wa_sk_state_t *s = &r->st[i];
        if (s->used && s->key_id == id && wa_signal_equal(s->signing, sign, 32)) {
            /* Same chain: an older starting point lets us read older messages. */
            if (iteration >= s->iteration) return 0;
            s->iteration = iteration;
            wa_memcpy(s->chain, chain, 32);
            return 1;
        }
    }
    for (int i = WA_SK_STATES - 1; i > 0; i--) r->st[i] = r->st[i - 1];
    wa_memset(&r->st[0], 0, sizeof(r->st[0]));
    r->st[0].used = 1;
    r->st[0].key_id = id;
    r->st[0].iteration = iteration;
    wa_memcpy(r->st[0].chain, chain, 32);
    wa_memcpy(r->st[0].signing, sign, 32);
    return 1;
}

static void wa_sk_remember(wa_sk_record_t *r, uint32_t id, uint32_t iteration, const uint8_t seed[32]) {
    wa_sk_skipped_t *k = &r->skip[r->skip_next % WA_SK_SKIPPED];
    r->skip_next = (r->skip_next + 1u) % WA_SK_SKIPPED;
    k->key_id = id;
    k->iteration = iteration + 1u; /* 0 = empty slot */
    wa_memcpy(k->seed, seed, 32);
}

/* Decrypt a SenderKeyMessage. On success returns the plaintext length (PKCS7
 * removed) and updates *r (the caller then saves it); on failure *r is left
 * unchanged. -2 = no key for this message (needs a distribution message). */
static int wa_sk_decrypt(wa_sk_record_t *r, const uint8_t *msg, uint32_t len,
                         uint8_t *plain, uint32_t cap) {
    if (len < 1 + 64 + 4 || (msg[0] >> 4) != 3u) return -1;
    const uint8_t *pb = msg + 1, *sig = msg + len - 64;
    uint32_t n = len - 1 - 64, id, iteration, ct_len = 0;
    const uint8_t *ct = wa_history_bytes(pb, n, 3, &ct_len);
    if (wa_sk_varint_field(pb, n, 1, &id) < 0 || !ct || !ct_len) return -1;
    if (wa_sk_varint_field(pb, n, 2, &iteration) < 0) iteration = 0;
    int si = -1;
    for (int i = 0; i < WA_SK_STATES; i++)
        if (r->st[i].used && r->st[i].key_id == id) { si = i; break; }
    if (si < 0) return -2;
    if (wa_signal_verify_wire_signature(r->st[si].signing, sig, msg, len - 64) != 0) return -1;

    static wa_sk_record_t next;   /* not on the small task stack */
    next = *r;
    wa_sk_state_t *s = &next.st[si];
    uint8_t seed[32];
    const uint8_t one = 1, two = 2;
    int have = 0;
    if (iteration < s->iteration) {
        for (int i = 0; i < WA_SK_SKIPPED; i++) {
            wa_sk_skipped_t *k = &next.skip[i];
            if (k->iteration && k->key_id == id && k->iteration - 1u == iteration) {
                wa_memcpy(seed, k->seed, 32);
                wa_memset(k, 0, sizeof(*k));
                have = 1;
                break;
            }
        }
        if (!have) { wa_signal_zero((uint8_t *)&next, sizeof(next)); return -3; } /* old/duplicate */
    } else {
        if (iteration - s->iteration > WA_SK_MAX_JUMP) { wa_signal_zero((uint8_t *)&next, sizeof(next)); return -1; }
        uint8_t chain[32], tmp[32];
        wa_memcpy(chain, s->chain, 32);
        for (uint32_t it = s->iteration; it < iteration; it++) {
            /* keep the last few skipped keys for messages arriving out of order */
            if (iteration - it <= WA_SK_SKIPPED) {
                wa_hmac_sha256(chain, 32, &one, 1, tmp);
                wa_sk_remember(&next, id, it, tmp);
            }
            wa_hmac_sha256(chain, 32, &two, 1, tmp);
            wa_memcpy(chain, tmp, 32);
        }
        wa_hmac_sha256(chain, 32, &one, 1, seed);
        wa_hmac_sha256(chain, 32, &two, 1, tmp);
        wa_memcpy(s->chain, tmp, 32);
        s->iteration = iteration + 1u;
        wa_signal_zero(chain, sizeof(chain));
        wa_signal_zero(tmp, sizeof(tmp));
    }
    uint8_t salt[32] = {0}, keys[48];
    wa_signal_kdf(salt, seed, 32, "WhisperGroup", keys, 48);
    int out = (ct_len <= cap) ? wa_signal_decrypt_cbc(keys + 16, keys, ct, ct_len, plain, cap) : -1;
    wa_signal_zero(keys, sizeof(keys));
    wa_signal_zero(seed, sizeof(seed));
    if (out >= 0) *r = next;
    wa_signal_zero((uint8_t *)&next, sizeof(next));
    return out;
}

#endif
