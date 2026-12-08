/*
 * whatsapp_zap.c - Client WhatsApp Multi-Device nativo (.ZAP) per Sony Ericsson Z1010
 * Connessione diretta 4G: TLS 1.3 + WebSocket (wss://web.whatsapp.com/ws/chat) + Noise_XX + XEdDSA!
 */
#include "u32_zap.h"
#include "wa_signal.h"
#include "wa_group.h"
#include "third_party/puff/puff.c"
#include "wa_tls13_ws.h"
#include "z1010_qr.h"
#include "tg_jpeg.h"
#include "wa_jpeg_dc.h"
#include "wa_ogg.h"

#define KEY_UP    0x04u
#define KEY_DOWN  0x05u
#define KEY_LEFT  0x06u
#define KEY_RIGHT 0x07u
#define KEY_OK    0x0Du
#define KEY_SOFTL 0x08u
#define KEY_SOFTR 0x09u
#define KEY_CALL  0x01u
#define KEY_END   0x02u
#define KEY_STAR  0x2Au
#define KEY_HASH  0x23u

#include "wa_voip_call.h"

#define RGB565(r,g,b) (uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3))
#define COL_WA_GREEN  RGB565(0x07, 0x5E, 0x54)
#define COL_WA_LIGHT  RGB565(0x25, 0xD3, 0x66)
#define COL_WA_BG     RGB565(0xEC, 0xE5, 0xDD)
#define COL_WA_OUT    RGB565(0xDC, 0xF8, 0xC6)
#define COL_WA_SEL    RGB565(0xC6, 0xE8, 0xD8)
#define COL_WHITE     0xFFFFu
#define COL_BLACK     0x0000u
#define COL_GRAY      RGB565(0x60, 0x68, 0x70)
#define COL_LGRAY     RGB565(0xC8, 0xD2, 0xDC)

#define WA_MAX_CHATS 256
#define WA_LEGACY_CHATS 14
/* v405: 48 messages per chat (was 16). Files written by older versions hold
 * WA_LEGACY_MSGS records and are still read. */
#define WA_MAX_MSGS  48
#define WA_LEGACY_MSGS 16
#define WA_DB_MAGIC  0x57414433u
#define WA_LEGACY_MAGIC 0x57414432u

/* 200 bytes of text: about 190 characters (accents/emoji use 2-4 bytes).
 * The old 80-byte records (wa_msg_v1_t) are converted when loaded. */
#define WA_MSG_TEXT 200
typedef struct {
    uint8_t out;      /* 1 = inviato da me, 0 = ricevuto */
    uint8_t media;    /* 0 = testo, 1 = audio, 2 = foto, 3 = sticker */
    char    text[WA_MSG_TEXT];
    char    audio_path[48]; /* percorso locale AMR/WAV su D:\ o E:\ per riascolto immediato */
} wa_msg_t;

typedef struct {
    uint8_t out, media;
    char    text[80];
    char    audio_path[48];
} wa_msg_v1_t;

typedef struct {
    char     jid[44];
    char     name[24];
    uint8_t  unread;
    uint8_t  msg_cnt;
    char preview[24];
} wa_chat_t;

typedef struct {
    char jid[44], name[24];
    uint8_t unread, msg_cnt;
    wa_msg_v1_t msgs[WA_LEGACY_MSGS];
} wa_legacy_chat_t;

static wa_msg_t wa_messages[WA_MAX_MSGS];
static int wa_message_slot;

typedef struct {
    uint32_t  magic;
    uint32_t  chat_cnt;
    wa_chat_t chats[WA_MAX_CHATS];
} wa_db_t;

/* 78P01: the phone's background check makes a full TLS connection and
 * login each time, so it gets more time (wa_phone.c sets it). */
#ifndef WA_BG_BUDGET_MS
#define WA_BG_BUDGET_MS 3500u
#endif
static const z1010_api_t *G;
/* width of the client surface: 240 (portrait) or wider (16:9 landscape) */
#define WW ((int)G->screen_w)
static wa_ctx_t    wa;
static wa_tls_ws_t g_tw;
static wa_db_t     db;
static z1010_qr_t  g_qr;
static uint32_t    g_rng = 0x25D36619u;
static uint32_t    g_wa_ip = 0u;
static int         g_online = 0;
static uint8_t     g_in_history_sync = 0;
static unsigned    g_hist_found, g_hist_failed; /* history notifications seen / failed */
static uint8_t     g_hist_postponed; /* history seen in background: do not ack */

static uint32_t g_bg_started;
static uint8_t g_avatar_quick;

static int wa_bg_time_left(void) {
    return (!G->is_bg_poll && !g_avatar_quick) ||
           (uint32_t)(G->get_tick() - g_bg_started) < WA_BG_BUDGET_MS;
}

static int32_t zap_raw_send(int32_t s, const void *b, int32_t l) {
    return wa_bg_time_left() ? G->sock_send(s, b, l) : -1;
}

static int32_t zap_raw_recv(int32_t s, void *b, int32_t l) {
    return wa_bg_time_left() ? G->sock_recv(s, b, l) : -1;
}
static uint32_t zap_wa_rand32(void) {
    g_rng ^= G->get_tick();
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5;
    return g_rng;
}

static int32_t zap_wa_connect(uint32_t ip_be, uint16_t port) {
    (void)port;
    if (!G || !G->sock_open_tcp) return -1;
    uint32_t start = G->get_tick();
    int32_t s = -1;
    int attempts = G->is_bg_poll ? 1 : 40;
    for (int attempt = 0; attempt < attempts; attempt++) {
        s = G->sock_open_tcp();
        if (s != -1 && s != 0) {
            if ((!G->is_bg_poll || G->sock_io_timeout(s, 700u) == 0) &&
                G->sock_connect_ipv4(s, ip_be, 443u) >= 0) break;
            G->sock_close(s);
            s = -1;
        }
        if (G->is_bg_poll || (G->get_tick() - start) >= 25000u) break;
        uint32_t k = G->poll_key();
        if (k == KEY_SOFTR || k == KEY_CALL) return -1;
        G->sleep_ms(500u);
    }
    if (s == -1 || s == 0) return -1;

    wa_memset(&g_tw, 0, sizeof(g_tw));
    g_tw.raw_sock = s;
    g_tw.raw_send = zap_raw_send;
    g_tw.raw_recv = zap_raw_recv;
    g_tw.rand32   = zap_wa_rand32;

    if (wa_tls13_handshake(&g_tw, "web.whatsapp.com") < 0) {
        G->sock_close(s);
        return -1;
    }
    if (wa_wss_upgrade(&g_tw, "web.whatsapp.com", "/ws/chat") < 0) {
        G->sock_close(s);
        return -1;
    }
    return s;
}
/* v406: WebSocket messages up to 8 KB; WhatsApp reads them as one stream, so a big
 * Noise frame (profile photo) goes out in several messages. */
static int32_t  zap_wa_send(int32_t s, const void *b, int32_t l) {
    (void)s;
    const uint8_t *p = (const uint8_t *)b;
    int32_t done = 0;
    while (done < l) {
        int32_t n = l - done > 8000 ? 8000 : l - done;
        if (wa_wss_send(&g_tw, p + done, n) != n) return -1;
        done += n;
    }
    return l;
}
static int32_t zap_wa_recv(int32_t s, void *b, int32_t l) {
    (void)s;
    int32_t rc = wa_wss_recv(&g_tw, b, l);
    if (rc <= -1000) wa_fmt_diag(wa.last_err, sizeof(wa.last_err), "Chiusura server ", -rc, 0);
    else if (rc < 0) wa_strlcpy(wa.last_err, rc == -2 ? "Frame WebSocket troppo grande" :
                                "Lettura TLS interrotta", sizeof(wa.last_err));
    return rc;
}
static void     zap_wa_close(int32_t s) { if (s != -1 && s != 0) G->sock_close(s); }

static void to_u16(const char *s, uint16_t *d, int cap) {
    int i = 0; while (s[i] && i + 1 < cap) { d[i] = (uint8_t)s[i]; i++; } d[i] = 0;
}

static void wa_sess_load(void) {
    uint16_t p[40]; to_u16("D:\\Z1010\\WA_SESS.DAT", p, 40);
    uint32_t h = G->fs_open(p, 0x31u);
    if (!h) return;
    uint32_t got = 0; wa_session_t tmp;
    wa_memset(&tmp, 0, sizeof(tmp));
    if (G->fs_read(h, &tmp, sizeof(tmp), &got) == 0 && (got == sizeof(tmp) || got == __builtin_offsetof(wa_session_t, prekeys_ready)) && tmp.magic == WA_SESS_MAGIC)
        wa_memcpy(&wa.sess, &tmp, sizeof(tmp));
    G->fs_close(h);
}
static int wa_sess_save(void) {
    uint16_t p[40]; to_u16("D:\\Z1010\\WA_SESS.DAT", p, 40);
    uint32_t h = G->fs_open(p, 0x22u);
    if (!h) h = G->fs_open(p, 0x12u);
    if (!h) return -1;
    wa.sess.magic = WA_SESS_MAGIC;
    uint32_t wr = 0;
    uint32_t rc = G->fs_write(h, &wa.sess, sizeof(wa.sess), &wr);
    G->fs_close(h);
    return rc == 0 && wr == sizeof(wa.sess) ? 0 : -1;
}
static uint32_t wa_slot_file(char kind, unsigned slot, uint32_t mode) {
    char path[] = "D:\\Z1010\\WAM000.BIN";
    path[11] = kind;
    path[12] = (char)('0' + slot / 100);
    path[13] = (char)('0' + slot / 10 % 10);
    path[14] = (char)('0' + slot % 10);
    if (slot >= 1000) {
        /* Eight base-name characters. Keep the original names for old slots. */
        static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        char large[] = "D:\\Z1010\\X0000000.BIN";
        large[10] = kind;
        for (int pos = 16; pos >= 11; --pos) {
            large[pos] = digits[slot % 36];
            slot /= 36;
        }
        if (slot) return 0;
        uint16_t wide[32];
        to_u16(large, wide, 32);
        return G->fs_open(wide, mode);
    }
    uint16_t wide[32];
    to_u16(path, wide, 32);
    return G->fs_open(wide, mode);
}

/* The original index stays readable. Extra records live in 32-chat pages. */
#define WA_PAGE_SIZE 32u
#define WA_SLOT_LIMIT 2147483647u
static wa_chat_t overflow[WA_PAGE_SIZE], on_disk[WA_PAGE_SIZE], failed_chat;
static int loaded_page = -1, catalog_error;

static int wa_flush_page(void) {
    if (loaded_page < 0 || wa_signal_equal((const uint8_t *)overflow,
            (const uint8_t *)on_disk, sizeof(overflow))) return 0;
    uint32_t h = wa_slot_file('I', loaded_page, 0x22u), written = 0;
    if (!h) h = wa_slot_file('I', loaded_page, 0x12u);
    if (!h) return -1;
    int rc = G->fs_write(h, overflow, sizeof(overflow), &written);
    G->fs_close(h);
    if (rc || written != sizeof(overflow)) return -1;
    wa_memcpy(on_disk, overflow, sizeof(overflow));
    return 0;
}

static wa_chat_t *wa_chat_at(unsigned slot) {
    if (slot < WA_MAX_CHATS) return &db.chats[slot];
    unsigned index = slot - WA_MAX_CHATS, page = index / WA_PAGE_SIZE;
    if (loaded_page != (int)page) {
        if (wa_flush_page() < 0) goto fail;
        if (slot >= db.chat_cnt && !(index % WA_PAGE_SIZE)) {
            wa_memset(on_disk, 0, sizeof(on_disk));
        } else {
            uint32_t h = wa_slot_file('I', page, 0x31u), got = 0;
            if (!h) goto fail;
            unsigned rc = G->fs_read(h, on_disk, sizeof(on_disk), &got);
            G->fs_close(h);
            if (rc || got != sizeof(on_disk)) goto fail;
        }
        wa_memcpy(overflow, on_disk, sizeof(overflow));
        for (unsigned i = 0; i < WA_PAGE_SIZE; i++) {
            if (overflow[i].msg_cnt > WA_MAX_MSGS) overflow[i].msg_cnt = 0;
            overflow[i].jid[sizeof(overflow[i].jid)-1] = 0;
            overflow[i].name[sizeof(overflow[i].name)-1] = 0;
            overflow[i].preview[sizeof(overflow[i].preview)-1] = 0;
        }
        loaded_page = (int)page;
    }
    return &overflow[index % WA_PAGE_SIZE];
fail:
    catalog_error = 1;
    wa_memset(&failed_chat, 0, sizeof(failed_chat));
    return &failed_chat;
}

/* Expand n old 130-byte records stored at the start of msgs, in place. */
static void wa_msgs_upgrade_v1(wa_msg_t *msgs, unsigned n) {
    for (int i = (int)n - 1; i >= 0; i--) {
        wa_msg_v1_t old;
        wa_memcpy(&old, (uint8_t *)msgs + (unsigned)i * sizeof(wa_msg_v1_t), sizeof(old));
        wa_msg_t *m = &msgs[i];
        m->out = old.out; m->media = old.media;
        wa_memset(m->text, 0, sizeof(m->text));
        wa_memcpy(m->text, old.text, sizeof(old.text));
        m->text[sizeof(old.text) - 1] = 0;
        wa_memcpy(m->audio_path, old.audio_path, sizeof(m->audio_path));
    }
}

static int wa_messages_save(unsigned slot) {
    uint32_t h = wa_slot_file('M', slot, 0x22u);
    if (!h) h = wa_slot_file('M', slot, 0x12u);
    if (!h) return -1;
    uint32_t written = 0;
    uint32_t rc = G->fs_write(h, wa_messages, sizeof(wa_messages), &written);
    G->fs_close(h);
    return rc == 0 && written == sizeof(wa_messages) ? 0 : -1;
}

static void wa_messages_load(unsigned slot) {
    if (wa_message_slot == (int)slot) return;
    wa_message_slot = (int)slot;
    wa_memset(wa_messages, 0, sizeof(wa_messages));
    if (!wa_chat_at(slot)->msg_cnt) return;
    uint32_t h = wa_slot_file('M', slot, 0x31u), got = 0;
    if (!h) {
        wa_chat_at(slot)->msg_cnt = 0;
        return;
    }
    uint32_t rc = G->fs_read(h, wa_messages, sizeof(wa_messages), &got);
    G->fs_close(h);
    if (!rc && got == WA_LEGACY_MSGS * sizeof(wa_msg_v1_t)) {
        wa_msgs_upgrade_v1(wa_messages, WA_LEGACY_MSGS);   /* file of the old version */
        return;
    }
    /* 16-record files of v404 and older: same records, fewer of them */
    if (!rc && got == WA_LEGACY_MSGS * sizeof(wa_msg_t)) {
        if (wa_chat_at(slot)->msg_cnt > WA_LEGACY_MSGS) wa_chat_at(slot)->msg_cnt = WA_LEGACY_MSGS;
        return;
    }
    if (rc || got != sizeof(wa_messages)) wa_chat_at(slot)->msg_cnt = 0;
}

static int wa_db_save(void);

static void wa_db_load(void) {
    loaded_page = -1;
    catalog_error = 0;
    wa_memset(&db, 0, sizeof(db));
    db.magic = WA_DB_MAGIC;
    wa_message_slot = -1;
    uint16_t p[40];
    to_u16("D:\\Z1010\\WA_IDX.DAT", p, 40);
    uint32_t h = G->fs_open(p, 0x31u), got = 0;
    if (h) {
        uint32_t rc = G->fs_read(h, &db, sizeof(db), &got);
        G->fs_close(h);
        if (!rc && got == sizeof(db) && db.magic == WA_DB_MAGIC &&
            db.chat_cnt < WA_SLOT_LIMIT) {
            for (uint32_t i = 0; i < db.chat_cnt && i < WA_MAX_CHATS; i++)
                if (wa_chat_at(i)->msg_cnt > WA_MAX_MSGS) wa_chat_at(i)->msg_cnt = 0;
            return;
        }
        wa_memset(&db, 0, sizeof(db));
        db.magic = WA_DB_MAGIC;
    }

    to_u16("D:\\Z1010\\WA_MSGS.DAT", p, 40);
    h = G->fs_open(p, 0x31u);
    if (!h) return;
    uint32_t info[2];
    if (G->fs_read(h, info, sizeof(info), &got) == 0 && got == sizeof(info) &&
        info[0] == WA_LEGACY_MAGIC && info[1] <= WA_LEGACY_CHATS) {
        static wa_legacy_chat_t old;
        for (unsigned i = 0; i < info[1]; i++) {
            if (G->fs_read(h, &old, sizeof(old), &got) || got != sizeof(old)) break;
            wa_chat_t *chat = &(*wa_chat_at(db.chat_cnt));
            wa_memcpy(chat->jid, old.jid, sizeof(chat->jid));
            wa_memcpy(chat->name, old.name, sizeof(chat->name));
            chat->unread = old.unread;
            if (old.msg_cnt && old.msg_cnt <= WA_LEGACY_MSGS) {
                wa_memset(wa_messages, 0, sizeof(wa_messages));
                wa_memcpy(wa_messages, old.msgs, sizeof(old.msgs));
                wa_msgs_upgrade_v1(wa_messages, WA_LEGACY_MSGS);
                if (wa_messages_save(db.chat_cnt) < 0) break;
                chat->msg_cnt = old.msg_cnt;
                wa_strlcpy(chat->preview, old.msgs[old.msg_cnt - 1].text, sizeof(chat->preview));
            }
            db.chat_cnt++;
        }
        if (db.chat_cnt == info[1]) wa_db_save();
    }
    G->fs_close(h);
}
static int wa_db_save(void) {
    if (catalog_error || wa_flush_page() < 0) return -1;
    uint16_t p[40]; to_u16("D:\\Z1010\\WA_IDX.DAT", p, 40);
    uint32_t h = G->fs_open(p, 0x22u);
    if (!h) h = G->fs_open(p, 0x12u);
    if (!h) return -1;
    db.magic = WA_DB_MAGIC;
    uint32_t wr = 0, rc = G->fs_write(h, &db, sizeof(db), &wr);
    G->fs_close(h);
    return !rc && wr == sizeof(db) ? 0 : -1;
}

static void wa_jid_to_phone(const char *jid, char *phone, int cap) {
    if (cap <= 0) return;
    phone[0] = 0;
    const char *domain = jid;
    while (*domain && *domain != '@') domain++;
    if (!wa_streq(domain, "@s.whatsapp.net") && !wa_streq(domain, "@c.us")) return;
    int p = 0;
    if (cap > 1) phone[p++] = '+';
    for (int i = 0; jid && jid[i] && jid[i] != '@' && jid[i] != ':' && p + 1 < cap; i++) {
        if (jid[i] >= '0' && jid[i] <= '9') phone[p++] = jid[i];
    }
    if (p <= 1) p = 0;
    phone[p] = '\0';
}

static void wa_display_phone(const char *jid, char *phone, int cap);

static void wa_resolve_chat_name(wa_chat_t *ch) {
    char ph[24], pb_name[22];
    wa_display_phone(ch->jid, ph, sizeof(ph));
    if (ph[0] && G->abi_version >= 4u && G->contact_lookup && G->contact_lookup(ph, pb_name, sizeof(pb_name))) {
        wa_strlcpy(ch->name, pb_name, sizeof(ch->name));
    } else if (!ch->name[0] || wa_streq(ch->name, ch->jid)) {
        wa_strlcpy(ch->name, ph[0] ? ph : ch->jid, sizeof(ch->name));
    }
}

/* History callbacks often process the same conversation consecutively.
 * Check the JID on every hit, including after a catalog reload. */
static unsigned wa_recent_slot;
static int wa_find_chat(const char *jid) {
    if (wa_recent_slot < db.chat_cnt && wa_streq(wa_chat_at(wa_recent_slot)->jid, jid))
        return (int)wa_recent_slot;
    for (unsigned i = 0; i < db.chat_cnt; i++) {
        if (wa_streq(wa_chat_at(i)->jid, jid)) {
            wa_recent_slot = i;
            return (int)i;
        }
    }
    return -1;
}

static int wa_db_find_or_add_chat(const char *jid, const char *name) {
    int i = wa_find_chat(jid);
    if (i >= 0) {
        wa_chat_t *chat = wa_chat_at((unsigned)i);
        char phone[24];
        wa_display_phone(jid, phone, sizeof(phone));
        if (name && name[0] && !wa_streq(name, jid) &&
            (wa_streq(chat->name, jid) || wa_streq(chat->name, phone)))
            wa_strlcpy(chat->name, name, sizeof(chat->name));
        wa_resolve_chat_name(chat);
        return i;
    }
    int idx = (int)db.chat_cnt;
    if (catalog_error || db.chat_cnt >= WA_SLOT_LIMIT - 1 || wa_chat_at(idx) == &failed_chat) return -1;
    db.chat_cnt++;
    wa_memset(&(*wa_chat_at(idx)), 0, sizeof(wa_chat_t));
    wa_strlcpy(wa_chat_at(idx)->jid, jid, sizeof(wa_chat_at(idx)->jid));
    wa_strlcpy(wa_chat_at(idx)->name, (name && name[0]) ? name : jid, sizeof(wa_chat_at(idx)->name));
    wa_resolve_chat_name(wa_chat_at(idx));
    wa_recent_slot = (unsigned)idx;
    return idx;
}

static int wa_db_add_msg_ex(int ci, uint8_t out, uint8_t media, const char *text, const char *apath) {
    if (ci < 0 || ci >= (int)db.chat_cnt) return -1;
    wa_chat_t *ch = &(*wa_chat_at(ci));
    wa_messages_load((unsigned)ci);
    uint8_t previous_count = ch->msg_cnt;
    if (ch->msg_cnt >= WA_MAX_MSGS) {
        for (int i = 1; i < WA_MAX_MSGS; i++) wa_messages[i - 1] = wa_messages[i];
        ch->msg_cnt = WA_MAX_MSGS - 1;
    }
    wa_msg_t *m = &wa_messages[ch->msg_cnt++];
    m->out = out; m->media = media;
    wa_strlcpy(m->text, text, sizeof(m->text));
    wa_strlcpy(m->audio_path, apath ? apath : "", sizeof(m->audio_path));
    if (wa_messages_save((unsigned)ci) < 0) {
        ch->msg_cnt = previous_count;
        wa_message_slot = -1;
        return -1;
    }
    wa_strlcpy(ch->preview, text, sizeof(ch->preview));
    if (!out && ch->unread < 99u) ch->unread++;
    return wa_db_save();
}

static int wa_db_add_msg(int ci, uint8_t out, uint8_t media, const char *text) {
    return wa_db_add_msg_ex(ci, out, media, text, "");
}

static void wa_save_chat_to_phonebook(const wa_chat_t *ch) {
    if (G->abi_version < 4u || !G->contact_add) {
        G->popup_message("Rubrica", "Aggiorna il firmware", "", 1);
        return;
    }
    char ph[24];
    wa_display_phone(ch->jid, ph, sizeof(ph));
    if (!ph[0]) { G->popup_message("Rubrica", "Numero non disponibile", "", 1); return; }
    char cname[20];
    wa_strlcpy(cname, ch->name, sizeof(cname));
    int ok = (G->abi_version >= 13u && G->text_input_ex) ? G->text_input_ex("Nome contatto", cname, sizeof(cname), 0, 1)
                                                          : G->text_input("Nome contatto", cname, sizeof(cname), 0);
    if (!ok || !cname[0]) return;
    int rc = G->contact_add(cname, ph);
    if (rc == 0) G->popup_message("Rubrica", "Contatto salvato!", ph, 0);
    else if (rc == 1) G->popup_message("Rubrica", "Gia' in rubrica", ph, 0);
    else G->popup_message("Rubrica", "Impossibile salvare", "", 1);
}

static void wa_banner(const char *l1, const char *l2);
static void wa_softkeys(const char *l, const char *r);
static uint32_t wa_wait_key(void);
static int wa_choice_list(const char *title, const char *const *items, int cnt);
static int wa_ensure_online(void);
static void wa_flush_message_ack(void);
static void wa_download_all_avatars(int show_popup);

/* Messages longer than wa_msg_t.text keep their full text in
 * D:\Z1010\T<8 hex>.TXT (name from the message id); the record stores
 * the path in audio_path (unused for text messages). */
static int wa_save_long_text(const uint8_t *id, uint32_t id_len,
                             const uint8_t *text, uint32_t len, char *path_out, uint32_t cap) {
    if (!id || !id_len || !len || cap < 24) return -1;
    uint8_t digest[32];
    wa_sha256_t sha; wa_sha256_init(&sha); wa_sha256_upd(&sha, id, id_len); wa_sha256_fin(&sha, digest);
    static const char hex[] = "0123456789ABCDEF";
    char path[] = "D:\\Z1010\\T00000000.TXT";
    for (int i = 0; i < 4; i++) { path[10 + i * 2] = hex[digest[i] >> 4]; path[11 + i * 2] = hex[digest[i] & 15]; }
    uint16_t wide[32]; to_u16(path, wide, 32);
    uint32_t h = G->fs_open(wide, 0x22u);
    if (!h) h = G->fs_open(wide, 0x12u);
    if (!h) return -1;
    uint32_t written = 0;
    uint32_t rc = G->fs_write(h, text, len, &written);
    G->fs_close(h);
    if (rc || written != len) return -1;
    wa_strlcpy(path_out, path, cap);
    return 0;
}

/* One 16 KB buffer, used at different times: the decrypted Signal message
 * while a frame is processed, and the reader for long texts in the UI. */
static union { uint8_t plain[16384]; char text[16384]; } wa_bigbuf;
#define wa_long_text (wa_bigbuf.text)
static const char *wa_load_long_text(const char *path, const char *fallback) {
    uint16_t wide[32]; to_u16(path, wide, 32);
    uint32_t h = G->fs_open(wide, 0x31u), got = 0;
    if (!h) return fallback;
    uint32_t rc = G->fs_read(h, wa_long_text, sizeof(wa_long_text) - 1, &got);
    G->fs_close(h);
    if (rc || !got) return fallback;
    wa_long_text[got] = 0;
    return wa_long_text;
}

/* Full-screen reader for a long message: word wrap, Up/Down to scroll. */
static void wa_show_full_text(const char *title, const char *text) {
    enum { MAXCOLS = 96, ROWS = 14, MAXL = 640 }; /* 16 KB / 27+ columns */
    unsigned COLS = (unsigned)(WW - 24) / 8u;
    if (COLS > MAXCOLS) COLS = MAXCOLS;
    static unsigned starts[MAXL], lens[MAXL];
    unsigned nlines = 0, pos = 0, len = wa_strlen(text);
    while (pos < len && nlines < MAXL) {
        unsigned n = len - pos;
        if (n > COLS) {
            n = COLS;
            unsigned cut = n;
            while (cut > 0 && text[pos + cut] != ' ') cut--;
            if (cut > COLS / 2) n = cut;
            while (n > 1 && ((uint8_t)text[pos + n] & 0xC0u) == 0x80u) n--; /* keep UTF-8 whole */
        }
        unsigned nl = 0;
        while (nl < n && text[pos + nl] != '\n') nl++;
        if (nl < n) n = nl;
        starts[nlines] = pos; lens[nlines] = n; nlines++;
        pos += n;
        while (pos < len && (text[pos] == ' ' || text[pos] == '\n')) pos++;
    }
    unsigned top = 0;
    while (1) {
        G->clear(COL_WHITE);
        G->rect(0, 0, WW - 0, 30, COL_WA_GREEN);
        G->draw_text(8, 7, title, COL_WHITE, 1);
        for (unsigned r = 0; r < ROWS && top + r < nlines; r++) {
            char line[MAXCOLS + 1];
            unsigned n = lens[top + r];
            wa_memcpy(line, text + starts[top + r], n); line[n] = 0;
            G->draw_text(8, 38 + (int)r * 17, line, COL_BLACK, 1);
        }
        if (nlines > ROWS) {
            G->rect(WW - 7, 36, 4, 238, COL_LGRAY);
            int th = 238 * ROWS / (int)nlines;
            int ty = 36 + (238 - th) * (int)top / (int)(nlines - ROWS);
            G->rect(WW - 7, ty, 4, th, COL_WA_GREEN);
        }
        wa_softkeys("", "Indietro");
        G->present();
        uint32_t k = wa_wait_key();
        if (k == KEY_UP && top > 0) top--;
        else if (k == KEY_DOWN && top + ROWS < nlines) top++;
        else if (k == KEY_LEFT) top = top > ROWS ? top - ROWS : 0;          /* page up */
        else if (k == KEY_RIGHT) { if (nlines > ROWS) { top += ROWS; if (top + ROWS > nlines) top = nlines - ROWS; } }
        else if (k != KEY_UP && k != KEY_DOWN) break;
    }
}

static void wa_fmt_mmss(uint32_t sec, char out[6]) {
    if (sec > 5999u) sec = 5999u;
    uint32_t m = sec / 60u, s = sec % 60u;
    out[0] = (char)('0' + (m / 10u) % 10u);
    out[1] = (char)('0' + m % 10u);
    out[2] = ':';
    out[3] = (char)('0' + (s / 10u) % 10u);
    out[4] = (char)('0' + s % 10u);
    out[5] = 0;
}

static uint32_t wa_audio_est_duration_sec(const char *path_ascii) {
    uint16_t up[56]; to_u16(path_ascii, up, 56);
    uint32_t h = G->fs_open(up, 0x31u);
    if (!h) return 0u;
    uint8_t hdr[44]; uint32_t got = 0;
    uint32_t rc = G->fs_read(h, hdr, sizeof(hdr), &got);
    G->fs_close(h);
    if (!rc && got == 44 && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F') {
        uint32_t br = (uint32_t)hdr[28] | ((uint32_t)hdr[29] << 8) |
                      ((uint32_t)hdr[30] << 16) | ((uint32_t)hdr[31] << 24);
        uint32_t ds = (uint32_t)hdr[40] | ((uint32_t)hdr[41] << 8) |
                      ((uint32_t)hdr[42] << 16) | ((uint32_t)hdr[43] << 24);
        if (br > 0u) return (ds + br - 1u) / br;
    }
    return 0u;
}

static void wa_play_audio_file(const char *path_ascii, const char *title) {
    if (G->abi_version < 3u || !G->audio_play_start || !G->audio_play_stop) {
        G->popup_message("Audio", "Aggiorna il firmware", "", 1);
        return;
    }
    uint16_t up[56]; to_u16(path_ascii, up, 56);
    uint32_t total_sec = wa_audio_est_duration_sec(path_ascii);
    uint32_t vol = 7u;
    void *ph = G->audio_play_start(up, vol);
    if (!ph) { G->popup_message("Audio", "File vocale non trovato", "", 1); return; }
    uint32_t t_start = G->get_tick(), last_draw = 0u, frame = 0u;
    int playing = 1;
    while (1) {
        uint32_t now = G->get_tick();
        uint32_t elap_ms = playing ? (now - t_start) : (total_sec * 1000u);
        uint32_t elap_sec = elap_ms / 1000u;
        if (playing && total_sec > 0u && elap_sec >= total_sec + 1u) {
            G->audio_play_stop(ph);
            ph = 0;
            playing = 0;
            elap_sec = total_sec;
            last_draw = 0u;
        }
        if (last_draw == 0u || (now - last_draw) >= 150u) {
            last_draw = now | 1u;
            frame++;
            G->clear(COL_WA_BG);
            G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
            G->draw_text(10, 8, title && title[0] ? title : "Vocale WhatsApp", COL_WHITE, 1);

            /* Card player audio stile WhatsApp */
            G->rect(12, 56, WW - 24, 174, COL_WHITE);
            G->rect(12, 56, WW - 24, 2, COL_WA_LIGHT);
            G->rect(12, 228, WW - 24, 2, COL_LGRAY);

            G->draw_text(24, 68, playing ? "In riproduzione..." : "Riproduzione terminata",
                         playing ? COL_WA_GREEN : COL_GRAY, 1);

            /* Barre waveform animate (16 barre) */
            for (int b = 0; b < 16; b++) {
                static const uint8_t base_h[16] = {10,18,28,20,34,42,26,38,44,30,22,36,28,18,24,12};
                int bh = playing ? (int)((base_h[(b + (int)frame) & 15] * 3 + 12) / 4) : 6;
                int bx = 26 + b * 12;
                int by = 148 - bh / 2;
                G->rect(bx, by, 7, bh, playing ? COL_WA_LIGHT : COL_LGRAY);
            }

            /* Barra di avanzamento */
            G->rect(24, 176, 192, 6, COL_LGRAY);
            int fill = 0;
            if (total_sec > 0u) {
                fill = (int)((elap_ms * 192u) / (total_sec * 1000u));
                if (fill > 192) fill = 192;
            } else if (playing) {
                fill = (int)((frame * 12u) % 192u);
            }
            if (fill > 0) G->rect(24, 176, fill, 6, COL_WA_GREEN);

            /* Timer MM:SS / MM:SS + Volume */
            char tbuf[18];
            wa_fmt_mmss(elap_sec, tbuf);
            if (total_sec > 0u) {
                tbuf[5] = ' '; tbuf[6] = '/'; tbuf[7] = ' ';
                wa_fmt_mmss(total_sec, tbuf + 8);
            }
            G->draw_text(24, 192, tbuf, COL_BLACK, 1);

            char vbuf[10] = {'V','o','l',' ',(char)('0' + vol),'/','9',0};
            G->draw_text(WW - 86, 192, vbuf, COL_GRAY, 1);
            G->draw_text(24, 210, "Su/Giu: Vol   OK: Riascolta", COL_GRAY, 1);

            wa_softkeys(playing ? "Ferma" : "Riascolta", "Indietro");
            G->present();
        }
        uint32_t k = G->poll_key();
        if (k == 0u) continue;
        if (k == KEY_SOFTR || k == KEY_CALL) break;
        if (k == KEY_OK || k == KEY_SOFTL) {
            if (playing) {
                if (ph) { G->audio_play_stop(ph); ph = 0; }
                playing = 0;
            } else {
                ph = G->audio_play_start(up, vol);
                if (ph) { playing = 1; t_start = G->get_tick(); }
            }
            last_draw = 0u;
        } else if (k == KEY_UP && vol < 9u) {
            vol++;
            if (playing && ph) {
                G->audio_play_stop(ph);
                ph = G->audio_play_start(up, vol);
                t_start = G->get_tick();
            }
            last_draw = 0u;
        } else if (k == KEY_DOWN && vol > 1u) {
            vol--;
            if (playing && ph) {
                G->audio_play_stop(ph);
                ph = G->audio_play_start(up, vol);
                t_start = G->get_tick();
            }
            last_draw = 0u;
        }
    }
    if (ph) G->audio_play_stop(ph);
}

static int wa_is_group_jid(const char *jid);
static int wa_send_media(unsigned slot, uint32_t plain_len, int audio, uint32_t seconds);
static uint8_t wa_tx_jpg[262144] __attribute__((aligned(8)));

