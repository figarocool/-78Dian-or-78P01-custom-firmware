#ifndef Z1010_DAMA_H
#define Z1010_DAMA_H

/* =========================================================================
 * DAMA vs PC — Z1010 Native 240x320 Edition
 * Scacchiera 8x8 in legno 3D, pedine Avorio vs Rosso/Nero, Dame con corona.
 * Regole complete: presa obbligatoria, prese multiple, promozione a Dama.
 * 3 livelli IA: Facile, Medio (Minimax d=2), Difficile (Alpha-Beta d=4).
 * Comandi:
 *   Frecce + OK : Muovi cursore, seleziona pedina e sposta/mangia
 *   SoftL / *   : Cambia difficolta' (Facile / Medio / Difficile)
 *   #           : Deseleziona pedina
 *   SoftR       : Torna al menu Giochi
 * ========================================================================= */

/* Valori casella: 0=vuota, 1=Tu pedina, 2=Tu Dama, 3=PC pedina, 4=PC Dama */
typedef struct {
    int8_t fr, fc, tr, tc;
    int8_t cap_r, cap_c; /* -1 se mossa semplice, altrimenti coordinate pedina mangiata */
} dama_move_t;

static int dama_owner(uint8_t v) {
    if (v == 1u || v == 2u) return 1; /* Giocatore */
    if (v == 3u || v == 4u) return 2; /* PC */
    return 0;
}

static int dama_is_king(uint8_t v) {
    return (v == 2u || v == 4u);
}

/* Genera tutte le prese legali per una singola pedina (r,c) */
static int dama_gen_caps_for(const uint8_t b[8][8], int r, int c, dama_move_t *out, int max_n) {
    uint8_t v = b[r][c];
    int me = dama_owner(v);
    if (!me) return 0;
    int king = dama_is_king(v);
    static const int dr[4] = { -1, -1, 1, 1 };
    static const int dc[4] = { -1,  1,-1, 1 };
    int n = 0;
    for (int d = 0; d < 4; d++) {
        if (!king) {
            if (me == 1 && dr[d] > 0) continue; /* Tu vai verso l'alto */
            if (me == 2 && dr[d] < 0) continue; /* PC va verso il basso */
        }
        int mr = r + dr[d], mc = c + dc[d];
        int tr = r + dr[d] * 2, tc = c + dc[d] * 2;
        if ((unsigned)tr >= 8u || (unsigned)tc >= 8u) continue;
        int opp = dama_owner(b[mr][mc]);
        if (opp != 0 && opp != me && b[tr][tc] == 0u) {
            if (n < max_n) {
                out[n].fr = (int8_t)r; out[n].fc = (int8_t)c;
                out[n].tr = (int8_t)tr; out[n].tc = (int8_t)tc;
                out[n].cap_r = (int8_t)mr; out[n].cap_c = (int8_t)mc;
                n++;
            }
        }
    }
    return n;
}

/* Genera tutte le mosse legali per il giocatore `side` (1=Tu, 2=PC). Rispetta la presa obbligatoria! */
static int dama_gen_moves(const uint8_t b[8][8], int side, dama_move_t *out, int max_n, int *has_cap) {
    int n = 0;
    /* 1. Cerca prima tutte le prese obbligatorie */
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            if (dama_owner(b[r][c]) != side) continue;
            n += dama_gen_caps_for(b, r, c, out + n, max_n - n);
        }
    }
    if (n > 0) {
        if (has_cap) *has_cap = 1;
        return n;
    }
    if (has_cap) *has_cap = 0;

    /* 2. Nessuna presa: genera mosse semplici */
    static const int dr[4] = { -1, -1, 1, 1 };
    static const int dc[4] = { -1,  1,-1, 1 };
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            uint8_t v = b[r][c];
            if (dama_owner(v) != side) continue;
            int king = dama_is_king(v);
            for (int d = 0; d < 4; d++) {
                if (!king) {
                    if (side == 1 && dr[d] > 0) continue;
                    if (side == 2 && dr[d] < 0) continue;
                }
                int tr = r + dr[d], tc = c + dc[d];
                if ((unsigned)tr >= 8u || (unsigned)tc >= 8u) continue;
                if (b[tr][tc] == 0u && n < max_n) {
                    out[n].fr = (int8_t)r; out[n].fc = (int8_t)c;
                    out[n].tr = (int8_t)tr; out[n].tc = (int8_t)tc;
                    out[n].cap_r = -1; out[n].cap_c = -1;
                    n++;
                }
            }
        }
    }
    return n;
}

