#ifndef WA_SIGNAL_H
#define WA_SIGNAL_H

#include "wa_history.h"

static void wa_signal_zero(uint8_t *bytes, uint32_t len) {
    volatile uint8_t *p = bytes;
    while (len--) *p++ = 0;
}

/* The longest supported HKDF context label is 21 bytes. */
static void wa_signal_kdf(const uint8_t salt[32], const uint8_t *input,
                          uint32_t size, const char *label,
                          uint8_t *output, uint32_t count) {
    uint8_t prk[32], block[32], next[54];
    uint32_t label_len = wa_strlen(label);
    uint32_t prefix = 0;
    uint8_t index = 1;
    wa_hmac_sha256(salt, 32, input, size, prk);
    while (count) {
        wa_memcpy(next + prefix, label, label_len);
        next[prefix + label_len] = index++;
        wa_hmac_sha256(prk, 32, next, prefix + label_len + 1, block);
        uint32_t n = count < 32 ? count : 32;
        wa_memcpy(output, block, n);
        output += n;
        count -= n;
        wa_memcpy(next, block, 32);
        prefix = 32;
    }
    wa_signal_zero(prk, sizeof(prk));
    wa_signal_zero(block, sizeof(block));
    wa_signal_zero(next, sizeof(next));
}

static int wa_signal_receive_chain(const uint8_t root[32],
                                   const uint8_t local_ratchet[32],
                                   const uint8_t remote_ratchet[32],
                                   uint8_t derived[64]) {
    uint8_t dh[32], nonzero = 0;
    wa_x25519(dh, local_ratchet, remote_ratchet);
    for (unsigned i = 0; i < sizeof(dh); i++) nonzero |= dh[i];
    if (nonzero) wa_signal_kdf(root, dh, sizeof(dh), "WhisperRatchet", derived, 64);
    wa_signal_zero(dh, sizeof(dh));
    return nonzero ? 0 : -1;
}

/* Output layout: AES key, MAC key, IV. Advance the saved chain only
 * after authenticating the message and committing the resulting state. */
static void wa_signal_message_keys(const uint8_t chain[32], uint8_t keys[80],
                                   uint8_t next_chain[32]) {
    uint8_t seed[32], salt[32] = {0};
    const uint8_t msg_label = 1, chain_label = 2;
    wa_hmac_sha256(chain, 32, &msg_label, 1, seed);
    wa_signal_kdf(salt, seed, sizeof(seed), "WhisperMessageKeys", keys, 80);
    wa_hmac_sha256(chain, 32, &chain_label, 1, next_chain);
    wa_signal_zero(seed, sizeof(seed));
}

/* Signal v3 authenticates the serialized identities and the original
 * versioned protobuf bytes, excluding the trailing eight-byte MAC. */
static void wa_signal_compute_mac(const uint8_t mac_key[32],
                                   const uint8_t sender_identity[32],
                                   const uint8_t receiver_identity[32],
                                   const uint8_t *frame, uint32_t size,
                                   uint8_t tag[8]) {
    uint8_t pad[64], digest[32];
    const uint8_t curve_type = 5;
    wa_sha256_t hash;
    for (unsigned i = 0; i < sizeof(pad); i++)
        pad[i] = (i < 32 ? mac_key[i] : 0) ^ 0x36u;
    wa_sha256_init(&hash);
    wa_sha256_upd(&hash, pad, sizeof(pad));
    wa_sha256_upd(&hash, &curve_type, 1);
    wa_sha256_upd(&hash, sender_identity, 32);
    wa_sha256_upd(&hash, &curve_type, 1);
    wa_sha256_upd(&hash, receiver_identity, 32);
    wa_sha256_upd(&hash, frame, size);
    wa_sha256_fin(&hash, digest);

    for (unsigned i = 0; i < sizeof(pad); i++) pad[i] ^= 0x36u ^ 0x5cu;
    wa_sha256_init(&hash);
    wa_sha256_upd(&hash, pad, sizeof(pad));
    wa_sha256_upd(&hash, digest, sizeof(digest));
    wa_sha256_fin(&hash, digest);
    wa_memcpy(tag, digest, 8);
    wa_signal_zero(pad, sizeof(pad));
    wa_signal_zero(digest, sizeof(digest));
    wa_signal_zero((uint8_t *)&hash, sizeof(hash));
}

