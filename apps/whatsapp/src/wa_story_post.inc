/* 78P01: posting our own status update (story): a photo or a text.
 *
 * A status is a "group" message to status@broadcast:
 *   - our sender key (WA_MYSK.DAT) encrypts the message once (<enc type="skmsg">);
 *   - every device of every contact gets the sender key distribution message,
 *     encrypted one to one (<participants><to jid=device><enc pkmsg|msg>).
 * Device lists come from a usync query. A device we never talked to gets a
 * new Signal session from its prekey bundle (X3DH, initiator side); until it
 * answers, our messages to it are PreKeySignalMessages. Those sessions are
 * kept in 'Y' files; a contact's primary device with a usable chat session
 * ('S' file) uses that one. When such a device later writes to us,
 * wa_story_try_open() decrypts it and hands the session to the chat. */

#define WA_MYSK_MAGIC 0x4B53594Du   /* "MYSK" */
#define WA_YS_MAGIC   0x31535957u   /* "WYS1" */
#define WA_POST_USERS 120
#define WA_POST_DEVS  240

typedef struct {
    uint32_t magic, key_id, iteration;
    uint8_t  owner[32], chain[32], sign_priv[32], sign_pub[32];
} wa_mysk_t;

typedef struct {
    uint32_t magic;
    char     jid[48];
    wa_contact_signal_t s;
    uint8_t  pending, pad[3];
    uint32_t prekey_id, signed_id;
    uint8_t  base_pub[32];
} wa_ysess_t;

static uint8_t g_iq_buf[65536];
static uint8_t g_post_buf[131072 + 32];

/* ---- small WABinary tree walker for the IQ answers ---- */
typedef struct {
    char tag[20];
    int  nattr;
    char k[6][16], v[6][64];
    const uint8_t *data;
    uint32_t dlen;
    int nchild;
} wa_xn_t;

static const char *wa_xn_attr(const wa_xn_t *n, const char *key) {
    for (int i = 0; i < n->nattr; i++) if (wa_streq(n->k[i], key)) return n->v[i];
    return 0;
}

typedef void (*wa_xn_cb)(void *ctx, const wa_xn_t *n, const wa_xn_t *parent);

static int wa_xn_walk(wa_rd_t *r, const wa_xn_t *parent, int depth, wa_xn_cb cb, void *ctx) {
    if (depth > 10) return -1;
    wa_xn_t n;
    wa_memset(&n, 0, sizeof(n));
    int lsz = wa_rd_list_size(r);
    if (lsz <= 0) return lsz < 0 ? -1 : 0;
    if (wa_rd_str_or_bytes(r, n.tag, sizeof(n.tag), 0, 0) < 0) return -1;
    int attrs = (lsz - 1) / 2;
    for (int i = 0; i < attrs; i++) {
        char k[16], v[64];
        if (wa_rd_str_or_bytes(r, k, sizeof(k), 0, 0) < 0 ||
            wa_rd_str_or_bytes(r, v, sizeof(v), 0, 0) < 0) return -1;
        if (n.nattr < 6) {
            wa_strlcpy(n.k[n.nattr], k, sizeof(n.k[0]));
            wa_strlcpy(n.v[n.nattr], v, sizeof(n.v[0]));
            n.nattr++;
        }
    }
    if (!(lsz & 1) && r->pos < r->len) {
        uint8_t t = r->b[r->pos];
        if (t == 0xF8u || t == 0xF9u) n.nchild = wa_rd_list_size(r);
        else if (wa_rd_str_or_bytes(r, 0, 0, &n.data, &n.dlen) < 0) return -1;
    }
    cb(ctx, &n, parent);
    for (int i = 0; i < n.nchild; i++)
        if (wa_xn_walk(r, &n, depth + 1, cb, ctx) < 0) return -1;
    return 0;
}

/* Send an IQ built in g_post_buf and wait for its answer in g_iq_buf.
 * 1 = result, 2 = error, -1 = none. Other traffic is handled as usual. */
static int wa_raw_iq(uint32_t len, const char *id, uint32_t ms) {
    wa.raw_iq_buf = g_iq_buf;
    wa.raw_iq_cap = sizeof(g_iq_buf);
    wa.raw_iq_len = 0;
    wa.raw_iq_done = 0;
    wa_strlcpy(wa.raw_iq_id, id, sizeof(wa.raw_iq_id));
    if (wa_transport_send_inplace(&wa, g_post_buf, len, sizeof(g_post_buf)) < 0) { wa.raw_iq_id[0] = 0; return -1; }
    uint32_t t0 = G->get_tick();
    while (!wa.raw_iq_done && (uint32_t)(G->get_tick() - t0) < ms) {
        if (wa_poll_once_and_store() < 0) break;
    }
    wa.raw_iq_id[0] = 0;
    return wa.raw_iq_done ? wa.raw_iq_done : -1;
}

/* ---- device lists (usync) ---- */
static struct {
    char user[48];
    int  n;
    char dev[WA_POST_DEVS][48];
} g_devs;