/* Applica una mossa; ritorna 1 se la pedina e' appena diventata Dama */
static int dama_apply_move(uint8_t b[8][8], const dama_move_t *m) {
    uint8_t v = b[m->fr][m->fc];
    b[m->fr][m->fc] = 0u;
    if (m->cap_r >= 0) b[m->cap_r][m->cap_c] = 0u;
    int promo = 0;
    if (v == 1u && m->tr == 0) { v = 2u; promo = 1; }
    else if (v == 3u && m->tr == 7) { v = 4u; promo = 1; }
    b[m->tr][m->tc] = v;
    return promo;
}

/* Valutazione posizionale per il PC (side=2 positivo, side=1 negativo) */
static int dama_eval(const uint8_t b[8][8]) {
    int sc = 0;
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            uint8_t v = b[r][c];
            if (!v) continue;
            int center = (c >= 2 && c <= 5 && r >= 2 && r <= 5) ? 6 : 0;
            if (v == 1u)      sc -= (100 + (7 - r) * 5 + center);
            else if (v == 2u) sc -= (185 + center * 2);
            else if (v == 3u) sc += (100 + r * 5 + center);
            else if (v == 4u) sc += (185 + center * 2);
        }
    }
    return sc;
}

static int dama_ab(uint8_t b[8][8], int depth, int alpha, int beta, int side) {
    dama_move_t mv[36];
    int hc = 0;
    int nm = dama_gen_moves(b, side, mv, 36, &hc);
    if (nm == 0) return (side == 2) ? (-9000 - depth) : (9000 + depth);
    if (depth <= 0) return dama_eval(b);

    uint8_t bak[8][8];
    if (side == 2) {
        int best = -10000;
        for (int i = 0; i < nm; i++) {
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) bak[r][c] = b[r][c];
            int promo = dama_apply_move(bak, &mv[i]);
            /* Se e' una presa e puo' continuare a mangiare, continua turno PC! */
            int next_side = 1;
            if (mv[i].cap_r >= 0 && !promo) {
                dama_move_t more[4];
                if (dama_gen_caps_for(bak, mv[i].tr, mv[i].tc, more, 4) > 0) next_side = 2;
            }
            int val = dama_ab(bak, next_side == 2 ? depth : depth - 1, alpha, beta, next_side);
            if (val > best) best = val;
            if (best > alpha) alpha = best;
            if (beta <= alpha) break;
        }
        return best;
    } else {
        int best = 10000;
        for (int i = 0; i < nm; i++) {
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) bak[r][c] = b[r][c];
            int promo = dama_apply_move(bak, &mv[i]);
            int next_side = 2;
            if (mv[i].cap_r >= 0 && !promo) {
                dama_move_t more[4];
                if (dama_gen_caps_for(bak, mv[i].tr, mv[i].tc, more, 4) > 0) next_side = 1;
            }
            int val = dama_ab(bak, next_side == 1 ? depth : depth - 1, alpha, beta, next_side);
            if (val < best) best = val;
            if (best < beta) beta = best;
            if (beta <= alpha) break;
        }
        return best;
    }
}