static int wa_signal_verify_mac(const uint8_t mac_key[32],
                                const uint8_t sender_identity[32],
                                const uint8_t receiver_identity[32],
                                const uint8_t *frame, uint32_t size) {
    if (size <= 9 || (frame[0] >> 4) != 3) return -1;
    uint8_t tag[8], mismatch = 0;
    wa_signal_compute_mac(mac_key, sender_identity, receiver_identity, frame, size - 8, tag);
    for (unsigned i = 0; i < sizeof(tag); i++) mismatch |= tag[i] ^ frame[size - 8 + i];
    return mismatch ? -1 : 0;
}

/* Seal one short peer request with an already established outbound chain.
 * The caller persists next_chain before attempting transmission. */
static int wa_signal_seal_request(const uint8_t chain[32],
                                  const uint8_t sender[32], const uint8_t receiver[32],
                                  const uint8_t ratchet_pub[32], uint32_t counter,
                                  uint32_t previous_counter,
                                  const uint8_t *message, uint32_t size,
                                  uint8_t out[384], uint8_t next_chain[32]) {
    if (size > 256 || counter == 0xffffffffu) return -1;
    uint8_t keys[80], rk[240], prev[16], cipher[288], ratchet[33];
    wa_signal_message_keys(chain, keys, next_chain);
    wa_aes256_init(rk, keys);
    wa_memcpy(prev, keys + 64, sizeof(prev));
    /* WA plaintext padding precedes the CBC PKCS#7 padding. */
    uint32_t framed = size + 1, padded = (framed | 15u) + 1u;
    for (uint32_t off = 0; off < padded; off += 16) {
        uint8_t block[16];
        for (unsigned i = 0; i < sizeof(block); i++) {
            uint32_t pos = off + i;
            uint8_t byte = pos < size ? message[pos] : pos == size ? 1 : padded - framed;
            block[i] = byte ^ prev[i];
        }
        wa_aes256_enc_blk(rk, block, cipher + off);
        wa_memcpy(prev, cipher + off, sizeof(prev));
        wa_signal_zero(block, sizeof(block));
    }
    ratchet[0] = 5;
    wa_memcpy(ratchet + 1, ratchet_pub, 32);
    out[0] = 0x33;
    wa_pb_t proto = {out, 1, 376};
    wa_pb_bytes(&proto, 1, ratchet, sizeof(ratchet));
    wa_pb_u32(&proto, 2, counter);
    wa_pb_u32(&proto, 3, previous_counter);
    wa_pb_bytes(&proto, 4, cipher, padded);
    wa_signal_compute_mac(keys + 32, sender, receiver, out, proto.pos, out + proto.pos);
    wa_signal_zero(keys, sizeof(keys));
    wa_signal_zero(rk, sizeof(rk));
    return (int)proto.pos + 8;
}

static int wa_signal_seal_media(const uint8_t chain[32],
                                const uint8_t sender[32], const uint8_t receiver[32],
                                const uint8_t ratchet_pub[32], uint32_t counter,
                                uint32_t previous_counter,
                                const uint8_t *message, uint32_t size,
                                uint8_t out[768], uint8_t next_chain[32]) {
    if (size > 640 || counter == 0xffffffffu) return -1;
    uint8_t keys[80], rk[240], prev[16], ratchet[33];
    static uint8_t cipher[672];
    wa_signal_message_keys(chain, keys, next_chain);
    wa_aes256_init(rk, keys);
    wa_memcpy(prev, keys + 64, sizeof(prev));
    uint32_t framed = size + 1, padded = (framed | 15u) + 1u;
    for (uint32_t off = 0; off < padded; off += 16) {
        uint8_t block[16];
        for (unsigned i = 0; i < sizeof(block); i++) {
            uint32_t pos = off + i;
            uint8_t byte = pos < size ? message[pos] : pos == size ? 1 : padded - framed;
            block[i] = byte ^ prev[i];
        }
        wa_aes256_enc_blk(rk, block, cipher + off);
        wa_memcpy(prev, cipher + off, sizeof(prev));
        wa_signal_zero(block, sizeof(block));
    }
    ratchet[0] = 5;
    wa_memcpy(ratchet + 1, ratchet_pub, 32);
    out[0] = 0x33;
    wa_pb_t proto = {out, 1, 760};
    wa_pb_bytes(&proto, 1, ratchet, sizeof(ratchet));
    wa_pb_u32(&proto, 2, counter);
    wa_pb_u32(&proto, 3, previous_counter);
    wa_pb_bytes(&proto, 4, cipher, padded);
    wa_signal_compute_mac(keys + 32, sender, receiver, out, proto.pos, out + proto.pos);
    wa_signal_zero(keys, sizeof(keys));
    wa_signal_zero(rk, sizeof(rk));
    wa_signal_zero(cipher, sizeof(cipher));
    return (int)proto.pos + 8;
}