static void wa_dev_jid(const char *user, unsigned id, char *out, uint32_t cap) {
    const char *at = user;
    while (*at && *at != '@') at++;
    uint32_t u = (uint32_t)(at - user), p = 0;
    for (uint32_t i = 0; i < u && p + 1 < cap; i++) out[p++] = user[i];
    if (id) {
        char d[4]; int k = 0;
        do { d[k++] = (char)('0' + id % 10); id /= 10; } while (id && k < 3);
        if (p + 1 < cap) out[p++] = ':';
        while (k && p + 1 < cap) out[p++] = d[--k];
    }
    for (const char *q = at; *q && p + 1 < cap; q++) out[p++] = *q;
    out[p] = 0;
}

static void wa_usync_cb(void *ctx, const wa_xn_t *n, const wa_xn_t *parent) {
    (void)ctx;
    if (wa_streq(n->tag, "user")) {
        const char *j = wa_xn_attr(n, "jid");
        wa_strlcpy(g_devs.user, j ? j : "", sizeof(g_devs.user));
    } else if (wa_streq(n->tag, "device") && parent && wa_streq(parent->tag, "device-list") &&
               g_devs.user[0] && g_devs.n < WA_POST_DEVS) {
        const char *id = wa_xn_attr(n, "id"), *hosted = wa_xn_attr(n, "is_hosted");
        if (!id || (hosted && wa_streq(hosted, "true"))) return;
        unsigned d = (unsigned)wa_atou64(id);
        if (d > 255) return;
        char jid[48];
        wa_dev_jid(g_devs.user, d, jid, sizeof(jid));
        /* never our own device */
        if (wa_streq(jid, wa.sess.jid)) return;
        wa_strlcpy(g_devs.dev[g_devs.n++], jid, sizeof(g_devs.dev[0]));
    }
}

static int wa_usync_devices(const char *const *users, int nu) {
    char id[24];
    wa_set_iq_id(&wa, id, "us");
    wa_wb_t w = {g_post_buf, 0, sizeof(g_post_buf) - 32};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 10);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "usync");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "get");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "s.whatsapp.net");
    wa_wb_list(&w, 1);
      wa_wb_list(&w, 12);
      wa_wb_str(&w, "usync");
      wa_wb_str(&w, "sid"); wa_wb_str(&w, id);
      wa_wb_str(&w, "mode"); wa_wb_str(&w, "query");
      wa_wb_str(&w, "last"); wa_wb_str(&w, "true");
      wa_wb_str(&w, "index"); wa_wb_str(&w, "0");
      wa_wb_str(&w, "context"); wa_wb_str(&w, "message");
      wa_wb_list(&w, 2);
        wa_wb_list(&w, 2); wa_wb_str(&w, "query");
          wa_wb_list(&w, 1);
            wa_wb_list(&w, 3); wa_wb_str(&w, "devices"); wa_wb_str(&w, "version"); wa_wb_str(&w, "2");
        wa_wb_list(&w, 2); wa_wb_str(&w, "list");
          wa_wb_list(&w, (uint32_t)nu);
          for (int i = 0; i < nu; i++) {
              wa_wb_list(&w, 3); wa_wb_str(&w, "user"); wa_wb_str(&w, "jid"); wa_wb_jid(&w, users[i]);
          }
    if (w.pos >= w.cap) return -1;
    if (wa_raw_iq(w.pos, id, 20000u) != 1) return -1;
    wa_rd_t r = {g_iq_buf, 0, wa.raw_iq_len};
    g_devs.user[0] = 0;
    return wa_xn_walk(&r, 0, 0, wa_usync_cb, 0);
}

/* ---- prekey bundles and new sessions (X3DH, initiator) ---- */
typedef struct {
    char jid[48];
    uint8_t ok, has_otk, ident[32], spk[32], spk_sig[64], otk[32];
    uint32_t spk_id, otk_id;
    uint8_t got_ident, got_spk, got_sig;
} wa_bundle_t;
static wa_bundle_t g_bundles[40];
static int g_bundle_n, g_bundle_cur;

static uint32_t wa_be_id(const uint8_t *d, uint32_t n) {
    uint32_t v = 0;
    for (uint32_t i = 0; i < n && i < 4; i++) v = (v << 8) | d[i];
    return v;
}