/* Sceglie la mossa migliore per il PC (diff: 0=Facile, 1=Medio, 2=Difficile) */
static int dama_ai_choose(const uint8_t b[8][8], int diff, uint32_t *rng,
                          int forced_r, int forced_c, dama_move_t *chosen) {
    dama_move_t mv[36];
    int nm = 0;
    if (forced_r >= 0) {
        nm = dama_gen_caps_for(b, forced_r, forced_c, mv, 36);
    } else {
        int hc = 0;
        nm = dama_gen_moves(b, 2, mv, 36, &hc);
    }
    if (nm <= 0) return 0;

    *rng = (*rng) * 1664525u + 1013904223u;
    if (diff == 0) {
        *chosen = mv[(*rng >> 8) % (uint32_t)nm];
        return 1;
    }

    int depth = (diff == 1) ? 2 : 4;
    int best_sc = -20000;
    int best_idx[36], bn = 0;
    uint8_t bak[8][8];
    for (int i = 0; i < nm; i++) {
        for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) bak[r][c] = b[r][c];
        int promo = dama_apply_move(bak, &mv[i]);
        int next_side = 1;
        if (mv[i].cap_r >= 0 && !promo) {
            dama_move_t more[4];
            if (dama_gen_caps_for(bak, mv[i].tr, mv[i].tc, more, 4) > 0) next_side = 2;
        }
        int sc = dama_ab(bak, depth - 1, -20000, 20000, next_side);
        if (sc > best_sc) {
            best_sc = sc; bn = 0; best_idx[bn++] = i;
        } else if (sc == best_sc) {
            best_idx[bn++] = i;
        }
    }
    *chosen = mv[best_idx[(*rng >> 8) % (uint32_t)bn]];
    return 1;
}

static void dama_init_board(uint8_t b[8][8]) {
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            b[r][c] = 0u;
            if (((r + c) & 1) == 1) {
                if (r < 3) b[r][c] = 3u;      /* PC in alto */
                else if (r > 4) b[r][c] = 1u; /* Tu in basso */
            }
        }
    }
}

/* Disegna pedina 3D con ombra, rilievo e corona dorata se Dama */
static void dama_draw_piece(int cx, int cy, uint8_t v) {
    int is_you = (v == 1u || v == 2u);
    int king = dama_is_king(v);
    uint16_t shadow = U32_RGB(0x18, 0x0E, 0x08);
    uint16_t rim    = is_you ? U32_RGB(0xC8, 0xB8, 0x90) : U32_RGB(0x68, 0x10, 0x10);
    uint16_t body   = is_you ? U32_RGB(0xF8, 0xF2, 0xE0) : U32_RGB(0xC8, 0x24, 0x24);
    uint16_t hi     = is_you ? U32_RGB(0xFF, 0xFF, 0xFF) : U32_RGB(0xFF, 0x78, 0x68);
    const int rad = 10;

    for (int dy = -rad; dy <= rad; dy++) {
        for (int dx = -rad; dx <= rad; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= rad * rad) {
                int px = cx + dx + 1, py = cy + dy + 2;
                if ((unsigned)px < U32_SCREEN_W && (unsigned)py < U32_SCREEN_H)
                    u32_fb[py * U32_SCREEN_W + px] = shadow;
            }
        }
    }
    for (int dy = -rad; dy <= rad; dy++) {
        for (int dx = -rad; dx <= rad; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= rad * rad) {
                int px = cx + dx, py = cy + dy;
                if ((unsigned)px < U32_SCREEN_W && (unsigned)py < U32_SCREEN_H) {
                    uint16_t c = (d2 > 64) ? rim : ((dx + dy < -4) ? hi : body);
                    u32_fb[py * U32_SCREEN_W + px] = c;
                }
            }
        }
    }
    if (king) {
        /* Corona dorata 3D al centro della Dama */
        uint16_t gold = U32_RGB(0xFF, 0xD8, 0x20);
        uint16_t gdk  = U32_RGB(0x98, 0x68, 0x08);
        u32_rect(cx - 5, cy + 1, 11, 3, gdk);
        u32_rect(cx - 5, cy - 1, 11, 3, gold);
        u32_rect(cx - 5, cy - 4, 2, 4, gold);
        u32_rect(cx - 1, cy - 5, 3, 5, gold);
        u32_rect(cx + 4, cy - 4, 2, 4, gold);
    }
}

static void dama_fmt_2(int v, char *out) {
    if (v < 0) v = 0;
    if (v >= 10) { out[0] = (char)('0' + (v / 10)); out[1] = (char)('0' + (v % 10)); out[2] = 0; }
    else { out[0] = (char)('0' + v); out[1] = 0; }
}

