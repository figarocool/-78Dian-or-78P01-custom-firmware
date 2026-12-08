/*
 * modem_screens.h - Portrait UI screens for MT6592 Dual SIM Modem:
 *   PS_MODEM    SIM 1/2 status, 2G/3G mode (AT+ERAT), radio bands (AT+EPBSE),
 *               PIN/PUK unlock entry, IMEI, signal & operator info
 *   PS_SIM_PIN  Numeric keypad for SIM PIN / PUK entry (auto-shown at boot if locked)
 */
#ifndef MODEM_SCREENS_H
#define MODEM_SCREENS_H

static int  p_mod_pin_sim = 0;
static int  p_mod_pin_step = 0; /* 0 = enter PIN or PUK, 1 = enter new PIN after PUK */
static int  p_mod_imei_mode = 0; /* 0 = PIN/PUK entry, 1 = MTK Engineer IMEI restore (15 digits) */
static char p_mod_puk_buf[12];
static char p_mod_pin_buf[20];
static int  p_mod_pad_sel = 4;

#define P_MOD_ROWS 8

static void p_open_sim_pin(int sim) {
    p_mod_imei_mode = 0;
    p_mod_pin_sim = sim ? 1 : 0;
    p_mod_pin_step = 0;
    p_mod_puk_buf[0] = 0;
    p_mod_pin_buf[0] = 0;
    md_pin_err[0] = 0;
    p_mod_pad_sel = 4;
    p_screen = PS_SIM_PIN;
}

static void p_open_imei_restore(int sim) {
    p_mod_imei_mode = 1;
    p_mod_pin_sim = sim ? 1 : 0;
    p_mod_pin_step = 0;
    p_mod_pin_buf[0] = 0;
    md_pin_err[0] = 0;
    p_mod_pad_sel = 4;
    p_screen = PS_SIM_PIN;
}

static void p_modem_activate(int row) {
    if (row == 0) { md_cycle_sim_mode(); }
    else if (row == 1) { md_rat_mode = (md_rat_mode + 1) % 3; md_apply_rat(); }
    else if (row == 2) { md_band_preset = (md_band_preset + 1) % 4; md_apply_bands(); }
    else if (row == 3) { p_open_sim_pin(0); }
    else if (row == 4) { p_open_sim_pin(1); }
    else if (row == 5) { p_open_imei_restore(md_sim_mode == 1 ? 1 : 0); }
    else if (row == 6) { md_set_airplane(!opt_airplane); }
    else if (row == 7) { md_boot_tried = 0; md_boot_start(); }
}

static void p_render_modem(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("GESTIONE DUAL SIM & RETE", "CAMBIA", "INDIETRO", tick);

    const char *labels[P_MOD_ROWS] = {
        "MODALITA SIM",
        "MODALITA RETE (2G/3G)",
        "BANDE RADIO",
        "PIN / PUK SIM 1",
        "PIN / PUK SIM 2",
        "RIPRISTINO IMEI (MTK)",
        "MODALITA AEREO",
        "MODEM MD1 (RIAVVIA)"
    };
    const char *vals[P_MOD_ROWS] = {
        md_sim_mode_str(),
        md_rat_str(),
        md_band_str(),
        md_sim_state_str(md_sim_state[0]),
        md_sim_state_str(md_sim_state[1]),
        "AT+EGMR (SIM 1 / SIM 2)",
        opt_airplane ? "ATTIVA (RADIO SPENTA)" : "OFF (RADIO ATTIVA)",
        md_hw_state
    };
    for (int i = 0; i < P_MOD_ROWS; i++) {
        int y = 136 + i * 86;
        int sel = (i == p_mod_sel);
        fill_rect(frame_buf, 24, y, PW - 48, 78,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 78, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 10, labels[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 44, y + 46, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }

    int y = 136 + P_MOD_ROWS * 86 + 10;
    static char l1[64], l2[64];
    char *o, *e;
    o = l1; e = l1 + sizeof(l1) - 1;
    o = chg_put(o, e, "RETE: ");
    o = chg_put(o, e, md_operator[0] ? md_operator : md_registration_label());
    o = chg_put(o, e, "  SEGNALE: ");
    if (md_csq_rssi == 99) o = chg_put(o, e, "N/D");
    else { o = chg_put_int(o, e, md_sig_bars); o = chg_put(o, e, "/5"); }
    *o = 0;

    o = l2; e = l2 + sizeof(l2) - 1;
    o = chg_put(o, e, "IMEI: "); o = chg_put(o, e, md_imei[0] ? md_imei : "--"); *o = 0;

    draw_text(frame_buf, 36, y,      l1, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 36, y + 34, l2, 2, th->acc_r, th->acc_g, th->acc_b, 230);
}

static void p_modem_touch(int tx, int ty) {
    (void)tx;
    int r = (ty - 136) / 86;
    if (ty >= 136 && r >= 0 && r < P_MOD_ROWS) { p_mod_sel = r; audio_play_xmb_confirm(); p_modem_activate(r); }
}

static void p_modem_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_MENU12; audio_play_xmb_back(); }
    else if (pin == 82) { p_mod_sel = (p_mod_sel + 1) % P_MOD_ROWS; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_mod_sel = (p_mod_sel + P_MOD_ROWS - 1) % P_MOD_ROWS; audio_play_xmb_click(); }
    else if (pin == 167) { audio_play_xmb_confirm(); p_modem_activate(p_mod_sel); }
}