static void wa_bundle_cb(void *ctx, const wa_xn_t *n, const wa_xn_t *parent) {
    (void)ctx;
    if (wa_streq(n->tag, "user")) {
        const char *j = wa_xn_attr(n, "jid");
        g_bundle_cur = -1;
        for (int i = 0; j && i < g_bundle_n; i++) if (wa_streq(g_bundles[i].jid, j)) g_bundle_cur = i;
        return;
    }
    if (g_bundle_cur < 0 || !n->data) return;
    wa_bundle_t *b = &g_bundles[g_bundle_cur];
    const char *pt = parent ? parent->tag : "";
    if (wa_streq(n->tag, "identity") && n->dlen == 32) { wa_memcpy(b->ident, n->data, 32); b->got_ident = 1; }
    else if (wa_streq(pt, "skey")) {
        if (wa_streq(n->tag, "id")) b->spk_id = wa_be_id(n->data, n->dlen);
        else if (wa_streq(n->tag, "value") && n->dlen == 32) { wa_memcpy(b->spk, n->data, 32); b->got_spk = 1; }
        else if (wa_streq(n->tag, "signature") && n->dlen == 64) { wa_memcpy(b->spk_sig, n->data, 64); b->got_sig = 1; }
    } else if (wa_streq(pt, "key")) {
        if (wa_streq(n->tag, "id")) b->otk_id = wa_be_id(n->data, n->dlen);
        else if (wa_streq(n->tag, "value") && n->dlen == 32) { wa_memcpy(b->otk, n->data, 32); b->has_otk = 1; }
    }
}

static int wa_fetch_bundles(void) {
    char id[24];
    wa_set_iq_id(&wa, id, "pk");
    wa_wb_t w = {g_post_buf, 0, sizeof(g_post_buf) - 32};
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 10);
    wa_wb_str(&w, "iq");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "xmlns"); wa_wb_str(&w, "encrypt");
    wa_wb_str(&w, "type"); wa_wb_str(&w, "get");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "s.whatsapp.net");
    wa_wb_list(&w, 1);
      wa_wb_list(&w, 2); wa_wb_str(&w, "key");
      wa_wb_list(&w, (uint32_t)g_bundle_n);
      for (int i = 0; i < g_bundle_n; i++) {
          wa_wb_list(&w, 3); wa_wb_str(&w, "user"); wa_wb_str(&w, "jid"); wa_wb_jid_ad(&w, g_bundles[i].jid);
      }
    if (wa_raw_iq(w.pos, id, 20000u) != 1) return -1;
    wa_rd_t r = {g_iq_buf, 0, wa.raw_iq_len};
    g_bundle_cur = -1;
    if (wa_xn_walk(&r, 0, 0, wa_bundle_cb, 0) < 0) return -1;
    for (int i = 0; i < g_bundle_n; i++) {
        wa_bundle_t *b = &g_bundles[i];
        if (!b->got_ident || !b->got_spk || !b->got_sig) continue;
        uint8_t msg[33];
        msg[0] = 5;
        wa_memcpy(msg + 1, b->spk, 32);
        b->ok = wa_signal_verify_wire_signature(b->ident, b->spk_sig, msg, 33) == 0;
    }
    return 0;
}

static uint32_t wa_ys_slot(const char *jid) { return wa_hash_slot(jid, "story"); }

static int wa_ys_load(const char *jid, wa_ysess_t *y) {
    uint32_t h = wa_slot_file('Y', wa_ys_slot(jid), 0x31u), got = 0;
    if (!h) return -1;
    uint32_t rc = G->fs_read(h, y, sizeof(*y), &got);
    G->fs_close(h);
    return !rc && got == sizeof(*y) && y->magic == WA_YS_MAGIC && wa_streq(y->jid, jid) &&
           wa_signal_equal(y->s.owner, wa.sess.ident_pub, 32) ? 0 : -1;
}

static int wa_ys_save(const wa_ysess_t *y) {
    uint32_t h = wa_slot_file('Y', wa_ys_slot(y->jid), 0x22u), wr = 0;
    if (!h) h = wa_slot_file('Y', wa_ys_slot(y->jid), 0x12u);
    if (!h) return -1;
    uint32_t rc = G->fs_write(h, y, sizeof(*y), &wr);
    G->fs_close(h);
    return !rc && wr == sizeof(*y) ? 0 : -1;
}