static void dama_render_board(const uint8_t b[8][8], int diff, const char *status,
                              int game_over, int cur_r, int cur_c, int sel_r, int sel_c,
                              int last_pc_r, int last_pc_c, int has_cap,
                              const dama_move_t *legal, int n_legal,
                              int sc_you, int sc_pc) {
    static const char *const diff_names[3] = { "FACILE", "MEDIO", "PRO" };
    const int bx0 = 8, by0 = 46, cs = 28;
    int cnt_you = 0, cnt_pc = 0;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) {
            if (dama_owner(b[r][c]) == 1) cnt_you++;
            else if (dama_owner(b[r][c]) == 2) cnt_pc++;
        }

    u32_clear(U32_RGB(0x1C, 0x12, 0x0C));

    u32_rect(0, 0, U32_SCREEN_W, 24, U32_RGB(0x36, 0x22, 0x14));
    u32_rect(0, 23, U32_SCREEN_W, 1, U32_RGB(0xC8, 0x98, 0x48));
    se_draw_text(8, 5, "DAMA vs PC", U32_RGB(0xFF, 0xEC, 0xA8), 1);

    uint16_t bbg = (diff == 0) ? U32_RGB(0x20, 0x78, 0x38)
                 : (diff == 1) ? U32_RGB(0xC0, 0x70, 0x10)
                               : U32_RGB(0xB8, 0x20, 0x20);
    u32_rect(164, 3, 70, 18, bbg);
    se_draw_text(174, 5, diff_names[diff], COLOR_WHITE, 1);

    char n1[4], n2[4], info[28];
    dama_fmt_2(cnt_you, n1); dama_fmt_2(cnt_pc, n2);
    info[0]='T'; info[1]='u'; info[2]=':';
    int p = 3, q = 0; while (n1[q]) info[p++] = n1[q++];
    info[p++]=' '; info[p++]='P'; info[p++]='C'; info[p++]=':';
    q = 0; while (n2[q]) info[p++] = n2[q++];
    info[p] = 0;
    se_draw_text(8, 27, status, game_over == 1 ? U32_RGB(0x40, 0xFF, 0x78) : (game_over == 2 ? U32_RGB(0xFF, 0x60, 0x60) : U32_RGB(0xFF, 0xE8, 0xB8)), 1);
    se_draw_text(162, 27, info, U32_RGB(0xC8, 0xD8, 0xF0), 1);

    u32_rect(bx0 - 3, by0 - 3, cs * 8 + 6, cs * 8 + 6, U32_RGB(0x98, 0x68, 0x30));
    u32_rect(bx0 - 1, by0 - 1, cs * 8 + 2, cs * 8 + 2, U32_RGB(0x48, 0x2C, 0x14));

    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            int x = bx0 + c * cs, y = by0 + r * cs;
            int dark = ((r + c) & 1);
            uint16_t sq = dark ? U32_RGB(0x6E, 0x44, 0x22) : U32_RGB(0xE8, 0xD2, 0xA8);

            if (r == last_pc_r && c == last_pc_c) sq = U32_RGB(0x98, 0x58, 0x18);

            if (!game_over && sel_r >= 0) {
                for (int i = 0; i < n_legal; i++) {
                    if (legal[i].fr == sel_r && legal[i].fc == sel_c && legal[i].tr == r && legal[i].tc == c) {
                        sq = (legal[i].cap_r >= 0) ? U32_RGB(0xC8, 0x38, 0x20) : U32_RGB(0x28, 0x88, 0x38);
                        break;
                    }
                }
            }
            u32_rect(x, y, cs, cs, sq);

            if (r == sel_r && c == sel_c) {
                uint16_t sc = U32_RGB(0x40, 0xE0, 0xFF);
                u32_rect(x, y, cs, 2, sc); u32_rect(x, y + cs - 2, cs, 2, sc);
                u32_rect(x, y, 2, cs, sc); u32_rect(x + cs - 2, y, 2, cs, sc);
            }

            if (b[r][c]) dama_draw_piece(x + cs / 2, y + cs / 2, b[r][c]);

            if (!game_over && r == cur_r && c == cur_c) {
                uint16_t gc = U32_RGB(0xFF, 0xE0, 0x20);
                u32_rect(x + 1, y + 1, cs - 2, 2, gc);
                u32_rect(x + 1, y + cs - 3, cs - 2, 2, gc);
                u32_rect(x + 1, y + 1, 2, cs - 2, gc);
                u32_rect(x + cs - 3, y + 1, 2, cs - 2, gc);
            }
        }
    }

    u32_rect(0, 276, U32_SCREEN_W, 44, U32_RGB(0x26, 0x18, 0x10));
    u32_rect(0, 276, U32_SCREEN_W, 1, U32_RGB(0xC8, 0x98, 0x48));
    char scr[28]; char s1[4], s2[4];
    dama_fmt_2(sc_you, s1); dama_fmt_2(sc_pc, s2);
    scr[0]='V';scr[1]='i';scr[2]='t';scr[3]='t';scr[4]='.';scr[5]=' ';scr[6]='T';scr[7]='u';scr[8]=':';
    p = 9; q = 0; while (s1[q]) scr[p++] = s1[q++];
    scr[p++]=' ';scr[p++]='-';scr[p++]=' ';scr[p++]='P';scr[p++]='C';scr[p++]=':';
    q = 0; while (s2[q]) scr[p++] = s2[q++]; scr[p] = 0;
    se_draw_text(44, 280, scr, U32_RGB(0xE8, 0xD4, 0xA8), 1);

    se_draw_text(8,   300, game_over ? "Nuova" : "Livello", COLOR_WHITE, 1);
    se_draw_text(84,  300, game_over ? "OK:Rigioca" : (has_cap ? "MANGIA!" : "OK:Muovi"), has_cap ? U32_RGB(0xFF, 0x80, 0x40) : U32_RGB(0xFF, 0xE0, 0x70), 1);
    se_draw_text(196, 300, "Esci", COLOR_WHITE, 1);

    u32_present();
}