/* ---- PIN / PUK & MTK IMEI numeric keypad screen ---- */
static void p_sim_pin_digit(char d) {
    if (p_mod_imei_mode) {
        int n = p_strlen(p_mod_pin_buf);
        if (n < 15) { p_mod_pin_buf[n] = d; p_mod_pin_buf[n + 1] = 0; }
        return;
    }
    char *b = (md_sim_state[p_mod_pin_sim] == SIM_ST_PUK && p_mod_pin_step == 0) ? p_mod_puk_buf : p_mod_pin_buf;
    int n = p_strlen(b);
    if (n < 8) { b[n] = d; b[n + 1] = 0; }
}

static void p_sim_pin_bs(void) {
    char *b = (!p_mod_imei_mode && md_sim_state[p_mod_pin_sim] == SIM_ST_PUK && p_mod_pin_step == 0) ? p_mod_puk_buf : p_mod_pin_buf;
    int n = p_strlen(b);
    if (n > 0) b[n - 1] = 0;
}

static void p_sim_pin_ok(void) {
    if (p_mod_imei_mode) {
        if (p_strlen(p_mod_pin_buf) != 15) { md_strcpy(md_pin_err, "SERVONO 15 CIFRE", sizeof(md_pin_err)); return; }
        if (!md_imei_luhn_ok(p_mod_pin_buf)) { md_strcpy(md_pin_err, "IMEI NON VALIDO (LUHN)", sizeof(md_pin_err)); return; }
        md_write_imei(p_mod_pin_sim, p_mod_pin_buf);
        audio_play_xmb_confirm();
        p_mod_imei_mode = 0;
        p_screen = PS_MODEM;
        return;
    }
    if (md_sim_state[p_mod_pin_sim] == SIM_ST_PUK && p_mod_pin_step == 0) {
        if (p_strlen(p_mod_puk_buf) < 8) { md_strcpy(md_pin_err, "PUK: 8 CIFRE", sizeof(md_pin_err)); return; }
        p_mod_pin_step = 1;
        p_mod_pin_buf[0] = 0;
        md_pin_err[0] = 0;
        return;
    }
    if (p_strlen(p_mod_pin_buf) < 4) { md_strcpy(md_pin_err, "MINIMO 4 CIFRE", sizeof(md_pin_err)); return; }
    if (md_sim_state[p_mod_pin_sim] == SIM_ST_PUK)
        md_submit_pin(p_mod_pin_sim, p_mod_puk_buf, p_mod_pin_buf);
    else
        md_submit_pin(p_mod_pin_sim, p_mod_pin_buf, (const char *)0);
    audio_play_xmb_confirm();
    /* Keep the isolated SIM keypad visible while the modem validates the
     * code. In theft-lock mode the main UI remains locked until SIM READY. */
    p_screen = (sec_locked && sec_sim_unlock_active) ? PS_SIM_PIN : PS_MODEM;
}