static void wa_signal_aes_decrypt_block(const uint8_t rk[240], const uint8_t inv[256],
                                        const uint8_t block[16], uint8_t state[16]) {
    for (unsigned i = 0; i < 16; i++) state[i] = block[i] ^ rk[224 + i];
    for (int round = 13; round >= 0; round--) {
        uint8_t shifted[16];
        for (unsigned col = 0; col < 4; col++)
            for (unsigned row = 0; row < 4; row++)
                shifted[4 * col + row] = inv[state[4 * ((col + 4 - row) & 3) + row]]
                                         ^ rk[16 * round + 4 * col + row];
        wa_memcpy(state, shifted, 16);
        if (!round) break;
        for (unsigned col = 0; col < 16; col += 4) {
            uint8_t *a = state + col;
            uint8_t even = wa_xtime(wa_xtime(a[0] ^ a[2]));
            uint8_t odd = wa_xtime(wa_xtime(a[1] ^ a[3]));
            a[0] ^= even; a[1] ^= odd; a[2] ^= even; a[3] ^= odd;
            uint8_t first = a[0], sum = a[0] ^ a[1] ^ a[2] ^ a[3];
            for (unsigned row = 0; row < 3; row++)
                a[row] ^= sum ^ wa_xtime(a[row] ^ a[row + 1]);
            a[3] ^= sum ^ wa_xtime(a[3] ^ first);
        }
    }
}

/* Call only after verifying the MAC over the ciphertext. Supports
 * in-place decryption. Returns the plaintext length without padding. */
static int wa_signal_decrypt_cbc(const uint8_t key[32], const uint8_t iv[16],
                                 const uint8_t *cipher, uint32_t size,
                                 uint8_t *plain, uint32_t cap) {
    if (!size || (size & 15u) || size > cap || size > 0x7fffffffu) return -1;
    uint8_t rk[240], inv[256], prev[16], block[16], state[16];
    wa_aes256_init(rk, key);
    for (unsigned i = 0; i < 256; i++) inv[wa_sbox[i]] = (uint8_t)i;
    wa_memcpy(prev, iv, sizeof(prev));
    for (uint32_t off = 0; off < size; off += 16) {
        wa_memcpy(block, cipher + off, 16);
        wa_signal_aes_decrypt_block(rk, inv, block, state);
        for (unsigned i = 0; i < 16; i++) plain[off + i] = state[i] ^ prev[i];
        wa_memcpy(prev, block, 16);
    }
    wa_signal_zero(rk, sizeof(rk));
    wa_signal_zero(state, sizeof(state));
    uint8_t pad = plain[size - 1];
    uint8_t invalid = pad == 0 || pad > 16;
    for (unsigned i = 1; i <= 16; i++)
        if (i <= pad) invalid |= plain[size - i] ^ pad;
    if (invalid) {
        wa_signal_zero(plain, size);
        return -1;
    }
    return (int)(size - pad);
}

/* Responder side of Signal v3 key agreement. Outputs are provisional until
 * the first ratchet message is authenticated against both identity keys. */
static int wa_signal_responder_keys(const wa_session_t *local,
                                    const uint8_t remote_identity[32],
                                    const uint8_t remote_base[32],
                                    uint32_t signed_prekey_id,
                                    uint32_t one_time_id,
                                    uint8_t root[32], uint8_t chain[32]) {
    const uint32_t count = sizeof(local->prekey_private) / sizeof(local->prekey_private[0]);
    if (signed_prekey_id != 1 || one_time_id > count ||
        (one_time_id && !local->prekeys_ready)) return -1;

    uint8_t material[160], salt[32] = {0}, prk[32];
    wa_memset(material, 0xff, 32);
    wa_x25519(material + 32, local->skey_priv, remote_identity);
    wa_x25519(material + 64, local->ident_priv, remote_base);
    wa_x25519(material + 96, local->skey_priv, remote_base);
    if (one_time_id)
        wa_x25519(material + 128, local->prekey_private[one_time_id - 1], remote_base);

    uint32_t len = one_time_id ? 160 : 128;
    for (uint32_t off = 32; off < len; off += 32) {
        uint8_t nonzero = 0;
        for (unsigned i = 0; i < 32; i++) nonzero |= material[off + i];
        if (!nonzero) {
            wa_signal_zero(material, sizeof(material));
            return -1;
        }
    }
    wa_hmac_sha256(salt, sizeof(salt), material, len, prk);
    wa_signal_zero(material, sizeof(material));
    wa_hmac_sha256(prk, sizeof(prk), (const uint8_t *)"WhisperText\x01", 12, root);
    /* Reuse a separate input buffer for HKDF's second expansion block. */
    uint8_t next[44];
    wa_memcpy(next, root, 32);
    wa_memcpy(next + 32, "WhisperText\x02", 12);
    wa_hmac_sha256(prk, sizeof(prk), next, sizeof(next), chain);
    wa_signal_zero(prk, sizeof(prk));
    wa_signal_zero(next, sizeof(next));
    return 0;
}

