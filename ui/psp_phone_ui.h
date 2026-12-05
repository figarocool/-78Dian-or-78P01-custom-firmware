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
    PS_SECURITY_INPUT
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
#define P_CONTACTS_MAX 32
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

static const char *p_contact_find_by_num(const char *num) {
    if (!num || !num[0]) return "";
    for (int i = 0; i < p_contacts_cnt; i++) {
        if (p_str_eq(p_contacts[i].num, num)) return p_contacts[i].name;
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

static void p_save_contacts(void) {
    static p_contacts_store_t st;
    st.magic = 0x50434E54u; /* "PCNT" */
    st.count = p_contacts_cnt;
    for (int i = 0; i < P_CONTACTS_MAX; i++) st.list[i] = p_contacts[i];
    int fd = (int)sc3(5, (long)"/persist/contacts.bin", 01101, 0644);
    if (fd >= 0) { sc3(4, fd, (long)&st, sizeof(st)); sc1(6, fd); }
}

static void p_load_contacts(void) {
    static p_contacts_store_t st;
    int fd = (int)sc3(5, (long)"/persist/contacts.bin", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&st, sizeof(st));
    sc1(6, fd);
    if (n == (long)sizeof(st) && st.magic == 0x50434E54u && st.count >= 0 && st.count <= P_CONTACTS_MAX) {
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
static p_call_entry_t p_calls_rx[12] = {
    {"STEFANO",  "3331234567", "14:20"},
    {"CASA",     "02123456",   "11:05"},
};
static int p_calls_rx_cnt = 2;
static p_call_entry_t p_calls_missed[12];
static int p_calls_missed_cnt = 0;
static p_call_entry_t p_calls_tx[12] = {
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

static void p_save_calls_and_sms(void);

static void p_open_imei_restore(int sim);

static void p_log_call_rx(const char *num) {
    const char *n = (num && num[0]) ? num : "SCONOSCIUTO";
    const char *cname = p_contact_find_by_num(n);
    if (p_calls_rx_cnt < 12) p_calls_rx_cnt++;
    for (int i = p_calls_rx_cnt - 1; i > 0; i--) p_calls_rx[i] = p_calls_rx[i - 1];
    p_strcpy(p_calls_rx[0].name, cname[0] ? cname : n, sizeof(p_calls_rx[0].name));
    p_strcpy(p_calls_rx[0].num,  n, sizeof(p_calls_rx[0].num));
    p_fmt_now(p_calls_rx[0].time);
    p_save_calls_and_sms();
}

static void p_log_call_missed(const char *num) {
    const char *n = (num && num[0]) ? num : "SCONOSCIUTO";
    const char *cname = p_contact_find_by_num(n);
    if (p_calls_missed_cnt < 12) p_calls_missed_cnt++;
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
    hw_vibrate_pulse(30);
    audio_play_xmb_confirm();
}

static void p_start_call(const char *name, const char *num) {
    /* Secret MediaTek Engineer Mode dialer code (*#*#3646633#*#*) -> IMEI restore */
    if (num) {
        const char *code = "*#*#3646633#*#*";
        int eq = 1;
        for (int i = 0; code[i] || num[i]; i++) if (code[i] != num[i]) { eq = 0; break; }
        if (eq) { p_open_imei_restore(0); audio_play_xmb_confirm(); return; }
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
    if (p_calls_tx_cnt < 12) p_calls_tx_cnt++;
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
    char text[96];
} p_sms_t;

static int p_msg_tab = 0;         /* 0=RICEVUTI, 1=INVIATI, 2=NUOVO */
static int p_msg_sel = 0;
static int p_msg_read_sent = 0;
static p_sms_t p_sms_rx[12] = {
    {"PSP PHONE", "112", "15:00", "BENVENUTO SU PSP PHONE OS! WI-FI E USB PRONTI."},
    {"STEFANO",   "3331234567", "14:15", "CIAO! CI SENTIAMO PIU TARDI SU PSP PHONE."},
};
static int p_sms_rx_cnt = 2;
static p_sms_t p_sms_tx[12] = {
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
    p_call_entry_t calls_rx[12];
    p_call_entry_t calls_tx[12];
    p_sms_t sms_rx[12];
    p_sms_t sms_tx[12];
} p_comms_store_t;

static void p_save_calls_and_sms(void) {
    static p_comms_store_t st;
    st.magic = 0x50534D53u; /* "PSMS" */
    st.calls_rx_cnt = p_calls_rx_cnt;
    st.calls_tx_cnt = p_calls_tx_cnt;
    st.sms_rx_cnt   = p_sms_rx_cnt;
    st.sms_tx_cnt   = p_sms_tx_cnt;
    for (int i = 0; i < 12; i++) {
        st.calls_rx[i] = p_calls_rx[i];
        st.calls_tx[i] = p_calls_tx[i];
        st.sms_rx[i]   = p_sms_rx[i];
        st.sms_tx[i]   = p_sms_tx[i];
    }
    int fd = (int)sc3(5, (long)"/persist/comms.bin", 01101, 0644);
    if (fd >= 0) {
        sc3(4, fd, (long)&st, sizeof(st));
        sc1(6, fd);
    }
    int fd2 = (int)sc3(5, (long)"/persist/missed.bin", 01101, 0644);
    if (fd2 >= 0) {
        sc3(4, fd2, (long)&p_calls_missed_cnt, sizeof(p_calls_missed_cnt));
        sc3(4, fd2, (long)p_calls_missed, sizeof(p_calls_missed));
        sc1(6, fd2);
    }
}

static void p_load_calls_and_sms(void) {
    static p_comms_store_t st;
    p_load_contacts();
    p_pb_rebuild_filter();
    int fd2 = (int)sc3(5, (long)"/persist/missed.bin", 0, 0);
    if (fd2 >= 0) {
        int mc = 0;
        if (sc3(3, fd2, (long)&mc, sizeof(mc)) == (long)sizeof(mc) && mc >= 0 && mc <= 12) {
            p_calls_missed_cnt = mc;
            sc3(3, fd2, (long)p_calls_missed, sizeof(p_calls_missed));
        }
        sc1(6, fd2);
    }
    int fd = (int)sc3(5, (long)"/persist/comms.bin", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)&st, sizeof(st));
    sc1(6, fd);
    if (n == (long)sizeof(st) && st.magic == 0x50534D53u) {
        if (st.calls_rx_cnt >= 0 && st.calls_rx_cnt <= 12) p_calls_rx_cnt = st.calls_rx_cnt;
        if (st.calls_tx_cnt >= 0 && st.calls_tx_cnt <= 12) p_calls_tx_cnt = st.calls_tx_cnt;
        if (st.sms_rx_cnt >= 0 && st.sms_rx_cnt <= 12)     p_sms_rx_cnt   = st.sms_rx_cnt;
        if (st.sms_tx_cnt >= 0 && st.sms_tx_cnt <= 12)     p_sms_tx_cnt   = st.sms_tx_cnt;
        for (int i = 0; i < 12; i++) {
            p_calls_rx[i] = st.calls_rx[i];
            p_calls_tx[i] = st.calls_tx[i];
            p_sms_rx[i]   = st.sms_rx[i];
            p_sms_tx[i]   = st.sms_tx[i];
        }
    }
}

static void p_send_composed_sms(void) {
    if (p_compose_len <= 0) return;
    if (p_sms_tx_cnt < 12) p_sms_tx_cnt++;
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

static void p_fm_action_menu(void) {
    static const char *const labels[]={"COPIA","SPOSTA","INCOLLA QUI","ELIMINA","ANNULLA"};
    int selected=0,old[6]={0};const int pins[]={114,82,83,81,167,92};
    for(int i=0;i<6;i++)old[i]=gs_pressed(pins[i]);
    for(;;){fill_rect(frame_buf,0,0,PW,PH,0,0,0,145);int x=70,y=330;
        fill_rect(frame_buf,x,y,PW-140,520,14,30,58,250);draw_border(frame_buf,x,y,PW-140,520,3,120,210,255,255);
        draw_text(frame_buf,x+24,y+18,"GESTIONE FILE",3,255,255,255,255);
        for(int i=0;i<5;i++){int yy=y+92+i*78;if(i==selected)fill_rect(frame_buf,x+12,yy-5,PW-164,64,40,120,210,240);draw_text(frame_buf,x+34,yy+8,labels[i],3,255,255,255,255);}
        blit_fb(g_fbfd,g_fb);int hit=-1;
        while(hit<0){for(int i=0;i<6;i++){int v=gs_pressed(pins[i]);if(v&&!old[i])hit=pins[i];old[i]=v;}wdt_disarm_and_kick();sleep_ms(12);}
        if(hit==114||hit==83)selected=(selected+4)%5;else if(hit==82||hit==81)selected=(selected+1)%5;
        else if(hit==92)return;else if(hit==167){if(selected<4)p_fm_action(selected);return;}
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
    pcm_close();
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/bin/psp_media", mode, path, (const char *)0 };
        const char *envp[] = { (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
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
    "TEMI", "BROWSER", "GIOCHI PSP",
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
    if (md_in_call) {
        fill_rect(frame_buf, 48, 272, PW - 96, 40, 26, 148, 72, 245);
        draw_border(frame_buf, 48, 272, PW - 96, 40, 2, 160, 255, 190, 255);
        draw_text(frame_buf, 118, 284, "IN CHIAMATA - TOCCA PER TORNARE", 2, 255, 255, 255, 255);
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

static void p_render_menu12(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("", "APRI", "INDIETRO", tick);

    fill_rect(frame_buf, 36, 74, PW - 72, 68, th->title_r, th->title_g, th->title_b, 155);
    draw_border(frame_buf, 36, 74, PW - 72, 68, 2, th->acc_r, th->acc_g, th->acc_b, 195);
    draw_text(frame_buf, 64, 96, p_menu12_names[p_menu_sel], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, PW - 210, 100, "LAUNCHER 3D", 2, th->acc_r, th->acc_g, th->acc_b, 210);

    for (int i = 0; i < 13; i++) {
        int col = i % 3, row = i / 3;
        int cx = 132 + col * 228;
        int cy = 240 + row * 190;
        int sel = (i == p_menu_sel);
        if (sel) {
            draw_circle(frame_buf, cx, cy, 78, 78, th->acc_r, th->acc_g, th->acc_b, 48);
            draw_circle(frame_buf, cx, cy, 60, 60, 255, 255, 255, 36);
        }
        if (i < 12) {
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

        int ln = p_strlen(p_menu12_names[i]);
        if (sel) fill_rect(frame_buf, cx - ln * 6 - 14, cy + 56, ln * 12 + 28, 30, th->hi_r, th->hi_g, th->hi_b, 190);
        draw_text(frame_buf, cx - ln * 6, cy + 64, p_menu12_names[i], 2,
                  sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
    }
}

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
    if (md_in_call) {
        fill_rect(frame_buf, 28, 126, PW - 56, 36, 26, 148, 72, 240);
        draw_text(frame_buf, 118, 136, "IN CHIAMATA - TOCCA PER TORNARE", 2, 255, 255, 255, 255);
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
            for (int i = 0; i < cnt && i < 8; i++) {
                int y = 216 + i * 114;
                int sel = (i == p_call_sel);
                int known = p_contact_find_by_num(arr[i].num)[0] != 0;
                fill_rect(frame_buf, 28, y, PW - 56, 100,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
                draw_border(frame_buf, 28, y, PW - 56, 100, sel ? 3 : 1,
                            p_call_tab == 2 ? 240 : th->acc_r, p_call_tab == 2 ? 90 : th->acc_g, p_call_tab == 2 ? 90 : th->acc_b, 210);
                draw_text(frame_buf, 50, y + 18, arr[i].name, 3,
                          sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
                draw_text(frame_buf, 50, y + 60, arr[i].num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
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

    /* Big touch Answer / Reject buttons */
    fill_rect(frame_buf, 52, 740, 290, 140, 32, 168, 76, 245);
    draw_border(frame_buf, 52, 740, 290, 140, 3, 175, 255, 195, 255);
    draw_text(frame_buf, 118, 796, "RISPONDI", 3, 255, 255, 255, 255);

    fill_rect(frame_buf, PW - 342, 740, 290, 140, 195, 42, 48, 245);
    draw_border(frame_buf, PW - 342, 740, 290, 140, 3, 255, 175, 175, 255);
    draw_text(frame_buf, PW - 264, 796, "RIFIUTA", 3, 255, 255, 255, 255);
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
        draw_text(frame_buf, 84, 260, "IN CHIAMATA", 3, 120, 255, 160, 255);
        draw_text(frame_buf, PW - 190, 260, tbuf, 3, 255, 235, 130, 255);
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
    fill_rect(frame_buf, 50, 710, 290, 96, th->hi_r, th->hi_g, th->hi_b, 225);
    draw_border(frame_buf, 50, 710, 290, 96, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, 122, 746, "RUBRICA", 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);

    fill_rect(frame_buf, PW - 340, 710, 290, 96, th->hi_r, th->hi_g, th->hi_b, 225);
    draw_border(frame_buf, PW - 340, 710, 290, 96, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, PW - 270, 746, "VAI A XMB", 3, th->hi_fg_r, th->hi_fg_g, th->hi_fg_b, 255);

    /* Big red hangup button */
    fill_rect(frame_buf, 140, 860, PW - 280, 100, 195, 42, 48, 245);
    draw_border(frame_buf, 140, 860, PW - 280, 100, 3, 255, 175, 175, 255);
    draw_text(frame_buf, 222, 896, "TERMINA CHIAMATA", 3, 255, 255, 255, 255);
}

/* Full Messages screen: RICEVUTI | INVIATI | NUOVO (with Contacts Picker + QWERTY) */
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
        if (cnt == 0) {
            fill_rect(frame_buf, 36, 260, PW - 72, 160, th->title_r, th->title_g, th->title_b, 185);
            draw_text(frame_buf, 96, 326, "NESSUN MESSAGGIO", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        } else {
            for (int i = 0; i < cnt && i < 7; i++) {
                int y = 216 + i * 124;
                int sel = (i == p_msg_sel);
                fill_rect(frame_buf, 28, y, PW - 56, 110,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 180);
                draw_border(frame_buf, 28, y, PW - 56, 110, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
                draw_text(frame_buf, 48, y + 14, arr[i].peer, 3,
                          sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
                draw_text(frame_buf, PW - 124, y + 18, arr[i].time, 2, th->acc_r, th->acc_g, th->acc_b, 235);
                char prev[32];
                p_strcpy(prev, arr[i].text, 30);
                draw_text(frame_buf, 48, y + 64, prev, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
            }
        }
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
        p_sms_t *m = &arr[p_msg_sel];
        fill_rect(frame_buf, 32, 160, PW - 64, 560, th->title_r, th->title_g, th->title_b, 225);
        draw_border(frame_buf, 32, 160, PW - 64, 560, 2, th->acc_r, th->acc_g, th->acc_b, 235);
        draw_text(frame_buf, 56, 192, m->peer, 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, 56, 248, m->num, 2, th->acc_r, th->acc_g, th->acc_b, 245);
        draw_text(frame_buf, PW - 160, 248, m->time, 2, th->txt_r, th->txt_g, th->txt_b, 230);
        fill_rect(frame_buf, 56, 290, PW - 112, 2, th->acc_r, th->acc_g, th->acc_b, 160);
        /* Wrap text into 3 lines of 24 chars */
        int len = p_strlen(m->text);
        for (int ln = 0; ln < 4 && ln * 24 < len; ln++) {
            char line[26];
            int k = 0;
            while (k < 24 && m->text[ln * 24 + k]) { line[k] = m->text[ln * 24 + k]; k++; }
            line[k] = 0;
            draw_text(frame_buf, 56, 326 + ln * 56, line, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        }
    }
}

static int hw_torch_mode = 0; /* 0=OFF, 1=TORCIA, 2=FLASH */
static void hw_torch_cycle(void) {
    hw_torch_mode = (hw_torch_mode + 1) % 3;
    int fd = (int)sc3(5, (long)"/sys/class/misc/mt6592_flash/torch", 1 /* O_WRONLY */, 0);
    if (fd >= 0) {
        char c[2] = { (char)('0' + hw_torch_mode), '\n' };
        sc3(4, fd, (long)c, 2);
        sc1(6, fd);
    }
}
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

static void hw_gps_toggle(void) {
    if (hw_gps_pid > 0 || hw_gps_fd >= 0) {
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
        sc4(114, pid, (long)&st, 0, 0); /* wait4 */
        restore_display_after_game();
        init_gpio_baseline();
    }
}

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
        return 5;
    } else if (tab == 2) {
        labels[0] = "BLUETOOTH";        vals[0] = bt_enabled ? "ATTIVO" : "DISATTIVATO";
        labels[1] = "DISPOSITIVI BT";   vals[1] = bt_state_str();
        labels[2] = "VISIBILITA";       vals[2] = bt_discoverable ? "VISIBILE" : "NASCOSTO";
        labels[3] = "CERCA ORA";        vals[3] = bt_msg;
        labels[4] = "GPS SATELLITARE";  vals[4] = hw_gps_str();
        labels[5] = "MAPPE OFFLINE"; vals[5] = "NAVIT (OPENSTREETMAP)";
        return 6;
    } else if (tab == 3) {
        static const char *const vstr[8] = {"0 (MIN)","1","2","3","4","5","6 (ALTO)","7 (MAX)"};
        labels[0] = "PROFILO AUDIO";    vals[0] = p_profiles[p_profile];
        labels[1] = "VOLUME HW";        vals[1] = vstr[audio_vol & 7];
        labels[2] = "USCITA AUDIO";     vals[2] = audio_spk_on ? "SPEAKER" : "CUFFIE";
        labels[3] = "VIBRAZIONE HW";    vals[3] = opt_vibrate ? "ON" : "OFF";
        labels[4] = "TONI TASTI";       vals[4] = opt_tones ? "ON" : "OFF";
        labels[5] = "TEST AUDIO";       vals[5] = audio_dma_running ? "SUONA (IN CORSO)" : "SUONA";
        return 6;
    } else if (tab == 4) {
        static const char *const bstr[5] = {"20%","40%","60%","80%","100%"};
        labels[0] = "TEMA UNIFICATO";   vals[0] = themes[cur_theme].name;
        labels[1] = "SFONDO TELEFONO";  vals[1] = p_wp_names[p_wallpaper];
        labels[2] = "LUMINOSITA LCD";   vals[2] = bstr[hw_bls_level % 5];
        labels[3] = "SALVASCHERMO";     vals[3] = screensaver_labels[opt_screensaver];
        labels[4] = "SBLOCCO CON TASTI"; vals[4] = opt_key_unlock ? "SI (TASTI + TOUCH)" : "NO (SOLO TOUCH)";
        labels[5] = "FOTOCAMERA";       vals[5] = "APRI (OV8858)";
        labels[6] = "TORCIA LED";       vals[6] = hw_torch_str();
        labels[7] = "APRI TEMI";        vals[7] = "13 TEMI";
        return 8;
    } else if (tab == 5) {
        labels[0] = "GESTIONE DUAL SIM"; vals[0] = md_sim_mode_str();
        labels[1] = "RETE (2G / 3G)";    vals[1] = md_rat_str();
        labels[2] = "BANDE RADIO";       vals[2] = md_band_str();
        labels[3] = "DATI MOBILI GPRS";  vals[3] = md_gprs_str();
        labels[4] = "MODALITA AEREO";    vals[4] = opt_airplane ? "ON" : "OFF";
        labels[5] = "RUBRICA";           vals[5] = "APRI";
        labels[6] = "SICUREZZA / ANTIFURTO"; vals[6] = sec_store.theft_enabled ? "ANTIFURTO ATTIVO" : (sec_store.lock_enabled ? "PIN ATTIVO" : "CONFIGURA PIN");
        return 7;
    } else if (tab == 6) {
        labels[0] = "RICARICA";         vals[0] = charge_summary();
        labels[1] = "MOSTRA % BATT";    vals[1] = p_bat_pct ? "ON" : "OFF";
        labels[2] = "USB DISCO PC";     vals[2] = usb_active ? "ATTIVO" : "OFF";
        labels[3] = "CICLO 4-100%"; vals[3] = battery_cycle_status();
        labels[4] = "MEMORIA INTERNA";  vals[4] = internal_format_status();
        labels[5] = "FORMATTA FAT32";   vals[5] = "PREMI 2 VOLTE (CANCELLA TUTTO)";
        return 6;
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
    } else if (tab == 2) {
        if (row == 0) bt_power_set(!bt_enabled);
        else if (row == 1) { p_bt_sel = 0; p_screen = PS_BT; }
        else if (row == 2) bt_toggle_vis();
        else if (row == 3) { p_bt_sel = 0; p_screen = PS_BT; bt_scan(); }
        else if (row == 4) hw_gps_toggle();
        else if (row == 5) p_open_maps();
    } else if (tab == 3) {
        if (row == 0) p_profile = (p_profile + 1) % 8;
        else if (row == 1) { audio_vol = (audio_vol + 1) % 8; audio_apply_hw_volume(); audio_play_xmb_confirm(); }
        else if (row == 2) audio_gpio119_speaker(!audio_spk_on);
        else if (row == 3) { opt_vibrate = !opt_vibrate; if (opt_vibrate) hw_vibrate_pulse(3); }
        else if (row == 4) opt_tones = !opt_tones;
        else if (row == 5) audio_play_boot_chime();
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
        else if (row == 4) { opt_airplane = !opt_airplane; md_send_at(opt_airplane ? "AT+CFUN=0" : "AT+CFUN=1"); }
        else if (row == 5) p_screen = PS_PHONEBOOK;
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
        else if (row == 3) battery_cycle_toggle();
        else if (row == 2) usb_mass_storage_toggle();
        else if (row == 5) internal_format_press();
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
    br_origin_portrait = is_portrait;
    br_origin_screen = p_screen;
    br_kbd_open = 0;
    p_screen = PS_BROWSER;
    int started_gps = hw_gps_fd < 0;
    if (started_gps) hw_gps_toggle();
    br_launch_navit();
    if (started_gps && hw_gps_fd >= 0) hw_gps_toggle();
}
#include "bt_screens.h"

static void render_psp_phone_portrait(int fd, uint16_t *fb, int tick) {
    if (p_screen == PS_HOME)                p_render_home(tick);
    else if (p_screen == PS_MENU12)         p_render_menu12(tick);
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
    else if (p_screen == PS_NET)            p_render_net(tick);
    else if (p_screen == PS_WIFI)           p_render_wifi(tick);
    else if (p_screen == PS_WIFI_PASS)      p_render_wifi_pass(tick);
    else if (p_screen == PS_CHARGE)         p_render_charge(tick);
    else if (p_screen == PS_REMOTE)         p_render_remote(tick);
    else if (p_screen == PS_REMOTE_EDIT)    p_render_remote_edit(tick);
    else if (p_screen == PS_MODEM)          p_render_modem(tick);
    else if (p_screen == PS_SIM_PIN)        p_render_sim_pin(tick);
    else if (p_screen == PS_BROWSER)        p_render_browser(tick);
    else if (p_screen == PS_BT)             p_render_bt(tick);
    else if (p_screen == PS_DEVICE_SECURITY) sec_render(tick);
    else if (p_screen == PS_SECURITY_INPUT) sec_render_input(tick);
    else                                    p_render_info(tick);
    blit_fb(fd, fb);
}

static void p_open_menu12_item(int idx) {
    if (idx == 0) p_screen = PS_THEMES;
    else if (idx == 1) { p_open_browser(); }
    else if (idx == 9) { p_mod_sel = 0; p_screen = PS_MODEM; }
    else if (idx == 2) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; }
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
    /* Softkey bar at bottom (ty >= PH - 96) */
    if (p_screen == PS_DEVICE_SECURITY) { sec_security_touch(tx, ty); return; }
    if (p_screen == PS_SECURITY_INPUT) { sec_input_touch(tx, ty); return; }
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
            if (left) { audio_gpio119_speaker(!audio_spk_on); audio_play_xmb_click(); }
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
                if (br_kbd_open) { audio_play_xmb_confirm(); br_navigate(br_input, 1); }
                else { br_kbd_open = 1; br_strcpy(br_input, br_url, sizeof(br_input)); audio_play_xmb_click(); }
            } else if (right) {
                if (br_kbd_open) { br_kbd_open = 0; audio_play_xmb_back(); }
                else p_screen = PS_MENU12;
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
        if (md_in_call && ty >= 268 && ty <= 316) {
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
        if (ty >= 710 && ty <= 806) {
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
        }
    } else if (p_screen == PS_MENU12) {
        if (ty >= 160 && ty < 1110) {
            int col = (tx - 18) / 228;
            int row = (ty - 160) / 190;
            int item = row * 3 + col;
            if (col >= 0 && col < 3 && row >= 0 && row < 5 && item < 13) {
                p_menu_sel = item;
                audio_play_xmb_confirm();
                p_open_menu12_item(p_menu_sel);
            }
        }
    } else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) {
        int picking = (p_screen == PS_MSG_PICK_CONTACT);
        if (md_in_call && ty >= 122 && ty <= 164) {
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
                p_contact_delete(ri);
                audio_play_xmb_back();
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
            int r = (ty - 216) / 114;
            p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : ((p_call_tab == 2) ? p_calls_missed : p_calls_tx);
            int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : ((p_call_tab == 2) ? p_calls_missed_cnt : p_calls_tx_cnt);
            if (r >= 0 && r < cnt) {
                p_call_sel = r;
                int known = p_contact_find_by_num(arr[r].num)[0] != 0;
                if (!known && tx >= PW - 240 && tx <= PW - 128 && arr[r].num[0] >= '0' && arr[r].num[0] <= '9') {
                    p_open_contact_edit(arr[r].num, PS_DIALER);
                    audio_play_xmb_click();
                } else {
                    p_start_call(arr[r].name, arr[r].num);
                }
            }
        }
    } else if (p_screen == PS_MESSAGES) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 18) / 232;
            if (t >= 0 && t < 3) { p_msg_tab = t; p_msg_sel = 0; audio_play_xmb_click(); }
        } else if (p_msg_tab < 2 && ty >= 216) {
            int r = (ty - 216) / 124;
            int cnt = (p_msg_tab == 0) ? p_sms_rx_cnt : p_sms_tx_cnt;
            if (r >= 0 && r < cnt) {
                p_msg_sel = r;
                p_msg_read_sent = (p_msg_tab == 1);
                p_screen = PS_MSG_READ;
                audio_play_xmb_confirm();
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
    if (p_screen == PS_DEVICE_SECURITY) { sec_security_key(pin); return; }
    if (p_screen == PS_SECURITY_INPUT) { sec_input_key(pin); return; }
    if (pin == 3) { p_screen = PS_HOME; audio_play_xmb_back(); return; }
    if (p_screen == PS_HOME) {
        if (pin == 167 || pin == 11) { p_screen = PS_MENU12; audio_play_xmb_confirm(); }
        else if (pin == 83 || pin == 117) { p_call_tab = 0; p_screen = PS_DIALER; audio_play_xmb_click(); }
        else if (pin == 92 || pin == 81 || pin == 118) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); }
    } else if (p_screen == PS_MENU12) {
        if (pin == 92 || pin == 6) { p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 83 || pin == 117) { p_menu_sel = (p_menu_sel + 12) % 13; audio_play_xmb_click(); }
        else if (pin == 81 || pin == 118) { p_menu_sel = (p_menu_sel + 1) % 13; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) {
            p_menu_sel = p_menu_sel == 12 ? 9 : (p_menu_sel < 3 ? 12 : p_menu_sel - 3);
            audio_play_xmb_click();
        }
        else if (pin == 82) {
            p_menu_sel = p_menu_sel == 9 ? 12 : (p_menu_sel >= 10 ? p_menu_sel % 3 : p_menu_sel + 3);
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
        }
    } else if (p_screen == PS_CALLING) {
        if (pin == 92 || pin == 6) { md_hangup(); p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 167) { audio_gpio119_speaker(!audio_spk_on); audio_play_xmb_click(); }
        else if (pin == 5) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); } /* TRIANGLE = Rubrica */
        else if (pin == 11) { is_portrait = 0; audio_play_xmb_click(); } /* START = XMB */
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
        if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
        else if (pin == 117) { p_msg_tab = (p_msg_tab + 2) % 3; p_msg_sel = 0; audio_play_xmb_click(); }
        else if (pin == 118) { p_msg_tab = (p_msg_tab + 1) % 3; p_msg_sel = 0; audio_play_xmb_click(); }
        else if (p_msg_tab < 2) {
            int cnt = (p_msg_tab == 0) ? p_sms_rx_cnt : p_sms_tx_cnt;
            if (pin == 82 && cnt > 0) { p_msg_sel = (p_msg_sel + 1) % cnt; audio_play_xmb_click(); }
            else if ((pin == 114 || pin == 168) && cnt > 0) { p_msg_sel = (p_msg_sel + cnt - 1) % cnt; audio_play_xmb_click(); }
            else if (pin == 167 && p_msg_sel < cnt) { p_msg_read_sent = (p_msg_tab == 1); p_screen = PS_MSG_READ; audio_play_xmb_confirm(); }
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
static int xmb_max_phone_sub(void) {
    if (cur_item == 1) return p_contacts_cnt > 0 ? p_contacts_cnt : 1;
    if (cur_item == 2) {
        int tot = p_calls_missed_cnt + p_calls_rx_cnt + p_calls_tx_cnt;
        return tot > 0 ? tot : 1;
    }
    return 5; /* Stato SIM & Rete */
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
        if (p_contacts_cnt == 0) {
            draw_text(frame_buf, px + 34, py + 120, "NESSUN CONTATTO IN RUBRICA", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 240);
        } else {
            int start = sub_sel >= 7 ? sub_sel - 6 : 0;
            for (int vi = 0; vi < 7 && start + vi < p_contacts_cnt; vi++) {
                int i = start + vi;
                int y = py + 74 + vi * 44;
                if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 4, pw - 40, 38, th->hi_r, th->hi_g, th->hi_b, 125);
                draw_text(frame_buf, px + 34, y + 4, p_contacts[i].name, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 210);
                draw_text(frame_buf, px + pw - 210, y + 4, p_contacts[i].num, 2, th->acc_r, th->acc_g, th->acc_b, 235);
            }
        }
        draw_text(frame_buf, px + 28, py + ph - 40, md_in_call ? "X:RIAGGANCIA   O:INDIETRO" : "X:CHIAMA IN XMB   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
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
    } else {
        const char *lbl[5] = { "GESTIONE DUAL SIM", "RETE (2G / 3G)", "BANDE RADIO", "MODALITA AEREO", "AUDIO VIVAVOCE" };
        const char *val[5] = { md_sim_mode_str(), md_rat_str(), md_band_str(), opt_airplane ? "ON" : "OFF", audio_spk_on ? "ON" : "OFF" };
        for (int i = 0; i < 5; i++) {
            int y = py + 78 + i * 52;
            if (i == sub_sel) fill_rect(frame_buf, px + 20, y - 6, pw - 40, 44, th->hi_r, th->hi_g, th->hi_b, 125);
            draw_text(frame_buf, px + 34, y + 4, lbl[i], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, i == sub_sel ? 255 : 205);
            draw_text(frame_buf, px + pw - 240, y + 4, val[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
        }
        draw_text(frame_buf, px + 28, py + 360, md_sim_operator_label(0), 2, 140, 245, 175, 240);
        draw_text(frame_buf, px + 300, py + 360, md_sim_state_str(md_sim_state[0]), 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
        draw_text(frame_buf, px + 28, py + ph - 40, "X:CAMBIA   O:INDIETRO", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 220);
    }
}

static void xmb_confirm_phone_sub(void) {
    if (cur_item == 1) {
        if (md_in_call) { md_hangup(); return; }
        if (sub_sel >= 0 && sub_sel < p_contacts_cnt) {
            int saved = is_portrait;
            p_start_call(p_contacts[sub_sel].name, p_contacts[sub_sel].num);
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
    } else {
        if (sub_sel == 0) md_cycle_sim_mode();
        else if (sub_sel == 1) { md_rat_mode = (md_rat_mode + 1) % 3; md_apply_rat(); }
        else if (sub_sel == 2) { md_band_preset = (md_band_preset + 1) % 4; md_apply_bands(); }
        else if (sub_sel == 3) { opt_airplane = !opt_airplane; md_send_at(opt_airplane ? "AT+CFUN=0" : "AT+CFUN=1"); }
        else if (sub_sel == 4) { audio_gpio119_speaker(!audio_spk_on); }
    }
}

#endif
