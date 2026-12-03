/*
 * nes_zap.c - NES emulator for the Sony Ericsson Z1010 (.ZAP, category Game), v406.
 * ROMs (.nes, iNES) from E:\NES\ (microSD) or D:\NES\. 60 frames per second of
 * game time: when the phone falls behind, drawing is skipped (up to 3 frames in
 * a row) so the game always runs at the right speed.
 * Keys (like Prince of Persia): arrows / 2 4 6 8 = D-pad, 1 = A (jump), 3 = B,
 * 5 / OK = A, * = Select, # = Start, red key / right softkey = menu.
 * Several keys at once through keys_held() (firmware v406, ABI 16).
 */
#include "u32_zap.h"
#include "nes/nes_core.h"

#define KEY_UP    0x04u
#define KEY_DOWN  0x05u
#define KEY_LEFT  0x06u
#define KEY_RIGHT 0x07u
#define KEY_OK    0x0Du
#define KEY_SOFTL 0x08u
#define KEY_SOFTR 0x09u
#define KEY_CALL  0x01u
#define KEY_END   0x0Eu
#define KEY_STAR  0x2Au
#define KEY_HASH  0x23u

#define RGB565(r,g,b) (uint16_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3))
#define COL_BG    RGB565(0x10, 0x14, 0x1C)
#define COL_BAR   RGB565(0x24, 0x2C, 0x3C)
#define COL_SEL   RGB565(0xC8, 0x30, 0x30)
#define COL_TXT   0xFFFFu
#define COL_DIM   RGB565(0x90, 0x98, 0xA8)

#define NES_Y0 18          /* picture rows 18..241 (224 lines, 8 cut top and bottom) */

static const z1010_api_t *G;
static nes_t nes;
static uint8_t rom_buf[1536 * 1024];
static uint32_t rom_size;
static char rom_name[64];
static uint16_t rom_dir[8];

static void to_u16(const char *s, uint16_t *d, int cap) { int i = 0; while (s[i] && i + 1 < cap) { d[i] = (uint8_t)s[i]; i++; } d[i] = 0; }
static int u16_len(const uint16_t *s) { int n = 0; while (s[n]) n++; return n; }
static void zap_strlcpy(char *d, const char *s, int cap) { int i = 0; while (s[i] && i + 1 < cap) { d[i] = s[i]; i++; } d[i] = 0; }

/* ---- video: one NES line straight into the frame buffer ---- */
static void line_cb(void *ctx, int y, const uint8_t *pix) {
    (void)ctx;
    if (y < 8 || y >= 232) return;
    uint16_t *d = G->fb + (NES_Y0 + y - 8) * G->screen_w;
    const uint8_t *s = pix + 8;
    for (int x = 0; x < 240; x += 4) {          /* 4 pixels per step */
        d[x] = nes_rgb565[s[x] & 63]; d[x + 1] = nes_rgb565[s[x + 1] & 63];
        d[x + 2] = nes_rgb565[s[x + 2] & 63]; d[x + 3] = nes_rgb565[s[x + 3] & 63];
    }
}