/* Open the initial Signal v3 message carried by a PreKeySignalMessage.
 * A caller must bind sender_identity to the expected device before use.
 * The first receive chain is provisional until the MAC passes. */
static int wa_signal_equal(const uint8_t *, const uint8_t *, unsigned);

typedef struct {
    uint8_t ready, sender[32], ratchet[32], chain[32];
    uint32_t next_counter;
    uint8_t root[32];
    uint8_t has_root;
} wa_signal_receiver_t;

typedef struct {
    uint8_t root[32], private_key[32], public_key[32], chain[32];
    uint32_t counter;
} wa_signal_sender_t;

/* Initialize the outgoing ratchet using an independently generated private
 * key. The caller must persist this state alongside the receiving chain. */
static int wa_signal_start_sender(const wa_signal_receiver_t *receive,
                                  const uint8_t new_private[32],
                                  wa_signal_sender_t *send) {
    uint8_t derived[64];
    if (!receive->ready || !receive->has_root ||
        wa_signal_receive_chain(receive->root, new_private, receive->ratchet, derived) < 0)
        return -1;
    wa_memcpy(send->root, derived, 32);
    wa_memcpy(send->chain, derived + 32, 32);
    wa_memcpy(send->private_key, new_private, 32);
    wa_x25519_pub(send->public_key, new_private);
    send->counter = 0;
    wa_signal_zero(derived, sizeof(derived));
    return 0;
}

typedef struct {
    const uint8_t *ratchet, *cipher;
    uint32_t cipher_size, counter;
} wa_signal_frame_t;

static int wa_signal_parse_frame(const uint8_t *frame, uint32_t size,
                                 wa_signal_frame_t *parsed) {
    if (size <= 9 || (frame[0] >> 4) != 3) return -1;
    const uint8_t *ratchet = 0, *cipher = 0;
    uint32_t ratchet_size = 0, cipher_size = 0, counter = 0;
    uint32_t pos = 1, body_end = size - 8;
    while (pos < body_end) {
        uint32_t start = pos, field, n;
        const uint8_t *data;
        if (wa_history_field(frame, body_end, &pos, &field, &data, &n) < 0)
            return -1;
        if (field == 1 && data) {
            ratchet = data;
            ratchet_size = n;
        } else if (field == 4 && data) {
            cipher = data;
            cipher_size = n;
        } else if (field == 2) {
            uint64_t tag, value;
            if (wa_history_varint(frame, pos, &start, &tag) < 0 || (tag & 7u) ||
                wa_history_varint(frame, pos, &start, &value) < 0 || value >= 0xffffffffu)
                return -1;
            counter = (uint32_t)value;
        }
    }
    if (ratchet_size != 33 || ratchet[0] != 5 || !cipher)
        return -1;

    parsed->ratchet = ratchet + 1;
    parsed->cipher = cipher;
    parsed->cipher_size = cipher_size;
    parsed->counter = counter;
    return 0;
}

/* Prepare a transmission without advancing the caller's saved state.
 * Commit proposed to durable storage before putting the frame on the wire. */
static int wa_signal_prepare_peer_request(const wa_session_t *local,
                                          const wa_signal_receiver_t *receive,
                                          const wa_signal_sender_t *current,
                                          const char *jid,
                                          const wa_history_anchor_t *anchor,
                                          unsigned count,
                                          wa_signal_sender_t *proposed,
                                          uint8_t frame[384]) {
    if (!local->paired || !receive->ready || !receive->has_root ||
        !wa_signal_equal(receive->sender, local->account_sig_key, 32)) return -1;
    uint8_t message[256], next_chain[32];
    uint32_t size = wa_history_build_request(message, jid, anchor, count);
    if (!size) return -1;
    int length = wa_signal_seal_request(current->chain, local->ident_pub,
                                        receive->sender, current->public_key,
                                        current->counter, 0, message, size, frame, next_chain);
    if (length > 0) {
        *proposed = *current;
        wa_memcpy(proposed->chain, next_chain, sizeof(next_chain));
        proposed->counter++;
    }
    wa_signal_zero(next_chain, sizeof(next_chain));
    wa_signal_zero(message, sizeof(message));
    return length;
}

