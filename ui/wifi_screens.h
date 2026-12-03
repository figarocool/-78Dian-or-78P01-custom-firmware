/*
 * wifi_screens.h - Wi-Fi screens of the portrait PSP Phone UI (720x1280):
 *   PS_WIFI       on/off, status with signal bars, scan, networks found
 *                 (bars, padlock, WPA/WPA2/WEP...), saved networks, hidden network
 *   PS_WIFI_PASS  password (and SSID for hidden networks) with a full keyboard:
 *                 lowercase, UPPERCASE, digits and every ASCII symbol
 * Included by psp_phone_ui.h; the engine is mt6592_wifi.h.
 */
#ifndef WIFI_SCREENS_H
#define WIFI_SCREENS_H

/* ------------------------------------------------------- list screen */
enum { WI_TOGGLE = 0, WI_STATUS, WI_SCAN, WI_AP, WI_SAVED, WI_HIDDEN, WI_ADVANCED };
typedef struct { int kind, idx; } wifi_item_t;
static wifi_item_t p_wifi_items[3 + WIFI_MAX_AP + WIFI_MAX_SAVED + 2];
static int p_wifi_item_cnt, p_wifi_top;
static int p_wifi_opt_sel;

static void p_wifi_build_items(void) {
    int n = 0;
    p_wifi_items[n++] = (wifi_item_t){ WI_TOGGLE, 0 };
    if (wifi_enabled) {
        p_wifi_items[n++] = (wifi_item_t){ WI_STATUS, 0 };
        p_wifi_items[n++] = (wifi_item_t){ WI_SCAN, 0 };
        for (int i = 0; i < wifi_ap_cnt; i++) p_wifi_items[n++] = (wifi_item_t){ WI_AP, i };
        for (int s = 0; s < wifi_saved_cnt; s++) {
            int seen = 0;
            for (int i = 0; i < wifi_ap_cnt; i++) if (wifi_aps[i].saved == s) seen = 1;
            if (!seen) p_wifi_items[n++] = (wifi_item_t){ WI_SAVED, s };
        }
        p_wifi_items[n++] = (wifi_item_t){ WI_HIDDEN, 0 };
    }
    p_wifi_items[n++] = (wifi_item_t){ WI_ADVANCED, 0 };
    p_wifi_item_cnt = n;
    if (p_wifi_sel >= n) p_wifi_sel = n - 1;
    if (p_wifi_sel < 0) p_wifi_sel = 0;
}

static const char *wifi_state_text(void) {
    switch (wifi_state) {
    case WST_OFF:        return "DISATTIVATO";
    case WST_LOADING:    return "ACCENSIONE CHIP WI-FI...";
    case WST_STARTING:   return "AVVIO SERVIZIO WI-FI...";
    case WST_IDLE:       return "NON CONNESSO";
    case WST_CONNECTING: return "CONNESSIONE IN CORSO...";
    case WST_DHCP:       return "ASSOCIATO, RICHIESTA IP...";
    case WST_CONNECTED:  return "CONNESSO";
    default:             return wifi_msg[0] ? wifi_msg : "CONNESSIONE NON RIUSCITA";
    }
}

/* SSID trimmed to fit, case preserved */
static void p_wifi_ssid_fit(char *out, const char *ssid, int maxch) {
    int n = 0;
    while (ssid[n] && n < maxch) { char c = ssid[n]; out[n] = (c < 32 || c > 126) ? '?' : c; n++; }
    if (ssid[n] && n >= 2) { out[n - 1] = '.'; out[n - 2] = '.'; }
    out[n] = 0;
}

