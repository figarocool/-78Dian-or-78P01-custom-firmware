#ifndef Z1010_XP_GAMES_H
#define Z1010_XP_GAMES_H

/* =========================================================================
 * Z1010 240x320:
 *  1) Solitario (Klondike) con cursore mouse freccia + drag & drop carte
 *     gialla, display LED rossi e bandierine
 * ========================================================================= */

/* Cursore mouse freccia stile Windows XP (12x16, bianco con bordo nero) */
static void xp_draw_cursor(int mx, int my) {
    static const uint16_t mask_blk[14] = {
        0x8000, 0xC000, 0xE000, 0xF000, 0xF800, 0xFC00, 0xFE00,
        0xFF00, 0xFF80, 0xFE00, 0xEF00, 0xCF00, 0x8780, 0x0780
    };
    static const uint16_t mask_wht[14] = {
        0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00,
        0x7F00, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0000
    };
    for (int r = 0; r < 14; r++) {
        int y = my + r;
        if ((unsigned)y >= 320u) continue;
        for (int c = 0; c < 10; c++) {
            int x = mx + c;
            if ((unsigned)x >= 240u) continue;
            uint16_t bit = (uint16_t)(0x8000u >> c);
            if (mask_wht[r] & bit) u32_fb[y * 240 + x] = COLOR_WHITE;
            else if (mask_blk[r] & bit) u32_fb[y * 240 + x] = COLOR_BLACK;
        }
    }
}

/* =========================================================================
 * 1. SOLITARIO (KLONDIKE WINDOWS XP)
 * ========================================================================= */
#define SOL_CW 30
#define SOL_CH 40

static void sol_draw_suit(int x, int y, int suit, uint16_t col) {
    if (suit == 0) { /* Cuori */
        u32_rect(x + 1, y, 2, 2, col); u32_rect(x + 5, y, 2, 2, col);
        u32_rect(x, y + 1, 8, 3, col);
        u32_rect(x + 1, y + 4, 6, 2, col);
        u32_rect(x + 2, y + 6, 4, 1, col);
        u32_rect(x + 3, y + 7, 2, 1, col);
    } else if (suit == 1) { /* Quadri */
        u32_rect(x + 3, y, 2, 8, col);
        u32_rect(x + 2, y + 1, 4, 6, col);
        u32_rect(x + 1, y + 2, 6, 4, col);
        u32_rect(x, y + 3, 8, 2, col);
    } else if (suit == 2) { /* Fiori */
        u32_rect(x + 2, y, 4, 3, col);
        u32_rect(x, y + 3, 8, 3, col);
        u32_rect(x + 3, y + 5, 2, 3, col);
        u32_rect(x + 2, y + 7, 4, 1, col);
    } else { /* Picche */
        u32_rect(x + 3, y, 2, 7, col);
        u32_rect(x + 2, y + 1, 4, 5, col);
        u32_rect(x + 1, y + 2, 6, 4, col);
        u32_rect(x, y + 3, 8, 2, col);
        u32_rect(x + 2, y + 7, 4, 1, col);
    }
}

static void sol_draw_card(int x, int y, uint8_t card, int face_up, int selected) {
    uint16_t frm = selected ? U32_RGB(0xFF, 0xE8, 0x00) : COLOR_BLACK;
    u32_rect(x, y, SOL_CW, SOL_CH, frm);
    if (!face_up) {
        u32_rect(x + 1, y + 1, SOL_CW - 2, SOL_CH - 2, COLOR_WHITE);
        u32_rect(x + 3, y + 3, SOL_CW - 6, SOL_CH - 6, U32_RGB(0x18, 0x48, 0xB8));
        for (int yy = y + 5; yy < y + SOL_CH - 4; yy += 4)
            for (int xx = x + 5; xx < x + SOL_CW - 4; xx += 4)
                u32_rect(xx, yy, 2, 2, U32_RGB(0x68, 0x98, 0xF8));
        return;
    }
    u32_rect(x + 1, y + 1, SOL_CW - 2, SOL_CH - 2, selected ? U32_RGB(0xFF, 0xFC, 0xC8) : COLOR_WHITE);
    int suit = card / 13;
    int rank = (card % 13) + 1;
    uint16_t col = (suit < 2) ? U32_RGB(0xD8, 0x10, 0x10) : U32_RGB(0x10, 0x10, 0x18);
    char rs[3];
    if (rank == 1) { rs[0] = 'A'; rs[1] = 0; }
    else if (rank == 10) { rs[0] = '1'; rs[1] = '0'; rs[2] = 0; }
    else if (rank == 11) { rs[0] = 'J'; rs[1] = 0; }
    else if (rank == 12) { rs[0] = 'Q'; rs[1] = 0; }
    else if (rank == 13) { rs[0] = 'K'; rs[1] = 0; }
    else { rs[0] = (char)('0' + rank); rs[1] = 0; }
    u32_draw_text(x + 3, y + 3, rs, col, 1);
    sol_draw_suit(x + SOL_CW - 10, y + 3, suit, col);
    sol_draw_suit(x + 11, y + 20, suit, col);
}

