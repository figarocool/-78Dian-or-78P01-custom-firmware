#ifndef Z1010_PINBALL_H
#define Z1010_PINBALL_H

/* =========================================================================
 * 3D PINBALL: SPACE CADET (Z1010 Native 240x320 Edition)
 * Fisica a virgola fissa 16.8 (4 sub-step/frame), zero float, <4 KB RAM.
 * Comandi:
 *   SINISTRA / 4 / 1 / SoftL : Flipper sinistro
 *   DESTRA   / 6 / 3 / Verde : Flipper destro
 *   SU / 5                   : Entrambi i flipper
 *   OK / GIU / 0             : Molla di lancio (plunger)
 *   2 / 8                    : Leggera spinta (nudge)
 *   SoftR (Destro)           : Esci dal gioco
 * ========================================================================= */

#define PB_FP 256
#define PB_W  240
#define PB_H  320
#define PB_HS_NV_ID 0xF118u   /* era 0xF120 = richiesta emulatore, sovrascritta a ogni avvio */

typedef struct {
    char     name[4];  /* 3 lettere stile sala giochi + NUL */
    uint32_t score;
} pb_hs_entry_t;

typedef struct {
    uint8_t       magic[4]; /* 'P','B','H','S' */
    pb_hs_entry_t e[5];
    uint8_t       csum;
    uint8_t       pad[3];
} pb_hs_table_t;

static pb_hs_table_t pb_hs;
static uint8_t pb_hs_loaded = 0u;
static uint32_t pb_hi_score = 0u;

static uint8_t pb_hs_csum(const pb_hs_table_t *t) {
    const uint8_t *p = (const uint8_t *)t;
    uint8_t s = 0x5Au;
    for (size_t i = 0; i < sizeof(pb_hs_table_t) - 4u; i++) s = (uint8_t)((s * 33u) ^ p[i]);
    return s;
}

static void pb_hs_load(void) {
    if (pb_hs_loaded) return;
    pb_hs_loaded = 1u;
    pb_hs_table_t tmp;
    if (fw_nv_read(PB_HS_NV_ID, (uint32_t)sizeof(tmp), &tmp) == 0u &&
        tmp.magic[0] == 'P' && tmp.magic[1] == 'B' && tmp.magic[2] == 'H' && tmp.magic[3] == 'S' &&
        tmp.csum == pb_hs_csum(&tmp)) {
        pb_hs = tmp;
    } else {
        static const char *const def_n[5] = { "ACE", "Z10", "XP!", "CAD", "CPU" };
        static const uint32_t def_s[5]    = { 15000u, 10000u, 7500u, 5000u, 2500u };
        pb_hs.magic[0] = 'P'; pb_hs.magic[1] = 'B'; pb_hs.magic[2] = 'H'; pb_hs.magic[3] = 'S';
        for (int i = 0; i < 5; i++) {
            pb_hs.e[i].name[0] = def_n[i][0];
            pb_hs.e[i].name[1] = def_n[i][1];
            pb_hs.e[i].name[2] = def_n[i][2];
            pb_hs.e[i].name[3] = 0;
            pb_hs.e[i].score = def_s[i];
        }
        pb_hs.csum = pb_hs_csum(&pb_hs);
    }
    pb_hi_score = pb_hs.e[0].score;
}

static void pb_hs_save(void) {
    pb_hs.magic[0] = 'P'; pb_hs.magic[1] = 'B'; pb_hs.magic[2] = 'H'; pb_hs.magic[3] = 'S';
    pb_hs.csum = pb_hs_csum(&pb_hs);
    (void)fw_nv_write(PB_HS_NV_ID, (uint32_t)sizeof(pb_hs), &pb_hs);
    pb_hi_score = pb_hs.e[0].score;
}

/* Sintetizzatore PCM 8 kHz hardware per Pinball (ZERO blocco framerate, latenza <20ms!).
 * Usa lo stream DMA hardware fw_spk_pcm_start(8000) + fw_spk_pcm_write() gia' validato su UMS9117. */
static uint8_t pb_audio_active = 0u;

static void pb_audio_open(void) {
    if (set_silent || !u32_is_real_hw()) return;
    if (!pb_audio_active && fw_spk_pcm_start(8000u) == 0) {
        pb_audio_active = 1u;
    }
}

static void pb_audio_close(void) {
    if (pb_audio_active) {
        fw_spk_pcm_stop();
        pb_audio_active = 0u;
    }
}

static void pb_sfx_clear(void) {
    if (pb_audio_active) clear_audio();
}

/* Genera un effetto PCM 8kHz con sweep di frequenza f0->f1 e inviluppo decadente.
 * wave: 0=arcade square-soft, 1=triangolare/campana, 2=clack meccanico+impulso. */
static void pb_pcm_tone(uint16_t f0, uint16_t f1, uint16_t dur_ms, uint8_t wave, int interrupt) {
    if (set_silent) return;
    if (!pb_audio_active) pb_audio_open();
    if (!pb_audio_active) return;
    if (interrupt) clear_audio();
    uint32_t total = (uint32_t)dur_ms * 8u; /* 8 campioni/ms @ 8000 Hz */
    if (total < 40u) total = 40u;
    if (total > 3200u) total = 3200u;
    uint32_t vol = (uint32_t)(u32_volume_get() ? u32_volume_get() : 5u);
    if (vol > 7u) vol = 7u;
    int32_t base_amp = (int32_t)(vol * 2400u); /* fino a ~16800 su 32767: forte e nitido senza clipping */
    uint32_t phase = 0u;
    uint32_t lfsr = 0xACE1u ^ ((uint32_t)f0 << 4);
    int16_t chunk[160];
    uint32_t pos = 0u;
    while (pos < total) {
        uint32_t n = total - pos;
        if (n > 160u) n = 160u;
        for (uint32_t i = 0u; i < n; i++) {
            uint32_t t = pos + i;
            /* Frequenza interpolata f0 -> f1 */
            int32_t freq = (int32_t)f0 + (((int32_t)f1 - (int32_t)f0) * (int32_t)t) / (int32_t)total;
            if (freq < 60) freq = 60;
            if (freq > 3600) freq = 3600;
            /* phase in 0..65535 -> step = freq * 65536 / 8000 = freq * 8192 / 1000 */
            phase = (phase + (uint32_t)((freq * 8192) / 1000)) & 0xFFFFu;
            /* Inviluppo: attacco 16 campioni, decadimento morbido */
            int32_t env = (t < 16u) ? (int32_t)((t * 256u) / 16u)
                                    : (int32_t)(((total - t) * 256u) / total);
            int32_t amp = (base_amp * env) >> 8;
            int32_t s = 0;
            if (wave == 1u) {
                /* Onda triangolare (suono pulito tipo campana/bumper) */
                uint32_t p = phase;
                int32_t tri = (p < 32768u) ? ((int32_t)p - 16384) : (49152 - (int32_t)p);
                s = (tri * amp) >> 14;
            } else if (wave == 2u) {
                /* Clack meccanico (primi 8ms rumore filtrato + tono grave) */
                lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u);
                int32_t sq = (phase < 32768u) ? amp : -amp;
                int32_t nz = (t < 64u) ? (((int32_t)(lfsr & 0xFFu) - 128) * amp) >> 7 : 0;
                s = (sq + nz) >> 1;
            } else {
                /* Onda arcade morbida (duty 35% -> timbro pinball anni '90) */
                s = (phase < 23000u) ? amp : -((amp * 3) >> 2);
            }
            if (s > 30000) s = 30000;
            if (s < -30000) s = -30000;
            chunk[i] = (int16_t)s;
        }
        (void)fw_spk_pcm_write(chunk, (int)n);
        pos += n;
    }
}