static int wa_signal_open_chain(const wa_session_t *local, wa_signal_receiver_t *state,
                                 const wa_signal_frame_t *parsed,
                                 const uint8_t *frame, uint32_t size,
                                 uint8_t *plain, uint32_t capacity) {
    if (!state->ready || parsed->cipher_size > capacity ||
        parsed->counter < state->next_counter ||
        parsed->counter - state->next_counter > 2000 ||
        !wa_signal_equal(state->ratchet, parsed->ratchet, 32)) return -1;
    uint8_t chain[32], next[32], keys[80];
    const uint8_t advance = 2;
    wa_memcpy(chain, state->chain, 32);
    for (uint32_t step = state->next_counter; step < parsed->counter; step++) {
        wa_hmac_sha256(chain, 32, &advance, 1, next);
        wa_memcpy(chain, next, 32);
    }
    wa_signal_message_keys(chain, keys, next);
    int result = -1;
    if (wa_signal_verify_mac(keys + 32, state->sender, local->ident_pub, frame, size) == 0)
        result = wa_signal_decrypt_cbc(keys, keys + 64, parsed->cipher,
                                       parsed->cipher_size, plain, capacity);
    if (result >= 0) {
        wa_memcpy(state->chain, next, 32);
        state->next_counter = parsed->counter + 1;
    }
    wa_signal_zero(chain, sizeof(chain));
    wa_signal_zero(next, sizeof(next));
    wa_signal_zero(keys, sizeof(keys));
    return result;
}

static int wa_signal_open_initial(const wa_session_t *local,
                                  const uint8_t sender_identity[32],
                                  const uint8_t sender_base[32],
                                  uint32_t signed_id, uint32_t prekey_id,
                                  const uint8_t *frame, uint32_t size,
                                  uint8_t *plain, uint32_t capacity,
                                  wa_signal_receiver_t *saved) {
    wa_signal_frame_t parsed;
    if (wa_signal_parse_frame(frame, size, &parsed) < 0) return -1;
    if (saved && saved->ready && wa_signal_equal(saved->sender, sender_identity, 32) &&
        wa_signal_equal(saved->ratchet, parsed.ratchet, 32))
        return wa_signal_open_chain(local, saved, &parsed, frame, size, plain, capacity);
    wa_signal_receiver_t state = {0};
    uint8_t root[32], initial_chain[32], derived[64];
    int result = -1;
    if (wa_signal_responder_keys(local, sender_identity, sender_base,
                                 signed_id, prekey_id, root, initial_chain) == 0 &&
        wa_signal_receive_chain(root, local->skey_priv, parsed.ratchet, derived) == 0) {
        state.ready = 1;
        wa_memcpy(state.sender, sender_identity, 32);
        wa_memcpy(state.ratchet, parsed.ratchet, 32);
        wa_memcpy(state.chain, derived + 32, 32);
        wa_memcpy(state.root, derived, 32);
        state.has_root = 1;
        result = wa_signal_open_chain(local, &state, &parsed, frame, size, plain, capacity);
        if (result >= 0 && saved) *saved = state;
    }
    wa_signal_zero((uint8_t *)&state, sizeof(state));
    wa_signal_zero(root, sizeof(root));
    wa_signal_zero(initial_chain, sizeof(initial_chain));
    wa_signal_zero(derived, sizeof(derived));
    return result;
}

/* The expected identity comes from the authenticated device record, never
 * from the same envelope being decrypted. */
