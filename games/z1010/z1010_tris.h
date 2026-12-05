#ifndef Z1010_TRIS_H
#define Z1010_TRIS_H

/* =========================================================================
 * TRIS (TIC-TAC-TOE) vs PC — Z1010 Native 240x320 Edition
 * 3 livelli: Facile, Medio, Imbattibile (Minimax perfetto).
 * Comandi:
 *   Frecce + OK  : Muovi cursore e piazza la X
 *   Tasti 1..9   : Piazza subito la X nella casella 1..9
 *   SoftL / *    : Cambia difficolta' (Facile / Medio / Imbattibile)
 *   #            : Azzera punteggio
 *   SoftR        : Torna al menu Giochi
 * ========================================================================= */

static const uint8_t tris_wins[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, /* righe */
    {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, /* colonne */
    {0, 4, 8}, {2, 4, 6}             /* diagonali */
};

static int tris_check_winner(const uint8_t b[9], int *win_line) {
    for (int i = 0; i < 8; i++) {
        uint8_t a = b[tris_wins[i][0]];
        if (a && a == b[tris_wins[i][1]] && a == b[tris_wins[i][2]]) {
            if (win_line) *win_line = i;
            return (int)a;
        }
    }
    if (win_line) *win_line = -1;
    return 0;
}

static int tris_is_full(const uint8_t b[9]) {
    for (int i = 0; i < 9; i++) if (b[i] == 0u) return 0;
    return 1;
}

/* Minimax ricorsivo (1 = Giocatore X, 2 = PC O) */
static int tris_minimax(uint8_t b[9], int depth, int is_pc) {
    int w = tris_check_winner(b, 0);
    if (w == 2) return 10 - depth;
    if (w == 1) return depth - 10;
    if (tris_is_full(b)) return 0;

    int best = is_pc ? -100 : 100;
    for (int i = 0; i < 9; i++) {
        if (b[i] != 0u) continue;
        b[i] = is_pc ? 2u : 1u;
        int sc = tris_minimax(b, depth + 1, !is_pc);
        b[i] = 0u;
        if (is_pc) {
            if (sc > best) best = sc;
        } else {
            if (sc < best) best = sc;
        }
    }
    return best;
}

static int tris_find_immediate(uint8_t b[9], uint8_t sym) {
    for (int i = 0; i < 9; i++) {
        if (b[i] != 0u) continue;
        b[i] = sym;
        int w = tris_check_winner(b, 0);
        b[i] = 0u;
        if (w == (int)sym) return i;
    }
    return -1;
}

/* Sceglie la mossa del PC in base alla difficolta': 0=Facile, 1=Medio, 2=Imbattibile */
static int tris_ai_move(uint8_t b[9], int diff, uint32_t *rng) {
    int empty[9], n = 0;
    for (int i = 0; i < 9; i++) if (b[i] == 0u) empty[n++] = i;
    if (n == 0) return -1;

    *rng = (*rng) * 1664525u + 1013904223u;

    if (diff == 0) {
        /* Facile: 30% controlla se puo' vincere subito, altrimenti mossa casuale */
        if (((*rng >> 16) % 10u) < 3u) {
            int win = tris_find_immediate(b, 2u);
            if (win >= 0) return win;
        }
        return empty[(*rng >> 8) % (uint32_t)n];
    }

    if (diff == 1) {
        /* Medio: vince subito se puo', blocca subito se l'utente sta per vincere,
         * altrimenti 60% mossa strategica (centro/angoli), 40% casuale */
        int win = tris_find_immediate(b, 2u);
        if (win >= 0) return win;
        int blk = tris_find_immediate(b, 1u);
        if (blk >= 0) return blk;
        if (((*rng >> 16) % 10u) < 6u) {
            if (b[4] == 0u) return 4;
            static const int corners[4] = {0, 2, 6, 8};
            int c_avail[4], cn = 0;
            for (int i = 0; i < 4; i++) if (b[corners[i]] == 0u) c_avail[cn++] = corners[i];
            if (cn > 0) return c_avail[(*rng >> 8) % (uint32_t)cn];
        }
        return empty[(*rng >> 8) % (uint32_t)n];
    }

    /* Imbattibile (Minimax perfetto) */
    if (n == 9) return 4; /* prima mossa: centro */
    int best_sc = -100, best_moves[9], bn = 0;
    for (int i = 0; i < 9; i++) {
        if (b[i] != 0u) continue;
        b[i] = 2u;
        int sc = tris_minimax(b, 0, 0);
        b[i] = 0u;
        if (sc > best_sc) {
            best_sc = sc;
            bn = 0;
            best_moves[bn++] = i;
        } else if (sc == best_sc) {
            best_moves[bn++] = i;
        }
    }
    return best_moves[(*rng >> 8) % (uint32_t)bn];
}

/* Disegna una linea spessa (riusa la stessa logica pulita del flipper) */
static void tris_draw_thick_line(int x0, int y0, int x1, int y1, int thick, uint16_t col) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps < 1) steps = 1;
    int half = thick / 2;
    for (int i = 0; i <= steps; i++) {
        int x = x0 + (dx * i) / steps;
        int y = y0 + (dy * i) / steps;
        u32_rect(x - half, y - half, thick, thick, col);
    }
}