/* Old path (firmware without Opus): AMR recording kept on the phone only. */
static void wa_record_local_voice(int ci) {
    uint16_t rec_u16[56]; rec_u16[0] = 0;
    void *rh = G->audio_rec_start(rec_u16, 56);
    if (!rh) { G->popup_message("Microfono", "Impossibile avviare REC", "", 1); return; }
    uint32_t t0 = G->get_tick();
    while (1) {
        uint32_t sec = (G->get_tick() - t0) / 1000u;
        char sb[8]; wa_fmt_mmss(sec, sb);
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, "Vocale (solo telefono)", COL_WHITE, 1);
        G->rect(14, 100, WW - 28, 96, COL_WHITE);
        G->draw_text(80, 122, sb, RGB565(0xC8, 0x18, 0x18), 2);
        G->draw_text(26, 162, "Parla nel microfono...", COL_GRAY, 1);
        wa_softkeys("Fine", "Annulla");
        G->present();
        uint32_t k = G->poll_key();
        if (k == KEY_SOFTR || k == KEY_CALL) { G->audio_rec_stop(rh); return; }
        if (k == KEY_SOFTL || k == KEY_OK || sec >= 60u) break;
        G->sleep_ms(120u);
    }
    G->audio_rec_stop(rh);
    char apath[48]; int ai = 0;
    while (rec_u16[ai] && ai + 1 < (int)sizeof(apath)) { apath[ai] = (char)(rec_u16[ai] & 0x7Fu); ai++; }
    apath[ai] = '\0';
    if (!apath[0]) { G->popup_message("Vocale", "Registrazione vuota", "", 1); return; }
    wa_db_add_msg_ex(ci, 1u, 1u, "Vocale (solo telefono)", apath);
    G->popup_message("Vocale", "Salvato sul telefono", "Serve il firmware con Opus", 0);
}

/* v405: record a WhatsApp voice note. Live microphone PCM (8 kHz) -> DC removal
 * and gain -> Opus 20 ms frames -> Ogg in wa_tx_jpg, also saved as
 * D:\Z1010\VNOTEnnn.OGG to listen again. Returns the Ogg size (0 = cancelled). */
#define WA_VN_MAX_SEC 120u
static uint32_t wa_record_voice_ogg(uint32_t *seconds, char ogg_path[48]) {
    *seconds = 0; ogg_path[0] = 0;
    if (G->mic_pcm_start() < 0) { G->popup_message("Microfono", "Microfono occupato", "", 1); return 0; }
    (void)G->opus_8k_begin();
    static wa_oggw_t ogg;
    wa_oggw_begin(&ogg, wa_tx_jpg, sizeof(wa_tx_jpg), G->get_tick() ^ 0x5A17u, 312u, 8000u);
    static int16_t frame[160], chunk[160];
    static uint8_t packet[400];
    int fill = 0, peak = 0;
    int32_t dc = 0;
    uint32_t frames = 0, last_ui = 0;
    uint32_t t0 = G->get_tick();
    int done = 0, cancelled = 0;
    while (!done) {
        int got = G->mic_pcm_read(chunk, 160);
        for (int i = 0; i < got; i++) {
            int32_t x = chunk[i];
            dc += (x * 256 - dc) >> 9;                     /* slow DC estimate (x256) */
            int32_t y = (x - (dc >> 8)) * 4;               /* raw level is about -40 dBFS */
            if (y > 24000) y = 24000 + (y - 24000) / 8;    /* soft limit */
            if (y < -24000) y = -24000 + (y + 24000) / 8;
            if (y > 32767) y = 32767;
            if (y < -32768) y = -32768;
            frame[fill++] = (int16_t)y;
            int a = y < 0 ? -y : y;
            if (a > peak) peak = a;
            if (fill == 160) {
                int len = G->opus_8k_encode(frame, 160, packet, sizeof(packet));
                if (len > 0) {
                    frames++;
                    /* granule = 48 kHz samples decoded so far, pre-skip included */
                    wa_oggw_packet(&ogg, packet, (uint32_t)len, (uint64_t)frames * 960u);
                }
                fill = 0;
            }
        }
        uint32_t now = G->get_tick();
        if (ogg.error || ogg.pos + 4096u > ogg.cap || now - t0 >= WA_VN_MAX_SEC * 1000u) done = 1;
        if (now - last_ui >= 200u || done) {
            last_ui = now;
            char sb[8]; wa_fmt_mmss((now - t0) / 1000u, sb);
            G->clear(COL_WA_BG);
            G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
            G->draw_text(10, 8, "Vocale WhatsApp", COL_WHITE, 1);
            G->rect(14, 96, WW - 28, 110, COL_WHITE);
            G->rect(24, 108, 10, 10, RGB565(0xC8, 0x18, 0x18));
            G->draw_text(42, 104, "REC", RGB565(0xC8, 0x18, 0x18), 1);
            G->draw_text(80, 124, sb, COL_BLACK, 2);
            int bar = peak * 190 / 32768; if (bar > 190) bar = 190;
            G->rect(24, 170, 190, 10, COL_LGRAY);
            G->rect(24, 170, bar, 10, COL_WA_LIGHT);
            peak = peak * 3 / 4;
            G->draw_text(24, 186, "Parla nel microfono...", COL_GRAY, 1);
            wa_softkeys("Fine", "Annulla");
            G->present();
        }
        uint32_t k = G->poll_key();
        if (k == KEY_SOFTR || k == KEY_CALL) { cancelled = 1; done = 1; }
        else if (k == KEY_SOFTL || k == KEY_OK) done = 1;
        if (!got) G->sleep_ms(10u);
    }
    G->mic_pcm_stop();
    wa_oggw_end(&ogg);
    if (cancelled || ogg.error || frames < 10u) return 0;
    *seconds = (frames * 20u + 500u) / 1000u;
    char name[] = "D:\\Z1010\\VN000000.OGG";   /* 6 digits from the clock */
    uint32_t n = G->get_unix_time ? G->get_unix_time() : G->get_tick();
    for (int i = 16; i >= 11; i--) { name[i] = (char)('0' + n % 10u); n /= 10u; }
    uint16_t wide[32]; to_u16(name, wide, 32);
    uint32_t f = G->fs_open(wide, 0x22u), wr = 0;
    if (!f) f = G->fs_open(wide, 0x12u);
    if (f) {
        uint32_t rc = G->fs_write(f, wa_tx_jpg, ogg.pos, &wr);
        G->fs_close(f);
        if (!rc && wr == ogg.pos) wa_strlcpy(ogg_path, name, 48);
    }
    return ogg.pos;
}

static int wa_ogg_to_wav(const uint8_t *bytes, uint32_t size);
/* Our own voice notes (.OGG on D:): decode to WAV and play. */
static void wa_play_local_ogg(const char *path, const char *title) {
    uint16_t wide[32]; to_u16(path, wide, 32);
    uint32_t h = G->fs_open(wide, 0x31u), got = 0;
    if (!h) { G->popup_message("Vocale", "File non trovato", path, 1); return; }
    uint32_t rc = G->fs_read(h, wa_tx_jpg, sizeof(wa_tx_jpg), &got);
    G->fs_close(h);
    if (rc || got < 64u) { G->popup_message("Vocale", "File vuoto", "", 1); return; }
    wa_banner("Vocale", "Decodifica OGG/Opus...");
    if (wa_ogg_to_wav(wa_tx_jpg, got) == 0) wa_play_audio_file("D:\\Z1010\\WA_OPUS.WAV", title);
    else G->popup_message("Vocale", "Decodifica non riuscita", "", 1);
}

static void wa_record_and_send_voice(int ci) {
    if (G->abi_version < 3u || !G->audio_rec_start || !G->audio_rec_stop) {
        G->popup_message("Audio", "Aggiorna il firmware", "", 1);
        return;
    }
    if (G->abi_version < 15u || !G->mic_pcm_start || !G->opus_8k_begin || !G->opus_8k_encode) {
        wa_record_local_voice(ci);
        return;
    }
    while (1) {
        uint32_t seconds = 0;
        char wav[48];   /* the .OGG copy */
        uint32_t len = wa_record_voice_ogg(&seconds, wav);
        if (!len) return;
        char label[24]; wa_strlcpy(label, "Vocale ", sizeof(label));
        char t[8]; wa_fmt_mmss(seconds, t);
        uint32_t l = wa_strlen(label);
        for (const char *p = t[0] == '0' ? t + 1 : t; *p && l + 1 < sizeof(label); p++) label[l++] = *p;
        label[l] = 0;
        static const char *const act[4] = {"Invia", "Riascolta", "Registra di nuovo", "Annulla"};
        int c;
        while ((c = wa_choice_list(label, act, 4)) == 1)
            if (wav[0]) wa_play_local_ogg(wav, "Anteprima vocale");
            else if (!wa_ogg_to_wav(wa_tx_jpg, len)) wa_play_audio_file("D:\\Z1010\\WA_OPUS.WAV", "Anteprima vocale");
        if (c == 2) continue;
        if (c != 0) return;
        if (wa_is_group_jid(wa_chat_at((unsigned)ci)->jid)) {
            G->popup_message("Vocale", "Invio nei gruppi", "non ancora disponibile", 1);
            return;
        }
        wa_banner("Invio vocale...", wa_chat_at((unsigned)ci)->name);
        int sent = wa_send_media((unsigned)ci, len, 1, seconds);
        if (sent == 0) (void)wa_db_add_msg_ex(ci, 1u, 1u, label, wav);
        else G->popup_message("WhatsApp", sent == -2 ? "Sessione contatto assente" : "Upload vocale fallito", "", 1);
        return;
    }
}

static void wa_banner(const char *l1, const char *l2) {
    G->clear(COL_WA_BG);
    G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
    G->draw_text(10, 8, "WhatsApp", COL_WHITE, 1);
    G->rect(14, 108, WW - 28, 84, COL_WHITE);
    G->rect(14, 108, WW - 28, 2, COL_WA_LIGHT);
    G->rect(14, 190, WW - 28, 2, COL_WA_LIGHT);
    G->draw_text(22, 128, l1, COL_BLACK, 1);
    if (l2 && l2[0]) G->draw_text(22, 156, l2, COL_GRAY, 1);
    G->present();
}

static void wa_softkeys(const char *l, const char *r) {
    G->rect(0, 294, WW - 0, 26, COL_WHITE);
    G->rect(0, 294, WW - 0, 1, COL_LGRAY);
    if (l && l[0]) G->draw_text(8, 299, l, COL_WA_GREEN, 1);
    if (r && r[0]) G->draw_text(WW - 86, 299, r, COL_WA_GREEN, 1);
}

static uint32_t wa_wait_key(void) {
    uint32_t k = 0; while ((k = G->poll_key()) == 0) G->sleep_ms(15u); return k;
}

static int wa_choice_list(const char *title, const char *const *items, int cnt) {
    int sel = 0, top = 0;
    const int rows = 5;   /* v406: the list scrolls (menus now have up to 11 items) */
    while (1) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, title, COL_WHITE, 1);
        for (int r = 0; r < rows && top + r < cnt; r++) {
            int i = top + r, y = 44 + r * 48;
            G->rect(10, y, WW - 24, 42, i == sel ? COL_WA_SEL : COL_WHITE);
            G->rect(10, y, WW - 24, 1, i == sel ? COL_WA_GREEN : COL_LGRAY);
            G->draw_text(18, y + 13, items[i], COL_BLACK, 1);
        }
        if (cnt > rows) {   /* scroll bar */
            int h = 238 * rows / cnt, yb = 44 + (238 - h) * top / (cnt - rows);
            G->rect(WW - 10, 44, 4, 238, COL_LGRAY);
            G->rect(WW - 10, yb, 4, h, COL_WA_GREEN);
        }
        wa_softkeys("OK", "Indietro");
        G->present();
        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR || k == KEY_CALL) return -1;
        if (k == KEY_UP) sel = (sel + cnt - 1) % cnt;
        else if (k == KEY_DOWN) sel = (sel + 1) % cnt;
        else if (k == KEY_OK || k == KEY_SOFTL) return sel;
    }
}

static int wa_confirm(const char *msg) {
    G->clear(COL_WA_BG);
    G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
    G->draw_text(10, 8, "WhatsApp", COL_WHITE, 1);
    G->rect(14, 108, WW - 28, 84, COL_WHITE);
    G->draw_text(22, 138, msg, COL_BLACK, 1);
    wa_softkeys("Si", "No");
    G->present();
    while (1) {
        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTL || k == KEY_OK) return 1;
        if (k == KEY_SOFTR || k == KEY_CALL) return 0;
    }
}

static uint32_t wa_resolve_ip(void) {
    if (!G->net_ensure_pdp()) return 0u;
    if (g_wa_ip) return g_wa_ip;
    /* Usa IP anycast ufficiale web.whatsapp.com (157.240.231.60), evitando blocchi DNS su PDP 4G */
    g_wa_ip = (157u) | (240u << 8) | (231u << 16) | (60u << 24);
    return g_wa_ip;
}

static int wa_ensure_online(void) {
    if (g_online && wa.sock != -1 && wa.sock != 0) return 0;
    uint32_t ip = wa_resolve_ip();
    if (!ip) return -1;
    if (!G->is_bg_poll && !g_in_history_sync) wa_banner("Connessione WhatsApp...", wa.sess.my_user[0] ? wa.sess.my_user : "4G Noise_XX");
    int rc = wa_connect_logged_in(&wa, ip, 1055786375u);
    if (rc == 0) { g_online = 1; return 0; }
    zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
    return rc;
}

static void wa_draw_qr_screen(int big_zoom) {
    G->clear(COL_WHITE);
    /* Calcola scala con ampia zona bianca (quiet zone >= 4 moduli richiesta da WhatsApp!) */
    int sc = big_zoom ? (228 / g_qr.size) : (184 / g_qr.size);
    if (sc < 2) sc = 2;
    if (sc > 6) sc = 6;
    int qw = g_qr.size * sc;
    int ox = (WW - qw) / 2;
    int oy = (264 - qw) / 2 + 12;
    if (oy < 22) oy = 22;
    for (int y = 0; y < g_qr.size; y++)
        for (int x = 0; x < g_qr.size; x++)
            if (g_qr.modules[y * g_qr.size + x])
                G->rect(ox + x * sc, oy + y * sc, sc, sc, COL_BLACK);
    G->draw_text(14, 272, "Inquadra QR (Su/Giu zoom)", COL_WA_GREEN, 1);
    wa_softkeys("Attesa...", "Indietro");
    G->present();
}

static int run_wa_qr_login(void) {
    while (1) {
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, "WhatsApp - Collega", COL_WHITE, 1);
        G->rect(10, 44, WW - 20, 236, COL_WHITE);
        G->draw_text(18, 56, "TLS 1.3 + Noise_XX 4G", COL_WA_GREEN, 1);
        G->draw_text(18, 78, "web.whatsapp.com:443", COL_GRAY, 1);
        G->draw_text(18, 114, "Premi Genera QR e poi", COL_BLACK, 1);
        G->draw_text(18, 136, "inquadralo da WhatsApp", COL_BLACK, 1);
        G->draw_text(18, 158, "su smartphone:", COL_BLACK, 1);
        G->draw_text(18, 184, "Menu -> Dispositivi", COL_WA_GREEN, 1);
        G->draw_text(18, 206, "collegati -> Collega", COL_WA_GREEN, 1);
        wa_softkeys("Genera QR", "Esci");
        G->present();

        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR || k == KEY_CALL) return 0;
        if (k == KEY_SOFTL || k == KEY_OK) {
            wa_banner("Attivazione 4G...", "Risoluzione server WA");
            uint32_t ip = wa_resolve_ip();
            if (!ip) { G->popup_message("WhatsApp", "Rete dati 4G non pronta", "", 1); continue; }
            wa_banner("Handshake Noise_XX...", "Generazione chiavi XEdDSA");
            int rc = -8;
            for (unsigned attempt = 0; attempt < 3; attempt++) {
                rc = wa_connect_for_qr(&wa, ip, 1055786375u);
                if (rc == 0) break;
                zap_wa_close(wa.sock);
                wa.sock = -1;
                if (attempt < 2) G->sleep_ms(700u);
            }
            if (rc != 0) {
                G->popup_message("WhatsApp", "Connessione fallita", wa.last_err, 1);
                zap_wa_close(wa.sock); wa.sock = -1;
                continue;
            }
            wa_sess_save();
            if (z1010_qr_encode(&g_qr, (const uint8_t *)wa.qr_string, (int)wa_strlen(wa.qr_string)) != 0) {
                G->popup_message("WhatsApp", "Errore QR", "", 1);
                zap_wa_close(wa.sock); wa.sock = -1;
                continue;
            }
            int qr_zoom = 0;
            wa_draw_qr_screen(qr_zoom);
            /* Keep receiving while the QR is visible. Pair success can arrive
             * without any key press; the host test already follows this flow. */
            while (1) {
                uint32_t qk = G->poll_key();
                if (qk == KEY_SOFTR || qk == KEY_CALL) {
                    zap_wa_close(wa.sock); wa.sock = -1;
                    break;
                }
                if (qk == KEY_UP || qk == KEY_DOWN) {
                    qr_zoom ^= 1;
                    wa_draw_qr_screen(qr_zoom);
                    continue;
                }
                if (qk != KEY_SOFTL && qk != KEY_OK) G->sleep_ms(40u);

                wa_event_t ev;
                int qr_poll = wa_poll_frame(&wa, &ev);
                g_hist_postponed = 0; wa_flush_message_ack();
                if (qr_poll < 0) {
                    G->popup_message("WhatsApp", "Connessione QR chiusa", "Genera un nuovo QR", 1);
                    zap_wa_close(wa.sock); wa.sock = -1;
                    break;
                }
                if (ev.type == WA_EV_PAIR_SUCCESS || wa.sess.paired) {
                    wa_sess_save();
                    wa_banner("Abbinato! Accesso...", "Verifica risposta WhatsApp");
                    /* The pairing success is followed by the expected server
                     * restart. Reconnect and require an authenticated <success>.
                     */
                    wa_event_t ev2;
                    (void)wa_poll_frame(&wa, &ev2);
                    wa.pending_ack_id[0] = 0; /* socket is closed right after */
                    zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
                    G->sleep_ms(800u);
                    int lrc = wa_ensure_online();
                    if (lrc == 0) {
                        G->popup_message("WhatsApp", "Accesso riuscito!", wa.sess.my_user, 0);
                        return 1;
                    }
                    G->popup_message("WhatsApp", "Accesso non confermato", wa.last_err[0] ? wa.last_err : "Riprova piu' tardi", 1);
                    return 0;
                }
                if (ev.type == WA_EV_QR_REFRESH) {
                    if (z1010_qr_encode(&g_qr, (const uint8_t *)wa.qr_string, (int)wa_strlen(wa.qr_string)) == 0)
                        wa_draw_qr_screen(qr_zoom);
                }
            }
        }
    }
}

#define WA_HISTORY_NAMES 768

typedef struct {
    char jid[44], name[24], phone[24];
} wa_history_name_t;

static wa_history_name_t history_names[WA_HISTORY_NAMES];
static uint32_t history_name_count;
static uint8_t history_names_dirty;