/* X3DH as the initiator; mirrors wa_signal_responder_keys(). */
static int wa_ys_create(const wa_bundle_t *b, wa_ysess_t *y) {
    uint8_t base_priv[32], base_pub[32], material[160], salt[32] = {0}, prk[32], root[32], chain[32];
    wa_memset(y, 0, sizeof(*y));
    wa_rand_bytes(&wa, base_priv, 32);
    wa_x25519_pub(base_pub, base_priv);
    wa_memset(material, 0xff, 32);
    wa_x25519(material + 32, wa.sess.ident_priv, b->spk);
    wa_x25519(material + 64, base_priv, b->ident);
    wa_x25519(material + 96, base_priv, b->spk);
    if (b->has_otk) wa_x25519(material + 128, base_priv, b->otk);
    uint32_t len = b->has_otk ? 160 : 128;
    wa_hmac_sha256(salt, sizeof(salt), material, len, prk);
    wa_signal_zero(material, sizeof(material));
    wa_hmac_sha256(prk, sizeof(prk), (const uint8_t *)"WhisperText\x01", 12, root);
    uint8_t next[44];
    wa_memcpy(next, root, 32);
    wa_memcpy(next + 32, "WhisperText\x02", 12);
    wa_hmac_sha256(prk, sizeof(prk), next, sizeof(next), chain);
    wa_signal_zero(prk, sizeof(prk));
    wa_signal_zero(base_priv, sizeof(base_priv));

    /* our first sending chain: ratchet key R against their signed prekey */
    uint8_t rpriv[32], derived[64];
    wa_rand_bytes(&wa, rpriv, 32);
    if (wa_signal_receive_chain(root, rpriv, b->spk, derived) < 0) return -1;
    y->magic = WA_YS_MAGIC;
    wa_strlcpy(y->jid, b->jid, sizeof(y->jid));
    wa_memcpy(y->s.owner, wa.sess.ident_pub, 32);
    wa_memcpy(y->s.peer, b->ident, 32);
    y->s.receive.ready = 1;
    wa_memcpy(y->s.receive.sender, b->ident, 32);
    wa_memcpy(y->s.receive.ratchet, b->spk, 32);
    wa_memcpy(y->s.receive.chain, chain, 32);
    wa_memcpy(y->s.receive.root, root, 32);
    y->s.receive.has_root = 1;
    y->s.sender_ready = 1;
    wa_memcpy(y->s.sender_peer_ratchet, b->spk, 32);
    wa_memcpy(y->s.sender.root, derived, 32);
    wa_memcpy(y->s.sender.chain, derived + 32, 32);
    wa_memcpy(y->s.sender.private_key, rpriv, 32);
    wa_x25519_pub(y->s.sender.public_key, rpriv);
    y->pending = 1;
    y->prekey_id = b->has_otk ? b->otk_id : 0;
    y->signed_id = b->spk_id;
    wa_memcpy(y->base_pub, base_pub, 32);
    wa_signal_zero(rpriv, sizeof(rpriv));
    wa_signal_zero(derived, sizeof(derived));
    wa_signal_zero(root, sizeof(root));
    wa_signal_zero(chain, sizeof(chain));
    return 0;
}

/* Encrypt one message for a session; *pk = 1 if it went out as pkmsg. */
static int wa_ys_seal(wa_contact_signal_t *s, const wa_ysess_t *pend, const uint8_t *msg, uint32_t len,
                      uint8_t *out, uint32_t cap, int *pk) {
    if (!s->sender_ready || !wa_signal_equal(s->sender_peer_ratchet, s->receive.ratchet, 32)) {
        uint8_t priv[32];
        wa_rand_bytes(&wa, priv, 32);
        int started = wa_signal_start_sender(&s->receive, priv, &s->sender);
        wa_signal_zero(priv, sizeof(priv));
        if (started < 0) return -1;
        s->sender_ready = 1;
        wa_memcpy(s->sender_peer_ratchet, s->receive.ratchet, 32);
    }
    static uint8_t frame[768];
    uint8_t next_chain[32];
    int n = wa_signal_seal_media(s->sender.chain, wa.sess.ident_pub, s->peer, s->sender.public_key,
                                 s->sender.counter, 0, msg, len, frame, next_chain);
    if (n <= 0) return -1;
    wa_memcpy(s->sender.chain, next_chain, 32);
    s->sender.counter++;
    wa_signal_zero(next_chain, sizeof(next_chain));
    *pk = pend && pend->pending;
    if (!*pk) {
        if ((uint32_t)n > cap) return -1;
        wa_memcpy(out, frame, (uint32_t)n);
        return n;
    }
    /* PreKeySignalMessage */
    uint8_t base[33], ident[33];
    base[0] = ident[0] = 5;
    wa_memcpy(base + 1, pend->base_pub, 32);
    wa_memcpy(ident + 1, wa.sess.ident_pub, 32);
    if (cap < 1) return -1;
    out[0] = 0x33;
    wa_pb_t p = {out, 1, cap};
    if (pend->prekey_id) wa_pb_u32(&p, 1, pend->prekey_id);
    wa_pb_bytes(&p, 2, base, 33);
    wa_pb_bytes(&p, 3, ident, 33);
    wa_pb_bytes(&p, 4, frame, (uint32_t)n);
    wa_pb_u32(&p, 5, 12345u);              /* our registration id (see wa_noise.h) */
    wa_pb_u32(&p, 6, pend->signed_id);
    return p.pos <= cap ? (int)p.pos : -1;
}

/* A device that got a story session writes to us: decrypt with it. On
 * success the session becomes the chat's session too (primary device). */
