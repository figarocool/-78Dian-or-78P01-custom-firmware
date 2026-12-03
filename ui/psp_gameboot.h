/*
 * psp_gameboot.h - PSP-style game preview blitters (ICON0 / PIC1) and
 * authentic PSP Gameboot animation + chime played before launching a game.
 *
 * Included from xmb_fb.c after psp_game_meta.h, draw_text(), fill_rect(),
 * blit_fb(), and mt6592_audio.h.
 */
#ifndef PSP_GAMEBOOT_H
#define PSP_GAMEBOOT_H

/* Full-screen PIC1.PNG background for landscape XMB (1280x720), darkened
 * slightly (~65% brightness) so white XMB text and icons stay crisp. */
static void pgm_draw_pic1_land(uint16_t *dst) {
    if (!pgm_has_pic1 || pgm_pic1_w <= 0 || pgm_pic1_h <= 0) return;
    int sw = pgm_pic1_w, sh = pgm_pic1_h;
    for (int y = 0; y < LH; y++) {
        int sy = (y * sh) / LH;
        const uint16_t *srow = pgm_pic1_px + sy * sw;
        int col = PW - 1 - y;
        for (int x = 0; x < LW; x++) {
            uint16_t c = srow[(x * sw) / LW];
            /* Scale RGB565 to ~68% brightness for XMB readability */
            int r = (((c >> 11) & 31) * 175) >> 8;
            int g = (((c >> 5) & 63) * 175) >> 8;
            int b = ((c & 31) * 175) >> 8;
            dst[col + x * PW] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

/* Draw ICON0.PNG scaled to (dw x dh) at (dx, dy) in current orientation. */
static void pgm_draw_icon(uint16_t *dst, int dx, int dy, int dw, int dh) {
    if (!pgm_has_icon || pgm_icon_w <= 0 || pgm_icon_h <= 0 || dw <= 0 || dh <= 0) return;
    int sw = pgm_icon_w, sh = pgm_icon_h;
    for (int y = 0; y < dh; y++) {
        int sy = (y * sh) / dh;
        const uint16_t *srow = pgm_icon_px + sy * sw;
        for (int x = 0; x < dw; x++) {
            uint16_t c = srow[(x * sw) / dw];
            putpx_mode(dst, dx + x, dy + y, c, is_portrait);
        }
    }
}

/* Geometric sleek PSP logo drawn at center (cx, cy) in landscape, with alpha 0..255. */
static void gb_draw_psp_logo(uint16_t *dst, int cx, int cy, int alpha) {
    if (alpha <= 0) return;
    /* Stylized wide PSP letters: each letter ~108x64, gap 24 -> total width 372 */
    int t = 12; /* stroke thickness */
    int x0 = cx - 186;
    int y0 = cy - 46;
    int r = 28, g = 34, b = 46; /* sleek charcoal on pearl-white gameboot */

    /* First 'P' */
    fill_rect(dst, x0, y0, 96, t, r, g, b, alpha);              /* top bar */
    fill_rect(dst, x0 + 96 - t, y0, t, 36, r, g, b, alpha);     /* right loop */
    fill_rect(dst, x0, y0 + 28, 96, t, r, g, b, alpha);         /* mid bar */
    fill_rect(dst, x0, y0 + 28, t, 38, r, g, b, alpha);         /* lower stem */

    /* Middle 'S' */
    int xs = x0 + 132;
    fill_rect(dst, xs, y0, 108, t, r, g, b, alpha);             /* top bar */
    fill_rect(dst, xs, y0, t, 36, r, g, b, alpha);              /* upper-left */
    fill_rect(dst, xs, y0 + 27, 108, t, r, g, b, alpha);        /* mid bar */
    fill_rect(dst, xs + 108 - t, y0 + 27, t, 39, r, g, b, alpha); /* lower-right */
    fill_rect(dst, xs, y0 + 54, 108, t, r, g, b, alpha);        /* bottom bar */

    /* Second 'P' */
    int xp = x0 + 276;
    fill_rect(dst, xp, y0, 96, t, r, g, b, alpha);
    fill_rect(dst, xp + 96 - t, y0, t, 36, r, g, b, alpha);
    fill_rect(dst, xp, y0 + 28, 96, t, r, g, b, alpha);
    fill_rect(dst, xp, y0 + 28, t, 38, r, g, b, alpha);

    /* Subtle "TM" + "PLAYSTATION PORTABLE" subtitle */
    draw_text(dst, xp + 102, y0 + 2, "TM", 1, 80, 95, 115, alpha);
    draw_text(dst, cx - 180, y0 + 84, "PLAYSTATION PORTABLE", 3, 72, 86, 108, alpha);
}

/* Authentic PSP-style Gameboot animation + shimmering sound (~1.65 s, landscape). */
static void play_psp_gameboot(int fbfd, uint16_t *fb) {
    if (!fb) return;
    int saved_portrait = is_portrait;
    is_portrait = 0; /* Gameboot always plays in landscape (1280x720) */

    /* Play PSP gameboot WAV (custom override on /persist or /mnt/internal, else built-in /system) */
    int custom_wav = 0;
    if (audio_ok && opt_tones) {
        wav_play("/persist/gameboot.wav");
        if (!wav_map) wav_play("/mnt/internal/PSP/gameboot.wav");
        if (!wav_map) wav_play("/system/share/pspphone/gameboot.wav");
        if (wav_map) custom_wav = 1;
    }

    /* Synthesized PSP-style crystalline gameboot chord steps */
    static const int gb_f1[5] = { 330, 440, 554, 659, 880 };
    static const int gb_f2[5] = { 494, 659, 831, 988, 1319 };
    static const int gb_frm[5] = { 0, 6, 12, 19, 27 };
    static const int gb_ms[5]  = { 240, 240, 260, 320, 520 };
    static const int gb_amp[5] = { 8000, 9200, 10200, 10500, 9000 };

    const int total_frames = 54; /* ~1.62 s at ~30 ms/frame */
    for (int f = 0; f < total_frames; f++) {
        if (!custom_wav) {
            for (int n = 0; n < 5; n++) {
                if (f == gb_frm[n]) audio_play_tone(gb_f1[n], gb_f2[n], gb_ms[n], gb_amp[n]);
            }
        }

        /* Background luminance: quick flash in (0..8), bright pearl-white (8..38), fade to black (38..53) */
        int bg_lum = 242;
        if (f < 8) bg_lum = 120 + (f * 135) / 8;
        else if (f > 38) bg_lum = 242 - ((f - 38) * 242) / 15;
        if (bg_lum < 0) bg_lum = 0;
        if (bg_lum > 255) bg_lum = 255;

        uint16_t bg_c = rgb565(bg_lum, bg_lum, bg_lum > 245 ? 255 : bg_lum + 6);
        uint32_t bg32 = ((uint32_t)bg_c << 16) | bg_c;
        uint32_t *d32 = (uint32_t *)frame_buf;
        for (int i = 0; i < (PW * PH) / 2; i++) d32[i] = bg32;

        /* Sweeping cyan/white PSP light ribbon across the center */
        if (f < 42) {
            int wave_a = f < 10 ? (f * 16) : (f > 30 ? ((42 - f) * 14) : 140);
            for (int band = -2; band <= 2; band++) {
                int ba = wave_a / (1 + (band < 0 ? -band : band));
                for (int x = 0; x < LW; x += 4) {
                    int p1 = (x * 160 / LW) + f * 7 + band * 10;
                    int y = (LH / 2) + (fast_sin(p1) * 58) / 256 + band * 14;
                    int r = 135, g = 215, b = 255;
                    for (int dx = 0; dx < 4; dx++)
                        blendpx_mode(frame_buf, x + dx, y, r, g, b, ba, 0);
                }
            }
        }

        /* Centered PSP logo fades in smoothly (frames 7..16) and fades out with screen (38..50) */
        int logo_a = 0;
        if (f >= 7 && f <= 16) logo_a = ((f - 7) * 255) / 9;
        else if (f > 16 && f < 38) logo_a = 255;
        else if (f >= 38 && f <= 50) logo_a = ((50 - f) * 255) / 12;
        if (logo_a > 0) gb_draw_psp_logo(frame_buf, LW / 2, LH / 2, logo_a);

        blit_fb(fbfd, fb);
        for (int s = 0; s < 3; s++) { mt6592_audio_pump(); sleep_ms(10); }
    }

    /* Clear screen to pure black, finish any remaining gameboot WAV tail, and release ALSA PCM */
    for (int i = 0; i < PW * PH; i++) frame_buf[i] = 0;
    blit_fb(fbfd, fb);
    if (custom_wav) {
        for (int t = 0; t < 140 && wav_map; t++) { mt6592_audio_pump(); sleep_ms(10); }
        wav_close();
    }
    snd_samples_left = 0;
    pcm_close();
    is_portrait = saved_portrait;
}

/* Native games use the package's title and icon on a landscape splash. */
static void play_native_gameboot(int fbfd, uint16_t *fb) {
    if (!fb) return;
    int saved_portrait = is_portrait;
    is_portrait = 0;
    int title_len = 0;
    while (pgm_title[title_len] && title_len < 32) title_len++;

    const int frames = 36;
    for (int f = 0; f < frames; ++f) {
        if (f == 2) audio_play_tone(392, 0, 130, 7500);
        if (f == 9) audio_play_tone(587, 784, 290, 8300);

        int alpha = 255;
        if (f < 7) alpha = f * 255 / 7;
        if (f >= frames - 7) alpha = (frames - 1 - f) * 255 / 7;
        for (int i = 0; i < PW * PH; ++i) frame_buf[i] = 0;

        fill_rect(frame_buf, 0, 0, LW, LH, 8, 18, 30, alpha);
        if (pgm_has_pic1) pgm_draw_pic1_land(frame_buf);
        fill_rect(frame_buf, LW / 2 - 284, LH / 2 - 154,
                  568, 308, 8, 18, 30, alpha * 220 / 255);
        draw_text(frame_buf, LW / 2 - (9 * 6 * 8) / 2, LH / 2 - 100,
                  "PSP PHONE", 8, 220, 244, 255, alpha);
        if (pgm_has_icon && f >= 7 && f < frames - 7) {
            int w = pgm_icon_w, h = pgm_icon_h;
            int scale = w > h ? w : h;
            if (scale > 0) {
                w = w * 80 / scale;
                h = h * 80 / scale;
                if (w && h) pgm_draw_icon(frame_buf, (LW - w) / 2, LH / 2 - 22, w, h);
            }
        }
        draw_text(frame_buf, LW / 2 - (title_len * 6 * 3) / 2, LH / 2 + 74,
                  pgm_title, 3, 206, 229, 245, alpha);
        int width = 80 + f * 8;
        fill_rect(frame_buf, (LW - width) / 2, LH / 2 + 120,
                  width, 3, 76, 222, 234, alpha);

        blit_fb(fbfd, fb);
        for (int tick = 0; tick < 3; ++tick) {
            mt6592_audio_pump();
            sleep_ms(10);
        }
    }
    for (int i = 0; i < PW * PH; ++i) frame_buf[i] = 0;
    blit_fb(fbfd, fb);
    snd_samples_left = 0;
    pcm_close();
    is_portrait = saved_portrait;
}


#endif