static void wa_history_names_load(void) {
    history_name_count = 0;
    history_names_dirty = 0;
    uint16_t path[32];
    to_u16("D:\\Z1010\\WA_NAM2.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x31u);
    if (!h) return;
    uint32_t got = 0, count = 0;
    if (G->fs_read(h, &count, sizeof(count), &got) == 0 &&
        got == sizeof(count) && count <= WA_HISTORY_NAMES) {
        uint32_t bytes = count * sizeof(history_names[0]);
        if (G->fs_read(h, history_names, bytes, &got) == 0 && got == bytes)
            history_name_count = count;
    }
    G->fs_close(h);
    for (uint32_t i = 0; i < history_name_count; i++) {
        history_names[i].jid[sizeof(history_names[i].jid) - 1] = 0;
        history_names[i].name[sizeof(history_names[i].name) - 1] = 0;
        history_names[i].phone[sizeof(history_names[i].phone) - 1] = 0;
    }
}

static void wa_history_names_save(void) {
    if (!history_names_dirty) return;
    uint16_t path[32];
    to_u16("D:\\Z1010\\WA_NAM2.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x22u);
    if (!h) h = G->fs_open(path, 0x12u);
    if (!h) return;
    uint32_t written = 0;
    uint32_t bytes = history_name_count * sizeof(history_names[0]);
    if (G->fs_write(h, &history_name_count, sizeof(history_name_count), &written) == 0 &&
        written == sizeof(history_name_count) &&
        G->fs_write(h, history_names, bytes, &written) == 0 && written == bytes)
        history_names_dirty = 0;
    G->fs_close(h);
}

static wa_history_name_t *wa_history_name_for(const char *jid) {
    for (uint32_t i = 0; i < history_name_count; i++)
        if (wa_streq(history_names[i].jid, jid)) return &history_names[i];
    return 0;
}

static void wa_display_phone(const char *jid, char *phone, int cap) {
    wa_jid_to_phone(jid, phone, cap);
    if (!phone[0]) {
        wa_history_name_t *saved = wa_history_name_for(jid);
        if (saved) wa_strlcpy(phone, saved->phone, (uint32_t)cap);
    }
}

/* Chats may use the new @lid id while the push-name list uses the phone
 * JID (or the opposite): match them through the phone number too, and give
 * every chat still showing a number the name WhatsApp sent for it. */
static int wa_chat_shows_number(const wa_chat_t *ch, const char *phone) {
    return !ch->name[0] || wa_streq(ch->name, ch->jid) || (phone[0] && wa_streq(ch->name, phone));
}
static void wa_apply_history_names(void) {
    int changed = 0;
    for (uint32_t i = 0; i < db.chat_cnt; i++) {
        wa_chat_t *ch = wa_chat_at(i);
        char phone[24];
        wa_display_phone(ch->jid, phone, sizeof(phone));
        if (!wa_chat_shows_number(ch, phone)) continue;
        const char *found = 0;
        for (uint32_t n = 0; n < history_name_count && !found; n++) {
            wa_history_name_t *e = &history_names[n];
            if (!e->name[0]) continue;
            if (wa_streq(e->jid, ch->jid)) { found = e->name; break; }
            if (!phone[0]) continue;
            char ephone[24];
            wa_jid_to_phone(e->jid, ephone, sizeof(ephone));
            if ((ephone[0] && wa_streq(ephone, phone)) || (e->phone[0] && wa_streq(e->phone, phone)))
                found = e->name;
        }
        if (found) { wa_strlcpy(ch->name, found, sizeof(ch->name)); changed = 1; }
    }
    if (changed) (void)wa_db_save();
}

typedef struct {
    uint8_t owner[32], peer[32];
    wa_signal_receiver_t receive;
    uint8_t sender_ready, sender_peer_ratchet[32];
    wa_signal_sender_t sender;
} wa_contact_signal_t;

/* Only account-authenticated history can pin a contact key. A key change
 * invalidates the old chain. The account binding rejects data after re-pairing. */
static int wa_contact_signal_load_k(char kind, unsigned slot, wa_contact_signal_t *state) {
    wa_memset(state, 0, sizeof(*state));
    uint32_t h = wa_slot_file(kind, slot, 0x31u), got = 0;
    if (!h) return -1;
    uint32_t rc = G->fs_read(h, state, sizeof(*state), &got);
    G->fs_close(h);
    return !rc && (got == sizeof(*state) ||
        got == __builtin_offsetof(wa_contact_signal_t, sender_ready)) &&
        wa_signal_equal(state->owner, wa.sess.ident_pub, 32) ? 0 : -1;
}

static int wa_contact_signal_save_k(char kind, unsigned slot, const wa_contact_signal_t *state) {
    uint32_t h = wa_slot_file(kind, slot, 0x22u), written = 0;
    if (!h) h = wa_slot_file(kind, slot, 0x12u);
    if (!h) return -1;
    uint32_t rc = G->fs_write(h, state, sizeof(*state), &written);
    G->fs_close(h);
    return !rc && written == sizeof(*state) ? 0 : -1;
}

static int wa_contact_signal_load(unsigned slot, wa_contact_signal_t *state) {
    return wa_contact_signal_load_k('S', slot, state);
}
static int wa_contact_signal_save(unsigned slot, const wa_contact_signal_t *state) {
    return wa_contact_signal_save_k('S', slot, state);
}

/* ---- Groups: per-member Signal sessions and sender keys ----
 * A group member's device that has no chat of its own keeps its one-to-one
 * Signal state in a file named by a hash of its JID ('Q'); sender keys live
 * in 'K' files named by a hash of group + member device. */
static int wa_is_group_jid(const char *jid) {
    uint32_t n = wa_strlen(jid);
    return n > 5 && wa_streq(jid + n - 5, "@g.us");
}

static uint8_t g_status_event;   /* v406: the event being processed is a contact's status */

static unsigned wa_hash_slot(const char *a, const char *b) {
    uint32_t h = 2166136261u;
    for (const char *p = a; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    h ^= '|'; h *= 16777619u;
    for (const char *p = b; p && *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    /* six base-36 digits after the kind letter: 1000 .. 36^6-1 */
    return 1000u + h % (2176782336u - 1000u);
}

static int wa_sk_load(const char *group, const char *sender, wa_sk_record_t *rec) {
    uint32_t h = wa_slot_file('K', wa_hash_slot(group, sender), 0x31u), got = 0;
    int ok = 0;
    if (h) {
        ok = G->fs_read(h, rec, sizeof(*rec), &got) == 0 && got == sizeof(*rec) &&
             wa_sk_record_valid(rec, group, sender, wa.sess.ident_pub);
        G->fs_close(h);
    }
    if (!ok) wa_sk_record_init(rec, group, sender, wa.sess.ident_pub);
    return ok ? 0 : -1;
}

static int wa_sk_save(const wa_sk_record_t *rec) {
    unsigned slot = wa_hash_slot(rec->group, rec->sender);
    uint32_t h = wa_slot_file('K', slot, 0x22u), written = 0;
    if (!h) h = wa_slot_file('K', slot, 0x12u);
    if (!h) return -1;
    uint32_t rc = G->fs_write(h, rec, sizeof(*rec), &written);
    G->fs_close(h);
    return !rc && written == sizeof(*rec) ? 0 : -1;
}

static void wa_pin_contact(unsigned slot, const uint8_t *identity) {
    uint8_t nonzero = 0;
    for (unsigned i = 0; i < 32; i++) nonzero |= identity[i];
    if (!nonzero) return;
    wa_contact_signal_t state;
    if (wa_contact_signal_load(slot, &state) == 0 && wa_signal_equal(identity, state.peer, 32))
        goto done;
    wa_memset(&state, 0, sizeof(state));
    wa_memcpy(state.owner, wa.sess.ident_pub, 32);
    wa_memcpy(state.peer, identity, 32);
    (void)wa_contact_signal_save(slot, &state);
done:
    wa_signal_zero((uint8_t *)&state, sizeof(state));
}

static uint8_t (*wa_staged_identities)[32];

static void wa_store_history_chat(void *ctx, const char *jid, const char *name,
                                  const char *phone_jid, int name_only, const uint8_t *identity) {
    if (!ctx) return;
    char number[24];
    wa_jid_to_phone(phone_jid, number, sizeof(number));
    wa_history_name_t *saved = wa_history_name_for(jid);
    if ((name_only || number[0]) && !saved && history_name_count < WA_HISTORY_NAMES) {
        saved = &history_names[history_name_count++];
        wa_memset(saved, 0, sizeof(*saved));
        wa_strlcpy(saved->jid, jid, sizeof(saved->jid));
    }
    if (saved && number[0]) {
        wa_strlcpy(saved->phone, number, sizeof(saved->phone));
        history_names_dirty = 1;
    }
    if (name_only) {
        if (saved) {
            wa_strlcpy(saved->name, name, sizeof(saved->name));
            history_names_dirty = 1;
        }
        if (wa_find_chat(jid) >= 0) (void)wa_db_find_or_add_chat(jid, name);
    } else {
        int slot = wa_db_find_or_add_chat(jid, name[0] || !saved ? name : saved->name);
        if (identity && slot >= 0) {
            if (wa_staged_identities && slot < WA_MAX_CHATS) wa_memcpy(wa_staged_identities[slot], identity, 32);
            else wa_pin_contact((unsigned)slot, identity);
        }
    }
}

static int wa_inflate_zlib(const uint8_t *compressed, uint32_t compressed_size,
                           uint8_t *decoded, uint32_t capacity) {
    if (!compressed || compressed_size < 7) return -1;

    /* RFC 1950 wrapper around the raw DEFLATE stream. */
    unsigned cmf = compressed[0], flags = compressed[1];
    if ((cmf & 15u) != 8 || cmf >> 4 > 7 ||
        ((cmf << 8) + flags) % 31u || (flags & 32u)) return -1;
    unsigned long out = capacity, in = compressed_size - 6;
    if (puff(decoded, &out, compressed + 2, &in) != 0 ||
        in != compressed_size - 6) return -1;
    uint32_t a = 1, b = 0, expected = 0;
    for (unsigned long j = 0; j < out; j++) {
        a = (a + decoded[j]) % 65521u;
        b = (b + a) % 65521u;
    }
    for (unsigned j = 4; j != 0; j--)
        expected = (expected << 8) | compressed[compressed_size - j];
    return ((b << 16) | a) == expected ? (int)out : -1;
}

static void wa_save_history_anchor(unsigned slot, const wa_history_anchor_t *anchor) {
    uint32_t h = wa_slot_file('H', slot, 0x31u), count = 0;
    wa_history_anchor_t previous;
    if (h) {
        uint32_t rc = G->fs_read(h, &previous, sizeof(previous), &count);
        G->fs_close(h);
        if (!rc && count == sizeof(previous) && previous.timestamp_seconds &&
            previous.timestamp_seconds <= anchor->timestamp_seconds) return;
    }
    h = wa_slot_file('H', slot, 0x22u);
    if (!h) h = wa_slot_file('H', slot, 0x12u);
    if (!h) return;
    (void)G->fs_write(h, anchor, sizeof(*anchor), &count);
    G->fs_close(h);
}

/* Seed the local cache once per empty chat. Historical messages must
 * not increment the unread counter or displace already saved messages. */
static int wa_archive_load(unsigned slot) {
    uint32_t h = wa_slot_file('O', slot, 0x31u), got = 0;
    if (!h) return 0;
    uint32_t count = 0;
    int rc = G->fs_read(h, &count, sizeof(count), &got);
    if (!rc && got == sizeof(count) && count && count <= WA_MAX_MSGS) {
        wa_message_slot = -1;
        uint32_t size = count * sizeof(wa_messages[0]);
        rc = G->fs_read(h, wa_messages, size, &got);
        if (!rc && got == count * sizeof(wa_msg_v1_t)) wa_msgs_upgrade_v1(wa_messages, count);
        else if (rc || got != size) count = 0;
    } else count = 0;
    G->fs_close(h);
    return (int)count;
}

static int wa_archive_save(unsigned slot, uint32_t count) {
    uint32_t h = wa_slot_file('O', slot, 0x22u), written = 0;
    if (!h) h = wa_slot_file('O', slot, 0x12u);
    if (!h) return -1;
    int rc = G->fs_write(h, &count, sizeof(count), &written);
    if (!rc && written == sizeof(count)) {
        uint32_t size = count * sizeof(wa_messages[0]);
        rc = G->fs_write(h, wa_messages, size, &written);
        if (!rc && written != size) rc = -1;
    } else rc = -1;
    G->fs_close(h);
    return rc;
}

/* Name embedded previews by digest so moving cache rows preserves their paths. */
static int wa_cache_preview(const uint8_t *image, uint32_t size, char path[48], int sticker) {
    uint32_t length;
    const uint8_t *preview = wa_history_bytes(image, size, 16, &length);
    if (!preview || length < 8 || length > 16384) return -1;
    if (sticker ? !wa_signal_equal(preview, (const uint8_t *)"\x89PNG\r\n\x1a\n", 8)
                : (preview[0] != 255 || preview[1] != 216))
        return -1;
    uint8_t digest[32];
    wa_sha256_t sha;
    wa_sha256_init(&sha);
    wa_sha256_upd(&sha, preview, length);
    wa_sha256_fin(&sha, digest);
    static const char hex[] = "0123456789ABCDEF";
    char name[] = "D:\\Z1010\\00000000.JPG";
    if (sticker) wa_memcpy(name + sizeof(name) - 4, "PNG", 3);
    for (unsigned i = 0; i < 8; i++)
        name[9 + i] = hex[(digest[i / 2] >> (i & 1 ? 0 : 4)) & 15];
    uint16_t wide[32];
    to_u16(name, wide, 32);
    uint32_t h = G->fs_open(wide, 0x22u);
    if (!h) h = G->fs_open(wide, 0x12u);
    if (!h) return -1;
    uint32_t written = 0;
    uint32_t rc = G->fs_write(h, preview, length, &written);
    G->fs_close(h);
    if (rc || written != length) return -1;
    wa_strlcpy(path, name, 48);
    return 0;
}

typedef struct {
    uint32_t length;
    uint8_t key[32], encrypted_hash[32], plain_hash[32];
    char direct_path[480], preview[48];
} wa_media_object_t;

/* Photo text: its caption (ImageMessage field 3), or "Foto". */
static void wa_photo_label(const uint8_t *image, uint32_t size, char *out, uint32_t cap) {
    uint32_t n = 0;
    const uint8_t *caption = wa_history_bytes(image, size, 3, &n);
    if (caption && n && cap > 1) {
        if (n >= cap) {
            n = cap - 1;
            while (n && (caption[n] & 0xC0u) == 0x80u) n--;
        }
        wa_memcpy(out, caption, n);
        out[n] = 0;
    } else wa_strlcpy(out, "Foto", cap);
}

/* 78P01: "Video 0:12" + caption, from VideoMessage (seconds 5, caption 7). */
static void wa_video_label(const uint8_t *video, uint32_t size, char *out, uint32_t cap) {
    uint32_t sec = (uint32_t)wa_history_number(video, size, 5), n = 0;
    wa_strlcpy(out, "Video", cap);
    if (sec && cap > 13) {
        char t[6];
        wa_fmt_mmss(sec, t);
        n = wa_strlen(out);
        out[n++] = ' ';
        const char *p = t[0] == '0' ? t + 1 : t;
        while (*p && n + 1 < cap) out[n++] = *p++;
        out[n] = 0;
    }
    uint32_t cn = 0;
    const uint8_t *caption = wa_history_bytes(video, size, 7, &cn);
    n = wa_strlen(out);
    if (caption && cn && n + 3 < cap) {
        out[n++] = ':'; out[n++] = ' ';
        if (cn > cap - 1 - n) { cn = cap - 1 - n; while (cn && (caption[cn] & 0xC0u) == 0x80u) cn--; }
        wa_memcpy(out + n, caption, cn);
        out[n + cn] = 0;
    }
}

/* "Vocale 0:12" from AudioMessage.seconds (field 5); "Vocale" if unknown. */
static void wa_voice_label(const uint8_t *audio, uint32_t size, char *out, uint32_t cap) {
    uint32_t sec = (uint32_t)wa_history_number(audio, size, 5);
    wa_strlcpy(out, "Vocale", cap);
    if (sec && cap > 13) {
        char t[6];
        wa_fmt_mmss(sec, t);
        uint32_t n = wa_strlen(out);
        out[n++] = ' ';
        const char *p = t[0] == '0' ? t + 1 : t;
        while (*p && n + 1 < cap) out[n++] = *p++;
        out[n] = 0;
    }
}

/* audio: 0 photo (ImageMessage), 1 voice (AudioMessage), 2 video (VideoMessage, 78P01) */
static void wa_save_media(const uint8_t *image, uint32_t size, char path[48], int audio) {
    /* protobuf fields:          photo voice video */
    static const uint8_t f_len[3]  = { 5,  4,  4 }, f_key[3]  = { 8,  7,  6 };
    static const uint8_t f_once[3] = { 25, 21, 20 }, f_enc[3] = { 9,  8, 11 };
    static const uint8_t f_sha[3]  = { 4,  3,  3 }, f_path[3] = { 11, 9, 13 };
    static const uint32_t f_max[3] = { 8u << 20, 2u << 20, 64u << 20 };
    wa_media_object_t photo;
    wa_memset(&photo, 0, sizeof(photo));
    if (audio != 1) (void)wa_cache_preview(image, size, photo.preview, 0);
    wa_strlcpy(path, photo.preview, 48);
    uint64_t length = wa_history_number(image, size, f_len[audio]);
    uint32_t n;
    const uint8_t *value = wa_history_bytes(image, size, f_key[audio], &n);
    /* Photos & audio can now be streamed through a file, so voice notes up to 2 MB work too. */
    if (!length || length > f_max[audio] || !value || n != 32 ||
        wa_history_number(image, size, f_once[audio])) return;
    photo.length = (uint32_t)length;
    wa_memcpy(photo.key, value, 32);
    value = wa_history_bytes(image, size, f_enc[audio], &n);
    if (!value || n != 32) return;
    wa_memcpy(photo.encrypted_hash, value, 32);
    value = wa_history_bytes(image, size, f_sha[audio], &n);
    if (!value || n != 32) return;
    wa_memcpy(photo.plain_hash, value, 32);
    value = wa_history_bytes(image, size, f_path[audio], &n);
    if (!value || n < 2 || n >= sizeof(photo.direct_path) || value[0] != '/' || value[1] == '/')
        return;
    for (uint32_t k = 0; k < n; k++)
        if (value[k] <= 32 || value[k] >= 127 || value[k] == '#') return;
    wa_memcpy(photo.direct_path, value, n);
    char name[] = "D:\\Z1010\\00000000.PIC";
    if (audio) wa_memcpy(name + sizeof(name) - 4, audio == 2 ? "VID" : "AUD", 3);
    static const char hex[] = "0123456789ABCDEF";
    for (unsigned j = 0; j < 8; j++)
        name[9 + j] = hex[(photo.encrypted_hash[j / 2] >> (j & 1 ? 0 : 4)) & 15];
    uint16_t wide[32];
    to_u16(name, wide, 32);
    uint32_t h = G->fs_open(wide, 0x22u);
    if (!h) h = G->fs_open(wide, 0x12u);
    if (!h) return;
    uint32_t written = 0;
    uint32_t rc = G->fs_write(h, &photo, sizeof(photo), &written);
    G->fs_close(h);
    if (!rc && written == sizeof(photo)) wa_strlcpy(path, name, 48);
}

static void wa_cache_history_text(const uint8_t *conversation, uint32_t size, int on_demand) {
    uint32_t jid_size;
    const uint8_t *jid = wa_history_bytes(conversation, size, 1, &jid_size);
    int index = -1;
    if (!jid || !jid_size) return;
    for (uint32_t i = 0; i < db.chat_cnt; i++) {
        if (wa_strlen(wa_chat_at(i)->jid) == jid_size &&
            wa_signal_equal(jid, (const uint8_t *)wa_chat_at(i)->jid, jid_size)) {
            index = (int)i;
            break;
        }
    }
    if (index < 0) return;
    wa_chat_t *chat = &(*wa_chat_at(index));
    if (on_demand && wa_archive_load((unsigned)index) > 0) return;
    const int seed = on_demand || !chat->msg_cnt;
    if (on_demand) wa_message_slot = -1;
    else if (seed) wa_messages_load((unsigned)index);
    uint8_t count = 0;
    wa_history_anchor_t oldest;
    wa_memset(&oldest, 0, sizeof(oldest));
    uint64_t timestamps[WA_MAX_MSGS];
    uint32_t pos = 0;
    while (pos < size) {
        uint32_t field, item_size;
        const uint8_t *item;
        if (wa_history_field(conversation, size, &pos, &field, &item, &item_size) < 0) break;
        if (field != 2 || !item) continue;
        uint32_t info_size, msg_size, key_size, text_size;
        const uint8_t *info = wa_history_bytes(item, item_size, 1, &info_size);
        if (!info) continue;
        const uint8_t *key = wa_history_bytes(info, info_size, 1, &key_size);
        const uint8_t *msg = wa_history_bytes(info, info_size, 2, &msg_size);
        if (!key) continue;
        uint64_t stamp = wa_history_number(info, info_size, 3);
        uint32_t id_size;
        const uint8_t *id = wa_history_bytes(key, key_size, 3, &id_size);
        if (stamp && id && id_size && id_size < sizeof(oldest.id) &&
            (!oldest.timestamp_seconds || stamp < oldest.timestamp_seconds)) {
            oldest.timestamp_seconds = stamp;
            oldest.from_me = wa_history_number(key, key_size, 2) != 0;
            wa_memcpy(oldest.id, id, id_size);
            oldest.id[id_size] = 0;
        }
        if (!seed || !msg) continue;
        const uint8_t *text = wa_history_bytes(msg, msg_size, 1, &text_size);
        if (!text) {
            uint32_t ext_size;
            const uint8_t *ext = wa_history_bytes(msg, msg_size, 6, &ext_size);
            if (ext) text = wa_history_bytes(ext, ext_size, 1, &text_size);
        }
        uint32_t image_size;
        const uint8_t *image = wa_history_bytes(msg, msg_size, 3, &image_size);
        uint32_t audio_size;
        const uint8_t *audio = wa_history_bytes(msg, msg_size, 8, &audio_size);
        uint32_t sticker_size;
        const uint8_t *sticker = wa_history_bytes(msg, msg_size, 26, &sticker_size);
        uint32_t video_size;
        const uint8_t *video = wa_history_bytes(msg, msg_size, 9, &video_size);
        if ((!text || !text_size) && !image && !audio && !sticker && !video) continue;
        if (count == WA_MAX_MSGS) {
            if (stamp <= timestamps[0]) continue;
            for (unsigned j = 1; j < WA_MAX_MSGS; j++) {
                wa_messages[j - 1] = wa_messages[j];
                timestamps[j - 1] = timestamps[j];
            }
            count--;
        }
        unsigned at = count++;
        while (at && timestamps[at - 1] > stamp) {
            wa_messages[at] = wa_messages[at - 1];
            timestamps[at] = timestamps[at - 1];
            at--;
        }
        timestamps[at] = stamp;
        wa_msg_t *entry = &wa_messages[at];
        wa_memset(entry, 0, sizeof(*entry));
        entry->out = wa_history_number(key, key_size, 2) != 0;
        if (text_size >= sizeof(entry->text)) text_size = sizeof(entry->text) - 1;
        if (text && text_size) wa_memcpy(entry->text, text, text_size);
        if (image) {
            entry->media = 2;
            wa_photo_label(image, image_size, entry->text, sizeof(entry->text));
            wa_save_media(image, image_size, entry->audio_path, 0);
        } else if (video) {
            entry->media = 2;                 /* shown like a photo: thumbnail, opens the player */
            wa_video_label(video, video_size, entry->text, sizeof(entry->text));
            wa_save_media(video, video_size, entry->audio_path, 2);
        } else if (audio) {
            entry->media = 1;
            wa_voice_label(audio, audio_size, entry->text, sizeof(entry->text));
            wa_save_media(audio, audio_size, entry->audio_path, 1);
        } else if (sticker) {
            entry->media = 3;
            wa_strlcpy(entry->text, "[Sticker]", sizeof(entry->text));
            wa_cache_preview(sticker, sticker_size, entry->audio_path, 1);
        }
    }
    if (oldest.timestamp_seconds) wa_save_history_anchor((unsigned)index, &oldest);
    if (on_demand && count) {
        (void)wa_archive_save((unsigned)index, count);
    } else if (seed && count && wa_messages_save((unsigned)index) == 0) {
        chat->msg_cnt = count;
        wa_strlcpy(chat->preview, wa_messages[count - 1].text, sizeof(chat->preview));
    }
}

/* The small and streaming imports run serially and share scratch RAM. */
static union {
    uint8_t bytes[65536];
    uint8_t sticker_rows[128 * (1 + 128 * 4)];
    struct {
        uint8_t window[32768];
        wa_history_anchor_t anchors[WA_MAX_CHATS];
        wa_msg_t older[WA_MAX_MSGS];
        uint64_t timestamps[WA_MAX_MSGS];
        unsigned older_count;
        uint8_t identities[WA_MAX_CHATS][32];
    } stream;
} history_workspace;
#define history_inflate_workspace (history_workspace.bytes)

#include "wa_status.inc"

static int wa_import_zlib_history(const uint8_t *compressed, uint32_t compressed_size) {
    uint8_t *decoded = history_inflate_workspace;
    int out = wa_inflate_zlib(compressed, compressed_size, decoded, sizeof(history_inflate_workspace));
    if (out < 0 || wa_history_decode_chats(decoded, out, wa_store_history_chat, 0, 0) < 0 ||
        wa_history_decode_chats(decoded, out, wa_store_history_chat, 0, 1) < 0)
        return -1;
    wa_history_decode_chats(decoded, out, wa_store_history_chat, &db, 0);
    wa_history_decode_chats(decoded, out, wa_store_history_chat, &db, 1);
    int on_demand = wa_history_number(decoded, (uint32_t)out, 1) == 6;
    uint32_t pos = 0;
    while (pos < (uint32_t)out) {
        uint32_t field, size;
        const uint8_t *data;
        if (wa_history_field(decoded, (uint32_t)out, &pos, &field, &data, &size) < 0) break;
        if (field == 3 && data) story_import(data,size);
        if (field == 2 && data) wa_cache_history_text(data, size, on_demand);
    }
    if (wa_db_save() < 0) return -1;
    wa_history_names_save();
    return history_names_dirty ? -1 : 0;
}

static const char *wa_progress_title = "Cronologia";
static void wa_history_progress(uint32_t received, uint32_t total) {
    if (G->is_bg_poll || !total) return;
    if (!received) wa_banner(wa_progress_title, "Download in corso");
    unsigned width = received * 180u / total;
    G->rect(24, 178, 180, 6, COL_LGRAY);
    if (width) G->rect(24, 178, width, 6, COL_WA_GREEN);
    G->present();
}

static int wa_download_to_file(wa_tls_ws_t *tls, uint32_t length,
                               uint32_t file, const uint8_t expected_hash[32]) {
    uint8_t block[1024], hash[32];
    wa_sha256_t sha;
    wa_sha256_init(&sha);
    uint32_t remaining = length;
    wa_history_progress(0, length);
    while (remaining) {
        uint32_t size = remaining < sizeof(block) ? remaining : sizeof(block);
        if (wa_tls13_read_bytes(tls, block, size) < 0) return -1;
        uint32_t written = 0;
        if (G->fs_write(file, block, size, &written) != 0 || written != size) return -1;
        wa_sha256_upd(&sha, block, size);
        remaining -= size;
        if (!remaining || !((length - remaining) % 8192u)) wa_history_progress(length - remaining, length);
    }
    wa_sha256_fin(&sha, hash);
    return wa_signal_equal(hash, expected_hash, sizeof(hash)) ? (int)length : -1;
}

static int wa_fetch_object(const char *host, const uint8_t *path, uint32_t path_size,
                           uint8_t *object, uint32_t cap, uint32_t expected,
                           uint32_t file, const uint8_t *expected_hash) {
    static const char suffix[] =
        "\r\nConnection: close\r\n\r\n";
    static const char middle[] = " HTTP/1.0\r\nHost: ";
    char request[1024], header[2048];
    uint32_t host_len = wa_strlen(host);
    if (!G->net_resolve_ipv4 || !path_size || path[0] != '/' || expected > cap ||
        path_size > sizeof(request) - sizeof(suffix) - sizeof(middle) - host_len - 4) return -1;
    for (uint32_t k = 0; k < path_size; k++)
        if (path[k] <= 32 || path[k] >= 127 || path[k] == '#') return -1;
    wa_memcpy(request, "GET ", 4);
    wa_memcpy(request + 4, path, path_size);
    uint32_t req_len = 4 + path_size;
    wa_memcpy(request + req_len, middle, sizeof(middle) - 1);
    req_len += sizeof(middle) - 1;
    wa_memcpy(request + req_len, host, host_len);
    req_len += host_len;
    wa_memcpy(request + req_len, suffix, sizeof(suffix) - 1);
    req_len += sizeof(suffix) - 1;

    if (G->is_bg_poll) return -1;
    uint32_t ip = G->net_resolve_ipv4(host);
    if (!ip) return -1;
    int32_t sock = G->sock_open_tcp();
    if (sock == -1 || sock == 0) return -1; /* Mocor sockets are negative pointers */
    static wa_tls_ws_t download;
    wa_memset(&download, 0, sizeof(download));
    download.raw_sock = sock;
    download.raw_send = zap_raw_send;
    download.raw_recv = zap_raw_recv;
    download.rand32 = zap_wa_rand32;
    int result = -1;
    /* Without a timeout a network drop mid-download blocked forever. */
    if ((g_avatar_quick && G->sock_io_timeout(sock, 4000u) != 0) ||
        (!g_avatar_quick && G->abi_version >= 5u && G->sock_io_timeout &&
         G->sock_io_timeout(sock, 20000u) != 0) ||
        G->sock_connect_ipv4(sock, ip, 443) < 0 ||
        wa_tls13_handshake(&download, host) < 0 ||
        tls13_send_rec(&download, 0x17u, (const uint8_t *)request,
                       req_len) < 0) goto done;

    for (uint32_t n = 0; n < sizeof(header); n++) {
        if (wa_tls13_read_bytes(&download, (uint8_t *)header + n, 1) < 0) break;
        if (n < 3 || !wa_signal_equal((const uint8_t *)header + n - 3,
                                     (const uint8_t *)"\r\n\r\n", 4)) continue;
        if (n >= 12 && wa_signal_equal((const uint8_t *)header,
                                       (const uint8_t *)"HTTP/1.", 7) &&
            wa_signal_equal((const uint8_t *)header + 8,
                            (const uint8_t *)" 200 ", 5)) {
            uint32_t length = expected;
            for (uint32_t j = 0; !expected && j + 17 < n; j++) {
                if (header[j] != '\n') continue;
                static const char field[] = "content-length:";
                unsigned k = 0;
                for (; k < sizeof(field) - 1; k++) {
                    char ch = header[j + k + 1];
                    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
                    if (ch != field[k]) break;
                }
                if (k != sizeof(field) - 1) continue;
                uint32_t q = j + k + 1;
                while (q < n && header[q] == ' ') q++;
                while (q < n && header[q] >= '0' && header[q] <= '9' && length <= cap)
                    length = length * 10u + (uint32_t)(header[q++] - '0');
                break;
            }
            if (length && length <= cap) {
                if (file) result = wa_download_to_file(&download, length, file, expected_hash);
                else if (expected_hash) {
                    uint32_t done_bytes = 0;
                    wa_history_progress(0, length);
                    while (done_bytes < length) {
                        uint32_t step = length - done_bytes;
                        if (step > 4096) step = 4096;
                        if (wa_tls13_read_bytes(&download, object + done_bytes, step) < 0) break;
                        done_bytes += step;
                        wa_history_progress(done_bytes, length);
                    }
                    if (done_bytes == length) result = (int)length;
                } else if (wa_tls13_read_bytes(&download, object, length) == 0)
                    result = (int)length;
            }
        }
        break;
    }
done:
    G->sock_close(sock);
    wa_signal_zero((uint8_t *)&download, sizeof(download));
    return result;
}

/* Reopen the ciphertext file and authenticate both the object and its
 * media MAC. No plaintext is written to disk during this pass. */
static int wa_verify_media_file(uint32_t file, uint32_t length,
                                const uint8_t media_key[32],
                                const uint8_t object_hash[32], const char *label) {
    if (length < 26 || ((length - 10) & 15u)) return -1;
    uint8_t block[1024], keys[80], salt[32] = {0}, pad[64], digest[32], mac[10];
    wa_sha256_t hash, auth;
    wa_signal_kdf(salt, media_key, 32, label, keys, sizeof(keys));
    for (unsigned i = 0; i < sizeof(pad); i++)
        pad[i] = (i < 32 ? keys[48 + i] : 0) ^ 0x36u;
    wa_sha256_init(&hash);
    wa_sha256_init(&auth);
    wa_sha256_upd(&auth, pad, sizeof(pad));
    wa_sha256_upd(&auth, keys, 16);
    int status = -1;
    uint32_t remaining = length - sizeof(mac), got = 0;
    while (remaining) {
        uint32_t size = remaining < sizeof(block) ? remaining : sizeof(block);
        if (G->fs_read(file, block, size, &got) != 0 || got != size) goto done;
        wa_sha256_upd(&auth, block, size);
        wa_sha256_upd(&hash, block, size);
        remaining -= size;
    }
    if (G->fs_read(file, mac, sizeof(mac), &got) != 0 || got != sizeof(mac)) goto done;
    wa_sha256_upd(&hash, mac, sizeof(mac));
    wa_sha256_fin(&hash, digest);
    if (!wa_signal_equal(digest, object_hash, 32)) goto done;
    wa_sha256_fin(&auth, digest);
    for (unsigned i = 0; i < sizeof(pad); i++) pad[i] ^= 0x36u ^ 0x5cu;
    wa_sha256_init(&auth);
    wa_sha256_upd(&auth, pad, sizeof(pad));
    wa_sha256_upd(&auth, digest, sizeof(digest));
    wa_sha256_fin(&auth, digest);
    if (wa_signal_equal(digest, mac, sizeof(mac))) status = 0;
done:
    wa_signal_zero(keys, sizeof(keys));
    wa_signal_zero(pad, sizeof(pad));
    wa_signal_zero(digest, sizeof(digest));
    wa_signal_zero((uint8_t *)&auth, sizeof(auth));
    return status;
}

static int wa_verify_history_file(uint32_t file, uint32_t length,
                                  const uint8_t media_key[32],
                                  const uint8_t object_hash[32]) {
    return wa_verify_media_file(file, length, media_key, object_hash, "WhatsApp History Keys");
}

/* AES-256-CBC decrypt a verified media file (ciphertext + 10-byte MAC) block
 * by block into out, checking padding, length and the plaintext SHA-256. */
static int wa_decrypt_media_file(uint32_t in, uint32_t length, const uint8_t media_key[32],
                                 const char *label, uint32_t plain_length,
                                 const uint8_t plain_hash[32], uint32_t out) {
    if (length < 26 || ((length - 10) & 15u)) return -1;
    static uint8_t rk[240], inverse[256];
    uint8_t keys[48], salt[32] = {0}, previous[16], block[1024], digest[32];
    wa_signal_kdf(salt, media_key, 32, label, keys, sizeof(keys));
    wa_memcpy(previous, keys, 16);
    wa_aes256_init(rk, keys + 16);
    wa_signal_zero(keys, sizeof(keys));
    for (unsigned i = 0; i < 256; i++) inverse[wa_sbox[i]] = (uint8_t)i;
    wa_sha256_t sha; wa_sha256_init(&sha);
    uint32_t left = length - 10, written_total = 0;
    int status = -1;
    while (left) {
        uint32_t size = left < sizeof(block) ? left : (uint32_t)sizeof(block), got = 0, w = 0;
        if (G->fs_read(in, block, size, &got) || got != size) goto done;
        left -= size;
        for (uint32_t off = 0; off < size; off += 16) {
            uint8_t state[16], *b = block + off;
            wa_signal_aes_decrypt_block(rk, inverse, b, state);
            for (unsigned k = 0; k < 16; k++) { uint8_t c = b[k]; b[k] = state[k] ^ previous[k]; previous[k] = c; }
        }
        if (!left) {
            uint32_t pad = block[size - 1];
            if (!pad || pad > 16 || pad > size) goto done;
            for (uint32_t k = 1; k <= pad; k++) if (block[size - k] != pad) goto done;
            size -= pad;
        }
        if (size && (G->fs_write(out, block, size, &w) || w != size)) goto done;
        wa_sha256_upd(&sha, block, size);
        written_total += size;
        if (G->sleep_ms && !(written_total % 32768u)) G->sleep_ms(1);
    }
    wa_sha256_fin(&sha, digest);
    if (written_total == plain_length && wa_signal_equal(digest, plain_hash, 32)) status = 0;
done:
    wa_signal_zero(rk, sizeof(rk));
    wa_signal_zero(block, sizeof(block));
    return status;
}

typedef struct {
    uint32_t file, encrypted_left, plain_left;
    uint32_t pos, available;
    uint8_t round_keys[240], inverse[256], previous[16], block[1024];
    uint32_t adler_a, adler_b, output_bytes;
    wa_sha256_t sha;
    wa_history_stream_t parser;
} wa_history_file_stream_t;

/* History import runs synchronously. Its in-memory and file paths are
 * mutually exclusive, and neither opens a media viewer. */
static union {
    uint8_t object[49152];
    struct {
        wa_db_t snapshot;
        wa_history_file_stream_t stream;
    } file;
    struct {
        tgj_ctx_t decoder;
        uint8_t buffer[16384] __attribute__((aligned(4)));
    } media;
} wa_scratch;

static int wa_history_refill(wa_history_file_stream_t *stream) {
    uint32_t size = stream->encrypted_left;
    if (size > sizeof(stream->block)) size = sizeof(stream->block);
    if (!size) return -1;
    uint32_t got = 0;
    if (G->fs_read(stream->file, stream->block, size, &got) || got != size) return -1;
    stream->encrypted_left -= size;
    for (uint32_t off = 0; off < size; off += 16) {
        uint8_t state[16], *block = stream->block + off;
        wa_signal_aes_decrypt_block(stream->round_keys, stream->inverse, block, state);
        for (unsigned j = 0; j < 16; j++) {
            uint8_t cipher = block[j];
            block[j] = state[j] ^ stream->previous[j];
            stream->previous[j] = cipher;
        }
    }
    if (!stream->encrypted_left) {
        uint32_t pad = stream->block[size - 1];
        if (!pad || pad > 16 || size - pad != stream->plain_left) return -1;
        for (uint32_t j = 1; j <= pad; j++)
            if (stream->block[size - j] != pad) return -1;
        size -= pad;
    }
    stream->pos = 0;
    stream->available = size;
    wa_sha256_upd(&stream->sha, stream->block, size);
    return 0;
}

static int wa_history_read_byte(void *ctx) {
    wa_history_file_stream_t *stream = ctx;
    if (!stream->plain_left) return -1;
    if (stream->pos == stream->available && wa_history_refill(stream) < 0) return -1;
    stream->plain_left--;
    return stream->block[stream->pos++];
}

static int wa_history_write_byte(void *ctx, unsigned char byte) {
    wa_history_file_stream_t *stream = ctx;
    if (!(++stream->output_bytes % 32768u) && G->sleep_ms) G->sleep_ms(1);
    stream->adler_a += byte;
    if (stream->adler_a >= 65521u) stream->adler_a -= 65521u;
    stream->adler_b += stream->adler_a;
    if (stream->adler_b >= 65521u) stream->adler_b -= 65521u;
    return wa_history_stream_byte(&stream->parser, byte);
}


static void wa_stage_stream_text(void *ctx, const char *jid,
                                 const uint8_t *info, uint32_t size) {
    (void)ctx;
    (void)jid;
    uint32_t key_size, msg_size, text_size;
    const uint8_t *key = wa_history_bytes(info, size, 1, &key_size);
    const uint8_t *msg = wa_history_bytes(info, size, 2, &msg_size);
    if (!key || !msg) return;
    const uint8_t *text = wa_history_bytes(msg, msg_size, 1, &text_size);
    if (!text) {
        uint32_t extended_size;
        const uint8_t *extended = wa_history_bytes(msg, msg_size, 6, &extended_size);
        if (extended) text = wa_history_bytes(extended, extended_size, 1, &text_size);
    }
    uint32_t sticker_size;
    const uint8_t *sticker = wa_history_bytes(msg, msg_size, 26, &sticker_size);
    if ((!text || !text_size) && !sticker) return;
    uint64_t stamp = wa_history_number(info, size, 3);
    unsigned count = history_workspace.stream.older_count;
    if (count == WA_MAX_MSGS) {
        if (stamp <= history_workspace.stream.timestamps[0]) return;
        for (unsigned i = 1; i < count; i++) {
            history_workspace.stream.older[i - 1] = history_workspace.stream.older[i];
            history_workspace.stream.timestamps[i - 1] = history_workspace.stream.timestamps[i];
        }
        count--;
    }
    unsigned at = count;
    while (at && history_workspace.stream.timestamps[at - 1] > stamp) {
        history_workspace.stream.older[at] = history_workspace.stream.older[at - 1];
        history_workspace.stream.timestamps[at] = history_workspace.stream.timestamps[at - 1];
        at--;
    }
    history_workspace.stream.timestamps[at] = stamp;
    history_workspace.stream.older_count = count + 1;
    wa_msg_t *entry = &history_workspace.stream.older[at];
    wa_memset(entry, 0, sizeof(*entry));
    entry->out = wa_history_number(key, key_size, 2) != 0;
    if (!sticker && text && text_size >= sizeof(entry->text)) {
        uint32_t id_size;
        const uint8_t *id = wa_history_bytes(key, key_size, 3, &id_size);
        (void)wa_save_long_text(id, id_size, text, text_size, entry->audio_path, sizeof(entry->audio_path));
        text_size = sizeof(entry->text) - 1;
        while (text_size && ((uint8_t)text[text_size] & 0xC0u) == 0x80u) text_size--;
    }
    if (text_size >= sizeof(entry->text)) text_size = sizeof(entry->text) - 1;
    if (sticker) {
        entry->media = 3;
        wa_strlcpy(entry->text, "[Sticker]", sizeof(entry->text));
        wa_cache_preview(sticker, sticker_size, entry->audio_path, 1);
    } else wa_memcpy(entry->text, text, text_size);
}

/* The encrypted file has already passed its MAC check. Use one bounded
 * page per conversation, even when a chunk arrives after the chat closes. */
static void wa_finish_stream_chat(void *ctx, const char *jid, const char *name,
                                  const char *phone, int name_only, const uint8_t *identity) {
    wa_history_stream_t *parser = ctx;
    wa_store_history_chat(&db, jid, name, phone, name_only, identity);
    unsigned count = history_workspace.stream.older_count;
    history_workspace.stream.older_count = 0;
    if (name_only || !count) return;
    int i = wa_find_chat(jid);
    if (i < 0) return;
    int archive = parser->sync_type == 6;
    if (archive ? wa_archive_load(i) > 0 : wa_chat_at(i)->msg_cnt != 0) return;
    wa_message_slot = -1;
    wa_memset(wa_messages, 0, sizeof(wa_messages));
    wa_memcpy(wa_messages, history_workspace.stream.older, count * sizeof(*wa_messages));
    if (archive) (void)wa_archive_save(i, count);
    else if (wa_messages_save(i) == 0) {
        wa_chat_at(i)->msg_cnt = count;
        wa_strlcpy(wa_chat_at(i)->preview, wa_messages[count-1].text, sizeof(wa_chat_at(i)->preview));
    }
}

static void wa_stage_stream_anchor(void *ctx, const char *jid,
                                   const wa_history_anchor_t *anchor) {
    (void)ctx;
    int i = wa_find_chat(jid);
    if (i < 0) return;
    if (i >= WA_MAX_CHATS) {
        wa_save_history_anchor((unsigned)i, anchor);
        return;
    }
    wa_history_anchor_t *saved = &history_workspace.stream.anchors[i];
    if (!saved->timestamp_seconds || anchor->timestamp_seconds < saved->timestamp_seconds)
        *saved = *anchor;
}

static int wa_import_history_file(uint32_t file, uint32_t length, uint32_t plain_length,
                                  const uint8_t key[32], const uint8_t hash[32]) {
    uint8_t *window = history_workspace.stream.window;
    wa_memset(history_workspace.stream.anchors, 0, sizeof(history_workspace.stream.anchors));
    history_workspace.stream.older_count = 0;
    wa_memset(history_workspace.stream.identities, 0, sizeof(history_workspace.stream.identities));
    wa_history_file_stream_t *stream = &wa_scratch.file.stream;
    if (length < 26 || ((length-10) & 15u) || plain_length < 7 ||
        plain_length >= length-10 || length-10-plain_length > 16) return -1;
    wa_memset(stream, 0, sizeof(*stream));
    uint8_t keys[48], salt[32] = {0}, digest[32];
    wa_signal_kdf(salt, key, 32, "WhatsApp History Keys", keys, sizeof(keys));
    wa_memcpy(stream->previous, keys, 16);
    wa_aes256_init(stream->round_keys, keys + 16);
    wa_signal_zero(keys, sizeof(keys));
    for (unsigned i = 0; i < sizeof(stream->inverse); i++) stream->inverse[wa_sbox[i]] = (uint8_t)i;
    stream->file = file;
    stream->encrypted_left = length - 10;
    stream->plain_left = plain_length;
    stream->adler_a = 1;
    stream->parser.emit_status = story_import;
    stream->parser.emit = wa_finish_stream_chat;
    stream->parser.emit_anchor = wa_stage_stream_anchor;
    stream->parser.emit_message = wa_stage_stream_text;
    stream->parser.context = &stream->parser;
    wa_sha256_init(&stream->sha);
    wa_memcpy(&wa_scratch.file.snapshot, &db, sizeof(db));
    wa_staged_identities = history_workspace.stream.identities;
    int result = -1;
    int cmf = wa_history_read_byte(stream), flags = wa_history_read_byte(stream);
    if (cmf < 0 || flags < 0 || (cmf & 15) != 8 || (cmf >> 4) > 7 ||
        ((cmf << 8) + flags) % 31 || (flags & 32)) goto done;
    if (puff_stream(window, plain_length - 6, 16u * 1024u * 1024u,
                    wa_history_read_byte, wa_history_write_byte, stream) < 0) goto done;
    uint32_t adler = 0;
    for (int j = 0; j < 4; j++) {
        int byte = wa_history_read_byte(stream);
        if (byte < 0) goto done;
        adler = (adler << 8) | (uint32_t)byte;
    }
    if (stream->plain_left || (stream->encrypted_left && wa_history_refill(stream) < 0) ||
        stream->encrypted_left || stream->parser.record || stream->parser.phase ||
        stream->parser.shift || stream->parser.skip ||
        ((stream->adler_b << 16) | stream->adler_a) != adler) goto done;
    wa_sha256_fin(&stream->sha, digest);
    if (!wa_signal_equal(digest, hash, 32)) goto done;
    for (unsigned i = 0; i < db.chat_cnt && i < WA_MAX_CHATS; i++) {
        const wa_history_anchor_t *anchor = &history_workspace.stream.anchors[i];
        if (anchor->timestamp_seconds) wa_save_history_anchor(i, anchor);
        wa_pin_contact(i, history_workspace.stream.identities[i]);
    }
    if (wa_db_save() < 0) goto done;
    wa_history_names_save();
    result = history_names_dirty ? -1 : 0;
done:
    wa_staged_identities = 0;
    if (result < 0) {
        wa_memcpy(&db, &wa_scratch.file.snapshot, sizeof(db));
        if (history_names_dirty) wa_history_names_load();
    }
    wa_signal_zero((uint8_t *)&wa_scratch.file.snapshot, sizeof(wa_scratch.file.snapshot));
    wa_signal_zero((uint8_t *)stream, sizeof(*stream));
    wa_signal_zero(history_inflate_workspace, sizeof(history_inflate_workspace));
    return result;
}

/* An 8.3 path selects the record; compare the full digest before skipping.
 * Separate account keys prevent an old installation suppressing another account. */
static void wa_seen_key(char kind, const char *source, const uint8_t *id,
                        uint32_t len, uint8_t digest[32]) {
    wa_sha256_t sha;
    wa_sha256_init(&sha);
    wa_sha256_upd(&sha, wa.sess.ident_pub, 32);
    wa_sha256_upd(&sha, (const uint8_t *)&kind, 1);
    wa_sha256_upd(&sha, (const uint8_t *)source, wa_strlen(source)+1);
    wa_sha256_upd(&sha, id, len);
    wa_sha256_fin(&sha, digest);
}

static int wa_seen_record(const uint8_t digest[32], int commit) {
    unsigned slot = 0;
    for (unsigned i=0; i<4; i++) slot = (slot << 8) | digest[i];
    slot &= 0x3fffffffu;
    for (unsigned probe=0; probe<32; probe++,slot++) {
        uint8_t stored[32];
        unsigned h = wa_slot_file('D',slot,0x31u), got=0;
        if (h) {
            unsigned rc = G->fs_read(h,stored,sizeof(stored),&got);
            G->fs_close(h);
            if (rc) return 0;
            if (got==32 && wa_signal_equal(stored,digest,32)) return 1;
            if (got==32) continue;
        }
        if (!commit) return 0;
        h = wa_slot_file('D',slot,0x22u);
        if (!h) h = wa_slot_file('D',slot,0x12u);
        if (!h) return 0;
        unsigned rc = G->fs_write(h,digest,32,&got);
        G->fs_close(h);
        return !rc && got==32;
    }
    return 0;
}

static int wa_import_new_history(const uint8_t *notification, uint32_t size) {
    const uint8_t *inline_data = 0, *path = 0, *key = 0, *enc_sha = 0, *plain_sha = 0;
    uint32_t inline_size = 0, path_size = 0, pos = 0;
    uint64_t plain_size = 0;
    while (pos < size) {
        uint32_t start = pos, field, n;
        const uint8_t *data;
        if (wa_history_field(notification, size, &pos, &field, &data, &n) < 0) return -1;
        switch (field) {
        case 1: if (n == 32) plain_sha = data; break;
        case 2: {
            uint64_t tag;
            if (wa_history_varint(notification, pos, &start, &tag) < 0 || (tag & 7u) ||
                wa_history_varint(notification, pos, &start, &plain_size) < 0) return -1;
            break;
        }
        case 3: if (n == 32) key = data; break;
        case 4: if (n == 32) enc_sha = data; break;
        case 5: path = data; path_size = n; break;
        case 11: inline_data = data; inline_size = n; break;
        default: break;
        }
    }
    if (inline_data) return wa_import_zlib_history(inline_data, inline_size);
    uint8_t *object = wa_scratch.object;
    if (!path || !key || !enc_sha || !plain_sha || !plain_size ||
        plain_size > 4u * 1024u * 1024u - 26u || path_size < 2 ||
        path[0] != '/' || path[1] == '/' || G->is_bg_poll) return -1;
    uint32_t length = ((uint32_t)plain_size & ~15u) + 26u;
    if (length > sizeof(wa_scratch.object)) {
        uint16_t filename[40];
        to_u16("D:\\Z1010\\WA_CHUNK.TMP", filename, 40);
        uint32_t file = G->fs_open(filename, 0x22u);
        if (!file) file = G->fs_open(filename, 0x12u);
        if (!file) return -1;
        int received = wa_fetch_object("mmg.whatsapp.net", path, path_size, 0, length,
                                       length, file, enc_sha);
        G->fs_close(file);
        if (received != (int)length) return -1;
        file = G->fs_open(filename, 0x31u);
        if (!file) return -1;
        int verified = wa_verify_history_file(file, length, key, enc_sha);
        G->fs_close(file);
        if (verified < 0) return -1;
        file = G->fs_open(filename, 0x31u);
        if (!file) return -1;
        int imported = wa_import_history_file(file, length, (uint32_t)plain_size, key, plain_sha);
        G->fs_close(file);
        return imported;
    }
    if (wa_fetch_object("mmg.whatsapp.net", path, path_size, object, sizeof(wa_scratch.object),
                        length, 0, enc_sha) < 0) return -1;
    int opened = wa_history_open_attachment(object, length, key, enc_sha, plain_sha);
    int result = opened == (int)plain_size ? wa_import_zlib_history(object, opened) : -1;
    wa_signal_zero(object, length);
    return result;
}

typedef struct {
    uint8_t local_identity[32];
    wa_signal_receiver_t receiver;
    uint8_t sender_ready, sender_peer_ratchet[32];
    wa_signal_sender_t sender;
} wa_saved_receiver_t;

static wa_saved_receiver_t g_receiver;

static void wa_receiver_load(void) {
    wa_memset(&g_receiver, 0, sizeof(g_receiver));
    uint16_t path[32];
    to_u16("D:\\Z1010\\WA_SIGNAL.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x31u), got = 0;
    if (!h) return;
    uint32_t rc = G->fs_read(h, &g_receiver, sizeof(g_receiver), &got);
    G->fs_close(h);
    if (!wa.sess.paired || rc ||
        (got != sizeof(g_receiver) &&
         got != __builtin_offsetof(wa_saved_receiver_t, sender_ready) &&
         got != __builtin_offsetof(wa_saved_receiver_t, receiver.root)) ||
        !wa_signal_equal(g_receiver.local_identity, wa.sess.ident_pub, 32))
        wa_memset(&g_receiver, 0, sizeof(g_receiver));
}

static int wa_receiver_save(void) {
    uint16_t path[32];
    to_u16("D:\\Z1010\\WA_SIGNAL.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x22u), written = 0;
    if (!h) h = G->fs_open(path, 0x12u);
    if (!h) return -1;
    wa_memcpy(g_receiver.local_identity, wa.sess.ident_pub, 32);
    uint32_t rc = G->fs_write(h, &g_receiver, sizeof(g_receiver), &written);
    G->fs_close(h);
    return rc == 0 && written == sizeof(g_receiver) ? 0 : -1;
}

/* An authenticated reply can advance the peer to a new ratchet key.
 * Authenticate with a provisional receiving chain before committing it. */
static int wa_open_peer_reply(const wa_event_t *event, uint8_t *plain, uint32_t capacity) {
    if (!g_receiver.sender_ready || !event->signal_payload || event->prekey_size)
        return -1;
    wa_signal_frame_t frame;
    if (wa_signal_parse_frame(event->signal_payload, event->signal_size, &frame) < 0 ||
        wa_signal_equal(frame.ratchet, g_receiver.receiver.ratchet, 32)) return -1;
    wa_signal_receiver_t next = g_receiver.receiver;
    uint8_t derived[64];
    if (wa_signal_receive_chain(g_receiver.sender.root, g_receiver.sender.private_key,
                                frame.ratchet, derived) < 0) return -1;
    wa_memcpy(next.ratchet, frame.ratchet, 32);
    wa_memcpy(next.root, derived, 32);
    wa_memcpy(next.chain, derived + 32, 32);
    next.has_root = 1;
    next.next_counter = 0;
    int opened = wa_signal_open_chain(&wa.sess, &next, &frame, event->signal_payload,
                                     event->signal_size, plain, capacity);
    if (opened >= 0) {
        g_receiver.receiver = next;
        g_receiver.sender_ready = 0;
        wa_signal_zero((uint8_t *)&g_receiver.sender, sizeof(g_receiver.sender));
    }
    wa_signal_zero(derived, sizeof(derived));
    wa_signal_zero((uint8_t *)&next, sizeof(next));
    return opened;
}

static int wa_story_try_open(const wa_event_t *event, uint8_t *plain, uint32_t capacity);
static int wa_open_contact_event(const wa_event_t *event, uint8_t *plain, uint32_t capacity) {
    if (!event->from_jid[0]) return -1;
    {   /* 78P01: a device we opened a session with to post a story */
        int y = wa_story_try_open(event, plain, capacity);
        if (y >= 0) return y;
    }
    /* In a group the one-to-one envelope comes from the member's device
     * (participant), not from the group JID. */
    const char *peer = event->from_jid;
    char kind = 'S';
    int slot = -1;
    if (wa_is_group_jid(event->from_jid)) {
        if (!event->participant[0]) return -1;
        peer = event->participant;
    }
    for (uint32_t i = 0; i < db.chat_cnt; i++) {
        if (wa_streq(wa_chat_at(i)->jid, peer)) { slot = (int)i; break; }
    }
    if (slot < 0 && peer != event->from_jid) {
        kind = 'Q';
        slot = (int)wa_hash_slot(peer, 0);
    }
    if (slot < 0 && event->prekey_payload && event->prekey_size) {
        slot = wa_db_find_or_add_chat(event->from_jid, event->push_name);
    }
    if (slot < 0) return -1;
    wa_contact_signal_t state;
    int have_state = (wa_contact_signal_load_k(kind, (unsigned)slot, &state) == 0);
    if (!have_state && !(event->prekey_payload && event->prekey_size)) return -1;
    int opened = -1;
    if (event->prekey_payload && event->prekey_size) {
        if (have_state) {
            opened = wa_signal_open_prekey(&wa.sess, state.peer, event->prekey_payload,
                event->prekey_size, plain, capacity, &state.receive);
        } else if (wa_signal_prekey_identity(event->prekey_payload, event->prekey_size, state.peer) == 0) {
            /* Trust-on-first-use for a contact's first pkmsg before history pinning. */
            wa_memcpy(state.owner, wa.sess.ident_pub, 32);
            opened = wa_signal_open_prekey(&wa.sess, state.peer, event->prekey_payload,
                event->prekey_size, plain, capacity, &state.receive);
        }
    } else if (event->signal_payload && event->signal_size) {
        wa_signal_frame_t frame;
        if (wa_signal_parse_frame(event->signal_payload, event->signal_size, &frame) == 0) {
            opened = wa_signal_open_chain(&wa.sess, &state.receive, &frame,
                event->signal_payload, event->signal_size, plain, capacity);
            /* The peer may rotate its Signal ratchet after our first reply.
             * Derive the next receive chain from our saved sending ratchet,
             * but commit it only after the frame MAC and padding decrypt pass. */
            if (opened < 0 && state.sender_ready && state.receive.has_root &&
                !wa_signal_equal(frame.ratchet, state.receive.ratchet, 32) &&
                wa_signal_equal(state.sender_peer_ratchet, state.receive.ratchet, 32)) {
                wa_signal_receiver_t next = state.receive;
                uint8_t derived[64];
                if (wa_signal_receive_chain(state.sender.root, state.sender.private_key,
                                            frame.ratchet, derived) == 0) {
                    wa_memcpy(next.ratchet, frame.ratchet, 32);
                    wa_memcpy(next.root, derived, 32);
                    wa_memcpy(next.chain, derived + 32, 32);
                    next.ready = next.has_root = 1;
                    next.next_counter = 0;
                    opened = wa_signal_open_chain(&wa.sess, &next, &frame,
                        event->signal_payload, event->signal_size, plain, capacity);
                    if (opened >= 0) {
                        state.receive = next;
                        state.sender_ready = 0;
                        wa_signal_zero((uint8_t *)&state.sender, sizeof(state.sender));
                    }
                }
                wa_signal_zero(derived, sizeof(derived));
                wa_signal_zero((uint8_t *)&next, sizeof(next));
            }
        }
    }
    if (opened >= 0 && wa_contact_signal_save_k(kind, (unsigned)slot, &state) < 0) {
        wa_signal_zero(plain, (uint32_t)opened);
        opened = -1;
    }
    wa_signal_zero((uint8_t *)&state, sizeof(state));
    return opened;
}

static int wa_import_history_notification(const uint8_t *meta, uint32_t size) {
    uint32_t n;
    const uint8_t *key = wa_history_bytes(meta,size,11,&n);
    if (!key) {
        key = wa_history_bytes(meta,size,1,&n);
        if (!key || n!=32) return -1;
    }
    uint8_t digest[32];
    wa_seen_key('H',"",key,n,digest);
    if (wa_seen_record(digest,0)) return 0;
    int rc = wa_import_new_history(meta,size);
    if (rc==0) wa_seen_record(digest,1);
    return rc;
}

/* Message fields that carry nothing to show: senderKeyDistributionMessage (2)
 * and messageContextInfo (35). */
static int wa_message_is_silent(const uint8_t *body, uint32_t size) {
    uint32_t pos = 0, field, n, seen = 0;
    const uint8_t *data;
    while (pos < size) {
        if (wa_history_field(body, size, &pos, &field, &data, &n) < 0) return 0;
        if (field != 2u && field != 35u) return 0;
        seen++;
    }
    return seen != 0;
}

/* Group message (from = group, participant = sending device):
 *  - the one-to-one part (already decrypted in plain, *size bytes, if any) may carry a
 *    SenderKeyDistributionMessage: store the member's sender key;
 *  - the <enc type="skmsg"> part is decrypted with that key into plain.
 * Returns -1 to continue with plain and *size, or the final result (1 = consumed). */
static char g_group_retried[8][36];
static unsigned g_group_retry_next;
static int wa_group_message(wa_event_t *event, uint8_t *plain, uint32_t cap, int *size) {
    static wa_sk_record_t rec;
    int have_pairwise = *size > 0;
    if (have_pairwise) {
        uint8_t pad = plain[*size - 1];
        if (pad && pad <= 16 && (int)pad <= *size) {
            uint32_t body = (uint32_t)(*size - pad), dlen = 0, glen = 0;
            const uint8_t *dist = wa_history_bytes(plain, body, 2, &dlen);
            if (dist) {
                const uint8_t *gid = wa_history_bytes(dist, dlen, 1, &glen);
                uint32_t alen = 0;
                const uint8_t *axo = wa_history_bytes(dist, dlen, 2, &alen);
                char group[48];
                if (gid && glen && glen < sizeof(group)) { wa_memcpy(group, gid, glen); group[glen] = 0; }
                else wa_strlcpy(group, event->from_jid, sizeof(group));
                if (axo) {
                    (void)wa_sk_load(group, event->participant, &rec);
                    if (wa_sk_process_distribution(&rec, axo, alen) > 0) (void)wa_sk_save(&rec);
                }
            }
            if (!event->skmsg_payload && wa_message_is_silent(plain, body)) {
                wa_signal_zero(plain, (uint32_t)*size);
                return 1;
            }
        }
    }
    if (!event->skmsg_payload || !event->skmsg_size) return -1;
    if (have_pairwise) wa_signal_zero(plain, (uint32_t)*size);
    int dec = -2;
    if (wa_sk_load(event->from_jid, event->participant, &rec) == 0)
        dec = wa_sk_decrypt(&rec, event->skmsg_payload, event->skmsg_size, plain, cap);
    if (dec > 0) {
        (void)wa_sk_save(&rec);
        *size = dec;
        return -1;
    }
    *size = 0;
    if (dec == -3) return 1;                        /* already read */
    /* No sender key yet: ask the sender once to resend the message one to one. */
    for (unsigned i = 0; i < 8; i++)
        if (event->msg_id[0] && wa_streq(g_group_retried[i], event->msg_id)) {
            wa_strlcpy(event->text, "[Messaggio di gruppo: chiave mancante]", sizeof(event->text));
            event->is_audio = event->is_photo = 0;
            return 0;
        }
    if (event->msg_id[0] &&
        wa_send_retry_receipt(&wa, event->msg_id, event->from_jid, event->participant,
                              event->message_time, 1) == 0) {
        wa_strlcpy(g_group_retried[g_group_retry_next], event->msg_id, sizeof(g_group_retried[0]));
        g_group_retry_next = (g_group_retry_next + 1u) % 8u;
        return 1;
    }
    wa_strlcpy(event->text, "[Messaggio di gruppo: chiave mancante]", sizeof(event->text));
    event->is_audio = event->is_photo = 0;
    return 0;
}

static int wa_process_secure_message(wa_event_t *event) {
    /* Keep cryptographic input and output separate from the Noise buffer. */
    uint8_t *plain = wa_bigbuf.plain; /* was 6 KB: long messages failed to decrypt */
    int size = wa_signal_open_companion_event(&wa.sess, event, plain, sizeof(wa_bigbuf.plain), &g_receiver.receiver);
    if (size < 0) size = wa_open_peer_reply(event, plain, sizeof(wa_bigbuf.plain));
    int account_message = size >= 0;
    if (size < 0) size = wa_open_contact_event(event, plain, sizeof(wa_bigbuf.plain));
    /* Contacts' status updates (v406): their sender key comes one to one, the
     * update itself as skmsg. Decrypted, it goes to the "Stati" list (never a
     * chat message). No retry request: a missing key just skips the update. */
    if (!account_message && wa_streq(event->from_jid, "status@broadcast") && event->participant[0]) {
        const uint8_t *sk = event->skmsg_payload;
        event->skmsg_payload = 0;
        if (size > 0) (void)wa_group_message(event, plain, sizeof(wa_bigbuf.plain), &size);
        event->skmsg_payload = sk;
        int dec = -2;
        if (sk && event->skmsg_size) {
            static wa_sk_record_t srec;
            if (wa_sk_load(event->from_jid, event->participant, &srec) == 0)
                dec = wa_sk_decrypt(&srec, sk, event->skmsg_size, plain, sizeof(wa_bigbuf.plain));
            if (dec > 0) (void)wa_sk_save(&srec);
        }
        if (dec <= 0) { wa_signal_zero(plain, sizeof(wa_bigbuf.plain)); return 1; }
        size = dec;
        g_status_event = 1;     /* parsed below like a message, stored by wa_store_received */
    }
    if (wa_is_group_jid(event->from_jid) && event->participant[0]) {
        int pairwise = size > 0;
        int g = wa_group_message(event, plain, sizeof(wa_bigbuf.plain), &size);
        if (g >= 0) return g;
        /* history and status notifications never come through a group */
        if (!pairwise || event->skmsg_payload) account_message = 0;
    }
    if (size <= 0) return 0;
    if (account_message) (void)wa_receiver_save();
    /* WhatsApp pads the serialized Signal plaintext with 1 to 16 bytes. */
    uint8_t pad = plain[size - 1];
    uint8_t invalid = !pad || pad > 16 || pad > size;
    if (!invalid) {
        for (unsigned i = 1; i <= pad; i++) invalid |= plain[size - i] ^ pad;
    }
    if (account_message && !invalid && event->msg_id[0]) {
        uint32_t w, n, m;
        const uint8_t *wrapper = wa_history_bytes(plain,size-pad,31,&w);
        const uint8_t *dest = wrapper ? wa_history_bytes(wrapper,w,1,&n) : 0;
        if (dest && n==16 && wa_signal_equal(dest,(const uint8_t *)"status@broadcast",16)) {
            const uint8_t *msg = wa_history_bytes(wrapper,w,2,&m);
            if (msg && m < sizeof(wa_bigbuf.plain)-128) {
                uint8_t key[96];
                wa_pb_t k={key,0,sizeof(key)};
                wa_pb_str(&k,1,"status@broadcast"); wa_pb_u32(&k,2,1); wa_pb_str(&k,3,event->msg_id);
                /* Reuse the history scratch space after the message is decrypted. */
                wa_pb_t item={history_inflate_workspace,0,sizeof(history_inflate_workspace)};
                wa_pb_bytes(&item,1,key,k.pos); wa_pb_bytes(&item,2,msg,m);
                wa_pb_u32(&item,3,event->message_time); story_import(item.buf,item.pos);
            }
            wa_signal_zero(plain,size); return 1;
        }
    }
    const uint8_t *notification;
    uint32_t notification_size;
    int found = account_message && !invalid &&
        wa_history_find_notification(plain, (uint32_t)(size - pad),
                                     &notification, &notification_size) == 1;
    /* Protocol operations (including sync responses and app-state updates)
     * do not belong in the user's chat list or notification count. */
    uint32_t protocol_size;
    if (invalid || (!found && wa_history_bytes(plain, (uint32_t)(size - pad), 12, &protocol_size))) {
        wa_signal_zero(plain, (uint32_t)size);
        return 1;
    }
    int result = 0;
    if (found) {
        int imported = wa_import_history_notification(notification, notification_size);
        g_hist_found++;
        /* Any failure (background, network drop, timeout): do not ack, so
         * WhatsApp redelivers the notification and the download restarts. */
        if (imported != 0) {
            g_hist_postponed = 1;
            if (!G->is_bg_poll) g_hist_failed++;
        }
        result = imported == 0 ? 2 : 1;
    }
    if (!found) {
        /* Unwrap modern WhatsApp containers: deviceSentMessage (31->2),
         * ephemeralMessage (40->1), viewOnceMessage (37->1), editedMessage (53->1), viewOnceV2 (55->1). */
        const uint8_t *body = plain;
        uint32_t body_size = (uint32_t)(size - pad);
        for (int uw = 0; uw < 3; uw++) {
            uint32_t sub_sz = 0;
            const uint8_t *w = wa_history_bytes(body, body_size, 31, &sub_sz);
            if (w) {
                const uint8_t *inner = wa_history_bytes(w, sub_sz, 2, &sub_sz);
                if (inner) { body = inner; body_size = sub_sz; continue; }
            }
            static const uint32_t wrap_fields[4] = {40, 37, 53, 55};
            int unwrapped = 0;
            for (int fi = 0; fi < 4; fi++) {
                w = wa_history_bytes(body, body_size, wrap_fields[fi], &sub_sz);
                if (w) {
                    const uint8_t *inner = wa_history_bytes(w, sub_sz, 1, &sub_sz);
                    if (inner) { body = inner; body_size = sub_sz; unwrapped = 1; break; }
                }
            }
            if (!unwrapped) break;
        }
        uint32_t text_size = 0;
        const uint8_t *text = wa_history_bytes(body, body_size, 1, &text_size);
        if (!text) {
            uint32_t extended_size;
            const uint8_t *extended = wa_history_bytes(body, body_size, 6, &extended_size);
            if (extended) text = wa_history_bytes(extended, extended_size, 1, &text_size);
        }
        if (text && text_size) {
            if (text_size >= sizeof(event->text)) {
                (void)wa_save_long_text((const uint8_t *)event->msg_id, wa_strlen(event->msg_id),
                                        text, text_size, event->local_media_path,
                                        sizeof(event->local_media_path));
                text_size = sizeof(event->text) - 1;
                while (text_size && ((uint8_t)text[text_size] & 0xC0u) == 0x80u) text_size--;
            }
            wa_memcpy(event->text, text, text_size);
            event->text[text_size] = 0;
            event->is_audio = 0;
            event->is_photo = 0;
        } else {
            uint32_t image_size;
            const uint8_t *image = wa_history_bytes(body, body_size, 3, &image_size);
            if (image) {
                wa_photo_label(image, image_size, event->text, sizeof(event->text));
                event->is_photo = 1;
                event->is_audio = 0;
                wa_save_media(image, image_size, event->local_media_path, 0);
            } else if ((image = wa_history_bytes(body, body_size, 9, &image_size)) != 0) {
                wa_video_label(image, image_size, event->text, sizeof(event->text));
                event->is_photo = 1;          /* video: kept like a photo (.VID record) */
                event->is_audio = 0;
                wa_save_media(image, image_size, event->local_media_path, 2);
            } else {
                uint32_t audio_size;
                const uint8_t *audio = wa_history_bytes(body, body_size, 8, &audio_size);
                if (audio) {
                    wa_voice_label(audio, audio_size, event->text, sizeof(event->text));
                    event->is_audio = 1;
                    event->is_photo = 0;
                    wa_save_media(audio, audio_size, event->local_media_path, 1);
                } else {
                    uint32_t sticker_size;
                    const uint8_t *sticker = wa_history_bytes(body, body_size, 26, &sticker_size);
                    if (sticker) {
                        wa_strlcpy(event->text, "[Sticker]", sizeof(event->text));
                        event->is_audio = event->is_photo = 0;
                        event->is_sticker = 1;
                        wa_cache_preview(sticker, sticker_size, event->local_media_path, 1);
                    } else if (wa_message_is_silent(body, body_size)) {
                        /* key distribution only: nothing to show */
                        wa_signal_zero(plain, (uint32_t)size);
                        return 1;
                    } else {
                        /* decrypted, but a kind we do not render (reaction, poll, ...) */
                        uint32_t other;
                        event->is_audio = event->is_photo = 0;
                        if (wa_history_bytes(body, body_size, 46, &other)) {
                            wa_signal_zero(plain, (uint32_t)size);
                            return 1;               /* reactions are not chat messages */
                        }
                        wa_strlcpy(event->text, "[Messaggio non supportato]", sizeof(event->text));
                    }
                }
            }
        }
    }
    wa_signal_zero(plain, (uint32_t)size);
    return result;
}

/* v406: silenced chats and groups. WA_MUTE.DAT = {magic, n, {jid hash, until}[64]};
 * until = unix time, 0xFFFFFFFF = always. A muted chat still receives and counts
 * its messages, but never rings or vibrates and stays out of the standby badge. */
#define WA_MUTE_MAGIC 0x3154554Du /* "MUT1" */
#define WA_MUTE_MAX   64u
static struct { uint32_t magic, n; struct { uint32_t h, until; } e[WA_MUTE_MAX]; } g_mute;
static uint8_t g_mute_loaded, g_last_muted;

static uint32_t wa_mute_hash(const char *jid) {
    uint32_t h = 2166136261u;
    for (; *jid; jid++) h = (h ^ (uint8_t)*jid) * 16777619u;
    return h ? h : 1u;
}
static void wa_mute_load(void) {
    if (g_mute_loaded) return;
    g_mute_loaded = 1;
    wa_memset(&g_mute, 0, sizeof(g_mute));
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_MUTE.DAT", p, 32);
    uint32_t h = G->fs_open(p, 0x31u), got = 0;
    if (!h) return;
    if (G->fs_read(h, &g_mute, sizeof(g_mute), &got) || got != sizeof(g_mute) ||
        g_mute.magic != WA_MUTE_MAGIC || g_mute.n > WA_MUTE_MAX) wa_memset(&g_mute, 0, sizeof(g_mute));
    G->fs_close(h);
}
static void wa_mute_save(void) {
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_MUTE.DAT", p, 32);
    uint32_t h = G->fs_open(p, 0x22u), w = 0;
    if (!h) h = G->fs_open(p, 0x12u);
    if (!h) return;
    g_mute.magic = WA_MUTE_MAGIC;
    (void)G->fs_write(h, &g_mute, sizeof(g_mute), &w);
    G->fs_close(h);
}
/* 0 = not muted, otherwise the end time (0xFFFFFFFF = always) */
static uint32_t wa_muted_until(const char *jid) {
    wa_mute_load();
    uint32_t h = wa_mute_hash(jid), now = G->get_unix_time ? G->get_unix_time() : 0u;
    for (uint32_t i = 0; i < g_mute.n; i++)
        if (g_mute.e[i].h == h)
            return (g_mute.e[i].until == 0xFFFFFFFFu || !now || g_mute.e[i].until > now) ? g_mute.e[i].until : 0u;
    return 0u;
}
static void wa_mute_set(const char *jid, uint32_t until) {
    wa_mute_load();
    uint32_t h = wa_mute_hash(jid), now = G->get_unix_time ? G->get_unix_time() : 0u;
    uint32_t i = 0, j = 0;
    for (; i < g_mute.n; i++) {   /* drop this chat and every expired entry */
        if (g_mute.e[i].h == h) continue;
        if (g_mute.e[i].until != 0xFFFFFFFFu && now && g_mute.e[i].until <= now) continue;
        g_mute.e[j++] = g_mute.e[i];
    }
    g_mute.n = j;
    if (until && g_mute.n < WA_MUTE_MAX) { g_mute.e[g_mute.n].h = h; g_mute.e[g_mute.n].until = until; g_mute.n++; }
    wa_mute_save();
}
/* Chat menu entry: choose how long, or turn notifications back on. */
static void wa_mute_menu(const wa_chat_t *ch) {
    if (wa_muted_until(ch->jid)) {
        if (wa_confirm("Riattivare le notifiche?")) {
            wa_mute_set(ch->jid, 0);
            G->popup_message("Notifiche", "Notifiche riattivate", ch->name, 0);
        }
        return;
    }
    static const char *const o[4] = {"Per 8 ore", "Per 1 settimana", "Sempre", "Annulla"};
    int c = wa_choice_list("Silenzia notifiche", o, 4);
    if (c < 0 || c > 2) return;
    uint32_t now = G->get_unix_time ? G->get_unix_time() : 0u;
    if (c < 2 && now < 1600000000u) {   /* clock not set: a time limit would be wrong */
        G->popup_message("Notifiche", "Ora non impostata", "Scegli \"Sempre\"", 1);
        return;
    }
    wa_mute_set(ch->jid, c == 0 ? now + 8u * 3600u : c == 1 ? now + 7u * 86400u : 0xFFFFFFFFu);
    G->popup_message("Notifiche", "Chat silenziata", ch->name, 0);
}

static void wa_remember_notice(int slot) {
    uint16_t path[32];
    to_u16("D:\\Z1010\\WA_NOTICE.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x22u);
    if (!h) h = G->fs_open(path, 0x12u);
    if (!h) return;
    uint32_t written = 0;
    (void)G->fs_write(h, wa_chat_at(slot)->jid, sizeof(wa_chat_at(slot)->jid), &written);
    G->fs_close(h);
}

static int wa_notice_chat(void) {
    uint16_t path[32];
    char jid[44];
    to_u16("D:\\Z1010\\WA_NOTICE.DAT", path, 32);
    uint32_t h = G->fs_open(path, 0x31u), got = 0;
    if (!h) return -1;
    uint32_t rc = G->fs_read(h, jid, sizeof(jid), &got);
    G->fs_close(h);
    if (rc || got != sizeof(jid) || jid[sizeof(jid) - 1]) return -1;
    for (uint32_t i = 0; i < db.chat_cnt; i++)
        if (wa_chat_at(i)->unread && wa_streq(jid, wa_chat_at(i)->jid)) return (int)i;
    return -1;
}

/* v406: contacts' status updates, last 24 hours. WA_STAT.DAT = wa_status_t[WA_ST_MAX]. */
#define WA_ST_MAX 40
typedef struct {
    uint32_t stamp;
    uint8_t  kind, seen, pad[2];  /* kind: 0 text, 1 voice, 2 photo, 3 other (video...) */
    char who[48], name[24], id[32], text[96], path[48];
} wa_status_t;
static wa_status_t g_st[WA_ST_MAX];

static void wa_status_io(int write) {
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_STAT.DAT", p, 32);
    uint32_t h = G->fs_open(p, write ? 0x22u : 0x31u), n = 0;
    if (!h && write) h = G->fs_open(p, 0x12u);
    if (!h) { if (!write) wa_memset(g_st, 0, sizeof(g_st)); return; }
    if (write) (void)G->fs_write(h, g_st, sizeof(g_st), &n);
    else if (G->fs_read(h, g_st, sizeof(g_st), &n) || n != sizeof(g_st)) wa_memset(g_st, 0, sizeof(g_st));
    G->fs_close(h);
    if (!write)
        for (int i = 0; i < WA_ST_MAX; i++) {   /* never trust strings from the file */
            g_st[i].who[47] = g_st[i].name[23] = g_st[i].id[31] = g_st[i].text[95] = g_st[i].path[47] = 0;
            if (g_st[i].kind > 3) g_st[i].stamp = 0;
        }
}

static int wa_status_alive(const wa_status_t *st, uint32_t now) {
    return st->stamp && (!now || now < st->stamp || now - st->stamp < 86400u);
}

static void wa_find_chat_name_for(const char *jid, char *out, uint32_t cap);
static void wa_status_add(const wa_event_t *ev) {
    wa_status_io(0);
    uint32_t now = G->get_unix_time ? G->get_unix_time() : 0u;
    char who[48];
    wa_strlcpy(who, ev->participant, sizeof(who));
    for (char *p = who; *p; p++) if (*p == ':') {                 /* drop ":device" */
        char *q = p; while (*q && *q != '@') q++;
        while ((*p++ = *q++) != 0) {}
        break;
    }
    int slot = -1;
    for (int i = 0; i < WA_ST_MAX; i++)
        if (wa_status_alive(&g_st[i], now) && wa_streq(g_st[i].id, ev->msg_id) && wa_streq(g_st[i].who, who)) return;
    for (int i = 0; i < WA_ST_MAX && slot < 0; i++)          /* a free or expired slot */
        if (!wa_status_alive(&g_st[i], now)) slot = i;
    for (int i = 0; i < WA_ST_MAX && slot < 0; i++) {        /* else replace the oldest */
        int o = 0;
        for (int j = 1; j < WA_ST_MAX; j++) if (g_st[j].stamp < g_st[o].stamp) o = j;
        slot = o;
    }
    wa_status_t *st = &g_st[slot];
    wa_memset(st, 0, sizeof(*st));
    st->stamp = ev->message_time ? ev->message_time : (now ? now : 1u);
    st->kind = ev->is_photo ? 2 : ev->is_audio ? 1 : wa_streq(ev->text, "[Messaggio non supportato]") ? 3 : 0;
    wa_strlcpy(st->who, who, sizeof(st->who));
    wa_strlcpy(st->id, ev->msg_id, sizeof(st->id));
    wa_strlcpy(st->text, st->kind == 3 ? "Messaggio non supportato" : ev->text, sizeof(st->text));
    wa_strlcpy(st->path, ev->local_media_path, sizeof(st->path));
    wa_find_chat_name_for(who, st->name, sizeof(st->name));
    if (!st->name[0] && ev->push_name[0] && !wa_streq(ev->push_name, ev->participant))
        wa_strlcpy(st->name, ev->push_name, sizeof(st->name));
    wa_status_io(1);
}

static void wa_find_chat_name_for(const char *jid, char *out, uint32_t cap) {
    int pc = wa_find_chat(jid);
    out[0] = 0;
    if (pc >= 0) wa_strlcpy(out, wa_chat_at((unsigned)pc)->name, cap);
}

static int wa_store_received(wa_event_t *event) {
    uint8_t digest[32];
    int identified = event->from_jid[0] && event->msg_id[0];
    if (identified) {
        wa_seen_key('M',event->from_jid,(const uint8_t *)event->msg_id,wa_strlen(event->msg_id),digest);
        if (wa_seen_record(digest,0)) return 0;
    }
    g_status_event = 0;
    int history = wa_process_secure_message(event);
    if (g_status_event) {
        g_status_event = 0;
        if (!history && event->from_jid[0]) wa_status_add(event);
        if (identified) wa_seen_record(digest, 1);
        return 0;
    }
    if (history) {
        if (identified && history==2) wa_seen_record(digest,1);
        return history==2;
    }
    if (event->from_jid[0]) {
        int group = wa_is_group_jid(event->from_jid);
        if (group && event->participant[0]) {
            /* "Name: text" so the reader knows who wrote in the group */
            char who[48];
            wa_strlcpy(who, event->participant, sizeof(who));
            for (char *p = who; *p; p++) if (*p == ':') {        /* drop ":device" */
                char *q = p; while (*q && *q != '@') q++;
                while ((*p++ = *q++) != 0) {}
                break;
            }
            int pc = wa_find_chat(who);
            const char *name = pc >= 0 ? wa_chat_at((unsigned)pc)->name :
                               (event->push_name[0] && !wa_streq(event->push_name, event->from_jid) ? event->push_name : 0);
            char phone[24];
            if (!name) { wa_display_phone(who, phone, sizeof(phone)); name = phone; }
            char line[sizeof(event->text)];
            uint32_t n = 0;
            for (const char *p = name; *p && n < 28; p++) line[n++] = *p;
            line[n++] = ':'; line[n++] = ' ';
            const char *src = event->text;
            while (*src && n + 1 < sizeof(line)) line[n++] = *src++;
            /* cut before a UTF-8 sequence that did not fit */
            if (*src && n && ((uint8_t)src[0] & 0xC0u) == 0x80u) {
                while (n && ((uint8_t)line[n - 1] & 0xC0u) == 0x80u) n--;
                if (n && ((uint8_t)line[n - 1] & 0x80u)) n--;
            }
            line[n] = 0;
            wa_strlcpy(event->text, line, sizeof(event->text));
        }
        char gname[24];
        if (group) {
            /* the group subject comes with the history sync; until then a readable label */
            uint32_t n = wa_strlen(event->from_jid);
            wa_strlcpy(gname, "Gruppo ", sizeof(gname));
            uint32_t at = 0; while (at < n && event->from_jid[at] != '@') at++;
            uint32_t from = at > 4 ? at - 4 : 0, g = wa_strlen(gname);
            while (from < at && g + 1 < sizeof(gname)) gname[g++] = event->from_jid[from++];
            gname[g] = 0;
        }
        int ci = wa_db_find_or_add_chat(event->from_jid, group ? (wa_find_chat(event->from_jid) >= 0 ? 0 : gname) : event->push_name);
        if (wa_db_add_msg_ex(ci, 0, event->is_sticker ? 3 : event->is_audio ? 1 : event->is_photo ? 2 : 0,
                             event->text, event->local_media_path) == 0) {
            if (identified) wa_seen_record(digest,1);
            g_last_muted = wa_muted_until(event->from_jid) != 0u;
            if (G->is_bg_poll && !g_last_muted) wa_remember_notice(ci);
            return 2;
        }
    }
    return 0;
}

/* ---- Native WhatsApp 1:1 Voice Calls (Opus 8 kHz + VoLTE DSP + DTLS/SCTP/SRTP) ---- */
static char     g_call_id[36], g_call_from[48], g_call_name[28];
static uint32_t g_call_time;
static uint8_t  g_call_pending;
static uint8_t  g_call_key[32];
static uint8_t  g_call_key_ok;

static void wa_call_note(const char *jid, const char *name, const char *text) {
    int ci = wa_db_find_or_add_chat(jid, name);
    if (ci >= 0 && wa_db_add_msg(ci, 0, 0, text) == 0) (void)wa_db_save();
}

static int wa_decrypt_offer_call_key(const char *peer_jid, uint8_t out_key[32]) {
    if (!wa.call_relay.has_enc || wa.call_relay.enc_len == 0) return -1;
    int slot = wa_db_find_or_add_chat(peer_jid, g_call_name);
    if (slot < 0) return -1;
    wa_contact_signal_t state;
    int have_state = (wa_contact_signal_load((unsigned)slot, &state) == 0);
    if (!have_state && !wa.call_relay.enc_is_pkmsg) return -1;
    uint8_t plain[256];
    int opened = -1;
    if (wa.call_relay.enc_is_pkmsg) {
        if (have_state) {
            opened = wa_signal_open_prekey(&wa.sess, state.peer, wa.call_relay.enc_buf,
                                           wa.call_relay.enc_len, plain, sizeof(plain), &state.receive);
        } else if (wa_signal_prekey_identity(wa.call_relay.enc_buf, wa.call_relay.enc_len, state.peer) == 0) {
            wa_memcpy(state.owner, wa.sess.ident_pub, 32);
            opened = wa_signal_open_prekey(&wa.sess, state.peer, wa.call_relay.enc_buf,
                                           wa.call_relay.enc_len, plain, sizeof(plain), &state.receive);
        }
    } else {
        wa_signal_frame_t frame;
        if (wa_signal_parse_frame(wa.call_relay.enc_buf, wa.call_relay.enc_len, &frame) == 0) {
            wa_signal_receiver_t next = state.receive;
            opened = wa_signal_open_chain(&wa.sess, &next, &frame,
                                          wa.call_relay.enc_buf, wa.call_relay.enc_len,
                                          plain, sizeof(plain));
            if (opened > 0) state.receive = next;
        }
    }
    if (opened <= 0) return -1;
    (void)wa_contact_signal_save((unsigned)slot, &state);
    return wa_voip_extract_call_key(plain, (uint32_t)opened, out_key);
}

static void wa_ring_pending_call(void) {
    if (!g_call_pending) return;
    g_call_pending = 0;
    char phone[24];
    wa_display_phone(g_call_from, phone, sizeof(phone));
    int ci = wa_db_find_or_add_chat(g_call_from, g_call_name);
    const char *name = ci >= 0 ? wa_chat_at((unsigned)ci)->name : g_call_name;
    int choice = 2;
    if (G->abi_version >= 11u && G->app_incoming_call)
        choice = G->app_incoming_call("Chiamata WhatsApp", name, phone);
    else if (!G->is_bg_poll)
        choice = wa_confirm("Chiamata WhatsApp: rispondere?") ? 1 : 0;
    /* Background polls have a short network budget: renew it after ringing. */
    if (G->is_bg_poll) g_bg_started = G->get_tick();
    if (choice == 1) {
        if (G->abi_version >= 15u && G->volte_start && g_call_key_ok && wa_ensure_online() == 0) {
            int rc = wa_voip_call_run(&wa, G, g_call_id, g_call_from, g_call_from, name, g_call_key, 1);
            wa_call_note(g_call_from, g_call_name,
                         rc == 0 ? "[Chiamata WhatsApp]" : "[Chiamata WhatsApp non riuscita]");
            if (rc < 0 && phone[0] && G->make_call &&
                wa_confirm("Voce WA fallita. Richiamare con SIM?")) {
                G->make_call(phone, name);
            }
        } else {
            if (wa_ensure_online() == 0) (void)wa_reject_call(&wa, g_call_id, g_call_from);
            wa_call_note(g_call_from, g_call_name, "[Chiamata WhatsApp: richiamato con SIM]");
            if (phone[0] && G->abi_version >= 8u && G->make_call) G->make_call(phone, name);
            else G->popup_message("Chiamata", "Chiave chiamata non pronta", "Serve sessione chat attiva", 1);
        }
    } else if (choice == 0) {
        if (wa_ensure_online() == 0) (void)wa_reject_call(&wa, g_call_id, g_call_from);
        wa_call_note(g_call_from, g_call_name, "[Chiamata WhatsApp rifiutata]");
    } else {
        wa_call_note(g_call_from, g_call_name, "[Chiamata WhatsApp persa]");
    }
    g_call_key_ok = 0;
}

static void wa_place_voip_call(const wa_chat_t *ch) {
    if (!ch || !ch->jid[0]) return;
    if (G->abi_version < 15u || !G->volte_start || !G->opus_8k_begin) {
        G->popup_message("WhatsApp Voce", "Serve firmware v271+", "", 1);
        return;
    }
    wa_contact_signal_t state;
    int slot = wa_db_find_or_add_chat(ch->jid, ch->name);
    if (slot < 0 || wa_contact_signal_load((unsigned)slot, &state) < 0) {
        G->popup_message("WhatsApp Voce", "Sessione cifrata assente", "Scambia prima un messaggio", 1);
        return;
    }
    if (!state.sender_ready || !wa_signal_equal(state.sender_peer_ratchet, state.receive.ratchet, 32)) {
        static const char label[] = "Z1010 WhatsApp contact ratchet";
        uint8_t seed[32], priv[32];
        wa_hmac_sha256(wa.sess.noise_priv, 32, state.receive.root, 32, seed);
        wa_hmac_sha256(seed, 32, (const uint8_t *)label, sizeof(label) - 1, priv);
        int ok = wa_signal_start_sender(&state.receive, priv, &state.sender);
        wa_signal_zero(seed, sizeof(seed));
        wa_signal_zero(priv, sizeof(priv));
        if (ok < 0) { G->popup_message("WhatsApp Voce", "Errore ratchet E2E", "", 1); return; }
        state.sender_ready = 1;
        wa_memcpy(state.sender_peer_ratchet, state.receive.ratchet, 32);
    }
    if (wa_ensure_online() != 0) {
        G->popup_message("WhatsApp Voce", "Non connesso", "", 1);
        return;
    }
    uint8_t call_key[32], pb[36], frame[384], next_chain[32];
    wa_voip_rand_bytes(call_key, 32);
    /* Message{ field 10 Call{ field 1 call_key (32 bytes) } } */
    pb[0] = 0x52u; pb[1] = 0x22u; pb[2] = 0x0Au; pb[3] = 0x20u;
    wa_memcpy(pb + 4, call_key, 32);
    int flen = wa_signal_seal_request(state.sender.chain, wa.sess.ident_pub, state.peer,
                                      state.sender.public_key, state.sender.counter, 0,
                                      pb, 36, frame, next_chain);
    if (flen <= 0) { G->popup_message("WhatsApp Voce", "Errore cifratura chiave", "", 1); return; }
    wa_memcpy(state.sender.chain, next_chain, 32);
    wa_signal_zero(next_chain, 32);
    state.sender.counter++;
    if (wa_contact_signal_save(slot, &state) < 0) return;

    char call_id[33];
    static const char hex[] = "0123456789ABCDEF";
    uint8_t cid_raw[16];
    wa_voip_rand_bytes(cid_raw, 16);
    for (int i = 0; i < 16; i++) {
        call_id[i * 2]     = hex[cid_raw[i] >> 4];
        call_id[i * 2 + 1] = hex[cid_raw[i] & 15u];
    }
    call_id[32] = 0;

    wa_memset(&wa.call_relay, 0, sizeof(wa.call_relay));
    if (wa_send_call_offer(&wa, call_id, ch->jid, wa.sess.jid, frame, (uint32_t)flen, 0) < 0) {
        G->popup_message("WhatsApp Voce", "Invio offerta fallito", "", 1);
        return;
    }
    int rc = wa_voip_call_run(&wa, G, call_id, ch->jid, wa.sess.jid, ch->name, call_key, 0);
    wa_call_note(ch->jid, ch->name, rc == 0 ? "[Chiamata WhatsApp effettuata]"
                                            : "[Chiamata WhatsApp non riuscita]");
}

/* Offers delivered late (offline queue) are followed by their terminate in
 * the same burst; only a call that is still recent and not ended rings. */
static void wa_track_call(const wa_event_t *event) {
    if (event->type == WA_EV_CALL_OFFER && event->msg_id[0]) {
        uint32_t now = G->get_unix_time ? G->get_unix_time() : 0;
        int stale = now > 1600000000u && event->message_time &&
                    (now > event->message_time + 60u || event->message_time > now + 600u);
        if (stale) {
            wa_call_note(event->from_jid, event->push_name, "[Chiamata WhatsApp persa]");
            return;
        }
        wa_strlcpy(g_call_id, event->msg_id, sizeof(g_call_id));
        wa_strlcpy(g_call_from, event->from_jid, sizeof(g_call_from));
        wa_strlcpy(g_call_name, event->push_name, sizeof(g_call_name));
        g_call_time = G->get_tick();
        g_call_pending = 1;
        g_call_key_ok = (wa_decrypt_offer_call_key(g_call_from, g_call_key) == 0) ? 1u : 0u;
        /* Eagerly preaccept so the offer stays alive and joins relay election while ringing! */
        const char *to = wa.call_relay.offer_from[0] ? wa.call_relay.offer_from : g_call_from;
        (void)wa_send_call_preaccept(&wa, g_call_id, to, g_call_from);
    } else if (event->type == WA_EV_CALL_END && g_call_pending && wa_streq(event->msg_id, g_call_id)) {
        g_call_pending = 0;
        g_call_key_ok = 0;
        wa_call_note(g_call_from, g_call_name, "[Chiamata WhatsApp persa]");
    }
}

/* Send the deferred <ack> of the last <message>, unless its history
 * could not be imported (then WhatsApp must redeliver it). */
static void wa_flush_message_ack(void) {
    if (wa.pending_ack_id[0] && !g_hist_postponed && wa.sock != -1 && wa.sock != 0)
        (void)wa_send_ack(&wa, "message", wa.pending_ack_id, wa.pending_ack_from);
    wa.pending_ack_id[0] = 0;
}

/* Return -1 when this connection can no longer be read, 1 on an
 * imported history chunk, 2 on a saved message, or 0 for another frame. */
static int wa_poll_once_and_store(void) {
    if (wa_ensure_online() != 0) return -1;
    wa_event_t event;
    if (wa_poll_frame(&wa, &event) < 0 ||
        event.type == WA_EV_RECONNECT || event.type == WA_EV_AUTH_FAILURE) {
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
        return -1;
    }
    if (event.type == WA_EV_TEXT_ACK) return 3;
    if (event.type == WA_EV_TEXT_REJECTED) return 4;
    if (event.type == WA_EV_MEDIA_CONN) return 5;
    if (event.type == WA_EV_CALL_OFFER || event.type == WA_EV_CALL_END) {
        wa_track_call(&event);
        if (event.type == WA_EV_CALL_OFFER && g_call_pending && !G->is_bg_poll) {
            /* Give the offline burst 1.5 s to deliver a matching terminate. */
            if (G->sock_io_timeout && G->sock_io_timeout(wa.sock, 1500u) == 0) {
                for (int i = 0; i < 6 && g_call_pending; i++) {
                    wa_event_t next;
                    if (wa_poll_frame(&wa, &next) < 0) {
                        zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
                        break;
                    }
                    if (next.type == WA_EV_CALL_END || next.type == WA_EV_CALL_OFFER) wa_track_call(&next);
                    else if (next.type == WA_EV_MESSAGE) {
                        g_hist_postponed = 0;
                        (void)wa_store_received(&next);
                        wa_flush_message_ack();
                    } else wa.pending_ack_id[0] = 0;
                }
            }
            if (g_call_pending) wa_ring_pending_call();
        }
        return 0;
    }
    if (event.type != WA_EV_MESSAGE) return 0;
    g_hist_postponed = 0;
    int stored = wa_store_received(&event);
    wa_flush_message_ack();
    if (g_hist_postponed && !G->is_bg_poll) {
        /* Unacked messages are only redelivered on a new connection. */
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
    }
    return stored;
}

static void wa_receive_history_window(void) {
    if (G->abi_version < 5u || !G->sock_io_timeout) {
        /* Without socket timeouts a read could block the phone forever. */
        G->popup_message("Cronologia", "Serve firmware v171", "Aggiorna il firmware", 1);
        return;
    }
    /* After pairing, the primary phone needs several seconds (often 10-40 s)
     * to build and upload the history. The old window stopped at the first
     * 2.5 s pause or after 16 frames, before the history arrived.
     * Like the PC test: wait up to 120 s; on a read timeout or a dropped
     * socket reconnect, and the server redelivers unacknowledged messages. */
    const uint32_t window_ms = 120000u;
    uint32_t start = G->get_tick();
    int imported = 0, failures = 0;
    uint32_t last_chunk = start;
    g_hist_found = 0; g_hist_failed = 0;
    g_in_history_sync = 1;
    while ((uint32_t)(G->get_tick() - start) < window_ms) {
        /* History received and no new chunk for 25 s: the sync is complete.
         * Service frames after a reconnect must not keep the window open. */
        if (imported && (uint32_t)(G->get_tick() - last_chunk) > 25000u) break;
        uint32_t key = G->poll_key();
        if (key == KEY_SOFTR || key == KEY_CALL) break;
        char line[40];
        unsigned secs = (unsigned)((G->get_tick() - start) / 1000u), lp = 0;
        {
            const char *pfx = "Chat salvate: ";
            while (*pfx) line[lp++] = *pfx++;
            char d[8]; int dn = 0; unsigned v = (unsigned)db.chat_cnt;
            do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
            while (dn) line[lp++] = d[--dn];
            line[lp++] = ' '; line[lp++] = '(';
            v = secs; do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
            while (dn) line[lp++] = d[--dn];
            line[lp++] = 's'; line[lp++] = ')'; line[lp] = 0;
        }
        wa_banner(imported ? "Download cronologia..." : "Attendo cronologia...", line);
        {
            uint32_t pct = imported ? (imported * 22u) : (secs * 2u);
            if (pct > 180u) pct = 180u;
            G->rect(24, 178, 180, 6, COL_LGRAY);
            G->rect(24, 178, (int)pct, 6, COL_WA_GREEN);
            G->present();
        }
        if (wa_ensure_online() != 0) {
            if (++failures > 4) break;
            G->sleep_ms(1000u);
            continue;
        }
        /* 25 s read timeout: keeps the SAME connection alive while the primary
         * phone prepares & uploads multiple history chunks (no reconnect loop!). */
        if (G->sock_io_timeout(wa.sock, 25000u) != 0) {
            g_in_history_sync = 0;
            G->popup_message("Cronologia", "Timeout socket non supportato", "Aggiorna il firmware", 1);
            return;
        }
        int rc = wa_poll_once_and_store();
        if (rc < 0) {
            if (imported && (uint32_t)(G->get_tick() - last_chunk) > 22000u) break;
            if (++failures > 4) break;
            continue;
        }
        failures = 0;
        if (rc == 1) { imported++; last_chunk = G->get_tick(); }
    }
    g_in_history_sync = 0;
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
    }
    if (imported) {
        wa_apply_history_names();
        wa_download_all_avatars(0);
    }
    else if (g_hist_failed)
        G->popup_message("WhatsApp", "Cronologia non completata",
                         "Riaprendo l'app riprova da sola", 1);
    else if (!g_hist_found)
        G->popup_message("WhatsApp", "Cronologia non ancora arrivata",
                         "Riprova: Altro -> Aggiorna messaggi", 0);
}

static unsigned wa_total_unread(void) {
    unsigned unread = 0;
    for (uint32_t i = 0; i < db.chat_cnt; i++)
        if (wa_chat_at(i)->unread && !wa_muted_until(wa_chat_at(i)->jid)) unread += wa_chat_at(i)->unread;
    return unread;
}

static int wa_has_background_api(void) {
    return G->abi_version >= 5u && G->sock_io_timeout && G->register_bg_service &&
           G->set_bg_notify;
}

static void wa_set_unread_badge(unsigned count, int alert) {
    if (wa_has_background_api())
        G->set_bg_notify((uint8_t)(count > 99 ? 99 : count), (uint8_t)alert);
}

static void wa_try_history_on_open(unsigned slot, int retry);

static void wa_show_sticker(const char *path);

static void wa_view_saved_archive(unsigned slot) {
    int count = wa_archive_load(slot);
    if (!count && wa_confirm("Cercare messaggi precedenti?")) {
        wa_try_history_on_open(slot, 1);
        count = wa_archive_load(slot);
    }
    if (!count) {
        G->popup_message("Cronologia", "Nessuna pagina salvata", "", 0);
        wa_messages_load(slot);
        return;
    }
    int selected = count - 1;
    while (1) {
        if (wa_messages[selected].media == 3) wa_show_sticker(wa_messages[selected].audio_path);
        else G->popup_message(wa_messages[selected].out ? "Tu" : wa_chat_at(slot)->name,
                         wa_messages[selected].text, "", 0);
        if (!selected || !wa_confirm("Messaggio precedente?")) break;
        selected--;
    }
    wa_messages_load(slot);
}

#define wa_jpeg_decoder (wa_scratch.media.decoder)
#define wa_jpeg_buffer (wa_scratch.media.buffer)

static void wa_show_stories(void) {
    unsigned slots[WA_STORIES], count=0, selected=0, top=0;
    uint32_t now=G->get_unix_time ? G->get_unix_time() : 0;
    for (unsigned i=0; i<WA_STORIES; i++) if (story_read(i,now)) slots[count++]=i;
    if (!count) { G->popup_message("Le mie storie","Nessuno stato sincronizzato","",0); return; }
    while (story_read(slots[selected],G->get_unix_time())) {
        G->clear(COL_WA_BG);
        G->draw_text(8,8,"Le mie storie",COL_WA_GREEN,1);
        int shown=0;
        if (story.jpeg_size) {
            uint32_t got=0,h=wa_slot_file('J',slots[selected],0x31u);
            if (h) {
                if (!G->fs_read(h,wa_jpeg_buffer,story.jpeg_size,&got) && got==story.jpeg_size)
                    shown=tg_jpeg_draw_rgb565(&wa_jpeg_decoder,wa_jpeg_buffer,got,G->fb,G->screen_w,G->screen_h,(WW - 224) / 2,32,224,140)==0;
                G->fs_close(h);
            }
        }
        if (!shown) G->draw_text(8,84,"Anteprima non disponibile",COL_GRAY,1);
        G->draw_text(8,178,"Visualizzato da",COL_WA_GREEN,1);
        if (!story.count) G->draw_text(8,206,"Nessuna vista ricevuta",COL_GRAY,1);
        for (unsigned j=top;j<story.count && j<top+4;j++) {
            const char *label=story.viewer[j];
            for (unsigned k=0;k<db.chat_cnt;k++) {
                wa_chat_t *ch=wa_chat_at(k);
                if (wa_streq(ch->jid,label)) {label=ch->name;break;}
            }
            G->draw_text(8,204+20*(j-top),label,COL_BLACK,1);
        }
        wa_softkeys(count>1?"< > Storia":"","Indietro"); G->present();
        uint32_t key=wa_wait_key();
        if (key==KEY_SOFTR || key==KEY_CALL) break;
        if (key==KEY_DOWN && top+4<story.count) top++;
        if (key==KEY_UP && top) top--;
        if (key==KEY_RIGHT && selected+1<count) { selected++;top=0; }
        if (key==KEY_LEFT && selected) { selected--;top=0; }
    }
}

#include "wa_sticker.inc"

static int wa_draw_message_photo(const uint8_t *jpeg, uint32_t length) {
    G->clear(COL_BLACK);
    if (tg_jpeg_draw_rgb565(&wa_jpeg_decoder, jpeg, length, G->fb,
                           G->screen_w, G->screen_h, (WW - 240) / 2, 24, 240, 256) != 0) return -1;
    wa_softkeys("Foto", "Indietro");
    G->present();
    (void)wa_wait_key();
    return 0;
}

static wjd_ctx_t wa_jpeg_dc;
static int wa_file_read_cb(void *ctx, uint8_t *buf, uint32_t cap) {
    uint32_t got = 0;
    if (G->fs_read(*(uint32_t *)ctx, buf, cap, &got)) return -1;
    return (int)got;
}

/* Show a decrypted JPEG stored on D:. Small files use the full-quality
 * decoder in RAM; big or progressive photos are streamed at 1/8 scale. */
static int wa_draw_photo_file(const char *jpg_path, uint32_t size) {
#ifdef WA_HOST_VIEW_JPEG
    /* 78P01: the phone shows the photo at the screen's resolution */
    if (WA_HOST_VIEW_JPEG(jpg_path) == 0) return 0;
#endif
    uint16_t wide[32];
    to_u16(jpg_path, wide, 32);
    if (size && size <= sizeof(history_inflate_workspace)) {
        uint32_t h = G->fs_open(wide, 0x31u), got = 0;
        if (h) {
            uint32_t rc = G->fs_read(h, history_inflate_workspace, size, &got);
            G->fs_close(h);
            if (!rc && got == size && wa_draw_message_photo(history_inflate_workspace, size) == 0) return 0;
        }
    }
    uint32_t h = G->fs_open(wide, 0x31u);
    if (!h) return -1;
    wa_banner("Foto", "Apertura...");
    wa_memset(&wa_jpeg_dc, 0, sizeof(wa_jpeg_dc));
    wa_jpeg_dc.read = wa_file_read_cb;
    wa_jpeg_dc.ctx = &h;
    G->clear(COL_BLACK);
    int rc = wjd_draw(&wa_jpeg_dc, G->fb, G->screen_w, G->screen_h, (WW - 240) / 2, 24, 240, 256);
    G->fs_close(h);
    if (rc != 0) return -1;
    wa_softkeys("Foto", "Indietro");
    G->present();
    (void)wa_wait_key();
    return 0;
}

static void wa_truncate_file(const char *path) {
    uint16_t wide[32]; to_u16(path, wide, 32);
    uint32_t h = G->fs_open(wide, 0x22u);
    if (h) G->fs_close(h);
}

/* Download the encrypted photo to a file, verify it (SHA-256 + HMAC),
 * decrypt it block by block into jpg_path. Nothing is held in RAM whole. */
static int wa_fetch_media_to_file(const wa_media_object_t *photo, const char *jpg_path, int video);
static int wa_fetch_photo_to_file(const wa_media_object_t *photo, const char *jpg_path) {
    return wa_fetch_media_to_file(photo, jpg_path, 0);
}
static int wa_fetch_media_to_file(const wa_media_object_t *photo, const char *jpg_path, int video) {
    const char *keys = video ? "WhatsApp Video Keys" : keys;
    static const char tmp[] = "D:\\Z1010\\WA_MEDIA.TMP";
    uint32_t enc = (photo->length & ~15u) + 26u;
    uint16_t wtmp[32], wjpg[32];
    to_u16(tmp, wtmp, 32);
    to_u16(jpg_path, wjpg, 32);
    uint32_t f = G->fs_open(wtmp, 0x22u);
    if (!f) f = G->fs_open(wtmp, 0x12u);
    if (!f) return -1;
    wa_progress_title = video ? "Video" : "Foto";
    int got = wa_fetch_object("mmg.whatsapp.net", (const uint8_t *)photo->direct_path,
                              wa_strlen(photo->direct_path), 0, enc, enc, f, photo->encrypted_hash);
    wa_progress_title = "Cronologia";
    G->fs_close(f);
    int status = -1;
    if (got == (int)enc) {
        wa_banner(video ? "Video" : "Foto", "Verifica e decifratura...");
        f = G->fs_open(wtmp, 0x31u);
        int ok = f && wa_verify_media_file(f, enc, photo->key, photo->encrypted_hash, keys) == 0;
        if (f) G->fs_close(f);
        if (ok) {
            uint32_t in = G->fs_open(wtmp, 0x31u);
            uint32_t out = G->fs_open(wjpg, 0x22u);
            if (!out) out = G->fs_open(wjpg, 0x12u);
            if (in && out)
                status = wa_decrypt_media_file(in, enc, photo->key, keys,
                                               photo->length, photo->plain_hash, out);
            if (in) G->fs_close(in);
            if (out) G->fs_close(out);
            if (status != 0) wa_truncate_file(jpg_path);
        }
    }
    wa_truncate_file(tmp);
    return status;
}

#ifdef WA_HOST_PLAY_VIDEO
/* 78P01: a received video (.VID record): downloaded once next to it as
 * XXXXXXXX.MP4, then played by the phone's video player. */
static int wa_play_video_record(const char *path) {
    wa_media_object_t v;
    uint16_t wide[48];
    uint32_t got = 0;
    to_u16(path, wide, 48);
    uint32_t h = G->fs_open(wide, 0x31u);
    if (!h) return -1;
    uint32_t rc = G->fs_read(h, &v, sizeof(v), &got);
    G->fs_close(h);
    if (rc || got != sizeof(v) || v.direct_path[sizeof(v.direct_path) - 1]) return -1;
    char mp4[48];
    wa_strlcpy(mp4, path, sizeof(mp4));
    wa_memcpy(mp4 + wa_strlen(mp4) - 3, "MP4", 3);
    to_u16(mp4, wide, 48);
    if (WA_HOST_FILE_SIZE(mp4) != (long)v.length) {
        if (v.direct_path[0] != '/' || v.direct_path[1] == '/') {
            G->popup_message("Video", "Video non piu' disponibile", "", 1);
            return 0;
        }
        if (wa_ensure_online() != 0 || wa_fetch_media_to_file(&v, mp4, 1) != 0) {
            G->popup_message("Video", "Download non riuscito", "Riprova con la rete", 1);
            return 0;
        }
    }
    if (WA_HOST_PLAY_VIDEO(mp4) != 0) G->popup_message("Video", "Formato non riproducibile", "", 1);
    return 0;
}
#endif

static void wa_show_photo_preview(const char *path) {
#ifdef WA_HOST_PLAY_VIDEO
    {
        uint32_t pl = wa_strlen(path);
        if (pl > 4 && wa_streq(path + pl - 4, ".VID") && wa_play_video_record(path) == 0) return;
    }
#endif
    uint16_t wide[48];
    char preview[48];
    wa_strlcpy(preview, path, sizeof(preview));
    to_u16(path, wide, 48);
    uint32_t h = G->fs_open(wide, 0x31u), got = 0;
    uint32_t path_len = wa_strlen(path);
    if (h && path_len > 4 && path_len < 40 && wa_streq(path + path_len - 4, ".PIC")) {
        wa_media_object_t photo;
        uint32_t rc = G->fs_read(h, &photo, sizeof(photo), &got);
        G->fs_close(h);
        h = 0;
        if (!rc && got == sizeof(photo) && !photo.preview[sizeof(photo.preview) - 1] &&
            !photo.direct_path[sizeof(photo.direct_path) - 1]) {
            wa_strlcpy(preview, photo.preview, sizeof(preview));
            /* Full photo cached next to its .PIC record: XXXXXXXX.JPG */
            char jpg[48];
            wa_strlcpy(jpg, path, sizeof(jpg));
            wa_memcpy(jpg + path_len - 3, "JPG", 3);
            if (photo.length && wa_draw_photo_file(jpg, photo.length) == 0) return;
            if (photo.length && photo.length <= 8u * 1024u * 1024u && photo.direct_path[0] == '/' &&
                photo.direct_path[1] != '/' && wa_ensure_online() == 0 &&
                wa_fetch_photo_to_file(&photo, jpg) == 0 &&
                wa_draw_photo_file(jpg, photo.length) == 0) return;
        }
        if (preview[0] && !wa_streq(preview, path)) {
            to_u16(preview, wide, 48);
            h = G->fs_open(wide, 0x31u);
        }
    }
    uint32_t rc = h ? G->fs_read(h, wa_jpeg_buffer, sizeof(wa_jpeg_buffer), &got) : 1;
    if (h) G->fs_close(h);
    if (!rc && got && !wa_draw_message_photo(wa_jpeg_buffer, got)) return;
    G->popup_message("Foto", "Anteprima non disponibile", "", 0);
}

static void wa_wav_le(uint8_t *bytes, uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; i++) bytes[i] = (uint8_t)(value >> (i * 8));
}

static int wa_ogg_start(wa_ogg_t *ogg, const uint8_t *bytes, uint32_t size,
                        uint32_t *skip) {
    wa_memset(ogg, 0, sizeof(*ogg));
    ogg->input = bytes;
    ogg->size = size;
    uint32_t len;
    uint8_t *packet = wa_jpeg_buffer;
    if (wa_ogg_packet(ogg, packet, 8192, &len) != 1 || len != 19 ||
        !wa_signal_equal(packet, (const uint8_t *)"OpusHead", 8) ||
        packet[8] != 1 || !packet[9] || packet[9] > 2 || packet[18]) return -1;
    *skip = ((uint32_t)packet[10] | (uint32_t)packet[11] << 8) / 3u;
    if (wa_ogg_packet(ogg, packet, 8192, &len) != 1 || len < 8 ||
        !wa_signal_equal(packet, (const uint8_t *)"OpusTags", 8)) return -1;
    return 0;
}

static int wa_ogg_to_wav(const uint8_t *bytes, uint32_t size) {
    if (G->abi_version < 7u || !G->opus_begin || !G->opus_packet_samples ||
        !G->opus_decode_packet) return -1;
    wa_ogg_t ogg;
    uint32_t skip, len, total = 0;
    if (wa_ogg_start(&ogg, bytes, size, &skip) < 0) return -1;
    int packet;
    while ((packet = wa_ogg_packet(&ogg, wa_jpeg_buffer, 8192, &len)) == 1) {
        int samples = G->opus_packet_samples(wa_jpeg_buffer, len);
        if (samples <= 0 || samples > 1920 ||
            (uint32_t)samples > 16000u * 180u - total) return -1;
        total += (uint32_t)samples;
    }
    if (packet < 0 || !ogg.opened || total <= skip) return -1;
    const uint8_t *last = bytes + ogg.page;
    uint32_t granule = wa_ogg_le32(last + 6);
    /* Some encoders (WhatsApp Android) put a final granule a little past the
     * decoded samples (pre-skip counted twice): play what was decoded. */
    if (!wa_ogg_le32(last + 10) && granule / 3u > total && granule / 3u - total <= 2000u)
        granule = total * 3u;
    if (wa_ogg_le32(last + 10) || granule / 3u > total || granule / 3u <= skip)
        return -1;
    uint32_t remaining = granule / 3u - skip;
    if (wa_ogg_start(&ogg, bytes, size, &skip) < 0 || G->opus_begin() != 0)
        return -1;

    uint8_t header[44] = {
        'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
        1,0,1,0,128,62,0,0,0,125,0,0,2,0,16,0,'d','a','t','a'
    };
    wa_wav_le(header + 4, 36 + remaining * 2, 4);
    wa_wav_le(header + 40, remaining * 2, 4);
    uint16_t wide[40];
    to_u16("D:\\Z1010\\WA_OPUS.WAV", wide, 40);
    uint32_t h = G->fs_open(wide, 0x22u), written = 0;
    if (!h) h = G->fs_open(wide, 0x12u);
    if (!h) return -1;
    int rc = -1;
    if (G->fs_write(h, header, sizeof(header), &written) || written != sizeof(header)) goto done;
    int16_t *pcm = (int16_t *)(void *)(wa_jpeg_buffer + 8192);
    while (remaining && wa_ogg_packet(&ogg, wa_jpeg_buffer, 8192, &len) == 1) {
        int decoded = G->opus_decode_packet(wa_jpeg_buffer, len, pcm, 1920);
        if (decoded <= 0 || decoded > 1920) goto done;
        uint32_t drop = skip < (uint32_t)decoded ? skip : (uint32_t)decoded;
        skip -= drop;
        uint32_t count = (uint32_t)decoded - drop;
        if (count > remaining) count = remaining;
        if (count && (G->fs_write(h, pcm + drop, count * 2, &written) || written != count * 2))
            goto done;
        remaining -= count;
    }
    if (!remaining) rc = 0;
done:
    G->fs_close(h);
    wa_signal_zero(wa_jpeg_buffer, sizeof(wa_jpeg_buffer));
    return rc;
}

static int wa_fetch_audio_to_file(const wa_media_object_t *media, const char *dec_path) {
    static const char tmp[] = "D:\\Z1010\\WA_AUD.TMP";
    uint32_t enc = (media->length & ~15u) + 26u;
    uint16_t wtmp[32], wdec[32];
    to_u16(tmp, wtmp, 32);
    to_u16(dec_path, wdec, 32);
    uint32_t f = G->fs_open(wtmp, 0x22u);
    if (!f) f = G->fs_open(wtmp, 0x12u);
    if (!f) return -1;
    wa_progress_title = "Vocale";
    int got = wa_fetch_object("mmg.whatsapp.net", (const uint8_t *)media->direct_path,
                              wa_strlen(media->direct_path), 0, enc, enc, f, media->encrypted_hash);
    wa_progress_title = "Cronologia";
    G->fs_close(f);
    int status = -1;
    if (got == (int)enc) {
        wa_banner("Vocale", "Decifratura audio...");
        f = G->fs_open(wtmp, 0x31u);
        int ok = f && wa_verify_media_file(f, enc, media->key, media->encrypted_hash, "WhatsApp Audio Keys") == 0;
        if (f) G->fs_close(f);
        if (ok) {
            uint32_t in = G->fs_open(wtmp, 0x31u);
            uint32_t out = G->fs_open(wdec, 0x22u);
            if (!out) out = G->fs_open(wdec, 0x12u);
            if (in && out)
                status = wa_decrypt_media_file(in, enc, media->key, "WhatsApp Audio Keys",
                                               media->length, media->plain_hash, out);
            if (in) G->fs_close(in);
            if (out) G->fs_close(out);
            if (status != 0) wa_truncate_file(dec_path);
        }
    }
    wa_truncate_file(tmp);
    return status;
}

static void wa_play_message_audio(const char *path, const char *title) {
    uint32_t len = wa_strlen(path);
    if (len > 4 && wa_streq(path + len - 4, ".OGG")) { wa_play_local_ogg(path, title); return; }
    if (len < 4 || !wa_streq(path + len - 4, ".AUD")) {
        wa_play_audio_file(path, title);
        return;
    }
    uint16_t wide[48];
    to_u16(path, wide, 48);
    wa_media_object_t media;
    uint32_t h = G->fs_open(wide, 0x31u), got = 0;
    uint32_t rc = h ? G->fs_read(h, &media, sizeof(media), &got) : 1;
    if (h) G->fs_close(h);
    if (rc || got != sizeof(media) || !media.length || media.length > 2u * 1024u * 1024u ||
        media.direct_path[sizeof(media.direct_path) - 1] ||
        media.direct_path[0] != '/' || media.direct_path[1] == '/' || wa_ensure_online() != 0)
        goto unavailable;

    if (media.length <= 65510u) {
        uint32_t expected = (media.length & ~15u) + 26u;
        uint8_t *object = history_inflate_workspace;
        wa_banner("Vocale", "Scarico allegato via 4G...");
        int fetched = wa_fetch_object("mmg.whatsapp.net", (const uint8_t *)media.direct_path,
                                      wa_strlen(media.direct_path), object,
                                      sizeof(history_inflate_workspace), expected, 0, 0);
        int decoded = fetched > 0 ? wa_open_attachment(object, fetched, "WhatsApp Audio Keys",
                             media.key, media.encrypted_hash, media.plain_hash) : -1;
        const char *output = 0;
        if (decoded == (int)media.length && decoded >= 12) {
            if (wa_signal_equal(object, (const uint8_t *)"OggS", 4)) {
                wa_banner("Vocale", "Decodifica OGG/Opus...");
                int result = wa_ogg_to_wav(object, (uint32_t)decoded);
                wa_signal_zero(object, expected);
                if (!result) wa_play_audio_file("D:\\Z1010\\WA_OPUS.WAV", title);
                else G->popup_message("Vocale", "Audio OGG/Opus",
                    G->abi_version < 7u || !G->opus_begin ? "Aggiorna il firmware" : "Decodifica non riuscita", 0);
                return;
            }
            if (wa_signal_equal(object, (const uint8_t *)"RIFF", 4) &&
                wa_signal_equal(object + 8, (const uint8_t *)"WAVE", 4))
                output = "D:\\Z1010\\WA_PLAY.WAV";
            else if (wa_signal_equal(object, (const uint8_t *)"#!AMR", 5))
                output = "D:\\Z1010\\WA_PLAY.AMR";
            else if (wa_signal_equal(object, (const uint8_t *)"ID3", 3) ||
                     (object[0] == 255 && (object[1] & 0xe0u) == 0xe0u))
                output = "D:\\Z1010\\WA_PLAY.MP3";
        }
        if (output) {
            to_u16(output, wide, 48);
            h = G->fs_open(wide, 0x22u);
            if (!h) h = G->fs_open(wide, 0x12u);
            uint32_t written = 0;
            rc = h ? G->fs_write(h, object, (uint32_t)decoded, &written) : 1;
            if (h) G->fs_close(h);
            wa_signal_zero(object, expected);
            if (!rc && written == (uint32_t)decoded) {
                wa_play_audio_file(output, title);
                return;
            }
        } else wa_signal_zero(object, expected);
        goto unavailable;
    }

    /* Audio grande (65 KB..2 MB): scarica e decifra in streaming su file */
    {
        static const char dec_f[] = "D:\\Z1010\\WA_AUD.DEC";
        if (wa_fetch_audio_to_file(&media, dec_f) != 0) goto unavailable;
        to_u16(dec_f, wide, 48);
        h = G->fs_open(wide, 0x31u);
        uint8_t hdr[12] = {0};
        got = 0;
        if (h) { (void)G->fs_read(h, hdr, sizeof(hdr), &got); G->fs_close(h); }
        if (got >= 12) {
            const char *out_ext = 0;
            if (wa_signal_equal(hdr, (const uint8_t *)"RIFF", 4) &&
                wa_signal_equal(hdr + 8, (const uint8_t *)"WAVE", 4)) out_ext = "D:\\Z1010\\WA_PLAY.WAV";
            else if (wa_signal_equal(hdr, (const uint8_t *)"#!AMR", 5)) out_ext = "D:\\Z1010\\WA_PLAY.AMR";
            else if (wa_signal_equal(hdr, (const uint8_t *)"ID3", 3) ||
                     (hdr[0] == 255 && (hdr[1] & 0xe0u) == 0xe0u)) out_ext = "D:\\Z1010\\WA_PLAY.MP3";
            if (out_ext) {
                uint16_t wout[48]; to_u16(out_ext, wout, 48);
                uint32_t hi = G->fs_open(wide, 0x31u);
                uint32_t ho = G->fs_open(wout, 0x22u);
                if (!ho) ho = G->fs_open(wout, 0x12u);
                if (hi && ho) {
                    uint32_t rd = 0, wr = 0;
                    while (G->fs_read(hi, wa_jpeg_buffer, sizeof(wa_jpeg_buffer), &rd) == 0 && rd > 0)
                        (void)G->fs_write(ho, wa_jpeg_buffer, rd, &wr);
                }
                if (hi) G->fs_close(hi);
                if (ho) G->fs_close(ho);
                wa_truncate_file(dec_f);
                wa_play_audio_file(out_ext, title);
                return;
            }
        }
        wa_truncate_file(dec_f);
    }
unavailable:
    G->popup_message("Vocale", "Audio non disponibile", "", 0);
}

static int wa_send_history_request(unsigned slot) {
    uint32_t h = wa_slot_file('H', slot, 0x31u), got = 0;
    wa_history_anchor_t anchor;
    if (!h) return -1;
    uint32_t rc = G->fs_read(h, &anchor, sizeof(anchor), &got);
    G->fs_close(h);
    if (rc || got != sizeof(anchor) || anchor.id[sizeof(anchor.id) - 1] ||
        !g_receiver.receiver.has_root ||
        !wa_signal_equal(g_receiver.receiver.sender, wa.sess.account_sig_key, 32) ||
        !wa.sess.my_user[0]) return -1;

    if (!g_receiver.sender_ready ||
        !wa_signal_equal(g_receiver.sender_peer_ratchet, g_receiver.receiver.ratchet, 32)) {
        /* Domain-separate the outgoing private key from the authenticated
         * DH root and the local device secret. Persist before transmission. */
        static const char label[] = "Z1010 WhatsApp outgoing ratchet";
        uint8_t seed[32], private_key[32];
        wa_hmac_sha256(wa.sess.noise_priv, 32, g_receiver.receiver.root, 32, seed);
        wa_hmac_sha256(seed, 32, (const uint8_t *)label, sizeof(label) - 1, private_key);
        int started = wa_signal_start_sender(&g_receiver.receiver, private_key, &g_receiver.sender);
        wa_signal_zero(seed, sizeof(seed));
        wa_signal_zero(private_key, sizeof(private_key));
        if (started < 0) return -1;
        wa_memcpy(g_receiver.sender_peer_ratchet, g_receiver.receiver.ratchet, 32);
        g_receiver.sender_ready = 1;
    }

    uint8_t frame[384];
    wa_signal_sender_t next;
    int length = wa_signal_prepare_peer_request(&wa.sess, &g_receiver.receiver,
        &g_receiver.sender, wa_chat_at(slot)->jid, &anchor, WA_MAX_MSGS, &next, frame);
    if (length <= 0) return -1;
    char target[44], id[33];
    unsigned n = 0;
    while (wa.sess.my_user[n] >= '0' && wa.sess.my_user[n] <= '9' && n < sizeof(wa.sess.my_user) - 1) {
        target[n] = wa.sess.my_user[n];
        n++;
    }
    if (!n || wa.sess.my_user[n]) return -1;
    wa_strlcpy(target + n, "@s.whatsapp.net", sizeof(target) - n);
    static const char hex[] = "0123456789ABCDEF";
    uint8_t label[32];
    wa_hmac_sha256(g_receiver.sender.chain, 32, (const uint8_t *)target, wa_strlen(target), label);
    /* Match WhatsApp Web's normal 3EB0 message-id form for peer operations. */
    id[0] = '3'; id[1] = 'E'; id[2] = 'B'; id[3] = '0';
    for (unsigned j = 0; j < 18; j++)
        id[4 + j] = hex[(label[j / 2] >> (j & 1 ? 0 : 4)) & 15];
    id[22] = 0;
    g_receiver.sender = next;
    wa_signal_zero((uint8_t *)&next, sizeof(next));
    wa_signal_zero(label, sizeof(label));
    if (wa_receiver_save() < 0) return -1;
    return wa_send_peer_encrypted(&wa, target, id, frame, (uint32_t)length);
}

static uint8_t wa_history_attempted[WA_MAX_CHATS];

static void wa_try_history_on_open(unsigned slot, int retry) {
    if ((!retry && slot < WA_MAX_CHATS && wa_history_attempted[slot]) || !g_receiver.receiver.has_root ||
        G->abi_version < 5u || !G->sock_io_timeout) return;
    if (slot < WA_MAX_CHATS) wa_history_attempted[slot] = 1;
    if (wa_archive_load(slot) > 0) return;
    if (wa_ensure_online() != 0 || G->sock_io_timeout(wa.sock, 2500u) != 0) {
        /* Leave the chat eligible for another attempt when it is reopened. */
        if (slot < WA_MAX_CHATS) wa_history_attempted[slot] = 0;
        return;
    }
    if (wa_send_history_request(slot) == 0) {
        wa_banner("Cronologia", "Cerco messaggi precedenti...");
        for (int i = 0; i < 8; i++) {
            uint32_t key = G->poll_key();
            if (key == KEY_SOFTR || key == KEY_CALL || wa_poll_once_and_store() < 0)
                break;
            if (wa_archive_load(slot) > 0) break;
        }
    }
    /* A delivery ACK is not a history response. If the phone was offline or
     * asleep, allow the user to retry by reopening this chat after waking it. */
    if (wa_archive_load(slot) <= 0) if (slot < WA_MAX_CHATS) wa_history_attempted[slot] = 0;
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
    }
}

/* Reply only after receiving an authenticated Signal message from the
 * contact's primary device. Save the advanced send chain before sending. */
static int wa_reply_text(unsigned slot, const char *text) {
    wa_contact_signal_t state;
    const char *jid = wa_chat_at(slot)->jid;
    char phone[24];
    wa_jid_to_phone(jid, phone, sizeof(phone));
    if (!phone[0] || !wa.sess.paired || G->abi_version < 5u || !G->sock_io_timeout ||
        wa_contact_signal_load(slot, &state) < 0) return -2;
    int result = -2;
    if (!state.receive.ready || !state.receive.has_root ||
        !wa_signal_equal(state.peer, state.receive.sender, 32)) goto done;
    if (!state.sender_ready || !wa_signal_equal(state.sender_peer_ratchet, state.receive.ratchet, 32)) {
        static const char label[] = "Z1010 WhatsApp contact ratchet";
        uint8_t seed[32], private_key[32];
        wa_hmac_sha256(wa.sess.noise_priv, 32, state.receive.root, 32, seed);
        wa_hmac_sha256(seed, 32, (const uint8_t *)label, sizeof(label) - 1, private_key);
        int started = wa_signal_start_sender(&state.receive, private_key, &state.sender);
        wa_signal_zero(seed, sizeof(seed));
        wa_signal_zero(private_key, sizeof(private_key));
        if (started < 0) goto done;
        state.sender_ready = 1;
        wa_memcpy(state.sender_peer_ratchet, state.receive.ratchet, 32);
    }
    result = -1;
    if (wa_ensure_online() != 0 || G->sock_io_timeout(wa.sock, 2500u) != 0) goto done;

    static uint8_t message[660], frame[768];
    uint8_t next_chain[32], label[32];
    wa_pb_t pb = {message, 0, sizeof(message)};
    wa_pb_str(&pb, 1, text);
    if (pb.pos > 640) goto done;
    /* short texts: the original request framing; long ones (v405): the larger one */
    int length = pb.pos <= 256
        ? wa_signal_seal_request(state.sender.chain, wa.sess.ident_pub, state.peer,
              state.sender.public_key, state.sender.counter, 0, message, pb.pos, frame, next_chain)
        : wa_signal_seal_media(state.sender.chain, wa.sess.ident_pub, state.peer,
              state.sender.public_key, state.sender.counter, 0, message, pb.pos, frame, next_chain);
    wa_signal_zero(message, sizeof(message));
    if (length <= 0) goto reset;
    char id[33];
    static const char hex[] = "0123456789ABCDEF";
    wa_hmac_sha256(state.sender.chain, 32, (const uint8_t *)jid, wa_strlen(jid), label);
    for (unsigned i = 0; i < 32; i++) id[i] = hex[(label[i / 2] >> (i & 1 ? 0 : 4)) & 15];
    id[32] = 0;
    wa_signal_zero(label, sizeof(label));
    wa_memcpy(state.sender.chain, next_chain, sizeof(next_chain));
    wa_signal_zero(next_chain, sizeof(next_chain));
    state.sender.counter++;
    if (wa_contact_signal_save(slot, &state) < 0 ||
        wa_send_contact_encrypted(&wa, jid, id, frame, (uint32_t)length) < 0) goto reset;

    for (unsigned i = 0; i < 8; i++) {
        int rc = wa_poll_once_and_store();
        if (rc == 3) { result = 0; break; }
        if (rc < 0 || rc == 4) break;
    }
reset:
    wa.text_ack_id[0] = 0;
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
    }
done:
    wa_signal_zero((uint8_t *)&state, sizeof(state));
    return result;
}

static void wa_b64url_enc(const uint8_t *in, uint32_t len, char *out) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint32_t p = 0;
    for (uint32_t i = 0; i < len; i += 3) {
        uint32_t v = ((uint32_t)in[i] << 16) |
                     (i + 1 < len ? ((uint32_t)in[i + 1] << 8) : 0u) |
                     (i + 2 < len ? (uint32_t)in[i + 2] : 0u);
        out[p++] = tbl[(v >> 18) & 63u];
        out[p++] = tbl[(v >> 12) & 63u];
        if (i + 1 < len) out[p++] = tbl[(v >> 6) & 63u];
        if (i + 2 < len) out[p++] = tbl[v & 63u];
    }
    out[p] = '\0';
}

static int wa_json_extract_str(const char *json, const char *key, char *out, uint32_t cap) {
    uint32_t klen = wa_strlen(key);
    for (uint32_t i = 0; json[i]; i++) {
        if (json[i] != '"') continue;
        if (wa_signal_equal((const uint8_t *)(json + i + 1), (const uint8_t *)key, klen) &&
            json[i + 1 + klen] == '"') {
            uint32_t q = i + 2 + klen;
            while (json[q] == ' ' || json[q] == ':') q++;
            if (json[q] != '"') continue;
            q++;
            uint32_t n = 0;
            while (json[q] && json[q] != '"' && n + 1 < cap) {
                if (json[q] == '\\' && json[q + 1]) {
                    q++;
                    if (json[q] == 'u' && json[q+1]=='0' && json[q+2]=='0' && json[q+3]=='2' && (json[q+4]=='6' || json[q+4]=='f' || json[q+4]=='F')) {
                        out[n++] = (json[q+4] == '6') ? '&' : '/';
                        q += 5;
                        continue;
                    }
                }
                out[n++] = json[q++];
            }
            out[n] = '\0';
            return n > 0 ? 1 : 0;
        }
    }
    return 0;
}

static int wa_upload_image_https(const char *host, const char *auth, const uint8_t enc_sha[32],
                                 const uint8_t *enc_data, uint32_t enc_len,
                                 char *out_url, uint32_t url_cap,
                                 char *out_path, uint32_t path_cap, int audio) {
    char tok[48];
    wa_b64url_enc(enc_sha, 32, tok);
    char req[768];
    uint32_t r = 0;
    const char *p1 = audio ? "POST /mms/audio/" : "POST /mms/image/";
    static const char p2[] = "?auth=";
    static const char p3[] = "&token=";
    static const char p4[] = " HTTP/1.1\r\nHost: ";
    static const char p5[] = "\r\nOrigin: https://web.whatsapp.com\r\nContent-Type: application/octet-stream\r\nContent-Length: ";
    static const char p6[] = "\r\nConnection: close\r\n\r\n";
    #define WA_APP(s) do { uint32_t _l = wa_strlen(s); if (r + _l >= sizeof(req)) return -1; wa_memcpy(req + r, s, _l); r += _l; } while (0)
    WA_APP(p1); WA_APP(tok); WA_APP(p2); WA_APP(auth); WA_APP(p3); WA_APP(tok);
    WA_APP(p4); WA_APP(host); WA_APP(p5);
    {
        char cl[12]; int cn = 0; uint32_t v = enc_len;
        do { cl[cn++] = (char)('0' + v % 10u); v /= 10u; } while (v && cn < 11);
        while (cn) req[r++] = cl[--cn];
    }
    WA_APP(p6);
    #undef WA_APP

    uint32_t ip = G->net_resolve_ipv4 ? G->net_resolve_ipv4(host) : 0u;
    if (!ip) return -1;
    int32_t sock = G->sock_open_tcp();
    if (sock == -1 || sock == 0) return -1;
    static wa_tls_ws_t up;
    wa_memset(&up, 0, sizeof(up));
    up.raw_sock = sock; up.raw_send = zap_raw_send; up.raw_recv = zap_raw_recv; up.rand32 = zap_wa_rand32;
    int ok = -1;
    if ((G->abi_version >= 5u && G->sock_io_timeout && G->sock_io_timeout(sock, 25000u) != 0) ||
        G->sock_connect_ipv4(sock, ip, 443) < 0 ||
        wa_tls13_handshake(&up, host) < 0 ||
        tls13_send_rec(&up, 0x17u, (const uint8_t *)req, r) < 0) goto done;
    for (uint32_t off = 0; off < enc_len; ) {
        uint32_t step = enc_len - off;
        if (step > 4096u) step = 4096u;
        if (tls13_send_rec(&up, 0x17u, enc_data + off, step) < 0) goto done;
        off += step;
    }
    static char resp[2048];
    uint32_t rn = 0;
    while (rn + 1 < sizeof(resp)) {
        if (wa_tls13_read_bytes(&up, (uint8_t *)resp + rn, 1) < 0) break;
        rn++;
    }
    resp[rn] = '\0';
    if (rn >= 12 && wa_signal_equal((const uint8_t *)resp, (const uint8_t *)"HTTP/1.", 7) &&
        wa_signal_equal((const uint8_t *)resp + 8, (const uint8_t *)" 200 ", 5)) {
        if (wa_json_extract_str(resp, "direct_path", out_path, path_cap)) {
            if (!wa_json_extract_str(resp, "url", out_url, url_cap)) {
                /* Costruisci URL da host + direct_path se omesso */
                uint32_t u = 0;
                const char *hd = "https://";
                while (*hd && u + 1 < url_cap) out_url[u++] = *hd++;
                for (uint32_t i = 0; host[i] && u + 1 < url_cap; i++) out_url[u++] = host[i];
                for (uint32_t i = 0; out_path[i] && u + 1 < url_cap; i++) out_url[u++] = out_path[i];
                out_url[u] = '\0';
            }
            ok = 0;
        }
    }
done:
    G->sock_close(sock);
    wa_signal_zero((uint8_t *)&up, sizeof(up));
    return ok;
}

static uint8_t wa_tx_enc[262144 + 32] __attribute__((aligned(8)));

static int wa_reply_photo(unsigned slot, const uint16_t *jpg_path) {
    if (!jpg_path || !jpg_path[0]) return -3;
    uint32_t fh = G->fs_open(jpg_path, 0x31u);
    if (!fh) return -3;
    uint32_t plain_len = 0;
    while (plain_len < sizeof(wa_tx_jpg)) {
        uint32_t chunk = sizeof(wa_tx_jpg) - plain_len;
        if (chunk > 8192u) chunk = 8192u;
        uint32_t got = 0;
        if (G->fs_read(fh, wa_tx_jpg + plain_len, chunk, &got) != 0u || got == 0u) break;
        plain_len += got;
    }
    G->fs_close(fh);
    if (plain_len < 64u || wa_tx_jpg[0] != 0xFFu || wa_tx_jpg[1] != 0xD8u) return -3;
    return wa_send_media(slot, plain_len, 0, 0);
}

/* Encrypt wa_tx_jpg[0..plain_len) as WhatsApp media and upload it; writes
 * the Message protobuf (imageMessage 3 or audioMessage 8) to out. 78P01:
 * ImageMessage with its own field numbers, a thumbnail when there is one,
 * and the caption. Returns the protobuf length or -1. */
#include "wa_jpeg_enc.h"
static int wa_jpeg_dims(const uint8_t *j, uint32_t n, int *w, int *h, int *progressive);
/* 78P01: JPEG thumbnail (long side 96) of the photo in wa_tx_jpg. */
static const uint8_t *wa_make_thumb(uint32_t plain_len, uint32_t *len) {
    static uint16_t px[96 * 96];
    static uint8_t jpg[12288];
    static wje_t enc;
    int w = 0, h = 0, prog = 0;
    *len = 0;
    if (wa_jpeg_dims(wa_tx_jpg, plain_len, &w, &h, &prog) < 0 || prog || w < 8 || h < 8) return 0;
    int tw = w >= h ? 96 : 96 * w / h, th = w >= h ? 96 * h / w : 96;
    tw &= ~7; th &= ~7;
    if (tw < 8 || th < 8) return 0;
    if (tg_jpeg_draw_rgb565(&wa_jpeg_decoder, wa_tx_jpg, plain_len, px, tw, th, 0, 0, tw, th) != 0) return 0;
    int n = wje_encode(&enc, px, tw, th, 60, jpg, sizeof(jpg));
    if (n <= 0) return 0;
    *len = (uint32_t)n;
    return jpg;
}

static int wa_media_upload(uint32_t plain_len, int audio, uint32_t seconds, const char *caption,
                           int with_thumb, uint8_t *out, uint32_t out_cap) {
    /* 1. Ottieni media_conn auth token se mancante */
    if (!wa.media_auth[0]) {
        wa_banner(audio ? "Invio vocale..." : "Invio foto...", "Connessione media...");
        if (wa_send_media_conn_request(&wa) < 0) return -1;
        for (int i = 0; i < 10 && !wa.media_auth[0]; i++) {
            int rc = wa_poll_once_and_store();
            if (rc == 5) break;
            if (rc < 0) return -1;
        }
        if (!wa.media_auth[0]) return -1;
    }

    /* 2. Cifra il JPEG secondo specifica WhatsApp Image Keys */
    wa_banner(audio ? "Invio vocale..." : "Invio foto...", "Cifratura & upload...");
    uint8_t media_key[32], keys[112], zero32[32], file_sha[32], enc_sha[32], rk[240], prev[16];
    wa_memset(zero32, 0, sizeof(zero32));
    wa_rand_bytes(&wa, media_key, 32);
    wa_signal_kdf(zero32, media_key, 32, audio ? "WhatsApp Audio Keys" : "WhatsApp Image Keys", keys, sizeof(keys));
    wa_sha256_t sh;
    wa_sha256_init(&sh); wa_sha256_upd(&sh, wa_tx_jpg, plain_len); wa_sha256_fin(&sh, file_sha);
    wa_aes256_init(rk, keys + 16);
    wa_memcpy(prev, keys, 16);
    uint32_t padded = (plain_len | 15u) + 1u;
    uint8_t pad_v = (uint8_t)(padded - plain_len);
    for (uint32_t off = 0; off < padded; off += 16u) {
        uint8_t blk[16];
        for (uint32_t i = 0; i < 16u; i++) {
            uint8_t b = (off + i < plain_len) ? wa_tx_jpg[off + i] : pad_v;
            blk[i] = b ^ prev[i];
        }
        wa_aes256_enc_blk(rk, blk, wa_tx_enc + off);
        wa_memcpy(prev, wa_tx_enc + off, 16u);
    }
    /* MAC-10 = HMAC-SHA256(macKey, iv || ciphertext)[0..9] */
    {
        uint8_t kb[64], pad[64], inner[32], mac[32];
        wa_memset(kb, 0, 64); wa_memcpy(kb, keys + 48, 32);
        for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x36u;
        wa_sha256_init(&sh); wa_sha256_upd(&sh, pad, 64); wa_sha256_upd(&sh, keys, 16);
        wa_sha256_upd(&sh, wa_tx_enc, padded); wa_sha256_fin(&sh, inner);
        for (int i = 0; i < 64; i++) pad[i] = kb[i] ^ 0x5cu;
        wa_sha256_init(&sh); wa_sha256_upd(&sh, pad, 64); wa_sha256_upd(&sh, inner, 32); wa_sha256_fin(&sh, mac);
        wa_memcpy(wa_tx_enc + padded, mac, 10u);
    }
    uint32_t enc_len = padded + 10u;
    wa_sha256_init(&sh); wa_sha256_upd(&sh, wa_tx_enc, enc_len); wa_sha256_fin(&sh, enc_sha);
    wa_signal_zero(keys, sizeof(keys)); wa_signal_zero(rk, sizeof(rk));

    /* 3. Upload HTTPS POST su mmg.whatsapp.net */
    static char url[256], dpath[160];
    url[0] = dpath[0] = '\0';
    const char *mhost = wa.media_host[0] ? wa.media_host : "mmg.whatsapp.net";
    if (wa_upload_image_https(mhost, wa.media_auth, enc_sha, wa_tx_enc, enc_len, url, sizeof(url), dpath, sizeof(dpath), audio) != 0) {
        wa.media_auth[0] = 0; /* forza rinnovo token al prossimo tentativo */
        return -1;
    }

    /* 4. Costruisci ImageMessage protobuf e invia cifrato E2E */
    static uint8_t img_pb[20480];
    wa_pb_t ipb = {img_pb, 0, sizeof(img_pb)};
    wa_pb_str(&ipb, 1, url);
    wa_pb_str(&ipb, 2, audio ? "audio/ogg; codecs=opus" : "image/jpeg");
    if (audio) {
        /* AudioMessage: 3 fileSha256, 4 fileLength, 5 seconds, 6 ptt, 7 mediaKey,
         * 8 fileEncSha256, 9 directPath */
        wa_pb_bytes(&ipb, 3, file_sha, 32);
        wa_pb_u32(&ipb, 4, plain_len);
        wa_pb_u32(&ipb, 5, seconds ? seconds : 1u);
        wa_pb_u32(&ipb, 6, 1u);
        wa_pb_bytes(&ipb, 7, media_key, 32);
        wa_pb_bytes(&ipb, 8, enc_sha, 32);
        wa_pb_str(&ipb, 9, dpath);
    } else {
        /* ImageMessage: 3 caption, 4 fileSha256, 5 fileLength, 6 height, 7 width,
         * 8 mediaKey, 9 fileEncSha256, 11 directPath, 12 mediaKeyTimestamp, 16 jpegThumbnail */
        int w = 0, h = 0, prog = 0;
        if (caption && caption[0]) wa_pb_str(&ipb, 3, caption);
        wa_pb_bytes(&ipb, 4, file_sha, 32);
        wa_pb_u32(&ipb, 5, plain_len);
        if (wa_jpeg_dims(wa_tx_jpg, plain_len, &w, &h, &prog) == 0) {
            wa_pb_u32(&ipb, 6, (uint32_t)h);
            wa_pb_u32(&ipb, 7, (uint32_t)w);
        }
        wa_pb_bytes(&ipb, 8, media_key, 32);
        wa_pb_bytes(&ipb, 9, enc_sha, 32);
        wa_pb_str(&ipb, 11, dpath);
        if (G->get_unix_time) wa_pb_u32(&ipb, 12, G->get_unix_time());
        uint32_t tl = 0;
        const uint8_t *th = with_thumb ? wa_make_thumb(plain_len, &tl) : 0;
        if (th && tl && ipb.pos + tl + 8 < sizeof(img_pb)) wa_pb_bytes(&ipb, 16, th, tl);
    }
    wa_signal_zero(media_key, sizeof(media_key));
    if (ipb.pos + 8 > out_cap) return -1;
    wa_pb_t mpb = {out, 0, out_cap};
    wa_pb_bytes(&mpb, audio ? 8 : 3, img_pb, ipb.pos);

    (void)mpb;
    return (int)mpb.pos;
}

/* Encrypt wa_tx_jpg[0..plain_len) as WhatsApp media, upload it and send the
 * message: a photo (ImageMessage) or, with audio, a voice note (AudioMessage,
 * OGG/Opus, ptt). One to one chats only. */
static int wa_send_media(unsigned slot, uint32_t plain_len, int audio, uint32_t seconds) {
    wa_contact_signal_t state;
    const char *jid = wa_chat_at(slot)->jid;
    char phone[24];
    wa_jid_to_phone(jid, phone, sizeof(phone));
    if (!phone[0] || !wa.sess.paired || G->abi_version < 5u || !G->sock_io_timeout ||
        wa_contact_signal_load(slot, &state) < 0) return -2;
    int result = -2;
    if (!state.receive.ready || !state.receive.has_root ||
        !wa_signal_equal(state.peer, state.receive.sender, 32)) goto done;
    if (!state.sender_ready || !wa_signal_equal(state.sender_peer_ratchet, state.receive.ratchet, 32)) {
        static const char label[] = "Z1010 WhatsApp contact ratchet";
        uint8_t seed[32], private_key[32];
        wa_hmac_sha256(wa.sess.noise_priv, 32, state.receive.root, 32, seed);
        wa_hmac_sha256(seed, 32, (const uint8_t *)label, sizeof(label) - 1, private_key);
        int started = wa_signal_start_sender(&state.receive, private_key, &state.sender);
        wa_signal_zero(seed, sizeof(seed)); wa_signal_zero(private_key, sizeof(private_key));
        if (started < 0) goto done;
        state.sender_ready = 1;
        wa_memcpy(state.sender_peer_ratchet, state.receive.ratchet, 32);
    }
    result = -1;
    if (wa_ensure_online() != 0 || G->sock_io_timeout(wa.sock, 4000u) != 0) goto done;

    static uint8_t msg_pb[600], frame[768];
    int mlen = wa_media_upload(plain_len, audio, seconds, 0, 0, msg_pb, sizeof(msg_pb));
    if (mlen < 0) goto reset;
    wa_pb_t mpb = {msg_pb, (uint32_t)mlen, sizeof(msg_pb)};
    uint8_t next_chain[32], label[32];
    int length = wa_signal_seal_media(state.sender.chain, wa.sess.ident_pub, state.peer,
        state.sender.public_key, state.sender.counter, 0, msg_pb, mpb.pos, frame, next_chain);
    if (length <= 0) goto reset;

    char id[33];
    static const char hex[] = "0123456789ABCDEF";
    wa_hmac_sha256(state.sender.chain, 32, (const uint8_t *)jid, wa_strlen(jid), label);
    for (unsigned i = 0; i < 32; i++) id[i] = hex[(label[i / 2] >> (i & 1 ? 0 : 4)) & 15];
    id[32] = 0;
    wa_signal_zero(label, sizeof(label));
    wa_memcpy(state.sender.chain, next_chain, sizeof(next_chain));
    wa_signal_zero(next_chain, sizeof(next_chain));
    state.sender.counter++;
    if (wa_contact_signal_save(slot, &state) < 0 ||
        wa_send_contact_media_encrypted(&wa, jid, id, audio ? "ptt" : "image", frame, (uint32_t)length) < 0) goto reset;

    for (unsigned i = 0; i < 8; i++) {
        int rc = wa_poll_once_and_store();
        if (rc == 3) { result = 0; break; }
        if (rc < 0 || rc == 4) break;
    }
reset:
    wa.text_ack_id[0] = 0;
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
    }
done:
    wa_signal_zero((uint8_t *)&state, sizeof(state));
    return result;
}

static void wa_draw_contact_avatar(unsigned slot, int y, const char *name, const char *jid, uint16_t row_bg);

static void wa_call_chat(const wa_chat_t *ch, const char *phone) {
    if (!phone[0]) { G->popup_message("Chiama", "Numero non disponibile", "", 1); return; }
    if (G->abi_version < 8u || !G->make_call) {
        G->popup_message("Chiama", "Serve firmware v174", "Aggiorna il firmware", 1);
        return;
    }
    G->make_call(phone, ch->name);
}

/* v406: green key in the chat list or in a chat: WhatsApp call or normal SIM call. */
static void wa_call_menu(int ci) {
    wa_chat_t *ch = wa_chat_at((unsigned)ci);
    if (wa_is_group_jid(ch->jid) || wa_streq(ch->jid, "status@broadcast")) {
        G->popup_message("Chiama", "Chiamate di gruppo", "non disponibili", 1);
        return;
    }
    char phone[24];
    wa_display_phone(ch->jid, phone, sizeof(phone));
    static const char *const o[3] = {"Chiama WhatsApp", "Chiama con SIM", "Annulla"};
    int c = wa_choice_list(ch->name, o, 3);
    if (c == 0) wa_place_voip_call(ch);
    else if (c == 1) wa_call_chat(ch, phone);
}

/* "Proprieta'": name, number, and actions (call, save to phonebook). */
static void wa_show_contact_info(int ci) {
    wa_chat_t *ch = wa_chat_at((unsigned)ci);
    while (1) {
        char phone[24];
        wa_display_phone(ch->jid, phone, sizeof(phone));
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 30, COL_WA_GREEN);
        G->draw_text(8, 7, "Info contatto", COL_WHITE, 1);
        G->rect(10, 44, WW - 20, 150, COL_WHITE);
        wa_draw_contact_avatar((unsigned)ci, 56, ch->name, ch->jid, COL_WHITE);
        G->draw_text(46, 62, ch->name, COL_BLACK, 1);
        G->draw_text(20, 96, "Nome WhatsApp:", COL_GRAY, 1);
        G->draw_text(20, 114, ch->name, COL_BLACK, 1);
        G->draw_text(20, 140, "Numero:", COL_GRAY, 1);
        G->draw_text(20, 158, phone[0] ? phone : "non disponibile", phone[0] ? COL_BLACK : COL_GRAY, 1);
        G->draw_text(14, 210, "Tasto verde: chiama", COL_WA_GREEN, 1);
        wa_softkeys("Opzioni", "Indietro");
        G->present();
        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR) return;
        if (k == KEY_CALL) { wa_place_voip_call(ch); continue; }
        if (k == KEY_SOFTL || k == KEY_OK) {
            static const char *const o[4] = {"Chiama WhatsApp", "Chiama (SIM)", "Salva in Rubrica", "Indietro"};
            int c = wa_choice_list("Opzioni", o, 4);
            if (c == 0) wa_place_voip_call(ch);
            else if (c == 1) wa_call_chat(ch, phone);
            else if (c == 2) { wa_save_chat_to_phonebook(ch); wa_resolve_chat_name(ch); (void)wa_db_save(); }
        }
    }
}