static int wa_story_try_open(const wa_event_t *event, uint8_t *plain, uint32_t capacity) {
    const char *dev = event->participant[0] && wa_is_group_jid(event->from_jid) ? event->participant : event->from_jid;
    if (!event->signal_payload || !event->signal_size || event->prekey_size || !dev[0]) return -1;
    static wa_ysess_t y;
    if (wa_ys_load(dev, &y) < 0) return -1;
    wa_signal_frame_t frame;
    if (wa_signal_parse_frame(event->signal_payload, event->signal_size, &frame) < 0) return -1;
    int opened = -1;
    wa_signal_receiver_t next = y.s.receive;
    if (wa_signal_equal(frame.ratchet, next.ratchet, 32)) {
        opened = wa_signal_open_chain(&wa.sess, &next, &frame, event->signal_payload, event->signal_size, plain, capacity);
    } else if (y.s.sender_ready) {
        uint8_t derived[64];
        if (wa_signal_receive_chain(y.s.sender.root, y.s.sender.private_key, frame.ratchet, derived) == 0) {
            wa_memcpy(next.ratchet, frame.ratchet, 32);
            wa_memcpy(next.root, derived, 32);
            wa_memcpy(next.chain, derived + 32, 32);
            next.ready = next.has_root = 1;
            next.next_counter = 0;
            opened = wa_signal_open_chain(&wa.sess, &next, &frame, event->signal_payload, event->signal_size, plain, capacity);
            if (opened >= 0) {
                y.s.sender_ready = 0;
                wa_signal_zero((uint8_t *)&y.s.sender, sizeof(y.s.sender));
            }
        }
        wa_signal_zero(derived, sizeof(derived));
    }
    if (opened < 0) return -1;
    y.s.receive = next;
    y.pending = 0;
    (void)wa_ys_save(&y);
    /* the chat with this contact (primary device) continues on this session */
    for (uint32_t i = 0; i < db.chat_cnt; i++)
        if (wa_streq(wa_chat_at(i)->jid, dev)) { (void)wa_contact_signal_save(i, &y.s); break; }
    return opened;
}

/* ---- our sender key ---- */
static int wa_mysk_load(wa_mysk_t *k) {
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_MYSK.DAT", p, 32);
    uint32_t h = G->fs_open(p, 0x31u), got = 0;
    int ok = 0;
    if (h) {
        ok = !G->fs_read(h, k, sizeof(*k), &got) && got == sizeof(*k) && k->magic == WA_MYSK_MAGIC &&
             wa_signal_equal(k->owner, wa.sess.ident_pub, 32);
        G->fs_close(h);
    }
    if (ok) return 0;
    wa_memset(k, 0, sizeof(*k));
    k->magic = WA_MYSK_MAGIC;
    k->key_id = wa.io.rand32() & 0x7FFFFFFFu;
    k->iteration = 0;
    wa_memcpy(k->owner, wa.sess.ident_pub, 32);
    wa_rand_bytes(&wa, k->chain, 32);
    wa_rand_bytes(&wa, k->sign_priv, 32);
    k->sign_priv[0] &= 248; k->sign_priv[31] &= 127; k->sign_priv[31] |= 64;
    wa_x25519_pub(k->sign_pub, k->sign_priv);
    return 0;
}

static int wa_mysk_save(const wa_mysk_t *k) {
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_MYSK.DAT", p, 32);
    uint32_t h = G->fs_open(p, 0x22u), wr = 0;
    if (!h) h = G->fs_open(p, 0x12u);
    if (!h) return -1;
    uint32_t rc = G->fs_write(h, k, sizeof(*k), &wr);
    G->fs_close(h);
    return !rc && wr == sizeof(*k) ? 0 : -1;
}

/* SenderKeyMessage for msg (k advances one step); returns its length. */
static int wa_mysk_encrypt(wa_mysk_t *k, const uint8_t *msg, uint32_t len, uint8_t *out, uint32_t cap) {
    const uint8_t one = 1, two = 2;
    uint8_t seed[32], next[32], keys[48], salt[32] = {0}, rk[240], prev[16];
    wa_hmac_sha256(k->chain, 32, &one, 1, seed);
    wa_hmac_sha256(k->chain, 32, &two, 1, next);
    wa_signal_kdf(salt, seed, 32, "WhisperGroup", keys, 48);
    /* WA padding (one byte 0x01), then PKCS#7 */
    uint32_t framed = len + 1, padded = (framed | 15u) + 1u;
    static uint8_t ct[24576];
    if (padded > sizeof(ct) || cap < padded + 96) return -1;
    wa_aes256_init(rk, keys + 16);
    wa_memcpy(prev, keys, 16);
    for (uint32_t off = 0; off < padded; off += 16) {
        uint8_t blk[16];
        for (unsigned i = 0; i < 16; i++) {
            uint32_t pos = off + i;
            uint8_t byte = pos < len ? msg[pos] : pos == len ? 1 : (uint8_t)(padded - framed);
            blk[i] = byte ^ prev[i];
        }
        wa_aes256_enc_blk(rk, blk, ct + off);
        wa_memcpy(prev, ct + off, 16);
    }
    out[0] = 0x33;
    wa_pb_t p = {out, 1, cap - 64};
    wa_pb_u32(&p, 1, k->key_id);
    wa_pb_u32(&p, 2, k->iteration);
    wa_pb_bytes(&p, 3, ct, padded);
    if (p.pos + 64 > cap) return -1;
    uint8_t rnd[64];
    wa_rand_bytes(&wa, rnd, 64);
    wa_xeddsa_sign(out + p.pos, k->sign_priv, out, p.pos, rnd);
    wa_memcpy(k->chain, next, 32);
    k->iteration++;
    wa_signal_zero(seed, 32); wa_signal_zero(keys, 48); wa_signal_zero(rk, sizeof(rk));
    return (int)p.pos + 64;
}

