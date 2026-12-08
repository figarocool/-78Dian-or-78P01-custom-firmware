/*
 * vsh_menu.h - Authentic PSP PRO VSH MENU overlay for MUCH 78P01.
 *
 * Triggered by:
 *   - SELECT (GPIO 74) in XMB
 *   - SELECT + START (GPIO 74 + GPIO 11) in-game (PPSSPP / SDK)
 *   - "VSH MENU (CPU / GPU / FPS)" row in Settings > PSP
 */
#ifndef VSH_MENU_H
#define VSH_MENU_H

#define VSH_ROWS 11

static int vsh_menu_run(int fbfd, uint16_t *fb, const uint16_t *bg, int in_game) {
    int sel = in_game ? 1 : 0;
    static const int pins[] = { 114, 82, 83, 81, 167, 92, PSP_PIN_SELECT, GS_PIN_HOME };
    uint8_t prev[8];
    for (int i = 0; i < 8; i++) prev[i] = (uint8_t)gs_pressed(pins[i]);

    for (;;) {
        int w = is_portrait ? PW : LW;
        int h = is_portrait ? PH : LH;
        /* Restore background or dim dark backdrop */
        if (bg) {
            for (int i = 0; i < PW * PH; i++) frame_buf[i] = bg[i];
            fill_rect(frame_buf, 0, 0, w, h, 0, 0, 0, 120);
        } else {
            fill_rect(frame_buf, 0, 0, w, h, 8, 16, 30, 210);
        }

        int bw = (w < 680) ? (w - 40) : 620;
        int net = in_game && gl_net_mode != GL_NET_OFF;   /* extra line: network play */
        int top = net ? 30 : 0;
        int bh = 540 + top;
        int bx = (w - bw) / 2;
        int by = (h - bh) / 2;

        fill_rect(frame_buf, bx, by, bw, bh, 12, 30, 62, 240);
        draw_border(frame_buf, bx, by, bw, bh, 3, 120, 210, 255, 255);
        fill_rect(frame_buf, bx + 4, by + 4, bw - 8, 46, 26, 68, 130, 245);
        draw_text(frame_buf, bx + 24, by + 16,
                  in_game ? "PSP VSH MENU  [IN GIOCO]" : "PSP VSH MENU  [78P01]",
                  3, 255, 255, 255, 255);

        /* Status line: battery % + temp + live CPU MHz */
        char stat[64];
        char *o = stat, *e = stat + sizeof(stat) - 1;
        o = chg_put(o, e, "BAT ");
        if (hw_bat_pct >= 0) { o = chg_put_int(o, e, hw_bat_pct); o = chg_put(o, e, "%"); }
        else o = chg_put(o, e, "--");
        if (chg_meas_temp != 255) { o = chg_put(o, e, "  TEMP "); o = chg_put_int(o, e, chg_meas_temp); o = chg_put(o, e, "C"); }
        o = chg_put(o, e, "  CPU "); o = chg_put_int(o, e, cpu_clk_mhz[cur_cpu_idx]); o = chg_put(o, e, "MHZ");
        *o = 0;
        draw_text(frame_buf, bx + 24, by + 58, stat, 2, 130, 235, 190, 245);
        if (net) {
            char nl[80];
            o = nl; e = nl + sizeof(nl) - 1;
            o = chg_put(o, e, "IN RETE: ");
            if (!wifi_ip[0]) o = chg_put(o, e, "WI-FI NON CONNESSO");
            else if (gl_net_mode == GL_NET_INTERNET) { o = chg_put(o, e, "INTERNET  IP "); o = chg_put(o, e, wifi_ip); }
            else if (gs_adhoc_server[0]) { o = chg_put(o, e, "COLLEGATO A "); o = chg_put(o, e, gs_adhoc_server); }
            else { o = chg_put(o, e, "SERVER QUI  IP "); o = chg_put(o, e, wifi_ip); }
            *o = 0;
            draw_text(frame_buf, bx + 24, by + 86, nl, 2, 255, 220, 140, 245);
        }

        const char *labels[VSH_ROWS] = {
            "CPU CLOCK XMB",
            "CPU CLOCK GAME",
            "GPU CLOCK MALI450",
            "MOSTRA FPS IN GIOCO",
            "VELOCITA GIOCO PPSSPP",
            "FRAMESKIP PPSSPP",
            "LUMINOSITA SCHERMO",
            "RIAVVIA CONSOLE",
            "SPEGNI CONSOLE",
            "ESCI DAL GIOCO",
            "CHIUDI VSH MENU"
        };
        char bls_s[16];
        { char *bo = bls_s, *be = bls_s + sizeof(bls_s) - 1;
          bo = chg_put_int(bo, be, (hw_bls_level + 1) * 20); bo = chg_put(bo, be, "%"); *bo = 0; }
        const char *vals[VSH_ROWS] = {
            cpu_clk_str[opt_cpu_xmb % CPU_CLK_STEPS],
            cpu_clk_str[opt_cpu_game % CPU_CLK_STEPS],
            gpu_clk_str[opt_gpu_clk % GPU_CLK_STEPS],
            fps_mode_str[opt_fps_mode % 3],
            ppsspp_speed_str[opt_ppsspp_speed % PPSSPP_SPEED_STEPS],
            ppsspp_frameskip_str[opt_ppsspp_frameskip % PPSSPP_FRAMESKIP_STEPS],
            bls_s,
            "PREMI X",
            "PREMI X",
            in_game ? "PREMI X" : "SOLO IN GIOCO",
            "O / SELECT"
        };

        for (int i = 0; i < VSH_ROWS; i++) {
            int ry = by + 90 + top + i * 38;
            if (i == sel) {
                fill_rect(frame_buf, bx + 14, ry - 4, bw - 28, 34, 48, 130, 220, 235);
                draw_border(frame_buf, bx + 14, ry - 4, bw - 28, 34, 1, 200, 240, 255, 255);
            }
            uint8_t r = (i == sel) ? 255 : 210, g = (i == sel) ? 255 : 225, b = (i == sel) ? 255 : 245;
            draw_text(frame_buf, bx + 26, ry + 4, labels[i], 2, r, g, b, 255);
            draw_text(frame_buf, bx + bw - 240, ry + 4, vals[i], 2,
                      (i == sel) ? 255 : 130, (i == sel) ? 245 : 210, (i == sel) ? 140 : 255, 255);
        }

        draw_text(frame_buf, bx + 24, by + bh - 26, "SU/GIU SCEGLI   SX/DX CAMBIA   O CHIUDI", 2, 165, 195, 225, 220);
        blit_fb(fbfd, fb);

        /* Wait for next button press */
        int hit = -1;
        while (hit < 0) {
            wdt_disarm_and_kick();
            mt6592_audio_pump();
            hw_vibrate_tick();
            for (int i = 0; i < 8; i++) {
                uint8_t v = (uint8_t)gs_pressed(pins[i]);
                if (v && !prev[i]) { hit = pins[i]; prev[i] = v; break; }
                prev[i] = v;
            }
            sleep_ms(14);
        }

        if (hit == 114) { sel = (sel + VSH_ROWS - 1) % VSH_ROWS; audio_play_xmb_click(); }
        else if (hit == 82) { sel = (sel + 1) % VSH_ROWS; audio_play_xmb_click(); }
        else if (hit == 92 || hit == PSP_PIN_SELECT || hit == GS_PIN_HOME) { audio_play_xmb_back(); break; }
        else if (hit == 83 || hit == 81 || hit == 167) {
            int dir = (hit == 83) ? -1 : 1;
            if (sel == 0) {
                opt_cpu_xmb = (opt_cpu_xmb + CPU_CLK_STEPS + dir) % CPU_CLK_STEPS;
                if (!in_game) mt6592_set_cpu_clk(opt_cpu_xmb);
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 1) {
                opt_cpu_game = (opt_cpu_game + CPU_CLK_STEPS + dir) % CPU_CLK_STEPS;
                if (in_game) mt6592_set_cpu_clk(opt_cpu_game);
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 2) {
                opt_gpu_clk = (opt_gpu_clk + GPU_CLK_STEPS + dir) % GPU_CLK_STEPS;
                mt6592_set_gpu_clk(opt_gpu_clk);
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 3) {
                opt_fps_mode = (opt_fps_mode + 3 + dir) % 3;
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 4) {
                opt_ppsspp_speed = (opt_ppsspp_speed + PPSSPP_SPEED_STEPS + dir) % PPSSPP_SPEED_STEPS;
                gs_write_ppsspp_speed_mode();
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 5) {
                opt_ppsspp_frameskip = (opt_ppsspp_frameskip + PPSSPP_FRAMESKIP_STEPS + dir) % PPSSPP_FRAMESKIP_STEPS;
                gs_write_ppsspp_frameskip_mode();
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 6) {
                hw_set_backlight_level((hw_bls_level + 5 + dir) % 5);
                cfg_save(); audio_play_xmb_click();
            } else if (sel == 7 && hit == 167) {
                if (in_game) return VSH_RESTART;
                sc1(36, 0);
                bg_shutdown(1);
                sc4(88, 0xfee1dead, 672274793, 0x01234567, 0);
            } else if (sel == 8 && hit == 167) {
                if (in_game) return VSH_SHUTDOWN;
                sc1(36, 0);
                bg_shutdown(0);
                sc4(88, 0xfee1dead, 672274793, 0x4321fedc /* POWER_OFF */, 0);
            } else if (sel == 9 && hit == 167 && in_game) {
                return VSH_QUIT_GAME;
            } else if (sel == 10 && hit == 167) {
                audio_play_xmb_back(); break;
            }
        }
    }
    return 0;
}

#endif
