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
    PS_INFO
};

static int p_screen = PS_HOME;
static int p_menu_sel = 2;        /* 0..11 */
static int p_pb_sel = 0;
static int p_set_tab = 0;         /* 0..5: GEN, SUONI, DISP, CHIAM, BATT, PSP */
static int p_set_row = 0;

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
typedef struct { char name[24]; char num[20]; } p_contact_t;
static p_contact_t p_contacts[16] = {
    {"EMERGENZA",    "112"},
    {"CASA",         "02123456"},
    {"STEFANO",      "3331234567"},
    {"VOIP TEST",    "800123456"},
};
static int p_contacts_cnt = 4;

/* Calls: Keypad (0) | Received (1) | Dialed (2) */
typedef struct {
    char name[24];
    char num[20];
    char time[12];
} p_call_entry_t;

static int p_call_tab = 0;        /* 0=TASTIERA, 1=RICEVUTE, 2=INVIATE */
static int p_call_sel = 0;
static p_call_entry_t p_calls_rx[12] = {
    {"STEFANO",  "3331234567", "14:20"},
    {"CASA",     "02123456",   "11:05"},
};
static int p_calls_rx_cnt = 2;
static p_call_entry_t p_calls_tx[12] = {
    {"VOIP TEST", "800123456", "13:45"},
};
static int p_calls_tx_cnt = 1;

static char p_dial_buf[20] = "";
static int p_dial_len = 0;
static char p_call_name[24] = "";
static char p_call_num[20]  = "";

static void p_fmt_now(char out[12]) {
    out[0] = (char)('0' + (clk_hour / 10) % 10);
    out[1] = (char)('0' + clk_hour % 10);
    out[2] = ':';
    out[3] = (char)('0' + (clk_min / 10) % 10);
    out[4] = (char)('0' + clk_min % 10);
    out[5] = 0;
}

static void p_save_calls_and_sms(void);

static void p_start_call(const char *name, const char *num) {
    p_strcpy(p_call_name, (name && name[0]) ? name : "NUMERO", sizeof(p_call_name));
    p_strcpy(p_call_num, num ? num : "", sizeof(p_call_num));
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
}