/* Message{senderKeyDistributionMessage{groupId, axolotl SKDM}} for k as it is now. */
static uint32_t wa_mysk_skdm(const wa_mysk_t *k, uint8_t *out, uint32_t cap) {
    uint8_t skdm[128], sk[160], sign[33];
    sign[0] = 5;
    wa_memcpy(sign + 1, k->sign_pub, 32);
    skdm[0] = 0x33;
    wa_pb_t a = {skdm, 1, sizeof(skdm)};
    wa_pb_u32(&a, 1, k->key_id);
    wa_pb_u32(&a, 2, k->iteration);
    wa_pb_bytes(&a, 3, k->chain, 32);
    wa_pb_bytes(&a, 4, sign, 33);
    wa_pb_t b = {sk, 0, sizeof(sk)};
    wa_pb_str(&b, 1, "status@broadcast");
    wa_pb_bytes(&b, 2, skdm, a.pos);
    wa_pb_t m = {out, 0, cap};
    wa_pb_bytes(&m, 2, sk, b.pos);
    return m.pos;
}

/* ---- posting ---- */
static void wa_post_progress(const char *line) { wa_banner("Pubblica stato", line); }

/* msg/len: the Message protobuf; media: "image" or 0. Returns 0 if the
 * server accepted it; *sent_to = devices that got our key. */