/* ---- Chat view layout (v405) ---- */
#define WA_CV_TOP   32
#define WA_CV_H     260        /* 32 .. 292, softkeys start at 294 */
/* bubble: 200 px on the 240 px screen, two thirds of a wider one */
#define WA_CV_BW    (WW > 240 ? WW * 2 / 3 : 200)
#define WA_CV_COLS  ((WA_CV_BW - 8) / 8)   /* 8 px font */
#define WA_CV_MAXC  96
#define WA_CV_LINE  16
#define WA_CV_STEP  (WA_CV_LINE * 4)
#define WA_CV_POOL  24576
static char wa_cv_pool[WA_CV_POOL];            /* full texts of long messages */
static const char *wa_cv_text[WA_MAX_MSGS];
static uint16_t wa_cv_lines[WA_MAX_MSGS];
static char wa_cv_who[WA_MAX_MSGS][30];        /* group: sender from the "Name: " prefix */

static unsigned wa_wrap_next(const char *t, unsigned len, unsigned pos, unsigned cols, unsigned *n_out) {
    unsigned n = len - pos;
    if (n > cols) {
        unsigned cut = cols;
        while (cut > 0 && t[pos + cut] != ' ') cut--;
        n = cut > cols / 2 ? cut : cols;
        while (n > 1 && ((uint8_t)t[pos + n] & 0xC0u) == 0x80u) n--;  /* keep UTF-8 whole */
    }
    unsigned nl = 0;
    while (nl < n && t[pos + nl] != '\n') nl++;
    *n_out = nl;
    pos += nl;
    while (pos < len && (t[pos] == ' ' || t[pos] == '\n')) {
        if (t[pos] == '\n') { pos++; break; }
        pos++;
    }
    return pos;
}

