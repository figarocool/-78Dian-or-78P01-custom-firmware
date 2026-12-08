/*
 * psp_phone_ui.h - Complete PSP Phone vertical UI (720x1280)
 * Unified with PSP XMB (13 shared themes), clean Standby Home, 12-icon 3D Launcher,
 * Z1010-style File Manager, Calls (Keypad / Received / Dialed), full Messages
 * (Inbox / Sent / Compose with Contacts picker), Phonebook, Network & Settings.
 */
#ifndef PSP_PHONE_UI_H
#define PSP_PHONE_UI_H

#include "psp_phone_icons.h"

#define phone_theme_t unified_theme_t
#define p_themes themes
#define p_theme_idx cur_theme

/* Phone screens */
enum {
    PS_HOME = 0,
    PS_MENU12,
    PS_PHONEBOOK,
    PS_DIALER,
    PS_CALLING,
    PS_MESSAGES,
    PS_MSG_READ,
    PS_MSG_PICK_CONTACT,
    PS_SETTINGS,
    PS_THEMES,
    PS_FILES,
    PS_NET,
    PS_INFO,
    PS_WIFI,
    PS_WIFI_PASS,
    PS_CHARGE,
    PS_REMOTE,
    PS_REMOTE_EDIT,
    PS_MODEM,
    PS_SIM_PIN,
    PS_BROWSER,
    PS_BT,
    PS_INCOMING,
    PS_CONTACT_EDIT,
    PS_DEVICE_SECURITY,
    PS_SECURITY_INPUT,
    PS_SPAM,
    PS_MAPS,
    PS_GAMES
};

static int p_screen = PS_HOME;
static int p_menu_sel = 2;        /* 0..11 */
static int p_pb_sel = 0;
static int p_set_tab = 0;         /* 0..5: GEN, SUONI, DISP, CHIAM, BATT, PSP */
static int p_set_row = 0;
static int p_chg_sel = 0;        /* RICARICA screen row */
static int p_rem_sel = 0;        /* SSH & FTP screen row */
static int p_mod_sel = 0;        /* MODEM & SIM screen row */
static int p_bt_sel = 0;         /* BLUETOOTH screen row */
static int p_net_sel = 0;        /* NET screen row */
static int p_wifi_sel = 0, p_wifi_opt = -1;

static int p_file_cat = 4;        /* 1=FOTO, 2=MUSICA, 4=FILE */
static int p_file_src = 0;        /* 0=INTERNA, 1=MICROSD */
static int p_file_sel = 0;

/* Tiny freestanding string helpers */
static int sec_locked;   /* device_security.h */
static void p_strcpy(char *dst, const char *src, int cap) {
    int i = 0;
    while (src && src[i] && i < cap - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}
static int p_strlen(const char *s) {
    int n = 0;
    while (s && s[n]) n++;
    return n;
}
static int p_strend_ci(const char *s, const char *ext) {
    int ls = p_strlen(s), le = p_strlen(ext);
    if (ls < le) return 0;
    for (int i = 0; i < le; i++) {
        char a = s[ls - le + i], b = ext[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return 1;
}

/* Contacts */
#define P_CONTACTS_MAX 4096
#define P_CALLS_MAX    2048
#define P_SMS_MAX      1024
typedef struct { char name[24]; char num[20]; } p_contact_t;
static p_contact_t p_contacts[P_CONTACTS_MAX] = {
    {"EMERGENZA",    "112"},
    {"CASA",         "02123456"},
    {"STEFANO",      "3331234567"},
    {"VOIP TEST",    "800123456"},
};
static int p_contacts_cnt = 4;

/* Phonebook search & contact editor state */
static char p_pb_query[20] = "";
static int  p_pb_qlen = 0;
static int  p_pb_search_kbd = 0;
static int  p_pb_map[P_CONTACTS_MAX];
static int  p_pb_map_cnt = 0;

static char p_cedit_name[24] = "";
static int  p_cedit_nlen = 0;
static char p_cedit_num[20] = "";
static int  p_cedit_dlen = 0;
static int  p_cedit_field = 0; /* 0=NOME, 1=NUMERO */
static int  p_cedit_return_scr = PS_PHONEBOOK;

static int p_ci_contains(const char *hay, const char *ndl) {
    if (!ndl || !ndl[0]) return 1;
    for (; *hay; hay++) {
        const char *a = hay, *b = ndl;
        while (*b) {
            char ca = *a, cb = *b;
            if (ca >= 'a' && ca <= 'z') ca -= 32;
            if (cb >= 'a' && cb <= 'z') cb -= 32;
            if (ca != cb) break;
            a++; b++;
        }
        if (!*b) return 1;
    }
    return 0;
}

static int p_str_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) { if (*a++ != *b++) return 0; }
    return *a == *b;
}

/* Same phone number regardless of format: "+39 393 123 4567", "00393931234567"
 * and "3931234567" all match. Digits only; with 9+ digits on both sides the
 * last 9 are compared (Italian mobile numbers are 9-10 digits). */
static int p_num_eq(const char *a, const char *b) {
    char da[24], db[24];
    int na = 0, nb = 0;
    for (; *a && na < 23; a++) if (*a >= '0' && *a <= '9') da[na++] = *a;
    for (; *b && nb < 23; b++) if (*b >= '0' && *b <= '9') db[nb++] = *b;
    if (!na || !nb) return 0;
    int n = (na >= 9 && nb >= 9) ? 9 : (na > nb ? na : nb);
    if (na < n || nb < n) return 0;
    for (int i = 1; i <= n; i++) if (da[na - i] != db[nb - i]) return 0;
    return 1;
}

static const char *p_contact_find_by_num(const char *num) {
    if (!num || !num[0]) return "";
    for (int i = 0; i < p_contacts_cnt; i++) {
        if (p_str_eq(p_contacts[i].num, num)) return p_contacts[i].name;
    }
    for (int i = 0; i < p_contacts_cnt; i++) {
        if (p_num_eq(p_contacts[i].num, num)) return p_contacts[i].name;
    }
    return "";
}

static void p_pb_rebuild_filter(void) {
    p_pb_map_cnt = 0;
    for (int i = 0; i < p_contacts_cnt; i++) {
        if (!p_pb_qlen || p_ci_contains(p_contacts[i].name, p_pb_query) ||
            p_ci_contains(p_contacts[i].num, p_pb_query)) {
            p_pb_map[p_pb_map_cnt++] = i;
        }
    }
    if (p_pb_sel >= p_pb_map_cnt) p_pb_sel = p_pb_map_cnt > 0 ? p_pb_map_cnt - 1 : 0;
}

typedef struct {
    uint32_t magic;
    int count;
    p_contact_t list[P_CONTACTS_MAX];
} p_contacts_store_t;

/* Publish only complete stores. A failed import stays queued for the next boot. */
static int p_write_store(const char *path, const char *tmp, const void *header, long hdr_len,
                         const void *data, long len) {
    int fd = (int)sc3(5, (long)tmp, 01101, 0600);
    if (fd < 0) return 0;
    int ok = (!hdr_len || sc3(4, fd, (long)header, hdr_len) == hdr_len) &&
             sc3(4, fd, (long)data, len) == len && sc1(118 /* fsync */, fd) == 0;
    sc1(6, fd);
    if (ok && sc2(38 /* rename */, (long)tmp, (long)path) == 0) return 1;
    sc1(10, (long)tmp);
    return 0;
}

static int p_save_contacts(void) {
    static p_contacts_store_t st;
    st.magic = 0x50434E54u; /* "PCNT" */
    st.count = p_contacts_cnt;
    for (int i = 0; i < p_contacts_cnt && i < P_CONTACTS_MAX; i++) st.list[i] = p_contacts[i];
    long bytes = (long)__builtin_offsetof(p_contacts_store_t, list) + (long)p_contacts_cnt * (long)sizeof(p_contact_t);
    return p_write_store("/persist/contacts.bin", "/persist/contacts.tmp", 0, 0, &st, bytes);
}

static void p_load_contacts(void) {
    static p_contacts_store_t st;
    int fd = (int)sc3(5, (long)"/persist/contacts.bin", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&st, sizeof(st));
    sc1(6, fd);
    long hdr = (long)__builtin_offsetof(p_contacts_store_t, list);
    if (n >= hdr && st.magic == 0x50434E54u && st.count >= 0 && st.count <= P_CONTACTS_MAX &&
        n >= hdr + (long)st.count * (long)sizeof(p_contact_t)) {
        p_contacts_cnt = st.count;
        for (int i = 0; i < p_contacts_cnt; i++) p_contacts[i] = st.list[i];
    }
}

static void p_contact_delete(int real_idx) {
    if (real_idx < 0 || real_idx >= p_contacts_cnt) return;
    for (int i = real_idx; i < p_contacts_cnt - 1; i++) p_contacts[i] = p_contacts[i + 1];
    p_contacts_cnt--;
    p_save_contacts();
    p_pb_rebuild_filter();
}

static void p_open_contact_edit(const char *prefill_num, int ret_scr) {
    p_cedit_name[0] = 0; p_cedit_nlen = 0;
    p_cedit_num[0] = 0;  p_cedit_dlen = 0;
    if (prefill_num && prefill_num[0]) {
        p_strcpy(p_cedit_num, prefill_num, sizeof(p_cedit_num));
        p_cedit_dlen = p_strlen(p_cedit_num);
        p_cedit_field = 0; /* focus NOME directly when number is prefilled */
    } else {
        p_cedit_field = 0;
    }
    p_cedit_return_scr = ret_scr;
    p_screen = PS_CONTACT_EDIT;
}

static void p_contact_edit_save(void) {
    if (p_cedit_dlen <= 0) return;
    /* Update existing contact if same number, else append */
    int idx = -1;
    for (int i = 0; i < p_contacts_cnt; i++) {
        if (p_str_eq(p_contacts[i].num, p_cedit_num)) { idx = i; break; }
    }
    /* A full phonebook must still allow editing an existing contact. */
    if (idx < 0) {
        if (p_contacts_cnt >= P_CONTACTS_MAX) return;
        idx = p_contacts_cnt++;
    }
    p_strcpy(p_contacts[idx].name, p_cedit_nlen ? p_cedit_name : p_cedit_num, sizeof(p_contacts[idx].name));
    p_strcpy(p_contacts[idx].num, p_cedit_num, sizeof(p_contacts[idx].num));
    p_save_contacts();
    p_pb_rebuild_filter();
    p_screen = p_cedit_return_scr;
    audio_play_xmb_confirm();
}

/* Calls: Keypad (0) | Received (1) | Missed (2) | Dialed (3) */
typedef struct {
    char name[24];
    char num[20];
    char time[12];
} p_call_entry_t;

static int p_call_tab = 0;        /* 0=TASTIERA, 1=RICEVUTE, 2=PERSE, 3=INVIATE */
static int p_call_sel = 0;
static p_call_entry_t p_calls_rx[P_CALLS_MAX] = {
    {"STEFANO",  "3331234567", "14:20"},
    {"CASA",     "02123456",   "11:05"},
};
static int p_calls_rx_cnt = 2;
static p_call_entry_t p_calls_missed[P_CALLS_MAX];
static int p_calls_missed_cnt = 0;
static p_call_entry_t p_calls_tx[P_CALLS_MAX] = {
    {"VOIP TEST", "800123456", "13:45"},
};
static int p_calls_tx_cnt = 1;

static char p_dial_buf[20] = "";
static int p_dial_len = 0;
static char p_call_name[24] = "";
static char p_call_num[20]  = "";
static int  p_inc_prev_scr = PS_HOME;
static int  p_inc_prev_portrait = 1;

static void p_fmt_now(char out[12]) {
    out[0] = (char)('0' + (clk_hour / 10) % 10);
    out[1] = (char)('0' + clk_hour % 10);
    out[2] = ':';
    out[3] = (char)('0' + (clk_min / 10) % 10);
    out[4] = (char)('0' + clk_min % 10);
    out[5] = 0;
}

static int p_save_calls_and_sms(void);

static void p_open_imei_restore(int sim);

static void p_log_call_rx(const char *num) {
    const char *n = (num && num[0]) ? num : "SCONOSCIUTO";
    const char *cname = p_contact_find_by_num(n);
    if (p_calls_rx_cnt < P_CALLS_MAX) p_calls_rx_cnt++;
    for (int i = p_calls_rx_cnt - 1; i > 0; i--) p_calls_rx[i] = p_calls_rx[i - 1];
    p_strcpy(p_calls_rx[0].name, cname[0] ? cname : n, sizeof(p_calls_rx[0].name));
    p_strcpy(p_calls_rx[0].num,  n, sizeof(p_calls_rx[0].num));
    p_fmt_now(p_calls_rx[0].time);
    p_save_calls_and_sms();
}

static void p_log_call_missed(const char *num) {
    const char *n = (num && num[0]) ? num : "SCONOSCIUTO";
    const char *cname = p_contact_find_by_num(n);
    if (p_calls_missed_cnt < P_CALLS_MAX) p_calls_missed_cnt++;
    for (int i = p_calls_missed_cnt - 1; i > 0; i--) p_calls_missed[i] = p_calls_missed[i - 1];
    p_strcpy(p_calls_missed[0].name, cname[0] ? cname : n, sizeof(p_calls_missed[0].name));
    p_strcpy(p_calls_missed[0].num,  n, sizeof(p_calls_missed[0].num));
    p_fmt_now(p_calls_missed[0].time);
    p_save_calls_and_sms();
}

static void p_open_incoming_call(void) {
    if (p_screen == PS_INCOMING) return;
    p_inc_prev_scr = p_screen;
    p_inc_prev_portrait = is_portrait;
    const char *num = md_caller_id[0] ? md_caller_id : "SCONOSCIUTO";
    const char *cname = p_contact_find_by_num(num);
    p_strcpy(p_call_name, cname[0] ? cname : "CHIAMATA IN ARRIVO", sizeof(p_call_name));
    p_strcpy(p_call_num, num, sizeof(p_call_num));
    is_portrait = 1;
    p_screen = PS_INCOMING;
    /* ringtone + vibration come from ringer_tick() according to the profile */
}

static void p_start_call(const char *name, const char *num) {
    /* Secret MediaTek Engineer Mode dialer code (*#*#3646633#*#*) -> IMEI restore */
    if (num) {
        const char *code = "*#*#3646633#*#*";
        int eq = 1;
        for (int i = 0; code[i] || num[i]; i++) if (code[i] != num[i]) { eq = 0; break; }
        if (eq) { p_open_imei_restore(0); audio_play_xmb_confirm(); return; }
        if (md_is_ussd(num)) {
            /* *122# and similar: operator service code, not a call */
            if (!md_ussd_send(num)) launch_msg = "SIM NON PRONTA PER IL CODICE";
            else { launch_msg = "CODICE INVIATO ALL OPERATORE"; md_ussd_event = 1; }
            audio_play_xmb_confirm();
            return;
        }
    }
    {
        /* hidden caller ("SCONOSCIUTO" in the log): nothing to call back */
        int digits = 0;
        for (const char *c = num ? num : ""; *c; c++) if (*c >= '0' && *c <= '9') digits++;
        if (!digits) { launch_msg = "NUMERO NASCOSTO: IMPOSSIBILE RICHIAMARE"; audio_play_xmb_back(); return; }
    }
    const char *found = (!name || !name[0]) ? p_contact_find_by_num(num) : name;
    p_strcpy(p_call_name, (found && found[0]) ? found : "NUMERO", sizeof(p_call_name));
    p_strcpy(p_call_num, num ? num : "", sizeof(p_call_num));
    /* Single-SIM auto-call: if only 1 SIM is ready, select it and dial immediately */
    if (!opt_airplane && num && num[0]) {
        int target_sim = md_active_sim;
        if (md_active_sim_count() == 1) target_sim = md_first_ready_sim();
        else if (md_sim_mode == 0) target_sim = 0;
        else if (md_sim_mode == 1) target_sim = 1;
        if (target_sim != md_active_sim) md_select_sim(target_sim);
        md_call_start_ms = now_ms();
        md_strcpy(md_call_name, p_call_name, sizeof(md_call_name));
        md_dial(num);
    }
    /* Prepend into Dialed calls (INVIATE) */
    if (p_calls_tx_cnt < P_CALLS_MAX) p_calls_tx_cnt++;
    for (int i = p_calls_tx_cnt - 1; i > 0; i--) p_calls_tx[i] = p_calls_tx[i - 1];
    p_strcpy(p_calls_tx[0].name, p_call_name, sizeof(p_calls_tx[0].name));
    p_strcpy(p_calls_tx[0].num,  p_call_num,  sizeof(p_calls_tx[0].num));
    p_fmt_now(p_calls_tx[0].time);
    p_save_calls_and_sms();
    p_screen = PS_CALLING;
    audio_play_xmb_confirm();
}

/* Messages (SMS): Inbox (0) | Sent (1) | Compose (2) */
typedef struct {
    char peer[24];
    char num[20];
    char time[12];
    char text[161];  /* a full single SMS */
} p_sms_t;

/* Layout of /persist/comms.bin before 160-character messages: still read. */
typedef struct {
    char peer[24];
    char num[20];
    char time[12];
    char text[96];
} p_sms_v1_t;

static int p_msg_tab = 0;         /* 0=RICEVUTI, 1=INVIATI, 2=NUOVO */
static int p_msg_sel = 0;          /* real index in p_sms_rx / p_sms_tx */
static int p_msg_read_sent = 0;
/* Search in the messages (name, number or text), shared by phone and XMB. */
static char p_msg_q[24];
static int p_msg_qlen, p_msg_search_kbd;
/* Phone-mode confirmation drawn over the screen: 1 delete SMS (p_msg_read_sent,
 * p_msg_sel), 2 delete contact p_confirm_arg. */
static int p_confirm, p_confirm_arg, p_confirm_sel;
static p_sms_t p_sms_rx[P_SMS_MAX] = {
    {"PSP PHONE", "112", "15:00", "BENVENUTO SU PSP PHONE OS! WI-FI E USB PRONTI."},
    {"STEFANO",   "3331234567", "14:15", "CIAO! CI SENTIAMO PIU TARDI SU PSP PHONE."},
};
static int p_sms_rx_cnt = 2;
static p_sms_t p_sms_tx[P_SMS_MAX] = {
    {"CASA", "02123456", "12:30", "OK ARRIVO TRA POCO!"},
};
static int p_sms_tx_cnt = 1;

static char p_compose_name[24] = "STEFANO";
static char p_compose_num[20]  = "3331234567";
static char p_compose_txt[96]  = "";
static int  p_compose_len      = 0;
static int  p_kbd_sel          = 0; /* 0..27 for gamepad typing */

static const char *const p_kbd_rows[3] = {
    "QWERTYUIOP",
    "ASDFGHJKL",
    "ZXCVBNM "
};
static const char *const p_quick_sms[4] = { "CIAO!", "OK", "ARRIVO", "CHIAMAMI" };

typedef struct {
    uint32_t magic;
    int calls_rx_cnt;
    int calls_tx_cnt;
    int sms_rx_cnt;
    int sms_tx_cnt;
    p_call_entry_t calls_rx[P_CALLS_MAX];
    p_call_entry_t calls_tx[P_CALLS_MAX];
    p_sms_t sms_rx[P_SMS_MAX];
    p_sms_t sms_tx[P_SMS_MAX];
} p_comms_store_t;

typedef struct {
    uint32_t magic;
    int calls_rx_cnt;
    int calls_tx_cnt;
    int sms_rx_cnt;
    int sms_tx_cnt;
    p_call_entry_t calls_rx[12];
    p_call_entry_t calls_tx[12];
    p_sms_t sms_rx[12];
    p_sms_t sms_tx[12];
} p_comms_store_v2_t;

typedef struct {
    uint32_t magic;
    int calls_rx_cnt;
    int calls_tx_cnt;
    int sms_rx_cnt;
    int sms_tx_cnt;
    p_call_entry_t calls_rx[200];
    p_call_entry_t calls_tx[200];
    p_sms_t sms_rx[200];
    p_sms_t sms_tx[200];
} p_comms_store_v3_t;

typedef struct {
    uint32_t magic;
    int calls_rx_cnt;
    int calls_tx_cnt;
    int sms_rx_cnt;
    int sms_tx_cnt;
    p_call_entry_t calls_rx[12];
    p_call_entry_t calls_tx[12];
    p_sms_v1_t sms_rx[12];
    p_sms_v1_t sms_tx[12];
} p_comms_store_v1_t;

static void p_sms_from_v1(p_sms_t *d, const p_sms_v1_t *o) {
    p_strcpy(d->peer, o->peer, sizeof(d->peer));
    p_strcpy(d->num, o->num, sizeof(d->num));
    p_strcpy(d->time, o->time, sizeof(d->time));
    p_strcpy(d->text, o->text, sizeof(o->text));
}

static int p_save_calls_and_sms(void) {
    static p_comms_store_t st;
    st.magic = 0x344D5350u; /* PSM4 */
    st.calls_rx_cnt = p_calls_rx_cnt;
    st.calls_tx_cnt = p_calls_tx_cnt;
    st.sms_rx_cnt   = p_sms_rx_cnt;
    st.sms_tx_cnt   = p_sms_tx_cnt;
    for (int i = 0; i < P_CALLS_MAX; i++) {
        st.calls_rx[i] = p_calls_rx[i];
        st.calls_tx[i] = p_calls_tx[i];
    }
    for (int i = 0; i < P_SMS_MAX; i++) {
        st.sms_rx[i]   = p_sms_rx[i];
        st.sms_tx[i]   = p_sms_tx[i];
    }
    return p_write_store("/persist/comms.bin", "/persist/comms.tmp", 0, 0, &st, sizeof(st)) &&
           p_write_store("/persist/missed.bin", "/persist/missed.tmp", &p_calls_missed_cnt,
                         sizeof(p_calls_missed_cnt), p_calls_missed, p_calls_missed_cnt * sizeof(p_call_entry_t));
}

static void p_load_calls_and_sms(void) {
    static p_comms_store_t st;
    p_load_contacts();
    p_pb_rebuild_filter();
    int fd2 = (int)sc3(5, (long)"/persist/missed.bin", 0, 0);
    if (fd2 >= 0) {
        int mc = 0;
        if (sc3(3, fd2, (long)&mc, sizeof(mc)) == (long)sizeof(mc) && mc >= 0 && mc <= P_CALLS_MAX) {
            long got = sc3(3, fd2, (long)p_calls_missed, (long)mc * (long)sizeof(p_call_entry_t));
            if (got >= (long)mc * (long)sizeof(p_call_entry_t))
                p_calls_missed_cnt = mc;
        }
        sc1(6, fd2);
    }
    int fd = (int)sc3(5, (long)"/persist/comms.bin", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&st, sizeof(st));
    sc1(6, fd);
    if (n == (long)sizeof(p_comms_store_v1_t) && st.magic == 0x50534D53u) {
        static p_comms_store_v1_t v1;
        __builtin_memcpy(&v1, &st, sizeof(v1));
        if (v1.calls_rx_cnt >= 0 && v1.calls_rx_cnt <= 12) p_calls_rx_cnt = v1.calls_rx_cnt;
        if (v1.calls_tx_cnt >= 0 && v1.calls_tx_cnt <= 12) p_calls_tx_cnt = v1.calls_tx_cnt;
        if (v1.sms_rx_cnt >= 0 && v1.sms_rx_cnt <= 12)     p_sms_rx_cnt   = v1.sms_rx_cnt;
        if (v1.sms_tx_cnt >= 0 && v1.sms_tx_cnt <= 12)     p_sms_tx_cnt   = v1.sms_tx_cnt;
        for (int i = 0; i < 12; i++) {
            p_calls_rx[i] = v1.calls_rx[i];
            p_calls_tx[i] = v1.calls_tx[i];
            p_sms_from_v1(&p_sms_rx[i], &v1.sms_rx[i]);
            p_sms_from_v1(&p_sms_tx[i], &v1.sms_tx[i]);
        }
        return;
    }
    if (n == (long)sizeof(p_comms_store_v2_t) && st.magic == 0x324D5350u) {
        static p_comms_store_v2_t v2;
        __builtin_memcpy(&v2, &st, sizeof(v2));
        if (v2.calls_rx_cnt >= 0 && v2.calls_rx_cnt <= 12) p_calls_rx_cnt = v2.calls_rx_cnt;
        if (v2.calls_tx_cnt >= 0 && v2.calls_tx_cnt <= 12) p_calls_tx_cnt = v2.calls_tx_cnt;
        if (v2.sms_rx_cnt >= 0 && v2.sms_rx_cnt <= 12)     p_sms_rx_cnt   = v2.sms_rx_cnt;
        if (v2.sms_tx_cnt >= 0 && v2.sms_tx_cnt <= 12)     p_sms_tx_cnt   = v2.sms_tx_cnt;
        for (int i = 0; i < 12; i++) {
            p_calls_rx[i] = v2.calls_rx[i];
            p_calls_tx[i] = v2.calls_tx[i];
            p_sms_rx[i]   = v2.sms_rx[i];
            p_sms_tx[i]   = v2.sms_tx[i];
        }
        return;
    }
    if (n == (long)sizeof(p_comms_store_v3_t) && st.magic == 0x334D5350u) {
        static p_comms_store_v3_t v3;
        __builtin_memcpy(&v3, &st, sizeof(v3));
        if (v3.calls_rx_cnt >= 0 && v3.calls_rx_cnt <= 200) p_calls_rx_cnt = v3.calls_rx_cnt;
        if (v3.calls_tx_cnt >= 0 && v3.calls_tx_cnt <= 200) p_calls_tx_cnt = v3.calls_tx_cnt;
        if (v3.sms_rx_cnt >= 0 && v3.sms_rx_cnt <= 200)     p_sms_rx_cnt   = v3.sms_rx_cnt;
        if (v3.sms_tx_cnt >= 0 && v3.sms_tx_cnt <= 200)     p_sms_tx_cnt   = v3.sms_tx_cnt;
        for (int i = 0; i < 200; i++) {
            p_calls_rx[i] = v3.calls_rx[i];
            p_calls_tx[i] = v3.calls_tx[i];
            p_sms_rx[i]   = v3.sms_rx[i];
            p_sms_tx[i]   = v3.sms_tx[i];
        }
        return;
    }
    if (n == (long)sizeof(st) && st.magic == 0x344D5350u) {
        if (st.calls_rx_cnt >= 0 && st.calls_rx_cnt <= P_CALLS_MAX) p_calls_rx_cnt = st.calls_rx_cnt;
        if (st.calls_tx_cnt >= 0 && st.calls_tx_cnt <= P_CALLS_MAX) p_calls_tx_cnt = st.calls_tx_cnt;
        if (st.sms_rx_cnt >= 0 && st.sms_rx_cnt <= P_SMS_MAX)       p_sms_rx_cnt   = st.sms_rx_cnt;
        if (st.sms_tx_cnt >= 0 && st.sms_tx_cnt <= P_SMS_MAX)       p_sms_tx_cnt   = st.sms_tx_cnt;
        for (int i = 0; i < P_CALLS_MAX; i++) {
            p_calls_rx[i] = st.calls_rx[i];
            p_calls_tx[i] = st.calls_tx[i];
        }
        for (int i = 0; i < P_SMS_MAX; i++) {
            p_sms_rx[i]   = st.sms_rx[i];
            p_sms_tx[i]   = st.sms_tx[i];
        }
    }
}

/* Unread state of each received SMS (newest first, like p_sms_rx), kept in
 * /persist/sms_new.bin so the envelope and the badges survive a reboot.
 * A message turns read when it is opened, from the phone or from the XMB. */
static unsigned char p_sms_rx_new[P_SMS_MAX];

static void p_sms_new_count(void) {
    int n = 0;
    for (int i = 0; i < p_sms_rx_cnt && i < P_SMS_MAX; i++) n += p_sms_rx_new[i] ? 1 : 0;
    p_sms_unread = n;
}

static void p_sms_new_save(void) {
    int cnt = p_sms_rx_cnt;
    p_write_store("/persist/sms_new.bin", "/persist/sms_new.tmp", &cnt, sizeof(cnt), p_sms_rx_new, cnt);
}

static void p_sms_new_load(void) {
    int fd = (int)sc3(5, (long)"/persist/sms_new.bin", 0, 0);
    if (fd >= 0) {
        int cnt = 0;
        if (sc3(3, fd, (long)&cnt, sizeof(cnt)) == (long)sizeof(cnt) && cnt > 0 && cnt <= P_SMS_MAX)
            sc3(3, fd, (long)p_sms_rx_new, cnt < p_sms_rx_cnt ? cnt : p_sms_rx_cnt);
        sc1(6, fd);
    }
    p_sms_new_count();
}

static void p_sms_mark_read(int i) {
    if (i < 0 || i >= p_sms_rx_cnt || !p_sms_rx_new[i]) return;
    p_sms_rx_new[i] = 0;
    p_sms_new_count();
    p_sms_new_save();
}

/* ---- message search and delete ---- */
static int p_ci_has(const char *hay, const char *needle) {
    if (!needle[0]) return 1;
    for (; *hay; hay++) {
        int k = 0;
        for (;;) {
            char a = hay[k], b = needle[k];
            if (!b) return 1;
            if (!a) break;
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) break;
            k++;
        }
    }
    return 0;
}
static int p_msg_match(const p_sms_t *m) {
    return !p_msg_qlen || p_ci_has(m->peer, p_msg_q) || p_ci_has(m->num, p_msg_q) || p_ci_has(m->text, p_msg_q);
}
/* Real indices of the messages of one box that match the search. */
static int p_msg_build(int sent, short *map) {
    const p_sms_t *arr = sent ? p_sms_tx : p_sms_rx;
    int cnt = sent ? p_sms_tx_cnt : p_sms_rx_cnt, n = 0;
    for (int i = 0; i < cnt; i++) if (p_msg_match(&arr[i])) map[n++] = (short)i;
    return n;
}
static int p_msg_pos(const short *map, int n, int real) {
    for (int i = 0; i < n; i++) if (map[i] == real) return i;
    return -1;
}
static void p_sms_delete(int sent, int i) {
    p_sms_t *arr = sent ? p_sms_tx : p_sms_rx;
    int *cnt = sent ? &p_sms_tx_cnt : &p_sms_rx_cnt;
    if (i < 0 || i >= *cnt) return;
    for (int k = i; k + 1 < *cnt; k++) {
        arr[k] = arr[k + 1];
        if (!sent) p_sms_rx_new[k] = p_sms_rx_new[k + 1];
    }
    (*cnt)--;
    __builtin_memset(&arr[*cnt], 0, sizeof(arr[0]));
    if (!sent) { p_sms_rx_new[*cnt] = 0; p_sms_new_count(); p_sms_new_save(); }
    p_save_calls_and_sms();
}
/* Length of s that fits in px pixels at the given text scale. */
static int p_fit_chars(int px, int scale) { int n = px / (6 * scale); return n < 1 ? 1 : n; }
static void p_copy_fit(char *dst, const char *src, int max_chars, int cap) {
    int n = 0;
    while (src[n] && n < max_chars && n < cap - 1) { dst[n] = src[n]; n++; }
    if (src[n] && n >= 2 && max_chars < cap) { dst[n - 1] = '.'; dst[n - 2] = '.'; }
    dst[n] = 0;
}

#include "android_import.h"

static void p_send_composed_sms(void) {
    if (p_compose_len <= 0) return;
    if (opt_airplane) { md_strcpy(md_sms_status, "AEREO ON: NON INVIATO", sizeof(md_sms_status)); return; }
    char dest[20];
    int dn = 0;
    for (const char *c = p_compose_num; *c && dn < (int)sizeof(dest) - 1; c++)
        if ((*c >= '0' && *c <= '9') || (*c == '+' && dn == 0)) dest[dn++] = *c;
    dest[dn] = 0;
    if (!md_sms_send(dest, p_compose_txt, now_ms())) {
        md_strcpy(md_sms_status, md_sms_state ? "ATTENDI INVIO..." : "ERRORE SMS", sizeof(md_sms_status));
        audio_play_xmb_back();
        return;
    }
    if (p_sms_tx_cnt < P_SMS_MAX) p_sms_tx_cnt++;
    for (int i = p_sms_tx_cnt - 1; i > 0; i--) p_sms_tx[i] = p_sms_tx[i - 1];
    p_strcpy(p_sms_tx[0].peer, p_compose_name[0] ? p_compose_name : p_compose_num, sizeof(p_sms_tx[0].peer));
    p_strcpy(p_sms_tx[0].num,  p_compose_num, sizeof(p_sms_tx[0].num));
    p_fmt_now(p_sms_tx[0].time);
    p_strcpy(p_sms_tx[0].text, p_compose_txt, sizeof(p_sms_tx[0].text));
    p_compose_txt[0] = 0;
    p_compose_len = 0;
    p_save_calls_and_sms();
    p_msg_tab = 1; /* jump to INVIATI */
    p_msg_sel = 0;
    audio_play_xmb_confirm();
}