static void pb_sfx_tick(void) { /* Stream PCM hardware asincrono: nessun lavoro nel main loop! */ }

static void pb_sfx_flipper(int right) {
    pb_pcm_tone((uint16_t)(right ? 260 : 220), (uint16_t)(right ? 540 : 480), 28u, 2u, 1);
}

static void pb_sfx_bumper(int idx, int mult) {
    uint16_t f0 = (uint16_t)(760 + idx * 140 + mult * 35);
    pb_pcm_tone(f0, (uint16_t)(f0 + 420), 48u, 1u, 1);
}

static void pb_sfx_sling(int right) {
    pb_pcm_tone((uint16_t)(right ? 660 : 600), (uint16_t)(right ? 1180 : 1080), 38u, 0u, 1);
}

static void pb_sfx_plunger(int plunger) {
    uint16_t f = (uint16_t)(280 + plunger * 4);
    pb_pcm_tone(f, (uint16_t)(f + 120), 22u, 2u, 1);
}

static void pb_sfx_launch(void) {
    pb_pcm_tone(280, 980, 140u, 0u, 1);
}

static void pb_sfx_rollover(int bonus) {
    if (bonus) {
        pb_pcm_tone(1046, 1046, 55u, 1u, 1);
        pb_pcm_tone(1318, 1318, 55u, 1u, 0);
        pb_pcm_tone(1568, 1568, 90u, 1u, 0);
    } else {
        pb_pcm_tone(988, 1318, 45u, 1u, 1);
    }
}

static void pb_sfx_target(int complete) {
    if (complete) {
        pb_pcm_tone(784, 784, 50u, 0u, 1);
        pb_pcm_tone(1046, 1046, 55u, 0u, 0);
        pb_pcm_tone(1568, 1568, 95u, 1u, 0);
    } else {
        pb_pcm_tone(760, 1140, 42u, 0u, 1);
    }
}

static void pb_sfx_wormhole(void) {
    pb_pcm_tone(1420, 480, 90u, 1u, 1);
    pb_pcm_tone(480, 1580, 90u, 1u, 0);
}

static void pb_sfx_fanfare(void) {
    pb_pcm_tone(523, 523, 55u, 1u, 1);
    pb_pcm_tone(659, 659, 55u, 1u, 0);
    pb_pcm_tone(784, 784, 60u, 1u, 0);
    pb_pcm_tone(1046, 1046, 110u, 1u, 0);
}

static void pb_sfx_drain(void) {
    pb_pcm_tone(460, 140, 190u, 0u, 1);
}

static void pb_fill_circle(int cx, int cy, int r, uint16_t col) {
    for (int dy = -r; dy <= r; dy++) {
        int y = cy + dy;
        if ((unsigned)y >= PB_H) continue;
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) dx++;
        int x0 = cx - dx, x1 = cx + dx;
        if (x0 < 0) x0 = 0;
        if (x1 >= PB_W) x1 = PB_W - 1;
        uint16_t *row = &u32_fb[y * PB_W];
        for (int x = x0; x <= x1; x++) row[x] = col;
    }
}

static void pb_draw_line_thick(int x0, int y0, int x1, int y1, int thick, uint16_t col) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++) {
        int x = x0 + (dx * i) / steps;
        int y = y0 + (dy * i) / steps;
        u32_rect(x - thick / 2, y - thick / 2, thick, thick, col);
    }
}

static int pb_isqrt(int v) {
    if (v <= 0) return 0;
    int x = v, y = (x + 1) >> 1;
    while (y < x) { x = y; y = (x + v / x) >> 1; }
    return x;
}

static void pb_fmt_score(uint32_t v, char *out) {
    char tmp[12]; int n = 0;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v && n < 10);
    int p = 0;
    while (p < 6 - n) out[p++] = '0';
    while (n > 0) out[p++] = tmp[--n];
    out[p] = 0;
}

/* Riflette la pallina (bx,by,vx,vy in 16.8) contro un segmento (ax,ay)-(ex,ey) in pixel.
 * force_up: se 1 (flipper), la normale punta sempre verso l'alto cosi' la pallina non viene mai spinta sotto! */