static unsigned wa_wrap_count(const char *t, unsigned cols) {
    unsigned len = wa_strlen(t), pos = 0, lines = 0, n;
    while (pos < len && lines < 2000u) { pos = wa_wrap_next(t, len, pos, cols, &n); lines++; }
    return lines ? lines : 1u;
}

static int wa_is_group_jid(const char *jid);
static int wa_cv_photo_placeholder(const char *t) {
    return wa_streq(t, "Foto") || wa_streq(t, "[Foto]") || wa_streq(t, "[Foto inviata]");
}

/* Photo thumbnails in the conversation (v405): decoded once, kept for the
 * last WA_TH_N photos. Source: the preview JPEG of a received photo (its .PIC
 * record names it) or the file of a photo we sent. */
#define WA_TH_W 120
#define WA_TH_H 90
#define WA_TH_N 6
static struct { char path[48]; int8_t ok; uint16_t px[WA_TH_W * WA_TH_H]; } wa_thumbs[WA_TH_N];
static unsigned wa_thumb_next;
static const uint16_t *wa_thumb(const char *path) {
    if (!path || !path[0]) return 0;
    for (unsigned i = 0; i < WA_TH_N; i++)
        if (wa_thumbs[i].path[0] && wa_streq(wa_thumbs[i].path, path)) return wa_thumbs[i].ok ? wa_thumbs[i].px : 0;
    unsigned t = wa_thumb_next++ % WA_TH_N;
    wa_strlcpy(wa_thumbs[t].path, path, sizeof(wa_thumbs[t].path));
    wa_thumbs[t].ok = 0;
    char src[48];
    wa_strlcpy(src, path, sizeof(src));
    uint32_t n = wa_strlen(src), got = 0;
    uint16_t wide[48];
    if (n > 4 && (wa_streq(src + n - 4, ".PIC") || wa_streq(src + n - 4, ".VID"))) {
        static wa_media_object_t photo;
        to_u16(src, wide, 48);
        uint32_t h = G->fs_open(wide, 0x31u);
        uint32_t rc = h ? G->fs_read(h, &photo, sizeof(photo), &got) : 1;
        if (h) G->fs_close(h);
        if (rc || got != sizeof(photo) || !photo.preview[0] || photo.preview[sizeof(photo.preview) - 1]) return 0;
        wa_strlcpy(src, photo.preview, sizeof(src));
    }
    to_u16(src, wide, 48);
    uint32_t h = G->fs_open(wide, 0x31u);
    if (!h) return 0;
    uint32_t rc = G->fs_read(h, wa_tx_jpg, sizeof(wa_tx_jpg), &got);
    G->fs_close(h);
    if (rc || got < 64u || got >= sizeof(wa_tx_jpg)) return 0;
    for (unsigned i = 0; i < WA_TH_W * WA_TH_H; i++) wa_thumbs[t].px[i] = COL_LGRAY;
    if (tg_jpeg_draw_rgb565(&wa_jpeg_decoder, wa_tx_jpg, got, wa_thumbs[t].px, WA_TH_W, WA_TH_H,
                            0, 0, WA_TH_W, WA_TH_H) != 0) return 0;
    wa_thumbs[t].ok = 1;
    return wa_thumbs[t].px;
}

