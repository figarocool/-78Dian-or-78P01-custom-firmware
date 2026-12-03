/*
 * bt_screens.h - Portrait Bluetooth manager screen (PS_BT).
 * Toggle ON/OFF, visibility, scan nearby devices, pair & connect.
 */
#ifndef BT_SCREENS_H
#define BT_SCREENS_H

static void p_bt_activate(int row) {
    if (row == 0) bt_power_set(!bt_enabled);
    else if (row == 1) bt_toggle_vis();
    else if (row == 2) bt_scan();
    else {
        int di = row - 3;
        if (di >= 0 && di < bt_dev_cnt) bt_connect_dev(di);
    }
}

static void p_render_bt(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("BLUETOOTH", "SELEZIONA", "INDIETRO", tick);

    int total = 3 + (bt_enabled ? bt_dev_cnt : 0);
    if (p_bt_sel >= total) p_bt_sel = total - 1;
    if (p_bt_sel < 0) p_bt_sel = 0;

    const char *top_lbl[3] = { "BLUETOOTH", "VISIBILE AGLI ALTRI", "CERCA DISPOSITIVI" };
    const char *top_val[3] = {
        bt_enabled ? "ATTIVO" : "DISATTIVATO",
        bt_discoverable ? "SI (VISIBILE)" : "NO (NASCOSTO)",
        bt_msg
    };

    for (int i = 0; i < total && i < 8; i++) {
        int y = 148 + i * 112;
        int sel = (i == p_bt_sel);
        const char *lbl = i < 3 ? top_lbl[i] : bt_devs[i - 3].name;
        const char *val = i < 3 ? top_val[i]
            : (bt_devs[i - 3].connected ? "CONNESSO" : bt_devs[i - 3].mac);
        fill_rect(frame_buf, 24, y, PW - 48, 98,
                  sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g, sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 24, y, PW - 48, 98, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 200);
        draw_text(frame_buf, 44, y + 16, lbl, 3,
                  sel ? th->hi_fg_r : th->txt_r, sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        draw_text(frame_buf, 44, y + 58, val, 2, th->acc_r, th->acc_g, th->acc_b, 245);
    }
}

static void p_bt_touch(int tx, int ty) {
    (void)tx;
    int total = 3 + (bt_enabled ? bt_dev_cnt : 0);
    int r = (ty - 148) / 112;
    if (ty >= 148 && r >= 0 && r < total && r < 8) {
        p_bt_sel = r;
        audio_play_xmb_confirm();
        p_bt_activate(r);
    }
}

static void p_bt_key_input(int pin) {
    int total = 3 + (bt_enabled ? bt_dev_cnt : 0);
    if (pin == 92 || pin == 6) { p_screen = PS_SETTINGS; audio_play_xmb_back(); }
    else if (pin == 82) { p_bt_sel = (p_bt_sel + 1) % total; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { p_bt_sel = (p_bt_sel + total - 1) % total; audio_play_xmb_click(); }
    else if (pin == 167) { audio_play_xmb_confirm(); p_bt_activate(p_bt_sel); }
}

#endif