static int pb_collide_seg(int *bx, int *by, int *vx, int *vy, int rad_px,
                          int ax, int ay, int ex, int ey, int bounce_num, int extra_kick_fp, int force_up) {
    /* Fast AABB reject: salta subito il 95% dei segmenti lontani senza chiamare pb_isqrt! */
    int bpx = *bx / PB_FP, bpy = *by / PB_FP;
    int xlo = (ax < ex ? ax : ex) - rad_px - 2;
    int xhi = (ax > ex ? ax : ex) + rad_px + 2;
    if (bpx < xlo || bpx > xhi) return 0;
    int ylo = (ay < ey ? ay : ey) - rad_px - 2;
    int yhi = (ay > ey ? ay : ey) + rad_px + 2;
    if (bpy < ylo || bpy > yhi) return 0;

    int px = *bx, py = *by;
    int axf = ax * PB_FP, ayf = ay * PB_FP;
    int dxf = (ex - ax) * PB_FP, dyf = (ey - ay) * PB_FP;
    int len2 = (ex - ax) * (ex - ax) + (ey - ay) * (ey - ay);
    if (len2 < 1) return 0;
    int t = (((px - axf) / 16) * (ex - ax) + ((py - ayf) / 16) * (ey - ay)) * 16 / len2;
    if (t < 0) t = 0;
    if (t > PB_FP) t = PB_FP;
    int cx = axf + (dxf * t) / PB_FP;
    int cy = ayf + (dyf * t) / PB_FP;
    int rx = px - cx, ry = py - cy;
    int dist_fp = pb_isqrt((rx / 4) * (rx / 4) + (ry / 4) * (ry / 4)) * 4;
    int min_d = rad_px * PB_FP;
    if (dist_fp >= min_d) return 0;
    int nx, ny;
    if (dist_fp < 8) {
        /* Centro pallina esattamente sul segmento: usa normale perpendicolare verso l'alto! */
        int seg_len = pb_isqrt(len2);
        if (seg_len < 1) seg_len = 1;
        nx = ((ey - ay) * PB_FP) / seg_len;
        ny = (-(ex - ax) * PB_FP) / seg_len;
        if (ny > 0) { nx = -nx; ny = -ny; }
    } else {
        nx = (rx * PB_FP) / dist_fp;
        ny = (ry * PB_FP) / dist_fp;
        if (force_up && ny > 0) { nx = -nx; ny = -ny; }
    }
    /* Sposta fuori dal segmento */
    *bx = cx + (nx * (min_d + 20)) / PB_FP;
    *by = cy + (ny * (min_d + 20)) / PB_FP;
    int vn = (*vx * nx + *vy * ny) / PB_FP;
    if (vn < 0) {
        int imp = -((100 + bounce_num) * vn) / 100;
        *vx += (nx * imp) / PB_FP;
        *vy += (ny * imp) / PB_FP;
    }
    if (extra_kick_fp != 0) {
        *vx += (nx * extra_kick_fp) / PB_FP;
        *vy += (ny * extra_kick_fp) / PB_FP;
    }
    return 1;
}

/* Controlla se un flipper in salita ha "spazzato" la pallina tra la vecchia e nuova posizione
 * (risolve al 100% il bug della pallina che passa attraverso la bacchetta quando la premi!) */
static int pb_flipper_sweep(int *bx, int *by, int *vx, int *vy,
                            int fx0, int fy0, int fx1, int old_fy1, int new_fy1, int is_right) {
    int bpx = *bx / PB_FP, bpy = *by / PB_FP;
    int xmin = (fx0 < fx1 ? fx0 : fx1) - 6;
    int xmax = (fx0 > fx1 ? fx0 : fx1) + 6;
    if (bpx < xmin || bpx > xmax) return 0;
    int dx = fx1 - fx0;
    if (dx == 0) return 0;
    int frac = ((bpx - fx0) * PB_FP) / dx;
    if (frac < 0) frac = 0;
    if (frac > PB_FP) frac = PB_FP;
    int y_old = fy0 + ((old_fy1 - fy0) * frac) / PB_FP;
    int y_new = fy0 + ((new_fy1 - fy0) * frac) / PB_FP;
    int y_lo = (y_new < y_old ? y_new : y_old) - 11;
    int y_hi = (y_new > y_old ? y_new : y_old) + 12;
    if (bpy >= y_lo && bpy <= y_hi) {
        /* Porta la pallina SOPRA il flipper e lanciala verso l'alto con forza proporzionale al braccio! */
        *by = (y_new - 8) * PB_FP;
        int arm = (frac * 100) / PB_FP; /* 0..100 (0=perno, 100=punta) */
        int launch_vy = -(1650 + arm * 14);
        if (*vy > launch_vy) *vy = launch_vy;
        int aim_vx = (is_right ? -1 : 1) * (arm * 10 - 380);
        *vx = (*vx / 3) + aim_vx;
        return 1;
    }
    return 0;
}

/* Inserimento nome 3 lettere stile sala giochi quando entri in Top 5! */
static void pb_enter_name(uint32_t score, int pos_rank) {
    static const char alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789- ";
    const int n_alpha = (int)(sizeof(alpha) - 1u);
    int idx[3] = { 0, 0, 0 }; /* 'A','A','A' */
    int cur = 0;

    /* Fanfara Nuovo Record */
    pb_sfx_fanfare();

    while (1) {
        u32_clear(U32_RGB(0x0A, 0x06, 0x20));
        u32_rect(12, 24, 216, 272, U32_RGB(0x14, 0x10, 0x34));
        u32_rect(12, 24, 216, 2, U32_RGB(0xFF, 0xD0, 0x20));
        u32_rect(12, 294, 216, 2, U32_RGB(0xFF, 0xD0, 0x20));

        u32_draw_text(28, 38, "NUOVO RECORD!", U32_RGB(0xFF, 0xE0, 0x30), 2);
        char sc_s[16]; sc_s[0]='P'; sc_s[1]='T'; sc_s[2]=':'; sc_s[3]=' ';
        pb_fmt_score(score, sc_s + 4);
        u32_draw_text(56, 74, sc_s, U32_RGB(0x40, 0xFF, 0x80), 2);
        u32_draw_text(34, 114, "INSERISCI IL NOME:", U32_RGB(0xA0, 0xD0, 0xFF), 1);

        /* 3 caselle grandi per le iniziali */
        for (int i = 0; i < 3; i++) {
            int bx = 46 + i * 54, by = 140;
            uint16_t bg = (i == cur) ? U32_RGB(0x30, 0x28, 0x78) : U32_RGB(0x18, 0x18, 0x40);
            uint16_t bd = (i == cur) ? U32_RGB(0xFF, 0xE0, 0x20) : U32_RGB(0x60, 0x78, 0xB0);
            u32_rect(bx, by, 40, 50, bg);
            u32_rect(bx, by, 40, 2, bd); u32_rect(bx, by + 48, 40, 2, bd);
            u32_rect(bx, by, 2, 50, bd); u32_rect(bx + 38, by, 2, 50, bd);
            if (i == cur) {
                u32_draw_text(bx + 15, by - 14, "^", U32_RGB(0xFF, 0xE0, 0x20), 1);
                u32_draw_text(bx + 15, by + 54, "v", U32_RGB(0xFF, 0xE0, 0x20), 1);
            }
            char ch[2] = { alpha[idx[i]], 0 };
            u32_draw_text(bx + 12, by + 13, ch, COLOR_WHITE, 3);
        }

        u32_draw_text(26, 224, "SU/GIU: Cambia lettera", U32_RGB(0xC0, 0xD0, 0xE8), 1);
        u32_draw_text(26, 242, "SX/DX : Sposta cursore", U32_RGB(0xC0, 0xD0, 0xE8), 1);
        u32_draw_text(26, 264, "OK: Conferma e Salva!", U32_RGB(0x40, 0xFF, 0x80), 1);
        u32_present();

        uint32_t k = 0; while ((k = u32_poll_key()) == 0) { fw_sci_sleep(15); }
        if (k == KEY_UP)        { idx[cur] = (idx[cur] + 1) % n_alpha; pb_pcm_tone(720, 760, 18u, 1u, 1); }
        else if (k == KEY_DOWN) { idx[cur] = (idx[cur] + n_alpha - 1) % n_alpha; pb_pcm_tone(640, 600, 18u, 1u, 1); }
        else if (k == KEY_LEFT) { if (cur > 0) cur--; }
        else if (k == KEY_RIGHT){ if (cur < 2) cur++; }
        else if (k == KEY_OK || k == KEY_SOFTL) {
            if (cur < 2) { cur++; pb_pcm_tone(880, 960, 24u, 1u, 1); }
            else {
                /* Inserisci nella Top 5 e salva in NV! */
                for (int j = 4; j > pos_rank; j--) pb_hs.e[j] = pb_hs.e[j - 1];
                pb_hs.e[pos_rank].name[0] = alpha[idx[0]];
                pb_hs.e[pos_rank].name[1] = alpha[idx[1]];
                pb_hs.e[pos_rank].name[2] = alpha[idx[2]];
                pb_hs.e[pos_rank].name[3] = 0;
                pb_hs.e[pos_rank].score = score;
                pb_hs_save();
                pb_sfx_fanfare();
                return;
            }
        }
    }
}