static void p_wifi_draw_ap_row(const phone_theme_t *th, int y, int sel, const char *ssid, int sec,
                               int signal, int saved, int current, int in_range) {
    fill_rect(frame_buf, 24, y, PW - 48, 100,
              sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
    draw_border(frame_buf, 24, y, PW - 48, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
    char name[24];
    p_wifi_ssid_fit(name, ssid, 19);
    draw_text_cs(frame_buf, 44, y + 16, name, 3,
                 sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
    char info[48];
    int n = 0;
    const char *parts[3] = { wifi_sec_names[sec], current ? "  CONNESSA" : saved ? "  SALVATA" : "",
                             !wifi_sec_supported(sec) ? "  NON SUPPORTATA" : !in_range ? "  FUORI PORTATA" : "" };
    for (int p = 0; p < 3; p++) for (const char *c = parts[p]; *c && n < 46; c++) info[n++] = *c;
    info[n] = 0;
    draw_text(frame_buf, 44, y + 62, info, 2, current ? 120 : th->acc_r, current ? 240 : th->acc_g, current ? 140 : th->acc_b, 245);
    if (in_range) draw_wifi_bars(frame_buf, PW - 120, y + 26, wifi_bars(signal), 2, 2);
    if (sec != WSEC_OPEN) draw_padlock(frame_buf, PW - 160, y + 40, th->acc_r, th->acc_g, th->acc_b);
}

static void p_render_wifi(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_wifi_build_items();
    p_draw_chrome("WI-FI", p_wifi_opt >= 0 ? "OK" : "SCEGLI", "INDIETRO", tick);
    const int y0 = 132, rowh = 108, rows = 9;
    if (p_wifi_sel < p_wifi_top) p_wifi_top = p_wifi_sel;
    if (p_wifi_sel >= p_wifi_top + rows) p_wifi_top = p_wifi_sel - rows + 1;
    for (int r = 0; r < rows && p_wifi_top + r < p_wifi_item_cnt; r++) {
        int i = p_wifi_top + r, y = y0 + r * rowh, sel = (i == p_wifi_sel);
        wifi_item_t it = p_wifi_items[i];
        const char *l = "", *v = "";
        char vbuf[48];
        if (it.kind == WI_AP) {
            wifi_ap_t *a = &wifi_aps[it.idx];
            int cur = (wifi_state == WST_CONNECTED || wifi_state == WST_DHCP) && wifi_streq(a->ssid, wifi_cur_ssid);
            p_wifi_draw_ap_row(th, y, sel, a->ssid, a->sec, a->signal, a->saved >= 0, cur, 1);
            continue;
        }
        if (it.kind == WI_SAVED) {
            wifi_net_t *s = &wifi_saved[it.idx];
            p_wifi_draw_ap_row(th, y, sel, s->ssid, s->sec, -100, 1, 0, 0);
            continue;
        }
        if (it.kind == WI_TOGGLE) { l = "WI-FI"; v = wifi_enabled ? "ATTIVO  (X PER SPEGNERE)" : "SPENTO  (X PER ACCENDERE)"; }
        else if (it.kind == WI_STATUS) {
            l = wifi_state_text();
            if ((wifi_state == WST_CONNECTED || wifi_state == WST_DHCP) && wifi_cur_ssid[0]) {
                int n = 0;
                for (const char *c = wifi_ip[0] ? wifi_ip : "IP IN ARRIVO"; *c && n < 20; c++) vbuf[n++] = *c;
                vbuf[n] = 0;
                v = vbuf;
            } else v = (wifi_state == WST_FAILED || wifi_msg[0]) ? wifi_msg : "";
        }
        else if (it.kind == WI_SCAN) {
            l = wifi_scanning ? "RICERCA IN CORSO..." : "CERCA RETI";
            int n = 0;
            vbuf[0] = 0;
            if (!wifi_scanning) {
                int c = wifi_ap_cnt;
                if (c >= 10) vbuf[n++] = '0' + c / 10;
                vbuf[n++] = '0' + c % 10;
                for (const char *t = c == 1 ? " RETE TROVATA" : " RETI TROVATE"; *t; t++) vbuf[n++] = *t;
                vbuf[n] = 0;
            }
            v = vbuf;
        }
        else if (it.kind == WI_HIDDEN) { l = "AGGIUNGI RETE NASCOSTA"; v = "NOME RETE + PASSWORD"; }
        else if (it.kind == WI_ADVANCED) { l = "IMPOSTAZIONI IP AVANZATE"; v = "DHCP / STATICO, IPV6, RETE USB"; }
        fill_rect(frame_buf, 24, y, PW - 48, 100,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 100, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 16, l, 3, sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        if (it.kind == WI_STATUS && (wifi_state == WST_CONNECTED || wifi_state == WST_DHCP)) {
            char name[24];
            p_wifi_ssid_fit(name, wifi_cur_ssid, 16);
            draw_text_cs(frame_buf, 44, y + 62, name, 2, 120, 240, 140, 255);
            draw_text(frame_buf, 44 + 18 * 12, y + 62, v, 2, th->acc_r, th->acc_g, th->acc_b, 245);
            draw_wifi_bars(frame_buf, PW - 120, y + 26, wifi_bars(wifi_cur_signal), 2, 2);
        } else {
            draw_text(frame_buf, 44, y + 62, v, 2, th->acc_r, th->acc_g, th->acc_b, 245);
        }
        if (it.kind == WI_TOGGLE) {
            int on = wifi_enabled;
            fill_rect(frame_buf, PW - 150, y + 30, 96, 44, on ? 60 : 90, on ? 190 : 90, on ? 90 : 100, 235);
            fill_rect(frame_buf, on ? PW - 98 : PW - 146, y + 34, 40, 36, 245, 245, 250, 245);
        }
    }
    /* scroll hint */
    if (p_wifi_item_cnt > rows) {
        int h = (rows * rowh) * rows / p_wifi_item_cnt;
        int pos = (rows * rowh - h) * p_wifi_top / (p_wifi_item_cnt - rows);
        fill_rect(frame_buf, PW - 14, y0 + pos, 6, h, th->acc_r, th->acc_g, th->acc_b, 200);
    }
    /* options popup for a saved network */
    if (p_wifi_opt >= 0) {
        static const char *const opts[3] = { "CONNETTI", "MODIFICA PASSWORD", "DIMENTICA RETE" };
        fill_rect(frame_buf, 60, 420, PW - 120, 420, 10, 14, 22, 235);
        draw_border(frame_buf, 60, 420, PW - 120, 420, 3, th->acc_r, th->acc_g, th->acc_b, 240);
        wifi_item_t it = p_wifi_items[p_wifi_opt];
        const char *ssid = it.kind == WI_AP ? wifi_aps[it.idx].ssid : wifi_saved[it.idx].ssid;
        char name[24];
        p_wifi_ssid_fit(name, ssid, 18);
        draw_text_cs(frame_buf, 90, 446, name, 3, 240, 248, 255, 255);
        for (int o = 0; o < 3; o++) {
            int y = 520 + o * 100, sel = (o == p_wifi_opt_sel);
            fill_rect(frame_buf, 90, y, PW - 180, 84, sel ? th->hi_r : 40, sel ? th->hi_g : 46, sel ? th->hi_b : 60, 240);
            draw_text(frame_buf, 120, y + 28, opts[o], 3, sel ? th->hi_fg_r : 230, sel ? th->hi_fg_g : 235, sel ? th->hi_fg_b : 245, 255);
        }
    }
}

/* --------------------------------------------------- password screen */
static char p_wpass_ssid[33];
static char p_wpass_txt[65];
static int  p_wpass_len, p_wpass_sec, p_wpass_hidden, p_wpass_field; /* field 0 = SSID (hidden), 1 = password */
static int  p_wpass_show, p_wpass_layer, p_wpass_key;               /* layer 0 abc, 1 ABC, 2 symbols */
static const char *p_wpass_err = "";

static const char *const p_wkbd[3][4] = {
    { "1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm.-_" },
    { "1234567890", "QWERTYUIOP", "ASDFGHJKL@", "ZXCVBNM.-_" },
    { "!\"#$%&'()*", "+,-./:;<=>", "?@[\\]^_`{|", "}~" },
};
static const char *const p_wfn[5] = { "MAIUSC", "#+=", "SPAZIO", "CANC", "MOSTRA" };
#define WKEY_W 64
#define WKEY_H 84
#define WKEY_Y0 560

static int p_wkbd_row_len(int r) { return p_strlen(p_wkbd[p_wpass_layer][r]); }

static void p_wifi_open_pass(const char *ssid, int sec, int hidden, const char *prefill) {
    p_strcpy(p_wpass_ssid, ssid, sizeof(p_wpass_ssid));
    p_strcpy(p_wpass_txt, prefill ? prefill : "", sizeof(p_wpass_txt));
    p_wpass_len = p_strlen(p_wpass_txt);
    p_wpass_sec = sec;
    p_wpass_hidden = hidden;
    p_wpass_field = hidden ? 0 : 1;
    p_wpass_show = 0;
    p_wpass_layer = 0;
    p_wpass_key = 11;
    p_wpass_err = "";
    p_screen = PS_WIFI_PASS;
}

static void p_wpass_type(char c) {
    char *buf = p_wpass_field == 0 ? p_wpass_ssid : p_wpass_txt;
    int cap = p_wpass_field == 0 ? 32 : 64;
    int len = p_strlen(buf);
    if (len < cap) { buf[len] = c; buf[len + 1] = 0; }
    p_wpass_len = p_strlen(p_wpass_txt);
    p_wpass_err = "";
}
static void p_wpass_backspace(void) {
    char *buf = p_wpass_field == 0 ? p_wpass_ssid : p_wpass_txt;
    int len = p_strlen(buf);
    if (len > 0) buf[len - 1] = 0;
    p_wpass_len = p_strlen(p_wpass_txt);
}

static int p_wpass_valid(void) {
    int n = p_wpass_len;
    if (!p_wpass_ssid[0]) { p_wpass_err = "SCRIVI IL NOME DELLA RETE"; return 0; }
    if (!wifi_sec_supported(p_wpass_sec)) { p_wpass_err = "SICUREZZA NON SUPPORTATA"; return 0; }
    if (p_wpass_sec == WSEC_OPEN) return 1;
    if (p_wpass_sec == WSEC_WEP) {
        if (n == 5 || n == 13 || wifi_is_hex(p_wpass_txt, 10) || wifi_is_hex(p_wpass_txt, 26)) return 1;
        p_wpass_err = "WEP: 5 O 13 CARATTERI (10/26 HEX)";
        return 0;
    }
    if ((n >= 8 && n <= 63) || wifi_is_hex(p_wpass_txt, 64)) return 1;
    p_wpass_err = "WPA: DA 8 A 63 CARATTERI";
    return 0;
}

static void p_wpass_submit(void) {
    if (!p_wpass_valid()) return;
    wifi_add_and_connect(p_wpass_ssid, p_wpass_sec, p_wpass_sec == WSEC_OPEN ? "" : p_wpass_txt, p_wpass_hidden);
    p_screen = PS_WIFI;
    p_wifi_sel = 1;
    audio_play_xmb_confirm();
}

static void p_render_wifi_pass(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome(p_wpass_hidden ? "RETE NASCOSTA" : "PASSWORD WI-FI", "CONNETTI", "INDIETRO", tick);
    /* network name */
    int fy = 140;
    fill_rect(frame_buf, 24, fy, PW - 48, 96, th->title_r, th->title_g, th->title_b, p_wpass_field == 0 ? 240 : 200);
    draw_border(frame_buf, 24, fy, PW - 48, 96, p_wpass_field == 0 ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
    draw_text(frame_buf, 44, fy + 12, "NOME RETE (SSID)", 2, th->acc_r, th->acc_g, th->acc_b, 240);
    char name[28];
    p_wifi_ssid_fit(name, p_wpass_ssid[0] ? p_wpass_ssid : "", 24);
    draw_text_cs(frame_buf, 44, fy + 46, p_wpass_ssid[0] ? name : (p_wpass_hidden ? "scrivi il nome..." : ""), 3,
                 th->t_fg_r, th->t_fg_g, th->t_fg_b, p_wpass_ssid[0] ? 255 : 150);
    /* security */
    int sy = fy + 108;
    fill_rect(frame_buf, 24, sy, PW - 48, 70, th->title_r, th->title_g, th->title_b, 200);
    draw_text(frame_buf, 44, sy + 12, "SICUREZZA:", 2, th->acc_r, th->acc_g, th->acc_b, 240);
    draw_text(frame_buf, 200, sy + 12, wifi_sec_names[p_wpass_sec], 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    if (p_wpass_hidden) draw_text(frame_buf, 44, sy + 42, "L / R  CAMBIA TIPO", 2, th->txt_r, th->txt_g, th->txt_b, 200);
    /* password */
    int py = sy + 82;
    if (wifi_sec_needs_pass(p_wpass_sec)) {
        fill_rect(frame_buf, 24, py, PW - 48, 96, th->title_r, th->title_g, th->title_b, p_wpass_field == 1 ? 240 : 200);
        draw_border(frame_buf, 24, py, PW - 48, 96, p_wpass_field == 1 ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, 44, py + 12, "PASSWORD", 2, th->acc_r, th->acc_g, th->acc_b, 240);
        char shown[66];
        int n = 0, start = p_wpass_len > 30 ? p_wpass_len - 30 : 0;
        for (int i = start; i < p_wpass_len; i++) shown[n++] = p_wpass_show ? p_wpass_txt[i] : '*';
        if ((tick >> 4) & 1) shown[n++] = '_';
        shown[n] = 0;
        draw_text_cs(frame_buf, 44, py + 46, shown, 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        /* length counter */
        char cnt[8]; int c = 0;
        if (p_wpass_len >= 10) cnt[c++] = '0' + p_wpass_len / 10;
        cnt[c++] = '0' + p_wpass_len % 10; cnt[c] = 0;
        draw_text(frame_buf, PW - 100, py + 12, cnt, 2, th->acc_r, th->acc_g, th->acc_b, 220);
    } else {
        draw_text(frame_buf, 44, py + 30, "RETE APERTA: NESSUNA PASSWORD", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 230);
    }
    if (p_wpass_err[0]) draw_text(frame_buf, 44, WKEY_Y0 - 40, p_wpass_err, 2, 255, 120, 110, 255);
    /* keyboard */
    for (int r = 0; r < 4; r++) {
        const char *row = p_wkbd[p_wpass_layer][r];
        int rl = p_strlen(row);
        int x0 = (PW - rl * (WKEY_W + 6)) / 2, y = WKEY_Y0 + r * (WKEY_H + 8);
        for (int c = 0; c < rl; c++) {
            int kx = x0 + c * (WKEY_W + 6), sel = (p_wpass_key == r * 10 + c);
            fill_rect(frame_buf, kx, y, WKEY_W, WKEY_H, sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 245 : 215);
            draw_border(frame_buf, kx, y, WKEY_W, WKEY_H, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
            char ks[2] = { row[c], 0 };
            draw_text_cs(frame_buf, kx + 17, y + 24, ks, 5, sel ? th->hi_fg_r : th->t_fg_r, sel ? th->hi_fg_g : th->t_fg_g, sel ? th->hi_fg_b : th->t_fg_b, 255);
        }
    }
    int fy2 = WKEY_Y0 + 4 * (WKEY_H + 8);
    for (int f = 0; f < 5; f++) {
        int kx = 18 + f * 138, sel = (p_wpass_key == 40 + f);
        const char *lbl = f == 0 ? (p_wpass_layer == 1 ? "minusc" : "MAIUSC") : f == 1 ? (p_wpass_layer == 2 ? "abc" : "#+=")
                        : f == 4 ? (p_wpass_show ? "NASCONDI" : "MOSTRA") : p_wfn[f];
        fill_rect(frame_buf, kx, fy2, 130, 80, f == 3 ? 185 : (sel ? th->hi_r : th->title_r), f == 3 ? 52 : (sel ? th->hi_g : th->title_g), f == 3 ? 52 : (sel ? th->hi_b : th->title_b), sel ? 250 : 220);
        draw_border(frame_buf, kx, fy2, 130, 80, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        int lw = p_strlen(lbl) * 12;
        draw_text_cs(frame_buf, kx + (130 - lw) / 2, fy2 + 30, lbl, 2, 245, 248, 255, 255);
    }
}

/* key index: 0..39 = row*10+col on the letter rows, 40..44 = function row */
static void p_wpass_press(int key) {
    if (key >= 40) {
        int f = key - 40;
        if (f == 0) p_wpass_layer = p_wpass_layer == 1 ? 0 : 1;
        else if (f == 1) p_wpass_layer = p_wpass_layer == 2 ? 0 : 2;
        else if (f == 2) p_wpass_type(' ');
        else if (f == 3) p_wpass_backspace();
        else p_wpass_show = !p_wpass_show;
        return;
    }
    int r = key / 10, c = key % 10;
    if (c < p_wkbd_row_len(r)) p_wpass_type(p_wkbd[p_wpass_layer][r][c]);
}

static void p_wpass_move(int dr, int dc) {
    int r = p_wpass_key >= 40 ? 4 : p_wpass_key / 10, c = p_wpass_key >= 40 ? (p_wpass_key - 40) * 2 : p_wpass_key % 10;
    r = (r + dr + 5) % 5;
    if (r == 4) { int f = (c + dc * 2) / 2; if (f < 0) f = 4; if (f > 4) f = 0; p_wpass_key = 40 + f; return; }
    int rl = p_wkbd_row_len(r);
    c = (c + dc + rl) % rl;
    if (c >= rl) c = rl - 1;
    p_wpass_key = r * 10 + c;
}

static void p_wpass_touch(int tx, int ty) {
    if (ty >= 140 && ty < 236 && p_wpass_hidden) { p_wpass_field = 0; return; }
    if (ty >= 248 && ty < 318 && p_wpass_hidden) { p_wpass_sec = (p_wpass_sec + 1) % WSEC_NUM; return; }
    if (ty >= 330 && ty < 426) { p_wpass_field = 1; return; }
    for (int r = 0; r < 4; r++) {
        int rl = p_wkbd_row_len(r);
        int x0 = (PW - rl * (WKEY_W + 6)) / 2, y = WKEY_Y0 + r * (WKEY_H + 8);
        if (ty >= y && ty < y + WKEY_H && tx >= x0) {
            int c = (tx - x0) / (WKEY_W + 6);
            if (c < rl) { p_wpass_key = r * 10 + c; p_wpass_press(p_wpass_key); audio_play_xmb_click(); }
            return;
        }
    }
    int fy2 = WKEY_Y0 + 4 * (WKEY_H + 8);
    if (ty >= fy2 && ty < fy2 + 80) {
        int f = (tx - 18) / 138;
        if (f >= 0 && f < 5) { p_wpass_key = 40 + f; p_wpass_press(p_wpass_key); audio_play_xmb_click(); }
    }
}

static void p_wpass_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_WIFI; audio_play_xmb_back(); return; }
    if (pin == 114) p_wpass_move(-1, 0);
    else if (pin == 82) p_wpass_move(1, 0);
    else if (pin == 83) p_wpass_move(0, -1);
    else if (pin == 81) p_wpass_move(0, 1);
    else if (pin == 167) { p_wpass_press(p_wpass_key); audio_play_xmb_click(); return; }
    else if (pin == 168) { p_wpass_backspace(); audio_play_xmb_back(); return; }
    else if (pin == 5) { p_wpass_show = !p_wpass_show; }
    else if (pin == 11) { p_wpass_submit(); return; }
    else if (pin == 117 || pin == 118) {
        if (p_wpass_hidden) p_wpass_sec = (p_wpass_sec + (pin == 118 ? 1 : WSEC_NUM - 1)) % WSEC_NUM;
        else p_wpass_layer = (p_wpass_layer + 1) % 3;
    } else if (pin == 3) return;
    audio_play_xmb_click();
}

/* ------------------------------------------------- list screen input */
static void p_wifi_activate(int i) {
    if (i < 0 || i >= p_wifi_item_cnt) return;
    wifi_item_t it = p_wifi_items[i];
    if (it.kind == WI_TOGGLE) wifi_set_enabled(!wifi_enabled);
    else if (it.kind == WI_SCAN) wifi_scan();
    else if (it.kind == WI_STATUS) { if (wifi_state == WST_IDLE || wifi_state == WST_FAILED) wifi_scan(); }
    else if (it.kind == WI_HIDDEN) p_wifi_open_pass("", WSEC_WPA2, 1, "");
    else if (it.kind == WI_ADVANCED) p_screen = PS_NET;
    else if (it.kind == WI_SAVED) { p_wifi_opt = i; p_wifi_opt_sel = 0; }
    else if (it.kind == WI_AP) {
        wifi_ap_t *a = &wifi_aps[it.idx];
        if (!wifi_sec_supported(a->sec)) { wifi_msg = "SICUREZZA NON SUPPORTATA DAL CHIP"; return; }
        if (a->saved >= 0) { p_wifi_opt = i; p_wifi_opt_sel = 0; return; }
        if (a->sec == WSEC_OPEN) { wifi_add_and_connect(a->ssid, WSEC_OPEN, "", 0); p_wifi_sel = 1; }
        else p_wifi_open_pass(a->ssid, a->sec, 0, "");
    }
}

static void p_wifi_option(int o) {
    wifi_item_t it = p_wifi_items[p_wifi_opt];
    int s = it.kind == WI_AP ? wifi_aps[it.idx].saved : it.idx;
    p_wifi_opt = -1;
    if (s < 0 || s >= wifi_saved_cnt) return;
    if (o == 0) { wifi_connect_saved(s); p_wifi_sel = 1; }
    else if (o == 1) p_wifi_open_pass(wifi_saved[s].ssid, wifi_saved[s].sec, wifi_saved[s].hidden, wifi_saved[s].pass);
    else wifi_forget(s);
}

static void p_wifi_touch(int tx, int ty) {
    if (p_wifi_opt >= 0) {
        int o = (ty - 520) / 100;
        if (ty >= 520 && o >= 0 && o < 3) p_wifi_option(o);
        else if (ty < 420 || ty > 840) p_wifi_opt = -1;
        return;
    }
    int r = (ty - 132) / 108;
    if (ty >= 132 && r >= 0 && r < 9 && p_wifi_top + r < p_wifi_item_cnt) {
        p_wifi_sel = p_wifi_top + r;
        audio_play_xmb_confirm();
        p_wifi_activate(p_wifi_sel);
    }
    (void)tx;
}

static void p_wifi_key_input(int pin) {
    if (p_wifi_opt >= 0) {
        if (pin == 92 || pin == 6) { p_wifi_opt = -1; audio_play_xmb_back(); }
        else if (pin == 82) { p_wifi_opt_sel = (p_wifi_opt_sel + 1) % 3; audio_play_xmb_click(); }
        else if (pin == 114 || pin == 168) { p_wifi_opt_sel = (p_wifi_opt_sel + 2) % 3; audio_play_xmb_click(); }
        else if (pin == 167) { audio_play_xmb_confirm(); p_wifi_option(p_wifi_opt_sel); }
        return;
    }
    if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
    else if (pin == 82) { p_wifi_sel = (p_wifi_sel + 1) % p_wifi_item_cnt; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_wifi_sel = (p_wifi_sel + p_wifi_item_cnt - 1) % p_wifi_item_cnt; audio_play_xmb_click(); }
    else if (pin == 167) { audio_play_xmb_confirm(); p_wifi_activate(p_wifi_sel); }
    else if (pin == 5) { wifi_scan(); audio_play_xmb_click(); }   /* TRIANGLE = cerca */
}

#endif
