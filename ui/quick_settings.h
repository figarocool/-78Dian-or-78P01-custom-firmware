/* Pull down from the portrait status bar. Handle the whole contact here so
 * releasing over a control never activates the underlying application. */
#define QUICK_HEIGHT 380
static int quick_height, quick_tracking, quick_start_y, quick_last_y, quick_start_height;
static int quick_start_x, quick_drag;

static void quick_draw(void) {
    if (!quick_height) return;
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int offset = quick_height - QUICK_HEIGHT;
    const char *label[] = { "WI-FI", "GPS", "RETE SIM", "TORCIA" };
    int active[] = { wifi_enabled, hw_gps_pid > 0, !opt_airplane, hw_torch_mode != 0 };
    fill_rect(frame_buf, 0, 0, PW, quick_height, th->title_r, th->title_g, th->title_b, 255);
    for (int i = 0; i < 4; ++i) {
        int x = 20 + (i % 2) * (PW / 2), y = offset + 54 + (i / 2) * 128;
        if (y < 0) continue;
        fill_rect(frame_buf, x, y, PW / 2 - 40, 110, th->hi_r, th->hi_g, th->hi_b, active[i] ? 255 : 100);
        draw_text(frame_buf, x + 20, y + 14, label[i], 3, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        draw_text(frame_buf, x + 20, y + 68, active[i] ? "ON" : "OFF", 2, th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
    }
    {
        int y = offset + 300;
        if (y >= 0) {
            fill_rect(frame_buf, 20, y, PW - 40, 56, th->acc_r, th->acc_g, th->acc_b, 235);
            draw_text(frame_buf, PW / 2 - 66, y + 16, "APRI XMB", 2, 255, 255, 255, 255);
        }
    }
    if (quick_height > 16)
        fill_rect(frame_buf, PW / 2 - 52, quick_height - 15, 104, 5, th->acc_r, th->acc_g, th->acc_b, 255);
}

static void quick_tap(int x, int y) {
    if (y >= 300 && y < 356 && x >= 20 && x < PW - 20) {
        quick_height = 0;
        is_portrait = 0;
        sub_open = 0;
        audio_play_xmb_confirm();
        return;
    }
    if (y >= 292 || y < 54) { quick_height = 0; return; }
    int column = x / (PW / 2), row = (y - 54) / 128;
    int local_x = x % (PW / 2);
    if (local_x < 20 || local_x >= PW / 2 - 20 || (y - 54) % 128 >= 110) return;
    switch (row * 2 + column) {
    case 0: wifi_set_enabled(!wifi_enabled); break;
    case 1: hw_gps_toggle(); break;
    case 2: md_set_airplane(!opt_airplane); break;
    case 3: hw_torch_set(!hw_torch_mode); break;
    }
    audio_play_xmb_click();
}

static int quick_poll(int available, int down, int was_down, int x, int y) {
    if (!available) { quick_height = quick_tracking = 0; return 0; }
    if (down && !was_down && (quick_height || y < 54)) {
        quick_tracking = 1;
        quick_drag = 0;
        quick_start_height = quick_height;
        quick_start_x = x;
        quick_last_y = quick_start_y = y;
    }
    if (!quick_tracking) return quick_height != 0;
    if (down) {
        quick_last_y = y;
        int delta = y - quick_start_y;
        if (delta > 16 || delta < -16 || x - quick_start_x > 24 || quick_start_x - x > 24) quick_drag = 1;
        int h = quick_start_height + delta;
        quick_height = h < 0 ? 0 : h > QUICK_HEIGHT ? QUICK_HEIGHT : h;
    } else {
        quick_tracking = 0;
        if (quick_start_height && !quick_drag) {
            quick_height = QUICK_HEIGHT;
            quick_tap(quick_start_x, quick_start_y);
        }
        else if (quick_start_height) quick_height = quick_last_y < quick_start_y - 60 ? 0 : QUICK_HEIGHT;
        else quick_height = quick_last_y >= quick_start_y + 60 ? QUICK_HEIGHT : 0;
    }
    return 1;
}