static void p_load_calls_and_sms(void) {
    static p_comms_store_t st;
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
#define P_FM_MAX 32
typedef struct {
    char name[36];
    char path[140];
    int  is_dir;
} p_fm_entry_t;

static p_fm_entry_t p_fm_list[P_FM_MAX];
static int  p_fm_cnt = 0;
static char p_fm_dir[128] = "/mnt/internal";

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
        p_strcpy(p_fm_list[0].name, "SUONI DI PROVA", 36);
        p_strcpy(p_fm_list[0].path, "/suoni", 140);
        p_fm_list[0].is_dir = 1;
        p_fm_cnt = 1;
    }
    if (!at_root) {
        p_strcpy(p_fm_list[0].name, ".. (INDIETRO)", 36);
        p_strcpy(p_fm_list[0].path, dir, 140);
        int last = 0;
        for (int i = 1; p_fm_list[0].path[i]; i++) if (p_fm_list[0].path[i] == '/') last = i;
        p_fm_list[0].path[last > 0 ? last : 1] = 0;
        if (dir[0]=='/' && dir[1]=='s' && dir[2]=='u')
            p_strcpy(p_fm_list[0].path, p_file_src ? "/mnt/sdcard" : "/mnt/internal", 140);
        p_fm_list[0].is_dir = 2; /* parent */
        p_fm_cnt = 1;
    }

    int dfd = (int)sc3(5, (long)dir, 0200000 /* O_RDONLY|O_DIRECTORY */, 0);
    if (dfd < 0) return;

    uint8_t buf[2048];
    /* Two passes: directories first (Z1010 style), then files */
    for (int pass = 0; pass < 2; pass++) {
        sc3(19, dfd, 0, 0); /* lseek to 0 */
        for (;;) {
            long n = sc3(217 /* __NR_getdents64 */, dfd, (long)buf, sizeof(buf));
            if (n <= 0) break;
            long pos = 0;
            while (pos < n && p_fm_cnt < P_FM_MAX) {
                struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
                if (de->d_name[0] != '.') {
                    int is_d = (de->d_type == 4); /* DT_DIR */
                    if ((pass == 0 && is_d) || (pass == 1 && !is_d)) {
                        /* Filter for FOTO (1) or MUSICA (2) if opened via those icons */
                        int keep = 1;
                        if (p_file_cat == 1 && !is_d) {
                            keep = p_strend_ci(de->d_name, ".JPG") || p_strend_ci(de->d_name, ".PNG") || p_strend_ci(de->d_name, ".BMP");
                        } else if (p_file_cat == 2 && !is_d) {
                            keep = p_strend_ci(de->d_name, ".MP3") || p_strend_ci(de->d_name, ".WAV") || p_strend_ci(de->d_name, ".OGG");
                        }
                        if (keep) {
                            p_strcpy(p_fm_list[p_fm_cnt].name, de->d_name, 36);
                            str_cat_path(p_fm_list[p_fm_cnt].path, 140, dir, de->d_name);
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

static void p_fm_open_selected(void) {
    if (p_fm_cnt <= 0 || p_file_sel >= p_fm_cnt) return;
    p_fm_entry_t *e = &p_fm_list[p_file_sel];
    if (e->is_dir) {
        p_fm_scan_dir(e->path);
        audio_play_xmb_click();
    } else if (p_strend_ci(e->name, ".WAV")) {
        wav_play(e->path);
    } else if (p_strend_ci(e->name, ".ISO") || p_strend_ci(e->name, ".CSO") ||
               p_strend_ci(e->name, ".PBP") || p_strend_ci(e->name, ".PBPX")) {
        audio_play_xmb_confirm();
        launch_game_file(e->path);
    } else {
        audio_play_xmb_click();
    }
}

static const char *const p_menu12_names[12] = {
    "TEMI", "RETE", "GIOCHI PSP",
    "FOTO", "MESSAGGI", "MUSICA",
    "FILE", "RUBRICA", "CHIAMATE",
    "USB / RETE", "SFONDI", "IMPOSTAZIONI"
};
static const char *const p_set_tabs[6] = {
    "GEN", "SUONI", "DISP", "CHIAM", "BATT", "PSP"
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
    draw_text(frame_buf, 48, 118, opt_airplane ? "MODALITA AEREO" : "PSP PHONE 4G", 3, th->txt_r, th->txt_g, th->txt_b, 240);
    draw_text(frame_buf, 48, 162, usb_active ? "DISCO USB COLLEGATO AL PC" : p_profiles[p_profile], 2,
              usb_active ? 255 : th->acc_r, usb_active ? 220 : th->acc_g, usb_active ? 90 : th->acc_b, 235);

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

    for (int i = 0; i < 12; i++) {
        int col = i % 3, row = i / 3;
        int cx = 132 + col * 228;
        int cy = 248 + row * 228;
        int sel = (i == p_menu_sel);
        if (sel) {
            draw_circle(frame_buf, cx, cy, 86, 86, th->acc_r, th->acc_g, th->acc_b, 48);
            draw_circle(frame_buf, cx, cy, 66, 66, 255, 255, 255, 36);
        }
        int src = psp3d_menu_map[i];
        const psp3d_icon_t *icn = sel ? &psp3d_menu_sel[src] : &psp3d_menu_unsel[src];
        psp3d_draw_scaled(frame_buf, cx, cy - 10, icn, 3);

        int ln = p_strlen(p_menu12_names[i]);
        if (sel) fill_rect(frame_buf, cx - ln * 6 - 14, cy + 56, ln * 12 + 28, 30, th->hi_r, th->hi_g, th->hi_b, 190);
        draw_text(frame_buf, cx - ln * 6, cy + 64, p_menu12_names[i], 2,
                  sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
    }
}

static void p_render_phonebook(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int picking = (p_screen == PS_MSG_PICK_CONTACT);
    p_draw_chrome(picking ? "SCEGLI DESTINATARIO" : "RUBRICA PSP PHONE",
                  picking ? "SCEGLI" : "CHIAMA", "INDIETRO", tick);
    if (!picking) {
        fill_rect(frame_buf, PW / 2 - 90, PH - 80, 180, 64, 42, 165, 85, 225);
        draw_text(frame_buf, PW / 2 - 58, PH - 58, "+NUOVO", 3, 255, 255, 255, 255);
    }
    for (int i = 0; i < p_contacts_cnt && i < 8; i++) {
        int y = 148 + i * 116;
        int sel = (i == p_pb_sel);
        fill_rect(frame_buf, 28, y, PW - 56, 100,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 28, y, PW - 56, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 52, y + 18, p_contacts[i].name, 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 52, y + 60, p_contacts[i].num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    }
}

/* Calls screen with 3 Tabs: TASTIERA | RICEVUTE | INVIATE */
static void p_render_dialer(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *rsk = (p_call_tab == 0 && p_dial_len > 0) ? "CANC" : "INDIETRO";
    p_draw_chrome("CHIAMATE", "CHIAMA", rsk, tick);

    static const char *const ctabs[3] = { "TASTIERA", "RICEVUTE", "INVIATE" };
    for (int t = 0; t < 3; t++) {
        int tx = 18 + t * 232;
        int act = (t == p_call_tab);
        fill_rect(frame_buf, tx, 132, 220, 62,
                  act ? th->hi_r : th->title_r, act ? th->hi_g : th->title_g, act ? th->hi_b : th->title_b, 240);
        draw_border(frame_buf, tx, 132, 220, 62, act ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, tx + 34, 152, ctabs[t], 2,
                  act ? th->hi_fg_r : th->txt_r, act ? th->hi_fg_g : th->txt_g, act ? th->hi_fg_b : th->txt_b, 255);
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
        p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : p_calls_tx;
        int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : p_calls_tx_cnt;
        if (cnt == 0) {
            fill_rect(frame_buf, 36, 260, PW - 72, 160, th->title_r, th->title_g, th->title_b, 185);
            draw_text(frame_buf, 96, 326, "NESSUNA CHIAMATA", 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        } else {
            for (int i = 0; i < cnt && i < 8; i++) {
                int y = 216 + i * 114;
                int sel = (i == p_call_sel);
                fill_rect(frame_buf, 28, y, PW - 56, 100,
                          sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
                draw_border(frame_buf, 28, y, PW - 56, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
                draw_text(frame_buf, 50, y + 18, arr[i].name, 3,
                          sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
                draw_text(frame_buf, 50, y + 60, arr[i].num, 2, th->acc_r, th->acc_g, th->acc_b, 240);
                draw_text(frame_buf, PW - 130, y + 36, arr[i].time, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 225);
            }
        }
    }
}

static void p_render_calling(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("CHIAMATA IN CORSO", "VIVAVOCE", "TERMINA", tick);
    fill_rect(frame_buf, 50, 260, PW - 100, 420, th->title_r, th->title_g, th->title_b, 235);
    draw_border(frame_buf, 50, 260, PW - 100, 420, 3, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 84, 310, opt_airplane ? "BLOCCATA: AEREO ON" : "CHIAMATA...", 3, 255, 235, 130, 255);
    draw_text(frame_buf, 84, 390, p_call_name[0] ? p_call_name : "NUMERO", 4, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 84, 470, p_call_num, 3, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 84, 560, "LINEA:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 180, 560, p_lines[p_call_line], 2, 160, 255, 190, 240);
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

static int p_settings_rows_for_tab(int tab, const char **labels, const char **vals) {
    if (tab == 0) {
        labels[0] = "MODALITA PSP";     vals[0] = "APRI CONSOLE PSP XMB";
        labels[1] = "PROFILO";          vals[1] = p_profiles[p_profile];
        labels[2] = "ROTAZIONE AUTO";   vals[2] = orient_mode_str();
        labels[3] = "ORA (+1H)";        vals[3] = "MODIFICA";
        labels[4] = "MINUTI (+5M)";     vals[4] = "MODIFICA";
        labels[5] = "USB DISCO AUTO";   vals[5] = opt_usb_auto ? "AUTO (COME PSP)" : "MANUALE";
        labels[6] = "CONNETTI USB PC";  vals[6] = usb_active ? "CONNESSO (SCOLLEGA)" : "CONNETTI ORA";
        labels[7] = "RIAVVIA";          vals[7] = "ESEGUI";
        return 8;
    } else if (tab == 1) {
        static const char *const vstr[8] = {"0 (MIN)","1","2","3","4","5","6 (ALTO)","7 (MAX)"};
        labels[0] = "PROFILO AUDIO";    vals[0] = p_profiles[p_profile];
        labels[1] = "VOLUME HW";        vals[1] = vstr[audio_vol & 7];
        labels[2] = "USCITA AUDIO";     vals[2] = audio_spk_on ? "SPEAKER" : "CUFFIE";
        labels[3] = "VIBRAZIONE HW";    vals[3] = opt_vibrate ? "ON" : "OFF";
        labels[4] = "TONI TASTI";       vals[4] = opt_tones ? "ON" : "OFF";
        labels[5] = "TEST AUDIO";       vals[5] = audio_dma_running ? "SUONA (IN CORSO)" : "SUONA";
        return 6;
    } else if (tab == 2) {
        static const char *const bstr[5] = {"20%","40%","60%","80%","100%"};
        labels[0] = "TEMA UNIFICATO";   vals[0] = themes[cur_theme].name;
        labels[1] = "SFONDO TELEFONO";  vals[1] = p_wp_names[p_wallpaper];
        labels[2] = "LUMINOSITA LCD";   vals[2] = bstr[hw_bls_level % 5];
        labels[3] = "MODALITA SCHERMO"; vals[3] = orient_mode_str();
        labels[4] = "APRI TEMI";        vals[4] = "13 TEMI";
        return 5;
    } else if (tab == 3) {
        labels[0] = "LINEA CHIAMATA";   vals[0] = p_lines[p_call_line];
        labels[1] = "MODALITA AEREO";   vals[1] = opt_airplane ? "ON" : "OFF";
        labels[2] = "RUBRICA";          vals[2] = "APRI";
        return 3;
    } else if (tab == 4) {
        labels[0] = "CHARGER FAN5405";  vals[0] = chg_state == 1 ? "IN CARICA" : "OK";
        labels[1] = "MOSTRA % BATT";    vals[1] = p_bat_pct ? "ON" : "OFF";
        labels[2] = "USB DISCO PC";     vals[2] = usb_active ? "ATTIVO" : "OFF";
        labels[3] = "RICALIBRA INDICATORE"; vals[3] = battery_percent_text();
        return 4;
    } else {
        labels[0] = "MODALITA PSP";     vals[0] = "APRI CONSOLE PSP XMB";
        labels[1] = "TEMA UNIFICATO";   vals[1] = themes[cur_theme].name;
        labels[2] = "USB DISCO PC";     vals[2] = usb_active ? "ATTIVO" : "OFF";
        labels[3] = "TONI XMB / AUDIO"; vals[3] = opt_tones ? "ON" : "OFF";
        labels[4] = "ROTAZIONE AUTO";   vals[4] = orient_mode_str();
        labels[5] = "STATO SISTEMA";    vals[5] = "APRI";
        labels[6] = "DIAGNOSTICA USB";  vals[6] = diag_status;
        return 7;
    }
}

static void p_settings_activate(int tab, int row) {
    if (tab == 0) {
        if (row == 0) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; audio_play_xmb_confirm(); }
        else if (row == 1) p_profile = (p_profile + 1) % 8;
        else if (row == 2) cycle_orient_mode();
        else if (row == 3) clk_hour = (clk_hour + 1) % 24;
        else if (row == 4) clk_min = (clk_min + 5) % 60;
        else if (row == 5) opt_usb_auto = !opt_usb_auto;
        else if (row == 6) usb_mass_storage_toggle();
        else if (row == 7) do_reboot();
    } else if (tab == 1) {
        if (row == 0) p_profile = (p_profile + 1) % 8;
        else if (row == 1) { audio_vol = (audio_vol + 1) % 8; audio_apply_hw_volume(); audio_play_xmb_confirm(); }
        else if (row == 2) audio_gpio119_speaker(!audio_spk_on);
        else if (row == 3) { opt_vibrate = !opt_vibrate; if (opt_vibrate) hw_vibrate_pulse(3); }
        else if (row == 4) opt_tones = !opt_tones;
        else if (row == 5) audio_play_boot_chime();
    } else if (tab == 2) {
        if (row == 0) { cur_theme = (cur_theme + 1) % NUM_THEMES; build_land_bg(); }
        else if (row == 1) p_wallpaper = (p_wallpaper + 1) % 6;
        else if (row == 2) hw_set_backlight_level(hw_bls_level + 1);
        else if (row == 3) cycle_orient_mode();
        else if (row == 4) p_screen = PS_THEMES;
    } else if (tab == 3) {
        if (row == 0) p_call_line = (p_call_line + 1) % 4;
        else if (row == 1) opt_airplane = !opt_airplane;
        else if (row == 2) p_screen = PS_PHONEBOOK;
    } else if (tab == 4) {
        if (row == 1) toggle_battery_percent();
        else if (row == 3) recalibrate_indicator();
        else if (row == 2) usb_mass_storage_toggle();
    } else if (tab == 5) {
        if (row == 0) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; audio_play_xmb_confirm(); }
        else if (row == 1) { cur_theme = (cur_theme + 1) % NUM_THEMES; build_land_bg(); }
        else if (row == 2) usb_mass_storage_toggle();
        else if (row == 3) opt_tones = !opt_tones;
        else if (row == 4) cycle_orient_mode();
        else if (row == 5) p_screen = PS_INFO;
        else if (row == 6) diag_toggle();
    }
}

static void p_render_settings(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("IMPOSTAZIONI PSP PHONE", "CAMBIA", "INDIETRO", tick);

    for (int t = 0; t < 6; t++) {
        int tx = 6 + t * 118;
        int act = (t == p_set_tab);
        fill_rect(frame_buf, tx, 132, 114, 62,
                  act ? th->hi_r : th->title_r, act ? th->hi_g : th->title_g, act ? th->hi_b : th->title_b, 240);
        draw_border(frame_buf, tx, 132, 114, 62, act ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, tx + 12, 154, p_set_tabs[t], 2,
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
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *tname = (p_file_cat == 1) ? "FOTO" : (p_file_cat == 2 ? "MUSICA" : "GESTIONE FILE");
    p_draw_chrome(tname, p_file_src == 0 ? "SCHEDA SD" : "INTERNA", "INDIETRO", tick);

    /* Current directory path bar */
    fill_rect(frame_buf, 20, 130, PW - 40, 46, th->title_r, th->title_g, th->title_b, 210);
    draw_border(frame_buf, 20, 130, PW - 40, 46, 1, th->acc_r, th->acc_g, th->acc_b, 200);
    draw_text(frame_buf, 36, 146, p_fm_dir, 2, th->acc_r, th->acc_g, th->acc_b, 255);

    if (usb_active) {
        fill_rect(frame_buf, 36, 240, PW - 72, 220, th->title_r, th->title_g, th->title_b, 215);
        draw_border(frame_buf, 36, 240, PW - 72, 220, 2, 255, 210, 80, 240);
        draw_text(frame_buf, 64, 286, "MODALITA USB ATTIVA", 3, 255, 225, 95, 255);
        draw_text(frame_buf, 64, 344, "COPIA ISO, MUSICA E FOTO DAL PC.", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 235);
        draw_text(frame_buf, 64, 384, "SCOLLEGA IL CAVO PER SFOGLIARE.", 2, th->txt_r, th->txt_g, th->txt_b, 220);
        return;
    }

    draw_text(frame_buf, 36, 180, wav_status, 2, 210, 235, 255, 245);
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

        /* Z1010-style folder/file badge */
        if (e->is_dir) {
            fill_rect(frame_buf, 40, y + 20, 86, 52, 238, 185, 42, 240);
            draw_text(frame_buf, 54, y + 38, e->is_dir == 2 ? "SU" : "DIR", 2, 24, 20, 10, 255);
        } else {
            const char *tag = "FILE";
            int br = 90, bg = 155, bb = 235;
            if (p_strend_ci(e->name, ".ISO") || p_strend_ci(e->name, ".CSO") || p_strend_ci(e->name, ".PBP") || p_strend_ci(e->name, ".PBPX")) {
                tag = "PSP"; br = 120; bg = 82; bb = 235;
            } else if (p_strend_ci(e->name, ".MP3") || p_strend_ci(e->name, ".WAV")) {
                tag = "MP3"; br = 52; bg = 185; bb = 110;
            } else if (p_strend_ci(e->name, ".JPG") || p_strend_ci(e->name, ".PNG")) {
                tag = "IMG"; br = 225; bg = 110; bb = 65;
            }
            fill_rect(frame_buf, 40, y + 20, 86, 52, br, bg, bb, 235);
            draw_text(frame_buf, 52, y + 38, tag, 2, 255, 255, 255, 255);
        }
        draw_text(frame_buf, 144, y + 32, e->name, 3,
                  sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
    }
}

static int p_net_sel = 0;

static void p_render_net(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("RETE, WI-FI & USB", "CAMBIA", "INDIETRO", tick);
    static const char *const vnames[3] = {"SOLO IPV4", "SOLO IPV6", "IPV4 + IPV6"};
    static const char *const pnames[3] = {"192.168.7.2", "192.168.1.50", "10.0.0.50"};
    const char *lbl[5] = {"MODALITA IP", "PROTOCOLLO", "IP STATICO", "APPLICA / CONNETTI", "DISCO USB PC (PSP)"};
    const char *val[5] = {
        net_mode == 0 ? "DHCP (AUTO)" : "STATICO (NORMALE)",
        vnames[net_ip_ver % 3],
        pnames[net_static_preset % 3],
        net_iface,
        usb_active ? "CONNESSO (TOCCA PER SCOLLEGARE)" : "PRONTO (AUTO AL CAVO USB)"
    };
    for (int i = 0; i < 5; i++) {
        int y = 148 + i * 112;
        int sel = (i == p_net_sel);
        fill_rect(frame_buf, 28, y, PW - 56, 98,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 235 : 175);
        draw_border(frame_buf, 28, y, PW - 56, 98, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 50, y + 16, lbl[i], 3, sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 50, y + 58, val[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }
    fill_rect(frame_buf, 28, 728, PW - 56, 210, th->title_r, th->title_g, th->title_b, 195);
    draw_border(frame_buf, 28, 728, PW - 56, 210, 2, th->acc_r, th->acc_g, th->acc_b, 210);
    draw_text(frame_buf, 48, 752, net_status, 2, th->acc_r, th->acc_g, th->acc_b, 255);
    draw_text(frame_buf, 48, 798, "IPV4:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 130, 798, net_ipv4_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 48, 840, "IPV6:", 2, th->txt_r, th->txt_g, th->txt_b, 220);
    draw_text(frame_buf, 130, 840, net_ipv6_str, 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    draw_text(frame_buf, 48, 888, "WI-FI: wlan_mt.ko (MT6592 6.18)", 2, th->txt_r, th->txt_g, th->txt_b, 215);
}

static void p_net_activate(int row) {
    if (row == 0) net_mode = !net_mode;
    else if (row == 1) net_ip_ver = (net_ip_ver + 1) % 3;
    else if (row == 2) net_static_preset = (net_static_preset + 1) % 3;
    else if (row == 3) net_apply_settings();
    else if (row == 4) usb_mass_storage_toggle();
}

static void render_psp_phone_portrait(int fd, uint16_t *fb, int tick) {
    if (p_screen == PS_HOME)                p_render_home(tick);
    else if (p_screen == PS_MENU12)         p_render_menu12(tick);
    else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) p_render_phonebook(tick);
    else if (p_screen == PS_DIALER)         p_render_dialer(tick);
    else if (p_screen == PS_CALLING)        p_render_calling(tick);
    else if (p_screen == PS_MESSAGES)       p_render_messages(tick);
    else if (p_screen == PS_MSG_READ)       p_render_msg_read(tick);
    else if (p_screen == PS_SETTINGS)       p_render_settings(tick);
    else if (p_screen == PS_THEMES)         p_render_themes(tick);
    else if (p_screen == PS_FILES)          p_render_files(tick);
    else if (p_screen == PS_NET)            p_render_net(tick);
    else                                    p_render_info(tick);
    blit_fb(fd, fb);
}

static void p_open_menu12_item(int idx) {
    if (idx == 0) p_screen = PS_THEMES;
    else if (idx == 1 || idx == 9) { p_net_sel = (idx == 9) ? 4 : 0; p_screen = PS_NET; }
    else if (idx == 2) { is_portrait = 0; cur_cat = 4; cur_item = 0; sub_open = 0; }
    else if (idx == 3) { p_file_cat = 1; p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard"); p_screen = PS_FILES; }
    else if (idx == 4) { p_msg_tab = 0; p_msg_sel = 0; p_screen = PS_MESSAGES; }
    else if (idx == 5) { p_file_cat = 2; p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard"); p_screen = PS_FILES; }
    else if (idx == 6) { p_file_cat = 4; p_fm_scan_dir(p_file_src == 0 ? "/mnt/internal" : "/mnt/sdcard"); p_screen = PS_FILES; }
    else if (idx == 7) p_screen = PS_PHONEBOOK;
    else if (idx == 8) { p_call_tab = 0; p_call_sel = 0; p_screen = PS_DIALER; }
    else if (idx == 10) { p_wallpaper = (p_wallpaper + 1) % 6; audio_play_xmb_click(); }
    else if (idx == 11) { p_screen = PS_SETTINGS; p_set_tab = 0; p_set_row = 0; }
    else p_screen = PS_INFO;
}

static void p_handle_touch(int tx, int ty) {
    /* Softkey bar at bottom (ty >= PH - 96) */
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
                else if (p_call_tab == 2 && p_call_sel < p_calls_tx_cnt) p_start_call(p_calls_tx[p_call_sel].name, p_calls_tx[p_call_sel].num);
            } else if (right) {
                if (p_call_tab == 0 && p_dial_len > 0) p_dial_buf[--p_dial_len] = 0;
                else p_screen = PS_HOME;
            }
        } else if (p_screen == PS_PHONEBOOK) {
            if (left && p_pb_sel < p_contacts_cnt) {
                p_start_call(p_contacts[p_pb_sel].name, p_contacts[p_pb_sel].num);
            } else if (mid && p_contacts_cnt < 16) {
                int id = p_contacts_cnt++;
                p_contacts[id].name[0]='C'; p_contacts[id].name[1]='O'; p_contacts[id].name[2]='N';
                p_contacts[id].name[3]='T'; p_contacts[id].name[4]=' '; p_contacts[id].name[5]=(char)('0'+id); p_contacts[id].name[6]=0;
                p_contacts[id].num[0]='3'; p_contacts[id].num[1]='3'; p_contacts[id].num[2]='9';
                p_contacts[id].num[3]='0'; p_contacts[id].num[4]='0'; p_contacts[id].num[5]=(char)('0'+id); p_contacts[id].num[6]=0;
                p_pb_sel = id;
            } else if (right) p_screen = PS_HOME;
        } else if (p_screen == PS_MSG_PICK_CONTACT) {
            if (left && p_pb_sel < p_contacts_cnt) {
                p_strcpy(p_compose_name, p_contacts[p_pb_sel].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[p_pb_sel].num,  sizeof(p_compose_num));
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
            if (right) p_screen = PS_HOME;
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
            else if (right) p_screen = PS_MENU12;
        } else if (p_screen == PS_MENU12) {
            if (left) p_open_menu12_item(p_menu_sel);
            else if (right) p_screen = PS_HOME;
        } else {
            if (right) p_screen = PS_MENU12;
        }
        return;
    }

    if (p_screen == PS_HOME) {
        if (ty >= PH - 220 && ty <= PH - 156) {
            p_wallpaper = (p_wallpaper + 1) % 6;
            audio_play_xmb_click();
        }
    } else if (p_screen == PS_MENU12) {
        if (ty >= 160 && ty < 1072) {
            int col = (tx - 18) / 228;
            int row = (ty - 160) / 228;
            if (col >= 0 && col < 3 && row >= 0 && row < 4) {
                p_menu_sel = row * 3 + col;
                audio_play_xmb_confirm();
                p_open_menu12_item(p_menu_sel);
            }
        }
    } else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) {
        int row = (ty - 148) / 116;
        if (row >= 0 && row < p_contacts_cnt) {
            p_pb_sel = row;
            if (p_screen == PS_MSG_PICK_CONTACT) {
                p_strcpy(p_compose_name, p_contacts[row].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[row].num,  sizeof(p_compose_num));
                p_screen = PS_MESSAGES;
                p_msg_tab = 2;
                audio_play_xmb_confirm();
            } else {
                p_start_call(p_contacts[row].name, p_contacts[row].num);
            }
        }
    } else if (p_screen == PS_DIALER) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 18) / 232;
            if (t >= 0 && t < 3) { p_call_tab = t; p_call_sel = 0; audio_play_xmb_click(); }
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
            p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : p_calls_tx;
            int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : p_calls_tx_cnt;
            if (r >= 0 && r < cnt) { p_call_sel = r; p_start_call(arr[r].name, arr[r].num); }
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
        if (ty >= 190) {
            int start = p_file_sel > 7 ? p_file_sel - 7 : 0;
            int r = (ty - 190) / 106;
            if (r >= 0 && start + r < p_fm_cnt) {
                p_file_sel = start + r;
                p_fm_open_selected();
            }
        }
    } else if (p_screen == PS_SETTINGS) {
        if (ty >= 132 && ty <= 194) {
            int t = (tx - 6) / 118;
            if (t >= 0 && t < 6) { p_set_tab = t; p_set_row = 0; }
        } else if (ty >= 216) {
            const char *l[8], *v[8];
            int n = p_settings_rows_for_tab(p_set_tab, l, v);
            int r = (ty - 216) / 116;
            if (r >= 0 && r < n) { p_set_row = r; p_settings_activate(p_set_tab, r); }
        }
    } else if (p_screen == PS_NET) {
        int r = (ty - 148) / 112;
        if (r >= 0 && r < 5) { p_net_sel = r; audio_play_xmb_confirm(); p_net_activate(r); }
    } else if (p_screen == PS_THEMES) {
        int start = p_theme_page == 0 ? 0 : 7;
        int end   = p_theme_page == 0 ? 7 : NUM_THEMES;
        int r = (ty - 148) / 124;
        if (r >= 0 && start + r < end) { cur_theme = start + r; build_land_bg(); }
    }
}

static void p_handle_key(int pin) {
    if (pin == 3) { p_screen = PS_HOME; audio_play_xmb_back(); return; }
    if (p_screen == PS_HOME) {
        if (pin == 167 || pin == 11) { p_screen = PS_MENU12; audio_play_xmb_confirm(); }
        else if (pin == 83 || pin == 117) { p_call_tab = 0; p_screen = PS_DIALER; audio_play_xmb_click(); }
        else if (pin == 92 || pin == 81 || pin == 118) { p_screen = PS_PHONEBOOK; audio_play_xmb_click(); }
    } else if (p_screen == PS_MENU12) {
        if (pin == 92 || pin == 6) { p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 83 || pin == 117) { p_menu_sel = (p_menu_sel + 11) % 12; audio_play_xmb_click(); }
        else if (pin == 81 || pin == 118) { p_menu_sel = (p_menu_sel + 1) % 12; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { p_menu_sel = (p_menu_sel + 9) % 12; audio_play_xmb_click(); }
        else if (pin == 82) { p_menu_sel = (p_menu_sel + 3) % 12; audio_play_xmb_click(); }
        else if (pin == 167) { audio_play_xmb_confirm(); p_open_menu12_item(p_menu_sel); }
    } else if (p_screen == PS_PHONEBOOK || p_screen == PS_MSG_PICK_CONTACT) {
        if (pin == 92 || pin == 6) {
            p_screen = (p_screen == PS_MSG_PICK_CONTACT) ? PS_MESSAGES : PS_HOME;
            audio_play_xmb_back();
        } else if (pin == 82 && p_contacts_cnt > 0) { p_pb_sel = (p_pb_sel + 1) % p_contacts_cnt; audio_play_xmb_click(); }
        else if ((pin == 114 || pin == 168) && p_contacts_cnt > 0) { p_pb_sel = (p_pb_sel + p_contacts_cnt - 1) % p_contacts_cnt; audio_play_xmb_click(); }
        else if (pin == 167 && p_pb_sel < p_contacts_cnt) {
            if (p_screen == PS_MSG_PICK_CONTACT) {
                p_strcpy(p_compose_name, p_contacts[p_pb_sel].name, sizeof(p_compose_name));
                p_strcpy(p_compose_num,  p_contacts[p_pb_sel].num,  sizeof(p_compose_num));
                p_screen = PS_MESSAGES; p_msg_tab = 2; audio_play_xmb_confirm();
            } else {
                p_start_call(p_contacts[p_pb_sel].name, p_contacts[p_pb_sel].num);
            }
        }
    } else if (p_screen == PS_DIALER) {
        if (pin == 92 || pin == 6) { p_screen = PS_HOME; audio_play_xmb_back(); }
        else if (pin == 117 || pin == 83) { p_call_tab = (p_call_tab + 2) % 3; p_call_sel = 0; audio_play_xmb_click(); }
        else if (pin == 118 || pin == 81) { p_call_tab = (p_call_tab + 1) % 3; p_call_sel = 0; audio_play_xmb_click(); }
        else if (p_call_tab > 0) {
            int cnt = (p_call_tab == 1) ? p_calls_rx_cnt : p_calls_tx_cnt;
            p_call_entry_t *arr = (p_call_tab == 1) ? p_calls_rx : p_calls_tx;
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
        else if (pin == 83 || pin == 117) { p_set_tab = (p_set_tab + 5) % 6; p_set_row = 0; audio_play_xmb_click(); }
        else if (pin == 81 || pin == 118) { p_set_tab = (p_set_tab + 1) % 6; p_set_row = 0; audio_play_xmb_click(); }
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
        if (pin == 92 || pin == 6) {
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
    } else if (p_screen == PS_NET) {
        if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
        else if (pin == 82) { p_net_sel = (p_net_sel + 1) % 5; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { p_net_sel = (p_net_sel + 4) % 5; audio_play_xmb_click(); }
        else if (pin == 167) { audio_play_xmb_confirm(); p_net_activate(p_net_sel); }
    } else {
        if (pin == 92 || pin == 6 || pin == 167) { p_screen = PS_HOME; audio_play_xmb_back(); }
    }
}

#endif
