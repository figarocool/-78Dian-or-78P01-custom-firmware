/*
 * Power-off charging (MediaTek KPOC), replacing stock /system/bin/ipod.
 *
 * With the phone off and the charger plugged in, LK boots the kernel with
 * ATAG_BOOT = 8 (KERNEL_POWER_OFF_CHARGING_BOOT) or 9 (LOW_POWER_OFF_CHARGING);
 * the decompressor copies it to /chosen/mediatek,boot-mode. Behaviour of
 * libipod.so: power key held 500 ms (check_long_press_duration) -> normal boot,
 * charger removed -> "3s countdown to shutdown", screen turned off when idle.
 */
#ifndef KPOC_H
#define KPOC_H

#define KPOC_LONG_PRESS_MS  500
#define KPOC_SCREEN_MS      6000
#define KPOC_UNPLUG_OFF_MS  3000

static int kpoc_boot_mode(void) {
    int fd = (int)sc3(5, (long)"/sys/firmware/devicetree/base/chosen/mediatek,boot-mode", 0, 0);
    if (fd < 0) return -1;
    uint8_t b[4];
    long n = sc3(3, fd, (long)b, 4);
    sc1(6, fd);
    if (n != 4) return -1;
    return (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
}

static int kpoc_is_charging_boot(void) {
    int m = kpoc_boot_mode();
    return m == 8 || m == 9;
}

/* Stock upmu_get_rgs_chrdet: MT6322 register 0x0000, bit 5; -1 if no answer. */
static int kpoc_charger_present(void) {
    uint16_t v;
    if (!pmic_read_checked(pwrap_mmio, 0x0000, &v)) return -1;
    return (v >> 5) & 1;
}

/* Stock upmu_get_pwrkey_deb: register 0x142, bit 1, active low.
 * -1 when PMIC_WRAP did not answer (it is shared with the kernel audio driver). */
static int kpoc_power_key_down(void) {
    uint16_t v;
    if (!pmic_read_checked(pwrap_mmio, 0x142, &v)) return -1;
    return !(v & 2);
}

static void kpoc_power_off(void) {
    bg_shutdown(0);
    sc4(88, 0xfee1deadL, 672274793L, 0x4321fedcL, 0); /* LINUX_REBOOT_CMD_POWER_OFF */
}

static void kpoc_text_centered(int y, const char *s, int scale, int r, int g, int b) {
    int n = 0;
    while (s[n]) n++;
    draw_text(frame_buf, (PW - n * 6 * scale) / 2, y, s, scale, r, g, b, 255);
}

static void kpoc_draw(int fd, uint16_t *fb, unsigned now, const char *status) {
    is_portrait = 1;
    for (int i = 0; i < PW * PH; i++) frame_buf[i] = 0;
    /* Battery: body 240x440, terminal on top */
    int bx = (PW - 240) / 2, by = 330, bw = 240, bh = 440;
    fill_rect(frame_buf, bx + 80, by - 30, 80, 30, 200, 210, 220, 255);
    draw_border(frame_buf, bx, by, bw, bh, 8, 200, 210, 220, 255);
    int pct = hw_bat_pct < 0 ? 0 : hw_bat_pct;
    int inner = bh - 32;
    int level = inner * pct / 100;
    /* Charging: the fill rises from the current level to the top, like stock. */
    if (chg_state == 1) {
        int span = inner - level;
        if (span > 0) level += span * (int)((now / 120) % 9) / 8;
    }
    int r = pct <= 15 ? 230 : 60, g = pct <= 15 ? 60 : 210;
    if (level > 0) fill_rect(frame_buf, bx + 16, by + 16 + inner - level, bw - 32, level, r, g, 90, 255);
    kpoc_text_centered(by + bh + 50, battery_percent_text(), 8, 240, 245, 255);
    kpoc_text_centered(by + bh + 150, status, 3, 200, 220, 240);
    kpoc_text_centered(PH - 120, "TIENI PREMUTO ACCENSIONE PER AVVIARE", 2, 150, 165, 185);
    blit_fb(fd, fb);
}

static void kpoc_run(int fd, uint16_t *fb) {
    unsigned now = now_ms(), shown_until = now + KPOC_SCREEN_MS;
    unsigned press_since = 0, unplug_since = 0, last_poll = 0;
    int screen_on = 1, was_down = kpoc_power_key_down() == 1;
    set_display(DISPLAY_ACTIVE, now);
    fan5405_keep_charging(now);
    fan5405_poll_charger();
    hw_poll_battery();
    for (;;) {
        now = now_ms();
        wdt_disarm_and_kick();
        if (now - last_poll >= 1000) {
            last_poll = now;
            fan5405_keep_charging(now);
            fan5405_poll_charger();
            hw_poll_battery();
        }
        int down = kpoc_power_key_down();
        if (down < 0) down = was_down; /* no answer: keep the last known state */
        if (down && !was_down) press_since = now ? now : 1;
        if (down && press_since && now - press_since >= KPOC_LONG_PRESS_MS) {
            set_display(DISPLAY_ACTIVE, now);
            kpoc_draw(fd, fb, now, "AVVIO...");
            sleep_ms(400);
            do_reboot(); /* normal restart: LK boots the system */
        }
        if (!down && was_down && press_since) { /* short press: show the screen again */
            screen_on = 1;
            shown_until = now + KPOC_SCREEN_MS;
            set_display(DISPLAY_ACTIVE, now);
            press_since = 0;
        }
        was_down = down;

        int chg = kpoc_charger_present();
        if (chg < 0) chg = unplug_since ? 0 : 1; /* no answer: keep the last known state */
        if (!chg) {
            if (!unplug_since) unplug_since = now ? now : 1;
            if (!screen_on) { screen_on = 1; set_display(DISPLAY_ACTIVE, now); }
            if (now - unplug_since >= KPOC_UNPLUG_OFF_MS) {
                kpoc_draw(fd, fb, now, "SPEGNIMENTO");
                sleep_ms(300);
                kpoc_power_off();
            }
        } else {
            unplug_since = 0;
        }

        if (screen_on && !unplug_since && now > shown_until) {
            screen_on = 0;
            set_display(DISPLAY_OFF, now);
            /* The backlight PWM does not follow DISP_BLS writes yet (the panel
             * stays lit), so blank the panel instead of leaving the last frame,
             * which looked like a frozen animation. */
            for (int i = 0; i < PW * PH; i++) frame_buf[i] = 0;
            blit_fb(fd, fb);
        }
        if (screen_on) {
            const char *status = unplug_since ? "CARICATORE SCOLLEGATO"
                               : charger_sample == 2 ? "CARICA COMPLETA"
                               : charger_sample == 1 ? "IN CARICA"
                               : charger_sample == 3 ? "GUASTO CARICATORE"
                               : charger_sample == 0 ? "RICARICA IN ATTESA"
                               : "STATO CARICATORE NON DISPONIBILE";
            kpoc_draw(fd, fb, now, status);
        }
        sleep_ms(screen_on ? 60 : 120);
    }
}

#endif