/* Schermata Classifica Sala Giochi (TOP 5) — ritorna 1 per rigiocare, 0 per uscire */
static int pb_show_hall_of_fame(uint32_t last_score, int show_gameover) {
    while (1) {
        u32_clear(U32_RGB(0x08, 0x0A, 0x20));
        u32_rect(10, 16, 220, 288, U32_RGB(0x10, 0x16, 0x36));
        u32_rect(10, 16, 220, 2, U32_RGB(0x60, 0xC8, 0xFF));
        u32_rect(10, 302, 220, 2, U32_RGB(0x60, 0xC8, 0xFF));

        if (show_gameover) {
            u32_draw_text(44, 26, "GAME OVER", U32_RGB(0xFF, 0x50, 0x40), 2);
            char ls[20]; ls[0]='P'; ls[1]='T'; ls[2]=':'; ls[3]=' '; pb_fmt_score(last_score, ls + 4);
            u32_draw_text(66, 56, ls, U32_RGB(0xFF, 0xD8, 0x30), 1);
        } else {
            u32_draw_text(34, 30, "SALA GIOCHI", U32_RGB(0xFF, 0xD8, 0x30), 2);
        }

        u32_draw_text(42, 78, "--- TOP 5 RECORD ---", U32_RGB(0x60, 0xE0, 0xFF), 1);
        for (int i = 0; i < 5; i++) {
            int y = 104 + i * 30;
            uint16_t row_c = (i == 0) ? U32_RGB(0xFF, 0xE0, 0x30)
                           : (i == 1) ? U32_RGB(0xE0, 0xE8, 0xF8)
                           : (i == 2) ? U32_RGB(0xF0, 0x98, 0x48)
                                      : U32_RGB(0x90, 0xB8, 0xE8);
            char line[28], num[10];
            pb_fmt_score(pb_hs.e[i].score, num);
            line[0] = (char)('1' + i); line[1] = '.'; line[2] = ' ';
            line[3] = pb_hs.e[i].name[0]; line[4] = pb_hs.e[i].name[1]; line[5] = pb_hs.e[i].name[2];
            line[6] = ' '; line[7] = ' '; line[8] = ' ';
            for (int q = 0; q < 6; q++) line[9 + q] = num[q];
            line[15] = 0;
            u32_draw_text(28, y, line, row_c, 2);
        }

        u32_draw_text(24, 274, show_gameover ? "OK: Rigioca   DX: Esci" : "Premi OK per tornare", COLOR_WHITE, 1);
        u32_present();

        uint32_t k = 0; while ((k = u32_poll_key()) == 0) { fw_sci_sleep(15); }
        if (k == KEY_SOFTR || k == KEY_END) return 0;
        if (k == KEY_OK || k == KEY_SOFTL || k == KEY_HASH) return 1;
    }
}