static uint32_t g_ms_emu, g_ms_lcd, g_ms_lcd_max, g_ms_oth_max;   /* average ms per frame (emulation, screen) */
static void put_num(char *f, int *n, uint32_t v) { char d[6]; int k = 0; do { d[k++] = (char)('0' + v % 10u); v /= 10u; } while (v && k < 5); while (k) f[(*n)++] = d[--k]; }
static void draw_bars(uint32_t fps) {
    G->rect(0, 0, 240, NES_Y0, COL_BAR);
    char t[24]; zap_strlcpy(t, rom_name, 22);
    G->draw_text(4, 1, t, COL_TXT, 1);
    if (fps) {
        char f[32]; int n = 0;
        put_num(f, &n, fps); f[n++] = 'f'; f[n++] = ' ';
        f[n++] = 'E'; put_num(f, &n, g_ms_emu); f[n++] = ' '; f[n++] = 'P'; put_num(f, &n, g_ms_lcd);
        f[n++] = '/'; put_num(f, &n, g_ms_lcd_max);
        f[n++] = ' '; f[n++] = 'O'; put_num(f, &n, g_ms_oth_max);
        /* F = the firmware's fast LCD path can be used (same check as u32_lcm_fast_ok) */
#if !defined(LIVE_NES)
        {
            uint32_t op = *(volatile const uint32_t *)(uintptr_t)(0x818B27E0u + 0x10u);
            uint32_t dp = *(volatile const uint32_t *)(uintptr_t)0x818B27D0u;
            int fast = (op | 1u) == 0x80A2AE97u && (dp & 0xF3FFFFFFu) == 0x60000000u;
            f[n++] = ' '; f[n++] = fast ? 'F' : 'S';
        }
#endif
        f[n] = 0;
        G->rect(72, 0, 168, NES_Y0, COL_BAR);
        G->draw_text(76, 1, f, fps >= (nes.is_pal ? 48u : 58u) ? RGB565(0x60, 0xE0, 0x60) : RGB565(0xF0, 0xC0, 0x40), 1);
    }
}
static void draw_legend(void) {
    int y = NES_Y0 + 224;
    G->rect(0, y, 240, 320 - y, COL_BG);
    G->draw_text(6, y + 6, "1=A salta  3=B  5/OK=A", COL_DIM, 1);
    G->draw_text(6, y + 26, "*=Select  #=Start", COL_DIM, 1);
    G->draw_text(6, y + 46, "Rosso / destro = menu", COL_DIM, 1);
}

/* ---- input ---- */
static uint8_t pad_from_key(uint32_t k) {
    switch (k) {
    case 0x31: case 0x35: case KEY_OK: return 0x01;            /* 1, 5, OK : A */
    case 0x33: case 0x39: return 0x02;                          /* 3, 9 : B */
    case KEY_STAR: return 0x04;                                 /* Select */
    case KEY_HASH: return 0x08;                                 /* Start */
    case KEY_UP: case 0x32: return 0x10;
    case KEY_DOWN: case 0x38: return 0x20;
    case KEY_LEFT: case 0x34: return 0x40;
    case KEY_RIGHT: case 0x36: return 0x80;
    case 0x37: return 0x41;                                     /* 7 : left + A */
    }
    return 0;
}
/* Held keys. Firmware v406 reports the real keypad slots (keys_held). Without
 * it (or if it never reports anything) the hold is simulated exactly like the
 * Prince of Persia port: a press counts as held for 260 ms and every key
 * repeat of the game-mode keypad (after 180 ms, then every 100 ms) extends it
 * by 200 ms, so walking is continuous while the finger stays on 4/6. */
static uint32_t g_hold_until[8];
static uint8_t read_pad(uint32_t *menu) {
    *menu = 0;
    uint32_t k, now = G->get_tick();
    while ((k = G->poll_key()) != 0) {
        if (k == KEY_END || k == KEY_SOFTR) *menu = 1;
        uint8_t b = pad_from_key(k);
        for (int i = 0; i < 8; i++)
            if (b & (1u << i)) {
                int held = (int32_t)(g_hold_until[i] - now) > 0;
                g_hold_until[i] = now + (held ? 200u : 260u);
            }
    }
    /* The Prince-style hold always works; the firmware's held keys (v406) only
     * add the keys pressed together with it (e.g. right + B + A). */
    uint8_t pad = 0;
    for (int i = 0; i < 8; i++) if ((int32_t)(g_hold_until[i] - now) > 0) pad |= (uint8_t)(1u << i);
    if (G->abi_version >= 16u && G->keys_held) {
        uint32_t codes[4]; int n = G->keys_held(codes, 4);
        for (int i = 0; i < n; i++) pad |= pad_from_key(codes[i]);
    }
    return pad;
}

/* ---- audio: APU at 16 kHz through the firmware speaker stream ---- */
#define NES_RATE 16000u
static int16_t g_snd[NES_RATE / 60 + 8];
static uint8_t g_snd_on;
static void audio_start(void) {
    g_snd_on = 0;
    if (G->abi_version < 12u || !G->spk_pcm_start || !G->spk_pcm_write) return;
    if (G->spk_pcm_start(NES_RATE) != 0) return;
    g_snd_on = 1;
    static int16_t silence[960];
    for (int i = 0; i < 960; i++) silence[i] = 0;
    (void)G->spk_pcm_write(silence, 960);          /* 60 ms head start against underruns */
}
static void audio_stop(void) { if (g_snd_on && G->spk_pcm_stop) G->spk_pcm_stop(); g_snd_on = 0; }

