/* IMPOSTAZIONI > BATTERIA > RICARICA: charging settings + live readings.
 * Included from psp_phone_ui.h next to wifi_screens.h. */


#define P_CHG_ROWS 5

static void cfg_save(void);
static void battery_fixer_run(void);

static void p_charge_activate(int row) {
    if (row == 1) chg_pc_limit = (chg_pc_limit + 1) % 3;
    else if (row == 2) chg_cur_code = (chg_cur_code + 1) % CHG_CUR_STEPS;
    else if (row == 3) { chg_pc_limit = 0; chg_cur_code = 0; }   /* Android: 500 / 550 mA */
    else if (row == 4) { battery_fixer_run(); return; }
    else return;
    chg_reapply = 1;
    cfg_save();
}

static void p_render_charge(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("RICARICA BATTERIA", "CAMBIA", "INDIETRO", tick);

    const char *state = chg_full_latch ? "100% - RICARICA ARRESTATA" :
                        (chg_state == 1 ? "IN CARICA" : (chg_state == 2 ? "CARICA COMPLETA" : "NON IN CARICA"));
    const char *labels[P_CHG_ROWS] = { state, "LIMITE DA PORTA PC", "CORRENTE DI CARICA", "VALORI ANDROID ORIGINALI", "BATTERY FIXER (RESET CHIP)" };
    const char *vals[P_CHG_ROWS] = { charge_summary(), chg_pc_limit_str[chg_pc_limit % 3],
                                     charge_current_str(), "500 MA DA PC / 550 MA", bat_fixer_msg };
    for (int i = 0; i < P_CHG_ROWS; i++) {
        int y = 140 + i * 102;
        int sel = (i == p_chg_sel);
        fill_rect(frame_buf, 24, y, PW - 48, 90,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 90, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 14, labels[i], 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 44, y + 54, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }

    /* live details */
    static char l1[48], l2[48], l3[48];
    char *o, *e;
    o = l1; e = l1 + sizeof(l1) - 1;
    o = chg_put(o, e, "CARICATORE: ");
    o = chg_put(o, e, chg_last_pc == 1 ? "PORTA PC" : (chg_last_pc == 0 ? "ALIMENTATORE" : "--"));
    o = chg_put(o, e, "  ");
    o = chg_put_volt(o, e, chg_meas_vchr); *o = 0;
    o = l2; e = l2 + sizeof(l2) - 1;
    o = chg_put(o, e, "TEMPERATURA BATTERIA: ");
    if (chg_meas_temp == 255) o = chg_put(o, e, "--");
    else { o = chg_put_int(o, e, chg_meas_temp); o = chg_put(o, e, " C"); }
    if (chg_hot_limited) o = chg_put(o, e, " (CALDA: 550 MA)");
    *o = 0;
    o = l3; e = l3 + sizeof(l3) - 1;
    o = chg_put(o, e, "FAN5405 STATO 0X");
    { static const char hx[] = "0123456789ABCDEF"; int r = charger_register < 0 ? 0 : charger_register;
      if (o < e) *o++ = hx[(r >> 4) & 15]; if (o < e) *o++ = hx[r & 15]; }
    o = chg_put(o, e, fan5405_setup_result < 0 ? "  I2C ERRORE" : "  I2C OK");
    *o = 0;
    int y = 140 + P_CHG_ROWS * 102 + 16;
    draw_text(frame_buf, 40, y,       l1, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, y + 40,  l2, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 40, y + 80,  l3, 2, th->txt_r, th->txt_g, th->txt_b, 230);
    draw_text(frame_buf, 40, y + 132, "LA CORRENTE MISURATA ALIMENTA", 2, th->acc_r, th->acc_g, th->acc_b, 230);
    draw_text(frame_buf, 40, y + 166, "BATTERIA + TELEFONO ACCESO.", 2, th->acc_r, th->acc_g, th->acc_b, 230);
    draw_text(frame_buf, 40, y + 200, "SE LA TENSIONE SALE, CARICA.", 2, th->acc_r, th->acc_g, th->acc_b, 230);
}

static void p_charge_touch(int tx, int ty) {
    (void)tx;
    int r = (ty - 140) / 102;
    if (ty >= 140 && r >= 0 && r < P_CHG_ROWS) { p_chg_sel = r; audio_play_xmb_confirm(); p_charge_activate(r); }
}

static void p_charge_key_input(int pin) {
    if (pin == 92 || pin == 6) { p_screen = PS_SETTINGS; audio_play_xmb_back(); }
    else if (pin == 82) { p_chg_sel = (p_chg_sel + 1) % P_CHG_ROWS; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_chg_sel = (p_chg_sel + P_CHG_ROWS - 1) % P_CHG_ROWS; audio_play_xmb_click(); }
    else if (pin == 167) { audio_play_xmb_confirm(); p_charge_activate(p_chg_sel); }
}