static int wa_post_status(const uint8_t *msg, uint32_t len, const char *media, char out_id[33], int *sent_to) {
    *sent_to = 0;
    if (wa_ensure_online() != 0) return -1;
    if (G->sock_io_timeout) (void)G->sock_io_timeout(wa.sock, 8000u);

    /* 1. contacts and their devices */
    static const char *users[WA_POST_USERS];
    int nu = 0;
    for (uint32_t i = 0; i < db.chat_cnt && nu < WA_POST_USERS; i++) {
        const char *j = wa_chat_at(i)->jid;
        uint32_t n = wa_strlen(j);
        if (n > 15 && wa_streq(j + n - 15, "@s.whatsapp.net") && !wa_streq(j, wa.sess.jid)) users[nu++] = j;
    }
    if (!nu) return -2;
    wa_post_progress("Dispositivi dei contatti...");
    g_devs.n = 0;
    for (int off = 0; off < nu; off += 40)
        if (wa_usync_devices(users + off, nu - off < 40 ? nu - off : 40) < 0 && !g_devs.n) return -3;
    if (!g_devs.n) return -3;

    /* 2. sessions for devices we never talked to */
    wa_post_progress("Chiavi di cifratura...");
    static wa_ysess_t y;
    g_bundle_n = 0;
    for (int i = 0; i <= g_devs.n; i++) {
        if (i < g_devs.n) {
            const char *d = g_devs.dev[i];
            int have = wa_ys_load(d, &y) == 0;
            for (uint32_t c = 0; !have && c < db.chat_cnt; c++) {
                wa_contact_signal_t st;
                if (wa_streq(wa_chat_at(c)->jid, d) && wa_contact_signal_load(c, &st) == 0 &&
                    st.receive.ready && st.receive.has_root && wa_signal_equal(st.peer, st.receive.sender, 32))
                    have = 1;
            }
            if (have) continue;
            wa_memset(&g_bundles[g_bundle_n], 0, sizeof(g_bundles[0]));
            wa_strlcpy(g_bundles[g_bundle_n++].jid, d, sizeof(g_bundles[0].jid));
        }
        if (g_bundle_n == 40 || (i == g_devs.n && g_bundle_n)) {
            if (wa_fetch_bundles() == 0)
                for (int b = 0; b < g_bundle_n; b++)
                    if (g_bundles[b].ok && wa_ys_create(&g_bundles[b], &y) == 0) (void)wa_ys_save(&y);
            g_bundle_n = 0;
        }
    }

    /* 3. the message, encrypted once with our sender key */
    wa_post_progress("Cifratura...");
    static wa_mysk_t k;
    wa_mysk_load(&k);
    static uint8_t skdm_msg[200], sk_msg[24576 + 128];
    uint32_t skdm_len = wa_mysk_skdm(&k, skdm_msg, sizeof(skdm_msg));
    int sk_len = wa_mysk_encrypt(&k, msg, len, sk_msg, sizeof(sk_msg));
    if (sk_len < 0 || wa_mysk_save(&k) < 0) return -4;

    /* 4. the stanza */
    char id[33];
    static const char hex[] = "0123456789ABCDEF";
    for (int i = 0; i < 32; i += 8) {
        uint32_t r = wa.io.rand32();
        for (int j = 0; j < 8; j++) id[i + j] = hex[(r >> (28 - 4 * j)) & 15];
    }
    id[32] = 0;
    wa_wb_t w = {g_post_buf, 0, sizeof(g_post_buf) - 32};
    static uint8_t adv[640];
    uint32_t adv_len = 0;
    {
        uint16_t p[32]; to_u16("D:\\Z1010\\WA_ADV.DAT", p, 32);
        uint32_t h = G->fs_open(p, 0x31u);
        if (h) { if (G->fs_read(h, adv, sizeof(adv), &adv_len)) adv_len = 0; G->fs_close(h); }
    }
    /* participants first, in a scratch area at the end of the buffer */
    static uint8_t parts[98304];
    wa_wb_t pw = {parts, 0, sizeof(parts)};
    int nparts = 0, any_pk = 0;
    for (int i = 0; i < g_devs.n; i++) {
        const char *d = g_devs.dev[i];
        static uint8_t env[1024];
        int pk = 0, n = -1;
        int slot = -1;
        wa_contact_signal_t st;
        for (uint32_t c = 0; c < db.chat_cnt; c++)
            if (wa_streq(wa_chat_at(c)->jid, d)) { slot = (int)c; break; }
        if (slot >= 0 && wa_contact_signal_load((unsigned)slot, &st) == 0 &&
            st.receive.ready && st.receive.has_root && wa_signal_equal(st.peer, st.receive.sender, 32)) {
            n = wa_ys_seal(&st, 0, skdm_msg, skdm_len, env, sizeof(env), &pk);
            if (n > 0 && wa_contact_signal_save((unsigned)slot, &st) < 0) n = -1;
        } else if (wa_ys_load(d, &y) == 0) {
            n = wa_ys_seal(&y.s, &y, skdm_msg, skdm_len, env, sizeof(env), &pk);
            if (n > 0 && wa_ys_save(&y) < 0) n = -1;
        }
        if (n <= 0 || pw.pos + (uint32_t)n + 96 > pw.cap) continue;
        wa_wb_list(&pw, 4); wa_wb_str(&pw, "to"); wa_wb_str(&pw, "jid"); wa_wb_jid_ad(&pw, d);
        wa_wb_list(&pw, 1);
        wa_wb_list(&pw, media ? 8 : 6); wa_wb_str(&pw, "enc");
        wa_wb_str(&pw, "v"); wa_wb_str(&pw, "2");
        wa_wb_str(&pw, "type"); wa_wb_str(&pw, pk ? "pkmsg" : "msg");
        if (media) { wa_wb_str(&pw, "mediatype"); wa_wb_str(&pw, media); }
        wa_wb_bytes(&pw, env, (uint32_t)n);
        nparts++;
        any_pk |= pk;
    }
    if (!nparts) return -5;
    int with_adv = any_pk && adv_len > 0;
    wa_wb_byte(&w, 0);
    wa_wb_list(&w, 8);          /* tag, 3 attributes, content */
    wa_wb_str(&w, "message");
    wa_wb_str(&w, "to"); wa_wb_jid(&w, "status@broadcast");
    wa_wb_str(&w, "id"); wa_wb_str(&w, id);
    wa_wb_str(&w, "type"); wa_wb_str(&w, media ? "media" : "text");
    wa_wb_list(&w, with_adv ? 3 : 2);
      wa_wb_list(&w, 2); wa_wb_str(&w, "participants");
      wa_wb_list(&w, (uint32_t)nparts);
      if (w.pos + pw.pos + sk_len + adv_len + 64 > w.cap) return -6;
      wa_memcpy(w.b + w.pos, parts, pw.pos);
      w.pos += pw.pos;
      wa_wb_list(&w, media ? 8 : 6); wa_wb_str(&w, "enc");
      wa_wb_str(&w, "v"); wa_wb_str(&w, "2");
      wa_wb_str(&w, "type"); wa_wb_str(&w, "skmsg");
      if (media) { wa_wb_str(&w, "mediatype"); wa_wb_str(&w, media); }
      wa_wb_bytes(&w, sk_msg, (uint32_t)sk_len);
      if (with_adv) { wa_wb_list(&w, 2); wa_wb_str(&w, "device-identity"); wa_wb_bytes(&w, adv, adv_len); }
    if (w.pos >= w.cap) return -6;

    wa_post_progress("Invio...");
    wa_strlcpy(wa.text_ack_id, id, sizeof(wa.text_ack_id));
    if (wa_transport_send_inplace(&wa, g_post_buf, w.pos, sizeof(g_post_buf)) < 0) { wa.text_ack_id[0] = 0; return -1; }
    int result = -7;
    for (unsigned i = 0; i < 20; i++) {
        int rc = wa_poll_once_and_store();
        if (rc == 3) { result = 0; break; }
        if (rc == 4) { result = -8; break; }
        if (rc < 0) break;
    }
    wa.text_ack_id[0] = 0;
    wa_strlcpy(out_id, id, 33);
    *sent_to = nparts;
    return result;
}