static void run_dama_game(void) {
    uint8_t b[8][8];
    int diff = 1; /* Default: Medio */
    int cur_r = 5, cur_c = 2;
    int sel_r = -1, sel_c = -1;
    int chain_r = -1, chain_c = -1;
    int last_pc_r = -1, last_pc_c = -1;
    int game_over = 0;
    int sc_you = 0, sc_pc = 0;
    uint32_t rng = fw_sci_get_tick() ^ 0xDA3A1010u;
    const char *status = "Tocca a te (Bianche)!";

    dama_init_board(b);

    while (1) {
        dama_move_t legal[36];
        int has_cap = 0, n_legal = 0;
        if (!game_over) {
            if (chain_r >= 0) {
                n_legal = dama_gen_caps_for(b, chain_r, chain_c, legal, 36);
                has_cap = 1;
            } else {
                n_legal = dama_gen_moves(b, 1, legal, 36, &has_cap);
            }
            if (n_legal == 0) {
                game_over = 2; sc_pc++;
                status = "HA VINTO IL PC! OK";
            }
        }

        dama_render_board(b, diff, status, game_over, cur_r, cur_c, sel_r, sel_c,
                          last_pc_r, last_pc_c, has_cap, legal, n_legal, sc_you, sc_pc);

        uint32_t k = 0;
        while ((k = u32_poll_key()) == 0) { fw_sci_sleep(15); }
        if (k == KEY_SOFTR) return;

        if (k == KEY_STAR || (!game_over && k == KEY_SOFTL)) {
            diff = (diff + 1) % 3;
            dama_init_board(b);
            sel_r = sel_c = chain_r = chain_c = last_pc_r = last_pc_c = -1;
            game_over = 0;
            status = "Livello cambiato! Tocca a te";
            if (!set_silent) (void)zap_api_play_tone(780, 35);
            continue;
        }

        if (game_over) {
            if (k == KEY_OK || k == KEY_SOFTL) {
                dama_init_board(b);
                sel_r = sel_c = chain_r = chain_c = last_pc_r = last_pc_c = -1;
                game_over = 0;
                status = "Nuova partita! Tocca a te";
                if (!set_silent) (void)zap_api_play_tone(660, 35);
            }
            continue;
        }

        if (k == KEY_LEFT)       cur_c = (cur_c + 7) & 7;
        else if (k == KEY_RIGHT) cur_c = (cur_c + 1) & 7;
        else if (k == KEY_UP)    cur_r = (cur_r + 7) & 7;
        else if (k == KEY_DOWN)  cur_r = (cur_r + 1) & 7;
        else if (k == KEY_HASH && chain_r < 0) { sel_r = sel_c = -1; }
        else if (k == KEY_OK) {
            int chosen_i = -1;
            if (sel_r >= 0) {
                for (int i = 0; i < n_legal; i++) {
                    if (legal[i].fr == sel_r && legal[i].fc == sel_c &&
                        legal[i].tr == cur_r && legal[i].tc == cur_c) {
                        chosen_i = i; break;
                    }
                }
            }
            if (chosen_i >= 0) {
                dama_move_t mv = legal[chosen_i];
                int promo = dama_apply_move(b, &mv);
                if (!set_silent) (void)zap_api_play_tone(mv.cap_r >= 0 ? 960 : 680, 35);

                if (mv.cap_r >= 0 && !promo) {
                    dama_move_t more[4];
                    if (dama_gen_caps_for(b, mv.tr, mv.tc, more, 4) > 0) {
                        chain_r = sel_r = mv.tr;
                        chain_c = sel_c = mv.tc;
                        status = "Presa multipla! Mangia ancora!";
                        continue;
                    }
                }
                sel_r = sel_c = chain_r = chain_c = -1;
                last_pc_r = last_pc_c = -1;
                status = promo ? "DAMA! PC sta pensando..." : "PC sta pensando...";

                /* Ridisegna SUBITO tutta la scacchiera con la TUA mossa visibile, poi attendi 650ms! */
                dama_render_board(b, diff, status, 0, cur_r, cur_c, -1, -1,
                                  -1, -1, 0, legal, 0, sc_you, sc_pc);
                fw_sci_sleep(650u);
                while (u32_poll_key() != 0) {} /* scarta tasti premuti durante l'attesa */

                /* Turno del PC (con pausa visibile su ogni salto se fa presa multipla!) */
                int pc_fr = -1, pc_fc = -1;
                int pc_moved = 0;
                while (1) {
                    dama_move_t pcm;
                    if (!dama_ai_choose(b, diff, &rng, pc_fr, pc_fc, &pcm)) break;
                    pc_moved = 1;
                    int pc_promo = dama_apply_move(b, &pcm);
                    last_pc_r = pcm.tr; last_pc_c = pcm.tc;
                    if (!set_silent) (void)zap_api_play_tone(pcm.cap_r >= 0 ? 420 : 520, 40);
                    if (pcm.cap_r >= 0 && !pc_promo) {
                        dama_move_t more[4];
                        if (dama_gen_caps_for(b, pcm.tr, pcm.tc, more, 4) > 0) {
                            dama_render_board(b, diff, "PC mangia ancora...", 0, cur_r, cur_c, -1, -1,
                                              last_pc_r, last_pc_c, 0, legal, 0, sc_you, sc_pc);
                            fw_sci_sleep(500u);
                            pc_fr = pcm.tr; pc_fc = pcm.tc;
                            continue;
                        }
                    }
                    break;
                }
                if (!pc_moved) {
                    game_over = 1; sc_you++;
                    status = "HAI VINTO! Premi OK";
                    if (!set_silent) {
                        (void)zap_api_play_tone(1046, 70); fw_sci_sleep(80);
                        (void)zap_api_play_tone(1318, 120);
                    }
                } else {
                    status = "Tocca a te (Bianche)!";
                }
            } else if (chain_r < 0 && dama_owner(b[cur_r][cur_c]) == 1) {
                int can_move = 0;
                for (int i = 0; i < n_legal; i++)
                    if (legal[i].fr == cur_r && legal[i].fc == cur_c) { can_move = 1; break; }
                if (can_move) {
                    sel_r = cur_r; sel_c = cur_c;
                    if (!set_silent) (void)zap_api_play_tone(820, 18);
                } else {
                    status = has_cap ? "Presa obbligatoria!" : "Pedina bloccata!";
                    if (!set_silent) (void)zap_api_play_tone(240, 35);
                }
            }
        }
    }
}

#endif /* Z1010_DAMA_H */