static void wa_cv_load_texts(const wa_chat_t *ch) {
    unsigned used = 0;
    int group = wa_is_group_jid(ch->jid);
    for (int i = 0; i < (int)ch->msg_cnt && i < WA_MAX_MSGS; i++) {
        wa_msg_t *m = &wa_messages[i];
        wa_cv_text[i] = m->text;
        wa_cv_who[i][0] = 0;
        if (group && !m->out) {
            /* received group messages are stored as "Name: text" */
            int c = 0;
            while (c < 28 && m->text[c] && m->text[c] != ':') c++;
            if (c > 0 && c < 28 && m->text[c] == ':' && m->text[c + 1] == ' ') {
                wa_memcpy(wa_cv_who[i], m->text, (uint32_t)c);
                wa_cv_who[i][c] = 0;
                wa_cv_text[i] = m->text + c + 2;
            }
        }
        if (m->media == 0 && m->audio_path[0] && used + 64 < WA_CV_POOL) {
            uint16_t wide[32]; to_u16(m->audio_path, wide, 32);
            uint32_t h = G->fs_open(wide, 0x31u), got = 0;
            if (h) {
                uint32_t rc = G->fs_read(h, wa_cv_pool + used, WA_CV_POOL - used - 1, &got);
                G->fs_close(h);
                if (!rc && got) {
                    wa_cv_pool[used + got] = 0;
                    wa_cv_text[i] = wa_cv_pool + used;
                    used += got + 1;
                }
            }
        }
        if (m->media == 2 && wa_cv_photo_placeholder(wa_cv_text[i])) wa_cv_text[i] = "";
        wa_cv_lines[i] = wa_cv_text[i][0] ? (uint16_t)wa_wrap_count(wa_cv_text[i], m->media == 1 ? WA_CV_COLS - 2 : WA_CV_COLS) : 0;
    }
}