/* SMS from the modem (+CMT): newest first in RICEVUTI, saved at once. */

static void p_sms_received(const char *num, const char *text) {
    if (p_sms_rx_cnt < P_SMS_MAX) p_sms_rx_cnt++;
    for (int i = p_sms_rx_cnt - 1; i > 0; i--) { p_sms_rx[i] = p_sms_rx[i - 1]; p_sms_rx_new[i] = p_sms_rx_new[i - 1]; }
    p_sms_rx_new[0] = 1;
    const char *name = p_contact_find_by_num(num);
    p_strcpy(p_sms_rx[0].peer, name[0] ? name : num, sizeof(p_sms_rx[0].peer));
    p_strcpy(p_sms_rx[0].num, num, sizeof(p_sms_rx[0].num));
    p_fmt_now(p_sms_rx[0].time);
    p_strcpy(p_sms_rx[0].text, text, sizeof(p_sms_rx[0].text));
    if (p_screen == PS_MESSAGES && p_msg_tab == 0) p_msg_sel = 0;
    p_sms_new_count();
    p_save_calls_and_sms();
    p_sms_new_save();
}

/* Z1010-style real File Manager browser */
#define P_FM_MAX 128
typedef struct {
    char name[128];
    char path[768];
    int  is_dir;
} p_fm_entry_t;

static p_fm_entry_t p_fm_list[P_FM_MAX];
static int  p_fm_cnt = 0;
static char p_fm_dir[768] = "/mnt/internal";
static char p_fm_clip[768];
static int p_fm_clip_mode; /* 1 copy, 2 move */
static int p_fm_clip_is_dir;
static uint64_t p_fm_copy_total, p_fm_copy_done;
static void p_fm_scan_dir(const char *path);

static void p_fm_progress(const char *title) {
    fill_rect(frame_buf,0,0,PW,PH,5,12,24,255);
    draw_text(frame_buf,48,500,title,3,255,255,255,255);
    draw_border(frame_buf,48,570,PW-96,30,2,100,205,255,255);
    uint32_t done_kb=(uint32_t)(p_fm_copy_done>>10), total_kb=(uint32_t)(p_fm_copy_total>>10);
    if(p_fm_copy_done && !done_kb) done_kb=1;
    if(p_fm_copy_total && !total_kb) total_kb=1;
    int pct=0;
    if(total_kb && done_kb>=total_kb) pct=100;
    else if(total_kb) {
        uint32_t remainder=done_kb;
        for(int i=0;i<100;i++) {
            if(remainder>=total_kb-done_kb){remainder-=total_kb-done_kb;++pct;}
            else remainder+=done_kb;
        }
    }
    fill_rect(frame_buf,52,574,(PW-104)*pct/100,22,45,165,240,255);
    draw_2d(frame_buf,PW/2-18,630,pct,3,255,255,255,255);
    draw_text(frame_buf,PW/2+27,630,"%",3,255,255,255,255);
    blit_fb(g_fbfd,g_fb);
    wdt_disarm_and_kick();
}

static uint64_t p_fm_measure_tree(const char *path, int is_dir) {
    if (!is_dir) {
        int fd=(int)sc3(5,(long)path,0,0); if(fd<0)return 0;
        long n=sc3(19,fd,0,2); sc1(6,fd); return n>0?(uint64_t)n:0;
    }
    int dfd=(int)sc3(5,(long)path,ARM_O_DIRECTORY,0); if(dfd<0)return 0;
    uint8_t buf[1024]; uint64_t total=0;
    for(;;){long n=sc3(217,dfd,(long)buf,sizeof(buf));if(n<=0)break;
        for(long pos=0;pos<n;){struct linux_dirent64_u *de=(struct linux_dirent64_u*)(buf+pos);pos+=de->d_reclen;
            if(de->d_name[0]=='.'&&(de->d_name[1]==0||(de->d_name[1]=='.'&&de->d_name[2]==0)))continue;
            char child[768];str_cat_path(child,sizeof(child),path,de->d_name);
            total+=p_fm_measure_tree(child,de->d_type==4);
        }
    }
    sc1(6,dfd); return total;
}

static int p_fm_copy_file(const char *src,const char *dst) {
    int in=(int)sc3(5,(long)src,0,0); if(in<0)return 0;
    int out=(int)sc3(5,(long)dst,01101,0666); if(out<0){sc1(6,in);return 0;}
    uint8_t buf[8192]; int ok=1;
    for(;;){long n=sc3(3,in,(long)buf,sizeof(buf));if(n==0)break;if(n<0){ok=0;break;}
        long off=0;while(off<n){long w=sc3(4,out,(long)(buf+off),n-off);if(w<=0){ok=0;break;}off+=w;}if(!ok)break;
        p_fm_copy_done+=(uint64_t)n;p_fm_progress("COPIA FILE IN CORSO");
    }
    sc1(6,in);sc1(6,out);if(!ok)sc1(10,(long)dst);return ok;
}

static int p_fm_copy_tree(const char *src,const char *dst,int is_dir) {
    if(!is_dir)return p_fm_copy_file(src,dst);
    sc3(39,(long)dst,0777,0);
    int dfd=(int)sc3(5,(long)src,ARM_O_DIRECTORY,0);if(dfd<0)return 0;
    uint8_t buf[1024];int ok=1;
    for(;;){long n=sc3(217,dfd,(long)buf,sizeof(buf));if(n<=0)break;
        for(long pos=0;pos<n;){struct linux_dirent64_u *de=(struct linux_dirent64_u*)(buf+pos);pos+=de->d_reclen;
            if(de->d_name[0]=='.'&&(de->d_name[1]==0||(de->d_name[1]=='.'&&de->d_name[2]==0)))continue;
            char a[768],b[768];str_cat_path(a,sizeof(a),src,de->d_name);str_cat_path(b,sizeof(b),dst,de->d_name);
            if(!p_fm_copy_tree(a,b,de->d_type==4)){ok=0;break;}
        }
        if(!ok)break;
    }
    sc1(6,dfd);if(!ok)sc1(40,(long)dst);return ok;
}

static void p_fm_delete_tree(const char *path,int is_dir) {
    if(!is_dir){sc1(10,(long)path);return;}
    int dfd=(int)sc3(5,(long)path,ARM_O_DIRECTORY,0);
    if(dfd>=0){uint8_t buf[1024];for(;;){long n=sc3(217,dfd,(long)buf,sizeof(buf));if(n<=0)break;
        for(long pos=0;pos<n;){struct linux_dirent64_u *de=(struct linux_dirent64_u*)(buf+pos);pos+=de->d_reclen;
            if(de->d_name[0]=='.'&&(de->d_name[1]==0||(de->d_name[1]=='.'&&de->d_name[2]==0)))continue;
            char child[768];str_cat_path(child,sizeof(child),path,de->d_name);p_fm_delete_tree(child,de->d_type==4);
        }}sc1(6,dfd);}
    sc1(40,(long)path);
}

static int p_fm_action(int action) {
    if(p_fm_cnt<=0||p_file_sel>=p_fm_cnt)return 0;
    p_fm_entry_t *e=&p_fm_list[p_file_sel];
    if(e->is_dir==2 && action!=2)return 0;
    if(action==0){p_strcpy(p_fm_clip,e->path,sizeof(p_fm_clip));p_fm_clip_mode=1;p_fm_clip_is_dir=e->is_dir==1;launch_msg="COPIA PRONTA: NAVIGA E PREMI TRIANGOLO";return 1;}
    if(action==1){p_strcpy(p_fm_clip,e->path,sizeof(p_fm_clip));p_fm_clip_mode=2;p_fm_clip_is_dir=e->is_dir==1;launch_msg="SPOSTAMENTO PRONTO: NAVIGA E PREMI TRIANGOLO";return 1;}
    if(action==2){
        if(!p_fm_clip[0]){launch_msg="NESSUN FILE IN APPUNTI";return 0;}
        const char *base=p_fm_clip;for(int i=0;p_fm_clip[i];i++)if(p_fm_clip[i]=='/')base=p_fm_clip+i+1;
        char dst[768];str_cat_path(dst,sizeof(dst),p_fm_dir,base);
        int same=1;for(int i=0;p_fm_clip[i]||dst[i];i++)if(p_fm_clip[i]!=dst[i]){same=0;break;}
        if(same){launch_msg="DESTINAZIONE UGUALE ALL'ORIGINE";return 0;}
        int source_dir=p_fm_clip_is_dir;
        if(source_dir){int n=p_strlen(p_fm_clip);int inside=1;for(int i=0;i<n;i++)if(dst[i]!=p_fm_clip[i]){inside=0;break;}if(inside&&dst[n]=='/'){launch_msg="NON PUOI INCOLLARE UNA CARTELLA AL SUO INTERNO";return 0;}}
        p_fm_copy_total=p_fm_measure_tree(p_fm_clip,source_dir);p_fm_copy_done=0;
        if(!p_fm_copy_tree(p_fm_clip,dst,source_dir)){launch_msg="COPIA NON RIUSCITA";p_fm_scan_dir(p_fm_dir);return 0;}
        if(p_fm_clip_mode==2)p_fm_delete_tree(p_fm_clip,source_dir);
        p_fm_clip[0]=0;p_fm_clip_mode=0;p_fm_clip_is_dir=0;sc1(36,0);launch_msg="COPIA COMPLETATA";p_fm_scan_dir(p_fm_dir);return 1;
    }
    if(action==3){
        if(gs_dialog(g_fbfd,g_fb,(const uint16_t*)0,"ELIMINARE QUESTO ELEMENTO?",e->name,"SI, ELIMINA","ANNULLA",1)==0){p_fm_delete_tree(e->path,e->is_dir==1);sc1(36,0);p_fm_scan_dir(p_fm_dir);launch_msg="ELEMENTO ELIMINATO";return 1;}
    }
    return 0;
}

/* Audio file -> /persist/ringtone.wav (44.1 kHz mono, first 60 s) with
 * GStreamer (psp_ringtone.sh), then select the PERSONALIZZATA ringtone. */
static int p_fm_is_audio(const char *name) {
    static const char *const ext[] = { ".mp3", ".wav", ".ogg", ".m4a", ".aac", ".flac", ".oga", ".opus" };
    int n = p_strlen(name);
    for (unsigned k = 0; k < sizeof(ext) / sizeof(ext[0]); k++) {
        int m = p_strlen(ext[k]);
        if (n <= m) continue;
        int eq = 1;
        for (int i = 0; i < m; i++) {
            char c = name[n - m + i];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            if (c != ext[k][i]) { eq = 0; break; }
        }
        if (eq) return 1;
    }
    return 0;
}

/* Converts any audio file into /persist/ringtone.wav (PERSONALIZZATA). Used by
 * the phone file manager and by TRIANGLE on a song in the XMB music list. */
static void p_set_ringtone_file(const char *path) {
    int bx = is_portrait ? 70 : 340, by = is_portrait ? 560 : 290, bw = is_portrait ? PW - 140 : 600;
    fill_rect(frame_buf, bx, by, bw, 140, 14, 30, 58, 250);
    draw_border(frame_buf, bx, by, bw, 140, 3, 120, 210, 255, 255);
    draw_text(frame_buf, bx + 30, by + 50, "PREPARO LA SUONERIA...", 3, 255, 255, 255, 255);
    blit_fb(g_fbfd, g_fb);
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/bin/busybox", "sh", "/system/bin/psp_ringtone.sh", path,
                               "/persist/ringtone.wav", (const char *)0 };
        const char *envp[] = { "PATH=/system/bin:/bin:/sbin", "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    int st = -1;
    if (pid > 0) {
        for (int t = 0; t < 6000; t++) {       /* 60 s at most */
            if (sc4(114, pid, (long)&st, 1, 0) == pid) break;
            wdt_disarm_and_kick();
            sleep_ms(10);
            if (t == 5999) { sc3(37, pid, 9, 0); sc4(114, pid, (long)&st, 0, 0); st = -1; }
        }
    }
    if (st == 0) {
        opt_ringtone = RINGTONE_COUNT - 1;      /* PERSONALIZZATA */
        cfg_save();
        launch_msg = "SUONERIA IMPOSTATA";
        ringer_preview();
    } else {
        launch_msg = "FILE AUDIO NON LEGGIBILE";
    }
}

static void p_fm_set_ringtone(const p_fm_entry_t *e) { p_set_ringtone_file(e->path); }

static void p_fm_action_menu(void) {
    const char *labels[6];
    int act[6], n = 0;
    static const char *const base[4] = { "COPIA", "SPOSTA", "INCOLLA QUI", "ELIMINA" };
    for (int i = 0; i < 4; i++) { labels[n] = base[i]; act[n++] = i; }
    if (p_file_sel < p_fm_cnt && p_fm_list[p_file_sel].is_dir == 0 && p_fm_is_audio(p_fm_list[p_file_sel].name)) {
        labels[n] = "IMPOSTA COME SUONERIA"; act[n++] = 10;
    }
    labels[n] = "ANNULLA"; act[n++] = -1;
    int selected = 0, old[6] = {0}; const int pins[] = {114,82,83,81,167,92};
    for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]);
    int tx = 0, ty = 0, prev_t = ft5336_read(&tx, &ty);
    int x = 70, y = 300, h = 110 + n * 78;
    for (;;) {
        fill_rect(frame_buf, 0, 0, PW, PH, 0, 0, 0, 145);
        fill_rect(frame_buf, x, y, PW - 140, h, 14, 30, 58, 250);
        draw_border(frame_buf, x, y, PW - 140, h, 3, 120, 210, 255, 255);
        draw_text(frame_buf, x + 24, y + 18, "GESTIONE FILE", 3, 255, 255, 255, 255);
        for (int i = 0; i < n; i++) {
            int yy = y + 92 + i * 78;
            if (i == selected) fill_rect(frame_buf, x + 12, yy - 5, PW - 164, 64, 40, 120, 210, 240);
            draw_text(frame_buf, x + 34, yy + 8, labels[i], 3, 255, 255, 255, 255);
        }
        blit_fb(g_fbfd, g_fb);
        int hit = -1, choose = -1;
        while (hit < 0 && choose < 0) {
            for (int i = 0; i < 6; i++) { int v = gs_pressed(pins[i]); if (v && !old[i]) hit = pins[i]; old[i] = v; }
            int t = ft5336_read(&tx, &ty);
            if (t && !prev_t) {
                int r = (ty - (y + 87)) / 78;
                if (tx >= x && tx < PW - x && ty >= y + 87 && r >= 0 && r < n) choose = r;
                else if (ty < y || ty > y + h) return;     /* tap outside: close */
            }
            prev_t = t;
            wdt_disarm_and_kick();
            sleep_ms(12);
        }
        if (hit == 114 || hit == 83) selected = (selected + n - 1) % n;
        else if (hit == 82 || hit == 81) selected = (selected + 1) % n;
        else if (hit == 92) return;
        else if (hit == 167) choose = selected;
        if (choose >= 0) {
            if (act[choose] == 10) p_fm_set_ringtone(&p_fm_list[p_file_sel]);
            else if (act[choose] >= 0) p_fm_action(act[choose]);
            return;
        }
    }
}