/* Disegna la X in stile 3D (ombra + corpo rosso/corallo + riflesso chiaro) */
static void tris_draw_x(int cx, int cy, int r) {
    uint16_t shadow = U32_RGB(0x55, 0x10, 0x10);
    uint16_t main_c = U32_RGB(0xF0, 0x38, 0x38);
    uint16_t hi_c   = U32_RGB(0xFF, 0xA8, 0x98);
    tris_draw_thick_line(cx - r + 2, cy - r + 2, cx + r + 2, cy + r + 2, 7, shadow);
    tris_draw_thick_line(cx + r + 2, cy - r + 2, cx - r + 2, cy + r + 2, 7, shadow);
    tris_draw_thick_line(cx - r, cy - r, cx + r, cy + r, 7, main_c);
    tris_draw_thick_line(cx + r, cy - r, cx - r, cy + r, 7, main_c);
    tris_draw_thick_line(cx - r - 1, cy - r - 1, cx + r - 1, cy + r - 1, 2, hi_c);
    tris_draw_thick_line(cx + r - 1, cy - r - 1, cx - r - 1, cy + r - 1, 2, hi_c);
}

/* Disegna la O in stile 3D (anello azzurro con ombra e riflesso) */
static void tris_draw_o(int cx, int cy, int r) {
    int r_out2 = (r + 3) * (r + 3);
    int r_in2  = (r - 4) * (r - 4);
    uint16_t shadow = U32_RGB(0x0B, 0x38, 0x62);
    uint16_t main_c = U32_RGB(0x1E, 0xB8, 0xFF);
    uint16_t hi_c   = U32_RGB(0xB8, 0xEE, 0xFF);
    /* Ombra */
    for (int dy = -(r + 3); dy <= r + 3; dy++) {
        for (int dx = -(r + 3); dx <= r + 3; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r_out2 && d2 >= r_in2) {
                int px = cx + dx + 2, py = cy + dy + 2;
                if ((unsigned)px < U32_SCREEN_W && (unsigned)py < U32_SCREEN_H)
                    u32_fb[py * U32_SCREEN_W + px] = shadow;
            }
        }
    }
    /* Corpo + riflesso in alto a sinistra */
    for (int dy = -(r + 3); dy <= r + 3; dy++) {
        for (int dx = -(r + 3); dx <= r + 3; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r_out2 && d2 >= r_in2) {
                int px = cx + dx, py = cy + dy;
                if ((unsigned)px < U32_SCREEN_W && (unsigned)py < U32_SCREEN_H) {
                    uint16_t c = (dx + dy < -r / 2) ? hi_c : main_c;
                    u32_fb[py * U32_SCREEN_W + px] = c;
                }
            }
        }
    }
}

static void tris_fmt_int(int v, char *out) {
    char tmp[8]; int n = 0;
    if (v < 0) v = 0;
    do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v && n < 6);
    int p = 0;
    while (n > 0) out[p++] = tmp[--n];
    out[p] = 0;
}