static int wa_signal_open_prekey(const wa_session_t *local,
                                 const uint8_t expected_identity[32],
                                 const uint8_t *envelope, uint32_t size,
                                 uint8_t *plain, uint32_t capacity, wa_signal_receiver_t *saved) {
    if (size <= 1 || (envelope[0] >> 4) != 3) return -1;

    const uint8_t *identity = 0, *base = 0, *message = 0;
    uint32_t identity_size = 0, base_size = 0, message_size = 0;
    uint32_t prekey_id = 0, signed_id = 0, pos = 1;
    while (pos < size) {
        uint32_t start = pos, field, n;
        const uint8_t *data;
        if (wa_history_field(envelope, size, &pos, &field, &data, &n) < 0)
            return -1;
        switch (field) {
        case 1:
        case 6: {
            uint64_t tag, value;
            if (wa_history_varint(envelope, pos, &start, &tag) < 0 || (tag & 7u) ||
                wa_history_varint(envelope, pos, &start, &value) < 0 || value > 0xffffffu)
                return -1;
            if (field == 1) prekey_id = (uint32_t)value;
            else signed_id = (uint32_t)value;
            break;
        }
        case 2: base = data; base_size = n; break;
        case 3: identity = data; identity_size = n; break;
        case 4: message = data; message_size = n; break;
        default: break;
        }
    }
    if (!identity || identity_size != 33 || identity[0] != 5 ||
        !base || base_size != 33 || base[0] != 5 || !message) return -1;
    if (expected_identity) {
        uint8_t mismatch = 0;
        for (unsigned j = 0; j < 32; j++)
            mismatch |= identity[j + 1] ^ expected_identity[j];
        if (mismatch) return -1;
    }
    return wa_signal_open_initial(local, identity + 1, base + 1,
                                  signed_id, prekey_id, message, message_size,
                                  plain, capacity, saved);
}

/* Extract the 32-byte sender identity key from a PreKeySignalMessage (field 3). */
static int wa_signal_prekey_identity(const uint8_t *envelope, uint32_t size, uint8_t out_id[32]) {
    if (!envelope || size <= 1 || (envelope[0] >> 4) != 3) return -1;
    uint32_t pos = 1;
    while (pos < size) {
        uint32_t field, n; const uint8_t *data;
        if (wa_history_field(envelope, size, &pos, &field, &data, &n) < 0) return -1;
        if (field == 3 && data && n == 33 && data[0] == 5) {
            wa_memcpy(out_id, data + 1, 32);
            return 0;
        }
    }
    return -1;
}

static int wa_signal_equal(const uint8_t *a, const uint8_t *b, unsigned n) {
    uint8_t difference = 0;
    for (unsigned i = 0; i < n; i++) difference |= a[i] ^ b[i];
    return difference == 0;
}

static void wa_signal_ed_multiply(wa_edpt_t *out, const wa_edpt_t *point,
                                  const uint8_t scalar[32]) {
    wa_edpt_t acc;
    wa_fe_0(acc.X); wa_fe_1(acc.Y); wa_fe_1(acc.Z); wa_fe_0(acc.T);
    for (int bit = 255; bit >= 0; bit--) {
        wa_ed_add(&acc, &acc, &acc);
        if ((scalar[bit >> 3] >> (bit & 7)) & 1u) wa_ed_add(&acc, &acc, point);
    }
    *out = acc;
}

/* Convert a Montgomery public key to an Edwards point and verify XEdDSA.
 * sign_bit is the Edwards X parity required by the signature encoding. */