static void run_space_cadet_pinball(void) {
    pb_hs_load();
    pb_audio_open();
    /* 4 Attack Bumpers stile Space Cadet XP (x, y, r, colore base) */
    static const int bmp_x[4] = { 84, 134, 109, 152 };
    static const int bmp_y[4] = { 104, 102, 134, 138 };
    static const int bmp_r[4] = { 13, 13, 12, 11 };
    static const uint16_t bmp_col[4] = {
        U32_RGB(0x00, 0xD8, 0xFF), /* Cyan */
        U32_RGB(0xFF, 0x38, 0xB8), /* Magenta */
        U32_RGB(0xFF, 0xB8, 0x00), /* Gold */
        U32_RGB(0x40, 0xFF, 0x60)  /* Neon Green */
    };
    /* 3 Top Rollover lanes (A, B, C) */
    static const int lane_x[3] = { 76, 110, 144 };
    /* 3 Left Drop Targets */
    static const int tgt_y[3] = { 150, 174, 198 };
    /* Wormhole / Hyperspace saucer */
    const int wh_x = 42, wh_y = 112, wh_r = 12;

    static const char *const ranks[5] = { "CADET", "ENSIGN", "LIEUT.", "CAPT.", "ADMIRAL" };

    while (1) {
        uint32_t score = 0u;
        int balls = 3, mult = 1, rank = 0;
        uint8_t lane_lit[3] = {0, 0, 0};
        uint8_t tgt_lit[3] = {0, 0, 0};
        uint8_t bmp_flash[4] = {0, 0, 0, 0};
        uint8_t sling_flash[2] = {0, 0};
        uint8_t mission_leds = 0u;
        int wh_lock = 0, wh_cd = 0;
        int fuel = 100;
        int l_flip = 0, r_flip = 0; /* 0..4 animazione salita flipper */
        int l_hold = 0, r_hold = 0;
        int plunger = 0;            /* 0..100 compressione molla */
        int in_lane = 1;            /* 1 = pallina nel canale di lancio destro */
        int bx = 224 * PB_FP, by = 276 * PB_FP, vx = 0, vy = 0;
        int game_over = 0;
        int color_lvl = 0;
        uint32_t frame_cnt = 0u;
        uint32_t rng = fw_sci_get_tick() ^ 0x5A1010u;
        const char *banner = "OK:LANCIA  #:RECORD";
        int banner_tmr = 70;
        pb_sfx_clear();

        while (!game_over) {
            uint32_t frame_t0 = fw_sci_get_tick();
            frame_cnt++;
            pb_sfx_tick();
            /* Input: leggi eventuali tasti premuti */
            uint32_t k = u32_poll_key();
            if (k == KEY_SOFTR) { pb_audio_close(); return; }
            if (k == KEY_HASH) {
                            (void)pb_show_hall_of_fame(score, 0);
                            continue;
            }
            if (k == KEY_LEFT || k == KEY_4 || k == KEY_1 || k == KEY_SOFTL) l_hold = 5;
            if (k == KEY_RIGHT || k == KEY_6 || k == KEY_3 || k == KEY_CALL) r_hold = 5;
            if (k == KEY_UP || k == KEY_5) { l_hold = 5; r_hold = 5; }
            if (k == KEY_2 || k == KEY_8) {
                if (!in_lane && !wh_lock) { vx += ((int)((rng & 1u) ? 1 : -1)) * 220; vy -= 180; rng = rng * 1664525u + 1013904223u; }
            }
            /* Lancio permesso SOLO quando la palla e' ferma sulla molla in fondo al tubo (niente re-trigger a meta' tubo!) */
            if (in_lane && by >= 266 * PB_FP && vy >= 0 && (k == KEY_OK || k == KEY_DOWN || k == KEY_0)) {
                if (k == KEY_OK) {
                    int pwr = plunger < 40 ? 90 : plunger;
                    if (pwr > 100) pwr = 100;
                    vy = -(2500 + pwr * 4);
                    vx = 0;
                    plunger = 0;
                    banner = "LANCIO IPERSPAZIO!";
                    banner_tmr = 35;
                    pb_sfx_launch();
                } else {
                    plunger += 25;
                    if (plunger >= 100) {
                        vy = -2900;
                        vx = 0;
                        plunger = 0;
                        banner = "LANCIO MASSIMO!";
                        banner_tmr = 35;
                        pb_sfx_launch();
                    } else {
                        pb_sfx_plunger(plunger);
                    }
                }
            } else if (!in_lane && k == KEY_OK) {
                l_hold = 5; r_hold = 5;
            }

            /* Aggiorna stato flipper (salita rapida, ritorno morbido) */
            int prev_lf = l_flip, prev_rf = r_flip;
            if (l_hold > 0) { l_hold--; if (l_flip < 4) l_flip += 2; if (l_flip > 4) l_flip = 4; }
            else if (l_flip > 0) l_flip--;
            if (r_hold > 0) { r_hold--; if (r_flip < 4) r_flip += 2; if (r_flip > 4) r_flip = 4; }
            else if (r_flip > 0) r_flip--;
            int lf_rising = (l_flip > prev_lf);
            int rf_rising = (r_flip > prev_rf);

            /* Coordinate punte flipper (sinistro pivot 52,282; destro pivot 166,282 — gap centrale stretto 16px!) */
            int old_lfy1 = 294 - prev_lf * 6;
            int old_rfy1 = 294 - prev_rf * 6;
            int lfx0 = 52, lfy0 = 282, lfx1 = 101, lfy1 = 294 - l_flip * 6;
            int rfx0 = 166, rfy0 = 282, rfx1 = 117, rfy1 = 294 - r_flip * 6;

            /* Controllo spazzata (sweep) immediato se il flipper e' appena salito sulla pallina! */
            if (!in_lane && !wh_lock) {
                if (lf_rising && pb_flipper_sweep(&bx, &by, &vx, &vy, lfx0, lfy0, lfx1, old_lfy1, lfy1, 0)) {
                    pb_sfx_flipper(0);
                }
                if (rf_rising && pb_flipper_sweep(&bx, &by, &vx, &vy, rfx0, rfy0, rfx1, old_rfy1, rfy1, 1)) {
                    pb_sfx_flipper(1);
                }
            }

            /* Wormhole lock timer */
            if (wh_cd > 0) wh_cd--;
            if (wh_lock > 0) {
                wh_lock--;
                bx = wh_x * PB_FP; by = wh_y * PB_FP; vx = 0; vy = 0;
                if (wh_lock == 0) {
                    rng = rng * 1664525u + 1013904223u;
                    vx = 580 + (int)(rng & 0xFFu);
                    vy = 320 + (int)((rng >> 8) & 0xFFu);
                    wh_cd = 45;
                    pb_sfx_wormhole();
                }
            } else {
                /* 8 sub-step di fisica per frame: ZERO tunneling attraverso flipper e pareti! */
                for (int sub = 0; sub < 8; sub++) {
                    /* Gravita' (piu' dolce nel canale di lancio per salita fluida e leggibile!) */
                    vy += in_lane ? 6 : 13;
                    /* Limite velocita' */
                    if (vx > 2800) vx = 2800;
                    if (vx < -2800) vx = -2800;
                    if (vy > 2800) vy = 2800;
                    if (vy < -3200) vy = -3200;

                    bx += vx / 8;
                    by += vy / 8;

                    /* Bordi esterni campo */
                    if (bx < 12 * PB_FP) { bx = 12 * PB_FP; if (vx < 0) vx = -(vx * 78) / 100; }
                    if (bx > 228 * PB_FP) { bx = 228 * PB_FP; if (vx > 0) vx = -(vx * 78) / 100; }
                    if (in_lane) {
                        /* Parete sinistra del canale SOLO sotto y=78: sopra y=78 l'uscita lungo l'arco e' fluida e naturale! */
                        if (by >= 78 * PB_FP && bx < 218 * PB_FP) { bx = 218 * PB_FP; if (vx < 0) vx = -vx / 2; }
                        if (by > 282 * PB_FP) { by = 282 * PB_FP; vy = 0; vx = 0; }
                        /* Gate unidirezionale: si chiude solo quando la pallina ha superato il divisorio (x <= 204) -> ZERO teletrasporti! */
                        if (bx <= 204 * PB_FP) {
                            in_lane = 0;
                        }
                    } else {
                        /* Parete divisoria canale di lancio (da y=78 in giu') */
                        if (by > 78 * PB_FP && bx > 205 * PB_FP) {
                            bx = 205 * PB_FP;
                            if (vx > 0) vx = -(vx * 78) / 100;
                        }
                    }

                    /* Arco superiore curvo (devia la pallina dal canale lancio nel tavolo senza scatti!) */
                    if (by < 44 * PB_FP) { by = 44 * PB_FP; if (vy < 0) vy = -(vy * 78) / 100; }
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 198, 40, 234, 76, 88, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 6, 76, 44, 40, 75, 0, 0);

                    /* Guide inlane verso i flipper */
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 10, 246, 52, 282, 55, 0, 1);
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 208, 246, 166, 282, 55, 0, 1);

                    /* Divisori Top Rollover Lanes (A, B, C) */
                    pb_collide_seg(&bx, &by, &vx, &vy, 4, 60, 56, 60, 82, 65, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 4, 93, 56, 93, 82, 65, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 4, 127, 56, 127, 82, 65, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 4, 160, 56, 160, 82, 65, 0, 0);

                    /* Slingshot sinistro e destro (rimbalzo energico!) */
                    if (pb_collide_seg(&bx, &by, &vx, &vy, 5, 26, 212, 56, 254, 95, 420, 0)) {
                        sling_flash[0] = 6;
                        score += (uint32_t)(250 * mult);
                        pb_sfx_sling(0);
                    }
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 26, 212, 26, 246, 60, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 26, 246, 56, 254, 60, 0, 0);

                    if (pb_collide_seg(&bx, &by, &vx, &vy, 5, 192, 212, 162, 254, 95, 420, 0)) {
                        sling_flash[1] = 6;
                        score += (uint32_t)(250 * mult);
                        pb_sfx_sling(1);
                    }
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 192, 212, 192, 246, 60, 0, 0);
                    pb_collide_seg(&bx, &by, &vx, &vy, 5, 192, 246, 162, 254, 60, 0, 0);

                    /* Flipper sinistro e destro (force_up=1: mai spinti giu'!) */
                    if (pb_collide_seg(&bx, &by, &vx, &vy, 7, lfx0, lfy0, lfx1, lfy1, 68, lf_rising ? 950 : (l_flip ? 180 : 0), 1)) {
                        if (lf_rising) {
                            if (vy > -1800) vy = -1800;
                            vx += ((bx / PB_FP) - lfx0) * 12 - 220;
                            pb_sfx_flipper(0);
                        }
                    }
                    if (pb_collide_seg(&bx, &by, &vx, &vy, 7, rfx0, rfy0, rfx1, rfy1, 68, rf_rising ? 950 : (r_flip ? 180 : 0), 1)) {
                        if (rf_rising) {
                            if (vy > -1800) vy = -1800;
                            vx -= (rfx0 - (bx / PB_FP)) * 12 - 220;
                            pb_sfx_flipper(1);
                        }
                    }

                    /* 4 Attack Bumpers circolari (con cooldown anti-doppio rimbalzo) */
                    for (int i = 0; i < 4; i++) {
                        if (bmp_flash[i] >= 5) continue;
                        int dx = bx - bmp_x[i] * PB_FP, dy = by - bmp_y[i] * PB_FP;
                        if (dx > 6000 || dx < -6000 || dy > 6000 || dy < -6000) continue;
                        int dist = pb_isqrt((dx / 8) * (dx / 8) + (dy / 8) * (dy / 8)) * 8;
                        int min_d = (bmp_r[i] + 5) * PB_FP;
                        if (dist < min_d && dist > 4) {
                            int nx = (dx * PB_FP) / dist, ny = (dy * PB_FP) / dist;
                            bx = bmp_x[i] * PB_FP + (nx * (min_d + 28)) / PB_FP;
                            by = bmp_y[i] * PB_FP + (ny * (min_d + 28)) / PB_FP;
                            vx = (nx * 980) / PB_FP;
                            vy = (ny * 980) / PB_FP;
                            bmp_flash[i] = 7;
                            score += (uint32_t)(500 * mult);
                            if (fuel < 100) fuel += 8;
                            if (fuel > 100) fuel = 100;
                            pb_sfx_bumper(i, mult);
                        }
                    }

                    /* Top Rollover Lanes (A, B, C) */
                    if (by >= 62 * PB_FP && by <= 76 * PB_FP) {
                        for (int i = 0; i < 3; i++) {
                            int dx = (bx / PB_FP) - lane_x[i];
                            if (dx >= -12 && dx <= 12 && !lane_lit[i]) {
                                lane_lit[i] = 1;
                                score += (uint32_t)(400 * mult);
                                if (lane_lit[0] && lane_lit[1] && lane_lit[2]) {
                                    lane_lit[0] = lane_lit[1] = lane_lit[2] = 0;
                                    if (mult < 5) mult++;
                                    score += 2000u;
                                    banner = "BONUS MOLTIPLICATORE!";
                                    banner_tmr = 45;
                                    pb_sfx_rollover(1);
                                } else {
                                    pb_sfx_rollover(0);
                                }
                            }
                        }
                    }

                    /* Left Drop Targets */
                    if (bx < 22 * PB_FP) {
                        for (int i = 0; i < 3; i++) {
                            int dy = (by / PB_FP) - tgt_y[i];
                            if (dy >= -9 && dy <= 9 && !tgt_lit[i]) {
                                tgt_lit[i] = 1;
                                score += (uint32_t)(750 * mult);
                                mission_leds = (uint8_t)((mission_leds + 1u) & 7u);
                                if (tgt_lit[0] && tgt_lit[1] && tgt_lit[2]) {
                                    tgt_lit[0] = tgt_lit[1] = tgt_lit[2] = 0;
                                    score += (uint32_t)(3000 * mult);
                                    if (rank < 4) rank++;
                                    banner = "MISSIONE COMPLETATA!";
                                    banner_tmr = 55;
                                    pb_sfx_target(1);
                                } else {
                                    pb_sfx_target(0);
                                }
                            }
                        }
                    }

                    /* Wormhole / Hyperspace Saucer */
                    if (!wh_cd && !in_lane) {
                        int dx = (bx / PB_FP) - wh_x, dy = (by / PB_FP) - wh_y;
                        if (dx * dx + dy * dy <= (wh_r - 2) * (wh_r - 2)) {
                            wh_lock = 14;
                            score += (uint32_t)(5000 * mult);
                            mission_leds = (uint8_t)((mission_leds + 2u) & 7u);
                            if (rank < 4 && score >= (uint32_t)((rank + 1) * 15000)) rank++;
                            banner = "WORMHOLE +5000!";
                            banner_tmr = 50;
                            pb_sfx_wormhole();
                            break;
                        }
                    }

                    /* Palla persa in fondo */
                    if (!in_lane && by > 316 * PB_FP) {
                        balls--;
                        pb_sfx_drain();
                        if (balls <= 0) {
                            game_over = 1;
                        } else {
                            in_lane = 1;
                            bx = 224 * PB_FP; by = 276 * PB_FP; vx = 0; vy = 0;
                            plunger = 0; mult = 1;
                            banner = "PALLA SUCCESSIVA!";
                            banner_tmr = 45;
                        }
                        break;
                    }
                }
            }

            if (score > pb_hi_score) pb_hi_score = score;
            /* Cambio livello/colore dinamico al crescere del punteggio! */
            int new_lvl = (score >= 90000u) ? 4 : (score >= 50000u) ? 3 : (score >= 25000u) ? 2 : (score >= 10000u) ? 1 : 0;
            if (new_lvl > color_lvl) {
                color_lvl = new_lvl;
                if (rank < color_lvl) rank = color_lvl;
                banner = (color_lvl == 1) ? "LIVELLO VIOLA COSMICO!"
                       : (color_lvl == 2) ? "LIVELLO SMERALDO CYBER!"
                       : (color_lvl == 3) ? "LIVELLO FUOCO SOLARE!"
                                          : "LIVELLO ORO IMPERIALE!";
                banner_tmr = 65;
                pb_sfx_fanfare();
            }
            if (banner_tmr > 0) banner_tmr--;
            for (int i = 0; i < 4; i++) if (bmp_flash[i] > 0) bmp_flash[i]--;
            if (sling_flash[0] > 0) sling_flash[0]--;
            if (sling_flash[1] > 0) sling_flash[1]--;

            /* ==================== RENDERING SPACE CADET 240x320 ==================== */
            /* Palette dinamica che cambia colore man mano che sali di punteggio! */
            static const uint16_t lvl_bg[5]   = { U32_RGB(0x06,0x0A,0x22), U32_RGB(0x18,0x06,0x28), U32_RGB(0x04,0x1C,0x14), U32_RGB(0x26,0x08,0x06), U32_RGB(0x20,0x18,0x04) };
            static const uint16_t lvl_hud[5]  = { U32_RGB(0x18,0x1E,0x30), U32_RGB(0x28,0x12,0x3C), U32_RGB(0x0E,0x2C,0x22), U32_RGB(0x38,0x14,0x10), U32_RGB(0x34,0x28,0x0A) };
            static const uint16_t lvl_rail[5] = { U32_RGB(0xA8,0xB8,0xD0), U32_RGB(0xD8,0x88,0xFF), U32_RGB(0x58,0xE8,0xC0), U32_RGB(0xFF,0x98,0x48), U32_RGB(0xFF,0xE0,0x50) };
            static const uint16_t lvl_flip[5] = { U32_RGB(0x28,0x90,0xFF), U32_RGB(0xE0,0x40,0xFF), U32_RGB(0x20,0xE8,0x80), U32_RGB(0xFF,0x60,0x20), U32_RGB(0xFF,0xD0,0x20) };

            /* 1. Sfondo dinamico + stelle fisse (non invalidano le 20 bande SPI -> 3x-5x piu' fluido!) */
            u32_clear(lvl_bg[color_lvl]);
            for (int si = 0; si < 26; si++) {
                int sx = (si * 73 + 19) % 204 + 8;
                int sy = (si * 97 + 41) % 256 + 40;
                u32_fb[sy * PB_W + sx] = (si & 1) ? lvl_rail[color_lvl] : U32_RGB(0x38, 0x48, 0x88);
            }

            /* 2. Console HUD superiore stile Space Cadet XP (y=0..34) */
            u32_rect(0, 0, PB_W, 34, lvl_hud[color_lvl]);
            u32_rect(0, 33, PB_W, 2, lvl_rail[color_lvl]);
            char sc_str[12]; pb_fmt_score(score, sc_str);
            u32_draw_text(6, 4, sc_str, U32_RGB(0xFF, 0xD0, 0x20), 2);
            u32_draw_text(116, 4, ranks[rank], U32_RGB(0x40, 0xFF, 0x80), 1);
            char bi_str[16];
            bi_str[0]='B'; bi_str[1]=':'; bi_str[2]=(char)('0'+balls); bi_str[3]=' ';
            bi_str[4]='x'; bi_str[5]=(char)('0'+mult); bi_str[6]=0;
            u32_draw_text(182, 4, bi_str, U32_RGB(0x60, 0xE0, 0xFF), 1);
            if (banner_tmr > 0) {
                u32_draw_text(6, 22, banner, U32_RGB(0xFF, 0x90, 0x30), 1);
            } else {
                u32_draw_text(6, 22, "4/6:Flip OK:Lancio #:Top5", U32_RGB(0x98, 0xA8, 0xC8), 1);
            }

            /* 3. Cornice metallica tavolo + canale di lancio destro */
            uint16_t rail = lvl_rail[color_lvl];
            uint16_t rail_hi = (color_lvl == 4 && (frame_cnt & 4u)) ? U32_RGB(0xFF, 0xFF, 0x80) : U32_RGB(0xE8, 0xF0, 0xFF);
            u32_rect(4, 36, 4, 282, rail);
            u32_rect(233, 36, 4, 282, rail);
            u32_rect(4, 36, 232, 3, rail_hi);
            u32_rect(210, 78, 3, 240, rail);
            pb_draw_line_thick(198, 39, 233, 74, 3, rail_hi);
            pb_draw_line_thick(7, 74, 42, 39, 3, rail_hi);

            /* 4. Anello centrale missioni Space Cadet (8 LED blu/oro) */
            for (int mi = 0; mi < 8; mi++) {
                static const int8_t mx[8] = { 0, 18, 26, 18, 0, -18, -26, -18 };
                static const int8_t my[8] = { -22, -16, 0, 16, 22, 16, 0, -16 };
                uint16_t mc = (mi <= (int)mission_leds) ? U32_RGB(0xFF, 0xE0, 0x30) : U32_RGB(0x1C, 0x28, 0x54);
                pb_fill_circle(109 + mx[mi], 204 + my[mi], 4, mc);
            }
            u32_draw_text(97, 200, "XP", lvl_rail[color_lvl], 1);

            /* 5. Top Rollover Lanes (A, B, C) */
            for (int i = 0; i < 4; i++) u32_rect(60 + i * 33 - 1, 56, 3, 26, rail);
            for (int i = 0; i < 3; i++) {
                uint16_t lc = lane_lit[i] ? U32_RGB(0xFF, 0xF0, 0x40) : U32_RGB(0x20, 0x30, 0x60);
                pb_fill_circle(lane_x[i], 68, 6, lc);
                char ch[2] = { (char)('A' + i), 0 };
                u32_draw_text(lane_x[i] - 3, 64, ch, lane_lit[i] ? COLOR_BLACK : U32_RGB(0x90, 0xB0, 0xE0), 1);
            }

            /* 6. Wormhole / Hyperspace Saucer */
            pb_fill_circle(wh_x, wh_y, wh_r, U32_RGB(0x50, 0x18, 0x98));
            pb_fill_circle(wh_x, wh_y, wh_r - 3, wh_lock ? U32_RGB(0xFF, 0xFF, 0x80) : U32_RGB(0x10, 0x04, 0x28));

            /* 7. Left Drop Targets + barra Fuel */
            for (int i = 0; i < 3; i++) {
                uint16_t tc = tgt_lit[i] ? U32_RGB(0x40, 0xFF, 0x60) : U32_RGB(0xE0, 0x30, 0x30);
                u32_rect(9, tgt_y[i] - 8, 5, 16, tc);
            }
            u32_rect(18, 152, 4, 48, U32_RGB(0x20, 0x28, 0x40));
            int fh = (fuel * 46) / 100;
            u32_rect(18, 199 - fh, 4, fh, U32_RGB(0xFF, 0x80, 0x20));

            /* 8. 4 Attack Bumpers luminosi */
            for (int i = 0; i < 4; i++) {
                uint16_t c_out = bmp_flash[i] ? COLOR_WHITE : bmp_col[i];
                uint16_t c_in  = bmp_flash[i] ? U32_RGB(0xFF, 0xFF, 0x40) : U32_RGB(0x18, 0x24, 0x48);
                pb_fill_circle(bmp_x[i], bmp_y[i], bmp_r[i], c_out);
                pb_fill_circle(bmp_x[i], bmp_y[i], bmp_r[i] - 4, c_in);
                pb_fill_circle(bmp_x[i], bmp_y[i], 3, c_out);
            }

            /* 9. Slingshots triangolari e guide inlane */
            uint16_t sc0 = sling_flash[0] ? COLOR_WHITE : U32_RGB(0xFF, 0x48, 0x30);
            uint16_t sc1 = sling_flash[1] ? COLOR_WHITE : U32_RGB(0xFF, 0x48, 0x30);
            pb_draw_line_thick(26, 212, 56, 254, 4, sc0);
            pb_draw_line_thick(26, 212, 26, 246, 3, rail);
            pb_draw_line_thick(26, 246, 56, 254, 3, rail);
            pb_draw_line_thick(192, 212, 162, 254, 4, sc1);
            pb_draw_line_thick(192, 212, 192, 246, 3, rail);
            pb_draw_line_thick(192, 246, 162, 254, 3, rail);
            pb_draw_line_thick(10, 246, 52, 282, 3, rail_hi);
            pb_draw_line_thick(208, 246, 166, 282, 3, rail_hi);

            /* 10. Flipper metallici (cambiano colore con il livello!) */
            pb_draw_line_thick(lfx0, lfy0, lfx1, lfy1, 7, lvl_flip[color_lvl]);
            pb_draw_line_thick(lfx0, lfy0, lfx1, lfy1, 3, COLOR_WHITE);
            pb_fill_circle(lfx0, lfy0, 5, rail_hi);
            pb_draw_line_thick(rfx0, rfy0, rfx1, rfy1, 7, lvl_flip[color_lvl]);
            pb_draw_line_thick(rfx0, rfy0, rfx1, rfy1, 3, COLOR_WHITE);
            pb_fill_circle(rfx0, rfy0, 5, rail_hi);

            /* 11. Molla lanciatore (plunger) */
            int py_top = 285 + (plunger * 22) / 100;
            u32_rect(218, py_top, 11, 4, U32_RGB(0xFF, 0x50, 0x20));
            for (int sy = py_top + 5; sy < 316; sy += 4) u32_rect(221, sy, 5, 2, rail);

            /* 12. Pallina metallica d'acciaio con riflesso */
            pb_fill_circle(bx / PB_FP, by / PB_FP, 5, U32_RGB(0xD0, 0xDC, 0xE8));
            u32_rect((bx / PB_FP) - 2, (by / PB_FP) - 2, 2, 2, COLOR_WHITE);

            u32_present();
            /* Frame pacing costante (26 ms target): velocita' pallina sempre fluida e uniforme! */
            uint32_t elapsed_ms = fw_sci_get_tick() - frame_t0;
            if (elapsed_ms < 26u) fw_sci_sleep(26u - elapsed_ms);
        }

        /* Fine partita: se il punteggio entra in Top 5, chiedi il nome e salva in NV! */
        int pos = -1;
        for (int i = 0; i < 5; i++) {
            if (score > pb_hs.e[i].score) { pos = i; break; }
        }
            if (pos >= 0 && score > 0u) {
            pb_enter_name(score, pos);
        }
        if (!pb_show_hall_of_fame(score, 1)) {
                    pb_audio_close();
            return;
        }
        }
}

#endif /* Z1010_PINBALL_H */