/* ---- files ---- */
static void make_path(char *out, int cap, const char *ext) {   /* <dir><rom name without .nes><ext> */
    int p = 0;
    for (int i = 0; rom_dir[i] && p + 1 < cap; i++) out[p++] = (char)rom_dir[i];
    int n = 0; while (rom_name[n]) n++;
    int stem = n;
    for (int i = n - 1; i >= 0; i--) if (rom_name[i] == '.') { stem = i; break; }
    for (int i = 0; i < stem && p + 1 < cap; i++) out[p++] = rom_name[i];
    for (int i = 0; ext[i] && p + 1 < cap; i++) out[p++] = ext[i];
    out[p] = 0;
}
static int write_file(const char *path, const void *d, uint32_t n) {
    uint16_t p[96]; to_u16(path, p, 96);
    uint32_t h = G->fs_open(p, 0x22u); if (!h) h = G->fs_open(p, 0x12u);
    if (!h) return -1;
    uint32_t w = 0; uint32_t rc = G->fs_write(h, d, n, &w); G->fs_close(h);
    return !rc && w == n ? 0 : -1;
}
static int read_file(const char *path, void *d, uint32_t n) {
    uint16_t p[96]; to_u16(path, p, 96);
    uint32_t h = G->fs_open(p, 0x31u);
    if (!h) return -1;
    uint32_t got = 0; uint32_t rc = G->fs_read(h, d, n, &got); G->fs_close(h);
    return !rc && got == n ? 0 : -1;
}
static int battery(void) { return rom_size > 7 && (rom_buf[6] & 2); }
static void save_sram(void) { if (battery()) { char p[96]; make_path(p, sizeof p, ".SAV"); (void)write_file(p, nes.sram, sizeof nes.sram); } }

/* ---- ROM list ---- */
#define MAX_ROMS 48
static uint16_t roms[MAX_ROMS][48];
static uint8_t rom_drive[MAX_ROMS];
static int list_roms(void) {
    int n = 0;
    static const char *const dirs[2] = {"E:\\NES\\*.nes", "D:\\NES\\*.nes"};
    if (G->abi_version < 16u || !G->fs_find) return 0;
    for (int d = 0; d < 2; d++) {
        uint16_t pat[24]; to_u16(dirs[d], pat, 24);
        for (int i = 0; n < MAX_ROMS; i++) {
            uint32_t sz = 0;
            if (!G->fs_find(pat, i, roms[n], 48, &sz)) break;
            if (sz < 16 || sz > sizeof(rom_buf)) continue;
            rom_drive[n] = (uint8_t)d;
            n++;
        }
    }
    return n;
}
static int choose_rom(void) {
    int n = list_roms(), sel = 0, top = 0;
    while (1) {
        G->clear(COL_BG);
        G->rect(0, 0, 240, 30, COL_BAR);
        G->draw_text(8, 7, "NES - scegli il gioco", COL_TXT, 1);
        if (!n) {
            G->draw_text(10, 80, "Nessuna ROM trovata.", COL_TXT, 1);
            G->draw_text(10, 110, "Copia i file .nes in", COL_DIM, 1);
            G->draw_text(10, 130, "E:\\NES\\ (scheda SD)", COL_DIM, 1);
            G->draw_text(10, 150, "oppure D:\\NES\\", COL_DIM, 1);
            if (G->abi_version < 16u) G->draw_text(10, 190, "Serve il firmware v406", COL_SEL, 1);
        }
        if (sel < top) top = sel;
        if (sel >= top + 6) top = sel - 5;
        for (int r = 0; r < 6 && top + r < n; r++) {
            int i = top + r, y = 40 + r * 42;
            G->rect(6, y, 228, 38, i == sel ? COL_SEL : COL_BAR);
            char t[26]; int k = 0;
            for (; roms[i][k] && k < 24; k++) t[k] = roms[i][k] < 128 ? (char)roms[i][k] : '?';
            t[k] = 0;
            G->draw_text(12, y + 4, t, COL_TXT, 1);
            G->draw_text(12, y + 20, rom_drive[i] ? "memoria telefono" : "scheda SD", COL_DIM, 1);
        }
        G->rect(0, 294, 240, 26, COL_BAR);
        G->draw_text(8, 299, n ? "Gioca" : "", COL_TXT, 1);
        G->draw_text(176, 299, "Esci", COL_TXT, 1);
        G->present();
        uint32_t k;
        while ((k = G->poll_key()) == 0) G->sleep_ms(20);
        if (k == KEY_SOFTR || k == KEY_END) return -1;
        if (!n) continue;
        if (k == KEY_UP) sel = (sel + n - 1) % n;
        else if (k == KEY_DOWN) sel = (sel + 1) % n;
        else if (k == KEY_OK || k == KEY_SOFTL) return sel;
    }
}
static int load_rom(int i) {
    to_u16(rom_drive[i] ? "D:\\NES\\" : "E:\\NES\\", rom_dir, 8);
    uint16_t path[64]; int p = 0;
    for (int k = 0; rom_dir[k]; k++) path[p++] = rom_dir[k];
    for (int k = 0; roms[i][k] && p < 63; k++) path[p++] = roms[i][k];
    path[p] = 0;
    int k = 0; for (; roms[i][k] && k < 63; k++) rom_name[k] = roms[i][k] < 128 ? (char)roms[i][k] : '_'; rom_name[k] = 0;
    uint32_t h = G->fs_open(path, 0x31u);
    if (!h) { G->popup_message("NES", "File non apribile", rom_name, 1); return -1; }
    rom_size = 0;
    while (rom_size < sizeof(rom_buf)) {
        uint32_t got = 0;
        if (G->fs_read(h, rom_buf + rom_size, sizeof(rom_buf) - rom_size, &got) || !got) break;
        rom_size += got;
    }
    G->fs_close(h);
    int rc = nes_load(&nes, rom_buf, rom_size);
    if (rc) {
        G->popup_message("NES", rc == -3 ? "Cartuccia non supportata" : "ROM non valida",
                         rc == -3 ? "mapper non supportato" : rom_name, 1);
        return -1;
    }
    nes.line_cb = line_cb;
    nes.is_pal = (uint8_t)nes_guess_pal(rom_buf, rom_name);
    if (battery()) { char sp[96]; make_path(sp, sizeof sp, ".SAV"); (void)read_file(sp, nes.sram, sizeof nes.sram); }
    return 0;
}

