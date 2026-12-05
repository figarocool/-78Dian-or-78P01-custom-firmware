/*
 * remote_screen.h - Portrait UI screens for SSH & FTP server settings:
 *   PS_REMOTE       toggle SSH (port 22) & FTP (port 21), view IP & credentials
 *   PS_REMOTE_EDIT  on-screen QWERTY keyboard to edit username & password
 * Included from psp_phone_ui.h right after wifi_screens.h and charge_screen.h.
 */
#ifndef REMOTE_SCREEN_H
#define REMOTE_SCREEN_H

static int  p_rem_field = 0;   /* 0 = username, 1 = password */
static int  p_rem_layer = 0;   /* 0 abc, 1 ABC, 2 symbols (reuses p_wkbd) */
static int  p_rem_key = 11;
static char p_rem_ebuf[33];

#define P_REM_ROWS 6

static void p_rem_open_edit(int field) {
    p_rem_field = field;
    p_strcpy(p_rem_ebuf, field == 0 ? remote_user : remote_pass, sizeof(p_rem_ebuf));
    p_rem_layer = 0;
    p_rem_key = 11;
    p_screen = PS_REMOTE_EDIT;
}

static void p_rem_activate(int row) {
    if (row == 0) remote_ssh_toggle();
    else if (row == 1) remote_ftp_toggle();
    else if (row == 2) p_rem_open_edit(0);
    else if (row == 3) p_rem_open_edit(1);
    else if (row == 4) remote_samba_toggle();
    else if (row == 5) remote_view_toggle();
}

static void p_render_remote(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("SERVER DI RETE", "CAMBIA", "INDIETRO", tick);

    const char *labels[P_REM_ROWS] = {
        "SERVER SSH / SCP (PORTA 22)",
        "SERVER FTP (PORTA 21)",
        "USERNAME ACCESSO",
        "PASSWORD ACCESSO",
        "SAMBA WINDOWS / LINUX (445)",
        "SCHERMO + COMANDI DAL PC (8080)"
    };
    const char *vals[P_REM_ROWS] = {
        remote_ssh_pid > 0 ? "ATTIVO" : (remote_ssh_en ? "AVVIO..." : "DISATTIVO"),
        remote_ftp_pid > 0 ? "ATTIVO (/MNT/INTERNAL)" : (remote_ftp_en ? "AVVIO..." : "DISATTIVO"),
        remote_user,
        remote_pass,
        remote_smbd_pid > 0 && remote_nmbd_pid > 0 ? "ATTIVO: MEMORYSTICK + MICROSD" : (remote_samba_en ? "AVVIO..." : "DISATTIVO"),
        remote_view_pid > 0 ? "ATTIVO: APRI http://IP-CONSOLE:8080" : (remote_view_en ? "AVVIO..." : "DISATTIVO")
    };
    for (int i = 0; i < P_REM_ROWS; i++) {
        int y = 150 + i * 116;
        int sel = (i == p_rem_sel);
        fill_rect(frame_buf, 24, y, PW - 48, 100,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 18, labels[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 44, y + 60, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }

    int y = 150 + P_REM_ROWS * 116 + 26;
    const char *ip = wifi_ip[0] ? wifi_ip : "NON CONNESSO AL WI-FI";
    static char l1[64], l2[64], l3[64];
    char *o, *e;
    o = l1; e = l1 + sizeof(l1) - 1;
    o = chg_put(o, e, "IP CONSOLE: "); o = chg_put(o, e, ip); *o = 0;
    o = l2; e = l2 + sizeof(l2) - 1;
    o = chg_put(o, e, "SSH: ssh "); o = chg_put(o, e, remote_user); o = chg_put(o, e, "@"); o = chg_put(o, e, ip); *o = 0;
    o = l3; e = l3 + sizeof(l3) - 1;
    o = chg_put(o, e, "FTP: ftp://"); o = chg_put(o, e, ip); o = chg_put(o, e, ":21"); *o = 0;

    draw_text(frame_buf, 40, y,       l1, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, y + 48,  l2, 2, th->acc_r, th->acc_g, th->acc_b, 245);
    draw_text(frame_buf, 40, y + 92,  l3, 2, th->acc_r, th->acc_g, th->acc_b, 245);
    draw_text(frame_buf, 40, y + 150, "SSH: COMANDI E TRASFERIMENTO SCP / FTP", 2, th->txt_r, th->txt_g, th->txt_b, 210);
    draw_text(frame_buf, 40, y + 186, "VIDEO E CONTROLLER PC: APRI IP:8080", 2, th->txt_r, th->txt_g, th->txt_b, 210);
    draw_text(frame_buf, 40, y + 230, "SMB: \\\\PSPPHONE O SMB://PSPPHONE", 2, th->txt_r, th->txt_g, th->txt_b, 210);
}

static void p_remote_touch(int tx, int ty) {
    (void)tx;
    int r = (ty - 150) / 116;
    if (ty >= 150 && r >= 0 && r < P_REM_ROWS) { p_rem_sel = r; audio_play_xmb_confirm(); p_rem_activate(r); }
}

static void p_remote_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_NET; audio_play_xmb_back(); }
    else if (pin == 82) { p_rem_sel = (p_rem_sel + 1) % P_REM_ROWS; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_rem_sel = (p_rem_sel + P_REM_ROWS - 1) % P_REM_ROWS; audio_play_xmb_click(); }
    else if (pin == 167) { audio_play_xmb_confirm(); p_rem_activate(p_rem_sel); }
}