static int wa_signal_verify_signature(const uint8_t public_key[32],
                                      const uint8_t signature[64],
                                      const uint8_t *message, uint32_t len,
                                      unsigned sign_bit) {
    static const uint8_t sqrt_m1[32] = {
        0xb0,0xa0,0x0e,0x4a,0x27,0x1b,0xee,0xc4,0x78,0xe4,0x2f,0xad,0x06,0x18,0x43,0x2f,
        0xa7,0xd7,0xfb,0x3d,0x99,0x00,0x4d,0x2b,0x0b,0xdf,0xc1,0x4f,0x80,0x24,0x83,0x2b
    };
    uint8_t scalar[32], normalized[64] = {0}, packed[32], target[32], digest[64];
    wa_memcpy(normalized, signature + 32, 32);
    if (sign_bit > 1) return -1;
    wa_sc_reduce(scalar, normalized);
    if (!wa_signal_equal(scalar, normalized, 32)) return -1;

    wa_gf u, one, a, b, d, x2, check;
    wa_edpt_t point, work, rhs;
    wa_unpack25519(u, public_key);
    wa_pack25519(packed, u);
    if (!wa_signal_equal(packed, public_key, 32)) return -1;
    wa_fe_1(one);
    wa_Z(a, u, one); wa_A(b, u, one);
    wa_inv25519(b, b); wa_M(point.Y, a, b);
    wa_S(a, point.Y);
    wa_unpack25519(d, wa_ed_d2_bytes);
    wa_A(b, a, a); wa_Z(check, b, one); wa_Z(check, check, one);
    wa_M(b, d, a);
    wa_A(b, b, one); wa_A(b, b, one);
    wa_inv25519(b, b); wa_M(x2, check, b);

    wa_fe_1(point.X);
    for (int bit = 251; bit >= 0; bit--) {
        wa_S(point.X, point.X);
        if (bit) wa_M(point.X, point.X, x2);
    }
    wa_S(check, point.X);
    wa_pack25519(packed, check); wa_pack25519(target, x2);
    if (!wa_signal_equal(packed, target, 32)) {
        wa_unpack25519(a, sqrt_m1);
        wa_M(point.X, point.X, a);
        wa_S(check, point.X); wa_pack25519(packed, check);
        if (!wa_signal_equal(packed, target, 32)) return -1;
    }
    wa_pack25519(packed, point.X);
    if ((packed[0] & 1u) != sign_bit) {
        wa_fe_0(a); wa_Z(point.X, a, point.X);
    }
    wa_fe_1(point.Z); wa_M(point.T, point.X, point.Y);
    wa_ed_pack(target, &point);
    static const uint8_t identity[32] = {1};
    if (wa_signal_equal(target, identity, 32)) return -1;
    wa_signal_ed_multiply(&work, &point, wa_ed_L);
    wa_ed_pack(packed, &work);
    if (!wa_signal_equal(packed, identity, 32)) return -1;

    wa_sha512_t hash;
    wa_sha512_init(&hash);
    wa_sha512_upd(&hash, signature, 32);
    wa_sha512_upd(&hash, target, 32);
    wa_sha512_upd(&hash, message, len);
    wa_sha512_fin(&hash, digest);
    wa_sc_reduce(packed, digest);
    wa_signal_ed_multiply(&work, &point, packed);
    wa_ed_scalarmult_base(&rhs, scalar);
    wa_fe_0(a); wa_Z(work.X, a, work.X); wa_Z(work.T, a, work.T);
    wa_ed_add(&rhs, &rhs, &work);
    wa_ed_pack(packed, &rhs);
    return wa_signal_equal(packed, signature, 32) ? 0 : -1;
}

/* Signal's wire signature stores the Edwards parity in the high bit of S. */
static int wa_signal_verify_wire_signature(const uint8_t public_key[32],
                                           const uint8_t signature[64],
                                           const uint8_t *message, uint32_t len) {
    uint8_t canonical[64];
    wa_memcpy(canonical, signature, sizeof(canonical));
    unsigned parity = canonical[63] >> 7;
    canonical[63] &= 0x7fu;
    return wa_signal_verify_signature(public_key, canonical, message, len, parity);
}

/* Validate an E2EE companion certificate against the account key from the
 * QR pairing. The device key is the candidate from the PreKey envelope. */
static int wa_signal_verify_companion(const wa_session_t *local,
                                      const uint8_t device_key[32],
                                      const uint8_t *certificate, uint32_t len) {
    const uint8_t *details = 0, *account_key = 0, *account_sig = 0, *device_sig = 0;
    uint32_t details_len = 0, key_len = 0, account_len = 0, device_len = 0;
    uint32_t pos = 0;
    while (pos < len) {
        uint32_t field, size;
        const uint8_t *data;
        if (wa_history_field(certificate, len, &pos, &field, &data, &size) < 0) return -1;
        switch (field) {
        case 1: details = data; details_len = size; break;
        case 2: account_key = data; key_len = size; break;
        case 3: account_sig = data; account_len = size; break;
        case 4: device_sig = data; device_len = size; break;
        default: break;
        }
    }
    uint8_t signed_bytes[256];
    if (!local->paired || !details_len || details_len > sizeof(signed_bytes) - 66 ||
        account_len != 64 || device_len != 64 ||
        (account_key && (key_len != 32 ||
                         !wa_signal_equal(account_key, local->account_sig_key, 32))))
        return -1;

    signed_bytes[0] = 6;
    signed_bytes[1] = 0;
    wa_memcpy(signed_bytes + 2, details, details_len);
    wa_memcpy(signed_bytes + 2 + details_len, device_key, 32);
    if (wa_signal_verify_wire_signature(local->account_sig_key, account_sig,
                                        signed_bytes, details_len + 34) < 0)
        return -1;

    signed_bytes[1] = 1;
    wa_memcpy(signed_bytes + 34 + details_len, local->account_sig_key, 32);
    return wa_signal_verify_wire_signature(device_key, device_sig,
                                           signed_bytes, details_len + 66);
}