static void sol_draw_empty(int x, int y, int suit_hint) {
    u32_rect(x, y, SOL_CW, SOL_CH, U32_RGB(0x00, 0x54, 0x18));
    u32_rect(x + 1, y + 1, SOL_CW - 2, SOL_CH - 2, U32_RGB(0x00, 0x6A, 0x22));
    if (suit_hint >= 0) sol_draw_suit(x + 11, y + 16, suit_hint, U32_RGB(0x28, 0x98, 0x48));
    else u32_draw_text(x + 11, y + 16, "O", U32_RGB(0x30, 0xA8, 0x50), 1);
}

static void run_xp_solitaire(void) {
    while (1) {
        uint8_t deck[52];
        for (int i = 0; i < 52; i++) deck[i] = (uint8_t)i;
        uint32_t rng = fw_sci_get_tick() ^ 0x50117A1Eu;
        for (int i = 51; i > 0; i--) {
            rng = rng * 1664525u + 1013904223u;
            int j = (int)((rng >> 16) % (uint32_t)(i + 1));
            uint8_t t = deck[i]; deck[i] = deck[j]; deck[j] = t;
        }
        uint8_t stock[24], waste[24], found[4][13], tab[7][20], tab_up[7][20];
        int stock_n = 0, waste_n = 0, found_n[4] = {0,0,0,0}, tab_n[7] = {0,0,0,0};
        int di = 0;
        for (int c = 0; c < 7; c++) {
            for (int r = 0; r <= c; r++) {
                tab[c][r] = deck[di++];
                tab_up[c][r] = (r == c) ? 1u : 0u;
            }
            tab_n[c] = c + 1;
        }
        while (di < 52) stock[stock_n++] = deck[di++];

        int mx = 22, my = 52; /* Posizione cursore mouse */
        int drag_src = -1;    /* -1=nessuno, 0=waste, 1..7=tableau col (drag_src-1) */
        int drag_idx = 0;     /* indice prima carta presa in tableau */
        int score = 0, moves = 0, won = 0;

        while (1) {
            /* Controlla vittoria */
            if (found_n[0] == 13 && found_n[1] == 13 && found_n[2] == 13 && found_n[3] == 13) won = 1;

            /* Disegna tavolo verde Windows XP */
            u32_clear(U32_RGB(0x00, 0x7A, 0x28));
            /* Barra titolo blu Windows XP */
            u32_rect(0, 0, 240, 22, U32_RGB(0x0A, 0x48, 0xC8));
            u32_rect(0, 21, 240, 1, U32_RGB(0x60, 0x98, 0xFF));
            u32_draw_text(6, 7, "Solitario", COLOR_WHITE, 1);
            char st[24]; int sp = 0;
            st[sp++]='P'; st[sp++]=':';
            int sv = score < 0 ? 0 : score, sd[6], sn = 0;
            do { sd[sn++] = sv % 10; sv /= 10; } while (sv && sn < 5);
            while (sn) st[sp++] = (char)('0' + sd[--sn]);
            st[sp++]=' '; st[sp++]='M'; st[sp++]=':';
            sv = moves; sn = 0;
            do { sd[sn++] = sv % 10; sv /= 10; } while (sv && sn < 5);
            while (sn) st[sp++] = (char)('0' + sd[--sn]);
            st[sp] = 0;
            u32_draw_text(112, 7, st, U32_RGB(0xFF, 0xF0, 0x60), 1);

            /* Riga superiore: Stock (x=8), Waste (x=42), 4 Basi (x=104,138,172,206) */
            if (stock_n > 0) sol_draw_card(8, 28, 0, 0, 0);
            else sol_draw_empty(8, 28, -1);

            if (waste_n > 0) sol_draw_card(42, 28, waste[waste_n - 1], 1, drag_src == 0);
            else sol_draw_empty(42, 28, -1);

            for (int f = 0; f < 4; f++) {
                int fx = 104 + f * 33;
                if (found_n[f] > 0) sol_draw_card(fx, 28, found[f][found_n[f] - 1], 1, 0);
                else sol_draw_empty(fx, 28, f);
            }

            /* 7 Colonne Tableau */
            for (int c = 0; c < 7; c++) {
                int cx = 6 + c * 33;
                if (tab_n[c] == 0) {
                    sol_draw_empty(cx, 76, -1);
                } else {
                    int step = tab_n[c] > 10 ? 11 : (tab_n[c] > 7 ? 13 : 16);
                    for (int r = 0; r < tab_n[c]; r++) {
                        int cy = 76 + r * step;
                        int is_sel = (drag_src == c + 1 && r >= drag_idx);
                        sol_draw_card(cx, cy, tab[c][r], tab_up[c][r], is_sel);
                    }
                }
            }

            /* Se stiamo trascinando una carta, mostra un'anteprima vicino al cursore mouse */
            if (drag_src >= 0) {
                uint8_t top_c = (drag_src == 0) ? waste[waste_n - 1] : tab[drag_src - 1][drag_idx];
                int px = mx + 8, py = my + 6;
                if (px > 206) px = 206;
                if (py > 258) py = 258;
                sol_draw_card(px, py, top_c, 1, 1);
            }

            /* Barra comandi in basso */
            u32_rect(0, 302, 240, 18, U32_RGB(0x00, 0x50, 0x1A));
            u32_draw_text(4, 307, drag_src >= 0 ? "OK:Posa  SX:Annulla  DX:Esci" : "OK:Prendi  SX:Base  *:Nuova", COLOR_WHITE, 1);

            if (won) {
                u32_rect(36, 112, 168, 74, U32_RGB(0x0A, 0x48, 0xC8));
                u32_rect(38, 114, 164, 70, COLOR_WHITE);
                u32_draw_text(62, 126, "HAI VINTO!", U32_RGB(0x00, 0x80, 0x20), 2);
                u32_draw_text(48, 160, "OK: Nuova  DX: Esci", COLOR_BLACK, 1);
            }

            /* Cursore mouse XP sempre in primo piano */
            xp_draw_cursor(mx, my);
            u32_present();

            uint32_t k = 0; while ((k = u32_poll_key()) == 0) {}
            if (k == KEY_SOFTR) return;
            if (k == KEY_STAR) break; /* Nuova partita */
            if (won) { if (k == KEY_OK || k == KEY_SOFTL) break; continue; }

            /* Movimento cursore mouse con frecce */
            if (k == KEY_LEFT)  { mx -= 16; if (mx < 4) mx = 4; continue; }
            if (k == KEY_RIGHT) { mx += 16; if (mx > 232) mx = 232; continue; }
            if (k == KEY_UP)    { my -= 16; if (my < 26) my = 26; continue; }
            if (k == KEY_DOWN)  { my += 16; if (my > 296) my = 296; continue; }

            /* Softkey sinistro: annulla drag oppure manda carta sotto cursore direttamente in Base */
            if (k == KEY_SOFTL) {
                if (drag_src >= 0) { drag_src = -1; continue; }
                uint8_t card = 0xFF; int src_c = -1;
                if (my >= 28 && my <= 68 && mx >= 42 && mx <= 74 && waste_n > 0) {
                    card = waste[waste_n - 1]; src_c = 0;
                } else if (my >= 76) {
                    int c = (mx - 6) / 33;
                    if (c >= 0 && c < 7 && tab_n[c] > 0 && tab_up[c][tab_n[c] - 1]) {
                        card = tab[c][tab_n[c] - 1]; src_c = c + 1;
                    }
                }
                if (card != 0xFF) {
                    int f = card / 13, rk = card % 13;
                    if (found_n[f] == rk) {
                        found[f][found_n[f]++] = card;
                        if (src_c == 0) waste_n--;
                        else {
                            int c = src_c - 1; tab_n[c]--;
                            if (tab_n[c] > 0 && !tab_up[c][tab_n[c] - 1]) { tab_up[c][tab_n[c] - 1] = 1; score += 5; }
                        }
                        score += 10; moves++;
                        if (!set_silent) (void)zap_api_play_tone(1040, 25);
                    }
                }
                continue;
            }

            if (k == KEY_OK) {
                /* Click su Stock (mazzo in alto a sinistra) */
                if (my >= 26 && my <= 70 && mx >= 6 && mx <= 39) {
                    drag_src = -1;
                    if (stock_n > 0) {
                        waste[waste_n++] = stock[--stock_n];
                        moves++;
                        if (!set_silent) (void)zap_api_play_tone(620, 18);
                    } else if (waste_n > 0) {
                        while (waste_n > 0) stock[stock_n++] = waste[--waste_n];
                        if (score >= 10) score -= 10;
                    }
                    continue;
                }
                /* Click su Waste (scarti) */
                if (my >= 26 && my <= 70 && mx >= 40 && mx <= 74) {
                    if (drag_src == 0) { drag_src = -1; }
                    else if (drag_src < 0 && waste_n > 0) { drag_src = 0; drag_idx = 0; }
                    continue;
                }
                /* Click sulle 4 Basi (Foundations) */
                if (my >= 26 && my <= 70 && mx >= 102) {
                    int f = (mx - 104) / 33;
                    if (f >= 0 && f < 4 && drag_src >= 0) {
                        int can_single = (drag_src == 0) || (drag_idx == tab_n[drag_src - 1] - 1);
                        if (can_single) {
                            uint8_t card = (drag_src == 0) ? waste[waste_n - 1] : tab[drag_src - 1][drag_idx];
                            if ((int)(card / 13) == f && found_n[f] == (int)(card % 13)) {
                                found[f][found_n[f]++] = card;
                                if (drag_src == 0) waste_n--;
                                else {
                                    int c = drag_src - 1; tab_n[c]--;
                                    if (tab_n[c] > 0 && !tab_up[c][tab_n[c] - 1]) { tab_up[c][tab_n[c] - 1] = 1; score += 5; }
                                }
                                score += 10; moves++; drag_src = -1;
                                if (!set_silent) (void)zap_api_play_tone(1120, 28);
                            }
                        }
                    }
                    continue;
                }
                /* Click sulle 7 Colonne Tableau */
                if (my >= 74) {
                    int c = (mx - 6) / 33;
                    if (c < 0) c = 0;
                    if (c > 6) c = 6;
                    if (drag_src < 0) {
                        /* Prendi una carta (o pila scoperta) dalla colonna c */
                        if (tab_n[c] > 0) {
                            int step = tab_n[c] > 10 ? 11 : (tab_n[c] > 7 ? 13 : 16);
                            int pick = tab_n[c] - 1;
                            for (int r = tab_n[c] - 1; r >= 0; r--) {
                                int cy = 76 + r * step;
                                int h = (r == tab_n[c] - 1) ? SOL_CH : step;
                                if (my >= cy && my < cy + h) { pick = r; break; }
                            }
                            if (tab_up[c][pick]) {
                                drag_src = c + 1;
                                drag_idx = pick;
                                if (!set_silent) (void)zap_api_play_tone(700, 15);
                            }
                        }
                    } else {
                        /* Posa sulla colonna c */
                        if (drag_src == c + 1) { drag_src = -1; continue; }
                        uint8_t card = (drag_src == 0) ? waste[waste_n - 1] : tab[drag_src - 1][drag_idx];
                        int c_red = (card / 13) < 2, c_rk = card % 13;
                        int ok = 0;
                        if (tab_n[c] == 0) {
                            ok = (c_rk == 12); /* Solo Re su colonna vuota */
                        } else {
                            uint8_t dst = tab[c][tab_n[c] - 1];
                            int d_red = (dst / 13) < 2, d_rk = dst % 13;
                            ok = (tab_up[c][tab_n[c] - 1] && c_red != d_red && c_rk + 1 == d_rk);
                        }
                        if (ok) {
                            if (drag_src == 0) {
                                if (tab_n[c] < 20) { tab[c][tab_n[c]] = card; tab_up[c][tab_n[c]] = 1; tab_n[c]++; waste_n--; }
                            } else {
                                int sc = drag_src - 1;
                                for (int r = drag_idx; r < tab_n[sc] && tab_n[c] < 20; r++) {
                                    tab[c][tab_n[c]] = tab[sc][r];
                                    tab_up[c][tab_n[c]] = 1;
                                    tab_n[c]++;
                                }
                                tab_n[sc] = drag_idx;
                                if (tab_n[sc] > 0 && !tab_up[sc][tab_n[sc] - 1]) { tab_up[sc][tab_n[sc] - 1] = 1; score += 5; }
                            }
                            score += 5; moves++; drag_src = -1;
                            if (!set_silent) (void)zap_api_play_tone(880, 22);
                        } else {
                            drag_src = -1;
                        }
                    }
                }
            }
        }
    }
}


#endif