static void run_tris_game(void) {
    static const char *const diff_names[3] = { "FACILE", "MEDIO", "IMBAT." };
    uint8_t board[9];
    int diff = 1; /* Default: Medio */
    int sc_you = 0, sc_draw = 0, sc_pc = 0;
    int cur = 4;  /* Cursore al centro */
    int winner = 0, win_line = -1, game_over = 0;
    int pc_starts = 0;
    uint32_t rng = fw_sci_get_tick() ^ 0x72151010u;
    const char *status = "Tocca a te (X)!";

    for (int i = 0; i < 9; i++) board[i] = 0u;

    /* Geometria griglia 3x3 centrata */
    const int gx = 24, gy = 90, cell = 64; /* 3*64 = 192px (24..216) */

    while (1) {
        /* Sfondo scuro elegante blu notte */
        u32_rect(0, 0, U32_SCREEN_W, U32_SCREEN_H, U32_RGB(0x0E, 0x16, 0x26));

        /* Barra titolo superiore */
        u32_rect(0, 0, U32_SCREEN_W, 28, U32_RGB(0x18, 0x2A, 0x48));
        u32_rect(0, 27, U32_SCREEN_W, 1, U32_RGB(0x38, 0x68, 0xA8));
        se_draw_text(10, 7, "TRIS vs PC", U32_RGB(0xFF, 0xFF, 0xFF), 1);

        /* Badge difficolta' in alto a destra */
        uint16_t badge_bg = (diff == 0) ? U32_RGB(0x1E, 0x7A, 0x38)
                          : (diff == 1) ? U32_RGB(0xC8, 0x78, 0x10)
                                        : U32_RGB(0xB8, 0x24, 0x28);
        u32_rect(154, 4, 80, 20, badge_bg);
        u32_rect(154, 4, 80, 1, U32_RGB(0xFF, 0xFF, 0xFF));
        se_draw_text(162, 7, diff_names[diff], U32_RGB(0xFF, 0xFF, 0xFF), 1);

        /* Box segnapunti (TU / PARI / PC) */
        char nb[8];
        /* Box TU (X) */
        u32_rect(10, 34, 70, 32, U32_RGB(0x28, 0x18, 0x22));
        u32_rect(10, 34, 70, 1, U32_RGB(0xF0, 0x38, 0x38));
        se_draw_text(18, 37, "TU (X)", U32_RGB(0xFF, 0x88, 0x88), 1);
        tris_fmt_int(sc_you, nb);
        se_draw_text(38, 51, nb, U32_RGB(0xFF, 0xFF, 0xFF), 1);

        /* Box PARI */
        u32_rect(85, 34, 70, 32, U32_RGB(0x1C, 0x24, 0x34));
        u32_rect(85, 34, 70, 1, U32_RGB(0x90, 0xA8, 0xC8));
        se_draw_text(102, 37, "PARI", U32_RGB(0xB8, 0xCC, 0xE0), 1);
        tris_fmt_int(sc_draw, nb);
        se_draw_text(115, 51, nb, U32_RGB(0xFF, 0xFF, 0xFF), 1);

        /* Box PC (O) */
        u32_rect(160, 34, 70, 32, U32_RGB(0x14, 0x26, 0x3C));
        u32_rect(160, 34, 70, 1, U32_RGB(0x1E, 0xB8, 0xFF));
        se_draw_text(168, 37, "PC (O)", U32_RGB(0x78, 0xD8, 0xFF), 1);
        tris_fmt_int(sc_pc, nb);
        se_draw_text(190, 51, nb, U32_RGB(0xFF, 0xFF, 0xFF), 1);

        /* Stato turno / risultato */
        uint16_t st_col = U32_RGB(0xE8, 0xF0, 0xFF);
        if (game_over) {
            if (winner == 1) st_col = U32_RGB(0x48, 0xFF, 0x78);
            else if (winner == 2) st_col = U32_RGB(0xFF, 0x60, 0x60);
            else st_col = U32_RGB(0xFF, 0xD8, 0x48);
        }
        se_draw_text(24, 71, status, st_col, 1);

        /* Pannello griglia 3x3 con cornice 3D */
        u32_rect(gx - 4, gy - 4, cell * 3 + 8, cell * 3 + 8, U32_RGB(0x2A, 0x42, 0x68));
        u32_rect(gx - 2, gy - 2, cell * 3 + 4, cell * 3 + 4, U32_RGB(0x14, 0x22, 0x38));

        for (int i = 0; i < 9; i++) {
            int r = i / 3, c = i % 3;
            int x = gx + c * cell;
            int y = gy + r * cell;
            int is_sel = (!game_over && i == cur);
            int is_win_cell = 0;
            if (win_line >= 0) {
                if (i == tris_wins[win_line][0] || i == tris_wins[win_line][1] || i == tris_wins[win_line][2])
                    is_win_cell = 1;
            }
            uint16_t bg = is_win_cell ? U32_RGB(0x28, 0x48, 0x32)
                        : is_sel      ? U32_RGB(0x22, 0x3C, 0x64)
                                      : U32_RGB(0x16, 0x26, 0x40);
            u32_rect(x + 2, y + 2, cell - 4, cell - 4, bg);

            /* Bordo cursore dorato */
            if (is_sel) {
                uint16_t gold = U32_RGB(0xFF, 0xD0, 0x20);
                u32_rect(x + 2, y + 2, cell - 4, 2, gold);
                u32_rect(x + 2, y + cell - 4, cell - 4, 2, gold);
                u32_rect(x + 2, y + 2, 2, cell - 4, gold);
                u32_rect(x + cell - 4, y + 2, 2, cell - 4, gold);
            }

            if (board[i] == 0u) {
                /* Numero guida 1..9 nell'angolo in alto a sinistra */
                char d[2] = { (char)('1' + i), 0 };
                se_draw_text(x + 7, y + 6, d, U32_RGB(0x46, 0x62, 0x88), 1);
            } else if (board[i] == 1u) {
                tris_draw_x(x + cell / 2, y + cell / 2, 18);
            } else {
                tris_draw_o(x + cell / 2, y + cell / 2, 18);
            }
        }

        /* Linee divisorie della griglia */
        uint16_t grid_c = U32_RGB(0x48, 0x70, 0xA8);
        u32_rect(gx + cell - 1, gy, 2, cell * 3, grid_c);
        u32_rect(gx + cell * 2 - 1, gy, 2, cell * 3, grid_c);
        u32_rect(gx, gy + cell - 1, cell * 3, 2, grid_c);
        u32_rect(gx, gy + cell * 2 - 1, cell * 3, 2, grid_c);

        /* Linea luminosa di vittoria sopra i 3 simboli */
        if (win_line >= 0) {
            int i0 = tris_wins[win_line][0], i2 = tris_wins[win_line][2];
            int x0 = gx + (i0 % 3) * cell + cell / 2;
            int y0 = gy + (i0 / 3) * cell + cell / 2;
            int x1 = gx + (i2 % 3) * cell + cell / 2;
            int y1 = gy + (i2 / 3) * cell + cell / 2;
            uint16_t lc = (winner == 1) ? U32_RGB(0x40, 0xFF, 0x78) : U32_RGB(0xFF, 0xD8, 0x30);
            tris_draw_thick_line(x0, y0, x1, y1, 5, lc);
        }

        /* Barra inferiore softkey */
        u32_rect(0, 290, U32_SCREEN_W, 30, U32_RGB(0x14, 0x22, 0x3A));
        u32_rect(0, 290, U32_SCREEN_W, 1, U32_RGB(0x38, 0x68, 0xA8));
        se_draw_text(8, 298, game_over ? "Nuova" : "Livello", U32_RGB(0xFF, 0xFF, 0xFF), 1);
        se_draw_text(92, 298, game_over ? "OK:Rigioca" : "1-9 / OK", U32_RGB(0xA8, 0xC4, 0xE8), 1);
        se_draw_text(196, 298, "Esci", U32_RGB(0xFF, 0xFF, 0xFF), 1);

        u32_present();

        /* Attesa input */
        uint32_t k = 0;
        while ((k = u32_poll_key()) == 0) {
            fw_sci_sleep(15);
        }

        if (k == KEY_SOFTR) return;

        /* Reset punteggio con # */
        if (k == KEY_HASH) {
            sc_you = sc_draw = sc_pc = 0;
            if (!set_silent) (void)zap_api_play_tone(600, 30);
            continue;
        }

        /* Cambio livello difficolta' con * oppure SoftL (durante partita) */
        if (k == KEY_STAR || (!game_over && k == KEY_SOFTL)) {
            diff = (diff + 1) % 3;
            for (int i = 0; i < 9; i++) board[i] = 0u;
            winner = 0; win_line = -1; game_over = 0; cur = 4;
            status = "Livello cambiato! Tocca a te";
            if (!set_silent) (void)zap_api_play_tone(780, 35);
            continue;
        }

        /* Fine partita: OK o SoftL avvia nuova manche (alternando chi inizia) */
        if (game_over) {
            if (k == KEY_OK || k == KEY_SOFTL) {
                for (int i = 0; i < 9; i++) board[i] = 0u;
                winner = 0; win_line = -1; game_over = 0; cur = 4;
                pc_starts = !pc_starts;
                if (pc_starts) {
                    int m = tris_ai_move(board, diff, &rng);
                    if (m >= 0) board[m] = 2u;
                    status = "PC ha iniziato! Tocca a te";
                    if (!set_silent) (void)zap_api_play_tone(520, 35);
                } else {
                    status = "Tocca a te (X)!";
                    if (!set_silent) (void)zap_api_play_tone(660, 30);
                }
            }
            continue;
        }

        /* Movimento cursore */
        int play_cell = -1;
        if (k == KEY_LEFT)       cur = (cur / 3) * 3 + ((cur % 3 + 2) % 3);
        else if (k == KEY_RIGHT) cur = (cur / 3) * 3 + ((cur % 3 + 1) % 3);
        else if (k == KEY_UP)    cur = (cur + 6) % 9;
        else if (k == KEY_DOWN)  cur = (cur + 3) % 9;
        else if (k == KEY_OK)    play_cell = cur;
        else if (k == KEY_1) play_cell = 0;
        else if (k == KEY_2) play_cell = 1;
        else if (k == KEY_3) play_cell = 2;
        else if (k == KEY_4) play_cell = 3;
        else if (k == KEY_5) play_cell = 4;
        else if (k == KEY_6) play_cell = 5;
        else if (k == KEY_7) play_cell = 6;
        else if (k == KEY_8) play_cell = 7;
        else if (k == KEY_9) play_cell = 8;

        if (play_cell >= 0) {
            cur = play_cell;
            if (board[play_cell] != 0u) {
                if (!set_silent) (void)zap_api_play_tone(240, 40);
                continue;
            }
            /* Mossa dell'utente (X) */
            board[play_cell] = 1u;
            if (!set_silent) (void)zap_api_play_tone(880, 30);

            winner = tris_check_winner(board, &win_line);
            if (winner == 1) {
                sc_you++;
                game_over = 1;
                status = "HAI VINTO! Premi OK";
                if (!set_silent) {
                    (void)zap_api_play_tone(1046, 70);
                    fw_sci_sleep(80);
                    (void)zap_api_play_tone(1318, 120);
                }
                continue;
            }
            if (tris_is_full(board)) {
                sc_draw++;
                game_over = 1;
                status = "PAREGGIO! Premi OK";
                if (!set_silent) (void)zap_api_play_tone(620, 100);
                continue;
            }

            /* Breve pausa per mostrare la X prima della risposta del PC */
            u32_rect(24, 68, 200, 18, U32_RGB(0x0E, 0x16, 0x26));
            se_draw_text(24, 71, "PC sta pensando...", U32_RGB(0x78, 0xD8, 0xFF), 1);
            tris_draw_x(gx + (play_cell % 3) * cell + cell / 2,
                        gy + (play_cell / 3) * cell + cell / 2, 18);
            u32_present();
            fw_sci_sleep(240);

            /* Mossa del PC (O) */
            int pc_m = tris_ai_move(board, diff, &rng);
            if (pc_m >= 0) {
                board[pc_m] = 2u;
                if (!set_silent) (void)zap_api_play_tone(520, 35);
            }

            winner = tris_check_winner(board, &win_line);
            if (winner == 2) {
                sc_pc++;
                game_over = 1;
                status = "HA VINTO IL PC! OK";
                if (!set_silent) {
                    (void)zap_api_play_tone(392, 80);
                    fw_sci_sleep(90);
                    (void)zap_api_play_tone(294, 140);
                }
            } else if (tris_is_full(board)) {
                sc_draw++;
                game_over = 1;
                status = "PAREGGIO! Premi OK";
                if (!set_silent) (void)zap_api_play_tone(620, 100);
            } else {
                status = "Tocca a te (X)!";
            }
        }
    }
}

#endif /* Z1010_TRIS_H */