static int wa_signal_open_companion_event(const wa_session_t *local,
                                          const wa_event_t *event,
                                          uint8_t *plain, uint32_t capacity, wa_signal_receiver_t *saved) {
    if (local->paired && saved && saved->ready && event->signal_size && !event->prekey_size) {
        wa_signal_frame_t parsed;
        if (wa_signal_parse_frame(event->signal_payload, event->signal_size, &parsed) < 0)
            return -1;
        return wa_signal_open_chain(local, saved, &parsed, event->signal_payload,
                                    event->signal_size, plain, capacity);
    }
    if (!local->paired || !event->prekey_payload || event->prekey_size <= 1) return -1;
    /* The primary identity is pinned by the authenticated QR pairing.
     * open_prekey requires an exact key match and verifies the inner MAC. */
    uint8_t pinned = 0;
    for (unsigned i = 0; i < 32; i++) pinned |= local->account_sig_key[i];
    if (!event->device_identity_size) {
        if (!pinned) return -1;
        return wa_signal_open_prekey(local, local->account_sig_key,
                                     event->prekey_payload, event->prekey_size,
                                     plain, capacity, saved);
    }
    if (!event->device_identity) return -1;
    const uint8_t *envelope = event->prekey_payload;
    uint32_t pos = 1;
    while (pos < event->prekey_size) {
        uint32_t field, size;
        const uint8_t *data;
        if (wa_history_field(envelope, event->prekey_size, &pos,
                             &field, &data, &size) < 0) return -1;
        if (field != 3) continue;
        if (!data || size != 33 || data[0] != 5 ||
            wa_signal_verify_companion(local, data + 1, event->device_identity,
                                       event->device_identity_size) < 0) return -1;
        return wa_signal_open_prekey(local, data + 1, envelope,
                                     event->prekey_size, plain, capacity, saved);
    }
    return -1;
}

/* Authenticate a downloaded history object before decrypting it in place.
 * The notification supplies both SHA-256 digests and the media key. */
static int wa_open_attachment(uint8_t *object, uint32_t size, const char *label,
                                      const uint8_t media_key[32],
                                      const uint8_t encrypted_sha[32],
                                      const uint8_t plain_sha[32]) {
    if (size < 26 || ((size - 10u) & 15u)) return -1;
    uint8_t digest[32], keys[80], salt[32] = {0}, pad[64];
    wa_sha256_t hash;
    wa_sha256_init(&hash);
    wa_sha256_upd(&hash, object, size);
    wa_sha256_fin(&hash, digest);
    if (!wa_signal_equal(digest, encrypted_sha, 32)) return -1;

    uint32_t ciphertext_len = size - 10u;
    wa_signal_kdf(salt, media_key, 32, label, keys, sizeof(keys));
    const uint8_t *mac_key = keys + 48;
    for (unsigned i = 0; i < sizeof(pad); i++)
        pad[i] = (i < 32 ? mac_key[i] : 0) ^ 0x36u;
    wa_sha256_init(&hash);
    wa_sha256_upd(&hash, pad, sizeof(pad));
    wa_sha256_upd(&hash, keys, 16);
    wa_sha256_upd(&hash, object, ciphertext_len);
    wa_sha256_fin(&hash, digest);
    for (unsigned i = 0; i < sizeof(pad); i++) pad[i] ^= 0x36u ^ 0x5cu;
    wa_sha256_init(&hash);
    wa_sha256_upd(&hash, pad, sizeof(pad));
    wa_sha256_upd(&hash, digest, sizeof(digest));
    wa_sha256_fin(&hash, digest);

    int plain_len = -1;
    if (wa_signal_equal(digest, object + ciphertext_len, 10))
        plain_len = wa_signal_decrypt_cbc(keys + 16, keys, object, ciphertext_len,
                                           object, ciphertext_len);
    if (plain_len >= 0) {
        wa_sha256_init(&hash);
        wa_sha256_upd(&hash, object, (uint32_t)plain_len);
        wa_sha256_fin(&hash, digest);
        if (!wa_signal_equal(digest, plain_sha, 32)) {
            wa_signal_zero(object, (uint32_t)plain_len);
            plain_len = -1;
        }
    }
    wa_signal_zero(keys, sizeof(keys));
    wa_signal_zero(pad, sizeof(pad));
    wa_signal_zero((uint8_t *)&hash, sizeof(hash));
    return plain_len;
}

static int wa_history_open_attachment(uint8_t *object, uint32_t size,
                                      const uint8_t media_key[32],
                                      const uint8_t encrypted_sha[32],
                                      const uint8_t plain_sha[32]) {
    return wa_open_attachment(object, size, "WhatsApp History Keys",
                              media_key, encrypted_sha, plain_sha);
}

#endif