static int wa_cv_bubble_h(int i) {
    return 4 + 18 + (wa_messages[i].media == 2 ? WA_TH_H + 4 : 0) + (int)wa_cv_lines[i] * WA_CV_LINE + 4;
}

/* Clip a rectangle to the conversation area. */
static void wa_cv_rect(int x, int y, int w, int h, uint16_t c) {
    int y0 = y < WA_CV_TOP ? WA_CV_TOP : y, y1 = y + h;
    if (y1 > WA_CV_TOP + WA_CV_H) y1 = WA_CV_TOP + WA_CV_H;
    if (y1 > y0) G->rect(x, y0, w, y1 - y0, c);
}

static void wa_cv_draw_bubble(int i, int y, int act, const char *name) {
    wa_msg_t *m = &wa_messages[i];
    uint16_t bg = act ? COL_WA_SEL : (m->out ? COL_WA_OUT : COL_WHITE);
    int bw = WA_CV_BW, bx = m->out ? WW - 16 - bw : 8, h = wa_cv_bubble_h(i);
    wa_cv_rect(bx, y, bw, h, bg);
    wa_cv_rect(bx, y, bw, 1, act ? COL_WA_GREEN : COL_LGRAY);
    if (y + 4 >= WA_CV_TOP && y + 20 <= WA_CV_TOP + WA_CV_H)
        G->draw_text(bx + 6, y + 4, m->out ? "Tu" : (wa_cv_who[i][0] ? wa_cv_who[i] : name), COL_WA_GREEN, 1);
    const char *t = wa_cv_text[i];
    unsigned len = wa_strlen(t), pos = 0, n;
    int ly = y + 22, tx = bx + 6;
    if (m->media == 2) {                     /* photo: thumbnail, clipped to the conversation */
        const uint16_t *px = wa_thumb(m->audio_path);
        if (px) {
            for (int r = 0; r < WA_TH_H; r++) {
                int yy = ly + r;
                if (yy < WA_CV_TOP || yy >= WA_CV_TOP + WA_CV_H) continue;
                uint16_t *dst = G->fb + yy * G->screen_w + tx;
                const uint16_t *srcp = px + r * WA_TH_W;
                for (int c = 0; c < WA_TH_W; c++) dst[c] = srcp[c];
            }
        } else {
            wa_cv_rect(tx, ly, WA_TH_W, WA_TH_H, COL_LGRAY);
            if (ly + 36 >= WA_CV_TOP && ly + 52 <= WA_CV_TOP + WA_CV_H)
                G->draw_text(tx + 40, ly + 36, "Foto", COL_GRAY, 1);
        }
        if (ly + WA_TH_H - 16 >= WA_CV_TOP && ly + WA_TH_H <= WA_CV_TOP + WA_CV_H)
            G->draw_text(tx + WA_TH_W + 6, ly + WA_TH_H - 16, "OK", COL_WA_GREEN, 1);
        ly += WA_TH_H + 4;
    }
    if (m->media == 1) {                     /* voice note: play mark before the label */
        if (ly >= WA_CV_TOP && ly + 14 <= WA_CV_TOP + WA_CV_H)
            for (int r = 0; r < 5; r++) G->rect(tx + r, ly + 2 + r, 1, 11 - 2 * r, COL_WA_GREEN);
        tx += 12;
    }
    for (unsigned l = 0; l < wa_cv_lines[i] && pos < len; l++, ly += WA_CV_LINE) {
        unsigned start = pos;
        pos = wa_wrap_next(t, len, pos, m->media == 1 ? WA_CV_COLS - 2 : WA_CV_COLS, &n);
        if (ly < WA_CV_TOP || ly + 14 > WA_CV_TOP + WA_CV_H) continue;
        char line[WA_CV_MAXC + 4];
        if (n > WA_CV_MAXC + 3) n = WA_CV_MAXC + 3;
        wa_memcpy(line, t + start, n); line[n] = 0;
        G->draw_text(tx, ly, line, COL_BLACK, 1);
    }
}

static void wa_block_menu(wa_chat_t *ch);
static int wa_is_blocked_local(const char *jid);
/* private chat whose number is not in the Z1010 phonebook (and not blocked) */
static int wa_chat_unknown(const wa_chat_t *ch) {
    if (wa_is_group_jid(ch->jid) || wa_streq(ch->jid, "status@broadcast") || wa_is_blocked_local(ch->jid)) return 0;
    uint32_t n = wa_strlen(ch->jid);
    if (n < 16 || !wa_streq(ch->jid + n - 15, "@s.whatsapp.net")) return 0;   /* only real numbers */
    if (G->abi_version < 4u || !G->contact_lookup) return 0;
    char ph[24], nm[22];
    wa_display_phone(ch->jid, ph, sizeof(ph));
    return ph[0] && !G->contact_lookup(ph, nm, sizeof(nm));
}
static int g_cv_start = -1;   /* message to select when the chat opens (search) */
static int wa_find_in_chat(const wa_chat_t *ch, const char *q, int from);
static void run_wa_chat_view(int ci) {
    int start_at = g_cv_start;
    g_cv_start = -1;
    if (ci < 0 || ci >= (int)db.chat_cnt) return;
    wa_messages_load((unsigned)ci);
    if (!wa_chat_at(ci)->msg_cnt) {
        if (!(G->abi_version >= 6u && G->opened_from_notice))
            wa_try_history_on_open((unsigned)ci, 0);
        wa_messages_load((unsigned)ci);
        if (!wa_chat_at(ci)->msg_cnt) {
            int archived = wa_archive_load((unsigned)ci);
            if (archived && wa_messages_save((unsigned)ci) == 0) {
                wa_chat_at(ci)->msg_cnt = (uint8_t)archived;
                wa_message_slot = ci;
            }
        }
    }
    wa_chat_at(ci)->unread = 0u;
    wa_db_save();
    wa_set_unread_badge(wa_total_unread(), 0);
    int sel = wa_chat_at(ci)->msg_cnt > 0 ? (int)wa_chat_at(ci)->msg_cnt - 1 : 0;
    if (start_at >= 0 && start_at < (int)wa_chat_at(ci)->msg_cnt) sel = start_at;
    int view = -1;              /* pixel offset of the conversation shown at y = WA_CV_TOP */
    int last_cnt = -1;
    while (1) {
        wa_chat_t *ch = &(*wa_chat_at(ci));
        if (ch->msg_cnt == 0) sel = 0;
        else if (sel >= (int)ch->msg_cnt) sel = (int)ch->msg_cnt - 1;
        if ((int)ch->msg_cnt != last_cnt) { wa_cv_load_texts(ch); last_cnt = ch->msg_cnt; }
        /* v405: full messages. Bubbles as tall as their wrapped text (the old
         * view showed 2 lines of 25 characters); long texts come from their file. */
        int ytop[WA_MAX_MSGS + 1], total = 0;
        for (int i = 0; i < (int)ch->msg_cnt; i++) {
            ytop[i] = total;
            total += wa_cv_bubble_h(i) + 6;
        }
        ytop[ch->msg_cnt] = total;
        if (ch->msg_cnt) {
            int b0 = ytop[sel], b1 = ytop[sel] + wa_cv_bubble_h(sel);
            if (view < 0) view = b1 - WA_CV_H;                  /* open at the newest message */
            if (b1 - b0 <= WA_CV_H) {                           /* fits: show it whole */
                if (b1 > view + WA_CV_H) view = b1 - WA_CV_H;
                if (b0 < view) view = b0;
            } else {                                            /* taller than the screen: */
                if (view < b0) view = b0;                       /* from above: its start, */
                if (view > b1 - WA_CV_H) view = b1 - WA_CV_H;   /* from below: its end */
            }
            if (view > total - WA_CV_H) view = total - WA_CV_H;
            if (view < 0) view = 0;
        }
        G->clear(COL_WA_BG);
        if (ch->msg_cnt == 0) {
            G->rect(14, 104, WW - 28, 76, COL_WHITE);
            G->draw_text(24, 122, "Nessun messaggio", COL_GRAY, 1);
            G->draw_text(24, 148, "Premi Scrivi per inviare", COL_WA_GREEN, 1);
        } else {
            for (int i = 0; i < (int)ch->msg_cnt; i++) {
                int y = WA_CV_TOP + ytop[i] - view, h = wa_cv_bubble_h(i);
                if (y + h <= WA_CV_TOP || y >= WA_CV_TOP + WA_CV_H) continue;
                wa_cv_draw_bubble(i, y, i == sel, ch->name);
            }
            if (total > WA_CV_H) {
                G->rect(WW - 7, WA_CV_TOP, 4, WA_CV_H, COL_LGRAY);
                int th = WA_CV_H * WA_CV_H / total; if (th < 18) th = 18;
                int ty = WA_CV_TOP + (WA_CV_H - th) * view / (total - WA_CV_H);
                G->rect(WW - 7, ty, 4, th, COL_WA_GREEN);
            }
        }
        /* title bar last: covers bubbles scrolled above the top */
        G->rect(0, 0, WW - 0, WA_CV_TOP - 2, COL_WA_GREEN);
        G->draw_text(8, 7, ch->name, COL_WHITE, 1);
        /* v406: like the official app, a sender not in the phonebook gets a bar
         * "not in your contacts" with Add (*) and Block (Altro). */
        int unknown = wa_chat_unknown(ch);
        if (unknown) {
            G->rect(0, WA_CV_TOP - 2, WW - 0, 38, RGB565(0xFF, 0xF4, 0xC8));
            G->rect(0, WA_CV_TOP + 35, WW - 0, 1, COL_LGRAY);
            G->draw_text(8, WA_CV_TOP, "Non e' nei tuoi contatti", COL_BLACK, 1);
            G->draw_text(8, WA_CV_TOP + 17, "*=Aggiungi    9=Blocca", COL_WA_GREEN, 1);
        }
        wa_softkeys("Altro (#Mic)", "Indietro");
        G->present();

        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR) break;
        else if (k == KEY_CALL) wa_call_menu(ci);   /* v406: green key = call this contact */
        else if (k == KEY_UP && ch->msg_cnt) {
            if (ytop[sel] < view) view -= WA_CV_STEP;            /* rest of a long message */
            else if (sel > 0) sel--;
        } else if (k == KEY_DOWN && ch->msg_cnt) {
            int b1 = ytop[sel] + wa_cv_bubble_h(sel);
            if (b1 > view + WA_CV_H) view += WA_CV_STEP;
            else if (sel + 1 < (int)ch->msg_cnt) sel++;
        }
        else if (k == KEY_HASH) {
            wa_record_and_send_voice(ci);
            if (ch->msg_cnt > 0) sel = (int)ch->msg_cnt - 1;
        } else if (k == KEY_STAR) {
            wa_save_chat_to_phonebook(ch);
            wa_resolve_chat_name(ch);
        } else if (k == 0x39u && wa_chat_unknown(ch)) {   /* 9 on the "not in contacts" bar: block */
            wa_block_menu(ch);
        } else if (k == KEY_OK && ch->msg_cnt > 0) {
            wa_msg_t *m = &wa_messages[sel];
            if (m->media == 1 && m->audio_path[0]) wa_play_message_audio(m->audio_path, m->out ? "Tu (Vocale)" : ch->name);
            else if (m->media == 3) wa_show_sticker(m->audio_path);
            else if (m->media == 2 && m->audio_path[0]) wa_show_photo_preview(m->audio_path);
            else if (m->media == 0)
                wa_show_full_text(m->out ? "Tu" : ch->name,
                                  m->audio_path[0] ? wa_load_long_text(m->audio_path, m->text) : m->text);
            else G->popup_message(m->out ? "Tu" : ch->name, m->text, m->media == 1 ? "Vocale WA (OGG/Opus)" : "", 0);
        } else if (k == KEY_SOFTL) {
            const char *copts[12] = {
                "Scrivi messaggio", "Scatta e invia foto", "Allega foto (Galleria)",
                "Registra e invia vocale", "Salva in Rubrica (*)", "Cronologia salvata",
                "Info contatto / Chiama", "Chiama (tasto verde)",
                wa_muted_until(ch->jid) ? "Riattiva notifiche" : "Silenzia notifiche",
                wa_is_blocked_local(ch->jid) ? "Sblocca contatto" : "Blocca contatto",
                "Cerca nella chat", "Indietro"
            };
            int cc = wa_choice_list("Altro", copts, 12);
            if (cc == 10) {
                /* like the official client: newest match first, again = the one before */
                static char q[32];
                if (G->text_input("Cerca nella chat", q, sizeof(q), 0) && q[0]) {
                    int hit = wa_find_in_chat(ch, q, sel - 1);
                    if (hit < 0) hit = wa_find_in_chat(ch, q, (int)ch->msg_cnt - 1);
                    if (hit < 0) G->popup_message("Cerca", "Nessun messaggio trovato", q, 0);
                    else { sel = hit; view = -1; }
                }
            } else if (cc == 0) {
                static char text[400];
                text[0] = 0;
                if (G->text_input("Messaggio WhatsApp", text, sizeof(text), 0) && text[0]) {
                    wa_banner("Invio messaggio...", ch->name);
                    int sent = wa_reply_text((unsigned)ci, text);
                    if (sent == 0) {
                        char lpath[48] = "";
                        uint32_t tl = wa_strlen(text);
                        if (tl >= WA_MSG_TEXT)   /* keep the whole text, as for received ones */
                            (void)wa_save_long_text((const uint8_t *)text, tl, (const uint8_t *)text, tl, lpath, sizeof(lpath));
                        (void)wa_db_add_msg_ex(ci, 1, 0, text, lpath);
                        sel = ch->msg_cnt ? ch->msg_cnt - 1 : 0;
                    } else {
                        G->popup_message("WhatsApp", sent == -2 ? "Sessione contatto assente" :
                                         "Invio non confermato", "", 1);
                    }
                    wa_messages_load((unsigned)ci);
                }
            } else if (cc == 1 || cc == 2) {
                if (G->abi_version < 14u || !G->pick_photo) {
                    G->popup_message("WhatsApp", "Serve firmware v266+", "(ABI v14)", 1);
                } else {
                    uint16_t ppath[96]; ppath[0] = 0;
                    if (G->pick_photo(cc == 1 ? 1 : 0, ppath, 96) && ppath[0]) {
                        wa_banner("Invio foto...", ch->name);
                        int sent = wa_reply_photo((unsigned)ci, ppath);
                        if (sent == 0) {
                            char lp[48]; int q = 0;   /* thumbnail from the photo we sent */
                            while (ppath[q] && q < 47 && ppath[q] < 128u) { lp[q] = (char)ppath[q]; q++; }
                            lp[q] = 0;
                            (void)wa_db_add_msg_ex(ci, 1, 2, "Foto", ppath[q] ? "" : lp);
                            sel = ch->msg_cnt ? ch->msg_cnt - 1 : 0;
                        } else {
                            G->popup_message("WhatsApp",
                                             sent == -3 ? "JPEG non valido (>256KB)" :
                                             (sent == -2 ? "Sessione contatto assente" : "Upload foto fallito"),
                                             "", 1);
                        }
                        wa_messages_load((unsigned)ci);
                    }
                }
            } else if (cc == 3) {
                wa_record_and_send_voice(ci);
                if (ch->msg_cnt > 0) sel = (int)ch->msg_cnt - 1;
            } else if (cc == 5) {
                wa_view_saved_archive((unsigned)ci);
            } else if (cc == 4) {
                wa_save_chat_to_phonebook(ch);
                wa_resolve_chat_name(ch);
            } else if (cc == 6) {
                wa_show_contact_info(ci);
            } else if (cc == 7) {
                wa_call_menu(ci);
            } else if (cc == 8) {
                wa_mute_menu(ch);
            } else if (cc == 9) {
                wa_block_menu(ch);
            }
        }
    }
}

#define WA_AVATAR_SIZE 26

static uint32_t wa_avatar_open(unsigned slot, uint32_t mode) {
    return wa_slot_file('P', slot, mode);
}

/* A saved photo (or the 1-byte "no photo" marker). Empty files left by a
 * reset do not count. */
static int wa_avatar_cached(unsigned slot) {
    uint32_t h = wa_avatar_open(slot, 0x31u), got = 0;
    if (!h) return 0;
    uint8_t b = 0;
    uint32_t rc = G->fs_read(h, &b, 1, &got);
    G->fs_close(h);
    return !rc && got == 1;
}

static int wa_avatar_has_photo(unsigned slot) {
    uint32_t h = wa_avatar_open(slot, 0x31u), got = 0;
    if (!h) return 0;
    uint8_t b[4];
    uint32_t rc = G->fs_read(h, b, sizeof(b), &got);
    G->fs_close(h);
    return !rc && got == sizeof(b);
}

static uint16_t wa_avatar_palette(const char *jid, const char *name) {
    static const uint16_t pal[8] = {
        0x04D2u, /* teal */
        0x1B9Bu, /* ocean blue */
        0x71D7u, /* purple */
        0xE384u, /* orange */
        0xD249u, /* coral */
        0x1CE9u, /* emerald */
        0x3A36u, /* indigo */
        0xB9CEu, /* plum */
    };
    uint32_t h = 2166136261u;
    const char *s = (jid && jid[0]) ? jid : (name ? name : "?");
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return pal[h & 7u];
}

static void wa_draw_contact_avatar(unsigned slot, int y, const char *name, const char *jid, uint16_t row_bg) {
    const int x0 = 12, r = WA_AVATAR_SIZE / 2; /* r = 13, 26x26 circle */
    const int r2 = r * r;
    uint16_t pixels[WA_AVATAR_SIZE * WA_AVATAR_SIZE];
    int has_pic = 0;
    uint32_t h = wa_avatar_open(slot, 0x31u), got = 0;
    if (h) {
        uint32_t rc = G->fs_read(h, pixels, sizeof(pixels), &got);
        G->fs_close(h);
        if (!rc && got == sizeof(pixels)) has_pic = 1;
    }
    uint16_t fill = wa_avatar_palette(jid, name);
    for (int row = 0; row < WA_AVATAR_SIZE; row++) {
        int dy = row - r;
        uint16_t *dst = G->fb + (y + row) * G->screen_w + x0;
        for (int col = 0; col < WA_AVATAR_SIZE; col++) {
            int dx = col - r;
            int d2 = dx * dx + dy * dy;
            if (d2 <= r2) {
                dst[col] = has_pic ? pixels[row * WA_AVATAR_SIZE + col] : fill;
            } else {
                dst[col] = row_bg;
            }
        }
    }
    if (!has_pic) {
        char ini[3] = {'?', 0, 0};
        if (name && name[0]) {
            char c1 = name[0];
            if (c1 >= 'a' && c1 <= 'z') c1 = (char)(c1 - 32);
            ini[0] = c1;
            const char *sp = name;
            while (*sp && *sp != ' ') sp++;
            while (*sp == ' ') sp++;
            if (*sp && ((*sp >= 'A' && *sp <= 'Z') || (*sp >= 'a' && *sp <= 'z'))) {
                char c2 = *sp;
                if (c2 >= 'a' && c2 <= 'z') c2 = (char)(c2 - 32);
                ini[1] = c2;
            }
        }
        int tx = ini[1] ? (x0 + 5) : (x0 + 9);
        G->draw_text(tx, y + 5, ini, COL_WHITE, 1);
    }
}

typedef struct {
    const uint8_t *data;
    uint32_t size, pos;
} wa_mem_rd_t;

static int wa_mem_read_cb(void *ctx, uint8_t *buf, uint32_t cap) {
    wa_mem_rd_t *m = (wa_mem_rd_t *)ctx;
    if (m->pos >= m->size) return 0;
    uint32_t n = m->size - m->pos;
    if (n > cap) n = cap;
    wa_memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (int)n;
}

static int wa_download_avatar(unsigned slot, const char *url) {
    if (wa_strlen(url) < 9 || !wa_signal_equal((const uint8_t *)url,
                                                (const uint8_t *)"https://", 8)) return -1;
    char host[80];
    unsigned n = 0;
    const char *path = url + 8;
    while (*path && *path != '/' && n + 1 < sizeof(host)) {
        char c = *path++;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '-')) return -1;
        host[n++] = c;
    }
    host[n] = 0;
    if (*path != '/' ||
        !((n > 13 && wa_streq(host + n - 13, ".whatsapp.net")) ||
          (n > 10 && wa_streq(host + n - 10, ".fbcdn.net")))) return -1;
    /* Usa history_inflate_workspace (64 KB) invece di wa_jpeg_buffer (16 KB)
     * cosi' anche le foto profilo con metadati EXIF/ICC vengono scaricate per intero! */
    uint8_t *jbuf = history_inflate_workspace;
    int size = wa_fetch_object(host, (const uint8_t *)path, wa_strlen(path),
                              jbuf, sizeof(history_inflate_workspace), 0, 0, 0);
    if (size <= 0) return -1;
    uint16_t pixels[WA_AVATAR_SIZE * WA_AVATAR_SIZE];
    wa_memset(pixels, 0, sizeof(pixels));
    int dec_ok = (tg_jpeg_draw_rgb565(&wa_jpeg_decoder, jbuf, (uint32_t)size, pixels,
                                      WA_AVATAR_SIZE, WA_AVATAR_SIZE, 0, 0,
                                      WA_AVATAR_SIZE, WA_AVATAR_SIZE) == 0);
    if (!dec_ok) {
        /* Fallback per JPEG progressivi (SOF2) usati spesso da pps.whatsapp.net / fbcdn.net! */
        wa_mem_rd_t mr = { jbuf, (uint32_t)size, 0u };
        wa_memset(&wa_jpeg_dc, 0, sizeof(wa_jpeg_dc));
        wa_jpeg_dc.read = wa_mem_read_cb;
        wa_jpeg_dc.ctx = &mr;
        dec_ok = (wjd_draw(&wa_jpeg_dc, pixels, WA_AVATAR_SIZE, WA_AVATAR_SIZE,
                           0, 0, WA_AVATAR_SIZE, WA_AVATAR_SIZE) == 0);
    }
    if (!dec_ok) return -1;
    uint32_t h = wa_avatar_open(slot, 0x22u);
    if (!h) h = wa_avatar_open(slot, 0x12u);
    if (!h) return -1;
    uint32_t written = 0;
    uint32_t rc = G->fs_write(h, pixels, sizeof(pixels), &written);
    G->fs_close(h);
    return rc == 0 && written == sizeof(pixels) ? 0 : -1;
}

static int wa_update_avatar(unsigned slot) {
    if (wa_ensure_online() < 0 || wa_request_profile_picture(&wa, wa_chat_at(slot)->jid) < 0)
        return -1;
    for (int i = 0; i < 24; i++) {
        wa_event_t event;
        if (wa_poll_frame(&wa, &event) < 0 || event.type == WA_EV_RECONNECT) {
            zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
            break;
        }
        if (event.type == WA_EV_PROFILE_PICTURE)
            return event.picture_url[0] ? wa_download_avatar(slot, event.picture_url) : -2;
        if (event.type == WA_EV_MESSAGE) {
            g_hist_postponed = 0;
            (void)wa_store_received(&event);
            wa_flush_message_ack();
        } else wa.pending_ack_id[0] = 0;
    }
    wa.picture_request_id[0] = 0;
    return -1;
}

static int wa_next_unread(int after) {
    for (uint32_t offset = 1; offset <= db.chat_cnt; offset++) {
        unsigned slot = ((unsigned)(after + 1) + offset - 1) % db.chat_cnt;
        if (wa_chat_at(slot)->unread) return (int)slot;
    }
    return -1;
}

/* Fetch once per launch when opening a chat without a saved thumbnail.
 * The manually requested refresh remains available for an explicit retry. */
static void wa_try_avatar_on_open(unsigned slot, uint8_t attempted[WA_MAX_CHATS]) {
    if ((slot < WA_MAX_CHATS && attempted[slot]) || !g_online || G->abi_version < 5u || !G->sock_io_timeout)
        return;
    if (slot < WA_MAX_CHATS) attempted[slot] = 1;
    if (wa_avatar_has_photo(slot)) return;
    if (G->sock_io_timeout(wa.sock, 4000u) != 0) return;
    g_avatar_quick = 1;
    g_bg_started = G->get_tick();
    (void)wa_update_avatar(slot);
    g_avatar_quick = 0;
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock);
        wa.sock = -1;
        g_online = 0;
    }
}

/* After the history: fetch every missing profile photo once. A 1-byte
 * marker file means "this contact has no photo", so it is not asked again.
 * Already saved photos are skipped, so an interrupted run resumes later. */
static void wa_download_all_avatars(int show_popup) {
    if (G->abi_version < 5u || !G->sock_io_timeout || !db.chat_cnt) return;
    unsigned total = db.chat_cnt, got = 0, fails = 0;
    for (unsigned slot = 0; slot < total; slot++) {
        uint32_t key = G->poll_key();
        if (key == KEY_SOFTR || key == KEY_CALL) break;
        if (show_popup ? wa_avatar_has_photo(slot) : wa_avatar_cached(slot)) continue;
        char line[40]; unsigned lp = 0, v; char d[8]; int dn = 0;
        v = slot + 1; do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
        while (dn) line[lp++] = d[--dn];
        line[lp++] = '/';
        v = total; do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
        while (dn) line[lp++] = d[--dn];
        const char *tail = "  Indietro=stop";
        while (*tail && lp + 1 < sizeof(line)) line[lp++] = *tail++;
        line[lp] = 0;
        wa_banner("Scarico foto profilo", line);
        G->rect(24, 178, 180, 6, COL_LGRAY);
        G->rect(24, 178, (slot + 1) * 180u / total, 6, COL_WA_GREEN);
        G->present();
        if (wa_ensure_online() != 0) { if (++fails > 5) break; continue; }
        if (G->sock_io_timeout(wa.sock, 10000u) != 0) break;
        int rc = wa_update_avatar(slot);
        if (rc == 0) { got++; fails = 0; }
        else if (rc == -2) {
            uint32_t h = wa_avatar_open(slot, 0x22u);
            if (!h) h = wa_avatar_open(slot, 0x12u);
            if (h) { uint32_t w = 0; uint8_t none = 'N'; (void)G->fs_write(h, &none, 1, &w); G->fs_close(h); }
            fails = 0;
        } else if (++fails > 8) break;
    }
    if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) {
        zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
    }
    if (show_popup) {
        char msg[24]; unsigned mp = 0, v = got; char d[8]; int dn = 0;
        const char *pf = "Scaricate: ";
        while (*pf) msg[mp++] = *pf++;
        do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
        while (dn) msg[mp++] = d[--dn];
        msg[mp] = 0;
        G->popup_message("Foto profilo", msg, "", 0);
    }
}

/* Delete every saved chat (list, messages, archives, photos, history
 * anchors, contact sessions), so the next QR sync rebuilds everything.
 * Files are truncated: empty files read as "nothing saved". */
static void wa_reset_local_chats(void) {
    static const char kinds[] = {'M', 'O', 'P', 'H', 'S'};
    uint32_t total = db.chat_cnt;
    for (uint32_t slot = 0; slot < total; slot++) {
        if (!(slot % 16u)) {
            char line[32]; unsigned lp = 0, v = slot; char d[8]; int dn = 0;
            const char *pf = "Chat cancellate: ";
            while (*pf) line[lp++] = *pf++;
            do { d[dn++] = (char)('0' + v % 10u); v /= 10u; } while (v && dn < 7);
            while (dn) line[lp++] = d[--dn];
            line[lp] = 0;
            wa_banner("Cancellazione chat...", line);
        }
        for (unsigned k = 0; k < sizeof(kinds); k++) {
            uint32_t h = wa_slot_file(kinds[k], slot, 0x22u);
            if (h) G->fs_close(h);
        }
    }
    if (total > WA_MAX_CHATS) {
        for (uint32_t page = 0; page <= (total - WA_MAX_CHATS) / WA_PAGE_SIZE; page++) {
            uint32_t h = wa_slot_file('I', page, 0x22u);
            if (h) G->fs_close(h);
        }
    }
    static const char *const files[] = {"D:\\Z1010\\WA_NAM2.DAT", "D:\\Z1010\\WA_NOTICE.DAT"};
    for (unsigned i = 0; i < 2; i++) {
        uint16_t path[32]; to_u16(files[i], path, 32);
        uint32_t h = G->fs_open(path, 0x22u);
        if (h) G->fs_close(h);
    }
    wa_memset(history_names, 0, sizeof(history_names));
    /* Drop the cached overflow page, or wa_db_save would write it back. */
    loaded_page = -1;
    wa_memset(overflow, 0, sizeof(overflow));
    wa_memset(on_disk, 0, sizeof(on_disk));
    wa_memset(&db, 0, sizeof(db));
    db.magic = WA_DB_MAGIC;
    wa_message_slot = -1;
    wa_memset(wa_messages, 0, sizeof(wa_messages));
    (void)wa_db_save();
    wa_set_unread_badge(0, 0);
}