/* Our story in "Le mie storie": id, time, thumbnail; viewers come with receipts. */
static void wa_post_remember(const char *id, const uint8_t *thumb, uint32_t tl) {
    if (!G->get_unix_time) return;
    uint32_t now = G->get_unix_time();
    int slot = story_find(id, now, 1);
    if (slot < 0) return;
    story.stamp = now;
    if (thumb && tl && tl <= 16384 && story_write('J', (unsigned)slot, thumb, tl)) story.jpeg_size = tl;
    story_write('T', (unsigned)slot, &story, sizeof(story));
}

static void wa_post_result(int rc, int sent_to) {
    char line[40];
    if (rc == 0) {
        wa_strlcpy(line, "Visibile a ", sizeof(line));
        uint32_t n = wa_strlen(line);
        char d[8]; int k = 0, v = sent_to;
        do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 6);
        while (k) line[n++] = d[--k];
        line[n] = 0;
        wa_strlcpy(line + n, " dispositivi", sizeof(line) - n);
        G->popup_message("Stato pubblicato", line, "Le viste in: Le mie storie", 0);
        return;
    }
    G->popup_message("Stato non pubblicato",
                     rc == -2 ? "Nessun contatto in chat" : rc == -3 ? "Dispositivi non trovati" :
                     rc == -5 ? "Nessuna sessione cifrata" : rc == -8 ? "Rifiutato da WhatsApp" :
                     rc == -6 ? "Troppi destinatari" : "Rete non disponibile", "", 1);
}

static void wa_post_text_status(void) {
    static char text[640];
    text[0] = 0;
    if (G->abi_version < 3u || !G->text_input || G->text_input("Testo dello stato", text, sizeof(text), 0) <= 0 || !text[0]) return;
    /* ExtendedTextMessage: 1 text, 7 textArgb, 8 backgroundArgb, 9 font */
    static uint8_t et[700], msg[720];
    wa_pb_t e = {et, 0, sizeof(et)};
    wa_pb_str(&e, 1, text);
    {   /* fixed32 fields */
        static const uint32_t bg[4] = {0xFF075E54u, 0xFF8E44ADu, 0xFFE67E22u, 0xFF2C3E50u};
        uint32_t vals[2] = {0xFFFFFFFFu, bg[wa.io.rand32() & 3]};
        for (int f = 0; f < 2; f++) {
            if (e.pos + 5 > e.cap) break;
            e.buf[e.pos++] = (uint8_t)(((7 + f) << 3) | 5);
            for (int b = 0; b < 4; b++) e.buf[e.pos++] = (uint8_t)(vals[f] >> (8 * b));
        }
    }
    wa_pb_u32(&e, 9, 0);
    wa_pb_t m = {msg, 0, sizeof(msg)};
    wa_pb_bytes(&m, 6, et, e.pos);
    char id[33];
    int sent = 0;
    int rc = wa_post_status(msg, m.pos, 0, id, &sent);
    if (rc == 0) wa_post_remember(id, 0, 0);
    wa_post_result(rc, sent);
}

static void wa_post_photo_status(void) {
    if (G->abi_version < 14u || !G->pick_photo) { G->popup_message("Stato", "Serve firmware v266+", "", 1); return; }
    static const char *const o[3] = {"Scatta foto", "Scegli dalla galleria", "Annulla"};
    int c = wa_choice_list("Foto nello stato", o, 3);
    if (c < 0 || c > 1) return;
    uint16_t ppath[96]; ppath[0] = 0;
    if (!G->pick_photo(c == 0 ? 1 : 0, ppath, 96) || !ppath[0]) return;
    static char caption[200];
    caption[0] = 0;
    if (G->text_input) (void)G->text_input("Didascalia (facoltativa)", caption, sizeof(caption), 0);
    uint32_t h = G->fs_open(ppath, 0x31u), n = 0;
    if (!h) return;
    while (n < sizeof(wa_tx_jpg)) {
        uint32_t got = 0;
        if (G->fs_read(h, wa_tx_jpg + n, sizeof(wa_tx_jpg) - n, &got) || !got) break;
        n += got;
    }
    G->fs_close(h);
    if (n < 64 || n >= sizeof(wa_tx_jpg) || wa_tx_jpg[0] != 0xFF || wa_tx_jpg[1] != 0xD8) {
        G->popup_message("Stato", "Foto non valida", "", 1);
        return;
    }
    if (wa_ensure_online() != 0) { wa_post_result(-1, 0); return; }
    wa_post_progress("Caricamento foto...");
    static uint8_t msg[24576];
    int mlen = wa_media_upload(n, 0, 0, caption, 1, msg, sizeof(msg));
    if (mlen < 0) { G->popup_message("Stato non pubblicato", "Caricamento foto fallito", "", 1); return; }
    uint32_t tl = 0;
    const uint8_t *th = wa_make_thumb(n, &tl);
    static uint8_t thumb[12288];
    if (th && tl <= sizeof(thumb)) wa_memcpy(thumb, th, tl); else tl = 0;
    char id[33];
    int sent = 0;
    int rc = wa_post_status(msg, (uint32_t)mlen, "image", id, &sent);
    if (rc == 0) wa_post_remember(id, tl ? thumb : 0, tl);
    wa_post_result(rc, sent);
}