/* ---- pause menu ---- */
static int run_menu(void) {   /* 0 resume, 1 quit */
    static const char *const items[5] = {"Riprendi", "Salva partita", "Carica partita", "Ricomincia", "Esci dal gioco"};
    int sel = 0;
    while (1) {
        G->rect(30, 70, 180, 186, COL_BAR);
        G->rect(30, 70, 180, 24, COL_SEL);
        G->draw_text(40, 74, "Pausa", COL_TXT, 1);
        for (int i = 0; i < 5; i++) {
            G->rect(36, 100 + i * 30, 168, 26, i == sel ? COL_SEL : COL_BG);
            G->draw_text(44, 105 + i * 30, items[i], COL_TXT, 1);
        }
        G->present();
        uint32_t k;
        while ((k = G->poll_key()) == 0) G->sleep_ms(20);
        if (k == KEY_UP) sel = (sel + 4) % 5;
        else if (k == KEY_DOWN) sel = (sel + 1) % 5;
        else if (k == KEY_SOFTR || k == KEY_END) return 0;
        else if (k == KEY_OK || k == KEY_SOFTL) {
            char p[96];
            if (sel == 0) return 0;
            if (sel == 1) { make_path(p, sizeof p, ".ST0"); G->popup_message("NES", write_file(p, &nes, sizeof nes) == 0 ? "Partita salvata" : "Salvataggio non riuscito", "", 0); return 0; }
            if (sel == 2) {
                make_path(p, sizeof p, ".ST0");
                static nes_t tmp;
                if (read_file(p, &tmp, sizeof tmp) == 0 && tmp.prg == nes.prg) { nes = tmp; nes.line_cb = line_cb; return 0; }
                G->popup_message("NES", "Nessuna partita salvata", "", 0);
                return 0;
            }
            if (sel == 3) { (void)nes_load(&nes, rom_buf, rom_size); nes.line_cb = line_cb; nes.is_pal = (uint8_t)nes_guess_pal(rom_buf, rom_name); return 0; }
            return 1;
        }
    }
}