static char wa_search_fold(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

static int wa_search_contains(const char *text, const char *query) {
    if (!*query) return 1;
    for (; *text; text++) {
        const char *p = text, *q = query;
        while (*p && *q && wa_search_fold(*p) == wa_search_fold(*q)) {
            p++;
            q++;
        }
        if (!*q) return 1;
    }
    return 0;
}

static int wa_chat_matches(const wa_chat_t *chat, const char *query) {
    char phone[24];
    wa_display_phone(chat->jid, phone, sizeof(phone));
    return wa_search_contains(chat->name, query) || wa_search_contains(phone, query);
}

/* ---- v406: contacts' statuses, own "Info" and profile photo ---- */
#include "wa_jpeg_enc.h"

/* Wait for the reply to an IQ set (wa.set_request_id), storing messages meanwhile. */
static int wa_wait_iq_set(uint32_t ms) {
    uint32_t t0 = G->get_tick();
    if (G->sock_io_timeout) (void)G->sock_io_timeout(wa.sock, 8000u);
    while ((uint32_t)(G->get_tick() - t0) < ms && wa.set_request_id[0]) {
        wa_event_t event;
        if (wa_poll_frame(&wa, &event) < 0 || event.type == WA_EV_RECONNECT) {
            zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
            break;
        }
        if (event.type == WA_EV_IQ_SET) return wa_streq(event.text, "ok") ? 0 : -2;
        if (event.type == WA_EV_MESSAGE) { g_hist_postponed = 0; (void)wa_store_received(&event); wa_flush_message_ack(); }
        else wa.pending_ack_id[0] = 0;
    }
    wa.set_request_id[0] = 0;
    return -1;
}

/* v406: blocked contacts. The server keeps the real list; WA_BLK.DAT only remembers
 * what was blocked from the Z1010, for the menu label. */
static struct { uint32_t magic, n; uint32_t h[64]; } g_blk;
static uint8_t g_blk_loaded;
static void wa_blk_io(int write) {
    uint16_t p[32]; to_u16("D:\\Z1010\\WA_BLK.DAT", p, 32);
    uint32_t h = G->fs_open(p, write ? 0x22u : 0x31u), n = 0;
    if (!h && write) h = G->fs_open(p, 0x12u);
    if (!h) { if (!write) wa_memset(&g_blk, 0, sizeof(g_blk)); return; }
    if (write) { g_blk.magic = 0x314B4C42u; (void)G->fs_write(h, &g_blk, sizeof(g_blk), &n); }
    else if (G->fs_read(h, &g_blk, sizeof(g_blk), &n) || n != sizeof(g_blk) || g_blk.magic != 0x314B4C42u || g_blk.n > 64)
        wa_memset(&g_blk, 0, sizeof(g_blk));
    G->fs_close(h);
}
static int wa_is_blocked_local(const char *jid) {
    if (!g_blk_loaded) { wa_blk_io(0); g_blk_loaded = 1; }
    uint32_t h = wa_mute_hash(jid);
    for (uint32_t i = 0; i < g_blk.n; i++) if (g_blk.h[i] == h) return 1;
    return 0;
}
static void wa_blk_set(const char *jid, int block) {
    (void)wa_is_blocked_local(jid);
    uint32_t h = wa_mute_hash(jid), j = 0;
    for (uint32_t i = 0; i < g_blk.n; i++) if (g_blk.h[i] != h) g_blk.h[j++] = g_blk.h[i];
    g_blk.n = j;
    if (block && g_blk.n < 64) g_blk.h[g_blk.n++] = h;
    wa_blk_io(1);
}
static void wa_block_menu(wa_chat_t *ch) {
    if (wa_is_group_jid(ch->jid) || wa_streq(ch->jid, "status@broadcast")) {
        G->popup_message("Blocca", "Solo per le chat private", "", 1);
        return;
    }
    int was = wa_is_blocked_local(ch->jid);
    if (!wa_confirm(was ? "Sbloccare il contatto?" : "Bloccare il contatto?")) return;
    wa_banner(was ? "Sblocco..." : "Blocco...", ch->name);
    if (wa_ensure_online() != 0 || wa_send_blocklist(&wa, ch->jid, !was) != 0) {
        G->popup_message("Blocca", "Non inviato", "Rete non disponibile", 1);
        return;
    }
    int rc = wa_wait_iq_set(15000u);
    if (rc == 0) wa_blk_set(ch->jid, !was);
    G->popup_message(rc == 0 ? (was ? "Sbloccato" : "Bloccato") : "Blocca",
                     rc == 0 ? ch->name : rc == -2 ? "Rifiutato da WhatsApp" : "Nessuna conferma",
                     rc == 0 ? (was ? "Puo' di nuovo scriverti" : "Non puo' scriverti ne' chiamarti") : "", rc != 0);
}

static void wa_edit_about(void) {
    static char text[140];
    if (!G->text_input("Info (max 139 caratteri)", text, sizeof(text), 0) || !text[0]) return;
    wa_banner("Info", "Invio a WhatsApp...");
    if (wa_ensure_online() != 0 || wa_send_set_about(&wa, text) != 0) {
        G->popup_message("Info", "Non inviata", "Rete non disponibile", 1);
        return;
    }
    int rc = wa_wait_iq_set(15000u);
    G->popup_message("Info", rc == 0 ? "Info aggiornata" : rc == -2 ? "Rifiutata da WhatsApp" : "Nessuna conferma",
                     rc == 0 ? text : "", rc != 0);
}

/* Width and height from the SOF marker; 0 if not a baseline/progressive JPEG. */
static int wa_jpeg_dims(const uint8_t *j, uint32_t n, int *w, int *h, int *progressive) {
    uint32_t p = 2;
    if (n < 4 || j[0] != 0xFFu || j[1] != 0xD8u) return -1;
    while (p + 4 <= n) {
        if (j[p] != 0xFFu) { p++; continue; }
        uint8_t m = j[p + 1];
        if (m == 0xFFu) { p++; continue; }
        if (m == 0xD8u || m == 0x01u || (m >= 0xD0u && m <= 0xD7u)) { p += 2; continue; }
        uint32_t len = ((uint32_t)j[p + 2] << 8) | j[p + 3];
        if (len < 2 || p + 2 + len > n) return -1;
        if (m == 0xC0u || m == 0xC1u || m == 0xC2u) {
            if (len < 7) return -1;
            *h = (j[p + 5] << 8) | j[p + 6];
            *w = (j[p + 7] << 8) | j[p + 8];
            *progressive = m == 0xC2u;
            return *w > 0 && *h > 0 ? 0 : -1;
        }
        if (m == 0xDAu) return -1;
        p += 2 + len;
    }
    return -1;
}

static uint16_t g_pp_px[640 * 640];
static uint8_t g_pp_jpg[160 * 1024];
static wje_t g_wje;

static void wa_set_profile_photo(void) {
    if (G->abi_version < 14u || !G->pick_photo) { G->popup_message("Foto profilo", "Serve firmware v266+", "", 1); return; }
    static const char *const o[3] = {"Scatta foto", "Scegli dalla galleria", "Annulla"};
    int c = wa_choice_list("Foto profilo", o, 3);
    if (c < 0 || c > 1) return;
    uint16_t ppath[96]; ppath[0] = 0;
    if (!G->pick_photo(c == 0 ? 1 : 0, ppath, 96) || !ppath[0]) return;
    uint32_t h = G->fs_open(ppath, 0x31u), n = 0;
    if (!h) { G->popup_message("Foto profilo", "File non trovato", "", 1); return; }
    while (n < sizeof(wa_tx_jpg)) {
        uint32_t got = 0;
        if (G->fs_read(h, wa_tx_jpg + n, sizeof(wa_tx_jpg) - n, &got) || !got) break;
        n += got;
    }
    G->fs_close(h);
    int w = 0, hh = 0, prog = 0;
    if (n >= sizeof(wa_tx_jpg) || wa_jpeg_dims(wa_tx_jpg, n, &w, &hh, &prog) < 0 || prog) {
        G->popup_message("Foto profilo", n >= sizeof(wa_tx_jpg) ? "Foto troppo grande" : "Formato non supportato",
                         "Usa una foto della fotocamera", 1);
        return;
    }
    int side = w < hh ? w : hh, S = side < 640 ? side : 640;
    if (S < 96) { G->popup_message("Foto profilo", "Foto troppo piccola", "", 1); return; }
    S &= ~7;
    /* centre crop: the short side fills S x S */
    int dw = w >= hh ? (int)((uint32_t)S * w / hh) : S, dh = w >= hh ? S : (int)((uint32_t)S * hh / w);
    wa_banner("Foto profilo", "Preparo la foto...");
    wa_memset(g_pp_px, 0, sizeof(g_pp_px));
    if (tg_jpeg_draw_rgb565(&wa_jpeg_decoder, wa_tx_jpg, n, g_pp_px, S, S, -(dw - S) / 2, -(dh - S) / 2, dw, dh) != 0) {
        G->popup_message("Foto profilo", "Foto non leggibile", "", 1);
        return;
    }
    /* preview 200x200 */
    G->clear(COL_WA_BG);
    G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
    G->draw_text(10, 8, "Nuova foto profilo", COL_WHITE, 1);
    for (int y = 0; y < 200; y++)
        for (int x = 0; x < 200; x++)
            G->fb[(44 + y) * G->screen_w + 20 + x] = g_pp_px[(y * S / 200) * S + x * S / 200];
    G->draw_text(20, 254, "Usare questa foto?", COL_BLACK, 1);
    wa_softkeys("Usa", "Annulla");
    G->present();
    uint32_t k;
    do k = wa_wait_key(); while (k != KEY_SOFTL && k != KEY_OK && k != KEY_SOFTR && k != KEY_CALL);
    if (k == KEY_SOFTR || k == KEY_CALL) return;
    int len = -1;
    for (int q = 80; q >= 40 && len < 0; q -= 20) {
        len = wje_encode(&g_wje, g_pp_px, S, S, q, g_pp_jpg, sizeof(g_pp_jpg));
    }
    if (len < 0) { G->popup_message("Foto profilo", "Codifica non riuscita", "", 1); return; }
    wa_banner("Foto profilo", "Invio a WhatsApp...");
    if (wa_ensure_online() != 0 || wa_send_set_picture(&wa, g_pp_jpg, (uint32_t)len, wa_tx_jpg, sizeof(wa_tx_jpg)) != 0) {
        G->popup_message("Foto profilo", "Non inviata", "Rete non disponibile", 1);
        return;
    }
    int rc = wa_wait_iq_set(30000u);
    G->popup_message("Foto profilo", rc == 0 ? "Foto aggiornata" : rc == -2 ? "Rifiutata da WhatsApp" : "Nessuna conferma",
                     "", rc != 0);
}

static void wa_status_ago(uint32_t stamp, uint32_t now, char out[16]) {
    uint32_t d = now > stamp ? now - stamp : 0;
    const char *unit = d < 3600u ? " min fa" : " ore fa";
    uint32_t v = d < 3600u ? d / 60u : d / 3600u;
    char t[8]; int n = 0, p = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 7);
    while (n) out[p++] = t[--n];
    while (*unit && p < 15) out[p++] = *unit++;
    out[p] = 0;
}

static void run_wa_status_list(void) {
    int sel = 0, top = 0;
    while (1) {
        wa_status_io(0);
        uint32_t now = G->get_unix_time ? G->get_unix_time() : 0u;
        int order[WA_ST_MAX], count = 0;
        for (int i = 0; i < WA_ST_MAX; i++) if (wa_status_alive(&g_st[i], now)) order[count++] = i;
        for (int i = 1; i < count; i++)                    /* newest first */
            for (int j = i; j > 0 && g_st[order[j]].stamp > g_st[order[j - 1]].stamp; j--) {
                int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
            }
        if (sel >= count) sel = count ? count - 1 : 0;
        if (sel < top) top = sel;
        if (sel >= top + 5) top = sel - 4;
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, "Stati dei contatti", COL_WHITE, 1);
        if (!count) {
            G->draw_text(16, 120, "Nessuno stato nelle", COL_GRAY, 1);
            G->draw_text(16, 140, "ultime 24 ore", COL_GRAY, 1);
            G->draw_text(16, 176, "Aggiorna per riceverli", COL_WA_GREEN, 1);
        }
        for (int r = 0; r < 5 && top + r < count; r++) {
            wa_status_t *st = &g_st[order[top + r]];
            int y = 40 + r * 50, act = top + r == sel;
            G->rect(6, y, WW - 12, 46, act ? COL_WA_GREEN : COL_WHITE);
            int ci = wa_find_chat(st->who);
            uint16_t ring = st->seen ? COL_LGRAY : COL_WA_LIGHT;   /* green ring = not seen yet */
            G->rect(9, y + 7, 32, 32, ring);
            G->rect(11, y + 9, 28, 28, act ? COL_WA_GREEN : COL_WHITE);
            char name[24], phone[24], ago[16], line[100];
            uint32_t lcap = (uint32_t)((WW - 56) / 8 + 1);
            if (lcap > sizeof(line)) lcap = sizeof(line);
            if (st->name[0]) wa_strlcpy(name, st->name, sizeof(name));
            else { wa_display_phone(st->who, phone, sizeof(phone)); wa_strlcpy(name, phone, sizeof(name)); }
            if (ci >= 0) wa_draw_contact_avatar((unsigned)ci, y + 10, wa_chat_at((unsigned)ci)->name, st->who, act ? COL_WA_GREEN : COL_WHITE);
            else {   /* not in the chat list: coloured square with the initial */
                G->rect(12, y + 10, 26, 26, wa_avatar_palette(st->who, name));
                char ini[2] = {name[0] >= 'a' && name[0] <= 'z' ? (char)(name[0] - 32) : name[0], 0};
                G->draw_text(21, y + 14, ini, COL_WHITE, 1);
            }
            wa_status_ago(st->stamp, now, ago);
            wa_strlcpy(line, st->kind == 2 ? "[Foto] " : "", lcap);
            uint32_t l = wa_strlen(line);
            wa_strlcpy(line + l, st->text, lcap - l);
            G->draw_text(46, y + 3, name, act ? COL_WHITE : COL_BLACK, 1);
            G->draw_text(WW - 70, y + 3, ago, act ? COL_LGRAY : COL_GRAY, 1);
            G->draw_text(46, y + 23, line, act ? COL_LGRAY : COL_GRAY, 1);
        }
        wa_softkeys("Aggiorna", "Indietro");
        G->present();
        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR || k == KEY_CALL) return;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < count) sel++;
        else if (k == KEY_SOFTL) {
            wa_banner("Stati", "Ricevo gli aggiornamenti...");
            if (wa_ensure_online() == 0 && G->sock_io_timeout) {
                (void)G->sock_io_timeout(wa.sock, 3000u);
                uint32_t t0 = G->get_tick();
                while ((uint32_t)(G->get_tick() - t0) < 12000u) {
                    if (G->poll_key() == KEY_SOFTR) break;
                    if (wa_poll_once_and_store() < 0) break;
                }
                if (g_online && G->sock_io_timeout(wa.sock, 15000u) != 0) { zap_wa_close(wa.sock); wa.sock = -1; g_online = 0; }
            }
        } else if (k == KEY_OK && count) {
            wa_status_t *st = &g_st[order[sel]];
            char title[24];
            wa_strlcpy(title, st->name[0] ? st->name : "Stato", sizeof(title));
            char path[48], text[96];
            uint8_t kind = st->kind;
            wa_strlcpy(path, st->path, sizeof(path));
            wa_strlcpy(text, st->text, sizeof(text));
            if (!st->seen) { st->seen = 1; wa_status_io(1); }
            if (kind == 2 && path[0]) wa_show_photo_preview(path);
            else if (kind == 1 && path[0]) wa_play_message_audio(path, title);
            else wa_show_full_text(title, path[0] && kind == 0 ? wa_load_long_text(path, text) : text);
        }
    }
}

#include "wa_story_post.inc"

static void run_wa_my_profile(void) {
    static const char *const o[6] = {"Pubblica foto nello stato", "Pubblica testo nello stato",
                                     "Le mie storie (viste)", "Cambia Info (stato)", "Cambia foto profilo", "Indietro"};
    while (1) {
        int c = wa_choice_list("Il mio profilo", o, 6);
        if (c == 0) wa_post_photo_status();
        else if (c == 1) wa_post_text_status();
        else if (c == 2) wa_show_stories();
        else if (c == 3) wa_edit_about();
        else if (c == 4) wa_set_profile_photo();
        else return;
    }
}

/* ---- search, as in the official client: chats by name/number and the
 * text of the saved messages of every chat ---- */
static int wa_find_in_chat(const wa_chat_t *ch, const char *q, int from) {
    (void)ch;
    for (int i = from; i >= 0; i--)
        if (wa_messages[i].media != 1 && wa_search_contains(wa_messages[i].text, q)) return i;
    return -1;
}

#define WA_SR_MAX 80
static struct { short chat, msg; } g_sr[WA_SR_MAX];   /* msg -1: the chat itself */
static int g_sr_n;

static void wa_search_collect(const char *q) {
    g_sr_n = 0;
    for (unsigned i = 0; i < db.chat_cnt && g_sr_n < WA_SR_MAX; i++)
        if (wa_chat_matches(wa_chat_at(i), q)) { g_sr[g_sr_n].chat = (short)i; g_sr[g_sr_n].msg = -1; g_sr_n++; }
    for (unsigned i = 0; i < db.chat_cnt && g_sr_n < WA_SR_MAX; i++) {
        if (!wa_chat_at(i)->msg_cnt) continue;
        wa_messages_load(i);
        for (int m = (int)wa_chat_at(i)->msg_cnt - 1; m >= 0 && g_sr_n < WA_SR_MAX; m--)
            if (wa_messages[m].media != 1 && wa_search_contains(wa_messages[m].text, q)) {
                g_sr[g_sr_n].chat = (short)i; g_sr[g_sr_n].msg = (short)m; g_sr_n++;
            }
    }
}

/* Piece of text around the first match, for the result row. */
static void wa_search_snippet(const char *text, const char *q, char *out, uint32_t cap) {
    const char *t = text;
    for (const char *p = text; *p; p++) {
        const char *a = p, *b = q;
        while (*a && *b && wa_search_fold(*a) == wa_search_fold(*b)) { a++; b++; }
        if (!*b) { t = p; break; }
    }
    int back = 0;
    while (t > text && back < 6) { t--; back++; }
    while (t > text && ((uint8_t)*t & 0xC0u) == 0x80u) t--;   /* not inside a UTF-8 char */
    if (t > text) { out[0] = '.'; out[1] = '.'; wa_strlcpy(out + 2, t, cap - 2); }
    else wa_strlcpy(out, t, cap);
}

static void run_wa_search(void) {
    static char q[32];
    if (!G->text_input("Cerca chat e messaggi", q, sizeof(q), 0) || !q[0]) return;
    wa_banner("Cerca", "Ricerca nei messaggi...");
    wa_search_collect(q);
    int sel = 0, top = 0;
    while (1) {
        if (sel >= g_sr_n) sel = g_sr_n ? g_sr_n - 1 : 0;
        if (sel < top) top = sel;
        if (sel >= top + 5) top = sel - 4;
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, "Cerca", COL_WHITE, 1);
        char head[44];
        wa_strlcpy(head, q, sizeof(head));
        G->draw_text(12, 40, head, COL_WA_GREEN, 1);
        if (!g_sr_n) {
            G->draw_text(22, 130, "Nessun risultato", COL_GRAY, 1);
            G->draw_text(22, 156, "OK = nuova ricerca", COL_WA_GREEN, 1);
        }
        for (int r = 0; r < 5 && top + r < g_sr_n; r++) {
            int i = top + r, y = 60 + r * 46, act = (i == sel);
            wa_chat_t *ch = wa_chat_at((unsigned)g_sr[i].chat);
            G->rect(6, y, WW - 12, 42, act ? COL_WA_GREEN : COL_WHITE);
            G->rect(6, y + 41, WW - 12, 1, COL_LGRAY);
            char title[30], line[100];
            int cols = (WW - 24) / 8;
            if (cols > 96) cols = 96;
            if (g_sr[i].msg < 0) {
                wa_strlcpy(title, ch->name, sizeof(title));
                char phone[24];
                wa_display_phone(ch->jid, phone, sizeof(phone));
                wa_strlcpy(line, phone, sizeof(line));
            } else {
                wa_messages_load((unsigned)g_sr[i].chat);
                wa_msg_t *m = &wa_messages[g_sr[i].msg];
                wa_strlcpy(title, m->out ? "Tu" : ch->name, sizeof(title));
                if (m->out) { wa_strlcpy(title, "Tu > ", sizeof(title)); wa_strlcpy(title + 5, ch->name, sizeof(title) - 5); }
                wa_search_snippet(m->text, q, line, (uint32_t)cols);
            }
            title[24] = 0;
            G->draw_text(12, y + 4, title, act ? COL_WHITE : COL_BLACK, 1);
            G->draw_text(12, y + 22, line, act ? COL_LGRAY : COL_GRAY, 1);
            if (g_sr[i].msg < 0) G->draw_text(WW - 50, y + 4, "chat", act ? COL_LGRAY : COL_WA_GREEN, 1);
        }
        wa_softkeys("Nuova", "Indietro");
        G->present();
#ifdef WA_HOST_TAP_Y
        WA_HOST_TAP_Y = -1;
#endif
        uint32_t k = wa_wait_key();
        if (k == KEY_SOFTR) break;
        else if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < g_sr_n) sel++;
        else if (k == KEY_SOFTL || (k == KEY_OK && !g_sr_n)) {
            if (!G->text_input("Cerca chat e messaggi", q, sizeof(q), 0) || !q[0]) break;
            wa_banner("Cerca", "Ricerca nei messaggi...");
            wa_search_collect(q);
            sel = top = 0;
        } else if (k == KEY_OK && g_sr_n) {
#ifdef WA_HOST_TAP_Y
            int ty = WA_HOST_TAP_Y;
            if (ty >= 60 && ty < 60 + 5 * 46) {
                int r = top + (ty - 60) / 46;
                if (r >= g_sr_n) continue;
                sel = r;
            } else if (ty >= 0) continue;
#endif
            g_cv_start = g_sr[sel].msg;
            run_wa_chat_view(g_sr[sel].chat);
        }
    }
}

static void run_wa_chat_list(void) {
    int first_unread = wa_next_unread(-1);
    int sel = first_unread < 0 ? 0 : first_unread, top = 0;
    char query[32] = {0};
    unsigned visible[5];
    uint8_t avatar_attempted[WA_MAX_CHATS] = {0};
    while (1) {
        int count = 0;
        if (!query[0]) count = (int)db.chat_cnt;
        else for (unsigned i = 0; i < db.chat_cnt; i++)
            count += wa_chat_matches(wa_chat_at(i), query);
        if (count == 0) { sel = 0; top = 0; }
        else {
            if (sel >= count) sel = count - 1;
            if (sel < top) top = sel;
            if (sel >= top + 5) top = sel - 4;
        }
        if (!query[0]) {
            for (int r = 0; r < 5; r++) visible[r] = top + r;
        } else {
            int match = 0;
            for (unsigned i = 0; i < db.chat_cnt && match - top < 5; i++) {
                if (!wa_chat_matches(wa_chat_at(i), query)) continue;
                if (match >= top) visible[match - top] = i;
                match++;
            }
        }
        G->clear(COL_WA_BG);
        G->rect(0, 0, WW - 0, 32, COL_WA_GREEN);
        G->draw_text(10, 8, "WhatsApp", COL_WHITE, 1);
        G->draw_text(WW - 80, 8, g_online ? "4G OK" : "Off", COL_WA_LIGHT, 1);

        /* search bar (tap, or * / SELECT) */
        G->rect(6, 35, WW - 12, 22, COL_WHITE);
        G->rect(6, 56, WW - 12, 1, COL_LGRAY);
        G->draw_text(12, 38, query[0] ? query : "Cerca...", query[0] ? COL_BLACK : COL_GRAY, 1);
        if (!query[0] && wa_next_unread(-1) >= 0) G->draw_text(WW - 90, 38, "#Non letti", COL_WA_GREEN, 1);
        if (!count) {
            G->draw_text(22, 130, query[0] ? "Nessun risultato" : "Nessuna chat salvata", COL_GRAY, 1);
            G->draw_text(22, 156, query[0] ? "Indietro per vedere tutte" : "Altro -> Nuova chat", COL_WA_GREEN, 1);
        } else {
            for (int r = 0; r < 5 && top + r < count; r++) {
                int idx = visible[r], y = 60 + r * 46, act = (top + r == sel);
                wa_chat_t *ch = &(*wa_chat_at(idx));
                G->rect(6, y, WW - 12, 42, act ? COL_WA_GREEN : COL_WHITE);
                G->rect(6, y + 41, WW - 12, 1, COL_LGRAY);
                wa_draw_contact_avatar((unsigned)idx, y + 7, ch->name, ch->jid, act ? COL_WA_GREEN : COL_WHITE);
                char title[21], preview[23], phone[24];
                wa_display_phone(ch->jid, phone, sizeof(phone));
                wa_strlcpy(title, ch->name, sizeof(title));
                const char *detail = ch->msg_cnt
                    ? ch->preview : phone;
                wa_strlcpy(preview, detail, sizeof(preview));
                G->draw_text(44, y + 4, title, act ? COL_WHITE : COL_BLACK, 1);
                G->draw_text(44, y + 22, preview, act ? COL_LGRAY : COL_GRAY, 1);
                int muted = wa_muted_until(ch->jid) != 0u;
                if (muted) {   /* small crossed speaker */
                    uint16_t mc = act ? COL_LGRAY : COL_GRAY;
                    int mx = WW - 30, my = y + 27;
                    G->rect(mx, my + 3, 3, 5, mc); G->rect(mx + 3, my + 1, 2, 9, mc); G->rect(mx + 5, my, 1, 11, mc);
                    for (int d = 0; d < 9; d++) G->rect(mx + 8 + d, my + 1 + d, 2, 1, mc), G->rect(mx + 16 - d, my + 1 + d, 2, 1, mc);
                }
                if (ch->unread > 0) {
                    G->rect(WW - 34, y + 6, 20, 18, muted ? COL_GRAY : COL_WA_LIGHT);
                    char ub[3] = {(char)('0' + ch->unread % 10u), 0, 0};
                    if (ch->unread >= 10u) {
                        ub[1] = ub[0];
                        ub[0] = (char)('0' + ch->unread / 10u);
                    }
                    G->draw_text(WW - 31, y + 8, ub, COL_WHITE, 1);
                }
            }
        }
        wa_softkeys("Altro", query[0] ? "Indietro" : "Esci");
        G->present();

        /* Scarica automaticamente 1 foto profilo mancante tra le chat visibili senza bloccare i tasti! */
        uint32_t k = G->poll_key();
        if (k == 0u && g_online && count > 0) {
            int fetched_one = 0;
            for (int r = 0; r < 5 && top + r < count; r++) {
                unsigned slot = visible[r];
                if (slot < WA_MAX_CHATS && !avatar_attempted[slot] && !wa_avatar_has_photo(slot)) {
                    wa_try_avatar_on_open(slot, avatar_attempted);
                    fetched_one = 1;
                    break;
                }
            }
            if (fetched_one) continue;
        }
#ifdef WA_HOST_TAP_Y
        if (k == 0u) WA_HOST_TAP_Y = -1;
#endif
        if (k == 0u) k = wa_wait_key();
#ifdef WA_HOST_TAP_Y
        if (k == KEY_OK && WA_HOST_TAP_Y >= 0) {
            int ty = WA_HOST_TAP_Y;
            WA_HOST_TAP_Y = -1;
            if (ty >= 32 && ty < 58) k = KEY_STAR;                    /* search bar */
            else if (ty >= 60 && ty < 60 + 5 * 46) {                 /* the tapped chat */
                int r = top + (ty - 60) / 46;
                if (r >= count) continue;
                sel = r;
            } else continue;
        }
#endif
        if (k == KEY_STAR) { run_wa_search(); continue; }
        if (k == KEY_SOFTR && query[0]) {
            query[0] = 0;
            sel = top = 0;
            continue;
        }
        if (k == KEY_SOFTR) break;
        else if (k == KEY_CALL) { if (count > 0) wa_call_menu((int)visible[sel - top]); }
        else if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < count) sel++;
        else if (k == KEY_HASH && !query[0]) {
            int next = wa_next_unread(sel);
            if (next >= 0) sel = next;
        } else if (k == KEY_OK && count > 0) {
            unsigned slot = visible[sel-top];
            wa_try_avatar_on_open(slot, avatar_attempted);
            run_wa_chat_view(slot);
        } else if (k == KEY_SOFTL) {
            static const char *const opts[9] = {
                "Nuova chat (numero)", "Aggiorna messaggi", "Disconnetti account",
                "Scarica foto profilo", "Cerca chat e messaggi", "Il mio profilo",
                "Stati dei contatti", "Suono e vibrazione", "Indietro"
            };
            int c = wa_choice_list("Altro", opts, 9);
            if (c == 0) {
                char num[24]; num[0] = '\0';
                if (G->text_input("Numero (es. 39333...)", num, sizeof(num), 1) && num[0]) {
                    char jid[44]; uint32_t p = 0;
                    for (uint32_t i = 0; num[i] && p < 24; i++)
                        if (num[i] >= '0' && num[i] <= '9') jid[p++] = num[i];
                    const char *dom = "@s.whatsapp.net";
                    for (uint32_t i = 0; dom[i] && p + 1 < sizeof(jid); i++) jid[p++] = dom[i];
                    jid[p] = '\0';
                    int ci = wa_db_find_or_add_chat(jid, num);
                    if (ci < 0) {
                        G->popup_message("WhatsApp", "Lista chat piena", "", 1);
                        continue;
                    }
                    wa_db_save();
                    query[0] = 0;
                    sel = ci;
                    run_wa_chat_view(ci);
                }
            } else if (c == 1) {
                wa_receive_history_window();
            } else if (c == 5) {
                run_wa_my_profile();
            } else if (c == 6) {
                run_wa_status_list();
            } else if (c == 7) {
                if (G->abi_version >= 16u && G->notify_settings) G->notify_settings();
                else G->popup_message("Notifiche", "Serve il firmware v406", "Impostazioni > Suoni", 1);
            } else if (c == 4) {
                run_wa_search();
            } else if (c == 3 && count) {
                if (wa_confirm("Scaricare tutte le foto mancanti?")) {
                    wa_download_all_avatars(1);
                } else {
                    unsigned slot = visible[sel-top];
                    wa_banner("Foto profilo", wa_chat_at(slot)->name);
                    if (wa_ensure_online() != 0 || wa_update_avatar(slot) < 0)
                        G->popup_message("Foto profilo", "Foto non disponibile", "", 0);
                }
            } else if (c == 2) {
                if (wa_confirm("Disconnettere WhatsApp?")) {
                    zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
                    if (wa_confirm("Cancellare anche le chat salvate?"))
                        wa_reset_local_chats();
                    wa_memset(&wa.sess, 0, sizeof(wa.sess));
                    /* New keys now, so the saved file is never a zero-key session. */
                    wa_ensure_keys(&wa);
                    wa_sess_save();
                    if (wa_has_background_api()) G->register_bg_service(0);
                    break;
                }
            }
        }
    }
}

__attribute__((section(".text.zap_main")))
void zap_main(const z1010_api_t *api) {
    G = api;
    g_avatar_quick = 0;
    wa_staged_identities = 0;
    wa_memset(wa_history_attempted, 0, sizeof(wa_history_attempted));
    wa_memset(&wa, 0, sizeof(wa));
    wa.sock = -1; g_online = 0; g_wa_ip = 0;
    g_rng = 0x25D36619u ^ api->get_tick();
    wa.io.connect_tcp = zap_wa_connect;
    wa.io.send_tcp    = zap_wa_send;
    wa.io.recv_tcp    = zap_wa_recv;
    wa.io.close_tcp   = zap_wa_close;
    wa.io.rand32      = zap_wa_rand32;
    wa.io.save_prekeys = wa_sess_save;
    wa.io.inflate_frame = wa_inflate_zlib;
    wa.defer_message_ack = 1u; /* ack after processing (see wa_poll_once_and_store) */

    if (api->is_bg_poll && !wa_has_background_api()) return;
    if (api->abi_version < 2u || !api->net_ensure_pdp) {
        api->popup_message("WhatsApp", "Aggiorna il firmware", "", 1);
        return;
    }

    wa_sess_load();
    wa.status_read = story_receipt;
    wa_receiver_load();
    wa_db_load();
    wa_history_names_load();
    if (!api->is_bg_poll) wa_apply_history_names();

    if (api->is_bg_poll) {
        if (!wa.sess.paired) return;
        g_bg_started = G->get_tick();
        int alert = 0;
        for (int i = 0; i < 8 && wa_bg_time_left(); i++) {
            g_last_muted = 0;
            int result = wa_poll_once_and_store();
            if (result < 0) break;
            if (result == 2 && !g_last_muted) alert = 1;
        }
        /* A call still ringing after the burst: ring the phone now. */
        if (g_call_pending) {
            zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
            wa_ring_pending_call();
        }
        wa_set_unread_badge(wa_total_unread(), alert);
        zap_wa_close(wa.sock);
        return;
    }

    int just_paired = 0;
    if (!wa.sess.paired) {
        if (!run_wa_qr_login()) { zap_wa_close(wa.sock); return; }
        just_paired = 1; /* WhatsApp sends the history only after a new QR */
        if (wa_adv_len) {   /* 78P01: our signed device identity, for story posting */
            uint16_t p[32]; to_u16("D:\\Z1010\\WA_ADV.DAT", p, 32);
            uint32_t h = G->fs_open(p, 0x22u), wr = 0;
            if (!h) h = G->fs_open(p, 0x12u);
            if (h) { (void)G->fs_write(h, wa_adv_blob, wa_adv_len, &wr); G->fs_close(h); }
        }
    }
    int from_notice = api->abi_version >= 6u && api->opened_from_notice;
    if (!from_notice && wa_ensure_online() != 0) {
        G->popup_message("WhatsApp", "Accesso non confermato", wa.last_err[0] ? wa.last_err : "Riprova piu' tardi", 1);
        zap_wa_close(wa.sock); wa.sock = -1; g_online = 0;
    }
    if (g_online && (db.chat_cnt == 0 || just_paired)) wa_receive_history_window();
    if (wa.sess.paired && wa_has_background_api()) {
        G->register_bg_service(1);
        wa_set_unread_badge(wa_total_unread(), 0);
    }
    if (from_notice) {
        int unread = wa_notice_chat();
        if (unread < 0) unread = wa_next_unread(-1);
        if (unread >= 0) run_wa_chat_view(unread);
    }
    run_wa_chat_list();
    zap_wa_close(wa.sock);
}