static void p_fm_scan_dir(const char *path) {
    p_strcpy(p_fm_dir, path, sizeof(p_fm_dir));
    const char *dir = p_fm_dir;
    p_fm_cnt = 0;
    p_file_sel = 0;

    /* Add ".." parent entry if not at storage root */
    int at_root = 1;
    const char *r0 = "/mnt/internal", *r1 = "/mnt/sdcard";
    int m0 = 1, m1 = 1;
    for (int i = 0; dir[i] || r0[i]; i++) if (dir[i] != r0[i]) { m0 = 0; break; }
    for (int i = 0; dir[i] || r1[i]; i++) if (dir[i] != r1[i]) { m1 = 0; break; }
    if (!m0 && !m1 && dir[1] != 0) at_root = 0;
    if (at_root && (p_file_cat == 2 || p_file_cat == 4)) {
        p_strcpy(p_fm_list[0].name, "SUONI DI PROVA", sizeof(p_fm_list[0].name));
        p_strcpy(p_fm_list[0].path, "/suoni", sizeof(p_fm_list[0].path));
        p_fm_list[0].is_dir = 1;
        p_fm_cnt = 1;
    }
    if (!at_root) {
        p_strcpy(p_fm_list[0].name, ".. (INDIETRO)", sizeof(p_fm_list[0].name));
        p_strcpy(p_fm_list[0].path, dir, sizeof(p_fm_list[0].path));
        int last = 0;
        for (int i = 1; p_fm_list[0].path[i]; i++) if (p_fm_list[0].path[i] == '/') last = i;
        p_fm_list[0].path[last > 0 ? last : 1] = 0;
        if (dir[0]=='/' && dir[1]=='s' && dir[2]=='u')
            p_strcpy(p_fm_list[0].path, p_file_src ? "/mnt/sdcard" : "/mnt/internal", sizeof(p_fm_list[0].path));
        p_fm_list[0].is_dir = 2; /* parent */
        p_fm_cnt = 1;
    }

    int dfd = (int)sc3(5, (long)dir, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return;

    uint8_t buf[2048];
    /* Put the user-facing media directories before the Android data folders. */
    const int prioritize = at_root && p_file_cat == 4;
    for (int pass = prioritize ? 0 : 1; pass < 3 && p_fm_cnt < P_FM_MAX; pass++) {
        sc3(19, dfd, 0, 0); /* lseek to 0 */
        for (;;) {
            long n = sc3(217 /* __NR_getdents64 */, dfd, (long)buf, sizeof(buf));
            if (n <= 0 || p_fm_cnt >= P_FM_MAX) break;
            long pos = 0;
            while (pos < n && p_fm_cnt < P_FM_MAX) {
                struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
                if (de->d_name[0] != '.') {
                    int is_d = (de->d_type == 4); /* DT_DIR */
                    if (de->d_type == 0) {
                        char probe[768]; str_cat_path(probe,sizeof(probe),dir,de->d_name);
                        int pd=(int)sc3(5,(long)probe,ARM_O_DIRECTORY,0);
                        if(pd>=0){is_d=1;sc1(6,pd);}
                    }
                    if (p_strlen(dir) + 1 + p_strlen(de->d_name) >= (int)sizeof(p_fm_list[0].path)) {
                        pos += de->d_reclen;
                        continue;
                    }
                    int group = is_d ? 1 : 2;
                    if (is_d && prioritize) {
                        static const char *const media[] = { "PSP", "ISO", "PS1", "PICTURE", "MUSIC", "VIDEO", "DCIM", "WhatsApp" };
                        for (unsigned i = 0; i < sizeof(media) / sizeof(media[0]); ++i)
                            if (p_strlen(de->d_name) == p_strlen(media[i]) && p_strend_ci(de->d_name, media[i])) group = 0;
                    }
                    if (pass == group) {
                        /* Filter for FOTO (1) or MUSICA (2) if opened via those icons */
                        int keep = 1;
                        if (p_file_cat == 1 && !is_d) {
                            keep = p_strend_ci(de->d_name, ".JPG") || p_strend_ci(de->d_name, ".PNG") || p_strend_ci(de->d_name, ".BMP");
                        } else if (p_file_cat == 2 && !is_d) {
                            static const char *const audio_exts[] = {
                                ".MP3", ".WAV", ".FLAC", ".OGG", ".OGA", ".OPUS", ".AAC", ".M4A", ".M4B",
                                ".WMA", ".AIF", ".AIFF", ".APE", ".WV", ".TTA", ".CAF", ".AU", ".AC3", ".DTS",
                                ".MP2", ".MPC", ".AMR", ".3GA", ".MKA", ".SPX", ".RA", ".MID", ".MIDI", ".KAR", ".RMI"
                            };
                            keep = 0;
                            for (unsigned ai = 0; ai < sizeof(audio_exts)/sizeof(audio_exts[0]); ++ai)
                                if (p_strend_ci(de->d_name, audio_exts[ai])) { keep = 1; break; }
                        }
                        if (keep) {
                            p_strcpy(p_fm_list[p_fm_cnt].name, de->d_name, sizeof(p_fm_list[0].name));
                            str_cat_path(p_fm_list[p_fm_cnt].path, sizeof(p_fm_list[0].path), dir, de->d_name);
                            p_fm_list[p_fm_cnt].is_dir = is_d ? 1 : 0;
                            p_fm_cnt++;
                        }
                    }
                }
                pos += de->d_reclen;
            }
        }
    }
    sc1(6, dfd);
}

static void p_fm_launch_media(const char *mode, const char *path) {
    int music = mode[2] == 'm';                 /* --music: may go to the background */
    if (mode[2] != 'p' || mode[3] != 'h') music_bg_stop();   /* photos keep the music */
    if (music) sc1(10, (long)MUSIC_BG_FILE);
    pcm_close();
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/bin/psp_media", mode, path, (const char *)0 };
        const char *envp[] = { (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0 && music) { music_wait_player(pid, 0); return; }
    if (pid > 0) {
        int st = 0;
        while (sc4(114, pid, (long)&st, 1, 0) != pid) { wdt_disarm_and_kick(); sleep_ms(30); }
    }
    init_gpio_baseline();
}

static void p_fm_open_selected(void) {
    if (usb_active || p_fm_cnt <= 0 || p_file_sel >= p_fm_cnt) return;
    p_fm_entry_t *e = &p_fm_list[p_file_sel];
    launch_msg = "";
    if (e->is_dir) {
        p_fm_scan_dir(e->path);
        audio_play_xmb_click();
    } else if (p_strend_ci(e->path, ".JPG") || p_strend_ci(e->path, ".JPEG") ||
               p_strend_ci(e->path, ".PNG") || p_strend_ci(e->path, ".BMP") ||
               p_strend_ci(e->path, ".GIF")) {
        audio_play_xmb_confirm();
        p_fm_launch_media("--photo", e->path);
    } else if (p_strend_ci(e->path, ".MP3")) {
        audio_play_xmb_confirm();
        p_fm_launch_media("--music", e->path);
    } else if (is_video_file(e->path)) {
        audio_play_xmb_confirm();
        launch_video_file(e->path);
    } else if (p_strend_ci(e->path, ".WAV")) {
        wav_play(e->path);
    } else if (p_strend_ci(e->path, ".ISO") || p_strend_ci(e->path, ".CSO") || ps1_disc_extension(e->path) ||
               p_strend_ci(e->path, ".PBP") || p_strend_ci(e->path, ".PBPX")) {
        audio_play_xmb_confirm();
        launch_game_file(e->path);
    } else {
        audio_play_xmb_click();
    }
}

static const char *const p_menu12_names[13] = {
    "TEMI", "BROWSER", "GIOCHI",
    "FOTO", "MESSAGGI", "MUSICA",
    "FILE", "RUBRICA", "CHIAMATE",
    "RETE / SIM", "SFONDI", "IMPOSTAZIONI", "MAPS"
};
static const char *const p_set_tabs[8] = {
    "GEN", "WIFI", "BT", "SUON", "DISP", "SIM", "BATT", "PSP"
};

static void p_draw_wallpaper_and_wave(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    if (p_wallpaper == 0) {
        fill_vgrad(frame_buf, 0, 0, PW, PH, th->bg_r, th->bg_g, th->bg_b, th->desk_r, th->desk_g, th->desk_b, 255);
    } else if (p_wallpaper == 1) {
        fill_vgrad(frame_buf, 0, 0, PW, PH / 2, 10, 14, 48, 22, 92, 118, 255);
        fill_vgrad(frame_buf, 0, PH / 2, PW, PH / 2, 22, 92, 118, 48, 18, 72, 255);
    } else if (p_wallpaper == 2) {
        fill_vgrad(frame_buf, 0, 0, PW, PH / 2, 42, 16, 68, 198, 78, 42, 255);
        fill_vgrad(frame_buf, 0, PH / 2, PW, PH / 2, 198, 78, 42, 14, 38, 86, 255);
    } else if (p_wallpaper == 3) {
        fill_vgrad(frame_buf, 0, 0, PW, PH, 4, 8, 24, 14, 24, 58, 255);
        for (int s = 0; s < 36; s++) {
            int sx = (s * 173 + 41) % (PW - 20) + 10;
            int sy = (s * 293 + 90) % (PH - 240) + 70;
            int br = ((s + (tick >> 3)) & 3) == 0 ? 255 : 170;
            fill_rect(frame_buf, sx, sy, 3, 3, br, br, 255, 220);
        }
    } else if (p_wallpaper == 4) {
        fill_vgrad(frame_buf, 0, 0, PW, PH, 6, 8, 20, 14, 26, 46, 255);
        for (int gx = 0; gx < PW; gx += 60) fill_rect(frame_buf, gx, 54, 1, PH - 150, th->acc_r, th->acc_g, th->acc_b, 48);
        for (int gy = 80; gy < PH - 96; gy += 60) fill_rect(frame_buf, 0, gy, PW, 1, th->acc_r, th->acc_g, th->acc_b, 48);
    } else {
        fill_vgrad(frame_buf, 0, 0, PW, PH, 8, 36, 82, 18, 128, 188, 255);
    }

    /* Iconic PSP fluid wave always floating in background */
    for (int layer = 0; layer < 16; layer++) {
        int alpha = (layer == 0) ? 165 : (layer == 8 ? 115 : 32);
        for (int x = 0; x < PW; x += 2) {
            int p1 = (x * 210 / PW) + tick + layer * 2;
            int p2 = (x * 320 / PW) - tick;
            int y = (PH * 56) / 100 + (fast_sin(p1) * 92) / 256 + (fast_sin(p2) * 42) / 256 + layer * 4;
            blendpx_mode(frame_buf, x, y, th->acc_r, th->acc_g, th->acc_b, alpha, 1);
            blendpx_mode(frame_buf, x + 1, y, th->acc_r, th->acc_g, th->acc_b, alpha, 1);
        }
    }
}

static void p_draw_chrome(const char *title, const char *lsk, const char *rsk, int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_wallpaper_and_wave(tick);
    /* Top status bar */
    fill_rect(frame_buf, 0, 0, PW, 54, th->title_r, th->title_g, th->title_b, 215);
    draw_text(frame_buf, 20, 16, opt_airplane ? "AEREO" : "PSP PHONE", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
    if (usb_active) {
        fill_rect(frame_buf, 210, 10, 118, 34, 240, 175, 20, 235);
        draw_text(frame_buf, 222, 18, "USB PC", 2, 16, 16, 20, 255);
    }
    draw_2d(frame_buf, PW - 210, 16, clk_hour, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 245);
    draw_text(frame_buf, PW - 186, 16, ":", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 245);
    draw_2d(frame_buf, PW - 174, 16, clk_min, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 245);
    draw_battery(frame_buf, PW - 76, 16, tick);
    draw_wifi_status_icon(frame_buf, PW - 262, 14);
    draw_bt_status_icon(frame_buf, PW - 310, 14);
    draw_gps_status_icon(frame_buf, 140, 14, tick);
    if (p_sms_unread > 0) {
        /* unread SMS: envelope + count */
        int ex = usb_active ? 336 : 214;
        fill_rect(frame_buf, ex, 14, 36, 26, 245, 245, 250, 245);
        draw_border(frame_buf, ex, 14, 36, 26, 2, 40, 110, 205, 255);
        for (int k = 0; k < 9; k++) {
            fill_rect(frame_buf, ex + 2 + k * 2, 16 + k, 2, 2, 40, 110, 205, 255);
            fill_rect(frame_buf, ex + 32 - k * 2, 16 + k, 2, 2, 40, 110, 205, 255);
        }
        char sb[3] = { (char)('0' + (p_sms_unread > 9 ? 9 : p_sms_unread)), 0, 0 };
        draw_text(frame_buf, ex + 42, 18, sb, 2, 120, 200, 255, 255);
    }
    wa_draw_icon(frame_buf, 318, 14, tick);
    /* 5 colored signal bars in Phone top bar */
    {
        int bars = opt_airplane ? 0 : (md_sig_bars > 5 ? 5 : md_sig_bars);
        static const uint8_t br[5] = { 245, 255, 195, 110,  55 };
        static const uint8_t bg[5] = {  85, 185, 240, 245, 245 };
        static const uint8_t bb[5] = {  65,  50,  65,  95, 130 };
        for (int b = 0; b < 5; b++) {
            int bh = 6 + b * 4;
            int bx = PW - 452 + b * 8;
            int by = 38 - bh;
            int lit = (b < bars);
            fill_rect(frame_buf, bx, by, 5, bh,
                      lit ? br[b] : 95, lit ? bg[b] : 105, lit ? bb[b] : 120, lit ? 255 : 130);
        }
    }
    /* Compact SIM status pills: hide missing 2nd SIM when only 1 SIM is present */
    {
        int single_sim = -1;
        if (md_sim_state[0] != SIM_ST_ABSENT && md_sim_state[1] == SIM_ST_ABSENT) single_sim = 0;
        else if (md_sim_state[1] != SIM_ST_ABSENT && md_sim_state[0] == SIM_ST_ABSENT) single_sim = 1;
        for (int si = 0; si < 2; si++) {
            if (single_sim >= 0 && si != single_sim) continue;
            int sx = (single_sim >= 0) ? (PW - 356) : (PW - 398 + si * 42);
            int on = !opt_airplane && (md_sim_mode == 2 || md_sim_mode == si);
            fill_rect(frame_buf, sx, 14, 38, 26, on ? 28 : 45, on ? 125 : 48, on ? 72 : 58, 220);
            draw_border(frame_buf, sx, 14, 38, 26, 1, on ? 140 : 110, on ? 255 : 115, on ? 180 : 125, 220);
            draw_text(frame_buf, sx + 6, 20, si == 0 ? "S1" : "S2", 2, on ? 255 : 140, on ? 255 : 145, on ? 255 : 155, 245);
        }
    }

    if (title && title[0]) {
        fill_rect(frame_buf, 0, 54, PW, 68, th->title_r, th->title_g, th->title_b, 195);
        fill_rect(frame_buf, 0, 120, PW, 2, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 28, 76, title, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    }

    /* Bottom softkey bar (96px tall) */
    fill_rect(frame_buf, 0, PH - 96, PW, 96, th->soft_r, th->soft_g, th->soft_b, 205);
    fill_rect(frame_buf, 0, PH - 96, PW, 2, th->acc_r, th->acc_g, th->acc_b, 200);
    if (lsk && lsk[0]) {
        fill_rect(frame_buf, 18, PH - 80, 210, 64, th->hi_r, th->hi_g, th->hi_b, 195);
        draw_text(frame_buf, 36, PH - 58, lsk, 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
    }
    if (rsk && rsk[0]) {
        fill_rect(frame_buf, PW - 228, PH - 80, 210, 64, th->hi_r, th->hi_g, th->hi_b, 155);
        draw_text(frame_buf, PW - 208, PH - 58, rsk, 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
    }
}

static void p_render_home(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("", "CHIAMA", "RUBRICA", tick);

    /* Left CHIAMA button (green) */
    fill_vgrad(frame_buf, 18, PH - 80, 210, 64, 52, 198, 96, 18, 120, 48, 235);
    draw_border(frame_buf, 18, PH - 80, 210, 64, 2, 180, 255, 200, 210);
    draw_text(frame_buf, 54, PH - 58, "CHIAMA", 3, 255, 255, 255, 255);

    /* Center MENU icon: PURE 3x3 white dots, NO border and NO background box! */
    for (int gr = 0; gr < 3; gr++) {
        for (int gc = 0; gc < 3; gc++) {
            int gx = PW / 2 - 22 + gc * 18;
            int gy = PH - 70 + gr * 18;
            fill_rect(frame_buf, gx + 2, gy + 2, 8, 8, 0, 0, 0, 110);
            fill_rect(frame_buf, gx, gy, 8, 8, 255, 255, 255, 255);
        }
    }

    /* Standby operator & profile badge */
    draw_text(frame_buf, 48, 92, opt_airplane ? "MODALITA AEREO" : md_home_network_label(),
              3, th->txt_r, th->txt_g, th->txt_b, 240);
    /* Direct shortcut to the PSP XMB, away from the phone's softkey targets. */
    fill_rect(frame_buf, PW - 168, 76, 144, 48, th->title_r, th->title_g, th->title_b, 200);
    draw_border(frame_buf, PW - 168, 76, 144, 48, 1, th->acc_r, th->acc_g, th->acc_b, 210);
    draw_text(frame_buf, PW - 136, 92, "VAI A XMB", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 48, 134, usb_active ? "DISCO USB COLLEGATO AL PC" : p_profiles[p_profile], 2,
              usb_active ? 255 : th->acc_r, usb_active ? 220 : th->acc_g, usb_active ? 90 : th->acc_b, 235);

    /* SIM visual card(s) in Home: single wide card when only 1 SIM is present, else dual cards */
    {
        int single_sim = -1;
        if (md_sim_state[0] != SIM_ST_ABSENT && md_sim_state[1] == SIM_ST_ABSENT) single_sim = 0;
        else if (md_sim_state[1] != SIM_ST_ABSENT && md_sim_state[0] == SIM_ST_ABSENT) single_sim = 1;
        for (int si = 0; si < 2; si++) {
            if (single_sim >= 0 && si != single_sim) continue;
            int cx = (single_sim >= 0) ? 48 : (48 + si * 320);
            int cy = 178, cw = (single_sim >= 0) ? (PW - 96) : 304, ch = 82;
            int active = !opt_airplane && (md_sim_mode == 2 || md_sim_mode == si);
            fill_rect(frame_buf, cx, cy, cw, ch, th->title_r, th->title_g, th->title_b, active ? 185 : 110);
            draw_border(frame_buf, cx, cy, cw, ch, active ? 2 : 1,
                        active ? th->acc_r : 110, active ? th->acc_g : 115, active ? th->acc_b : 125, 210);
            /* Mini SIM chip icon */
            fill_rect(frame_buf, cx + 14, cy + 16, 36, 48, active ? 225 : 95, active ? 185 : 95, active ? 65 : 100, 235);
            draw_border(frame_buf, cx + 14, cy + 16, 36, 48, 1, 255, 255, 255, 200);
            draw_text(frame_buf, cx + 26, cy + 32, si == 0 ? "1" : "2", 2, 16, 20, 28, 255);
            /* SIM title: real operator name when ready, else SIM 1 / SIM 2 */
            {
                const char *op_lbl = md_sim_operator_label(si);
                int op_scale = (single_sim < 0 && p_strlen(op_lbl) > 8) ? 2 : 3;
                draw_text(frame_buf, cx + 64, cy + (op_scale == 2 ? 20 : 16), op_lbl, op_scale,
                          active ? th->t_fg_r : 150, active ? th->t_fg_g : 155, active ? th->t_fg_b : 165, 255);
            }
            const char *st_s = opt_airplane ? "AEREO" : (!active ? "BLOCCATA" :
                               (md_sim_state[si] == SIM_ST_READY ? "ATTIVA" :
                               (md_sim_state[si] == SIM_ST_PIN ? "PIN RICH." :
                               (md_sim_state[si] == SIM_ST_PUK ? "PUK RICH." :
                               (md_sim_state[si] == SIM_ST_ABSENT ? "ASSENTE" :
                               (md_sim_state[si] == SIM_ST_BUSY ? "SIM OCCUPATA" : "IN ATTESA"))))));
            draw_text(frame_buf, cx + 64, cy + 50, st_s, 2,
                      active ? 120 : 185, active ? 245 : 120, active ? 165 : 120, 240);
            /* 4 colored signal bars (red -> yellow -> lime -> green) */
            int bars = active ? (md_sig_bars > 4 ? 4 : (md_sig_bars > 0 ? md_sig_bars : 0)) : 0;
            static const uint8_t br[4] = { 245, 255, 165,  60 };
            static const uint8_t bg[4] = {  85, 195, 240, 245 };
            static const uint8_t bb[4] = {  65,  50,  75, 125 };
            for (int b = 0; b < 4; b++) {
                int bh = 8 + b * 7;
                int bx = cx + cw - 58 + b * 11;
                int by = cy + ch - 18 - bh;
                int lit = (b < bars);
                fill_rect(frame_buf, bx, by, 7, bh,
                          lit ? br[b] : 75, lit ? bg[b] : 85, lit ? bb[b] : 100, lit ? 255 : 130);
            }
        }
    }
    wa_draw_widget_phone(frame_buf, tick);
    if (md_in_call) {
        fill_rect(frame_buf, 48, 272, PW - 96, 40, 26, 148, 72, 245);
        draw_border(frame_buf, 48, 272, PW - 96, 40, 2, 160, 255, 190, 255);
        draw_text(frame_buf, 66, 284, "IN CHIAMATA - TOCCA PER TORNARE", 2, 255, 255, 255, 255);
        fill_rect(frame_buf, PW - 178, 272, 130, 40, 200, 40, 40, 250);
        draw_text(frame_buf, PW - 154, 284, "CHIUDI", 2, 255, 255, 255, 255);
    }

    /* Pixel-perfect centered Standby Clock (5 chars @ scale 10 = 290px -> x = (720-290)/2 = 215) */
    draw_2d(frame_buf, 215, 320, clk_hour, 10, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 335, 320, ":", 10, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_2d(frame_buf, 395, 320, clk_min, 10, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);

    /* Pixel-perfect centered Date (10 chars @ scale 4 = 236px -> x = (720-236)/2 = 242) */
    draw_2d(frame_buf, 242, 434, clk_day, 4, th->txt_r, th->txt_g, th->txt_b, 235);
    draw_text(frame_buf, 290, 434, "/", 4, th->txt_r, th->txt_g, th->txt_b, 235);
    draw_2d(frame_buf, 314, 434, clk_mon, 4, th->txt_r, th->txt_g, th->txt_b, 235);
    draw_text(frame_buf, 362, 434, "/2026", 4, th->txt_r, th->txt_g, th->txt_b, 235);

    /* Theme & wallpaper pill near bottom */
    fill_rect(frame_buf, 64, PH - 220, PW - 128, 64, th->title_r, th->title_g, th->title_b, 120);
    draw_border(frame_buf, 64, PH - 220, PW - 128, 64, 1, th->acc_r, th->acc_g, th->acc_b, 145);
    draw_text(frame_buf, 92, PH - 198, th->name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
    draw_text(frame_buf, PW - 270, PH - 198, p_wp_names[p_wallpaper], 2, th->acc_r, th->acc_g, th->acc_b, 235);

    draw_text(frame_buf, 40, PH - 134, usb_active ? "USB:DISCO PC" : (touch_ok ? "TOUCH:OK" : "TOUCH:--"), 2, th->txt_r, th->txt_g, th->txt_b, 185);
    draw_text(frame_buf, PW - 260, PH - 134, orient_mode ? "ROT:AUTO" : "MOD:MANUALE", 2, th->txt_r, th->txt_g, th->txt_b, 175);
}

/* ---- Phone games list and SDK apps in the menu grid ----------------------
 * Both reuse the XMB scanner (file_list/file_paths) and copy the result out;
 * an open XMB file submenu is closed because its list was replaced. */
#define PG_MAX 64
static int  pg_cnt, pg_sel, pg_top;
static char pg_name[PG_MAX][36];
static char pg_path[PG_MAX][128];
static unsigned char pg_on_sd[PG_MAX];

#define PAPP_MAX 12
static int  papp_cnt;
static unsigned papp_scan_ms;
static char papp_path[PAPP_MAX][128];
static char papp_name[PAPP_MAX][16];
static unsigned char papp_has_icon[PAPP_MAX];
static uint16_t papp_icon[PAPP_MAX][PGM_ICON_MAX_W * PGM_ICON_MAX_H];
static unsigned char papp_iw[PAPP_MAX], papp_ih[PAPP_MAX];
static int p_menu_top;            /* first grid row shown */

static void p_copy_scan(char (*names)[36], char (*paths)[128], unsigned char *sd, int *cnt, int max, int on_sd) {
    for (int i = 0; i < file_count && *cnt < max; i++) {
        p_strcpy(names[*cnt], file_list[i], 36);
        p_strcpy(paths[*cnt], file_paths[i], 128);
        if (sd) sd[*cnt] = (unsigned char)on_sd;
        (*cnt)++;
    }
}

static void p_scan_release_xmb(void) {
    file_count = 0;
    if (cur_cat >= 1 && cur_cat <= 4) sub_open = 0;
}

static void p_games_scan(void) {
    pg_cnt = 0;
    scan_place = PBPX_PLACE_GAMES;
    load_psp_files_for_selection(4, 0);
    p_copy_scan(pg_name, pg_path, pg_on_sd, &pg_cnt, PG_MAX, 0);
    load_psp_files_for_selection(4, 1);
    p_copy_scan(pg_name, pg_path, pg_on_sd, &pg_cnt, PG_MAX, 1);
    p_scan_release_xmb();
    if (pg_sel >= pg_cnt) pg_sel = pg_cnt ? pg_cnt - 1 : 0;
    launch_msg = "";
}

static void p_apps_scan(void) {
    static char nm[PAPP_MAX][36];
    int n = 0;
    scan_place = PBPX_PLACE_MENU;
    load_psp_files_for_selection(4, 0);
    p_copy_scan(nm, papp_path, 0, &n, PAPP_MAX, 0);
    load_psp_files_for_selection(4, 1);
    p_copy_scan(nm, papp_path, 0, &n, PAPP_MAX, 1);
    scan_place = PBPX_PLACE_GAMES;
    p_scan_release_xmb();
    for (int i = 0; i < n; i++) {
        pgm_load_game_meta(papp_path[i]);
        const char *t = pgm_title[0] ? pgm_title : nm[i];
        int k = 0;
        for (; t[k] && k < 15; k++) {
            char c = t[k];
            papp_name[i][k] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
        }
        papp_name[i][k] = 0;
        papp_has_icon[i] = (unsigned char)pgm_has_icon;
        if (pgm_has_icon) {
            papp_iw[i] = (unsigned char)pgm_icon_w; papp_ih[i] = (unsigned char)pgm_icon_h;
            for (int j = 0; j < pgm_icon_w * pgm_icon_h; j++) papp_icon[i][j] = pgm_icon_px[j];
        }
    }
    pgm_load_game_meta(0);
    papp_cnt = n;
    papp_scan_ms = now_ms();
    if (!papp_scan_ms) papp_scan_ms = 1;
    if (p_menu_sel >= 13 + papp_cnt) p_menu_sel = 12 + papp_cnt;
}

static int p_menu_total(void) { return 13 + papp_cnt; }
static const char *p_menu_name(int i) { return i < 13 ? p_menu12_names[i] : papp_name[i - 13]; }

static void p_draw_rgb565(const uint16_t *src, int sw, int sh, int dx, int dy, int dw, int dh) {
    for (int y = 0; y < dh; y++) {
        const uint16_t *row = src + (y * sh / dh) * sw;
        for (int x = 0; x < dw; x++) putpx_mode(frame_buf, dx + x, dy + y, row[x * sw / dw], is_portrait);
    }
}

static void p_open_games(void) {
    p_games_scan();
    pg_top = 0;
    p_screen = PS_GAMES;
}

static void p_open_xmb_games(void) {
    is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0;
}

static void p_games_launch(int i) {
    if (i < 0 || i >= pg_cnt) return;
    pg_sel = i;
    audio_play_xmb_confirm();
    launch_game_file(pg_path[i]);
}

static void p_render_games(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("GIOCHI", "AVVIA", "INDIETRO", tick);
    /* XMB button */
    fill_rect(frame_buf, PW - 200, 74, 164, 60, th->hi_r, th->hi_g, th->hi_b, 235);
    draw_border(frame_buf, PW - 200, 74, 164, 60, 2, th->acc_r, th->acc_g, th->acc_b, 235);
    draw_text(frame_buf, PW - 176, 92, "XMB", 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
    char cnt[24];
    p_strcpy(cnt, "GIOCHI: ", sizeof(cnt));
    int l = p_strlen(cnt);
    if (pg_cnt >= 10) cnt[l++] = (char)('0' + pg_cnt / 10 % 10);
    cnt[l++] = (char)('0' + pg_cnt % 10); cnt[l] = 0;
    draw_text(frame_buf, 40, 96, cnt, 2, th->txt_r, th->txt_g, th->txt_b, 255);

    if (!pg_cnt) {
        draw_text(frame_buf, 40, 240, "NESSUN GIOCO TROVATO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, 40, 300, "COPIA ISO / EBOOT / PBPX IN", 2, th->txt_r, th->txt_g, th->txt_b, 255);
        draw_text(frame_buf, 40, 330, "/PSP/GAME, /ISO O /PS1", 2, th->txt_r, th->txt_g, th->txt_b, 255);
        return;
    }
    /* Selected game: ICON0 and title */
    pgm_load_game_meta(pg_path[pg_sel]);
    fill_rect(frame_buf, 28, 150, PW - 56, 190, th->title_r, th->title_g, th->title_b, 170);
    if (pgm_has_icon) {
        fill_rect(frame_buf, 44, 163, 294, 164, 255, 255, 255, 200);
        pgm_draw_icon(frame_buf, 47, 166, 288, 158);
    }
    const char *title = pgm_title[0] ? pgm_title : pg_name[pg_sel];
    int tx = pgm_has_icon ? 356 : 48;
    char line[24];
    int tl = p_strlen(title), maxc = pgm_has_icon ? 14 : 26;
    for (int part = 0; part < 3 && part * maxc < tl; part++) {
        int k = 0;
        for (; k < maxc && title[part * maxc + k]; k++) line[k] = title[part * maxc + k];
        line[k] = 0;
        draw_text(frame_buf, tx, 180 + part * 34, line, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    }
    draw_text(frame_buf, tx, 292, pg_on_sd[pg_sel] ? "MICROSD" : "MEMORIA INTERNA", 2, th->acc_r, th->acc_g, th->acc_b, 230);

    /* List */
    const int top = 360, rh = 72, vis = 11;
    if (pg_sel < pg_top) pg_top = pg_sel;
    if (pg_sel >= pg_top + vis) pg_top = pg_sel - vis + 1;
    for (int r = 0; r < vis && pg_top + r < pg_cnt; r++) {
        int i = pg_top + r, y = top + r * rh;
        int sel = (i == pg_sel);
        fill_rect(frame_buf, 28, y, PW - 56, rh - 8, sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g,
                  sel ? th->hi_b : th->title_b, sel ? 225 : 120);
        char nm[36];
        p_strcpy(nm, pg_name[i], sizeof(nm));
        for (int k = 0; nm[k]; k++) if (nm[k] >= 'a' && nm[k] <= 'z') nm[k] = (char)(nm[k] - 32);
        if (p_strlen(nm) > 34) nm[34] = 0;
        draw_text(frame_buf, 48, y + 20, nm, 2, sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g,
                  sel ? th->hi_fg_b : th->t_fg_b, 255);
        if (pg_on_sd[i]) draw_text(frame_buf, PW - 120, y + 20, "SD", 2, th->acc_r, th->acc_g, th->acc_b, 230);
    }
    if (launch_msg[0]) {
        fill_rect(frame_buf, 28, PH - 160, PW - 56, 52, 150, 40, 40, 230);
        draw_text(frame_buf, 44, PH - 144, launch_msg, 2, 255, 255, 255, 255);
    }
}

static void p_games_touch(int tx, int ty) {
    if (tx >= PW - 200 && ty >= 70 && ty <= 140) { audio_play_xmb_confirm(); p_open_xmb_games(); return; }
    if (ty >= 150 && ty < 340 && pg_cnt) { p_games_launch(pg_sel); return; }
    if (ty >= 360) {
        int r = (ty - 360) / 72;
        if (r < 11 && pg_top + r < pg_cnt) p_games_launch(pg_top + r);
    }
}

static void p_games_key(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
    else if (pin == 5) { audio_play_xmb_confirm(); p_open_xmb_games(); }
    else if ((pin == 114 || pin == 168) && pg_sel > 0) { pg_sel--; audio_play_xmb_click(); }
    else if (pin == 82 && pg_sel + 1 < pg_cnt) { pg_sel++; audio_play_xmb_click(); }
    else if (pin == 83 || pin == 117) { pg_sel = pg_sel >= 11 ? pg_sel - 11 : 0; audio_play_xmb_click(); }
    else if (pin == 81 || pin == 118) { if (pg_cnt) { pg_sel = pg_sel + 11 < pg_cnt ? pg_sel + 11 : pg_cnt - 1; audio_play_xmb_click(); } }
    else if (pin == 167 || pin == 11) p_games_launch(pg_sel);
}

static void p_render_menu12(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("", "APRI", "INDIETRO", tick);

    fill_rect(frame_buf, 36, 74, PW - 72, 68, th->title_r, th->title_g, th->title_b, 155);
    draw_border(frame_buf, 36, 74, PW - 72, 68, 2, th->acc_r, th->acc_g, th->acc_b, 195);
    if (!papp_scan_ms || now_ms() - papp_scan_ms > 30000u) p_apps_scan();
    int total = p_menu_total();
    draw_text(frame_buf, 64, 96, p_menu_name(p_menu_sel), 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, PW - 210, 100, "LAUNCHER 3D", 2, th->acc_r, th->acc_g, th->acc_b, 210);
    {
        int srow = p_menu_sel / 3;
        if (srow < p_menu_top) p_menu_top = srow;
        if (srow > p_menu_top + 4) p_menu_top = srow - 4;
        int last_top = (total - 1) / 3 - 4;
        if (p_menu_top > last_top) p_menu_top = last_top < 0 ? 0 : last_top;
    }
    if (p_menu_top > 0) draw_text(frame_buf, PW / 2 - 12, 150, "^", 3, th->acc_r, th->acc_g, th->acc_b, 230);
    if ((total - 1) / 3 > p_menu_top + 4) draw_text(frame_buf, PW / 2 - 12, 1140, "V", 3, th->acc_r, th->acc_g, th->acc_b, 230);

    for (int i = p_menu_top * 3; i < total && i < (p_menu_top + 5) * 3; i++) {
        int col = i % 3, row = i / 3 - p_menu_top;
        int cx = 132 + col * 228;
        int cy = 240 + row * 190;
        int sel = (i == p_menu_sel);
        if (sel) {
            draw_circle(frame_buf, cx, cy, 78, 78, th->acc_r, th->acc_g, th->acc_b, 48);
            draw_circle(frame_buf, cx, cy, 60, 60, 255, 255, 255, 36);
        }
        if (i >= 13) {
            int a = i - 13;
            if (papp_has_icon[a]) {
                fill_rect(frame_buf, cx - 75, cy - 53, 150, 86, 255, 255, 255, sel ? 230 : 150);
                p_draw_rgb565(papp_icon[a], papp_iw[a], papp_ih[a], cx - 72, cy - 50, 144, 80);
            } else {
                fill_rect(frame_buf, cx - 46, cy - 50, 92, 84, th->hi_r, th->hi_g, th->hi_b, 230);
                draw_border(frame_buf, cx - 46, cy - 50, 92, 84, 3, th->acc_r, th->acc_g, th->acc_b, 255);
                char ch[2] = { papp_name[a][0] ? papp_name[a][0] : '?', 0 };
                draw_text(frame_buf, cx - 15, cy - 28, ch, 5, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
            }
        } else if (i < 12) {
            int src = psp3d_menu_map[i];
            const psp3d_icon_t *icn = sel ? &psp3d_menu_sel[src] : &psp3d_menu_unsel[src];
            psp3d_draw_scaled(frame_buf, cx, cy - 10, icn, 3);
        } else {
            /* Native Maps tile: folded map, route, and location pin. */
            fill_rect(frame_buf, cx - 42, cy - 48, 84, 76, 35, 108, 91, 255);
            fill_rect(frame_buf, cx - 42, cy - 15, 84, 14, 50, 149, 204, 255);
            fill_rect(frame_buf, cx - 22, cy - 48, 3, 76, 231, 231, 208, 255);
            fill_rect(frame_buf, cx + 18, cy - 48, 3, 76, 231, 231, 208, 255);
            fill_rect(frame_buf, cx - 17, cy + 10, 34, 5, 255, 205, 48, 255);
            fill_rect(frame_buf, cx + 12, cy - 8, 5, 22, 255, 205, 48, 255);
            draw_circle(frame_buf, cx + 14, cy - 28, 15, 15, 230, 53, 65, 255);
            draw_circle(frame_buf, cx + 14, cy - 28, 5, 5, 255, 255, 255, 255);
        }

        int ln = p_strlen(p_menu_name(i));
        if (sel) fill_rect(frame_buf, cx - ln * 6 - 14, cy + 56, ln * 12 + 28, 30, th->hi_r, th->hi_g, th->hi_b, 190);
        draw_text(frame_buf, cx - ln * 6, cy + 64, p_menu_name(i), 2,
                  sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
    }
}

#include "spam.h"

static void p_render_phonebook(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int picking = (p_screen == PS_MSG_PICK_CONTACT);
    p_pb_rebuild_filter();
    p_draw_chrome(picking ? "SCEGLI DESTINATARIO" : "RUBRICA PSP PHONE",
                  picking ? "SCEGLI" : "CHIAMA", p_pb_search_kbd ? "CHIUDI" : "INDIETRO", tick);
    if (!picking) {
        fill_rect(frame_buf, PW / 2 - 90, PH - 80, 180, 64, 42, 165, 85, 225);
        draw_text(frame_buf, PW / 2 - 58, PH - 58, "+NUOVO", 3, 255, 255, 255, 255);
    }
    if (!picking && !p_pb_search_kbd) {
        /* spam list, filtered by the search text when there is one */
        int found = spam_filter_count(p_pb_qlen ? p_pb_query : "");
        char lab[40];
        p_strcpy(lab, p_pb_qlen ? (found ? "NUMERI SPAM TROVATI: " : "NESSUNO SPAM CON QUESTA RICERCA")
                               : "LISTA NUMERI SPAM", sizeof(lab));
        if (p_pb_qlen && found) { int l = p_strlen(lab); if (found >= 10) lab[l++] = (char)('0' + found / 10 % 10); lab[l++] = (char)('0' + found % 10); lab[l] = 0; }
        fill_rect(frame_buf, 28, 1090, PW - 56, 70, 110, 30, 40, 225);
        draw_border(frame_buf, 28, 1090, PW - 56, 70, 2, 255, 140, 140, 230);
        draw_text(frame_buf, 52, 1114, lab, 2, 255, 255, 255, 255);
    }
    if (md_in_call) {
        fill_rect(frame_buf, 28, 126, PW - 56, 36, 26, 148, 72, 240);
        draw_text(frame_buf, 46, 136, "IN CHIAMATA - TOCCA PER TORNARE", 2, 255, 255, 255, 255);
        fill_rect(frame_buf, PW - 158, 126, 130, 36, 200, 40, 40, 250);
        draw_text(frame_buf, PW - 134, 136, "CHIUDI", 2, 255, 255, 255, 255);
    }
    /* Search bar */
    int sy = md_in_call ? 168 : 132;
    fill_rect(frame_buf, 28, sy, PW - 168, 56, th->title_r, th->title_g, th->title_b, 230);
    draw_border(frame_buf, 28, sy, PW - 168, 56, p_pb_search_kbd ? 3 : 2, th->acc_r, th->acc_g, th->acc_b, 235);
    draw_text(frame_buf, 44, sy + 18, p_pb_qlen ? p_pb_query : "CERCA NOME O NUMERO...", 2,
              p_pb_qlen ? th->t_fg_r : th->txt_r, p_pb_qlen ? th->t_fg_g : th->txt_g, p_pb_qlen ? th->t_fg_b : th->txt_b, 240);
    fill_rect(frame_buf, PW - 130, sy, 102, 56, p_pb_qlen ? 185 : th->hi_r, p_pb_qlen ? 55 : th->hi_g, p_pb_qlen ? 55 : th->hi_b, 230);
    draw_text(frame_buf, PW - 114, sy + 18, p_pb_qlen ? "PULISCI" : "CERCA", 2, 255, 255, 255, 255);

    int list_y = sy + 68;
    int max_vis = p_pb_search_kbd ? 3 : 8;
    int start = p_pb_sel >= max_vis ? p_pb_sel - max_vis + 1 : 0;
    if (p_pb_map_cnt == 0) {
        fill_rect(frame_buf, 28, list_y + 20, PW - 56, 110, th->title_r, th->title_g, th->title_b, 185);
        draw_text(frame_buf, 86, list_y + 62, "NESSUN CONTATTO TROVATO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    } else {
        for (int vi = 0; vi < max_vis && start + vi < p_pb_map_cnt; vi++) {
            int idx = start + vi;
            int ri = p_pb_map[idx];
            int y = list_y + vi * 108;
            int sel = (idx == p_pb_sel);
            fill_rect(frame_buf, 28, y, PW - 56, 94,
                      sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
            draw_border(frame_buf, 28, y, PW - 56, 94, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
            draw_text(frame_buf, 50, y + 16, p_contacts[ri].name, 3,
                      sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
            draw_text(frame_buf, 50, y + 56, p_contacts[ri].num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
            if (!picking) {
                fill_rect(frame_buf, PW - 138, y + 18, 96, 56, 175, 48, 52, 235);
                draw_border(frame_buf, PW - 138, y + 18, 96, 56, 1, 255, 180, 180, 220);
                draw_text(frame_buf, PW - 118, y + 36, "ELIM", 2, 255, 255, 255, 255);
            }
        }
    }

    /* Compact on-screen search keyboard (letters + digits) */
    if (p_pb_search_kbd) {
        static const char *const skbd[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM<" };
        for (int r = 0; r < 4; r++) {
            int rlen = p_strlen(skbd[r]);
            int x0 = (PW - rlen * 68) / 2;
            int ky = 620 + r * 116;
            for (int c = 0; c < rlen; c++) {
                char s[2] = { skbd[r][c], 0 };
                fill_rect(frame_buf, x0 + c * 68, ky, 62, 102, th->title_r, th->title_g, th->title_b, 235);
                draw_border(frame_buf, x0 + c * 68, ky, 62, 102, 2, th->acc_r, th->acc_g, th->acc_b, 210);
                draw_text(frame_buf, x0 + c * 68 + 20, ky + 34, s, 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
            }
        }
    }
}

static void p_render_contact_edit(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("NUOVO CONTATTO", "SALVA", "ANNULLA", tick);

    /* NOME box */
    fill_rect(frame_buf, 28, 140, PW - 56, 92, p_cedit_field == 0 ? th->hi_r : th->title_r,
              p_cedit_field == 0 ? th->hi_g : th->title_g, p_cedit_field == 0 ? th->hi_b : th->title_b, 230);
    draw_border(frame_buf, 28, 140, PW - 56, 92, p_cedit_field == 0 ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, 46, 152, "NOME:", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 46, 186, p_cedit_nlen ? p_cedit_name : "TOCCA PER SCRIVERE NOME", 3,
              th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);

    /* NUMERO box */
    fill_rect(frame_buf, 28, 248, PW - 56, 92, p_cedit_field == 1 ? th->hi_r : th->title_r,
              p_cedit_field == 1 ? th->hi_g : th->title_g, p_cedit_field == 1 ? th->hi_b : th->title_b, 230);
    draw_border(frame_buf, 28, 248, PW - 56, 92, p_cedit_field == 1 ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, 46, 260, "NUMERO:", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 46, 294, p_cedit_dlen ? p_cedit_num : "TOCCA PER DIGITARE NUMERO", 3,
              th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);

    /* Keyboard (alphanumeric for NOME, numeric for NUMERO) */
    if (p_cedit_field == 0) {
        static const char *const ekbd[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM <" };
        for (int r = 0; r < 4; r++) {
            int rlen = p_strlen(ekbd[r]);
            int x0 = (PW - rlen * 68) / 2;
            int ky = 390 + r * 140;
            for (int c = 0; c < rlen; c++) {
                char s[2] = { ekbd[r][c], 0 };
                fill_rect(frame_buf, x0 + c * 68, ky, 62, 120, th->title_r, th->title_g, th->title_b, 225);
                draw_border(frame_buf, x0 + c * 68, ky, 62, 120, 2, th->acc_r, th->acc_g, th->acc_b, 210);
                draw_text(frame_buf, x0 + c * 68 + 18, ky + 44, s, 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
            }
        }
    } else {
        static const char *const nkeys[12] = {"1","2","3","4","5","6","7","8","9","+","0","<"};
        for (int i = 0; i < 12; i++) {
            int col = i % 3, row = i / 3;
            int kx = 36 + col * 220, ky = 380 + row * 170;
            fill_rect(frame_buf, kx, ky, 200, 150, th->title_r, th->title_g, th->title_b, 225);
            draw_border(frame_buf, kx, ky, 200, 150, 2, th->acc_r, th->acc_g, th->acc_b, 210);
            draw_text(frame_buf, kx + 82, ky + 52, nkeys[i], 6, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        }
    }
}

/* Calls screen with 4 Tabs: TASTIERA | RICEVUTE | PERSE | INVIATE */
static void p_render_dialer(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *rsk = (p_call_tab == 0 && p_dial_len > 0) ? "CANC" : "INDIETRO";
    p_draw_chrome("CHIAMATE", "CHIAMA", rsk, tick);

    static const char *const ctabs[4] = { "TAST.", "RICEV.", "PERSE", "INVIAT." };
    for (int t = 0; t < 4; t++) {
        int tx = 12 + t * 176;
        int act = (t == p_call_tab);
        fill_rect(frame_buf, tx, 132, 168, 62,
                  act ? th->hi_r : th->title_r, act ? th->hi_g : th->title_g, act ? th->hi_b : th->title_b, 240);
        draw_border(frame_buf, tx, 132, 168, 62, act ? 3 : 1,
                    (t == 2 && md_missed_cnt > 0) ? 255 : th->acc_r,
                    (t == 2 && md_missed_cnt > 0) ? 90 : th->acc_g,
                    (t == 2 && md_missed_cnt > 0) ? 90 : th->acc_b, 230);
        draw_text(frame_buf, tx + 20, 152, ctabs[t], 2,
                  act ? th->hi_fg_r : th->txt_r, act ? th->hi_fg_g : th->txt_g, act ? th->hi_fg_b : th->txt_b, 255);
        if (t == 2 && md_missed_cnt > 0) {
            fill_rect(frame_buf, tx + 132, 140, 28, 28, 215, 45, 45, 255);
            char mb[4]; mb[0] = (char)('0' + (md_missed_cnt > 9 ? 9 : md_missed_cnt)); mb[1] = 0;
            draw_text(frame_buf, tx + 140, 146, mb, 2, 255, 255, 255, 255);
        }
    }

    if (p_call_tab == 0) {
        /* Number box */
        fill_rect(frame_buf, 36, 210, PW - 72, 92, th->title_r, th->title_g, th->title_b, 230);
        draw_border(frame_buf, 36, 210, PW - 72, 92, 2, th->acc_r, th->acc_g, th->acc_b, 230);
        draw_text(frame_buf, 56, 240, p_dial_len ? p_dial_buf : "DIGITA NUMERO...", 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);

        static const char *keys[12] = {"1","2","3","4","5","6","7","8","9","*","0","#"};
        for (int i = 0; i < 12; i++) {
            int col = i % 3, row = i / 3;
            int kx = 36 + col * 220;
            int ky = 324 + row * 178;
            fill_rect(frame_buf, kx, ky, 200, 158, th->title_r, th->title_g, th->title_b, 215);
            draw_border(frame_buf, kx, ky, 200, 158, 2, th->acc_r, th->acc_g, th->acc_b, 200);
            draw_text(frame_buf, kx + 82, ky + 56, keys[i], 6, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        }
    } else {
        p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : ((p_call_tab == 2) ? p_calls_missed : p_calls_tx);
        int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : ((p_call_tab == 2) ? p_calls_missed_cnt : p_calls_tx_cnt);
        if (cnt == 0) {
            fill_rect(frame_buf, 36, 260, PW - 72, 160, th->title_r, th->title_g, th->title_b, 185);
            draw_text(frame_buf, 96, 326, p_call_tab == 2 ? "NESSUNA CHIAMATA PERSA" : "NESSUNA CHIAMATA", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        } else {
            int start = p_call_sel >= 8 ? p_call_sel - 7 : 0;
            for (int vi = 0; vi < 8 && start + vi < cnt; vi++) {
                int i = start + vi;
                int y = 216 + vi * 114;
                int sel = (i == p_call_sel);
                int known = p_contact_find_by_num(arr[i].num)[0] != 0;
                fill_rect(frame_buf, 28, y, PW - 56, 100,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
                draw_border(frame_buf, 28, y, PW - 56, 100, sel ? 3 : 1,
                            p_call_tab == 2 ? 240 : th->acc_r, p_call_tab == 2 ? 90 : th->acc_g, p_call_tab == 2 ? 90 : th->acc_b, 210);
                draw_text(frame_buf, 50, y + 18, arr[i].name, 3,
                          sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
                draw_text(frame_buf, 50, y + 60, arr[i].num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
                if (!known && spam_dialable(arr[i].num)) {
                    int is_spam = spam_find(arr[i].num) >= 0;
                    fill_rect(frame_buf, PW - 352, y + 22, 108, 54, is_spam ? 90 : 175, is_spam ? 90 : 48, is_spam ? 100 : 52, 235);
                    draw_text(frame_buf, PW - 340, y + 40, is_spam ? "NO SPAM" : "SPAM", 2, 255, 255, 255, 255);
                }
                if (!known && arr[i].num[0] >= '0' && arr[i].num[0] <= '9') {
                    fill_rect(frame_buf, PW - 236, y + 22, 104, 54, 42, 155, 88, 235);
                    draw_text(frame_buf, PW - 224, y + 40, "+SALVA", 2, 255, 255, 255, 255);
                }
                draw_text(frame_buf, PW - 118, y + 38, arr[i].time, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 225);
            }
        }
    }
}

static void p_render_incoming(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("CHIAMATA IN ARRIVO", "RISPONDI", "RIFIUTA", tick);
    int pulse = (tick & 16) ? 1 : 0;
    fill_rect(frame_buf, 44, 240, PW - 88, 430, th->title_r, th->title_g, th->title_b, 240);
    draw_border(frame_buf, 44, 240, PW - 88, 430, 4,
                pulse ? 90 : th->acc_r, pulse ? 255 : th->acc_g, pulse ? 140 : th->acc_b, 255);
    draw_text(frame_buf, 86, 290, "STA CHIAMANDO...", 3, 120, 255, 165, 255);
    draw_text(frame_buf, 86, 376, p_call_name[0] ? p_call_name : "SCONOSCIUTO", 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 86, 466, p_call_num[0] ? p_call_num : "NUMERO NASCOSTO", 3, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 86, 560, md_sim_operator_label(md_first_ready_sim()), 2, th->txt_r, th->txt_g, th->txt_b, 230);
    spam_draw_lookup(86, 612);

    /* Big touch Answer / Reject buttons */
    fill_rect(frame_buf, 52, 740, 290, 140, 32, 168, 76, 245);
    draw_border(frame_buf, 52, 740, 290, 140, 3, 175, 255, 195, 255);
    draw_text(frame_buf, 118, 796, "RISPONDI", 3, 255, 255, 255, 255);

    fill_rect(frame_buf, PW - 342, 740, 290, 140, 195, 42, 48, 245);
    draw_border(frame_buf, PW - 342, 740, 290, 140, 3, 255, 175, 175, 255);
    draw_text(frame_buf, PW - 264, 796, "RIFIUTA", 3, 255, 255, 255, 255);

    if (spam_dialable(p_call_num) && !p_contact_find_by_num(p_call_num)[0]) {
        fill_rect(frame_buf, 52, 910, PW - 104, 90, 110, 30, 40, 245);
        draw_border(frame_buf, 52, 910, PW - 104, 90, 2, 255, 140, 140, 255);
        draw_text(frame_buf, 150, 942, "SPAM: RIFIUTA E BLOCCA", 3, 255, 255, 255, 255);
    }
}

static void p_render_calling(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("CHIAMATA IN CORSO", audio_spk_on ? "AURICOL." : "VIVAVOCE", "TERMINA", tick);
    fill_rect(frame_buf, 50, 220, PW - 100, 440, th->title_r, th->title_g, th->title_b, 235);
    draw_border(frame_buf, 50, 220, PW - 100, 440, 3, th->acc_r, th->acc_g, th->acc_b, 255);
    if (opt_airplane) {
        draw_text(frame_buf, 84, 260, "BLOCCATA: AEREO ON", 3, 255, 120, 120, 255);
    } else {
        unsigned elap = md_call_start_ms ? (now_ms() - md_call_start_ms) / 1000u : 0u;
        char tbuf[16];
        tbuf[0] = '0' + (char)((elap / 600u) % 10u);
        tbuf[1] = '0' + (char)((elap / 60u) % 10u);
        tbuf[2] = ':';
        tbuf[3] = '0' + (char)(((elap % 60u) / 10u) % 10u);
        tbuf[4] = '0' + (char)(elap % 10u);
        tbuf[5] = 0;
        if (!md_in_call && md_call_end_msg[0]) {
            draw_text(frame_buf, 84, 260, md_call_end_msg, 3, 255, 120, 120, 255);
        } else if (md_call_stat == 2) {
            draw_text(frame_buf, 84, 260, "CHIAMATA...", 3, 255, 235, 130, 255);
        } else if (md_call_stat == 3) {
            draw_text(frame_buf, 84, 260, "SQUILLA...", 3, 255, 235, 130, 255);
        } else {
            draw_text(frame_buf, 84, 260, "IN CHIAMATA", 3, 120, 255, 160, 255);
            draw_text(frame_buf, PW - 190, 260, tbuf, 3, 255, 235, 130, 255);
        }
    }
    draw_text(frame_buf, 84, 340, p_call_name[0] ? p_call_name : "NUMERO", 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 84, 420, p_call_num, 3, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 84, 510, "AUDIO:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 180, 510, audio_spk_on ? "VIVAVOCE ON" : "AURICOLARE", 2, 160, 255, 190, 240);
    {
        int call_sim = (md_active_sim_count() == 1) ? md_first_ready_sim() : md_active_sim;
        const char *op = md_sim_operator_label(call_sim);
        fill_rect(frame_buf, 84, 560, 300, 44, 28, 115, 72, 235);
        draw_border(frame_buf, 84, 560, 300, 44, 2, 140, 255, 180, 240);
        draw_text(frame_buf, 102, 574, op, 2, 255, 255, 255, 255);
    }
    /* In-call switch buttons: keep call alive while browsing Rubrica or XMB */
    if (!sec_locked) {
    fill_rect(frame_buf, 50, 710, 290, 96, th->hi_r, th->hi_g, th->hi_b, 225);
    draw_border(frame_buf, 50, 710, 290, 96, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, 122, 746, "RUBRICA", 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);

    fill_rect(frame_buf, PW - 340, 710, 290, 96, th->hi_r, th->hi_g, th->hi_b, 225);
    draw_border(frame_buf, PW - 340, 710, 290, 96, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, PW - 270, 746, "VAI A XMB", 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
    }

    /* Big red hangup button */
    fill_rect(frame_buf, 140, 860, PW - 280, 100, 195, 42, 48, 245);
    draw_border(frame_buf, 140, 860, PW - 280, 100, 3, 255, 175, 175, 255);
    draw_text(frame_buf, 222, 896, "TERMINA CHIAMATA", 3, 255, 255, 255, 255);
}

/* Full Messages screen: RICEVUTI | INVIATI | NUOVO (with Contacts Picker + QWERTY) */
#define P_MSG_SY 206          /* search bar */
#define P_MSG_LY 272          /* first list row */
#define P_MSG_RH 118          /* list row pitch */
#define P_MSG_KY 630          /* search keyboard */
static const char *const p_msg_skbd[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM<" };

/* Phone-mode delete confirmation, drawn over the current screen. */
static void p_confirm_draw(void) {
    if (!p_confirm) return;
    fill_rect(frame_buf, 0, 0, PW, PH, 0, 0, 0, 150);
    int x = 40, y = PH / 2 - 170, w = PW - 80, h = 300;
    fill_rect(frame_buf, x, y, w, h, 20, 30, 52, 250);
    draw_border(frame_buf, x, y, w, h, 3, 255, 140, 140, 255);
    const char *t = p_confirm == 1 ? "ELIMINARE QUESTO SMS?" : "ELIMINARE IL CONTATTO?";
    const char *who = "";
    if (p_confirm == 1) {
        p_sms_t *arr = p_msg_read_sent ? p_sms_tx : p_sms_rx;
        int cnt = p_msg_read_sent ? p_sms_tx_cnt : p_sms_rx_cnt;
        if (p_msg_sel < cnt) who = arr[p_msg_sel].peer;
    } else if (p_confirm_arg >= 0 && p_confirm_arg < p_contacts_cnt) who = p_contacts[p_confirm_arg].name;
    draw_text(frame_buf, x + 28, y + 34, t, 3, 255, 255, 255, 255);
    char nm[40];
    p_copy_fit(nm, who, (w - 56) / 18, sizeof(nm));
    draw_text(frame_buf, x + 28, y + 96, nm, 3, 255, 220, 140, 255);
    static const char *const lab[2] = { "SI, ELIMINA", "ANNULLA" };
    for (int i = 0; i < 2; i++) {
        int bx = x + 24 + i * (w / 2), bw = w / 2 - 48;
        fill_rect(frame_buf, bx, y + 180, bw, 80, i == 0 ? 185 : 60, i == 0 ? 50 : 80, i == 0 ? 55 : 120, 245);
        draw_border(frame_buf, bx, y + 180, bw, 80, i == p_confirm_sel ? 4 : 1, 255, 255, 255, 240);
        draw_text(frame_buf, bx + (bw - p_strlen(lab[i]) * 12) / 2, y + 212, lab[i], 2, 255, 255, 255, 255);
    }
}
static void p_confirm_open(int kind, int arg) { p_confirm = kind; p_confirm_arg = arg; p_confirm_sel = 1; }
static void p_confirm_do(int yes) {
    int kind = p_confirm;
    p_confirm = 0;
    if (!yes) { audio_play_xmb_back(); return; }
    if (kind == 1) {
        p_sms_delete(p_msg_read_sent, p_msg_sel);
        int cnt = p_msg_read_sent ? p_sms_tx_cnt : p_sms_rx_cnt;
        if (p_msg_sel >= cnt) p_msg_sel = cnt > 0 ? cnt - 1 : 0;
        p_screen = PS_MESSAGES;
        launch_msg = "SMS ELIMINATO";
    } else if (kind == 2) {
        p_contact_delete(p_confirm_arg);
        p_pb_rebuild_filter();
        if (p_pb_sel >= p_pb_map_cnt) p_pb_sel = p_pb_map_cnt > 0 ? p_pb_map_cnt - 1 : 0;
        launch_msg = "CONTATTO ELIMINATO";
    }
    audio_play_xmb_confirm();
}
static int p_confirm_key(int pin) {
    if (!p_confirm) return 0;
    if (pin == 83 || pin == 81 || pin == 117 || pin == 118) { p_confirm_sel = !p_confirm_sel; audio_play_xmb_click(); }
    else if (pin == 167) p_confirm_do(p_confirm_sel == 0);
    else if (pin == 92 || pin == 6) p_confirm_do(0);
    return 1;
}
static int p_confirm_touch(int tx, int ty) {
    if (!p_confirm) return 0;
    int y = PH / 2 - 170;
    if (ty >= y + 170 && ty < y + 270) p_confirm_do(tx < PW / 2);
    else if (ty < y || ty > y + 300) p_confirm_do(0);
    return 1;
}

static void p_render_messages(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *lsk = (p_msg_tab == 2) ? "INVIA" : "LEGGI";
    const char *rsk = (p_msg_tab == 2 && p_compose_len > 0) ? "CANC" : "INDIETRO";
    p_draw_chrome("MESSAGGI SMS", lsk, rsk, tick);

    static const char *const mtabs[3] = { "RICEVUTI", "INVIATI", "NUOVO" };
    for (int t = 0; t < 3; t++) {
        int tx = 18 + t * 232;
        int act = (t == p_msg_tab);
        fill_rect(frame_buf, tx, 132, 220, 62,
                  act ? th->hi_r : th->title_r, act ? th->hi_g : th->title_g, act ? th->hi_b : th->title_b, 240);
        draw_border(frame_buf, tx, 132, 220, 62, act ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, tx + 38, 152, mtabs[t], 2,
                  act ? th->hi_fg_r : th->txt_r, act ? th->hi_fg_g : th->txt_g, act ? th->hi_fg_b : th->txt_b, 255);
    }

    if (p_msg_tab == 0 || p_msg_tab == 1) {
        p_sms_t *arr = (p_msg_tab == 0) ? p_sms_rx : p_sms_tx;
        int cnt = (p_msg_tab == 0) ? p_sms_rx_cnt : p_sms_tx_cnt;
        static short map[P_SMS_MAX];
        int n = p_msg_build(p_msg_tab == 1, map);
        /* search bar: tap to type, PULISCI clears */
        fill_rect(frame_buf, 28, P_MSG_SY, PW - 168, 56, th->title_r, th->title_g, th->title_b, 230);
        draw_border(frame_buf, 28, P_MSG_SY, PW - 168, 56, p_msg_search_kbd ? 3 : 2, th->acc_r, th->acc_g, th->acc_b, 235);
        draw_text(frame_buf, 44, P_MSG_SY + 18, p_msg_qlen ? p_msg_q : "CERCA NOME, NUMERO O TESTO...", 2,
                  th->t_fg_r, th->t_fg_g, th->t_fg_b, p_msg_qlen ? 255 : 170);
        fill_rect(frame_buf, PW - 130, P_MSG_SY, 102, 56, p_msg_qlen ? 185 : th->hi_r, p_msg_qlen ? 55 : th->hi_g, p_msg_qlen ? 55 : th->hi_b, 230);
        draw_text(frame_buf, PW - 114, P_MSG_SY + 18, p_msg_qlen ? "PULISCI" : "CERCA", 2, 255, 255, 255, 255);
        int rows = p_msg_search_kbd ? 3 : 7;
        if (n == 0) {
            fill_rect(frame_buf, 36, P_MSG_LY + 20, PW - 72, 140, th->title_r, th->title_g, th->title_b, 185);
            draw_text(frame_buf, 72, P_MSG_LY + 76, cnt ? "NESSUN RISULTATO" : "NESSUN MESSAGGIO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        } else {
            int pos = p_msg_pos(map, n, p_msg_sel);
            if (pos < 0) { pos = 0; p_msg_sel = map[0]; }
            int start = pos >= rows ? pos - rows + 1 : 0;
            for (int vi = 0; vi < rows && start + vi < n; vi++) {
                int i = map[start + vi];
                int y = P_MSG_LY + vi * P_MSG_RH;
                int sel = (i == p_msg_sel);
                fill_rect(frame_buf, 28, y, PW - 56, P_MSG_RH - 12,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 180);
                draw_border(frame_buf, 28, y, PW - 56, P_MSG_RH - 12, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
                /* time right-aligned inside the box; badge and name fit the space left */
                int tw = p_strlen(arr[i].time) * 12, tx = PW - 44 - tw;
                draw_text(frame_buf, tx, y + 20, arr[i].time, 2, th->acc_r, th->acc_g, th->acc_b, 235);
                int name_end = tx - 12;
                if (p_msg_tab == 0 && p_sms_rx_new[i]) {
                    fill_rect(frame_buf, tx - 112, y + 12, 100, 32, 40, 110, 205, 245);
                    draw_text(frame_buf, tx - 100, y + 20, "NUOVO", 2, 255, 255, 255, 255);
                    name_end = tx - 124;
                }
                char nm[40];
                p_copy_fit(nm, arr[i].peer, (name_end - 48) / 18, sizeof(nm));
                draw_text(frame_buf, 48, y + 12, nm, 3,
                          sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
                char prev[64];
                int room = sel ? (PW - 48 - 160) / 12 : (PW - 48 - 44) / 12;
                p_copy_fit(prev, arr[i].text, room, sizeof(prev));
                draw_text(frame_buf, 48, y + 58, prev, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
                if (sel) {                       /* delete button on the selected row */
                    fill_rect(frame_buf, PW - 142, y + 50, 98, 40, 175, 48, 52, 235);
                    draw_border(frame_buf, PW - 142, y + 50, 98, 40, 1, 255, 180, 180, 220);
                    draw_text(frame_buf, PW - 122, y + 62, "ELIM", 2, 255, 255, 255, 255);
                }
            }
        }
        if (p_msg_search_kbd) {
            for (int r = 0; r < 4; r++) {
                const char *row = p_msg_skbd[r];
                int rlen = p_strlen(row), x0 = (PW - rlen * 68) / 2, ky = P_MSG_KY + r * 116;
                for (int c = 0; c < rlen; c++) {
                    fill_rect(frame_buf, x0 + c * 68, ky, 62, 104, th->title_r, th->title_g, th->title_b, 225);
                    draw_border(frame_buf, x0 + c * 68, ky, 62, 104, 1, th->acc_r, th->acc_g, th->acc_b, 215);
                    char s[2] = { row[c] == '_' ? ' ' : row[c], 0 };
                    if (row[c] == '_') draw_text(frame_buf, x0 + c * 68 + 8, ky + 42, "SP", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
                    else draw_text(frame_buf, x0 + c * 68 + 20, ky + 34, s, 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
                }
            }
        }
        if (p_msg_tab == 1 && !p_str_eq(md_sms_status, "PRONTO"))
            draw_text(frame_buf, 40, 1100, md_sms_status, 3, th->acc_r, th->acc_g, th->acc_b, 255);
    } else {
        /* Compose SMS: Recipient box (tap to open Rubrica!) */
        fill_rect(frame_buf, 28, 212, PW - 56, 92, th->title_r, th->title_g, th->title_b, 225);
        draw_border(frame_buf, 28, 212, PW - 56, 92, 2, th->acc_r, th->acc_g, th->acc_b, 230);
        draw_text(frame_buf, 46, 226, "A:", 2, th->acc_r, th->acc_g, th->acc_b, 255);
        draw_text(frame_buf, 86, 224, p_compose_name[0] ? p_compose_name : "SCEGLI CONTATTO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, 86, 266, p_compose_num, 2, th->txt_r, th->txt_g, th->txt_b, 225);
        fill_rect(frame_buf, PW - 210, 226, 168, 62, 42, 155, 88, 235);
        draw_text(frame_buf, PW - 190, 248, "RUBRICA", 2, 255, 255, 255, 255);

        /* Message text box */
        fill_rect(frame_buf, 28, 320, PW - 56, 170, th->title_r, th->title_g, th->title_b, 230);
        draw_border(frame_buf, 28, 320, PW - 56, 170, 2, th->acc_r, th->acc_g, th->acc_b, 225);
        if (p_compose_len == 0) {
            draw_text(frame_buf, 46, 360, "SCRIVI MESSAGGIO...", 3, th->txt_r, th->txt_g, th->txt_b, 175);
        } else {
            char line1[28], line2[28];
            int l1 = p_compose_len > 26 ? 26 : p_compose_len;
            for (int i = 0; i < l1; i++) line1[i] = p_compose_txt[i];
            line1[l1] = 0;
            draw_text(frame_buf, 46, 344, line1, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
            if (p_compose_len > 26) {
                p_strcpy(line2, p_compose_txt + 26, 27);
                draw_text(frame_buf, 46, 404, line2, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
            }
        }

        /* 4 Quick-reply buttons */
        for (int q = 0; q < 4; q++) {
            int qx = 24 + q * 170;
            fill_rect(frame_buf, qx, 512, 160, 56, th->hi_r, th->hi_g, th->hi_b, 185);
            draw_border(frame_buf, qx, 512, 160, 56, 1, th->acc_r, th->acc_g, th->acc_b, 210);
            draw_text(frame_buf, qx + 18, 532, p_quick_sms[q], 2, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);
        }

        /* Compact QWERTY touch + gamepad keyboard */
        int idx = 0;
        for (int r = 0; r < 3; r++) {
            const char *row = p_kbd_rows[r];
            int rlen = p_strlen(row);
            int kw = 64, kh = 96;
            int x0 = (PW - rlen * (kw + 6)) / 2;
            int y0 = 602 + r * 116;
            for (int c = 0; c < rlen; c++, idx++) {
                int kx = x0 + c * (kw + 6);
                int sel = (idx == p_kbd_sel);
                fill_rect(frame_buf, kx, y0, kw, kh,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 245 : 210);
                draw_border(frame_buf, kx, y0, kw, kh, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
                char ks[4] = { row[c] == ' ' ? '_' : row[c], 0, 0, 0 };
                draw_text(frame_buf, kx + 20, y0 + 30, ks, 4,
                          sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
            }
        }
        /* Space + Backspace hint bar */
        fill_rect(frame_buf, 120, 962, 280, 74, th->title_r, th->title_g, th->title_b, 220);
        draw_border(frame_buf, 120, 962, 280, 74, 2, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 200, 988, "SPAZIO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);

        fill_rect(frame_buf, 420, 962, 180, 74, 185, 52, 52, 225);
        draw_border(frame_buf, 420, 962, 180, 74, 2, 255, 170, 170, 210);
        draw_text(frame_buf, 456, 988, "CANC", 3, 255, 255, 255, 255);
    }
}

static void p_render_msg_read(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_sms_t *arr = p_msg_read_sent ? p_sms_tx : p_sms_rx;
    int cnt = p_msg_read_sent ? p_sms_tx_cnt : p_sms_rx_cnt;
    p_draw_chrome(p_msg_read_sent ? "SMS INVIATO" : "SMS RICEVUTO", "RISPONDI", "INDIETRO", tick);
    if (p_msg_sel < cnt) {
        if (!p_msg_read_sent) p_sms_mark_read(p_msg_sel);
        p_sms_t *m = &arr[p_msg_sel];
        fill_rect(frame_buf, 32, 160, PW - 64, 560, th->title_r, th->title_g, th->title_b, 225);
        draw_border(frame_buf, 32, 160, PW - 64, 560, 2, th->acc_r, th->acc_g, th->acc_b, 235);
        draw_text(frame_buf, 56, 192, m->peer, 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, 56, 248, m->num, 2, th->acc_r, th->acc_g, th->acc_b, 245);
        draw_text(frame_buf, PW - 56 - p_strlen(m->time) * 12, 248, m->time, 2, th->txt_r, th->txt_g, th->txt_b, 230);
        fill_rect(frame_buf, 56, 290, PW - 112, 2, th->acc_r, th->acc_g, th->acc_b, 160);
        /* Wrap text into 3 lines of 24 chars */
        int len = p_strlen(m->text);
        for (int ln = 0; ln < 7 && ln * 24 < len; ln++) {
            char line[26];
            int k = 0;
            while (k < 24 && m->text[ln * 24 + k]) { line[k] = m->text[ln * 24 + k]; k++; }
            line[k] = 0;
            draw_text(frame_buf, 56, 326 + ln * 56, line, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        }
        /* delete (also TRIANGLE) */
        fill_rect(frame_buf, PW / 2 - 150, 748, 300, 76, 175, 48, 52, 235);
        draw_border(frame_buf, PW / 2 - 150, 748, 300, 76, 2, 255, 180, 180, 220);
        draw_text(frame_buf, PW / 2 - 84, 774, "ELIMINA SMS", 2, 255, 255, 255, 255);
        draw_text(frame_buf, 56, 850, "TRIANGOLO: ELIMINA   SU/GIU: ALTRI SMS", 2, th->txt_r, th->txt_g, th->txt_b, 200);
    }
}

static int hw_torch_mode = 0; /* 0=OFF, 1=TORCIA, 2=FLASH */
static void hw_torch_set(int mode) {
    int fd = (int)sc3(5, (long)"/sys/class/misc/mt6592_flash/torch", 1 /* O_WRONLY */, 0);
    if (fd >= 0) {
        char c[2] = { (char)('0' + mode), '\n' };
        if (sc3(4, fd, (long)c, 2) == 2) hw_torch_mode = mode;
        sc1(6, fd);
    }
}
static void hw_torch_cycle(void) { hw_torch_set((hw_torch_mode + 1) % 3); }
static const char *hw_torch_str(void) {
    if (hw_torch_mode == 1) return "TORCIA ON";
    if (hw_torch_mode == 2) return "FLASH MAX";
    return "OFF";
}

#include "gps_nmea.h"

static int hw_gps_fd = -1;
static int hw_gps_pid = -1;
static struct gps_nmea hw_gps_nmea;
static int hw_gps_open_error;
static unsigned hw_gps_started;

static void hw_gps_poll(void) {
    if (hw_gps_pid > 0 && hw_gps_fd < 0) {
        /* gps_start.sh creates this FIFO before loading CONNSYS. Module start
         * can take longer than one UI frame, so retry instead of failing after
         * a fixed 100 ms sleep. Opening the read side also lets gps_hal_runner
         * attach its nonblocking writer without waiting for a future frame. */
        hw_gps_fd = (int)sc3(5, (long)"/tmp/psp-gps-nmea", 0x800 /* O_NONBLOCK */, 0);
        if (hw_gps_fd >= 0) hw_gps_open_error = 0;
    }
    if (hw_gps_fd >= 0) {
        char data[256];
        long got = sc3(3, hw_gps_fd, (long)data, sizeof(data));
        if (got > 0) {
            if (p_screen == PS_MAPS) {
                int out = (int)sc3(5, (long)"/tmp/psp-map-nmea", 04002 /* O_RDWR|O_NONBLOCK */, 0);
                if (out >= 0) { sc3(4, out, (long)data, got); sc1(6, out); }
            }
            unsigned now = now_ms();
            for (long i = 0; i < got; ++i) gps_nmea_feed(&hw_gps_nmea, data[i], now);
        }
    }
    if (hw_gps_pid > 0) {
        int status = 0;
        long done = sc4(114, hw_gps_pid, (long)&status, 1 /* WNOHANG */, 0);
        if (done == hw_gps_pid) {
            hw_gps_pid = -1;
            if (hw_gps_fd >= 0) {
                sc1(6, hw_gps_fd);
                hw_gps_fd = -1;
            }
            hw_gps_open_error = 1;
        }
    }
}

/* Like Android, the receiver runs only while something uses it: the user's
 * switch, Maps, the anti-theft alert. Each user claims and releases only its
 * own bit; the receiver stops when the last one lets go (battery). */
#define GPS_USER_MANUAL   1u
#define GPS_USER_MAPS     2u
#define GPS_USER_SECURITY 4u
static unsigned hw_gps_users;

static int hw_gps_on(void) { return hw_gps_pid > 0 || hw_gps_fd >= 0; }

static void hw_gps_power(int on) {
    if (!on) {
        if (!hw_gps_on()) return;
        if (hw_gps_pid > 0) {
            sc2(37, hw_gps_pid, 15 /* SIGTERM */);
            int status = 0;
            sc4(114, hw_gps_pid, (long)&status, 0, 0);
            hw_gps_pid = -1;
        }
        if (hw_gps_fd >= 0) {
            sc1(6, hw_gps_fd);
            hw_gps_fd = -1;
        }
        hw_gps_open_error = 0;
        return;
    }
    if (hw_gps_on()) return;
    hw_gps_nmea = (struct gps_nmea){0};
    hw_gps_open_error = 0;
    hw_gps_started = now_ms();
    hw_gps_pid = (int)sc1(2, 0);
    if (hw_gps_pid == 0) {
        const char *argv[3] = { "/bin/sh", "/system/bin/gps_start.sh", 0 };
        const char *envp[2] = { "PATH=/system/bin:/system/xbin:/bin:/sbin", 0 };
        sc3(11, (long)"/bin/sh", (long)argv, (long)envp);
        sc1(1, 1);
    }
    if (hw_gps_pid < 0) {
        hw_gps_open_error = 1;
        return;
    }
}

static void hw_gps_use(unsigned user, int want) {
    unsigned before = hw_gps_users;
    if (want) hw_gps_users |= user;
    else hw_gps_users &= ~user;
    if (want && !hw_gps_on()) hw_gps_power(1);
    else if (!hw_gps_users && before) hw_gps_power(0);
}

/* The user's GPS switch (quick settings, settings): on = the user wants it;
 * off stops the receiver for everyone, as one would expect from the switch. */
static void hw_gps_toggle(void) {
    if (hw_gps_on()) {
        hw_gps_users = 0;
        hw_gps_power(0);
    } else {
        hw_gps_use(GPS_USER_MANUAL, 1);
    }
}
static const char *hw_gps_str(void) {
    if (hw_gps_fd < 0) {
        if (hw_gps_pid > 0 && now_ms() - hw_gps_started < 30000u) return "AVVIO GPS...";
        return hw_gps_open_error || hw_gps_pid > 0 ? "GPS NON DISPONIBILE" : "OFF";
    }
    unsigned now = now_ms();
    if (hw_gps_nmea.has_fix && now - hw_gps_nmea.last_fix_ms < 5000u) return "POSIZIONE AGGANCIATA";
    if (hw_gps_nmea.seen_sentence && now - hw_gps_nmea.last_sentence_ms < 5000u) return "RICERCA SATELLITI";
    return now - hw_gps_started >= 30000u ? "ATTIVO, NESSUN DATO VALIDO" : "IN ATTESA DI DATI";
}

/* Status-bar GPS indicator, shown only while the receiver is switched on:
 * green = valid fix, blinking amber = NMEA arriving but no fix yet,
 * grey = receiver starting or not delivering data. */
static void draw_gps_status_icon(uint16_t *dst, int x, int y, int tick) {
    if (hw_gps_pid <= 0 && hw_gps_fd < 0) return;
    unsigned now = now_ms();
    int fix = hw_gps_nmea.has_fix && now - hw_gps_nmea.last_fix_ms < 5000u;
    int searching = !fix && hw_gps_nmea.seen_sentence && now - hw_gps_nmea.last_sentence_ms < 5000u;
    uint8_t r = 95, g = 100, b = 110;
    if (fix) { r = 30; g = 165; b = 75; }
    else if (searching) {
        int on = ((tick >> 4) & 1) != 0;
        r = on ? 230 : 120; g = on ? 160 : 95; b = on ? 20 : 30;
    }
    fill_rect(dst, x, y, 48, 26, r, g, b, 225);
    draw_border(dst, x, y, 48, 26, 1, 225, 245, 230, 235);
    draw_text(dst, x + 6, y + 6, "GPS", 2, 255, 255, 255, 255);
}

#include "device_security.h"

static void hw_launch_camera(void) {
    for (int i = 0; gpio_base && gpio_read_raw(167) != idle_gpio[167] && i < 50; ++i)
        sleep_ms(10);
    /* Camera is an unloadable module so it can be replaced over USB while
     * developing. Load it on demand the first time the camera app is opened. */
    if (sc3(33, (long)"/dev/mt6592_cam", 0, 0) != 0) {
        long load_pid = sc1(2, 0);
        if (load_pid == 0) {
            const char *load_argv[3] = { "/bin/insmod", "/system/lib/modules/mt6592_cam.ko", 0 };
            const char *load_envp[2] = { "PATH=/bin:/sbin:/system/bin", 0 };
            sc3(11, (long)"/bin/insmod", (long)load_argv, (long)load_envp);
            sc1(1, 1);
        } else if (load_pid > 0) {
            int load_status = 0;
            sc4(114, load_pid, (long)&load_status, 0, 0);
        }
    }
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        const char *argv[2] = { "/bin/psp_camera", 0 };
        const char *envp[2] = { "PATH=/system/bin:/bin:/sbin", 0 };
        sc3(11, (long)"/bin/psp_camera", (long)argv, (long)envp);
        sc1(1, 1);
    } else if (pid > 0) {
        int st = 0;
        while (sc4(114, pid, (long)&st, 1, 0) != pid) {
            wdt_disarm_and_kick();
            if (media_call_poll(pid, &st)) break;
            sleep_ms(30);
        }
        restore_display_after_game();
        init_gpio_baseline();
    }
}

static const char *sim_pb_status(void);
static void sim_pb_copy_ui(void);
static int p_settings_rows_for_tab(int tab, const char **labels, const char **vals) {
    if (tab == 0) {
        labels[0] = "MODALITA PSP";     vals[0] = "APRI CONSOLE PSP XMB";
        labels[1] = "ROTAZIONE AUTO";   vals[1] = orient_mode_str();
        labels[2] = "ORA AUTO (NTP)";   vals[2] = ntp_status_str();
        labels[3] = "ORA (+1H)";        vals[3] = "MODIFICA";
        labels[4] = "MINUTI (+5M)";     vals[4] = "MODIFICA";
        labels[5] = "USB DISCO AUTO";   vals[5] = opt_usb_auto ? "AUTO (COME PSP)" : "MANUALE";
        labels[6] = "CONNETTI USB PC";  vals[6] = usb_active ? "CONNESSO (SCOLLEGA)" : "CONNETTI ORA";
        labels[7] = "RIAVVIA";          vals[7] = "ESEGUI";
        return 8;
    } else if (tab == 1) {
        labels[0] = "WI-FI";            vals[0] = wifi_enabled ? "ATTIVO" : "DISATTIVATO";
        labels[1] = "RETI WI-FI";       vals[1] = wifi_state == WST_CONNECTED ? wifi_cur_ssid : "CERCA E CONNETTI";
        labels[2] = "INDIRIZZO IP";     vals[2] = wifi_ip[0] ? wifi_ip : "NON CONNESSO";
        labels[3] = "SERVER SSH & FTP"; vals[3] = remote_summary();
        labels[4] = "RETE AVANZATA";    vals[4] = net_mode == 0 ? "DHCP (AUTO)" : "IP STATICO";
        labels[5] = "NOTIFICHE WHATSAPP"; vals[5] = opt_wa_widget ? "ICONA + WIDGET" : "SOLO ICONA";
        return 6;
    } else if (tab == 2) {
        labels[0] = "BLUETOOTH";        vals[0] = bt_enabled ? "ATTIVO" : "DISATTIVATO";
        labels[1] = "DISPOSITIVI BT";   vals[1] = bt_state_str();
        labels[2] = "VISIBILITA";       vals[2] = bt_discoverable ? "VISIBILE" : "NASCOSTO";
        labels[3] = "CERCA ORA";        vals[3] = bt_msg;
        labels[4] = "GPS SATELLITARE";  vals[4] = hw_gps_str();
        labels[5] = "MAPPE OFFLINE"; vals[5] = "NAVIT (OPENSTREETMAP)";
        labels[6] = "VOLUME CUFFIE BT"; vals[6] = bt_vol_str() + 18;
        return 7;
    } else if (tab == 3) {
        static const char *const vstr[8] = {"0 (MIN)","1","2","3","4","5","6 (ALTO)","7 (MAX)"};
        labels[0] = "PROFILO AUDIO";    vals[0] = p_profiles[p_profile];
        labels[1] = "VOLUME HW";        vals[1] = vstr[audio_vol & 7];
        labels[2] = "USCITA AUDIO";     vals[2] = audio_spk_on ? "SPEAKER" : "CUFFIE";
        labels[3] = "VIBRAZIONE HW";    vals[3] = opt_vibrate ? "ON" : "OFF";
        labels[4] = "TONI TASTI";       vals[4] = opt_tones ? "ON" : "OFF";
        labels[5] = "TEST AUDIO";       vals[5] = audio_dma_running ? "SUONA (IN CORSO)" : "SUONA";
        labels[6] = "SUONERIA";         vals[6] = ringtone_names[opt_ringtone % RINGTONE_COUNT];
        labels[7] = "AVVISO DEL PROFILO"; vals[7] = ringer_mode_str();
        return 8;
    } else if (tab == 4) {
        static const char *const bstr[5] = {"20%","40%","60%","80%","100%"};
        labels[0] = "TEMA UNIFICATO";   vals[0] = themes[cur_theme].name;
        labels[1] = "SFONDO TELEFONO";  vals[1] = p_wp_names[p_wallpaper];
        labels[2] = "LUMINOSITA LCD";   vals[2] = bstr[hw_bls_level % 5];
        labels[3] = "SPEGNIMENTO AUTOMATICO SCHERMO"; vals[3] = screensaver_labels[opt_screensaver];
        labels[4] = "SBLOCCO CON TASTI"; vals[4] = opt_key_unlock ? "SI (TASTI + TOUCH)" : "NO (SOLO TOUCH)";
        labels[5] = "FOTOCAMERA";       vals[5] = "APRI (OV8858)";
        labels[6] = "TORCIA LED";       vals[6] = hw_torch_str();
        labels[7] = "APRI TEMI";        vals[7] = "13 TEMI";
        return 8;
    } else if (tab == 5) {
        labels[0] = "GESTIONE DUAL SIM"; vals[0] = md_sim_mode_str();
        labels[1] = "RETE (2G / 3G)";    vals[1] = md_rat_str();
        labels[2] = "BANDE RADIO";       vals[2] = md_band_str();
        labels[3] = "DATI MOBILI SIM";  vals[3] = md_gprs_str();
        labels[4] = "MODALITA AEREO";    vals[4] = opt_airplane ? "ON" : "OFF";
        labels[5] = "RUBRICA";           vals[5] = "APRI";
        labels[6] = "SICUREZZA / ANTIFURTO"; vals[6] = sec_store.theft_enabled ? "ANTIFURTO ATTIVO" : (sec_store.lock_enabled ? "PIN ATTIVO" : "CONFIGURA PIN");
        labels[7] = "NUMERI SPAM";      vals[7] = spam_online ? "BLOCCO + CONTROLLO ONLINE" : "BLOCCO (ONLINE SPENTO)";
        return 8;
    } else if (tab == 6) {
        labels[0] = "RICARICA";         vals[0] = charge_summary();
        labels[1] = "MOSTRA % BATT";    vals[1] = p_bat_pct ? "ON" : "OFF";
        labels[2] = "USB DISCO PC";     vals[2] = usb_active ? "ATTIVO" : "OFF";
        labels[3] = "CALCOLO BATTERIA"; vals[3] = bg_status_text();
        labels[4] = "MEMORIA INTERNA";  vals[4] = internal_format_status();
        labels[5] = "FORMATTA FAT32";   vals[5] = "PREMI 2 VOLTE (CANCELLA TUTTO)";
        labels[6] = "FORMATTA MICROSD"; vals[6] = sd_format_status();
        labels[7] = "RUBRICA SU SIM";   vals[7] = sim_pb_status();
        return 8;
    } else {
        labels[0] = "MODALITA PSP";     vals[0] = "APRI CONSOLE PSP XMB";
        labels[1] = "CPU CLOCK XMB";    vals[1] = cpu_clk_str[opt_cpu_xmb % CPU_CLK_STEPS];
        labels[2] = "CPU CLOCK GAME";   vals[2] = cpu_clk_str[opt_cpu_game % CPU_CLK_STEPS];
        labels[3] = "GPU CLOCK MALI";   vals[3] = gpu_clk_str[opt_gpu_clk % GPU_CLK_STEPS];
        labels[4] = "MOSTRA FPS GIOCO"; vals[4] = fps_mode_str[opt_fps_mode % 3];
        labels[5] = "PSP VSH MENU";     vals[5] = "APRI (SEL+START IN GIOCO)";
        labels[6] = "STATO SISTEMA";    vals[6] = "APRI";
        labels[7] = "DIAGNOSTICA USB";  vals[7] = diag_usb_state();
        return 8;
    }
}

static void p_open_maps(void);

/* ---- Rubrica -> SIM: reads the SIM capacity first, says how many contacts
 * fit, then the modem writes them in the background (md_pb_* in modem_ctl.h). */
static char sim_pb_msg[40];

static int sim_pb_cat(char *d, int i, const char *s) { while (*s && i < 78) d[i++] = *s++; d[i] = 0; return i; }
static int sim_pb_cati(char *d, int i, int v) {
    char t[12]; int n = 0;
    if (v < 0) v = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n && i < 78) d[i++] = t[--n];
    d[i] = 0;
    return i;
}

static const char *sim_pb_status(void) {
    int i = 0;
    if (md_pb_state >= 1 && md_pb_state <= 5) return "LETTURA SIM...";
    if (md_pb_state == 7 || md_pb_state == 8) {
        i = sim_pb_cat(sim_pb_msg, 0, "COPIA ");
        i = sim_pb_cati(sim_pb_msg, i, md_pb_wr_pos);
        i = sim_pb_cat(sim_pb_msg, i, "/");
        sim_pb_cati(sim_pb_msg, i, md_pb_wr_cnt);
        return sim_pb_msg;
    }
    if (md_pb_state == 9) {
        i = sim_pb_cat(sim_pb_msg, 0, "COPIATI ");
        i = sim_pb_cati(sim_pb_msg, i, md_pb_wr_ok);
        if (md_pb_wr_fail) { i = sim_pb_cat(sim_pb_msg, i, " (ERRORI "); i = sim_pb_cati(sim_pb_msg, i, md_pb_wr_fail); sim_pb_cat(sim_pb_msg, i, ")"); }
        return sim_pb_msg;
    }
    if (md_pb_state == 10) return md_pb_err;
    return "COPIA TUTTI SULLA SIM";
}

static void sim_pb_screen(const char *t1, const char *t2) {
    int sp = is_portrait;
    is_portrait = 0;
    fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 255);
    int l1 = p_strlen(t1);
    draw_text(frame_buf, LW / 2 - l1 * 9, 310, t1, 3, 255, 255, 255, 255);
    if (t2) { int l2 = p_strlen(t2); draw_text(frame_buf, LW / 2 - l2 * 6, 370, t2, 2, 200, 220, 240, 230); }
    blit_fb(g_fbfd, g_fb);
    is_portrait = sp;
}

/* Operator answer to a USSD code: waits for it, shows it, X or O closes. */
static void ussd_popup(void) {
    static const int pins[4] = { 167, 92, 6, GS_PIN_HOME };
    int prev[4];
    for (int i = 0; i < 4; i++) prev[i] = gs_pressed(pins[i]);
    unsigned last_draw = 0;
    for (;;) {
        unsigned now = now_ms();
        md_poll(now);
        ringer_tick(now);
        if (md_ringing) break;
        if (md_ussd_event) md_ussd_event = 0;
        if (now - last_draw > 200u) {
            last_draw = now;
            int sp = is_portrait;
            is_portrait = 0;
            fill_rect(frame_buf, 0, 0, LW, LH, 4, 12, 28, 255);
            draw_text(frame_buf, 60, 80, "RISPOSTA OPERATORE", 3, 140, 210, 255, 255);
            fill_rect(frame_buf, 60, 130, LW - 120, 2, 140, 210, 255, 200);
            int len = p_strlen(md_ussd_text), ln = 0;
            for (int s = 0; s < len && ln < 12; ln++) {
                int e = s + 80 < len ? s + 80 : len;
                if (e < len) { int b = e; while (b > s + 40 && md_ussd_text[b] != ' ') b--; if (b > s + 40) e = b; }
                char line[84]; int k = 0;
                for (int i = s; i < e && k < 82; i++) line[k++] = md_ussd_text[i];
                line[k] = 0;
                draw_text(frame_buf, 60, 160 + ln * 38, line, 2, 255, 255, 255, 255);
                s = e; while (s < len && md_ussd_text[s] == ' ') s++;
            }
            draw_text(frame_buf, 60, LH - 70, md_ussd_wait ? "ATTENDI LA RISPOSTA...   O: CHIUDI" : "X / O: CHIUDI", 2, 200, 220, 240, 230);
            blit_fb(g_fbfd, g_fb);
            is_portrait = sp;
        }
        int done = 0;
        for (int i = 0; i < 4; i++) {
            int v = gs_pressed(pins[i]);
            if (v && !prev[i] && (pins[i] != 167 || !md_ussd_wait)) done = 1;
            prev[i] = v;
        }
        if (done) { audio_play_xmb_back(); break; }
        wdt_disarm_and_kick();
        sleep_ms(20);
    }
    md_ussd_event = 0;
}

static void sim_pb_copy_ui(void) {
    if (md_pb_state == 7 || md_pb_state == 8) { launch_msg = "COPIA SU SIM GIA IN CORSO"; return; }
    if (p_contacts_cnt == 0) { launch_msg = "RUBRICA VUOTA"; return; }
    if (!md_pb_start()) {
        launch_msg = md_sim_state[md_active_sim] != SIM_ST_READY ? "SIM NON PRONTA" : "MODEM OCCUPATO, RIPROVA";
        return;
    }
    unsigned start = now_ms();
    while (md_pb_state >= 1 && md_pb_state <= 5) {
        unsigned now = now_ms();
        md_poll(now);
        ringer_tick(now);
        if (md_ringing) { launch_msg = "CHIAMATA IN ARRIVO: COPIA ANNULLATA"; md_pb_state = 0; return; }
        if (now - start > 60000u) { md_pb_state = 10; md_pb_err = "LA SIM NON RISPONDE"; break; }
        sim_pb_screen("LETTURA RUBRICA SIM...", "CONTO I POSTI LIBERI E I NOMI GIA PRESENTI");
        wdt_disarm_and_kick();
        sleep_ms(30);
    }
    if (md_pb_state != 6) { launch_msg = md_pb_err[0] ? md_pb_err : "RUBRICA SIM NON LEGGIBILE"; return; }

    /* contacts not already on the SIM (same last 9 digits), no duplicates */
    static short cand[P_CONTACTS_MAX];
    static char keys[P_CONTACTS_MAX][12];
    int nc = 0;
    for (int c = 0; c < p_contacts_cnt; c++) {
        char k[12];
        md_pb_key(p_contacts[c].num, k);
        if (!k[0]) continue;
        int dup = 0;
        for (int s = 0; s < md_pb_sim_cnt && !dup; s++) dup = p_str_eq(md_pb_sim_num[s], k);
        for (int j = 0; j < nc && !dup; j++) dup = p_str_eq(keys[j], k);
        if (dup) continue;
        p_strcpy(keys[nc], k, sizeof(keys[0]));
        cand[nc++] = (short)c;
    }
    int free_slots = md_pb_last - md_pb_first + 1 - md_pb_used;
    if (free_slots < 0) free_slots = 0;
    char t1[80], t2[80];
    int i;
    md_pb_state = 0;
    if (nc == 0) {
        gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "NESSUN CONTATTO DA COPIARE",
                  "SONO GIA TUTTI SULLA SIM", "OK", (const char *)0, 0);
        return;
    }
    if (free_slots == 0) {
        i = sim_pb_cat(t2, 0, "OCCUPATI ");
        i = sim_pb_cati(t2, i, md_pb_used); i = sim_pb_cat(t2, i, " POSTI SU "); sim_pb_cati(t2, i, md_pb_last - md_pb_first + 1);
        gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "LA SIM E PIENA: NON ENTRA NESSUN CONTATTO", t2, "OK", (const char *)0, 0);
        return;
    }
    int n = nc;
    if (nc <= free_slots) {
        i = sim_pb_cat(t1, 0, "COPIARE "); i = sim_pb_cati(t1, i, nc); sim_pb_cat(t1, i, " CONTATTI SULLA SIM?");
    } else {
        i = sim_pb_cat(t1, 0, "NON ENTRANO TUTTI: "); i = sim_pb_cati(t1, i, nc);
        i = sim_pb_cat(t1, i, " CONTATTI, SOLO "); i = sim_pb_cati(t1, i, free_slots); sim_pb_cat(t1, i, " POSTI LIBERI");
        n = free_slots;
    }
    i = sim_pb_cat(t2, 0, "LIBERI "); i = sim_pb_cati(t2, i, free_slots);
    i = sim_pb_cat(t2, i, " SU "); i = sim_pb_cati(t2, i, md_pb_last - md_pb_first + 1);
    i = sim_pb_cat(t2, i, " - NOMI MAX "); i = sim_pb_cati(t2, i, md_pb_tlen); sim_pb_cat(t2, i, " LETTERE");
    char opt[24];
    i = sim_pb_cat(opt, 0, nc <= free_slots ? "COPIA" : "COPIA I PRIMI ");
    if (nc > free_slots) sim_pb_cati(opt, i, free_slots);
    if (gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, t1, t2, opt, "ANNULLA", 0) != 0) return;
    if (n > MD_PB_SLOTS) n = MD_PB_SLOTS;
    for (int k = 0; k < n; k++) {
        p_strcpy(md_pb_wr_num[k], p_contacts[cand[k]].num, sizeof(md_pb_wr_num[0]));
        p_strcpy(md_pb_wr_name[k], p_contacts[cand[k]].name, sizeof(md_pb_wr_name[0]));
    }
    md_pb_wr_cnt = n;
    md_pb_wr_pos = md_pb_wr_ok = md_pb_wr_fail = 0;
    md_pb_wr_slot = md_pb_first - 1;
    md_pb_quiet = now_ms() + 1200u;
    md_pb_state = 7;          /* written in the background by md_poll */
    launch_msg = "COPIA SU SIM AVVIATA";
}

static void p_settings_activate(int tab, int row) {
    if (tab == 0) {
        if (row == 0) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; audio_play_xmb_confirm(); }
        else if (row == 1) cycle_orient_mode();
        else if (row == 2) { ntp_toggle(); cfg_save(); }
        else if (row == 3) clk_hour = (clk_hour + 1) % 24;
        else if (row == 4) clk_min = (clk_min + 5) % 60;
        else if (row == 5) opt_usb_auto = !opt_usb_auto;
        else if (row == 6) usb_mass_storage_toggle();
        else if (row == 7) do_reboot();
    } else if (tab == 1) {
        if (row == 0) wifi_set_enabled(!wifi_enabled);
        else if (row == 1) { p_wifi_sel = 0; p_wifi_opt = -1; p_screen = PS_WIFI; if (wifi_enabled && !wifi_ap_cnt) wifi_scan(); }
        else if (row == 2) { p_wifi_sel = 0; p_wifi_opt = -1; p_screen = PS_WIFI; }
        else if (row == 3) { p_rem_sel = 0; p_screen = PS_REMOTE; }
        else if (row == 4) { p_net_sel = 0; p_screen = PS_NET; }
        else if (row == 5) { opt_wa_widget = !opt_wa_widget; cfg_save(); }
    } else if (tab == 2) {
        if (row == 0) bt_power_set(!bt_enabled);
        else if (row == 1) { p_bt_sel = 0; p_screen = PS_BT; }
        else if (row == 2) bt_toggle_vis();
        else if (row == 3) { p_bt_sel = 0; p_screen = PS_BT; bt_scan(); }
        else if (row == 6) bt_volume_step();
        else if (row == 4) hw_gps_toggle();
        else if (row == 5) p_open_maps();
    } else if (tab == 3) {
        if (row == 0) {
            p_profile = (p_profile + 1) % 8;
            if (ringer_profile_vib()) hw_vibrate_pulse(3); /* feedback for vibrating profiles */
        }
        else if (row == 1) { audio_vol = (audio_vol + 1) % 8; audio_apply_hw_volume(); audio_play_xmb_confirm(); }
        else if (row == 2) audio_gpio119_speaker(!audio_spk_on);
        else if (row == 3) { opt_vibrate = !opt_vibrate; if (opt_vibrate) hw_vibrate_pulse(3); }
        else if (row == 4) opt_tones = !opt_tones;
        else if (row == 5) audio_play_boot_chime();
        else if (row == 6) { opt_ringtone = (opt_ringtone + 1) % RINGTONE_COUNT; ringer_preview(); }
        else if (row == 7) {
            /* this profile: ring and/or vibration (1..4); wraps back to 1 */
            int m = ring_mode[p_profile & 7];
            ring_mode[p_profile & 7] = (unsigned char)(m >= 4 ? 1 : m + 1);
            if (ringer_profile_vib()) hw_vibrate_pulse(3);
        }
        cfg_save(); /* profile, volume, vibration, tones, ringtone, profile alerts */
    } else if (tab == 4) {
        if (row == 0) { cur_theme = (cur_theme + 1) % NUM_THEMES; build_land_bg(); }
        else if (row == 1) p_wallpaper = (p_wallpaper + 1) % 6;
        else if (row == 2) hw_set_backlight_level(hw_bls_level + 1);
        else if (row == 3) { opt_screensaver = (opt_screensaver + 1) % SCREENSAVER_CHOICES; cfg_save(); }
        else if (row == 4) { opt_key_unlock = !opt_key_unlock; cfg_save(); }
        else if (row == 5) hw_launch_camera();
        else if (row == 6) hw_torch_cycle();
        else if (row == 7) p_screen = PS_THEMES;
    } else if (tab == 5) {
        if (row == 0) { p_mod_sel = 0; p_screen = PS_MODEM; }
        else if (row == 1) { md_rat_mode = (md_rat_mode + 1) % 3; md_apply_rat(); }
        else if (row == 2) { md_band_preset = (md_band_preset + 1) % 4; md_apply_bands(); }
        else if (row == 3) md_gprs_toggle();
        else if (row == 4) { md_set_airplane(!opt_airplane); }
        else if (row == 5) p_screen = PS_PHONEBOOK;
        else if (row == 7) { is_portrait = 1; spam_open("", PS_SETTINGS); }
        else if (row == 6) {
            sec_return_screen = is_portrait ? PS_SETTINGS : p_screen;
            sec_return_portrait = is_portrait;
            sec_sel = 0;
            p_screen = PS_DEVICE_SECURITY;
            is_portrait = 1;
        }
    } else if (tab == 6) {
        if (row == 0) { p_chg_sel = 0; p_screen = PS_CHARGE; }
        else if (row == 1) toggle_battery_percent();
        else if (row == 2) usb_mass_storage_toggle();
        else if (row == 5) internal_format_press();
        else if (row == 6) sd_format_press();
        else if (row == 7) sim_pb_copy_ui();
    } else if (tab == 7) {
        if (row == 0) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; audio_play_xmb_confirm(); }
        else if (row == 1) { opt_cpu_xmb = (opt_cpu_xmb + 1) % CPU_CLK_STEPS; mt6592_set_cpu_clk(opt_cpu_xmb); cfg_save(); }
        else if (row == 2) { opt_cpu_game = (opt_cpu_game + 1) % CPU_CLK_STEPS; cfg_save(); }
        else if (row == 3) { opt_gpu_clk = (opt_gpu_clk + 1) % GPU_CLK_STEPS; mt6592_set_gpu_clk(opt_gpu_clk); cfg_save(); }
        else if (row == 4) { opt_fps_mode = (opt_fps_mode + 1) % 3; cfg_save(); }
        else if (row == 5) { vsh_menu_run(g_fbfd, g_fb, (const uint16_t *)0, 0); }
        else if (row == 6) p_screen = PS_INFO;
        else if (row == 7) diag_toggle();
    }
}

static void p_render_settings(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("IMPOSTAZIONI PSP PHONE", "CAMBIA", "INDIETRO", tick);

    for (int t = 0; t < 8; t++) {
        int tx = 6 + t * 88;
        int act = (t == p_set_tab);
        fill_rect(frame_buf, tx, 132, 84, 62,
                  act ? th->hi_r : th->title_r, act ? th->hi_g : th->title_g, act ? th->hi_b : th->title_b, 240);
        draw_border(frame_buf, tx, 132, 84, 62, act ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, tx + 8, 154, p_set_tabs[t], 2,
                  act ? th->hi_fg_r : th->txt_r, act ? th->hi_fg_g : th->txt_g, act ? th->hi_fg_b : th->txt_b, 255);
    }

    const char *labels[8], *vals[8];
    int n = p_settings_rows_for_tab(p_set_tab, labels, vals);
    if (p_set_row >= n) p_set_row = n - 1;
    for (int i = 0; i < n; i++) {
        int y = 216 + i * 116;
        if (y + 100 > PH - 100) break;
        int sel = (i == p_set_row);
        fill_rect(frame_buf, 24, y, PW - 48, 100,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 18, labels[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 44, y + 60, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
        if ((p_set_tab == 0 || p_set_tab == 5) && i == 0) {
            psp3d_draw_scaled(frame_buf, PW - 108, y + 50, &psp3d_menu_sel[4], 2);
        }
    }
}

static int p_theme_page = 0;

static void p_render_themes(int tick) {
    p_draw_chrome(p_theme_page == 0 ? "TEMI (1/2) PSP+PHONE" : "TEMI (2/2) ICONICI",
                  p_theme_page == 0 ? "PAG 2 >" : "< PAG 1", "INDIETRO", tick);
    int start = p_theme_page == 0 ? 0 : 7;
    int end   = p_theme_page == 0 ? 7 : NUM_THEMES;
    for (int i = start; i < end; i++) {
        int y = 148 + (i - start) * 124;
        int sel = (i == cur_theme);
        fill_rect(frame_buf, 28, y, PW - 56, 106, themes[i].bg_r, themes[i].bg_g, themes[i].bg_b, 255);
        fill_rect(frame_buf, 48, y + 24, 56, 56, themes[i].hi_r, themes[i].hi_g, themes[i].hi_b, 255);
        draw_border(frame_buf, 28, y, PW - 56, 106, sel ? 4 : 2,
                    sel ? 255 : themes[i].acc_r, sel ? 255 : themes[i].acc_g, 255, 255);
        draw_text(frame_buf, 128, y + 40, themes[i].name, 3, themes[i].t_fg_r, themes[i].t_fg_g, themes[i].t_fg_b, 255);
        if (sel) draw_text(frame_buf, PW - 160, y + 44, "ATTIVO", 2, themes[i].acc_r, themes[i].acc_g, themes[i].acc_b, 255);
    }
}

static void p_render_info(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("STATO PSP PHONE", "", "INDIETRO", tick);
    int lima_ok = (sc3(5, (long)"/dev/dri/renderD128", 0, 0) >= 0);
    int conn_ok = (sc3(5, (long)"/dev/mt6592_connsys", 0, 0) >= 0);
    int ccci_ok = (sc3(5, (long)"/dev/mt6592_ccci", 0, 0) >= 0);
    draw_text(frame_buf, 40, 165, "DISPOSITIVO: PSP PHONE (78P01)", 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, 210, "SOC: MT6592 8X CORTEX-A7 + MALI-450", 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, 255, "KERNEL: LINUX 6.18.37 MAINLINE", 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, 315, lima_ok  ? "GPU MALI-450 (LIMA): OK" : "GPU MALI-450 (LIMA): --", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 360, conn_ok  ? "CONNSYS WI-FI (wlan_mt): PRONTO" : "CONNSYS WI-FI: --", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 405, ccci_ok  ? "CCCI MODEM MAILBOX: OK" : "CCCI MODEM MAILBOX: --", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 450, audio_dma_running ? "AUDIO ALSA: IN RIPRODUZIONE" : (audio_ok ? "AUDIO ALSA: PRONTO" : "AUDIO: DRIVER ASSENTE"), 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 495, usb_active ? "USB MASS STORAGE: CONNESSO PC" : "USB MASS STORAGE: PRONTO", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 540, emmc_mounted ? "EMMC INTERNA: MONTATA" : "EMMC INTERNA: USB/NO", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 40, 585, sd_mounted   ? "MICROSD: MONTATA" : "MICROSD: ASSENTE", 2, th->acc_r, th->acc_g, th->acc_b, 255);
}

/* Z1010-style File Manager UI */
static void p_render_files(int tick) {
    static int previous_usb_active;
    if (previous_usb_active && !usb_active) p_fm_scan_dir(p_fm_dir);
    previous_usb_active = usb_active;
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *tname = (p_file_cat == 1) ? "FOTO" : (p_file_cat == 2 ? "MUSICA" : "GESTIONE FILE");
    p_draw_chrome(tname, p_file_src == 0 ? "SCHEDA SD" : "MEMORIA INTERNA", "INDIETRO", tick);

    /* Current directory path bar */
    fill_rect(frame_buf, 20, 130, PW - 40, 46, th->title_r, th->title_g, th->title_b, 210);
    draw_border(frame_buf, 20, 130, PW - 40, 46, 1, th->acc_r, th->acc_g, th->acc_b, 200);
    const char *volume = p_file_src == 0 ? "MEMORIA INTERNA" : "MICROSD";
    draw_text(frame_buf, 36, 146, volume, 2, th->acc_r, th->acc_g, th->acc_b, 255);
    const char *path = p_fm_dir;
    int path_len = p_strlen(path);
    if (path_len > 34) path += path_len - 34;
    draw_text(frame_buf, 280, 146, path, 2, th->acc_r, th->acc_g, th->acc_b, 255);

    if (usb_active) {
        fill_rect(frame_buf, 36, 240, PW - 72, 220, th->title_r, th->title_g, th->title_b, 215);
        draw_border(frame_buf, 36, 240, PW - 72, 220, 2, 255, 210, 80, 240);
        draw_text(frame_buf, 64, 286, "MODALITA USB ATTIVA", 3, 255, 225, 95, 255);
        draw_text(frame_buf, 64, 344, "COPIA ISO, MUSICA E FOTO DAL PC.", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
        draw_text(frame_buf, 64, 384, "DISCONNETTI USB PC PER SFOGLIARE.", 2, th->txt_r, th->txt_g, th->txt_b, 220);
        return;
    }

    draw_text(frame_buf, 36, 180, launch_msg[0] ? launch_msg : wav_status, 2, 210, 235, 255, 245);
    if (p_fm_cnt == 0) {
        fill_rect(frame_buf, 36, 240, PW - 72, 200, th->title_r, th->title_g, th->title_b, 185);
        draw_border(frame_buf, 36, 240, PW - 72, 200, 2, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 64, 288, "CARTELLA VUOTA", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, 64, 346, "COLLEGA AL PC VIA USB PER COPIARE", 2, th->txt_r, th->txt_g, th->txt_b, 220);
        draw_text(frame_buf, 64, 382, "FILE, ISO, EBOOT, MP3 O FOTO.", 2, th->txt_r, th->txt_g, th->txt_b, 220);
        return;
    }

    int start = p_file_sel > 7 ? p_file_sel - 7 : 0;
    for (int i = start; i < p_fm_cnt && i < start + 9; i++) {
        int y = 190 + (i - start) * 106;
        int sel = (i == p_file_sel);
        p_fm_entry_t *e = &p_fm_list[i];
        fill_rect(frame_buf, 24, y, PW - 48, 94,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 94, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);

        char game_name[128];
        p_strcpy(game_name, e->name, sizeof(game_name));
        const char *name = game_name;
        if (!e->is_dir && ps1_disc_extension(e->path)) {
            for (int j = p_strlen(game_name) - 1; j > 0; --j) {
                if (game_name[j] == '.') { game_name[j] = 0; break; }
            }
        }
        /* Z1010-style folder/file badge */
        if (e->is_dir) {
            fill_rect(frame_buf, 40, y + 20, 86, 52, 238, 185, 42, 240);
            draw_text(frame_buf, 54, y + 38, e->is_dir == 2 ? "SU" : "DIR", 2, 24, 20, 10, 255);
        } else {
            int is_psp = p_strend_ci(e->path, ".ISO") || p_strend_ci(e->path, ".CSO") || ps1_disc_extension(e->path) || p_strend_ci(e->path, ".PBP") || p_strend_ci(e->path, ".PBPX");
            if (is_psp && sel) {
                pgm_load_game_meta(e->path);
                if (pgm_title[0]) name = pgm_title;
            }
            if (is_psp && sel && pgm_has_icon) {
                fill_rect(frame_buf, 38, y + 18, 90, 56, 255, 255, 255, 210);
                pgm_draw_icon(frame_buf, 40, y + 20, 86, 52);
            } else {
                const char *tag = "FILE";
                int br = 90, bg = 155, bb = 235;
                if (is_psp) {
                    tag = "PSP"; br = 120; bg = 82; bb = 235;
                } else if (p_strend_ci(e->name, ".MP3") || p_strend_ci(e->name, ".WAV")) {
                    tag = "MP3"; br = 52; bg = 185; bb = 110;
                } else if (p_strend_ci(e->name, ".JPG") || p_strend_ci(e->name, ".PNG")) {
                    tag = "IMG"; br = 225; bg = 110; bb = 65;
                }
                fill_rect(frame_buf, 40, y + 20, 86, 52, br, bg, bb, 235);
                draw_text(frame_buf, 52, y + 38, tag, 2, 255, 255, 255, 255);
            }
        }
        uint8_t red = sel ? th->hi_fg_r : th->t_fg_r;
        uint8_t green = sel ? th->hi_fg_g : th->t_fg_g;
        uint8_t blue = sel ? th->hi_fg_b : th->t_fg_b;
        char line[43];
        p_strcpy(line, name, sizeof(line));
        int wrapped = p_strlen(name) >= (int)sizeof(line);
        draw_text(frame_buf, 144, y + (wrapped ? 23 : 38), line, 2, red, green, blue, 255);
        if (wrapped) {
            p_strcpy(line, name + sizeof(line) - 1, sizeof(line));
            draw_text(frame_buf, 144, y + 50, line, 2, red, green, blue, 255);
        }
    }
    draw_text(frame_buf,28,1190,"SELECT: OPZIONI FILE   START: SPOSTA   TRIANGOLO: INCOLLA",2,th->acc_r,th->acc_g,th->acc_b,245);
}

static void p_render_net(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("RETE, WI-FI & USB", "CAMBIA", "INDIETRO", tick);
    static const char *const vnames[3] = {"SOLO IPV4", "SOLO IPV6", "IPV4 + IPV6"};
    static const char *const pnames[3] = {"192.168.7.2", "192.168.1.50", "10.0.0.50"};
    const char *lbl[6] = {"MODALITA IP", "PROTOCOLLO", "IP STATICO", "APPLICA / CONNETTI", "DISCO USB PC (PSP)", "SERVER SSH & FTP"};
    const char *val[6] = {
        net_mode == 0 ? "DHCP (AUTO)" : "STATICO (NORMALE)",
        vnames[net_ip_ver % 3],
        pnames[net_static_preset % 3],
        net_iface,
        usb_active ? "CONNESSO (TOCCA PER SCOLLEGARE)" : "PRONTO (AUTO AL CAVO USB)",
        remote_summary()
    };
    for (int i = 0; i < 6; i++) {
        int y = 148 + i * 102;
        int sel = (i == p_net_sel);
        fill_rect(frame_buf, 28, y, PW - 56, 90,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 235 : 175);
        draw_border(frame_buf, 28, y, PW - 56, 90, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 50, y + 14, lbl[i], 3, sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 50, y + 54, val[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }
    fill_rect(frame_buf, 28, 772, PW - 56, 190, th->title_r, th->title_g, th->title_b, 195);
    draw_border(frame_buf, 28, 772, PW - 56, 190, 2, th->acc_r, th->acc_g, th->acc_b, 210);
    draw_text(frame_buf, 48, 792, net_status, 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 48, 834, "IPV4:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 130, 834, net_ipv4_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 48, 874, "IPV6:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 130, 874, net_ipv6_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 48, 916, "WI-FI: wlan_mt.ko (MT6592 6.18)", 2, th->txt_r, th->txt_g, th->txt_b, 215);
}

static void p_net_activate(int row) {
    if (row == 0) net_mode = !net_mode;
    else if (row == 1) net_ip_ver = (net_ip_ver + 1) % 3;
    else if (row == 2) net_static_preset = (net_static_preset + 1) % 3;
    else if (row == 3) net_apply_settings();
    else if (row == 4) usb_mass_storage_toggle();
    else if (row == 5) { p_rem_sel = 0; p_screen = PS_REMOTE; }
}

#include "wifi_screens.h"
#include "charge_screen.h"
#include "remote_screen.h"
#include "modem_screens.h"
#include "psp_browser.h"

/* Open the offline Navit navigator, preserving the Phone/XMB return screen. */
static void p_open_maps(void) {
    br_web_stop();
    br_origin_portrait = is_portrait;
    br_origin_screen = p_screen;
    br_kbd_open = 0;
    p_screen = PS_MAPS;
    if (br_web_open(""))
        hw_gps_use(GPS_USER_MAPS, 1);   /* released in br_web_stop / br_web_poll */
}

static void p_maps_touch(int down, int edge, int x, int y) {
    static int held, last_x, last_y;
    if (edge) held = 0;
    if (down && edge && y >= BR_WEB_Y && y < BR_WEB_Y + BR_WEB_H) {
        held = 1;
        br_web_send_xy("D", x, y - BR_WEB_Y);
    } else if (down && held && (x != last_x || y != last_y)) {
        br_web_send_xy("M", x, y - BR_WEB_Y);
    } else if (!down && held) {
        br_web_send_xy("U", last_x, last_y - BR_WEB_Y);
        held = 0;
    }
    if (down) { last_x = x; last_y = y; }
}

static void p_render_maps(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("MAPPE", "", "CHIUDI", tick);
    fill_rect(frame_buf, PW - 80, 56, 76, 64, th->hi_r, th->hi_g, th->hi_b, 255);
    draw_text(frame_buf, PW - 54, 74, "X", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 24, 152, hw_gps_str(), 2, th->txt_r, th->txt_g, th->txt_b, 255);
    if (br_web_on) br_web_blit();
    else draw_text(frame_buf, 28, 320, "NAVIGATORE CHIUSO", 3, th->txt_r, th->txt_g, th->txt_b, 255);
}
#include "bt_screens.h"
#include "quick_settings.h"

static void render_psp_phone_portrait(int fd, uint16_t *fb, int tick) {
    if (p_screen == PS_HOME)                p_render_home(tick);
    else if (p_screen == PS_MENU12)         p_render_menu12(tick);
    else if (p_screen == PS_GAMES)          p_render_games(tick);
    else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) p_render_phonebook(tick);
    else if (p_screen == PS_DIALER)         p_render_dialer(tick);
    else if (p_screen == PS_CALLING)        p_render_calling(tick);
    else if (p_screen == PS_INCOMING)       p_render_incoming(tick);
    else if (p_screen == PS_CONTACT_EDIT)   p_render_contact_edit(tick);
    else if (p_screen == PS_MESSAGES)       p_render_messages(tick);
    else if (p_screen == PS_MSG_READ)       p_render_msg_read(tick);
    else if (p_screen == PS_SETTINGS)       p_render_settings(tick);
    else if (p_screen == PS_THEMES)         p_render_themes(tick);
    else if (p_screen == PS_FILES)          p_render_files(tick);
    else if (p_screen == PS_SPAM)           p_render_spam(tick);
    else if (p_screen == PS_NET)            p_render_net(tick);
    else if (p_screen == PS_WIFI)           p_render_wifi(tick);
    else if (p_screen == PS_WIFI_PASS)      p_render_wifi_pass(tick);
    else if (p_screen == PS_CHARGE)         p_render_charge(tick);
    else if (p_screen == PS_REMOTE)         p_render_remote(tick);
    else if (p_screen == PS_REMOTE_EDIT)    p_render_remote_edit(tick);
    else if (p_screen == PS_MODEM)          p_render_modem(tick);
    else if (p_screen == PS_SIM_PIN)        p_render_sim_pin(tick);
    else if (p_screen == PS_BROWSER)        p_render_browser(tick);
    else if (p_screen == PS_MAPS)           p_render_maps(tick);
    else if (p_screen == PS_BT)             p_render_bt(tick);
    else if (p_screen == PS_DEVICE_SECURITY) sec_render(tick);
    else if (p_screen == PS_SECURITY_INPUT) sec_render_input(tick);
    else                                    p_render_info(tick);
    p_confirm_draw();
    quick_draw();
    blit_fb(fd, fb);
}

static void p_open_menu12_item(int idx) {
    if (idx == 0) p_screen = PS_THEMES;
    else if (idx == 1) { p_open_browser(); }
    else if (idx == 9) { p_mod_sel = 0; p_screen = PS_MODEM; }
    else if (idx == 2) p_open_games();
    else if (idx >= 13 && idx < 13 + papp_cnt) { launch_game_file(papp_path[idx - 13]); }
    else if (idx == 3) { hw_launch_camera(); }
    else if (idx == 4) { p_msg_tab = 0; p_msg_sel = 0; p_screen = PS_MESSAGES; }
    else if (idx == 5) { p_file_cat = 2; p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard"); p_screen = PS_FILES; }
    else if (idx == 6) { p_file_cat = 4; p_file_src = 0; launch_msg = ""; p_fm_scan_dir("/mnt/internal"); p_screen = PS_FILES; }
    else if (idx == 7) p_screen = PS_PHONEBOOK;
    else if (idx == 8) { p_call_tab = 0; p_call_sel = 0; p_screen = PS_DIALER; }
    else if (idx == 10) { p_wallpaper = (p_wallpaper + 1) % 6; audio_play_xmb_click(); }
    else if (idx == 11) { p_screen = PS_SETTINGS; p_set_tab = 0; p_set_row = 0; }
    else if (idx == 12) p_open_maps();
    else p_screen = PS_INFO;
}

static void p_handle_touch(int tx, int ty) {
    if (p_confirm && (p_screen == PS_MESSAGES || p_screen == PS_MSG_READ || p_screen == PS_PHONEBOOK)) { p_confirm_touch(tx, ty); return; }
    p_confirm = 0;
    if (p_screen == PS_MAPS) {
        if ((tx >= PW - 80 && ty >= 54 && ty < 124) || (tx >= PW - 228 && ty >= PH - 96))
            br_return_to_origin();
        return;
    }
    /* Softkey bar at bottom (ty >= PH - 96) */
    if (p_screen == PS_DEVICE_SECURITY) { sec_security_touch(tx, ty); return; }
    if (p_screen == PS_SECURITY_INPUT) { sec_input_touch(tx, ty); return; }
    if (p_screen == PS_SPAM) {
        if (ty >= PH - 96) { if (tx < 240) p_spam_key(167); else if (tx > 480) p_spam_key(92); }
        else p_spam_touch(tx, ty);
        return;
    }
    if (p_screen == PS_GAMES) {
        if (ty >= PH - 96) { if (tx < 240) p_games_key(167); else if (tx > 480) p_games_key(92); }
        else p_games_touch(tx, ty);
        return;
    }
    if (ty >= PH - 96) {
        int left = (tx < 240), mid = (tx >= 240 && tx <= 480), right = (tx > 480);
        if (p_screen == PS_HOME) {
            if (left) { p_call_tab = 0; p_screen = PS_DIALER; }
            else if (mid) p_screen = PS_MENU12;
            else if (right) p_screen = PS_PHONEBOOK;
        } else if (p_screen == PS_DIALER) {
            if (left) {
                if (p_call_tab == 0 && p_dial_len > 0) p_start_call("", p_dial_buf);
                else if (p_call_tab == 1 && p_call_sel < p_calls_rx_cnt) p_start_call(p_calls_rx[p_call_sel].name, p_calls_rx[p_call_sel].num);
                else if (p_call_tab == 2 && p_call_sel < p_calls_missed_cnt) p_start_call(p_calls_missed[p_call_sel].name, p_calls_missed[p_call_sel].num);
                else if (p_call_tab == 3 && p_call_sel < p_calls_tx_cnt) p_start_call(p_calls_tx[p_call_sel].name, p_calls_tx[p_call_sel].num);
            } else if (right) {
                if (p_call_tab == 0 && p_dial_len > 0) p_dial_buf[--p_dial_len] = 0;
                else p_screen = PS_HOME;
            }
        } else if (p_screen == PS_PHONEBOOK) {
            if (left && p_pb_sel < p_pb_map_cnt) {
                int ri = p_pb_map[p_pb_sel];
                p_start_call(p_contacts[ri].name, p_contacts[ri].num);
            } else if (mid) {
                p_pb_search_kbd = 0;
                p_open_contact_edit("", PS_PHONEBOOK);
            } else if (right) {
                if (p_pb_search_kbd) p_pb_search_kbd = 0;
                else p_screen = PS_HOME;
            }
        } else if (p_screen == PS_CONTACT_EDIT) {
            if (left) p_contact_edit_save();
            else if (right) p_screen = p_cedit_return_scr;
        } else if (p_screen == PS_INCOMING) {
            if (left) {
                md_call_start_ms = now_ms();
                p_log_call_rx(p_call_num);
                md_answer();
                p_screen = PS_CALLING;
                audio_play_xmb_confirm();
            } else if (right) {
                p_log_call_missed(p_call_num);
                md_hangup();
                is_portrait = p_inc_prev_portrait;
                p_screen = p_inc_prev_scr;
                audio_play_xmb_back();
            }
        } else if (p_screen == PS_MSG_PICK_CONTACT) {
            if (left && p_pb_sel < p_pb_map_cnt) {
                int ri = p_pb_map[p_pb_sel];
                p_strcpy(p_compose_name, p_contacts[ri].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[ri].num,  sizeof(p_compose_num));
                p_screen = PS_MESSAGES;
                p_msg_tab = 2;
            } else if (right) { p_screen = PS_MESSAGES; p_msg_tab = 2; }
        } else if (p_screen == PS_MESSAGES) {
            if (left) {
                if (p_msg_tab == 2) p_send_composed_sms();
                else if ((p_msg_tab == 0 && p_msg_sel < p_sms_rx_cnt) || (p_msg_tab == 1 && p_msg_sel < p_sms_tx_cnt)) {
                    p_msg_read_sent = (p_msg_tab == 1);
                    p_screen = PS_MSG_READ;
                }
            } else if (right) {
                if (p_msg_tab == 2 && p_compose_len > 0) p_compose_txt[--p_compose_len] = 0;
                else p_screen = PS_MENU12;
            }
        } else if (p_screen == PS_MSG_READ) {
            if (left) {
                p_sms_t *arr = p_msg_read_sent ? p_sms_tx : p_sms_rx;
                p_strcpy(p_compose_name, arr[p_msg_sel].peer, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  arr[p_msg_sel].num,  sizeof(p_compose_num));
                p_compose_txt[0] = 0; p_compose_len = 0;
                p_msg_tab = 2; p_screen = PS_MESSAGES;
            } else if (right) p_screen = PS_MESSAGES;
        } else if (p_screen == PS_CALLING) {
            if (left) { md_call_toggle_speaker(); audio_play_xmb_click(); }
            else if (right) { md_hangup(); p_screen = PS_HOME; audio_play_xmb_back(); }
        } else if (p_screen == PS_SETTINGS) {
            if (left) p_settings_activate(p_set_tab, p_set_row);
            else if (right) p_screen = PS_MENU12;
        } else if (p_screen == PS_THEMES) {
            if (left) p_theme_page = !p_theme_page;
            else if (right) p_screen = PS_HOME;
        } else if (p_screen == PS_FILES) {
            if (left) {
                p_file_src = !p_file_src;
                p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard");
                audio_play_xmb_click();
            } else if (right) {
                if (p_fm_cnt > 0 && p_fm_list[0].is_dir == 2) p_fm_scan_dir(p_fm_list[0].path);
                else p_screen = PS_MENU12;
            }
        } else if (p_screen == PS_NET) {
            if (left) { audio_play_xmb_confirm(); p_net_activate(p_net_sel); }
            else if (right) p_screen = PS_WIFI;
        } else if (p_screen == PS_WIFI) {
            if (left) { audio_play_xmb_confirm(); if (p_wifi_opt >= 0) p_wifi_option(p_wifi_opt_sel); else p_wifi_activate(p_wifi_sel); }
            else if (right) { if (p_wifi_opt >= 0) p_wifi_opt = -1; else p_screen = PS_MENU12; }
        } else if (p_screen == PS_WIFI_PASS) {
            if (left) p_wpass_submit();
            else if (right) p_screen = PS_WIFI;
        } else if (p_screen == PS_CHARGE) {
            if (left) { audio_play_xmb_confirm(); p_charge_activate(p_chg_sel); }
            else if (right) p_screen = PS_SETTINGS;
        } else if (p_screen == PS_REMOTE) {
            if (left) { audio_play_xmb_confirm(); p_rem_activate(p_rem_sel); }
            else if (right) p_screen = PS_NET;
        } else if (p_screen == PS_REMOTE_EDIT) {
            if (left) p_rem_edit_save();
            else if (right) p_screen = PS_REMOTE;
        } else if (p_screen == PS_MODEM) {
            if (left) { audio_play_xmb_confirm(); p_modem_activate(p_mod_sel); }
            else if (right) p_screen = PS_SETTINGS;
        } else if (p_screen == PS_SIM_PIN) {
            if (left) p_sim_pin_ok();
            else if (right) p_screen = PS_HOME;
        } else if (p_screen == PS_BT) {
            if (left) { audio_play_xmb_confirm(); p_bt_activate(p_bt_sel); }
            else if (right) p_screen = PS_SETTINGS;
        } else if (p_screen == PS_BROWSER) {
            if (left) {
                if (br_kbd_open) { audio_play_xmb_confirm(); br_kbd_go(); }
                else { br_kbd_open = 1; br_kbd_page = 0; br_strcpy(br_input, br_url, sizeof(br_input)); audio_play_xmb_click(); }
            } else if (right) {
                if (br_kbd_open) { br_kbd_close(); audio_play_xmb_back(); }
                else if (br_web_on) { br_back(); audio_play_xmb_back(); }
                else { br_web_stop(); p_screen = PS_MENU12; }
            }
        } else if (p_screen == PS_MENU12) {
            if (left) p_open_menu12_item(p_menu_sel);
            else if (right) p_screen = PS_HOME;
        } else {
            if (right) p_screen = PS_MENU12;
        }
        return;
    }

    if (p_screen == PS_HOME) {
        if (wa_widget_h() && ty >= WA_WIDGET_Y && ty < WA_WIDGET_Y + wa_widget_h() && tx >= 40 && tx < 680) {
            audio_play_xmb_confirm();
            wa_open();
            return;
        }
        if (md_in_call && ty >= 268 && ty <= 316) {
            if (tx >= PW - 190) { md_hangup(); audio_play_xmb_back(); return; }
            p_screen = PS_CALLING;
            audio_play_xmb_confirm();
            return;
        }
        if (tx >= PW - 176 && ty >= 68 && ty <= 132) {
            is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0;
            audio_play_xmb_confirm();
            return;
        }
        if (ty >= PH - 220 && ty <= PH - 156) {
            p_wallpaper = (p_wallpaper + 1) % 6;
            audio_play_xmb_click();
        }
    } else if (p_screen == PS_CALLING) {
        if (ty >= 710 && ty <= 806 && !sec_locked) {
            if (tx < PW / 2) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); }
            else { is_portrait = 0; audio_play_xmb_click(); }
        } else if (ty >= 860 && ty <= 960) {
            md_hangup();
            p_screen = PS_HOME;
            audio_play_xmb_back();
        }
    } else if (p_screen == PS_INCOMING) {
        if (ty >= 740 && ty <= 880) {
            if (tx < PW / 2) {
                md_call_start_ms = now_ms();
                p_log_call_rx(p_call_num);
                md_answer();
                p_screen = PS_CALLING;
                audio_play_xmb_confirm();
            } else {
                p_log_call_missed(p_call_num);
                md_hangup();
                is_portrait = p_inc_prev_portrait;
                p_screen = p_inc_prev_scr;
                audio_play_xmb_back();
            }
        } else if (ty >= 910 && ty <= 1000 && spam_dialable(p_call_num) && !p_contact_find_by_num(p_call_num)[0]) {
            spam_add(p_call_num);          /* rejected now, blocked from now on */
            p_log_call_missed(p_call_num);
            md_hangup();
            is_portrait = p_inc_prev_portrait;
            p_screen = p_inc_prev_scr;
            audio_play_xmb_back();
        }
    } else if (p_screen == PS_MENU12) {
        if (ty >= 160 && ty < 1110) {
            int col = (tx - 18) / 228;
            int row = (ty - 160) / 190;
            int item = (row + p_menu_top) * 3 + col;
            if (col >= 0 && col < 3 && row >= 0 && row < 5 && item < p_menu_total()) {
                p_menu_sel = item;
                audio_play_xmb_confirm();
                p_open_menu12_item(p_menu_sel);
            }
        }
    } else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) {
        int picking = (p_screen == PS_MSG_PICK_CONTACT);
        if (md_in_call && ty >= 122 && ty <= 164) {
            if (tx >= PW - 170) { md_hangup(); audio_play_xmb_back(); return; }
            p_screen = PS_CALLING;
            audio_play_xmb_confirm();
            return;
        }
        int sy = md_in_call ? 168 : 132;
        if (ty >= sy && ty <= sy + 56) {
            if (tx >= PW - 130) {
                if (p_pb_qlen > 0) { p_pb_query[0] = 0; p_pb_qlen = 0; p_pb_rebuild_filter(); }
                else p_pb_search_kbd = !p_pb_search_kbd;
            } else {
                p_pb_search_kbd = !p_pb_search_kbd;
            }
            audio_play_xmb_click();
            return;
        }
        if (!picking && !p_pb_search_kbd && ty >= 1090 && ty < 1160) {
            spam_open(p_pb_qlen ? p_pb_query : "", PS_PHONEBOOK);
            audio_play_xmb_click();
            return;
        }
        if (p_pb_search_kbd && ty >= 620 && ty < 1084) {
            static const char *const skbd[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM<" };
            int r = (ty - 620) / 116;
            if (r >= 0 && r < 4) {
                int rlen = p_strlen(skbd[r]);
                int x0 = (PW - rlen * 68) / 2;
                int c = (tx - x0) / 68;
                if (c >= 0 && c < rlen) {
                    char ch = skbd[r][c];
                    if (ch == '<') { if (p_pb_qlen > 0) p_pb_query[--p_pb_qlen] = 0; }
                    else if (p_pb_qlen < (int)sizeof(p_pb_query) - 1) { p_pb_query[p_pb_qlen++] = ch; p_pb_query[p_pb_qlen] = 0; }
                    p_pb_rebuild_filter();
                    audio_play_xmb_click();
                }
            }
            return;
        }
        int list_y = sy + 68;
        int max_vis = p_pb_search_kbd ? 3 : 8;
        int start = p_pb_sel >= max_vis ? p_pb_sel - max_vis + 1 : 0;
        int vi = (ty - list_y) / 108;
        if (ty >= list_y && vi >= 0 && vi < max_vis && start + vi < p_pb_map_cnt) {
            int idx = start + vi;
            int ri = p_pb_map[idx];
            p_pb_sel = idx;
            if (!picking && tx >= PW - 142) {
                p_confirm_open(2, ri);
                audio_play_xmb_click();
            } else if (picking) {
                p_strcpy(p_compose_name, p_contacts[ri].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[ri].num,  sizeof(p_compose_num));
                p_screen = PS_MESSAGES;
                p_msg_tab = 2;
                audio_play_xmb_confirm();
            } else {
                p_pb_search_kbd = 0;
                p_start_call(p_contacts[ri].name, p_contacts[ri].num);
            }
        }
    } else if (p_screen == PS_CONTACT_EDIT) {
        if (ty >= 140 && ty <= 232) { p_cedit_field = 0; audio_play_xmb_click(); }
        else if (ty >= 248 && ty <= 340) { p_cedit_field = 1; audio_play_xmb_click(); }
        else if (p_cedit_field == 0 && ty >= 390 && ty < 950) {
            static const char *const ekbd[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM <" };
            int r = (ty - 390) / 140;
            if (r >= 0 && r < 4) {
                int rlen = p_strlen(ekbd[r]);
                int x0 = (PW - rlen * 68) / 2;
                int c = (tx - x0) / 68;
                if (c >= 0 && c < rlen) {
                    char ch = ekbd[r][c];
                    if (ch == '<') { if (p_cedit_nlen > 0) p_cedit_name[--p_cedit_nlen] = 0; }
                    else if (p_cedit_nlen < (int)sizeof(p_cedit_name) - 1) { p_cedit_name[p_cedit_nlen++] = ch; p_cedit_name[p_cedit_nlen] = 0; }
                    audio_play_xmb_click();
                }
            }
        } else if (p_cedit_field == 1 && ty >= 380 && ty < 1060) {
            static const char nch[12] = {'1','2','3','4','5','6','7','8','9','+','0','<'};
            int col = (tx - 36) / 220, row = (ty - 380) / 170;
            if (col >= 0 && col < 3 && row >= 0 && row < 4) {
                char ch = nch[row * 3 + col];
                if (ch == '<') { if (p_cedit_dlen > 0) p_cedit_num[--p_cedit_dlen] = 0; }
                else if (p_cedit_dlen < (int)sizeof(p_cedit_num) - 1) { p_cedit_num[p_cedit_dlen++] = ch; p_cedit_num[p_cedit_dlen] = 0; }
                audio_play_dtmf(ch == '<' || ch == '+' ? '0' : ch);
            }
        }
    } else if (p_screen == PS_DIALER) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 12) / 176;
            if (t >= 0 && t < 4) {
                p_call_tab = t; p_call_sel = 0;
                if (t == 2) md_missed_cnt = 0; /* clear badge when viewing missed calls */
                audio_play_xmb_click();
            }
        } else if (p_call_tab == 0 && ty >= 324 && ty < 1040) {
            static const char kch[12] = {'1','2','3','4','5','6','7','8','9','*','0','#'};
            int col = (tx - 36) / 220;
            int row = (ty - 324) / 178;
            if (col >= 0 && col < 3 && row >= 0 && row < 4 && p_dial_len < 18) {
                char c = kch[row * 3 + col];
                p_dial_buf[p_dial_len++] = c;
                p_dial_buf[p_dial_len] = 0;
                audio_play_dtmf(c);
            }
        } else if (p_call_tab > 0 && ty >= 216) {
            int start = p_call_sel >= 8 ? p_call_sel - 7 : 0;
            int vi = (ty - 216) / 114;
            int r = start + vi;
            p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : ((p_call_tab == 2) ? p_calls_missed : p_calls_tx);
            int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : ((p_call_tab == 2) ? p_calls_missed_cnt : p_calls_tx_cnt);
            if (vi >= 0 && vi < 8 && r >= 0 && r < cnt) {
                p_call_sel = r;
                int known = p_contact_find_by_num(arr[r].num)[0] != 0;
                if (!known && tx >= PW - 356 && tx < PW - 244 && spam_dialable(arr[r].num)) {
                    int si = spam_find(arr[r].num);
                    if (si >= 0) spam_remove(si); else spam_add(arr[r].num);
                    audio_play_xmb_click();
                } else if (!known && tx >= PW - 240 && tx <= PW - 128 && arr[r].num[0] >= '0' && arr[r].num[0] <= '9') {
                    p_open_contact_edit(arr[r].num, PS_DIALER);
                    audio_play_xmb_click();
                } else {
                    p_start_call(arr[r].name, arr[r].num);
                }
            }
        }
    } else if (p_screen == PS_MSG_READ) {
        if (ty >= 748 && ty < 824 && tx >= PW / 2 - 150 && tx < PW / 2 + 150) { p_confirm_open(1, 0); audio_play_xmb_click(); }
    } else if (p_screen == PS_MESSAGES) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 18) / 232;
            if (t >= 0 && t < 3) { p_msg_tab = t; p_msg_sel = 0; p_msg_search_kbd = 0; audio_play_xmb_click(); }
        } else if (p_msg_tab < 2 && ty >= P_MSG_SY && ty < P_MSG_SY + 56) {
            if (tx >= PW - 130 && p_msg_qlen) { p_msg_q[0] = 0; p_msg_qlen = 0; }
            else p_msg_search_kbd = !p_msg_search_kbd;
            audio_play_xmb_click();
        } else if (p_msg_tab < 2 && p_msg_search_kbd && ty >= P_MSG_KY && ty < P_MSG_KY + 4 * 116) {
            int r = (ty - P_MSG_KY) / 116;
            int rlen = p_strlen(p_msg_skbd[r]), x0 = (PW - rlen * 68) / 2, c = (tx - x0) / 68;
            if (tx >= x0 && c >= 0 && c < rlen) {
                char ch = p_msg_skbd[r][c];
                if (ch == '<') { if (p_msg_qlen > 0) p_msg_q[--p_msg_qlen] = 0; }
                else if (p_msg_qlen < (int)sizeof(p_msg_q) - 1) { p_msg_q[p_msg_qlen++] = ch == '_' ? ' ' : ch; p_msg_q[p_msg_qlen] = 0; }
                audio_play_xmb_click();
            }
        } else if (p_msg_tab < 2 && ty >= P_MSG_LY) {
            static short map[P_SMS_MAX];
            int n = p_msg_build(p_msg_tab == 1, map);
            int rows = p_msg_search_kbd ? 3 : 7;
            int pos = p_msg_pos(map, n, p_msg_sel);
            if (pos < 0) pos = 0;
            int start = pos >= rows ? pos - rows + 1 : 0;
            int vi = (ty - P_MSG_LY) / P_MSG_RH;
            int r = start + vi;
            if (vi >= 0 && vi < rows && r < n) {
                int was_sel = (map[r] == p_msg_sel);
                int yrow = P_MSG_LY + vi * P_MSG_RH;
                p_msg_sel = map[r];
                p_msg_read_sent = (p_msg_tab == 1);
                if (was_sel && tx >= PW - 142 && ty >= yrow + 46 && ty < yrow + 94) { p_confirm_open(1, 0); audio_play_xmb_click(); }
                else { p_screen = PS_MSG_READ; audio_play_xmb_confirm(); }
            }
        } else if (p_msg_tab == 2) {
            if (ty >= 212 && ty <= 304) {
                /* Open Contacts picker! */
                p_pb_sel = 0;
                p_screen = PS_MSG_PICK_CONTACT;
                audio_play_xmb_click();
            } else if (ty >= 512 && ty <= 568) {
                int q = (tx - 24) / 170;
                if (q >= 0 && q < 4) {
                    const char *s = p_quick_sms[q];
                    if (p_compose_len > 0 && p_compose_len < 90) p_compose_txt[p_compose_len++] = ' ';
                    while (*s && p_compose_len < 92) p_compose_txt[p_compose_len++] = *s++;
                    p_compose_txt[p_compose_len] = 0;
                    audio_play_xmb_click();
                }
            } else if (ty >= 602 && ty < 950) {
                int r = (ty - 602) / 116;
                if (r >= 0 && r < 3) {
                    const char *row = p_kbd_rows[r];
                    int rlen = p_strlen(row);
                    int x0 = (PW - rlen * 70) / 2;
                    int c = (tx - x0) / 70;
                    if (c >= 0 && c < rlen && p_compose_len < 92) {
                        p_compose_txt[p_compose_len++] = row[c];
                        p_compose_txt[p_compose_len] = 0;
                        audio_play_xmb_click();
                    }
                }
            } else if (ty >= 962 && ty <= 1036) {
                if (tx >= 120 && tx <= 400 && p_compose_len < 92) {
                    p_compose_txt[p_compose_len++] = ' ';
                    p_compose_txt[p_compose_len] = 0;
                    audio_play_xmb_click();
                } else if (tx >= 420 && tx <= 600 && p_compose_len > 0) {
                    p_compose_txt[--p_compose_len] = 0;
                    audio_play_xmb_back();
                }
            }
        }
    } else if (p_screen == PS_FILES && !usb_active && p_fm_cnt > 0) {
        if (ty >= 1140) {
            p_fm_action_menu();
        } else if (ty >= 190) {
            int start = p_file_sel > 7 ? p_file_sel - 7 : 0;
            int r = (ty - 190) / 106;
            if (r >= 0 && start + r < p_fm_cnt) {
                p_file_sel = start + r;
                p_fm_open_selected();
            }
        }
    } else if (p_screen == PS_SETTINGS) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 6) / 88;
            if (t >= 0 && t < 8) { p_set_tab = t; p_set_row = 0; }
        } else if (ty >= 216) {
            const char *l[8], *v[8];
            int n = p_settings_rows_for_tab(p_set_tab, l, v);
            int r = (ty - 216) / 116;
            if (r >= 0 && r < n) { p_set_row = r; p_settings_activate(p_set_tab, r); }
        }
    } else if (p_screen == PS_WIFI) {
        p_wifi_touch(tx, ty);
    } else if (p_screen == PS_WIFI_PASS) {
        p_wpass_touch(tx, ty);
    } else if (p_screen == PS_CHARGE) {
        p_charge_touch(tx, ty);
    } else if (p_screen == PS_REMOTE) {
        p_remote_touch(tx, ty);
    } else if (p_screen == PS_REMOTE_EDIT) {
        p_remote_edit_touch(tx, ty);
    } else if (p_screen == PS_MODEM) {
        p_modem_touch(tx, ty);
    } else if (p_screen == PS_SIM_PIN) {
        p_sim_pin_touch(tx, ty);
    } else if (p_screen == PS_BROWSER) {
        p_browser_touch(tx, ty);
    } else if (p_screen == PS_BT) {
        p_bt_touch(tx, ty);
    } else if (p_screen == PS_NET) {
        int r = (ty - 148) / 102;
        if (r >= 0 && r < 6) { p_net_sel = r; audio_play_xmb_confirm(); p_net_activate(r); }
    } else if (p_screen == PS_THEMES) {
        int start = p_theme_page == 0 ? 0 : 7;
        int end   = p_theme_page == 0 ? 7 : NUM_THEMES;
        int r = (ty - 148) / 124;
        if (r >= 0 && start + r < end) { cur_theme = start + r; build_land_bg(); }
    }
}

static void p_handle_key(int pin) {
    if (p_confirm && (p_screen == PS_MESSAGES || p_screen == PS_MSG_READ || p_screen == PS_PHONEBOOK)) { p_confirm_key(pin); return; }
    p_confirm = 0;
    if (p_screen == PS_MAPS) {
        if (pin == 3 || pin == 92 || pin == 6 || pin == 5) br_return_to_origin();
        return;
    }
    if (p_screen == PS_DEVICE_SECURITY) { sec_security_key(pin); return; }
    if (p_screen == PS_SECURITY_INPUT) { sec_input_key(pin); return; }
    if (p_screen == PS_SPAM) { p_spam_key(pin); return; }
    if (p_screen == PS_GAMES && pin != 3) { p_games_key(pin); return; }
    if (pin == 3) { p_screen = PS_HOME; audio_play_xmb_back(); return; }
    if (p_screen == PS_HOME) {
        if (pin == 167 || pin == 11) { p_screen = PS_MENU12; audio_play_xmb_confirm(); }
        else if (pin == 83 || pin == 117) { p_call_tab = 0; p_screen = PS_DIALER; audio_play_xmb_click(); }
        else if (pin == 92 || pin == 81 || pin == 118) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); }
    } else if (p_screen == PS_MENU12) {
        if (pin == 92 || pin == 6) { p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 83 || pin == 117) { int t = p_menu_total(); p_menu_sel = (p_menu_sel + t - 1) % t; audio_play_xmb_click(); }
        else if (pin == 81 || pin == 118) { p_menu_sel = (p_menu_sel + 1) % p_menu_total(); audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) {
            int t = p_menu_total();
            if (p_menu_sel >= 3) p_menu_sel -= 3;
            else { int last = ((t - 1) / 3) * 3 + p_menu_sel % 3; p_menu_sel = last < t ? last : last - 3; }
            audio_play_xmb_click();
        }
        else if (pin == 82) {
            int t = p_menu_total();
            if (p_menu_sel + 3 < t) p_menu_sel += 3;
            else if (p_menu_sel / 3 < (t - 1) / 3) p_menu_sel = t - 1;
            else p_menu_sel %= 3;
            audio_play_xmb_click();
        }
        else if (pin == 167) { audio_play_xmb_confirm(); p_open_menu12_item(p_menu_sel); }
    } else if (p_screen == PS_INCOMING) {
        if (pin == 167 || pin == 11) {
            md_call_start_ms = now_ms();
            p_log_call_rx(p_call_num);
            md_answer();
            p_screen = PS_CALLING;
            audio_play_xmb_confirm();
        } else if (pin == 92 || pin == 6) {
            p_log_call_missed(p_call_num);
            md_hangup();
            is_portrait = p_inc_prev_portrait;
            p_screen = p_inc_prev_scr;
            audio_play_xmb_back();
        } else if (pin == 114 || pin == 115) {
            ringer_mute(); /* volume keys silence the ringer */
        }
    } else if (p_screen == PS_CALLING) {
        if (pin == 92 || pin == 6) { md_hangup(); p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 167) { md_call_toggle_speaker(); audio_play_xmb_click(); }
        else if (pin == 5 && !sec_locked) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); } /* TRIANGLE = Rubrica */
        else if (pin == 11 && !sec_locked) { is_portrait = 0; audio_play_xmb_click(); } /* START = XMB */
    } else if (p_screen == PS_CONTACT_EDIT) {
        if (pin == 92 || pin == 6) { p_screen = p_cedit_return_scr; audio_play_xmb_back(); }
        else if (pin == 167 || pin == 11) { p_contact_edit_save(); }
        else if (pin == 82 || pin == 114) { p_cedit_field = !p_cedit_field; audio_play_xmb_click(); }
    } else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) {
        p_pb_rebuild_filter();
        if (pin == 92 || pin == 6) {
            if (p_pb_search_kbd) p_pb_search_kbd = 0;
            else p_screen = (p_screen == PS_MSG_PICK_CONTACT) ? PS_MESSAGES : PS_HOME;
            audio_play_xmb_back();
        } else if (pin == 82 && p_pb_map_cnt > 0) { p_pb_sel = (p_pb_sel + 1) % p_pb_map_cnt; audio_play_xmb_click(); }
        else if ((pin == 114 || pin == 168) && p_pb_map_cnt > 0) { p_pb_sel = (p_pb_sel + p_pb_map_cnt - 1) % p_pb_map_cnt; audio_play_xmb_click(); }
        else if (pin == 5 && p_screen == PS_PHONEBOOK) { p_pb_search_kbd = 0; p_open_contact_edit("", PS_PHONEBOOK); audio_play_xmb_click(); }
        else if (pin == 74 && p_screen == PS_PHONEBOOK && p_pb_sel < p_pb_map_cnt) { p_confirm_open(2, p_pb_map[p_pb_sel]); audio_play_xmb_click(); }
        else if (pin == 167 && p_pb_sel < p_pb_map_cnt) {
            int ri = p_pb_map[p_pb_sel];
            if (p_screen == PS_MSG_PICK_CONTACT) {
                p_strcpy(p_compose_name, p_contacts[ri].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[ri].num,  sizeof(p_compose_num));
                p_screen = PS_MESSAGES; p_msg_tab = 2; audio_play_xmb_confirm();
            } else {
                p_start_call(p_contacts[ri].name, p_contacts[ri].num);
            }
        }
    } else if (p_screen == PS_DIALER) {
        if (pin == 92 || pin == 6) { p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 117 || pin == 83) { p_call_tab = (p_call_tab + 3) % 4; p_call_sel = 0; if (p_call_tab == 2) md_missed_cnt = 0; audio_play_xmb_click(); }
        else if (pin == 118 || pin == 81) { p_call_tab = (p_call_tab + 1) % 4; p_call_sel = 0; if (p_call_tab == 2) md_missed_cnt = 0; audio_play_xmb_click(); }
        else if (p_call_tab > 0) {
            int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : ((p_call_tab == 2) ? p_calls_missed_cnt : p_calls_tx_cnt);
            p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : ((p_call_tab == 2) ? p_calls_missed : p_calls_tx);
            if (pin == 82 && cnt > 0) { p_call_sel = (p_call_sel + 1) % cnt; audio_play_xmb_click(); }
            else if ((pin == 114 || pin == 168) && cnt > 0) { p_call_sel = (p_call_sel + cnt - 1) % cnt; audio_play_xmb_click(); }
            else if (pin == 167 && p_call_sel < cnt) p_start_call(arr[p_call_sel].name, arr[p_call_sel].num);
        } else if (pin == 167 && p_dial_len > 0) {
            p_start_call("", p_dial_buf);
        }
    } else if (p_screen == PS_MESSAGES) {
        if ((pin == 92 || pin == 6) && p_msg_search_kbd) { p_msg_search_kbd = 0; audio_play_xmb_back(); }
        else if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
        else if (pin == 117) { p_msg_tab = (p_msg_tab + 2) % 3; p_msg_sel = 0; audio_play_xmb_click(); }
        else if (pin == 118) { p_msg_tab = (p_msg_tab + 1) % 3; p_msg_sel = 0; audio_play_xmb_click(); }
        else if (p_msg_tab < 2) {
            static short map[P_SMS_MAX];
            int n = p_msg_build(p_msg_tab == 1, map);
            int pos = p_msg_pos(map, n, p_msg_sel);
            if (pos < 0) pos = 0;
            if (pin == 82 && n > 0) { p_msg_sel = map[(pos + 1) % n]; audio_play_xmb_click(); }
            else if ((pin == 114 || pin == 168) && n > 0) { p_msg_sel = map[(pos + n - 1) % n]; audio_play_xmb_click(); }
            else if (pin == 167 && n > 0) { p_msg_sel = map[pos]; p_msg_read_sent = (p_msg_tab == 1); p_screen = PS_MSG_READ; audio_play_xmb_confirm(); }
            else if (pin == 5) { p_msg_search_kbd = !p_msg_search_kbd; audio_play_xmb_click(); }   /* TRIANGLE: search */
            else if (pin == 74 && n > 0) { p_msg_sel = map[pos]; p_msg_read_sent = (p_msg_tab == 1); p_confirm_open(1, 0); audio_play_xmb_click(); }
        } else {
            /* Gamepad typing in Compose tab */
            if (pin == 5) { p_pb_sel = 0; p_screen = PS_MSG_PICK_CONTACT; audio_play_xmb_click(); } /* TRIANGLE = Rubrica */
            else if (pin == 11) p_send_composed_sms(); /* START = Invia */
            else if (pin == 81) { p_kbd_sel = (p_kbd_sel + 1) % 27; audio_play_xmb_click(); }
            else if (pin == 83) { p_kbd_sel = (p_kbd_sel + 26) % 27; audio_play_xmb_click(); }
            else if (pin == 82) { p_kbd_sel = (p_kbd_sel + 9) % 27; audio_play_xmb_click(); }
            else if (pin == 114) { p_kbd_sel = (p_kbd_sel + 18) % 27; audio_play_xmb_click(); }
            else if (pin == 168 && p_compose_len > 0) { p_compose_txt[--p_compose_len] = 0; audio_play_xmb_back(); } /* SQUARE = Canc */
            else if (pin == 167 && p_compose_len < 92) {
                int idx = p_kbd_sel;
                char ch = ' ';
                if (idx < 10) ch = p_kbd_rows[0][idx];
                else if (idx < 19) ch = p_kbd_rows[1][idx - 10];
                else ch = p_kbd_rows[2][idx - 19];
                p_compose_txt[p_compose_len++] = ch;
                p_compose_txt[p_compose_len] = 0;
                audio_play_xmb_click();
            }
        }
    } else if (p_screen == PS_MSG_READ) {
        if (pin == 92 || pin == 6) { p_screen = PS_MESSAGES; audio_play_xmb_back(); }
        else if (pin == 5 || pin == 74) { p_confirm_open(1, 0); audio_play_xmb_click(); }   /* TRIANGLE: delete */
        else if (pin == 82 || pin == 114) {
            static short map[P_SMS_MAX];
            int n = p_msg_build(p_msg_read_sent, map), pos = p_msg_pos(map, n, p_msg_sel);
            if (pos >= 0 && pin == 82 && pos + 1 < n) { p_msg_sel = map[pos + 1]; audio_play_xmb_click(); }
            else if (pos > 0 && pin == 114) { p_msg_sel = map[pos - 1]; audio_play_xmb_click(); }
        }
        else if (pin == 167) {
            p_sms_t *arr = p_msg_read_sent ? p_sms_tx : p_sms_rx;
            p_strcpy(p_compose_name, arr[p_msg_sel].peer, sizeof(p_compose_name));
            p_strcpy(p_compose_num,  arr[p_msg_sel].num,  sizeof(p_compose_num));
            p_compose_txt[0] = 0; p_compose_len = 0;
            p_msg_tab = 2; p_screen = PS_MESSAGES; audio_play_xmb_confirm();
        }
    } else if (p_screen == PS_SETTINGS) {
        const char *l[8], *v[8];
        int n = p_settings_rows_for_tab(p_set_tab, l, v);
        if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
        else if (pin == 83 || pin == 117) { p_set_tab = (p_set_tab + 7) % 8; p_set_row = 0; audio_play_xmb_click(); }
        else if (pin == 81 || pin == 118) { p_set_tab = (p_set_tab + 1) % 8; p_set_row = 0; audio_play_xmb_click(); }
        else if (pin == 82) { p_set_row = (p_set_row + 1) % n; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { p_set_row = (p_set_row + n - 1) % n; audio_play_xmb_click(); }
        else if (pin == 167) { audio_play_xmb_confirm(); p_settings_activate(p_set_tab, p_set_row); }
    } else if (p_screen == PS_THEMES) {
        if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
        else if (pin == 117 || pin == 118) { p_theme_page = !p_theme_page; audio_play_xmb_click(); }
        else if (pin == 82) { cur_theme = (cur_theme + 1) % NUM_THEMES; p_theme_page = cur_theme >= 7 ? 1 : 0; build_land_bg(); audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { cur_theme = (cur_theme + NUM_THEMES - 1) % NUM_THEMES; p_theme_page = cur_theme >= 7 ? 1 : 0; build_land_bg(); audio_play_xmb_click(); }
        else if (pin == 167) { p_screen = PS_HOME; audio_play_xmb_confirm(); }
    } else if (p_screen == PS_FILES) {
        if (pin == 74) { p_fm_action_menu(); }
        else if (pin == 5) { p_fm_action(2); audio_play_xmb_confirm(); }
        else if (pin == 11 && p_fm_cnt > 0) { p_fm_action(1); audio_play_xmb_confirm(); }
        else if (pin == 92 || pin == 6) {
            if (p_fm_cnt > 0 && p_fm_list[0].is_dir == 2) p_fm_scan_dir(p_fm_list[0].path);
            else p_screen = PS_MENU12;
            audio_play_xmb_back();
        } else if (pin == 82 && p_fm_cnt > 0) { p_file_sel = (p_file_sel + 1) % p_fm_cnt; audio_play_xmb_click(); }
        else if ((pin == 114 || pin == 168) && p_fm_cnt > 0) { p_file_sel = (p_file_sel + p_fm_cnt - 1) % p_fm_cnt; audio_play_xmb_click(); }
        else if (pin == 167) { p_fm_open_selected(); }
        else if (pin == 83 || pin == 81 || pin == 117 || pin == 118) {
            p_file_src = !p_file_src;
            p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard");
            audio_play_xmb_click();
        }
    } else if (p_screen == PS_WIFI) {
        p_wifi_key_input(pin);
    } else if (p_screen == PS_WIFI_PASS) {
        p_wpass_key_input(pin);
    } else if (p_screen == PS_CHARGE) {
        p_charge_key_input(pin);
    } else if (p_screen == PS_REMOTE) {
        p_remote_key_input(pin);
    } else if (p_screen == PS_REMOTE_EDIT) {
        p_remote_edit_key_input(pin);
    } else if (p_screen == PS_MODEM) {
        p_modem_key_input(pin);
    } else if (p_screen == PS_SIM_PIN) {
        p_sim_pin_key_input(pin);
    } else if (p_screen == PS_BROWSER) {
        p_browser_key_input(pin);
    } else if (p_screen == PS_BT) {
        p_bt_key_input(pin);
    } else if (p_screen == PS_NET) {
        if (pin == 92 || pin == 6) { p_screen = PS_WIFI; audio_play_xmb_back(); }
        else if (pin == 82) { p_net_sel = (p_net_sel + 1) % 6; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { p_net_sel = (p_net_sel + 5) % 6; audio_play_xmb_click(); }
        else if (pin == 167) { audio_play_xmb_confirm(); p_net_activate(p_net_sel); }
    } else {
        if (pin == 92 || pin == 6 || pin == 167) { p_screen = PS_HOME; audio_play_xmb_back(); }
    }
}

/* Native horizontal XMB submenus for Rubrica, Chiamate Recenti & Stato SIM (stay in XMB!) */
/* XMB Rubrica search: the same query and filtered list as the phone's
 * Rubrica, typed on a D-pad keyboard (TRIANGLE opens it; O, TRIANGLE or the
 * CHIUDI key close it, like CHIUDI in phone mode). '_' is a space, '<' deletes. */
static int xmb_pb_kbd, xmb_pb_kr, xmb_pb_kc;
static const char *const xmb_pb_rows[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM<!" };
#define XMB_PB_KX 633   /* keyboard origin, landscape coordinates */
#define XMB_PB_KY 396
#define XMB_PB_KW 60
#define XMB_PB_KH 50

static void xmb_pb_type(char ch) {
    if (ch == '!') { xmb_pb_kbd = 0; audio_play_xmb_back(); return; }
    if (ch == '<') { if (p_pb_qlen > 0) p_pb_query[--p_pb_qlen] = 0; }
    else if (p_pb_qlen < (int)sizeof(p_pb_query) - 1) {
        p_pb_query[p_pb_qlen++] = ch == '_' ? ' ' : ch;
        p_pb_query[p_pb_qlen] = 0;
    }
    p_pb_rebuild_filter();
    sub_sel = 0;
    audio_play_xmb_click();
}

/* Keys while the XMB Rubrica keyboard is open. */
static void xmb_pb_kbd_key(int pin) {
    int len = p_strlen(xmb_pb_rows[xmb_pb_kr]);
    if (pin == 92 || pin == 6 || pin == 5) { xmb_pb_kbd = 0; audio_play_xmb_back(); }
    else if (pin == 83) { xmb_pb_kc = (xmb_pb_kc + len - 1) % len; audio_play_xmb_click(); }
    else if (pin == 81) { xmb_pb_kc = (xmb_pb_kc + 1) % len; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168 || pin == 82) {
        xmb_pb_kr = (xmb_pb_kr + (pin == 82 ? 1 : 3)) % 4;
        int l2 = p_strlen(xmb_pb_rows[xmb_pb_kr]);
        if (xmb_pb_kc >= l2) xmb_pb_kc = l2 - 1;
        audio_play_xmb_click();
    } else if (pin == 167) xmb_pb_type(xmb_pb_rows[xmb_pb_kr][xmb_pb_kc]);
    else if (pin == 11) { xmb_pb_kbd = 0; audio_play_xmb_confirm(); } /* START: done */
}

static int xmb_opt_menu(const char *title, const char *const *labels, int n);
static void xmb_confirm_phone_sub(void);
static void xmb_pb_ask_delete(void) {
    p_pb_rebuild_filter();
    if (sub_sel < 0 || sub_sel >= p_pb_map_cnt) return;
    int ri = p_pb_map[sub_sel];
    if (gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "ELIMINARE QUESTO CONTATTO?", p_contacts[ri].name,
                  "SI, ELIMINA", "ANNULLA", 1) != 0) return;
    p_contact_delete(ri);
    p_pb_rebuild_filter();
    if (sub_sel >= p_pb_map_cnt) sub_sel = p_pb_map_cnt > 0 ? p_pb_map_cnt - 1 : 0;
    launch_msg = "CONTATTO ELIMINATO";
}
/* TRIANGLE in the XMB Rubrica: extra functions. */
static void xmb_pb_options(void) {
    p_pb_rebuild_filter();
    int have = sub_sel >= 0 && sub_sel < p_pb_map_cnt;
    const char *labels[6];
    int act[6], k = 0;
    if (have) { labels[k] = md_in_call ? "RIAGGANCIA" : "CHIAMA"; act[k++] = 0; }
    labels[k] = p_pb_qlen ? "CAMBIA RICERCA" : "CERCA CONTATTO"; act[k++] = 1;
    if (p_pb_qlen) { labels[k] = "ANNULLA RICERCA"; act[k++] = 2; }
    if (have) { labels[k] = "ELIMINA CONTATTO"; act[k++] = 3; }
    labels[k] = "ANNULLA"; act[k++] = 4;
    int r = xmb_opt_menu("OPZIONI RUBRICA", labels, k);
    if (r < 0) return;
    if (act[r] == 0) xmb_confirm_phone_sub();
    else if (act[r] == 1) { xmb_pb_kbd = 1; xmb_pb_kr = 1; xmb_pb_kc = 0; }
    else if (act[r] == 2) { p_pb_query[0] = 0; p_pb_qlen = 0; p_pb_rebuild_filter(); sub_sel = 0; }
    else if (act[r] == 3) xmb_pb_ask_delete();
}

/* Touch on the XMB Rubrica (landscape coordinates). 1 if handled. */
static int xmb_pb_touch(int lx, int ly) {
    if (ly >= 162 && ly < 206 && lx >= 630) {           /* search bar: keyboard on/off */
        xmb_pb_kbd = !xmb_pb_kbd;
        audio_play_xmb_click();
        return 1;
    }
    if (xmb_pb_kbd && ly >= XMB_PB_KY && ly < XMB_PB_KY + 4 * XMB_PB_KH) {
        int r = (ly - XMB_PB_KY) / XMB_PB_KH, c = (lx - XMB_PB_KX) / XMB_PB_KW;
        if (r >= 0 && r < 4 && c >= 0 && c < p_strlen(xmb_pb_rows[r])) {
            xmb_pb_kr = r; xmb_pb_kc = c;
            xmb_pb_type(xmb_pb_rows[r][c]);
        }
        return 1;
    }
    int rows = xmb_pb_kbd ? 4 : 7;
    if (ly >= 214 && ly < 214 + rows * 42 && p_pb_map_cnt > 0) {
        int start = sub_sel >= rows ? sub_sel - rows + 1 : 0;
        int idx = start + (ly - 214) / 42;
        if (idx < p_pb_map_cnt) { sub_sel = idx; xmb_confirm_phone_sub(); }
        return 1;
    }
    return 0;
}

/* XMB options menu (TRIANGLE): a list over the dimmed screen, D-pad/X/O or
 * touch. Returns the chosen row or -1. */
static int xmb_opt_menu(const char *title, const char *const *labels, int n) {
    static const int pins[] = { 114, 82, 167, 92, 6, 5 };
    int old[6], sel = 0, was_touch = 1;
    for (int i = 0; i < 6; i++) old[i] = gs_pressed(pins[i]);
    fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 150);
    int w = 520, h = 84 + n * 46, x = LW / 2 - w / 2, y = LH / 2 - h / 2;
    for (;;) {
        fill_rect(frame_buf, x, y, w, h, 14, 30, 58, 250);
        draw_border(frame_buf, x, y, w, h, 3, 120, 210, 255, 255);
        draw_text(frame_buf, x + 24, y + 20, title, 3, 255, 255, 255, 255);
        for (int i = 0; i < n; i++) {
            int yy = y + 70 + i * 46;
            if (i == sel) fill_rect(frame_buf, x + 12, yy - 4, w - 24, 40, 40, 120, 210, 240);
            draw_text(frame_buf, x + 28, yy + 6, labels[i], 2, 255, 255, 255, 255);
        }
        blit_fb(g_fbfd, g_fb);
        int hit = -1;
        while (hit < 0) {
            for (int i = 0; i < 6; i++) { int v = gs_pressed(pins[i]); if (v && !old[i]) hit = pins[i]; old[i] = v; }
            int tx = 0, ty = 0, t = ft5336_read(&tx, &ty);
            if (t && !was_touch) {
                int lx = ty, ly = (PW - 1) - tx;
                if (lx < x || lx >= x + w || ly < y || ly >= y + h) { audio_play_xmb_back(); return -1; }
                int r = (ly - (y + 66)) / 46;
                if (ly >= y + 66 && r >= 0 && r < n) { audio_play_xmb_confirm(); return r; }
            }
            was_touch = t;
            mt6592_audio_pump();
            wdt_disarm_and_kick();
            sleep_ms(12);
        }
        if (hit == 114) { sel = (sel + n - 1) % n; audio_play_xmb_click(); }
        else if (hit == 82) { sel = (sel + 1) % n; audio_play_xmb_click(); }
        else if (hit == 167) { audio_play_xmb_confirm(); return sel; }
        else { audio_play_xmb_back(); return -1; }
    }
}

/* XMB Messaggi: received SMS filtered by the search (sub_sel is the position
 * in the filtered list, xmb_sms_idx the real index), reading view, reply on a
 * D-pad keyboard. Uses the phone's compose buffer and sender. */
static int xmb_sms_view;            /* 0 list, 1 reading, 2 writing the reply */
static int xmb_sms_idx, xmb_sms_kr, xmb_sms_kc, xmb_sms_kbd;
static short xmb_sms_map[P_SMS_MAX];
static int xmb_sms_map_n(void) { return p_msg_build(0, xmb_sms_map); }
static const char *const xmb_sms_rows[5] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL'", "ZXCVBNM,.?", "_<>!" };
#define XMB_SMS_KX 633
#define XMB_SMS_KY 296
#define XMB_SMS_KW 60
#define XMB_SMS_KH 50

static int xmb_sms_key_w(int r) { return r == 4 ? 150 : XMB_SMS_KW; }

static void xmb_sms_open(int pos) {
    int n = xmb_sms_map_n();
    if (pos < 0 || pos >= n) return;
    sub_sel = pos;
    xmb_sms_idx = xmb_sms_map[pos];
    xmb_sms_view = 1;
    p_sms_mark_read(xmb_sms_idx);
}

/* Search typed on the Rubrica's D-pad keyboard layout. */
static void xmb_sms_search_type(char ch) {
    if (ch == '!') { xmb_sms_kbd = 0; audio_play_xmb_back(); return; }
    if (ch == '<') { if (p_msg_qlen > 0) p_msg_q[--p_msg_qlen] = 0; }
    else if (p_msg_qlen < (int)sizeof(p_msg_q) - 1) { p_msg_q[p_msg_qlen++] = ch == '_' ? ' ' : ch; p_msg_q[p_msg_qlen] = 0; }
    sub_sel = 0;
    audio_play_xmb_click();
}
static void xmb_sms_search_key(int pin) {
    int len = p_strlen(xmb_pb_rows[xmb_sms_kr]);
    if (pin == 92 || pin == 6 || pin == 5 || pin == 11) { xmb_sms_kbd = 0; audio_play_xmb_back(); }
    else if (pin == 83) { xmb_sms_kc = (xmb_sms_kc + len - 1) % len; audio_play_xmb_click(); }
    else if (pin == 81) { xmb_sms_kc = (xmb_sms_kc + 1) % len; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168 || pin == 82) {
        xmb_sms_kr = (xmb_sms_kr + (pin == 82 ? 1 : 3)) % 4;
        int l2 = p_strlen(xmb_pb_rows[xmb_sms_kr]);
        if (xmb_sms_kc >= l2) xmb_sms_kc = l2 - 1;
        audio_play_xmb_click();
    } else if (pin == 167) xmb_sms_search_type(xmb_pb_rows[xmb_sms_kr][xmb_sms_kc]);
}
static int xmb_sms_ask_delete(int real) {
    if (real < 0 || real >= p_sms_rx_cnt) return 0;
    if (gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "ELIMINARE QUESTO SMS?", p_sms_rx[real].peer,
                  "SI, ELIMINA", "ANNULLA", 1) != 0) return 0;
    p_sms_delete(0, real);
    int n = xmb_sms_map_n();
    if (sub_sel >= n) sub_sel = n > 0 ? n - 1 : 0;
    xmb_sms_view = 0;
    launch_msg = "SMS ELIMINATO";
    return 1;
}
/* TRIANGLE in XMB Messaggi (list or reading view): extra functions. */
static void xmb_sms_reply(void);
static void xmb_sms_options(void) {
    int n = xmb_sms_map_n();
    int real = xmb_sms_view == 1 ? xmb_sms_idx : (sub_sel < n ? xmb_sms_map[sub_sel] : -1);
    const char *labels[7];
    int act[7], k = 0;
    if (real >= 0) {
        if (xmb_sms_view != 1) { labels[k] = "LEGGI"; act[k++] = 0; }
        labels[k] = "RISPONDI"; act[k++] = 1;
        labels[k] = "ELIMINA MESSAGGIO"; act[k++] = 2;
    }
    labels[k] = p_msg_qlen ? "CAMBIA RICERCA" : "CERCA MESSAGGIO"; act[k++] = 3;
    if (p_msg_qlen) { labels[k] = "ANNULLA RICERCA"; act[k++] = 4; }
    if (p_sms_unread) { labels[k] = "SEGNA TUTTI COME LETTI"; act[k++] = 5; }
    labels[k] = "ANNULLA"; act[k++] = 6;
    int r = xmb_opt_menu("OPZIONI MESSAGGI", labels, k);
    if (r < 0) return;
    switch (act[r]) {
    case 0: xmb_sms_open(sub_sel); break;
    case 1: if (xmb_sms_view != 1) xmb_sms_open(sub_sel); if (xmb_sms_view == 1) xmb_sms_reply(); break;
    case 2: xmb_sms_ask_delete(real); break;
    case 3: xmb_sms_view = 0; xmb_sms_kbd = 1; xmb_sms_kr = 1; xmb_sms_kc = 0; break;
    case 4: p_msg_q[0] = 0; p_msg_qlen = 0; sub_sel = 0; break;
    case 5:
        for (int i = 0; i < p_sms_rx_cnt; i++) p_sms_rx_new[i] = 0;
        p_sms_new_count(); p_sms_new_save();
        break;
    }
}

static void xmb_sms_reply(void) {
    if (xmb_sms_idx < 0 || xmb_sms_idx >= p_sms_rx_cnt) return;
    p_sms_t *m = &p_sms_rx[xmb_sms_idx];
    p_strcpy(p_compose_name, m->peer, sizeof(p_compose_name));
    p_strcpy(p_compose_num, m->num, sizeof(p_compose_num));
    p_compose_txt[0] = 0; p_compose_len = 0;
    md_strcpy(md_sms_status, "PRONTO", sizeof(md_sms_status));
    xmb_sms_kr = 1; xmb_sms_kc = 0;
    xmb_sms_view = 2;
}

static void xmb_sms_type(char ch) {
    if (ch == '!') { xmb_sms_view = 1; audio_play_xmb_back(); return; }
    if (ch == '>') {
        if (p_compose_len > 0) {
            p_send_composed_sms();
            if (p_compose_len == 0) xmb_sms_view = 1;   /* queued: back to the message */
        }
        return;
    }
    if (ch == '<') { if (p_compose_len > 0) p_compose_txt[--p_compose_len] = 0; }
    else if (p_compose_len < (int)sizeof(p_compose_txt) - 1 && p_compose_len < 150) {
        p_compose_txt[p_compose_len++] = ch == '_' ? ' ' : ch;
        p_compose_txt[p_compose_len] = 0;
    }
    audio_play_xmb_click();
}

/* Keys in the reading and writing views (the list uses the normal submenu keys). */
static void xmb_sms_key(int pin) {
    if (xmb_sms_view == 0) {           /* list: search keyboard, TRIANGLE options, SELECT delete */
        if (xmb_sms_kbd) xmb_sms_search_key(pin);
        else if (pin == 5) xmb_sms_options();
        else if (pin == PSP_PIN_SELECT) { int n = xmb_sms_map_n(); if (sub_sel < n) xmb_sms_ask_delete(xmb_sms_map[sub_sel]); }
        return;
    }
    if (xmb_sms_view == 1) {
        if (pin == 92 || pin == 6) { xmb_sms_view = 0; audio_play_xmb_back(); }
        else if (pin == 167) { xmb_sms_reply(); audio_play_xmb_confirm(); }
        else if (pin == 5) xmb_sms_options();
        else if (pin == PSP_PIN_SELECT) xmb_sms_ask_delete(xmb_sms_idx);
        else if (pin == 82 && sub_sel + 1 < xmb_sms_map_n()) { xmb_sms_open(sub_sel + 1); audio_play_xmb_click(); }
        else if ((pin == 114 || pin == 168) && sub_sel > 0) { xmb_sms_open(sub_sel - 1); audio_play_xmb_click(); }
        return;
    }
    int len = p_strlen(xmb_sms_rows[xmb_sms_kr]);
    if (pin == 92 || pin == 6) { xmb_sms_view = 1; audio_play_xmb_back(); }
    else if (pin == 83) { xmb_sms_kc = (xmb_sms_kc + len - 1) % len; audio_play_xmb_click(); }
    else if (pin == 81) { xmb_sms_kc = (xmb_sms_kc + 1) % len; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168 || pin == 82) {
        xmb_sms_kr = (xmb_sms_kr + (pin == 82 ? 1 : 4)) % 5;
        int l2 = p_strlen(xmb_sms_rows[xmb_sms_kr]);
        if (xmb_sms_kc >= l2) xmb_sms_kc = l2 - 1;
        audio_play_xmb_click();
    } else if (pin == 167) xmb_sms_type(xmb_sms_rows[xmb_sms_kr][xmb_sms_kc]);
    else if (pin == 5) xmb_sms_type('<');               /* TRIANGLE: delete */
    else if (pin == PSP_PIN_START) xmb_sms_type('>');   /* START: send */
}

/* Touch in the Messaggi panel (landscape coordinates). 1 if handled. */
static int xmb_sms_touch(int lx, int ly) {
    if (xmb_sms_view == 0) {
        if (ly >= 162 && ly < 206) {                     /* search bar: keyboard on/off */
            xmb_sms_kbd = !xmb_sms_kbd;
            if (xmb_sms_kbd) { xmb_sms_kr = 1; xmb_sms_kc = 0; }
            audio_play_xmb_click();
            return 1;
        }
        if (xmb_sms_kbd && ly >= XMB_PB_KY && ly < XMB_PB_KY + 4 * XMB_PB_KH) {
            int r = (ly - XMB_PB_KY) / XMB_PB_KH, c = (lx - XMB_PB_KX) / XMB_PB_KW;
            if (r >= 0 && r < 4 && c >= 0 && c < p_strlen(xmb_pb_rows[r])) {
                xmb_sms_kr = r; xmb_sms_kc = c;
                xmb_sms_search_type(xmb_pb_rows[r][c]);
            }
            return 1;
        }
        int rows = xmb_sms_kbd ? 4 : 7, n = xmb_sms_map_n();
        if (ly >= 214 && ly < 214 + rows * 42 && n > 0) {
            int start = sub_sel >= rows ? sub_sel - rows + 1 : 0;
            int i = start + (ly - 214) / 42;
            if (i < n) { xmb_sms_open(i); audio_play_xmb_confirm(); }
            return 1;
        }
        return 0;
    }
    if (xmb_sms_view == 1) {
        if (ly >= 560) { xmb_sms_reply(); audio_play_xmb_confirm(); }
        return 1;
    }
    if (ly >= XMB_SMS_KY && ly < XMB_SMS_KY + 5 * XMB_SMS_KH) {
        int r = (ly - XMB_SMS_KY) / XMB_SMS_KH, c = (lx - XMB_SMS_KX) / xmb_sms_key_w(r);
        if (r >= 0 && r < 5 && c >= 0 && c < p_strlen(xmb_sms_rows[r])) {
            xmb_sms_kr = r; xmb_sms_kc = c;
            xmb_sms_type(xmb_sms_rows[r][c]);
        }
    }
    return 1;
}

static void xmb_render_sms(int px, int py, int pw, int ph) {
    const unified_theme_t *th = &themes[cur_theme];
    if (xmb_sms_view == 0) {
        int n = xmb_sms_map_n();
        fill_rect(frame_buf, px + 20, py + 66, pw - 40, 44, th->title_r, th->title_g, th->title_b, 220);
        draw_border(frame_buf, px + 20, py + 66, pw - 40, 44, xmb_sms_kbd ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 235);
        draw_text(frame_buf, px + 34, py + 80, p_msg_qlen ? p_msg_q : "CERCA NOME, NUMERO O TESTO", 2,
                  th->t_fg_r, th->t_fg_g, th->t_fg_b, p_msg_qlen ? 255 : 170);
        int rows = xmb_sms_kbd ? 4 : 7;
        if (n == 0) {
            draw_text(frame_buf, px + 34, py + 140, p_sms_rx_cnt ? "NESSUN MESSAGGIO TROVATO" : "NESSUN MESSAGGIO RICEVUTO",
                      2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
        } else {
            if (sub_sel >= n) sub_sel = n - 1;
            int start = sub_sel >= rows ? sub_sel - rows + 1 : 0;
            for (int vi = 0; vi < rows && start + vi < n; vi++) {
                int pos = start + vi, i = xmb_sms_map[pos];
                int y = py + 118 + vi * 42;
                if (pos == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 36, th->hi_r, th->hi_g, th->hi_b, 125);
                if (p_sms_rx_new[i]) fill_rect(frame_buf, px + 24, y, 10, 26, 60, 150, 255, 255);
                /* time right-aligned, name trimmed to the space left of it */
                int tw = p_strlen(p_sms_rx[i].time) * 12, tx = px + pw - 30 - tw;
                char nm[40];
                p_copy_fit(nm, p_sms_rx[i].peer, (tx - (px + 40) - 12) / 12, sizeof(nm));
                draw_text(frame_buf, px + 40, y + 4, nm, 2,
                          p_sms_rx_new[i] ? 140 : th->t_fg_r, p_sms_rx_new[i] ? 200 : th->t_fg_g, p_sms_rx_new[i] ? 255 : th->t_fg_b,
                          pos == sub_sel ? 255 : 210);
                draw_text(frame_buf, tx, y + 4, p_sms_rx[i].time, 2, th->acc_r, th->acc_g, th->acc_b, 225);
            }
        }
        if (xmb_sms_kbd) {
            for (int r = 0; r < 4; r++) {
                int len = p_strlen(xmb_pb_rows[r]);
                for (int c = 0; c < len; c++) {
                    int kx = XMB_PB_KX + c * XMB_PB_KW, ky = XMB_PB_KY + r * XMB_PB_KH;
                    char ch = xmb_pb_rows[r][c];
                    int wide = (ch == '!');
                    int kw = wide ? XMB_PB_KW * 2 - 6 : XMB_PB_KW - 6;
                    int sel = (r == xmb_sms_kr && c == xmb_sms_kc);
                    fill_rect(frame_buf, kx, ky, kw, XMB_PB_KH - 6,
                              sel ? th->hi_r : (wide ? 150 : th->title_r), sel ? th->hi_g : (wide ? 50 : th->title_g),
                              sel ? th->hi_b : (wide ? 55 : th->title_b), 235);
                    draw_border(frame_buf, kx, ky, kw, XMB_PB_KH - 6, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
                    const char *lab = ch == '!' ? "CHIUDI" : ch == '<' ? "DEL" : ch == '_' ? "SP" : (const char *)0;
                    char one[2] = { ch, 0 };
                    if (!lab) lab = one;
                    int tl = p_strlen(lab) * 12;
                    draw_text(frame_buf, kx + (kw - tl) / 2, ky + 14, lab, 2, 255, 255, 255, 255);
                }
            }
        }
        draw_text(frame_buf, px + 28, py + ph - 40,
                  xmb_sms_kbd ? "X:SCRIVI   O:CHIUDI TASTIERA" : "X:LEGGI   TRIANGOLO:OPZIONI   O:INDIETRO",
                  2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        return;
    }
    p_sms_t *m = &p_sms_rx[xmb_sms_idx];
    if (xmb_sms_view == 1) {
        draw_text(frame_buf, px + 28, py + 70, m->peer, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, px + 28, py + 110, m->num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
        draw_text(frame_buf, px + pw - 30 - p_strlen(m->time) * 12, py + 110, m->time, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 230);
        fill_rect(frame_buf, px + 24, py + 140, pw - 48, 2, th->acc_r, th->acc_g, th->acc_b, 160);
        int len = p_strlen(m->text);
        for (int ln = 0; ln < 8 && ln * 48 < len; ln++) {
            char line[50];
            int k = 0;
            while (k < 48 && m->text[ln * 48 + k]) { line[k] = m->text[ln * 48 + k]; k++; }
            line[k] = 0;
            draw_text(frame_buf, px + 28, py + 160 + ln * 32, line, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        }
        if (!p_str_eq(md_sms_status, "PRONTO"))
            draw_text(frame_buf, px + 28, py + ph - 72, md_sms_status, 2, 255, 220, 120, 255);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:RISPONDI  TRIANGOLO:OPZIONI  O:LISTA", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
        return;
    }
    /* writing the reply */
    draw_text(frame_buf, px + 28, py + 66, "A:", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, px + 64, py + 66, m->peer, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    fill_rect(frame_buf, px + 20, py + 92, pw - 40, 100, th->title_r, th->title_g, th->title_b, 230);
    draw_border(frame_buf, px + 20, py + 92, pw - 40, 100, 2, th->acc_r, th->acc_g, th->acc_b, 230);
    if (!p_compose_len)
        draw_text(frame_buf, px + 34, py + 104, "SCRIVI LA RISPOSTA...", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 160);
    for (int ln = 0; ln < 3 && ln * 48 < p_compose_len + 1; ln++) {
        char line[50];
        int k = 0;
        while (k < 48 && ln * 48 + k < p_compose_len) { line[k] = p_compose_txt[ln * 48 + k]; k++; }
        if (ln * 48 + k == p_compose_len && k < 48) line[k++] = '_';   /* cursor */
        line[k] = 0;
        if (p_compose_len) draw_text(frame_buf, px + 34, py + 104 + ln * 28, line, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    }
    for (int r = 0; r < 5; r++) {
        int len = p_strlen(xmb_sms_rows[r]), kw = xmb_sms_key_w(r);
        for (int c = 0; c < len; c++) {
            int kx = XMB_SMS_KX + c * kw, ky = XMB_SMS_KY + r * XMB_SMS_KH;
            char ch = xmb_sms_rows[r][c];
            int sel = (r == xmb_sms_kr && c == xmb_sms_kc);
            int special = (r == 4);
            fill_rect(frame_buf, kx, ky, kw - 6, XMB_SMS_KH - 6,
                      sel ? th->hi_r : (special ? 40 : th->title_r), sel ? th->hi_g : (special ? 90 : th->title_g),
                      sel ? th->hi_b : (special ? 150 : th->title_b), 235);
            draw_border(frame_buf, kx, ky, kw - 6, XMB_SMS_KH - 6, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
            const char *lab = ch == '_' ? "SPAZIO" : ch == '<' ? "CANC" : ch == '>' ? "INVIA" : ch == '!' ? "CHIUDI" : (const char *)0;
            char one[2] = { ch, 0 };
            if (!lab) lab = one;
            int tl = p_strlen(lab) * 12;
            draw_text(frame_buf, kx + (kw - 6 - tl) / 2, ky + 14, lab, 2, 255, 255, 255, 255);
        }
    }
    if (!p_str_eq(md_sms_status, "PRONTO"))
        draw_text(frame_buf, px + 28, py + ph - 72, md_sms_status, 2, 255, 220, 120, 255);
    draw_text(frame_buf, px + 28, py + ph - 40, "X:SCRIVI  TRIANGOLO:CANC  START:INVIA  O:CHIUDI", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
}

static int xmb_max_phone_sub(void) {
    if (cur_item == 5) { int n = xmb_sms_map_n(); return n > 0 ? n : 1; }
    if (cur_item == 1) { p_pb_rebuild_filter(); return p_pb_map_cnt > 0 ? p_pb_map_cnt : 1; }
    if (cur_item == 4) return spam_cnt > 0 ? spam_cnt : 1;
    if (cur_item == 2) {
        int tot = p_calls_missed_cnt + p_calls_rx_cnt + p_calls_tx_cnt;
        return tot > 0 ? tot : 1;
    }
    return 6; /* Stato SIM & Rete (+ Rubrica su SIM) */
}

static void xmb_open_wifi_password(int ap) {
    if (!wifi_sec_supported(wifi_aps[ap].sec)) {
        wifi_msg = "SICUREZZA NON SUPPORTATA DAL CHIP";
        return;
    }
    p_wifi_open_pass(wifi_aps[ap].ssid, wifi_aps[ap].sec, 0, "");
    xmb_wifi_edit = 1;
}

static void xmb_open_hidden_wifi(void) {
    p_wifi_open_pass("", WSEC_WPA2, 1, "");
    xmb_wifi_edit = 1;
}

/* XMB "Impostazioni IP" of a saved network: DHCP or static address, mask,
 * gateway and DNS typed on a D-pad number pad (right side of the panel). */
static wifi_ipcfg_t xmb_ipc;
static int xmb_ipc_static, xmb_ipc_row, xmb_ipc_pad, xmb_ipc_kr, xmb_ipc_kc;
static const char *xmb_ipc_msg = "";
static const char *const xmb_ipc_keys[5] = { "123", "456", "789", ".0<", "!" };

static char *xmb_ipc_field(int row) {
    return row == 1 ? xmb_ipc.ip : row == 2 ? xmb_ipc.mask : row == 3 ? xmb_ipc.gw : row == 4 ? xmb_ipc.dns : (char *)0;
}

static void xmb_ipcfg_open(int saved) {
    int i = wifi_ipcfg_find(wifi_saved[saved].ssid);
    if (i >= 0) { xmb_ipc = wifi_ipcfg[i]; xmb_ipc_static = 1; }
    else {
        xmb_ipc = (wifi_ipcfg_t){0};
        p_strcpy(xmb_ipc.ip, "192.168.1.50", sizeof(xmb_ipc.ip));
        p_strcpy(xmb_ipc.mask, "255.255.255.0", sizeof(xmb_ipc.mask));
        p_strcpy(xmb_ipc.gw, "192.168.1.1", sizeof(xmb_ipc.gw));
        p_strcpy(xmb_ipc.dns, "192.168.1.1", sizeof(xmb_ipc.dns));
        xmb_ipc_static = 0;
    }
    p_strcpy(xmb_ipc.ssid, wifi_saved[saved].ssid, sizeof(xmb_ipc.ssid));
    xmb_ipc_row = 0; xmb_ipc_pad = 0; xmb_ipc_msg = "";
    xmb_ipcfg_edit = 1;
}

static void xmb_ipcfg_save(void) {
    if (xmb_ipc_static) {
        if (!wifi_ip_valid(xmb_ipc.ip) || !wifi_ip_valid(xmb_ipc.mask) || !wifi_ip_valid(xmb_ipc.gw) ||
            (xmb_ipc.dns[0] && !wifi_ip_valid(xmb_ipc.dns))) {
            xmb_ipc_msg = "INDIRIZZO NON VALIDO (ES. 192.168.1.50)";
            audio_play_xmb_back();
            return;
        }
        wifi_ipcfg_set(xmb_ipc.ssid, &xmb_ipc);
    } else {
        wifi_ipcfg_set(xmb_ipc.ssid, (const wifi_ipcfg_t *)0);
    }
    xmb_ipcfg_edit = 0;
    audio_play_xmb_confirm();
    /* connected to this network: apply now */
    if (wifi_streq(wifi_cur_ssid, xmb_ipc.ssid) && (wifi_state == WST_CONNECTED || wifi_state == WST_DHCP))
        wifi_start_dhcp();
}

static void xmb_ipc_type(char ch) {
    char *f = xmb_ipc_field(xmb_ipc_row);
    if (ch == '!' || !f) { xmb_ipc_pad = 0; audio_play_xmb_confirm(); return; }
    int n = p_strlen(f);
    if (ch == '<') { if (n) f[n - 1] = 0; }
    else if (n < 15) { f[n] = ch; f[n + 1] = 0; }
    audio_play_xmb_click();
}

static void xmb_ipcfg_key(int pin) {
    if (xmb_ipc_pad) {
        int len = p_strlen(xmb_ipc_keys[xmb_ipc_kr]);
        if (pin == 92 || pin == 6) { xmb_ipc_pad = 0; audio_play_xmb_back(); }
        else if (pin == 83) { xmb_ipc_kc = (xmb_ipc_kc + len - 1) % len; audio_play_xmb_click(); }
        else if (pin == 81) { xmb_ipc_kc = (xmb_ipc_kc + 1) % len; audio_play_xmb_click(); }
        else if (pin == 82 || pin == 114 || pin == 168) {
            xmb_ipc_kr = (xmb_ipc_kr + (pin == 82 ? 1 : 4)) % 5;
            int l2 = p_strlen(xmb_ipc_keys[xmb_ipc_kr]);
            if (xmb_ipc_kc >= l2) xmb_ipc_kc = l2 - 1;
            audio_play_xmb_click();
        } else if (pin == 167) xmb_ipc_type(xmb_ipc_keys[xmb_ipc_kr][xmb_ipc_kc]);
        else if (pin == 5) xmb_ipc_type('<');
        return;
    }
    int rows = xmb_ipc_static ? 7 : 3;          /* DHCP: MODALITA, SALVA, ANNULLA */
    if (pin == 92 || pin == 6) { xmb_ipcfg_edit = 0; audio_play_xmb_back(); }
    else if (pin == 82) { xmb_ipc_row = (xmb_ipc_row + 1) % rows; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { xmb_ipc_row = (xmb_ipc_row + rows - 1) % rows; audio_play_xmb_click(); }
    else if (pin == 167) {
        int act = xmb_ipc_static ? xmb_ipc_row : (xmb_ipc_row == 0 ? 0 : xmb_ipc_row + 4);
        if (act == 0) { xmb_ipc_static = !xmb_ipc_static; xmb_ipc_row = 0; xmb_ipc_msg = ""; audio_play_xmb_click(); }
        else if (act <= 4) { xmb_ipc_pad = 1; xmb_ipc_kr = 0; xmb_ipc_kc = 0; audio_play_xmb_confirm(); }
        else if (act == 5) xmb_ipcfg_save();
        else { xmb_ipcfg_edit = 0; audio_play_xmb_back(); }
    }
}

static void xmb_ipcfg_touch(int x, int y) {
    if (xmb_ipc_pad && x >= 1030 && y >= 176 && y < 176 + 5 * 50) {
        int r = (y - 176) / 50, c = (x - 1030) / 64;
        if (c >= 0 && c < p_strlen(xmb_ipc_keys[r])) { xmb_ipc_kr = r; xmb_ipc_kc = c; xmb_ipc_type(xmb_ipc_keys[r][c]); }
        return;
    }
    int rows = xmb_ipc_static ? 7 : 3;
    if (x >= 630 && x < 1020 && y >= 170 && y < 170 + rows * 40) {
        xmb_ipc_row = (y - 170) / 40;
        xmb_ipcfg_key(167);
    }
}

static void xmb_render_ipcfg(int px, int py, int pw, int ph) {
    const unified_theme_t *th = &themes[cur_theme];
    draw_text_cs(frame_buf, px + 28, py + 70, xmb_ipc.ssid, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    const char *lab[7] = { "INDIRIZZO IP:", "IP:", "MASCHERA:", "GATEWAY:", "DNS:", "SALVA", "ANNULLA" };
    int rows = xmb_ipc_static ? 7 : 3;
    for (int r = 0; r < rows; r++) {
        int act = xmb_ipc_static ? r : (r == 0 ? 0 : r + 4);
        int y = py + 80 + r * 40 + 22;
        int sel = (r == xmb_ipc_row);
        if (sel) fill_rect(frame_buf, px + 20, y - 6, 380, 34, th->hi_r, th->hi_g, th->hi_b, xmb_ipc_pad ? 70 : 125);
        draw_text(frame_buf, px + 32, y, lab[act], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, sel ? 255 : 200);
        const char *v = act == 0 ? (xmb_ipc_static ? "STATICO" : "AUTOMATICO (DHCP)") : xmb_ipc_field(act);
        if (v) draw_text(frame_buf, px + (act == 0 ? 200 : 150), y, v, 2, th->acc_r, th->acc_g, th->acc_b, 255);
        if (sel && xmb_ipc_pad && act >= 1 && act <= 4)
            draw_text(frame_buf, px + 150 + p_strlen(v) * 12, y, "_", 2, 255, 255, 255, 255);
    }
    if (xmb_ipc_pad) {
        for (int r = 0; r < 5; r++) {
            int len = p_strlen(xmb_ipc_keys[r]);
            for (int c = 0; c < len; c++) {
                int kx = px + 420 + c * 64, ky = py + 80 + r * 50;
                int kw = r == 4 ? 186 : 58;
                int sel = (r == xmb_ipc_kr && c == xmb_ipc_kc);
                fill_rect(frame_buf, kx, ky, kw, 44, sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, 235);
                draw_border(frame_buf, kx, ky, kw, 44, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
                char ch = xmb_ipc_keys[r][c];
                const char *l = ch == '<' ? "DEL" : ch == '!' ? "FATTO" : (const char *)0;
                char one[2] = { ch, 0 };
                if (!l) l = one;
                draw_text(frame_buf, kx + (kw - p_strlen(l) * 12) / 2, ky + 14, l, 2, 255, 255, 255, 255);
            }
        }
    }
    if (xmb_ipc_msg[0]) draw_text(frame_buf, px + 28, py + ph - 72, xmb_ipc_msg, 2, 255, 200, 120, 255);
    draw_text(frame_buf, px + 28, py + ph - 40,
              xmb_ipc_pad ? "X:SCRIVI  TRIANGOLO:CANC  O:FATTO" : "X:CAMBIA / MODIFICA   O:INDIETRO",
              2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
}

static void xmb_edit_saved_wifi(void) {
    int saved = xmb_saved_network;
    xmb_saved_network = -1;
    if (saved < 0 || saved >= wifi_saved_cnt) return;
    if (xmb_saved_action == 0) {
        if (!wifi_enabled) wifi_set_enabled(1);
        wifi_connect_saved(saved);
    } else if (xmb_saved_action == 1) {
        p_wifi_open_pass(wifi_saved[saved].ssid, wifi_saved[saved].sec,
                         wifi_saved[saved].hidden, wifi_saved[saved].pass);
        xmb_wifi_edit = 1;
    } else if (xmb_saved_action == 3) {
        xmb_ipcfg_open(saved);
    } else if (gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "DIMENTICARE LA RETE?",
                         wifi_saved[saved].ssid, "DIMENTICA", "ANNULLA", 1) == 0) {
        wifi_forget(saved);
        if (sub_sel >= XMB_NET_BASE + wifi_saved_cnt + (wifi_enabled ? wifi_ap_cnt : 0))
            sub_sel = XMB_NET_BASE - 1;
    }
}

static void xmb_render_wifi_password(int px, int py) {
    const unified_theme_t *th = &themes[cur_theme];
    char shown[42];
    int first = p_wpass_len > 40 ? p_wpass_len - 40 : 0;
    for (int i = first; i < p_wpass_len; ++i)
        shown[i - first] = p_wpass_show ? p_wpass_txt[i] : '*';
    shown[p_wpass_len - first] = 0;
    if (p_wpass_hidden)
        draw_text(frame_buf, px + 28, py + 55, p_wpass_field ? "PASSWORD (SELECT:SSID)" : "SSID (SELECT:PASSWORD)",
                  2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text_cs(frame_buf, px + 28, py + 80, p_wpass_ssid, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text_cs(frame_buf, px + 28, py + 110, shown, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, px + 28, py + 163, wifi_sec_names[p_wpass_sec], 2, th->acc_r, th->acc_g, th->acc_b, 235);
    draw_text(frame_buf, px + 28, py + 140, p_wpass_err, 2, 255, 120, 110, 255);
    for (int row = 0; row < 5; ++row) {
        int count = row == 4 ? 5 : p_wkbd_row_len(row);
        for (int col = 0; col < count; ++col) {
            int x = px + 26 + col * (row == 4 ? 110 : 54);
            int y = py + 180 + row * 50;
            int selected = p_wpass_key == row * 10 + col;
            char key[2] = {row == 4 ? 0 : p_wkbd[p_wpass_layer][row][col], 0};
            draw_text_cs(frame_buf, x, y, row == 4 ? p_wfn[col] : key, 2,
                         selected ? th->acc_r : th->txt_r,
                         selected ? th->acc_g : th->txt_g,
                         selected ? th->acc_b : th->txt_b, selected ? 255 : 170);
            if (selected) fill_rect(frame_buf, x, y + 18, 12, 2, th->acc_r, th->acc_g, th->acc_b, 255);
        }
    }
    draw_text(frame_buf, px + 28, py + 467, "CONNETTI (START)", 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, px + 300, py + 467, "ANNULLA (O)", 2, th->txt_r, th->txt_g, th->txt_b, 235);
}

static void xmb_wifi_password_touch(int x, int y, int px, int py) {
    x -= px;
    y -= py;
    if (x < 26 || x >= 576) return;
    if (p_wpass_hidden && y >= 55 && y < 133) {
        p_wpass_field = y >= 105;
    } else if (p_wpass_hidden && y >= 155 && y < 180) {
        p_wpass_sec = (p_wpass_sec + 1) % WSEC_NUM;
    } else if (y >= 180 && y < 430) {
        int row = (y - 180) / 50;
        int col = (x - 26) / (row == 4 ? 110 : 54);
        if (col < (row == 4 ? 5 : p_wkbd_row_len(row))) {
            p_wpass_key = row * 10 + col;
            p_wpass_press(p_wpass_key);
        }
    } else if (y >= 448 && y < 510) {
        p_wpass_key_input(x < 290 ? 11 : 92);
        if (p_screen != PS_WIFI_PASS) xmb_wifi_edit = 0;
    }
}

static void xmb_render_phone_sub(int px, int py, int pw, int ph) {
    const unified_theme_t *th = &themes[cur_theme];
    if (cur_item == 1) {
        p_pb_rebuild_filter();
        /* search bar (shared with the phone's Rubrica) */
        fill_rect(frame_buf, px + 20, py + 66, pw - 40, 44, th->title_r, th->title_g, th->title_b, 220);
        draw_border(frame_buf, px + 20, py + 66, pw - 40, 44, xmb_pb_kbd ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 235);
        draw_text(frame_buf, px + 34, py + 80, p_pb_qlen ? p_pb_query : "CERCA NOME O NUMERO (TOCCA O TRIANGOLO)", 2,
                  th->t_fg_r, th->t_fg_g, th->t_fg_b, p_pb_qlen ? 255 : 170);
        int rows = xmb_pb_kbd ? 4 : 7;
        if (p_pb_map_cnt == 0) {
            draw_text(frame_buf, px + 34, py + 140, p_contacts_cnt ? "NESSUN CONTATTO TROVATO" : "NESSUN CONTATTO IN RUBRICA",
                      2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
        } else {
            int start = sub_sel >= rows ? sub_sel - rows + 1 : 0;
            for (int vi = 0; vi < rows && start + vi < p_pb_map_cnt; vi++) {
                int i = start + vi, ci = p_pb_map[i];
                int y = py + 118 + vi * 42;
                if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 38, th->hi_r, th->hi_g, th->hi_b, 125);
                draw_text(frame_buf, px + 34, y + 4, p_contacts[ci].name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 210);
                draw_text(frame_buf, px + pw - 210, y + 4, p_contacts[ci].num, 2, th->acc_r, th->acc_g, th->acc_b, 235);
            }
        }
        if (xmb_pb_kbd) {
            for (int r = 0; r < 4; r++) {
                int len = p_strlen(xmb_pb_rows[r]);
                for (int c = 0; c < len; c++) {
                    int kx = XMB_PB_KX + c * XMB_PB_KW, ky = XMB_PB_KY + r * XMB_PB_KH;
                    char ch = xmb_pb_rows[r][c];
                    int wide = (ch == '!');
                    int kw = wide ? XMB_PB_KW * 2 - 6 : XMB_PB_KW - 6;
                    int sel = (r == xmb_pb_kr && c == xmb_pb_kc);
                    fill_rect(frame_buf, kx, ky, kw, XMB_PB_KH - 6,
                              sel ? th->hi_r : (wide ? 150 : th->title_r), sel ? th->hi_g : (wide ? 50 : th->title_g),
                              sel ? th->hi_b : (wide ? 55 : th->title_b), 235);
                    draw_border(frame_buf, kx, ky, kw, XMB_PB_KH - 6, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
                    const char *lab = ch == '!' ? "CHIUDI" : ch == '<' ? "DEL" : ch == '_' ? "SP" : (const char *)0;
                    char one[2] = { ch, 0 };
                    if (!lab) lab = one;
                    int tl = p_strlen(lab) * 12;
                    draw_text(frame_buf, kx + (kw - tl) / 2, ky + 14, lab, 2, 255, 255, 255, 255);
                }
            }
        }
        draw_text(frame_buf, px + 28, py + ph - 40,
                  xmb_pb_kbd ? "X:SCRIVI   O:CHIUDI TASTIERA" :
                  md_in_call ? "X:RIAGGANCIA   O:INDIETRO" : "X:CHIAMA   TRIANGOLO:OPZIONI   O:INDIETRO",
                  2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_item == 2) {
        int tot = p_calls_missed_cnt + p_calls_rx_cnt + p_calls_tx_cnt;
        if (tot == 0) {
            draw_text(frame_buf, px + 34, py + 120, "NESSUNA CHIAMATA RECENTE", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
        } else {
            int start = sub_sel >= 7 ? sub_sel - 6 : 0;
            for (int vi = 0; vi < 7 && start + vi < tot; vi++) {
                int idx = start + vi;
                p_call_entry_t *e;
                const char *tag;
                if (idx < p_calls_missed_cnt) { e = &p_calls_missed[idx]; tag = "PERSA"; }
                else if (idx < p_calls_missed_cnt + p_calls_rx_cnt) { e = &p_calls_rx[idx - p_calls_missed_cnt]; tag = "RIC."; }
                else { e = &p_calls_tx[idx - p_calls_missed_cnt - p_calls_rx_cnt]; tag = "INV."; }
                int y = py + 74 + vi * 44;
                if (idx == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 38, th->hi_r, th->hi_g, th->hi_b, 125);
                draw_text(frame_buf, px + 34, y + 4, e->name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, idx == sub_sel ? 255 : 210);
                draw_text(frame_buf, px + pw - 210, y + 4, tag, 2, tag[0] == 'P' ? 255 : th->acc_r, tag[0] == 'P' ? 95 : th->acc_g, tag[0] == 'P' ? 95 : th->acc_b, 245);
                draw_text(frame_buf, px + pw - 110, y + 4, e->time, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 215);
            }
        }
        draw_text(frame_buf, px + 28, py + ph - 40, md_in_call ? "X:RIAGGANCIA   O:INDIETRO" : "X:RICHIAMA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else if (cur_item == 5) {
        xmb_render_sms(px, py, pw, ph);
    } else if (cur_item == 4) {
        if (spam_cnt == 0) {
            draw_text(frame_buf, px + 34, py + 120, "NESSUN NUMERO IN LISTA SPAM", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
        } else {
            int start = sub_sel >= 7 ? sub_sel - 6 : 0;
            for (int vi = 0; vi < 7 && start + vi < spam_cnt; vi++) {
                int i = start + vi;
                int y = py + 74 + vi * 44;
                if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 38, th->hi_r, th->hi_g, th->hi_b, 125);
                draw_text(frame_buf, px + 34, y + 4, spam_num[i], 2, 255, 150, 150, i == sub_sel ? 255 : 210);
            }
        }
        draw_text(frame_buf, px + 28, py + ph - 72, spam_online ? "CONTROLLO ONLINE: ATTIVO" : "CONTROLLO ONLINE: SPENTO",
                  2, th->acc_r, th->acc_g, th->acc_b, 230);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:RIMUOVI DALLA LISTA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    } else {
        const char *lbl[6] = { "GESTIONE DUAL SIM", "RETE (2G / 3G)", "BANDE RADIO", "MODALITA AEREO", "AUDIO VIVAVOCE", "RUBRICA SU SIM" };
        const char *val[6] = { md_sim_mode_str(), md_rat_str(), md_band_str(), opt_airplane ? "ON" : "OFF", audio_spk_on ? "ON" : "OFF", sim_pb_status() };
        for (int i = 0; i < 6; i++) {
            int y = py + 78 + i * 52;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 44, th->hi_r, th->hi_g, th->hi_b, 125);
            draw_text(frame_buf, px + 34, y + 4, lbl[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 205);
            draw_text(frame_buf, px + pw - 240, y + 4, val[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
        }
        draw_text(frame_buf, px + 28, py + 410, md_sim_operator_label(0), 2, 140, 245, 175, 240);
        if (launch_msg && launch_msg[0]) draw_text(frame_buf, px + 28, py + 450, launch_msg, 2, 255, 220, 120, 255);
        draw_text(frame_buf, px + 300, py + 410, md_sim_state_str(md_sim_state[0]), 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    }
}

static void xmb_confirm_phone_sub(void) {
    if (cur_item == 1) {
        if (md_in_call) { md_hangup(); return; }
        p_pb_rebuild_filter();
        if (sub_sel >= 0 && sub_sel < p_pb_map_cnt) {
            int ci = p_pb_map[sub_sel];
            int saved = is_portrait;
            p_start_call(p_contacts[ci].name, p_contacts[ci].num);
            is_portrait = saved; /* stay in XMB while calling! */
        }
    } else if (cur_item == 2) {
        if (md_in_call) { md_hangup(); return; }
        int idx = sub_sel;
        p_call_entry_t *e = (p_call_entry_t *)0;
        if (idx < p_calls_missed_cnt) e = &p_calls_missed[idx];
        else if (idx < p_calls_missed_cnt + p_calls_rx_cnt) e = &p_calls_rx[idx - p_calls_missed_cnt];
        else if (idx < p_calls_missed_cnt + p_calls_rx_cnt + p_calls_tx_cnt) e = &p_calls_tx[idx - p_calls_missed_cnt - p_calls_rx_cnt];
        if (e) {
            int saved = is_portrait;
            p_start_call(e->name, e->num);
            is_portrait = saved; /* stay in XMB while calling! */
        }
    } else if (cur_item == 5) {
        xmb_sms_open(sub_sel);
    } else if (cur_item == 4) {
        if (sub_sel >= 0 && sub_sel < spam_cnt &&
            gs_dialog(g_fbfd, g_fb, (const uint16_t *)0, "RIMUOVERE DALLA LISTA SPAM?",
                      spam_num[sub_sel], "SI, RIMUOVI", "ANNULLA", 1) == 0) {
            spam_remove(sub_sel);
            if (sub_sel >= spam_cnt && sub_sel > 0) sub_sel--;
            audio_play_xmb_confirm();
        }
    } else {
        if (sub_sel == 0) md_cycle_sim_mode();
        else if (sub_sel == 1) { md_rat_mode = (md_rat_mode + 1) % 3; md_apply_rat(); }
        else if (sub_sel == 2) { md_band_preset = (md_band_preset + 1) % 4; md_apply_bands(); }
        else if (sub_sel == 3) { md_set_airplane(!opt_airplane); }
        else if (sub_sel == 4) { md_call_toggle_speaker(); }
        else if (sub_sel == 5) { sim_pb_copy_ui(); }
    }
}

#endif