/* ---- On-screen QWERTY editor for username / password ---- */
static void p_rem_edit_type(char c) {
    int cap = p_rem_field == 0 ? 24 : 32;
    int n = p_strlen(p_rem_ebuf);
    if (n < cap) { p_rem_ebuf[n] = c; p_rem_ebuf[n + 1] = 0; }
}

static void p_rem_edit_bs(void) {
    int n = p_strlen(p_rem_ebuf);
    if (n > 0) p_rem_ebuf[n - 1] = 0;
}

static void p_rem_edit_save(void) {
    if (!p_rem_ebuf[0]) return;
    if (p_rem_field == 0) remote_apply_creds(p_rem_ebuf, remote_pass);
    else remote_apply_creds(remote_user, p_rem_ebuf);
    audio_play_xmb_confirm();
    p_screen = PS_REMOTE;
}

static void p_render_remote_edit(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome(p_rem_field == 0 ? "MODIFICA USERNAME" : "MODIFICA PASSWORD", "SALVA", "ANNULLA", tick);

    fill_rect(frame_buf, 28, 170, PW - 56, 92, 16, 22, 34, 235);
    draw_border(frame_buf, 28, 170, PW - 56, 92, 2, th->acc_r, th->acc_g, th->acc_b, 230);
    draw_text(frame_buf, 44, 202, p_rem_ebuf[0] ? p_rem_ebuf : "(VUOTO)", 3, 255, 255, 255, 255);

    /* 4x10 QWERTY keyboard (reuses p_wkbd from wifi_screens.h) */
    for (int r = 0; r < 4; r++) {
        const char *row = p_wkbd[p_rem_layer][r];
        int len = p_strlen(row);
        int kw = (PW - 32) / (len > 0 ? len : 10);
        int y = 380 + r * 116;
        for (int c = 0; c < len; c++) {
            int x = 16 + c * kw;
            int sel = (p_rem_key == r * 10 + c);
            fill_rect(frame_buf, x + 3, y, kw - 6, 102,
                      sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 245 : 195);
            draw_border(frame_buf, x + 3, y, kw - 6, 102, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
            char ch[2] = { row[c], 0 };
            draw_text(frame_buf, x + kw / 2 - 9, y + 36, ch, 3,
                      sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        }
    }
    /* Bottom action row: [ABC/abc/!@#]  [CANC]  [SALVA] */
    static const char *const lnames[3] = { "ABC", "!@#", "abc" };
    const char *acts[3] = { lnames[p_rem_layer], "CANC", "SALVA" };
    for (int i = 0; i < 3; i++) {
        int x = 20 + i * 230, y = 860;
        int sel = (p_rem_key == 40 + i);
        fill_rect(frame_buf, x, y, 214, 92,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 245 : 210);
        draw_border(frame_buf, x, y, 214, 92, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, x + 46, y + 30, acts[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
    }
}

static void p_remote_edit_touch(int tx, int ty) {
    if (ty >= 380 && ty < 844) {
        int r = (ty - 380) / 116;
        const char *row = p_wkbd[p_rem_layer][r];
        int len = p_strlen(row);
        int kw = (PW - 32) / (len > 0 ? len : 10);
        int c = (tx - 16) / kw;
        if (c >= 0 && c < len) { p_rem_key = r * 10 + c; audio_play_xmb_click(); p_rem_edit_type(row[c]); }
    } else if (ty >= 860 && ty < 960) {
        int i = (tx - 20) / 230;
        if (i == 0) { p_rem_layer = (p_rem_layer + 1) % 3; audio_play_xmb_click(); }
        else if (i == 1) { p_rem_edit_bs(); audio_play_xmb_back(); }
        else if (i == 2) p_rem_edit_save();
    }
}

static void p_remote_edit_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_REMOTE; audio_play_xmb_back(); }
    else if (pin == 83) { p_rem_key = (p_rem_key + 42) % 43; audio_play_xmb_click(); }
    else if (pin == 81) { p_rem_key = (p_rem_key + 1) % 43; audio_play_xmb_click(); }
    else if (pin == 82) { p_rem_key = p_rem_key < 30 ? p_rem_key + 10 : (p_rem_key < 40 ? 40 + (p_rem_key - 30) / 4 : p_rem_key - 40); audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_rem_key = p_rem_key >= 40 ? 30 + (p_rem_key - 40) * 3 : (p_rem_key >= 10 ? p_rem_key - 10 : 40 + p_rem_key / 4); audio_play_xmb_click(); }
    else if (pin == 167) {
        if (p_rem_key < 40) {
            const char *row = p_wkbd[p_rem_layer][p_rem_key / 10];
            int c = p_rem_key % 10;
            if (c < p_strlen(row)) { p_rem_edit_type(row[c]); audio_play_xmb_click(); }
        } else if (p_rem_key == 40) { p_rem_layer = (p_rem_layer + 1) % 3; audio_play_xmb_click(); }
        else if (p_rem_key == 41) { p_rem_edit_bs(); audio_play_xmb_back(); }
        else if (p_rem_key == 42) p_rem_edit_save();
    }
}

#endif