/* ---- main loop: 60 Hz game time, frame skipping when late ---- */
/* v406 diagnostics: LCM controller registers (0x20A00000..0x20A0003C) and the
 * LCM tables, written once to D:\Z1010\NESLCM.TXT for the display speed work */
static void dump_lcm_regs(void) {
#if !defined(LIVE_NES)
    static uint8_t done;
    if (done) return;
    done = 1;
    static const char hx[] = "0123456789ABCDEF";
    char t[640]; int n = 0;
    const uint32_t base[3] = {0x20A00000u, 0x818B27D0u, 0x818B27E0u};
    const int cnt[3] = {16, 4, 8};
    for (int b = 0; b < 3; b++)
        for (int i = 0; i < cnt[b]; i++) {
            uint32_t a = base[b] + (uint32_t)i * 4u, v = *(volatile const uint32_t *)(uintptr_t)a;
            for (int k = 28; k >= 0; k -= 4) t[n++] = hx[(a >> k) & 15];
            t[n++] = '=';
            for (int k = 28; k >= 0; k -= 4) t[n++] = hx[(v >> k) & 15];
            t[n++] = '\r'; t[n++] = '\n';
        }
    (void)write_file("D:\\Z1010\\NESLCM.TXT", t, (uint32_t)n);
#endif
}
static void play(void) {
    dump_lcm_regs();
    audio_start();
    G->clear(COL_BG);
    draw_bars(0); draw_legend();
    uint32_t t_next = G->get_tick(), t_fps = t_next, drawn = 0, fps = 0, acc_emu = 0, acc_lcd = 0, n_emu = 0, max_lcd = 0, max_oth = 0;
    uint32_t frame_n = 0;
    int skipped = 0;
    while (1) {
        uint32_t menu = 0;
        uint32_t to = G->get_tick();
        nes.pad = read_pad(&menu);            /* also runs the phone's own messages (poll_key) */
        { uint32_t d = G->get_tick() - to; if (d > max_oth) max_oth = d; }
        if (menu) {
            audio_stop();
            if (run_menu()) break;
            audio_start();
            G->clear(COL_BG); draw_bars(fps); draw_legend();
            t_next = G->get_tick();
        }
        uint32_t now = G->get_tick();
        /* frame n is due at start + n * 16.667 ms (exact 60 Hz in integer steps of 50/3) */
        const uint32_t fms = nes.is_pal ? 20u : 17u;
        int late = (int32_t)(now - t_next) > (int32_t)fms;
        int draw = !late || skipped >= 3;
        uint32_t te = G->get_tick();
        nes_frame(&nes, draw);
        if (g_snd_on) { int ns = nes_apu_frame(&nes, g_snd, NES_RATE, frame_n); (void)G->spk_pcm_write(g_snd, ns); }
        acc_emu += G->get_tick() - te; n_emu++;
        frame_n++;
        t_next += nes.is_pal ? 20u : ((frame_n % 3 == 0) ? 16u : 17u);
        if (draw) {
            skipped = 0; drawn++;
            uint32_t tp = G->get_tick();
            G->present();
            uint32_t dl = G->get_tick() - tp;
            acc_lcd += dl; if (dl > max_lcd) max_lcd = dl;
        } else skipped++;
        now = G->get_tick();
        if ((int32_t)(t_next - now) > 1) G->sleep_ms(t_next - now - 1);
        if ((int32_t)(now - t_next) > 200) t_next = now;          /* long stall: do not run to catch up */
        if (now - t_fps >= 1000u) {
            fps = drawn * 1000u / (now - t_fps);
            g_ms_emu = n_emu ? acc_emu / n_emu : 0; g_ms_lcd = drawn ? acc_lcd / drawn : 0; g_ms_lcd_max = max_lcd; g_ms_oth_max = max_oth;
            drawn = 0; t_fps = now; acc_emu = acc_lcd = n_emu = max_lcd = max_oth = 0;
            draw_bars(fps);
        }
    }
    audio_stop();
    save_sram();
}

__attribute__((section(".text.zap_main")))
void zap_main(const z1010_api_t *api) {
    G = api;
    if (api->is_bg_poll) return;
    while (1) {
        int i = choose_rom();
        if (i < 0) return;
        if (load_rom(i) == 0) play();
    }
}