static void p_render_sim_pin(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int is_puk = !p_mod_imei_mode && (md_sim_state[p_mod_pin_sim] == SIM_ST_PUK);
    const char *title = p_mod_imei_mode
        ? (p_mod_pin_sim == 0 ? "RIPRISTINO IMEI SIM 1" : "RIPRISTINO IMEI SIM 2")
        : (is_puk
            ? (p_mod_pin_step == 0 ? "INSERISCI PUK SIM" : "NUOVO PIN SIM")
            : (p_mod_pin_sim == 0 ? "PIN SIM 1" : "PIN SIM 2"));
    p_draw_chrome(title, "OK", p_mod_imei_mode ? "INDIETRO" : "SALTA", tick);

    char *b = (is_puk && p_mod_pin_step == 0) ? p_mod_puk_buf : p_mod_pin_buf;
    char disp[20];
    int n = p_strlen(b);
    if (p_mod_imei_mode) {
        for (int i = 0; i < n && i < 15; i++) disp[i] = b[i];
        disp[n] = 0;
    } else {
        for (int i = 0; i < n && i < 11; i++) disp[i] = '*';
        disp[n] = 0;
    }

    fill_rect(frame_buf, 60, 168, PW - 120, 96, 16, 22, 34, 235);
    draw_border(frame_buf, 60, 168, PW - 120, 96, 2, th->acc_r, th->acc_g, th->acc_b, 230);
    draw_text(frame_buf, 84, 200, disp[0] ? disp : (p_mod_imei_mode ? "15 CIFRE IMEI..." : "____"),
              p_mod_imei_mode ? 3 : 4, 255, 255, 255, 255);
    if (p_mod_imei_mode) {
        fill_rect(frame_buf, 60, 276, 260, 52, th->title_r, th->title_g, th->title_b, 220);
        draw_border(frame_buf, 60, 276, 260, 52, 2, th->acc_r, th->acc_g, th->acc_b, 220);
        draw_text(frame_buf, 78, 294, p_mod_pin_sim == 0 ? "CAMBIA -> SIM 2" : "CAMBIA -> SIM 1", 2, 130, 235, 255, 255);
    }
    if (md_pin_err[0]) draw_text(frame_buf, 340, 294, md_pin_err, 2, 255, 110, 110, 255);

    static const char *const keys[12] = {"1","2","3","4","5","6","7","8","9","CANC","0","OK"};
    for (int i = 0; i < 12; i++) {
        int r = i / 3, c = i % 3;
        int x = 60 + c * 204, y = 360 + r * 140;
        int sel = (i == p_mod_pad_sel);
        fill_rect(frame_buf, x, y, 184, 120,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 245 : 195);
        draw_border(frame_buf, x, y, 184, 120, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, x + (i == 9 ? 36 : 74), y + 44, keys[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
    }
}

static void p_sim_pin_touch(int tx, int ty) {
    if (p_mod_imei_mode && tx >= 60 && tx <= 320 && ty >= 276 && ty <= 328) {
        p_mod_pin_sim = !p_mod_pin_sim;
        md_pin_err[0] = 0;
        audio_play_xmb_click();
        return;
    }
    if (tx < 60 || tx >= 672 || ty < 360 || ty >= 920) return;
    int c = (tx - 60) / 204, r = (ty - 360) / 140;
    int idx = r * 3 + c;
    if (idx < 0 || idx >= 12) return;
    p_mod_pad_sel = idx;
    if (idx < 9) { audio_play_xmb_click(); p_sim_pin_digit((char)('1' + idx)); }
    else if (idx == 9) { audio_play_xmb_back(); p_sim_pin_bs(); }
    else if (idx == 10) { audio_play_xmb_click(); p_sim_pin_digit('0'); }
    else if (idx == 11) p_sim_pin_ok();
}

static void p_sim_pin_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = p_mod_imei_mode ? PS_MODEM : PS_HOME; p_mod_imei_mode = 0; audio_play_xmb_back(); }
    else if (p_mod_imei_mode && (pin == 117 || pin == 118)) { p_mod_pin_sim = !p_mod_pin_sim; audio_play_xmb_click(); }
    else if (pin == 83) { p_mod_pad_sel = (p_mod_pad_sel + 11) % 12; audio_play_xmb_click(); }
    else if (pin == 81) { p_mod_pad_sel = (p_mod_pad_sel + 1) % 12; audio_play_xmb_click(); }
    else if (pin == 82) { p_mod_pad_sel = (p_mod_pad_sel + 3) % 12; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_mod_pad_sel = (p_mod_pad_sel + 9) % 12; audio_play_xmb_click(); }
    else if (pin == 167) {
        int idx = p_mod_pad_sel;
        if (idx < 9) { audio_play_xmb_click(); p_sim_pin_digit((char)('1' + idx)); }
        else if (idx == 9) { audio_play_xmb_back(); p_sim_pin_bs(); }
        else if (idx == 10) { audio_play_xmb_click(); p_sim_pin_digit('0'); }
        else if (idx == 11) p_sim_pin_ok();
    }
}

#endif
