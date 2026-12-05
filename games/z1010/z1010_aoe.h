#ifndef Z1010_AOE_H
#define Z1010_AOE_H

/* =========================================================================
 * AGE OF Z1010 (RTS stile Age of Empires 1 — 240x320 Native Edition)
 * Mappa 48x48 tile (768x768 px) scrollabile con mini-mappa live e timer MM:SS.
 * 4 Ere: Pietra -> Utensili -> Bronzo -> Ferro + Meraviglia!
 * Economia completa: Taglio alberi, Bacche, Caccia (Cervi), Fattorie,
 *                    Oro, Pietra, Porto + Barche da Pesca, Galee e Triremi!
 * Comandi:
 *   Frecce      : Muovi cursore mouse (scroll automatico ai bordi)
 *   OK          : Click Sinistro (Seleziona / Muovi / Raccogli / Caccia / Attacca)
 *   SoftL / 1   : Menu Azioni (Costruisci / Porto / Addestra / Avanza Era)
 *   2/4/6/8     : Sposta telecamera rapidamente sulla mappa
 *   5           : Centra sul Centro Citta'
 *   0           : Seleziona prossimo Villico
 *   *           : Seleziona tutto l'esercito (terra + navi da guerra)
 *   #           : Deseleziona / Annulla costruzione
 *   SoftR       : Menu Pausa / Guida / Esci
 * ========================================================================= */

#define AOE_MAP_W     48
#define AOE_MAP_H     48
#define AOE_TILE      16
#define AOE_VIEW_Y    24
#define AOE_VIEW_H    228
#define AOE_MAX_U     56
#define AOE_MAX_B     28
#define AOE_MAX_PROJ  18

/* Tipi di terreno */
enum {
    AOE_T_GRASS = 0,
    AOE_T_TREE  = 1,
    AOE_T_BERRY = 2,
    AOE_T_GOLD  = 3,
    AOE_T_STONE = 4,
    AOE_T_WATER = 5,
    AOE_T_SAND  = 6,
    AOE_T_FISH  = 7
};

/* Tipi di unita' */
enum {
    AOE_U_VILLAGER = 0,
    AOE_U_CLUBMAN  = 1,
    AOE_U_ARCHER   = 2,
    AOE_U_HOPLITE  = 3,
    AOE_U_CAVALRY  = 4,
    AOE_U_DEER     = 5, /* Animale selvatico cacciabile (owner = 2) */
    AOE_U_FISHBOAT = 6, /* Barca da pesca */
    AOE_U_GALLEY   = 7, /* Galea da guerra */
    AOE_U_TRIREME  = 8  /* Trireme di Bronzo */
};

/* Tipi di edifici */
enum {
    AOE_B_TC       = 0, /* Centro Citta' */
    AOE_B_HOUSE    = 1, /* Casa (+4 pop) */
    AOE_B_FARM     = 2, /* Fattoria (coltiva grano -> cibo!) */
    AOE_B_BARRACKS = 3, /* Caserma */
    AOE_B_TOWER    = 4, /* Torre di guardia */
    AOE_B_DOCK     = 5, /* Porto (costruisce navi!) */
    AOE_B_MARKET   = 6, /* Mercato (scambio risorse + req. Bronzo!) */
    AOE_B_WONDER   = 7  /* Meraviglia */
};

/* Ordini unita' */
enum {
    AOE_ORD_IDLE     = 0,
    AOE_ORD_MOVE     = 1,
    AOE_ORD_GATHER   = 2,
    AOE_ORD_RETURN   = 3,
    AOE_ORD_BUILD    = 4,
    AOE_ORD_ATTACK_U = 5,
    AOE_ORD_ATTACK_B = 6
};

typedef struct {
    uint8_t  alive;
    uint8_t  owner;      /* 0 = Giocatore (Blu), 1 = CPU (Rosso), 2 = Natura (Cervi) */
    uint8_t  type;
    uint8_t  ord;
    int16_t  x, y;       /* posizione in pixel mondo (0..767) */
    int16_t  tx, ty;     /* destinazione pixel */
    int16_t  hp, max_hp;
    uint8_t  atk;
    uint8_t  range;
    uint8_t  speed;
    uint8_t  cd;
    uint8_t  carry_type; /* 1=Legno, 2=Cibo, 3=Oro, 4=Pietra */
    uint8_t  carry_amt;
    int8_t   target_idx;
    uint8_t  sel;
    uint8_t  anim;
} aoe_unit_t;

typedef struct {
    uint8_t  alive;
    uint8_t  owner;
    uint8_t  type;
    uint8_t  tx, ty;
    uint8_t  size;       /* 2 o 3 tile */
    int16_t  hp, max_hp;
    uint8_t  built;      /* 0..100 % */
    uint8_t  cd;
} aoe_bldg_t;

typedef struct {
    uint8_t active;
    uint8_t owner;
    int16_t x, y, tx, ty;
    uint8_t dmg;
    int8_t  target_u;
    int8_t  target_b;
} aoe_proj_t;

typedef struct {
    int food, wood, gold, stone;
    int age; /* 0=Pietra, 1=Utensili, 2=Bronzo, 3=Ferro */
    int wonder_ticks;
} aoe_player_t;

/* Stato globale statico in BSS (~9 KB, zero stack) */
static struct {
    uint8_t      tile[AOE_MAP_H][AOE_MAP_W];
    uint8_t      res_left[AOE_MAP_H][AOE_MAP_W];
    uint8_t      explored[AOE_MAP_H][AOE_MAP_W];
    aoe_unit_t   u[AOE_MAX_U];
    aoe_bldg_t   b[AOE_MAX_B];
    aoe_proj_t   pr[AOE_MAX_PROJ];
    aoe_player_t p[2];
    int          cam_x, cam_y;
    int          mx, my;
    int          sel_bldg;
    int          build_mode;
    int          vs_cpu;
    int          diff;
    uint32_t     tick;
    uint32_t     start_ms;   /* ms reali per timer MM:SS */
    uint32_t     rng;
    char         msg[38];
    int          msg_tmr;
} aoe;

static int aoe_is_ship(uint8_t type) {
    return (type == AOE_U_FISHBOAT || type == AOE_U_GALLEY || type == AOE_U_TRIREME);
}

static int aoe_is_water_tile(uint8_t t) {
    return (t == AOE_T_WATER || t == AOE_T_FISH);
}

static uint32_t aoe_rand(void) {
    aoe.rng = aoe.rng * 1664525u + 1013904223u;
    return (aoe.rng >> 16) & 0x7FFFu;
}

static void aoe_set_msg(const char *s, int tmr) {
    int i = 0;
    while (s[i] && i < 37) { aoe.msg[i] = s[i]; i++; }
    aoe.msg[i] = 0;
    aoe.msg_tmr = tmr;
}

static void aoe_fmt_num(int v, char *out) {
    char tmp[8]; int n = 0;
    if (v < 0) v = 0;
    do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v && n < 6);
    int p = 0;
    while (n > 0) out[p++] = tmp[--n];
    out[p] = 0;
}

static void aoe_fmt_timer(uint32_t sec, char *out) {
    uint32_t m = sec / 60u;
    uint32_t s = sec % 60u;
    if (m > 99u) m = 99u;
    out[0] = (char)('0' + (m / 10u));
    out[1] = (char)('0' + (m % 10u));
    out[2] = ':';
    out[3] = (char)('0' + (s / 10u));
    out[4] = (char)('0' + (s % 10u));
    out[5] = 0;
}

static int aoe_abs(int v) { return v < 0 ? -v : v; }

static int aoe_pop_cur(int owner) {
    int c = 0;
    for (int i = 0; i < AOE_MAX_U; i++) if (aoe.u[i].alive && aoe.u[i].owner == owner) c++;
    return c;
}

static int aoe_pop_max(int owner) {
    int m = 0;
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive || aoe.b[i].owner != owner || aoe.b[i].built < 100) continue;
        if (aoe.b[i].type == AOE_B_TC) m += 5;
        else if (aoe.b[i].type == AOE_B_HOUSE) m += 4;
    }
    if (m > 26) m = 26;
    return m;
}

static void aoe_reveal(int cx_t, int cy_t, int rad) {
    for (int dy = -rad; dy <= rad; dy++) {
        int y = cy_t + dy;
        if ((unsigned)y >= AOE_MAP_H) continue;
        for (int dx = -rad; dx <= rad; dx++) {
            int x = cx_t + dx;
            if ((unsigned)x >= AOE_MAP_W) continue;
            if (dx * dx + dy * dy <= rad * rad) aoe.explored[y][x] = 1u;
        }
    }
}

static int aoe_spawn_unit(int owner, int type, int x, int y) {
    int slot = -1;
    for (int i = 0; i < AOE_MAX_U; i++) if (!aoe.u[i].alive) { slot = i; break; }
    if (slot < 0) return -1;
    if (x < 8) x = 8; if (x > AOE_MAP_W * AOE_TILE - 9) x = AOE_MAP_W * AOE_TILE - 9;
    if (y < 8) y = 8; if (y > AOE_MAP_H * AOE_TILE - 9) y = AOE_MAP_H * AOE_TILE - 9;
    aoe_unit_t *u = &aoe.u[slot];
    u->alive = 1u;
    u->owner = (uint8_t)owner;
    u->type  = (uint8_t)type;
    u->ord   = AOE_ORD_IDLE;
    u->x     = (int16_t)x;
    u->y     = (int16_t)y;
    u->tx    = u->x;
    u->ty    = u->y;
    u->cd    = 0u;
    u->carry_type = 0u;
    u->carry_amt  = 0u;
    u->target_idx = -1;
    u->sel   = 0u;
    u->anim  = 0u;
    if (type == AOE_U_VILLAGER) {
        u->max_hp = 35; u->atk = 5; u->range = 20; u->speed = 2;
    } else if (type == AOE_U_CLUBMAN) {
        u->max_hp = 55; u->atk = 8; u->range = 20; u->speed = 2;
    } else if (type == AOE_U_ARCHER) {
        u->max_hp = 42; u->atk = 9; u->range = 80; u->speed = 2;
    } else if (type == AOE_U_HOPLITE) {
        u->max_hp = 95; u->atk = 14; u->range = 22; u->speed = 2;
    } else if (type == AOE_U_CAVALRY) {
        u->max_hp = 120; u->atk = 16; u->range = 24; u->speed = 3;
    } else if (type == AOE_U_DEER) {
        u->max_hp = 15; u->atk = 0; u->range = 0; u->speed = 1;
    } else if (type == AOE_U_FISHBOAT) {
        u->max_hp = 50; u->atk = 0; u->range = 24; u->speed = 2;
    } else if (type == AOE_U_GALLEY) {
        u->max_hp = 110; u->atk = 12; u->range = 98; u->speed = 3;
    } else { /* TRIREME */
        u->max_hp = 165; u->atk = 18; u->range = 112; u->speed = 3;
    }
    u->hp = u->max_hp;
    if (owner == 0) aoe_reveal(x / AOE_TILE, y / AOE_TILE, aoe_is_ship((uint8_t)type) ? 6 : 5);
    return slot;
}

static int aoe_spawn_bldg(int owner, int type, int tx, int ty, int built_pct) {
    int slot = -1;
    for (int i = 0; i < AOE_MAX_B; i++) if (!aoe.b[i].alive) { slot = i; break; }
    if (slot < 0) return -1;
    aoe_bldg_t *b = &aoe.b[slot];
    b->alive = 1u;
    b->owner = (uint8_t)owner;
    b->type  = (uint8_t)type;
    b->tx    = (uint8_t)tx;
    b->ty    = (uint8_t)ty;
    b->size  = (type == AOE_B_TC || type == AOE_B_WONDER) ? 3u : 2u;
    b->built = (uint8_t)built_pct;
    b->cd    = 0u;
    if (type == AOE_B_TC)            b->max_hp = 320;
    else if (type == AOE_B_HOUSE)    b->max_hp = 90;
    else if (type == AOE_B_FARM)     b->max_hp = 75;
    else if (type == AOE_B_BARRACKS) b->max_hp = 180;
    else if (type == AOE_B_TOWER)    b->max_hp = 160;
    else if (type == AOE_B_DOCK)     b->max_hp = 150;
    else if (type == AOE_B_MARKET)   b->max_hp = 160;
    else                             b->max_hp = 450; /* Wonder */
    b->hp = (int16_t)((b->max_hp * (built_pct < 15 ? 15 : built_pct)) / 100);
    if (type != AOE_B_DOCK) {
        for (int dy = 0; dy < b->size; dy++) {
            for (int dx = 0; dx < b->size; dx++) {
                int xx = tx + dx, yy = ty + dy;
                if ((unsigned)xx < AOE_MAP_W && (unsigned)yy < AOE_MAP_H) {
                    aoe.tile[yy][xx] = AOE_T_GRASS;
                    aoe.res_left[yy][xx] = 0u;
                }
            }
        }
    }
    if (owner == 0) aoe_reveal(tx + 1, ty + 1, 7);
    return slot;
}

static int aoe_can_place_bldg(int type, int tx, int ty, int size) {
    if (tx < 1 || ty < 1 || tx + size >= AOE_MAP_W - 1 || ty + size >= AOE_MAP_H - 1) return 0;
    int near_water = 0, has_land = 0;
    for (int dy = -1; dy <= size; dy++) {
        for (int dx = -1; dx <= size; dx++) {
            int xx = tx + dx, yy = ty + dy;
            if ((unsigned)xx >= AOE_MAP_W || (unsigned)yy >= AOE_MAP_H) continue;
            if (aoe_is_water_tile(aoe.tile[yy][xx])) near_water = 1;
        }
    }
    for (int dy = 0; dy < size; dy++) {
        for (int dx = 0; dx < size; dx++) {
            uint8_t t = aoe.tile[ty + dy][tx + dx];
            if (type == AOE_B_DOCK) {
                if (t == AOE_T_GRASS || t == AOE_T_SAND) has_land = 1;
                else if (!aoe_is_water_tile(t)) return 0;
            } else {
                if (t != AOE_T_GRASS && t != AOE_T_SAND) return 0;
            }
        }
    }
    if (type == AOE_B_DOCK && (!near_water || !has_land)) return 0;
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive) continue;
        if (tx < aoe.b[i].tx + aoe.b[i].size && tx + size > aoe.b[i].tx &&
            ty < aoe.b[i].ty + aoe.b[i].size && ty + size > aoe.b[i].ty) return 0;
    }
    return 1;
}

/* Trova un tile d'acqua vicino al Porto per varare le navi */
static int aoe_find_water_near(int tx, int ty, int *out_x, int *out_y) {
    for (int r = 1; r <= 4; r++) {
        for (int dy = -r; dy <= r + 1; dy++) {
            for (int dx = -r; dx <= r + 1; dx++) {
                int xx = tx + dx, yy = ty + dy;
                if ((unsigned)xx < AOE_MAP_W && (unsigned)yy < AOE_MAP_H && aoe_is_water_tile(aoe.tile[yy][xx])) {
                    *out_x = xx * AOE_TILE + 8;
                    *out_y = yy * AOE_TILE + 8;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void aoe_init_world(int vs_cpu, int diff) {
    aoe.rng = fw_sci_get_tick() ^ 0xA0E11010u;
    aoe.vs_cpu = vs_cpu;
    aoe.diff = diff;
    aoe.tick = 0u;
    aoe.start_ms = fw_sci_get_tick();
    aoe.sel_bldg = -1;
    aoe.build_mode = -1;
    aoe.msg[0] = 0;
    aoe.msg_tmr = 0;

    for (int y = 0; y < AOE_MAP_H; y++) {
        for (int x = 0; x < AOE_MAP_W; x++) {
            aoe.tile[y][x] = AOE_T_GRASS;
            aoe.res_left[y][x] = 0u;
            aoe.explored[y][x] = 0u;
        }
    }
    for (int i = 0; i < AOE_MAX_U; i++) aoe.u[i].alive = 0u;
    for (int i = 0; i < AOE_MAX_B; i++) aoe.b[i].alive = 0u;
    for (int i = 0; i < AOE_MAX_PROJ; i++) aoe.pr[i].active = 0u;

    /* Grande fiume navigabile diagonale (largo 5 tile) con 2 guadi sabbiosi e banchi di pesci! */
    for (int y = 0; y < AOE_MAP_H; y++) {
        int rx = AOE_MAP_W - 1 - y;
        for (int dx = -2; dx <= 2; dx++) {
            int x = rx + dx;
            if ((unsigned)x >= AOE_MAP_W) continue;
            if ((y >= 14 && y <= 17) || (y >= 31 && y <= 34)) {
                aoe.tile[y][x] = AOE_T_SAND;
            } else {
                aoe.tile[y][x] = AOE_T_WATER;
            }
        }
    }
    /* Lago / baia vicina alla base del giocatore (x=15..20, y=5..11) collegata al fiume per fare subito il Porto! */
    for (int y = 6; y <= 12; y++) {
        for (int x = 15; x <= 21; x++) {
            aoe.tile[y][x] = AOE_T_WATER;
        }
    }
    /* Canale di collegamento tra baia del giocatore e fiume principale */
    for (int x = 21; x <= 38; x++) {
        aoe.tile[9][x]  = AOE_T_WATER;
        aoe.tile[10][x] = AOE_T_WATER;
    }

    /* Banchi di pesci nell'acqua (pescabili dalle Barche da Pesca!) */
    static const int fish_spots[8][2] = {
        {17,8}, {19,10}, {26,9}, {30,10}, {24,23}, {22,26}, {12,36}, {8,40}
    };
    for (int i = 0; i < 8; i++) {
        int fx = fish_spots[i][0], fy = fish_spots[i][1];
        if (aoe.tile[fy][fx] == AOE_T_WATER) {
            aoe.tile[fy][fx] = AOE_T_FISH;
            aoe.res_left[fy][fx] = 150u;
        }
    }

    /* Foreste sparse */
    for (int c = 0; c < 24; c++) {
        int cx = 2 + (int)(aoe_rand() % (AOE_MAP_W - 4));
        int cy = 2 + (int)(aoe_rand() % (AOE_MAP_H - 4));
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -2; dx <= 2; dx++) {
                int x = cx + dx, y = cy + dy;
                if ((unsigned)x >= AOE_MAP_W || (unsigned)y >= AOE_MAP_H) continue;
                if (aoe.tile[y][x] == AOE_T_GRASS && (aoe_rand() % 10u) < 6u) {
                    aoe.tile[y][x] = AOE_T_TREE;
                    aoe.res_left[y][x] = 65u;
                }
            }
        }
    }

    /* Zona libera intorno alla base giocatore */
    for (int y = 2; y <= 13; y++)
        for (int x = 2; x <= 13; x++)
            if (!aoe_is_water_tile(aoe.tile[y][x])) { aoe.tile[y][x] = AOE_T_GRASS; aoe.res_left[y][x] = 0u; }

    /* Risorse garantite vicino al giocatore */
    static const int p0_berries[5][2] = {{11,5},{12,5},{11,6},{12,6},{12,7}};
    static const int p0_trees[6][2]   = {{3,11},{4,11},{5,11},{3,12},{4,12},{5,12}};
    static const int p0_gold[4][2]    = {{11,11},{12,11},{11,12},{12,12}};
    static const int p0_stone[4][2]   = {{4,3},{5,3},{4,4},{5,4}};
    for (int i = 0; i < 5; i++) { aoe.tile[p0_berries[i][1]][p0_berries[i][0]] = AOE_T_BERRY; aoe.res_left[p0_berries[i][1]][p0_berries[i][0]] = 90u; }
    for (int i = 0; i < 6; i++) { aoe.tile[p0_trees[i][1]][p0_trees[i][0]]     = AOE_T_TREE;  aoe.res_left[p0_trees[i][1]][p0_trees[i][0]]     = 90u; }
    for (int i = 0; i < 4; i++) { aoe.tile[p0_gold[i][1]][p0_gold[i][0]]       = AOE_T_GOLD;  aoe.res_left[p0_gold[i][1]][p0_gold[i][0]]       = 120u; }
    for (int i = 0; i < 4; i++) { aoe.tile[p0_stone[i][1]][p0_stone[i][0]]     = AOE_T_STONE; aoe.res_left[p0_stone[i][1]][p0_stone[i][0]]     = 120u; }

    /* Miniere d'oro e pietra extra al centro */
    for (int k = 0; k < 6; k++) {
        int gx = 10 + (int)(aoe_rand() % 28);
        int gy = 10 + (int)(aoe_rand() % 28);
        if (aoe.tile[gy][gx] == AOE_T_GRASS) {
            aoe.tile[gy][gx] = (k & 1) ? AOE_T_GOLD : AOE_T_STONE;
            aoe.res_left[gy][gx] = 140u;
        }
    }

    /* Giocatore 0 (Blu) */
    aoe.p[0].food = 110; aoe.p[0].wood = 120; aoe.p[0].gold = 50; aoe.p[0].stone = 50;
    aoe.p[0].age = 0; aoe.p[0].wonder_ticks = 0;
    aoe_spawn_bldg(0, AOE_B_TC, 6, 6, 100);
    aoe_spawn_unit(0, AOE_U_VILLAGER, 9 * AOE_TILE + 8, 9 * AOE_TILE + 8);
    aoe_spawn_unit(0, AOE_U_VILLAGER, 10 * AOE_TILE + 4, 8 * AOE_TILE + 8);
    aoe_spawn_unit(0, AOE_U_VILLAGER, 8 * AOE_TILE + 8, 10 * AOE_TILE + 4);
    aoe.u[0].sel = 1u;

    /* Animali selvatici cacciabili (Cervi/Gazzelle, owner = 2) vicino alla base e nel mondo */
    static const int deer_pos[6][2] = { {9,3}, {13,8}, {7,13}, {18,16}, {28,22}, {16,28} };
    for (int i = 0; i < 6; i++) {
        aoe_spawn_unit(2, AOE_U_DEER, deer_pos[i][0] * AOE_TILE + 8, deer_pos[i][1] * AOE_TILE + 8);
    }

    /* Giocatore 1 (CPU Rosso, in basso a destra) */
    aoe.p[1].food = 110; aoe.p[1].wood = 120; aoe.p[1].gold = 50; aoe.p[1].stone = 50;
    aoe.p[1].age = 0; aoe.p[1].wonder_ticks = 0;
    if (vs_cpu) {
        for (int y = 34; y <= 45; y++)
            for (int x = 34; x <= 45; x++)
                if (!aoe_is_water_tile(aoe.tile[y][x])) { aoe.tile[y][x] = AOE_T_GRASS; aoe.res_left[y][x] = 0u; }
        aoe_spawn_bldg(1, AOE_B_TC, 39, 39, 100);
        aoe_spawn_unit(1, AOE_U_VILLAGER, 38 * AOE_TILE, 39 * AOE_TILE);
        aoe_spawn_unit(1, AOE_U_VILLAGER, 39 * AOE_TILE, 38 * AOE_TILE);
        aoe_spawn_unit(1, AOE_U_CLUBMAN,  37 * AOE_TILE, 37 * AOE_TILE);
    }

    aoe.cam_x = 16;
    aoe.cam_y = 16;
    aoe.mx = 120;
    aoe.my = AOE_VIEW_Y + 110;
    aoe_set_msg("ETA' PIETRA! Raccogli, caccia, naviga!", 75);
}

static int aoe_has_bldg(int owner, int type) {
    for (int i = 0; i < AOE_MAX_B; i++)
        if (aoe.b[i].alive && aoe.b[i].owner == owner && aoe.b[i].type == type && aoe.b[i].built >= 100) return 1;
    return 0;
}

/* Requisiti autentici AoE1 per avanzare di Era (edifici + risorse). Ritorna 0 se OK, o messaggio errore */
static const char *aoe_try_advance_age(int owner) {
    aoe_player_t *pl = &aoe.p[owner];
    if (pl->age == 0) {
        if (!aoe_has_bldg(owner, AOE_B_HOUSE) || (!aoe_has_bldg(owner, AOE_B_BARRACKS) && !aoe_has_bldg(owner, AOE_B_DOCK)))
            return "Serve Casa + Caserma/Porto!";
        if (pl->food < 120) return "Serve 120 Cibo!";
        pl->food -= 120; pl->age = 1;
        return 0;
    } else if (pl->age == 1) {
        if (!aoe_has_bldg(owner, AOE_B_MARKET) || !aoe_has_bldg(owner, AOE_B_BARRACKS))
            return "Serve Mercato + Caserma!";
        if (pl->food < 180 || pl->gold < 80) return "Serve 180C + 80O!";
        pl->food -= 180; pl->gold -= 80; pl->age = 2;
        return 0;
    } else if (pl->age == 2) {
        if (!aoe_has_bldg(owner, AOE_B_MARKET) || !aoe_has_bldg(owner, AOE_B_TOWER) || !aoe_has_bldg(owner, AOE_B_FARM))
            return "Serve Mercato+Torre+Fatt.!";
        if (pl->food < 250 || pl->gold < 150) return "Serve 250C + 150O!";
        pl->food -= 250; pl->gold -= 150; pl->age = 3;
        return 0;
    }
    return "Sei gia' in Era del Ferro!";
}

/* Scambio risorse al Mercato: op 0=Vendi 50L->35O, 1=Vendi 50C->35O, 2=Compra 50L<-45O, 3=Compra 50C<-45O, 4=Compra 50P<-55O */
static int aoe_market_trade(int owner, int op) {
    aoe_player_t *pl = &aoe.p[owner];
    if (op == 0 && pl->wood >= 50)  { pl->wood -= 50; pl->gold += 35; return 1; }
    if (op == 1 && pl->food >= 50)  { pl->food -= 50; pl->gold += 35; return 1; }
    if (op == 2 && pl->gold >= 45)  { pl->gold -= 45; pl->wood += 50; return 1; }
    if (op == 3 && pl->gold >= 45)  { pl->gold -= 45; pl->food += 50; return 1; }
    if (op == 4 && pl->gold >= 55)  { pl->gold -= 55; pl->stone += 50; return 1; }
    return 0;
}

static int aoe_find_tc(int owner) {
    for (int i = 0; i < AOE_MAX_B; i++)
        if (aoe.b[i].alive && aoe.b[i].owner == owner && aoe.b[i].type == AOE_B_TC) return i;
    return -1;
}

static int aoe_find_dock(int owner) {
    for (int i = 0; i < AOE_MAX_B; i++)
        if (aoe.b[i].alive && aoe.b[i].owner == owner && aoe.b[i].type == AOE_B_DOCK && aoe.b[i].built >= 100) return i;
    return -1;
}

static void aoe_spawn_proj(int owner, int x, int y, int tx, int ty, int dmg, int tu, int tb) {
    for (int i = 0; i < AOE_MAX_PROJ; i++) {
        if (!aoe.pr[i].active) {
            aoe.pr[i].active = 1u;
            aoe.pr[i].owner = (uint8_t)owner;
            aoe.pr[i].x = (int16_t)x; aoe.pr[i].y = (int16_t)y;
            aoe.pr[i].tx = (int16_t)tx; aoe.pr[i].ty = (int16_t)ty;
            aoe.pr[i].dmg = (uint8_t)dmg;
            aoe.pr[i].target_u = (int8_t)tu;
            aoe.pr[i].target_b = (int8_t)tb;
            return;
        }
    }
}

static int aoe_can_step(const aoe_unit_t *u, int tx, int ty) {
    if ((unsigned)tx >= AOE_MAP_W || (unsigned)ty >= AOE_MAP_H) return 0;
    uint8_t t = aoe.tile[ty][tx];
    if (aoe_is_ship(u->type)) return (t == AOE_T_WATER || t == AOE_T_FISH || t == AOE_T_SAND);
    return (!aoe_is_water_tile(t));
}

/* Muove un'unita' (terra o nave) verso (gx, gy), guidando le truppe di terra attraverso i guadi! */
static void aoe_move_towards(aoe_unit_t *u, int gx, int gy) {
    /* Se un'unita' di terra deve attraversare il fiume diagonale (x+y=752), passa dal guado piu' vicino! */
    if (!aoe_is_ship(u->type)) {
        int us = (u->x + u->y < 752);
        int gs = (gx + gy < 752);
        if (us != gs) {
            /* Due guadi sabbiosi: Nord (512,248) e Sud (248,520) */
            int d1 = aoe_abs(u->x - 512) + aoe_abs(u->y - 248);
            int d2 = aoe_abs(u->x - 248) + aoe_abs(u->y - 520);
            int fx = (d1 < d2) ? 512 : 248;
            int fy = (d1 < d2) ? 248 : 520;
            if (aoe_abs(u->x - fx) + aoe_abs(u->y - fy) > 28) {
                gx = fx; gy = fy;
            }
        }
    }
    int dx = gx - u->x, dy = gy - u->y;
    int adx = aoe_abs(dx), ady = aoe_abs(dy);
    if (adx <= u->speed && ady <= u->speed) { u->x = (int16_t)gx; u->y = (int16_t)gy; return; }
    int sx = (dx > 0) ? u->speed : (dx < 0 ? -u->speed : 0);
    int sy = (dy > 0) ? u->speed : (dy < 0 ? -u->speed : 0);
    int nx = u->x + sx, ny = u->y + sy;

    if (aoe_can_step(u, nx / AOE_TILE, ny / AOE_TILE)) {
        u->x = (int16_t)nx; u->y = (int16_t)ny;
    } else if (aoe_can_step(u, nx / AOE_TILE, u->y / AOE_TILE)) {
        u->x = (int16_t)nx;
    } else if (aoe_can_step(u, u->x / AOE_TILE, ny / AOE_TILE)) {
        u->y = (int16_t)ny;
    } else if (!aoe_is_ship(u->type)) {
        /* Aggira eventuale lago/baia */
        if (aoe_can_step(u, (u->x - sx) / AOE_TILE, (u->y + u->speed) / AOE_TILE)) { u->x -= (int16_t)sx; u->y += u->speed; }
        else if (aoe_can_step(u, (u->x + u->speed) / AOE_TILE, (u->y - sy) / AOE_TILE)) { u->x += u->speed; u->y -= (int16_t)sy; }
    }
    u->anim++;
    if (u->owner == 0 && (u->anim & 3u) == 0u) aoe_reveal(u->x / AOE_TILE, u->y / AOE_TILE, aoe_is_ship(u->type) ? 6 : 5);
}

/* IA Nemica (CPU Rosso) */
static void aoe_cpu_think(void) {
    if (!aoe.vs_cpu) return;
    int tc = aoe_find_tc(1);
    if (tc < 0) return;

    int rate = (aoe.diff == 0) ? 45 : (aoe.diff == 1 ? 28 : 16);
    if ((aoe.tick % (uint32_t)rate) == 0u) {
        aoe.p[1].food += 6; aoe.p[1].wood += 5; aoe.p[1].gold += 3; aoe.p[1].stone += 2;
    }
    if ((aoe.tick % 25u) != 0u) return;

    int n_house = 0, n_bar = 0, n_mil = 0, bar_idx = -1;
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive || aoe.b[i].owner != 1) continue;
        if (aoe.b[i].type == AOE_B_HOUSE) n_house++;
        if (aoe.b[i].type == AOE_B_BARRACKS) { n_bar++; bar_idx = i; }
    }
    for (int i = 0; i < AOE_MAX_U; i++) {
        if (aoe.u[i].alive && aoe.u[i].owner == 1 && aoe.u[i].type != AOE_U_VILLAGER) n_mil++;
    }

    if (aoe_pop_cur(1) >= aoe_pop_max(1) - 1 && n_house < 3 && aoe.p[1].wood >= 30) {
        int bx = 35 + n_house * 3, by = 43;
        if (aoe_can_place_bldg(AOE_B_HOUSE, bx, by, 2)) {
            aoe.p[1].wood -= 30;
            aoe_spawn_bldg(1, AOE_B_HOUSE, bx, by, 100);
        }
    }
    if (n_bar == 0 && aoe.p[1].wood >= 80) {
        if (aoe_can_place_bldg(AOE_B_BARRACKS, 35, 38, 2)) {
            aoe.p[1].wood -= 80;
            bar_idx = aoe_spawn_bldg(1, AOE_B_BARRACKS, 35, 38, 100);
        }
    }
    if (aoe.p[1].age == 0 && aoe.p[1].food >= 130) {
        aoe.p[1].food -= 120; aoe.p[1].age = 1;
        aoe_set_msg("CPU -> ETA' UTENSILI!", 55);
    } else if (aoe.p[1].age == 1 && aoe.p[1].food >= 190 && aoe.p[1].gold >= 80) {
        aoe.p[1].food -= 180; aoe.p[1].gold -= 80; aoe.p[1].age = 2;
        aoe_set_msg("CPU -> ETA' DEL BRONZO!", 55);
    }

    if (bar_idx >= 0 && aoe_pop_cur(1) < aoe_pop_max(1) && n_mil < (4 + aoe.diff * 3)) {
        int sx = aoe.b[bar_idx].tx * AOE_TILE - 8, sy = aoe.b[bar_idx].ty * AOE_TILE;
        if (aoe.p[1].age >= 2 && aoe.p[1].food >= 45 && aoe.p[1].gold >= 35) {
            aoe.p[1].food -= 45; aoe.p[1].gold -= 35; aoe_spawn_unit(1, AOE_U_HOPLITE, sx, sy);
        } else if (aoe.p[1].age >= 1 && aoe.p[1].food >= 30 && aoe.p[1].wood >= 25) {
            aoe.p[1].food -= 30; aoe.p[1].wood -= 25; aoe_spawn_unit(1, AOE_U_ARCHER, sx, sy);
        } else if (aoe.p[1].food >= 35) {
            aoe.p[1].food -= 35; aoe_spawn_unit(1, AOE_U_CLUBMAN, sx, sy);
        }
    }

    int wave_sz = (aoe.diff == 0) ? 4 : (aoe.diff == 1 ? 3 : 2);
    if (n_mil >= wave_sz) {
        int ptc = aoe_find_tc(0);
        if (ptc >= 0) {
            for (int i = 0; i < AOE_MAX_U; i++) {
                if (aoe.u[i].alive && aoe.u[i].owner == 1 && aoe.u[i].type != AOE_U_VILLAGER && aoe.u[i].ord == AOE_ORD_IDLE) {
                    aoe.u[i].ord = AOE_ORD_ATTACK_B;
                    aoe.u[i].target_idx = (int8_t)ptc;
                }
            }
        }
    }
}

/* Simulazione 1 tick di gioco */
static void aoe_sim_tick(void) {
    aoe.tick++;
    if (aoe.msg_tmr > 0) aoe.msg_tmr--;

    /* Fattorie, Torri e Meraviglia */
    for (int i = 0; i < AOE_MAX_B; i++) {
        aoe_bldg_t *b = &aoe.b[i];
        if (!b->alive || b->built < 100) continue;
        if (b->type == AOE_B_FARM) {
            /* Coltivazione terreno: se c'e' un Villico vicino produce 3x piu' cibo! */
            int fx = b->tx * AOE_TILE + 16, fy = b->ty * AOE_TILE + 16;
            int has_farmer = 0;
            for (int u = 0; u < AOE_MAX_U; u++) {
                if (aoe.u[u].alive && aoe.u[u].owner == b->owner && aoe.u[u].type == AOE_U_VILLAGER &&
                    aoe_abs(aoe.u[u].x - fx) + aoe_abs(aoe.u[u].y - fy) < 36) { has_farmer = 1; break; }
            }
            if (++b->cd >= (uint8_t)(has_farmer ? 18u : 45u)) { b->cd = 0u; aoe.p[b->owner].food += 8; }
        } else if (b->type == AOE_B_TOWER) {
            if (b->cd > 0u) { b->cd--; continue; }
            int bx = b->tx * AOE_TILE + AOE_TILE, by = b->ty * AOE_TILE + AOE_TILE;
            for (int j = 0; j < AOE_MAX_U; j++) {
                if (!aoe.u[j].alive || aoe.u[j].owner == b->owner || aoe.u[j].owner == 2u) continue;
                int d = aoe_abs(aoe.u[j].x - bx) + aoe_abs(aoe.u[j].y - by);
                if (d < 105) {
                    aoe_spawn_proj(b->owner, bx, by - 10, aoe.u[j].x, aoe.u[j].y, 9, j, -1);
                    b->cd = 22u;
                    break;
                }
            }
        } else if (b->type == AOE_B_WONDER) {
            aoe.p[b->owner].wonder_ticks++;
        }
    }

    /* Proiettili (frecce di arcieri, torri e navi!) */
    for (int i = 0; i < AOE_MAX_PROJ; i++) {
        aoe_proj_t *pr = &aoe.pr[i];
        if (!pr->active) continue;
        if (pr->target_u >= 0 && aoe.u[pr->target_u].alive) {
            pr->tx = aoe.u[pr->target_u].x; pr->ty = aoe.u[pr->target_u].y;
        }
        int dx = pr->tx - pr->x, dy = pr->ty - pr->y;
        int dist = aoe_abs(dx) + aoe_abs(dy);
        if (dist <= 9) {
            if (pr->target_u >= 0 && aoe.u[pr->target_u].alive) {
                aoe.u[pr->target_u].hp -= pr->dmg;
                if (aoe.u[pr->target_u].hp <= 0) {
                    if (aoe.u[pr->target_u].type == AOE_U_DEER && pr->owner < 2u) {
                        aoe.p[pr->owner].food += 45;
                        if (pr->owner == 0u) aoe_set_msg("Caccia riuscita! +45 Cibo", 45);
                    }
                    aoe.u[pr->target_u].alive = 0u;
                }
            } else if (pr->target_b >= 0 && aoe.b[pr->target_b].alive) {
                aoe.b[pr->target_b].hp -= pr->dmg;
                if (aoe.b[pr->target_b].hp <= 0) {
                    if (aoe.b[pr->target_b].type == AOE_B_WONDER) aoe.p[aoe.b[pr->target_b].owner].wonder_ticks = 0;
                    aoe.b[pr->target_b].alive = 0u;
                }
            }
            pr->active = 0u;
        } else {
            pr->x += (int16_t)((dx * 7) / dist);
            pr->y += (int16_t)((dy * 7) / dist);
        }
    }

    /* Unita' (terra, navi e animali selvatici) */
    for (int i = 0; i < AOE_MAX_U; i++) {
        aoe_unit_t *u = &aoe.u[i];
        if (!u->alive) continue;
        if (u->cd > 0u) u->cd--;

        /* Cervi / Gazzelle: vagano pacificamente sulla mappa */
        if (u->type == AOE_U_DEER) {
            if (u->cd == 0u) {
                int rx = u->x + (int)(aoe_rand() % 65u) - 32;
                int ry = u->y + (int)(aoe_rand() % 65u) - 32;
                if (rx > 24 && rx < 740 && ry > 24 && ry < 740 && !aoe_is_water_tile(aoe.tile[ry / AOE_TILE][rx / AOE_TILE])) {
                    u->tx = (int16_t)rx; u->ty = (int16_t)ry; u->ord = AOE_ORD_MOVE;
                }
                u->cd = 45u;
            }
            if (u->ord == AOE_ORD_MOVE) {
                aoe_move_towards(u, u->tx, u->ty);
                if (aoe_abs(u->x - u->tx) <= 4 && aoe_abs(u->y - u->ty) <= 4) u->ord = AOE_ORD_IDLE;
            }
            continue;
        }

        /* Auto-difesa: soldati e navi da guerra attaccano nemici vicini */
        if (u->ord == AOE_ORD_IDLE && u->type != AOE_U_VILLAGER && u->type != AOE_U_FISHBOAT) {
            int aggro = aoe_is_ship(u->type) ? 115 : 88;
            for (int j = 0; j < AOE_MAX_U; j++) {
                if (!aoe.u[j].alive || aoe.u[j].owner == u->owner || aoe.u[j].owner == 2u) continue;
                int d = aoe_abs(aoe.u[j].x - u->x) + aoe_abs(aoe.u[j].y - u->y);
                if (d < aggro) { u->ord = AOE_ORD_ATTACK_U; u->target_idx = (int8_t)j; break; }
            }
        }

        if (u->ord == AOE_ORD_MOVE) {
            aoe_move_towards(u, u->tx, u->ty);
            if (aoe_abs(u->x - u->tx) <= 4 && aoe_abs(u->y - u->ty) <= 4) u->ord = AOE_ORD_IDLE;
        } else if (u->ord == AOE_ORD_GATHER) {
            int rtx = u->tx / AOE_TILE, rty = u->ty / AOE_TILE;
            if ((unsigned)rtx >= AOE_MAP_W || (unsigned)rty >= AOE_MAP_H || aoe.res_left[rty][rtx] == 0u) {
                u->ord = AOE_ORD_IDLE;
                continue;
            }
            int d = aoe_abs(u->x - u->tx) + aoe_abs(u->y - u->ty);
            if (d > 22) {
                aoe_move_towards(u, u->tx, u->ty);
            } else if (u->cd == 0u) {
                uint8_t t = aoe.tile[rty][rtx];
                u->carry_type = (t == AOE_T_TREE) ? 1u
                              : (t == AOE_T_BERRY || t == AOE_T_FISH) ? 2u
                              : (t == AOE_T_GOLD) ? 3u : 4u;
                u->carry_amt += 5u;
                if (aoe.res_left[rty][rtx] > 5u) aoe.res_left[rty][rtx] -= 5u;
                else {
                    aoe.res_left[rty][rtx] = 0u;
                    aoe.tile[rty][rtx] = (t == AOE_T_FISH) ? AOE_T_WATER : AOE_T_GRASS;
                }
                u->cd = 11u;
                if (u->carry_amt >= 15u || aoe.res_left[rty][rtx] == 0u) u->ord = AOE_ORD_RETURN;
            }
        } else if (u->ord == AOE_ORD_RETURN) {
            int drop = (u->type == AOE_U_FISHBOAT) ? aoe_find_dock(u->owner) : aoe_find_tc(u->owner);
            if (drop < 0) { u->ord = AOE_ORD_IDLE; continue; }
            int dx = aoe.b[drop].tx * AOE_TILE + (aoe.b[drop].size * AOE_TILE) / 2;
            int dy = aoe.b[drop].ty * AOE_TILE + (aoe.b[drop].size * AOE_TILE) / 2;
            int d = aoe_abs(u->x - dx) + aoe_abs(u->y - dy);
            if (d > 34) {
                aoe_move_towards(u, dx, dy);
            } else {
                if (u->carry_type == 1u) aoe.p[u->owner].wood  += u->carry_amt;
                else if (u->carry_type == 2u) aoe.p[u->owner].food  += u->carry_amt;
                else if (u->carry_type == 3u) aoe.p[u->owner].gold  += u->carry_amt;
                else if (u->carry_type == 4u) aoe.p[u->owner].stone += u->carry_amt;
                u->carry_amt = 0u;
                int rtx = u->tx / AOE_TILE, rty = u->ty / AOE_TILE;
                if ((unsigned)rtx < AOE_MAP_W && (unsigned)rty < AOE_MAP_H && aoe.res_left[rty][rtx] > 0u)
                    u->ord = AOE_ORD_GATHER;
                else
                    u->ord = AOE_ORD_IDLE;
            }
        } else if (u->ord == AOE_ORD_BUILD) {
            int bi = u->target_idx;
            if (bi < 0 || bi >= AOE_MAX_B || !aoe.b[bi].alive || aoe.b[bi].built >= 100u) {
                u->ord = AOE_ORD_IDLE;
                continue;
            }
            int bx = aoe.b[bi].tx * AOE_TILE + (aoe.b[bi].size * AOE_TILE) / 2;
            int by = aoe.b[bi].ty * AOE_TILE + (aoe.b[bi].size * AOE_TILE) / 2;
            int d = aoe_abs(u->x - bx) + aoe_abs(u->y - by);
            if (d > 34) {
                aoe_move_towards(u, bx, by);
            } else if (u->cd == 0u) {
                aoe.b[bi].built = (uint8_t)(aoe.b[bi].built + 10u);
                if (aoe.b[bi].built >= 100u) {
                    aoe.b[bi].built = 100u;
                    aoe.b[bi].hp = aoe.b[bi].max_hp;
                    u->ord = AOE_ORD_IDLE;
                    if (aoe.b[bi].type == AOE_B_WONDER) {
                        aoe_set_msg("MERAVIGLIA PRONTA! DIFENDILA!", 80);
                        if (!set_silent) (void)zap_api_play_tone(1200, 120);
                    } else if (aoe.b[bi].type == AOE_B_DOCK) {
                        aoe_set_msg("Porto pronto! Crea navi!", 55);
                        if (!set_silent) (void)zap_api_play_tone(920, 45);
                    } else {
                        aoe_set_msg("Edificio completato!", 45);
                        if (!set_silent) (void)zap_api_play_tone(880, 40);
                    }
                } else {
                    aoe.b[bi].hp = (int16_t)((aoe.b[bi].max_hp * aoe.b[bi].built) / 100);
                }
                u->cd = 8u;
            }
        } else if (u->ord == AOE_ORD_ATTACK_U) {
            int ti = u->target_idx;
            if (ti < 0 || ti >= AOE_MAX_U || !aoe.u[ti].alive) { u->ord = AOE_ORD_IDLE; continue; }
            int d = aoe_abs(u->x - aoe.u[ti].x) + aoe_abs(u->y - aoe.u[ti].y);
            if (d > u->range) {
                aoe_move_towards(u, aoe.u[ti].x, aoe.u[ti].y);
            } else if (u->cd == 0u) {
                if (u->type == AOE_U_ARCHER || u->type == AOE_U_GALLEY || u->type == AOE_U_TRIREME) {
                    aoe_spawn_proj(u->owner, u->x, u->y - 4, aoe.u[ti].x, aoe.u[ti].y, u->atk, ti, -1);
                } else {
                    aoe.u[ti].hp -= u->atk;
                    if (aoe.u[ti].hp <= 0) {
                        if (aoe.u[ti].type == AOE_U_DEER && u->owner < 2u) {
                            aoe.p[u->owner].food += 45;
                            if (u->owner == 0u) aoe_set_msg("Cervo cacciato! +45 Cibo", 50);
                        }
                        aoe.u[ti].alive = 0u;
                    }
                }
                u->cd = 15u;
                if (aoe.u[ti].alive && aoe.u[ti].owner != 2u && aoe.u[ti].ord == AOE_ORD_IDLE && aoe.u[ti].atk > 0u) {
                    aoe.u[ti].ord = AOE_ORD_ATTACK_U;
                    aoe.u[ti].target_idx = (int8_t)i;
                }
            }
        } else if (u->ord == AOE_ORD_ATTACK_B) {
            int bi = u->target_idx;
            if (bi < 0 || bi >= AOE_MAX_B || !aoe.b[bi].alive) { u->ord = AOE_ORD_IDLE; continue; }
            int bx = aoe.b[bi].tx * AOE_TILE + (aoe.b[bi].size * AOE_TILE) / 2;
            int by = aoe.b[bi].ty * AOE_TILE + (aoe.b[bi].size * AOE_TILE) / 2;
            int d = aoe_abs(u->x - bx) + aoe_abs(u->y - by);
            if (d > u->range + 18) {
                aoe_move_towards(u, bx, by);
            } else if (u->cd == 0u) {
                if (u->type == AOE_U_ARCHER || u->type == AOE_U_GALLEY || u->type == AOE_U_TRIREME) {
                    aoe_spawn_proj(u->owner, u->x, u->y - 4, bx, by, u->atk, -1, bi);
                } else {
                    aoe.b[bi].hp -= u->atk;
                    if (aoe.b[bi].hp <= 0) {
                        if (aoe.b[bi].type == AOE_B_WONDER) aoe.p[aoe.b[bi].owner].wonder_ticks = 0;
                        aoe.b[bi].alive = 0u;
                    }
                }
                u->cd = 17u;
            }
        }
    }

    aoe_cpu_think();
}

/* Cursore freccia */
static void aoe_draw_cursor(int mx, int my, int build_mode) {
    if (build_mode >= 0) {
        int sz = (build_mode == AOE_B_TC || build_mode == AOE_B_WONDER) ? 3 : 2;
        int wtx = (aoe.cam_x + mx) / AOE_TILE;
        int wty = (aoe.cam_y + (my - AOE_VIEW_Y)) / AOE_TILE;
        int sx = wtx * AOE_TILE - aoe.cam_x;
        int sy = AOE_VIEW_Y + wty * AOE_TILE - aoe.cam_y;
        int ok = aoe_can_place_bldg(build_mode, wtx, wty, sz);
        uint16_t c = ok ? U32_RGB(0x30, 0xFF, 0x50) : U32_RGB(0xFF, 0x30, 0x30);
        int pw = sz * AOE_TILE;
        if (sy >= AOE_VIEW_Y && sy + pw <= AOE_VIEW_Y + AOE_VIEW_H) {
            u32_rect(sx, sy, pw, 2, c);
            u32_rect(sx, sy + pw - 2, pw, 2, c);
            u32_rect(sx, sy, 2, pw, c);
            u32_rect(sx + pw - 2, sy, 2, pw, c);
        }
    }
    static const uint8_t cur_w[12] = {1,2,3,4,5,6,7,8,5,3,3,2};
    for (int r = 0; r < 12; r++) {
        int py = my + r;
        if ((unsigned)py >= U32_SCREEN_H) continue;
        int w = cur_w[r];
        for (int c = 0; c < w; c++) {
            int px = mx + c;
            if ((unsigned)px >= U32_SCREEN_W) continue;
            uint16_t col = (c == 0 || c == w - 1 || r == 11) ? U32_RGB(0x00, 0x00, 0x00) : U32_RGB(0xFF, 0xFF, 0xFF);
            u32_fb[py * U32_SCREEN_W + px] = col;
        }
    }
}

/* Render completo 240x320 */
static void aoe_render(void) {
    static const char *const age_lbl[4] = { "I.PIETRA", "II.UTEN.", "III.BRONZ", "IV.FERRO" };

    /* 1. Barra risorse superiore (y=0..23) */
    u32_rect(0, 0, U32_SCREEN_W, 24, U32_RGB(0x3A, 0x26, 0x16));
    u32_rect(0, 23, U32_SCREEN_W, 1, U32_RGB(0xC8, 0x9E, 0x52));
    char b1[8], b2[8], b3[8], b4[8];
    aoe_fmt_num(aoe.p[0].food, b1);
    aoe_fmt_num(aoe.p[0].wood, b2);
    aoe_fmt_num(aoe.p[0].gold, b3);
    aoe_fmt_num(aoe.p[0].stone, b4);
    se_draw_text(3,   2, "C", U32_RGB(0xFF, 0x70, 0x50), 1);
    se_draw_text(11,  2, b1,  U32_RGB(0xFF, 0xFF, 0xFF), 1);
    se_draw_text(44,  2, "L", U32_RGB(0xC8, 0x90, 0x50), 1);
    se_draw_text(52,  2, b2,  U32_RGB(0xFF, 0xFF, 0xFF), 1);
    se_draw_text(86,  2, "O", U32_RGB(0xFF, 0xD8, 0x30), 1);
    se_draw_text(94,  2, b3,  U32_RGB(0xFF, 0xFF, 0xFF), 1);
    se_draw_text(126, 2, "P", U32_RGB(0xC0, 0xC8, 0xD0), 1);
    se_draw_text(134, 2, b4,  U32_RGB(0xFF, 0xFF, 0xFF), 1);
    u32_rect(168, 2, 70, 19, U32_RGB(0x60, 0x40, 0x18));
    se_draw_text(171, 4, age_lbl[aoe.p[0].age & 3], U32_RGB(0xFF, 0xE8, 0x90), 1);

    /* 2. Viewport mappa (y=24..251) */
    int t0x = aoe.cam_x / AOE_TILE;
    int t0y = aoe.cam_y / AOE_TILE;
    int ox  = -(aoe.cam_x % AOE_TILE);
    int oy  = -(aoe.cam_y % AOE_TILE);

    for (int ry = 0; ry <= (AOE_VIEW_H / AOE_TILE) + 1; ry++) {
        int ty = t0y + ry;
        if ((unsigned)ty >= AOE_MAP_H) continue;
        int sy = AOE_VIEW_Y + oy + ry * AOE_TILE;
        for (int rx = 0; rx <= (U32_SCREEN_W / AOE_TILE) + 1; rx++) {
            int tx = t0x + rx;
            if ((unsigned)tx >= AOE_MAP_W) continue;
            int sx = ox + rx * AOE_TILE;
            if (sy + AOE_TILE <= AOE_VIEW_Y || sy >= AOE_VIEW_Y + AOE_VIEW_H) continue;

            int dy0 = sy < AOE_VIEW_Y ? (AOE_VIEW_Y - sy) : 0;
            int dh  = AOE_TILE - dy0;
            if (sy + AOE_TILE > AOE_VIEW_Y + AOE_VIEW_H) dh -= (sy + AOE_TILE) - (AOE_VIEW_Y + AOE_VIEW_H);
            if (dh <= 0) continue;

            if (!aoe.explored[ty][tx]) {
                u32_rect(sx, sy + dy0, AOE_TILE, dh, U32_RGB(0x10, 0x12, 0x14));
                continue;
            }
            uint8_t t = aoe.tile[ty][tx];
            uint16_t base = ((tx + ty) & 1) ? U32_RGB(0x52, 0x7A, 0x34) : U32_RGB(0x4A, 0x72, 0x2E);
            if (aoe_is_water_tile(t))
                base = ((tx + ty + (int)(aoe.tick >> 3)) & 1) ? U32_RGB(0x1C, 0x58, 0x98) : U32_RGB(0x22, 0x62, 0xA6);
            else if (t == AOE_T_SAND) base = U32_RGB(0xC8, 0xB2, 0x76);
            u32_rect(sx, sy + dy0, AOE_TILE, dh, base);

            if (dy0 == 0 && dh >= 14) {
                if (t == AOE_T_TREE) {
                    u32_rect(sx + 6, sy + 9, 4, 6, U32_RGB(0x5A, 0x38, 0x18));
                    u32_rect(sx + 2, sy + 2, 12, 8, U32_RGB(0x18, 0x52, 0x18));
                    u32_rect(sx + 4, sy + 1, 8, 5, U32_RGB(0x28, 0x76, 0x24));
                } else if (t == AOE_T_BERRY) {
                    u32_rect(sx + 3, sy + 4, 10, 8, U32_RGB(0x24, 0x68, 0x22));
                    u32_rect(sx + 5, sy + 5, 2, 2, U32_RGB(0xFF, 0x28, 0x38));
                    u32_rect(sx + 9, sy + 7, 2, 2, U32_RGB(0xFF, 0x28, 0x38));
                    u32_rect(sx + 6, sy + 9, 2, 2, U32_RGB(0xFF, 0x40, 0x50));
                } else if (t == AOE_T_GOLD) {
                    u32_rect(sx + 2, sy + 5, 12, 8, U32_RGB(0x98, 0x74, 0x14));
                    u32_rect(sx + 4, sy + 3, 8, 6, U32_RGB(0xFF, 0xD4, 0x28));
                    u32_rect(sx + 6, sy + 4, 3, 2, U32_RGB(0xFF, 0xFF, 0xB0));
                } else if (t == AOE_T_STONE) {
                    u32_rect(sx + 2, sy + 5, 12, 8, U32_RGB(0x6E, 0x74, 0x7C));
                    u32_rect(sx + 4, sy + 3, 8, 6, U32_RGB(0xA4, 0xAC, 0xB4));
                } else if (t == AOE_T_FISH) {
                    /* Banco di pesci animati sull'acqua */
                    int bob = ((aoe.tick >> 2) + (uint32_t)tx) & 1u;
                    u32_rect(sx + 3, sy + 5 + bob, 6, 3, U32_RGB(0x88, 0xE8, 0xFF));
                    u32_rect(sx + 8, sy + 9 - bob, 5, 3, U32_RGB(0xFF, 0xE0, 0x80));
                }
            }
        }
    }

    /* 3. Edifici */
    for (int i = 0; i < AOE_MAX_B; i++) {
        aoe_bldg_t *b = &aoe.b[i];
        if (!b->alive || !aoe.explored[b->ty][b->tx]) continue;
        int sx = b->tx * AOE_TILE - aoe.cam_x;
        int sy = AOE_VIEW_Y + b->ty * AOE_TILE - aoe.cam_y;
        int pw = b->size * AOE_TILE;
        if (sx + pw < 0 || sx >= U32_SCREEN_W || sy + pw < AOE_VIEW_Y || sy >= AOE_VIEW_Y + AOE_VIEW_H) continue;

        uint16_t team = (b->owner == 0) ? U32_RGB(0x20, 0x60, 0xE8) : U32_RGB(0xD8, 0x28, 0x28);
        uint16_t wall = (b->built < 100) ? U32_RGB(0x88, 0x68, 0x42)
                      : (aoe.p[b->owner].age >= 2 ? U32_RGB(0xD4, 0xC6, 0xA4) : U32_RGB(0xB8, 0x90, 0x5C));
        if (b->type == AOE_B_WONDER) wall = U32_RGB(0xE8, 0xC0, 0x38);
        else if (b->type == AOE_B_DOCK) wall = U32_RGB(0x7C, 0x52, 0x26);
        else if (b->type == AOE_B_MARKET) wall = U32_RGB(0xC8, 0x74, 0x38);

        int y0 = sy < AOE_VIEW_Y ? AOE_VIEW_Y : sy;
        int y1 = (sy + pw) > (AOE_VIEW_Y + AOE_VIEW_H) ? (AOE_VIEW_Y + AOE_VIEW_H) : (sy + pw);
        if (y1 <= y0) continue;

        u32_rect(sx + 2, y0 + 2, pw - 4, y1 - y0 - 4, wall);
        if (sy + 4 >= AOE_VIEW_Y && sy + 14 < AOE_VIEW_Y + AOE_VIEW_H) {
            u32_rect(sx + 3, sy + 3, pw - 6, 8, team);
            if (b->type == AOE_B_TC)            se_draw_text(sx + 10, sy + 16, "TC",   U32_RGB(0x28, 0x18, 0x08), 1);
            else if (b->type == AOE_B_BARRACKS) se_draw_text(sx + 6,  sy + 13, "CAS",  U32_RGB(0x28, 0x18, 0x08), 1);
            else if (b->type == AOE_B_DOCK)     se_draw_text(sx + 4,  sy + 13, "PORT", U32_RGB(0xFF, 0xEC, 0xA0), 1);
            else if (b->type == AOE_B_MARKET)   se_draw_text(sx + 4,  sy + 13, "MKT",  U32_RGB(0xFF, 0xF0, 0x90), 1);
            else if (b->type == AOE_B_TOWER)    u32_rect(sx + 10, sy + 1, 12, 16, U32_RGB(0x88, 0x8E, 0x98));
            else if (b->type == AOE_B_FARM) {
                /* Campo coltivato con solchi di grano dorato */
                u32_rect(sx + 3, sy + 3, pw - 6, pw - 6, U32_RGB(0x70, 0x4E, 0x1E));
                for (int r = 5; r < pw - 6; r += 5)
                    u32_rect(sx + 5, sy + r, pw - 10, 2, U32_RGB(0xE8, 0xC8, 0x38));
            }
            else if (b->type == AOE_B_WONDER)   se_draw_text(sx + 8,  sy + 16, "MER!", U32_RGB(0x60, 0x20, 0x00), 1);
        }
        if (i == aoe.sel_bldg && sy >= AOE_VIEW_Y && sy + pw <= AOE_VIEW_Y + AOE_VIEW_H) {
            uint16_t selc = U32_RGB(0x40, 0xFF, 0x60);
            u32_rect(sx, sy, pw, 2, selc); u32_rect(sx, sy + pw - 2, pw, 2, selc);
            u32_rect(sx, sy, 2, pw, selc); u32_rect(sx + pw - 2, sy, 2, pw, selc);
        }
        if (sy - 3 >= AOE_VIEW_Y && (b->hp < b->max_hp || b->built < 100)) {
            int bw = pw - 4;
            int fw = (bw * b->hp) / (b->max_hp > 0 ? b->max_hp : 1);
            u32_rect(sx + 2, sy - 3, bw, 3, U32_RGB(0x30, 0x00, 0x00));
            u32_rect(sx + 2, sy - 3, fw, 3, (b->built < 100) ? U32_RGB(0xFF, 0xD0, 0x20) : U32_RGB(0x30, 0xE8, 0x40));
        }
    }

    /* 4. Unita' (terra, cervi e navi!) */
    for (int i = 0; i < AOE_MAX_U; i++) {
        aoe_unit_t *u = &aoe.u[i];
        if (!u->alive) continue;
        int utx = u->x / AOE_TILE, uty = u->y / AOE_TILE;
        if ((unsigned)utx < AOE_MAP_W && (unsigned)uty < AOE_MAP_H && !aoe.explored[uty][utx]) continue;
        int sx = u->x - aoe.cam_x;
        int sy = AOE_VIEW_Y + (u->y - aoe.cam_y);
        if (sx < 6 || sx >= U32_SCREEN_W - 6 || sy < AOE_VIEW_Y + 8 || sy >= AOE_VIEW_Y + AOE_VIEW_H - 6) continue;

        if (u->sel) u32_rect(sx - 7, sy + 3, 14, 3, U32_RGB(0x40, 0xFF, 0x60));
        uint16_t tc = (u->owner == 0) ? U32_RGB(0x28, 0x78, 0xFF) : U32_RGB(0xF0, 0x30, 0x30);
        uint16_t skin = U32_RGB(0xF4, 0xC4, 0x94);

        if (u->type == AOE_U_DEER) {
            /* Cervo / Gazzella cacciabile */
            u32_rect(sx - 5, sy - 3, 9, 5, U32_RGB(0xC8, 0x88, 0x44));
            u32_rect(sx + 3, sy - 6, 3, 4, U32_RGB(0xB8, 0x78, 0x38));
            u32_rect(sx + 3, sy - 8, 2, 2, U32_RGB(0xF0, 0xE0, 0xB8)); /* corna */
            u32_rect(sx - 4, sy + 2, 2, 3, U32_RGB(0x88, 0x52, 0x20));
            u32_rect(sx + 1, sy + 2, 2, 3, U32_RGB(0x88, 0x52, 0x20));
        } else if (aoe_is_ship(u->type)) {
            /* Scafo in legno + vela bianca con banda colore squadra */
            int sw = (u->type == AOE_U_TRIREME) ? 16 : 14;
            u32_rect(sx - sw / 2, sy - 1, sw, 5, U32_RGB(0x78, 0x46, 0x18));
            u32_rect(sx - sw / 2 + 2, sy + 3, sw - 4, 2, U32_RGB(0x50, 0x2C, 0x10));
            /* Albero e vela */
            u32_rect(sx - 1, sy - 10, 2, 10, U32_RGB(0x48, 0x28, 0x10));
            u32_rect(sx - 5, sy - 9, 10, 6, (u->type == AOE_U_FISHBOAT) ? U32_RGB(0xF0, 0xF0, 0xE0) : U32_RGB(0xFF, 0xFF, 0xFF));
            u32_rect(sx - 5, sy - 7, 10, 2, tc);
            if (u->type == AOE_U_TRIREME) u32_rect(sx + 6, sy, 3, 2, U32_RGB(0xFF, 0xD0, 0x30)); /* rostro dorato */
        } else if (u->type == AOE_U_CAVALRY) {
            u32_rect(sx - 6, sy - 2, 12, 6, U32_RGB(0x78, 0x48, 0x20));
            u32_rect(sx - 3, sy - 7, 6, 6, tc);
            u32_rect(sx - 2, sy - 10, 4, 3, skin);
        } else {
            u32_rect(sx - 3, sy - 4, 6, 7, tc);
            u32_rect(sx - 2, sy - 8, 4, 4, (u->type == AOE_U_HOPLITE) ? U32_RGB(0xE0, 0xB8, 0x30) : skin);
            if (u->type == AOE_U_ARCHER) u32_rect(sx + 3, sy - 5, 2, 6, U32_RGB(0xC8, 0x90, 0x40));
            else if (u->type == AOE_U_HOPLITE) u32_rect(sx - 5, sy - 4, 2, 6, U32_RGB(0xE0, 0xB8, 0x30));
            else if (u->type == AOE_U_CLUBMAN) u32_rect(sx + 3, sy - 6, 2, 5, U32_RGB(0x88, 0x58, 0x28));
        }
        if (u->hp < u->max_hp) {
            int fw = (10 * u->hp) / (u->max_hp > 0 ? u->max_hp : 1);
            u32_rect(sx - 5, sy - 12, 10, 2, U32_RGB(0x40, 0x00, 0x00));
            u32_rect(sx - 5, sy - 12, fw, 2, U32_RGB(0x30, 0xFF, 0x40));
        }
    }

    /* 5. Proiettili */
    for (int i = 0; i < AOE_MAX_PROJ; i++) {
        if (!aoe.pr[i].active) continue;
        int sx = aoe.pr[i].x - aoe.cam_x;
        int sy = AOE_VIEW_Y + (aoe.pr[i].y - aoe.cam_y);
        if (sx >= 2 && sx < U32_SCREEN_W - 2 && sy >= AOE_VIEW_Y + 2 && sy < AOE_VIEW_Y + AOE_VIEW_H - 2)
            u32_rect(sx - 1, sy - 1, 3, 3, U32_RGB(0xFF, 0xF0, 0x80));
    }

    /* Timer partita sempre visibile in alto a destra nella viewport (MM:SS) */
    {
        uint32_t elapsed_s = (fw_sci_get_tick() - aoe.start_ms) / 1000u;
        char tbuf[8];
        aoe_fmt_timer(elapsed_s, tbuf);
        u32_rect(188, AOE_VIEW_Y + 3, 48, 16, U32_RGB(0x1C, 0x14, 0x0C));
        u32_rect(188, AOE_VIEW_Y + 3, 48, 1, U32_RGB(0xC8, 0x9E, 0x52));
        se_draw_text(192, AOE_VIEW_Y + 4, tbuf, U32_RGB(0xFF, 0xF0, 0x90), 1);
    }

    /* Banner messaggi / countdown Meraviglia */
    if (aoe.msg_tmr > 0 && aoe.msg[0]) {
        u32_rect(4, AOE_VIEW_Y + 3, 180, 17, U32_RGB(0x28, 0x1A, 0x0C));
        u32_rect(4, AOE_VIEW_Y + 3, 180, 1, U32_RGB(0xE8, 0xB8, 0x48));
        se_draw_text(8, AOE_VIEW_Y + 5, aoe.msg, U32_RGB(0xFF, 0xEC, 0x90), 1);
    } else if (aoe.p[0].wonder_ticks > 0) {
        int sec = (600 - aoe.p[0].wonder_ticks) / 10;
        if (sec < 0) sec = 0;
        char wmsg[24]; char sn[8]; aoe_fmt_num(sec, sn);
        wmsg[0]='M';wmsg[1]='E';wmsg[2]='R';wmsg[3]='A';wmsg[4]='V';wmsg[5]='.';wmsg[6]=' ';
        int p = 7, q = 0; while (sn[q]) wmsg[p++] = sn[q++];
        wmsg[p++] = 's'; wmsg[p] = 0;
        u32_rect(4, AOE_VIEW_Y + 3, 108, 17, U32_RGB(0x48, 0x34, 0x08));
        se_draw_text(10, AOE_VIEW_Y + 5, wmsg, U32_RGB(0xFF, 0xF0, 0x60), 1);
    }

    /* 6. Pannello inferiore HUD + Mini-mappa (y=252..319) */
    u32_rect(0, 252, U32_SCREEN_W, 68, U32_RGB(0x2E, 0x20, 0x14));
    u32_rect(0, 252, U32_SCREEN_W, 2, U32_RGB(0xC8, 0x9E, 0x52));

    const int mmx = 186, mmy = 258;
    u32_rect(mmx - 2, mmy - 2, 52, 52, U32_RGB(0xC8, 0x9E, 0x52));
    for (int y = 0; y < AOE_MAP_H; y++) {
        uint16_t *row = &u32_fb[(mmy + y) * U32_SCREEN_W + mmx];
        for (int x = 0; x < AOE_MAP_W; x++) {
            if (!aoe.explored[y][x]) { row[x] = U32_RGB(0x10, 0x10, 0x12); continue; }
            uint8_t t = aoe.tile[y][x];
            if (aoe_is_water_tile(t)) row[x] = U32_RGB(0x20, 0x60, 0xB0);
            else if (t == AOE_T_TREE) row[x] = U32_RGB(0x18, 0x48, 0x18);
            else if (t == AOE_T_GOLD) row[x] = U32_RGB(0xFF, 0xD0, 0x20);
            else row[x] = U32_RGB(0x48, 0x72, 0x30);
        }
    }
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive || !aoe.explored[aoe.b[i].ty][aoe.b[i].tx]) continue;
        uint16_t c = (aoe.b[i].owner == 0) ? U32_RGB(0x40, 0xA0, 0xFF) : U32_RGB(0xFF, 0x30, 0x30);
        u32_rect(mmx + aoe.b[i].tx, mmy + aoe.b[i].ty, 3, 3, c);
    }
    for (int i = 0; i < AOE_MAX_U; i++) {
        if (!aoe.u[i].alive || aoe.u[i].owner == 2u) continue;
        int ux = aoe.u[i].x / AOE_TILE, uy = aoe.u[i].y / AOE_TILE;
        if ((unsigned)ux < AOE_MAP_W && (unsigned)uy < AOE_MAP_H && aoe.explored[uy][ux]) {
            u32_fb[(mmy + uy) * U32_SCREEN_W + (mmx + ux)] = (aoe.u[i].owner == 0) ? U32_RGB(0x80, 0xE0, 0xFF) : U32_RGB(0xFF, 0x50, 0x50);
        }
    }
    int vx = mmx + aoe.cam_x / AOE_TILE, vy = mmy + aoe.cam_y / AOE_TILE;
    int vw = U32_SCREEN_W / AOE_TILE, vh = AOE_VIEW_H / AOE_TILE;
    if (vx + vw > mmx + 48) vw = mmx + 48 - vx;
    if (vy + vh > mmy + 48) vh = mmy + 48 - vy;
    u32_rect(vx, vy, vw, 1, U32_RGB(0xFF, 0xFF, 0xFF));
    u32_rect(vx, vy + vh - 1, vw, 1, U32_RGB(0xFF, 0xFF, 0xFF));
    u32_rect(vx, vy, 1, vh, U32_RGB(0xFF, 0xFF, 0xFF));
    u32_rect(vx + vw - 1, vy, 1, vh, U32_RGB(0xFF, 0xFF, 0xFF));

    int n_sel = 0, first_u = -1;
    for (int i = 0; i < AOE_MAX_U; i++) if (aoe.u[i].alive && aoe.u[i].sel) { if (first_u < 0) first_u = i; n_sel++; }

    char pop_s[20]; char pc[6], pm[6];
    aoe_fmt_num(aoe_pop_cur(0), pc); aoe_fmt_num(aoe_pop_max(0), pm);
    pop_s[0]='P';pop_s[1]='o';pop_s[2]='p';pop_s[3]=':';
    int pp = 4, qq = 0; while (pc[qq]) pop_s[pp++] = pc[qq++];
    pop_s[pp++] = '/'; qq = 0; while (pm[qq]) pop_s[pp++] = pm[qq++]; pop_s[pp] = 0;

    if (aoe.build_mode >= 0) {
        se_draw_text(6, 257, aoe.build_mode == AOE_B_DOCK ? "PIAZZA SU RIVA!" : "PIAZZA EDIFICIO", U32_RGB(0x40, 0xFF, 0x60), 1);
        se_draw_text(6, 273, "OK:Piazza #:Annulla", U32_RGB(0xE8, 0xDC, 0xB8), 1);
    } else if (n_sel > 0) {
        static const char *const unames[9] = {
            "Villico", "Guerriero", "Arciere", "Oplita Br.", "Cavaliere",
            "Cervo", "Barca Pesca", "Galea Guerra", "Trireme Br."
        };
        se_draw_text(6, 257, n_sel > 1 ? "Flotta/Esercito" : unames[aoe.u[first_u].type], U32_RGB(0xFF, 0xEC, 0x90), 1);
        se_draw_text(114, 257, pop_s, U32_RGB(0xC8, 0xE0, 0xFF), 1);
        const char *st = "In attesa";
        if (aoe.u[first_u].ord == AOE_ORD_GATHER || aoe.u[first_u].ord == AOE_ORD_RETURN)
            st = (aoe.u[first_u].type == AOE_U_FISHBOAT) ? "Pesca in corso..." : "Raccoglie...";
        else if (aoe.u[first_u].ord == AOE_ORD_BUILD) st = "Costruisce...";
        else if (aoe.u[first_u].ord == AOE_ORD_ATTACK_U || aoe.u[first_u].ord == AOE_ORD_ATTACK_B) st = "In battaglia/caccia!";
        else if (aoe.u[first_u].ord == AOE_ORD_MOVE) st = aoe_is_ship(aoe.u[first_u].type) ? "Naviga..." : "In marcia...";
        se_draw_text(6, 273, st, U32_RGB(0xE0, 0xE8, 0xF0), 1);
    } else if (aoe.sel_bldg >= 0 && aoe.b[aoe.sel_bldg].alive) {
        static const char *const bnames[8] = { "Centro Citta'", "Casa (+4 Pop)", "Fattoria Grano", "Caserma", "Torre Guardia", "Porto (Navi)", "Mercato (Scambi)", "Meraviglia" };
        se_draw_text(6, 257, bnames[aoe.b[aoe.sel_bldg].type], U32_RGB(0xFF, 0xEC, 0x90), 1);
        se_draw_text(6, 273, aoe.b[aoe.sel_bldg].type == AOE_B_MARKET ? "SoftL: Commercia Oro" : "SoftL: Addestra/Era", U32_RGB(0xA8, 0xF0, 0xA8), 1);
    } else {
        se_draw_text(6, 257, "AGE OF Z1010", U32_RGB(0xFF, 0xEC, 0x90), 1);
        se_draw_text(114, 257, pop_s, U32_RGB(0xC8, 0xE0, 0xFF), 1);
        se_draw_text(6, 273, "0:Villico *:Esercito", U32_RGB(0xD8, 0xCC, 0xA8), 1);
    }

    se_draw_text(6,   299, "Azioni", U32_RGB(0xFF, 0xFF, 0xFF), 1);
    se_draw_text(66,  299, "OK:Clic", U32_RGB(0xFF, 0xD8, 0x60), 1);
    se_draw_text(134, 299, "Menu", U32_RGB(0xFF, 0xFF, 0xFF), 1);

    aoe_draw_cursor(aoe.mx, aoe.my, aoe.build_mode);
    u32_present();
}

/* Menu Azioni contestuale (SoftL o tasto 1) */
static void aoe_action_menu(void) {
    int has_vill = 0;
    for (int i = 0; i < AOE_MAX_U; i++)
        if (aoe.u[i].alive && aoe.u[i].sel && aoe.u[i].type == AOE_U_VILLAGER) { has_vill = 1; break; }

    if (has_vill) {
        const char *opts[7] = {
            "Casa (30L +4Pop)",
            "Fattoria Grano (50L)",
            "Caserma (80L)",
            "Porto su Riva (60L)",
            "Mercato (70L Utens.)",
            "Torre (40L 50P Ut.)",
            "Meraviglia (250L 200O 200P)"
        };
        int c = z1010_choice_list("Costruisci edificio", opts, 7, 0);
        if (c == 0) {
            if (aoe.p[0].wood >= 30) aoe.build_mode = AOE_B_HOUSE; else aoe_set_msg("Serve 30 Legno!", 45);
        } else if (c == 1) {
            if (aoe.p[0].wood >= 50) aoe.build_mode = AOE_B_FARM; else aoe_set_msg("Serve 50 Legno!", 45);
        } else if (c == 2) {
            if (aoe.p[0].wood >= 80) aoe.build_mode = AOE_B_BARRACKS; else aoe_set_msg("Serve 80 Legno!", 45);
        } else if (c == 3) {
            if (aoe.p[0].wood >= 60) { aoe.build_mode = AOE_B_DOCK; aoe_set_msg("Piazza sulla riva!", 50); }
            else aoe_set_msg("Serve 60 Legno!", 45);
        } else if (c == 4) {
            if (aoe.p[0].age < 1) aoe_set_msg("Serve Eta' Utensili!", 45);
            else if (aoe.p[0].wood >= 70) aoe.build_mode = AOE_B_MARKET;
            else aoe_set_msg("Serve 70 Legno!", 45);
        } else if (c == 5) {
            if (aoe.p[0].age < 1) aoe_set_msg("Serve Eta' Utensili!", 45);
            else if (aoe.p[0].wood >= 40 && aoe.p[0].stone >= 50) aoe.build_mode = AOE_B_TOWER;
            else aoe_set_msg("Serve 40L + 50P!", 45);
        } else if (c == 6) {
            if (aoe.p[0].age < 2) aoe_set_msg("Serve Eta' del Bronzo!", 50);
            else if (aoe.p[0].wood >= 250 && aoe.p[0].gold >= 200 && aoe.p[0].stone >= 200) aoe.build_mode = AOE_B_WONDER;
            else aoe_set_msg("Serve 250L 200O 200P!", 50);
        }
        return;
    }

    if (aoe.sel_bldg >= 0 && aoe.b[aoe.sel_bldg].alive && aoe.b[aoe.sel_bldg].owner == 0) {
        aoe_bldg_t *b = &aoe.b[aoe.sel_bldg];
        if (b->type == AOE_B_TC) {
            const char *age_opt = (aoe.p[0].age == 0) ? "Avanza: Utensili (120C)"
                                : (aoe.p[0].age == 1) ? "Avanza: Bronzo (180C 80O)"
                                : (aoe.p[0].age == 2) ? "Avanza: Ferro (250C 150O)"
                                                      : "Era massima (Ferro)";
            const char *opts[2] = { "Crea Villico (40C)", age_opt };
            int c = z1010_choice_list("Centro Citta'", opts, 2, 0);
            if (c == 0) {
                if (aoe_pop_cur(0) >= aoe_pop_max(0)) aoe_set_msg("Costruisci una Casa!", 45);
                else if (aoe.p[0].food < 40) aoe_set_msg("Serve 40 Cibo!", 45);
                else {
                    aoe.p[0].food -= 40;
                    aoe_spawn_unit(0, AOE_U_VILLAGER, b->tx * AOE_TILE + 24, (b->ty + 3) * AOE_TILE + 6);
                    aoe_set_msg("Nuovo Villico pronto!", 40);
                    if (!set_silent) (void)zap_api_play_tone(780, 35);
                }
            } else if (c == 1) {
                const char *err = aoe_try_advance_age(0);
                if (!err) {
                    aoe_set_msg(aoe.p[0].age == 1 ? "ETA' DEGLI UTENSILI!" : (aoe.p[0].age == 2 ? "ETA' DEL BRONZO!" : "ETA' DEL FERRO!"), 70);
                    if (!set_silent) (void)zap_api_play_tone((uint16_t)(960 + aoe.p[0].age * 120), 110);
                } else {
                    aoe_set_msg(err, 55);
                }
            }
            return;
        }
        if (b->type == AOE_B_MARKET && b->built >= 100) {
            const char *opts[5] = {
                "Vendi 50 Legno -> +35 Oro",
                "Vendi 50 Cibo  -> +35 Oro",
                "Compra 50 Legno (45 Oro)",
                "Compra 50 Cibo  (45 Oro)",
                "Compra 50 Pietra (55 Oro)"
            };
            int c = z1010_choice_list("Mercato - Scambi", opts, 5, 0);
            if (c >= 0) {
                if (aoe_market_trade(0, c)) {
                    aoe_set_msg("Scambio effettuato!", 40);
                    if (!set_silent) (void)zap_api_play_tone(920, 40);
                } else {
                    aoe_set_msg("Risorse insufficienti!", 45);
                }
            }
            return;
        }
        if (b->type == AOE_B_BARRACKS && b->built >= 100) {
            const char *opts[4] = {
                "Guerriero Clava (35C)",
                "Arciere (30C 25L Ut.)",
                "Oplita Bronzo (45C 35O)",
                "Cavaliere (50C 50O Br.)"
            };
            int c = z1010_choice_list("Caserma", opts, 4, 0);
            if (c >= 0) {
                if (aoe_pop_cur(0) >= aoe_pop_max(0)) { aoe_set_msg("Costruisci una Casa!", 45); return; }
                int sx = b->tx * AOE_TILE + 16, sy = (b->ty + 2) * AOE_TILE + 6;
                if (c == 0 && aoe.p[0].food >= 35) {
                    aoe.p[0].food -= 35; aoe_spawn_unit(0, AOE_U_CLUBMAN, sx, sy);
                    aoe_set_msg("Guerriero arruolato!", 35);
                } else if (c == 1 && aoe.p[0].age >= 1 && aoe.p[0].food >= 30 && aoe.p[0].wood >= 25) {
                    aoe.p[0].food -= 30; aoe.p[0].wood -= 25; aoe_spawn_unit(0, AOE_U_ARCHER, sx, sy);
                    aoe_set_msg("Arciere arruolato!", 35);
                } else if (c == 2 && aoe.p[0].age >= 2 && aoe.p[0].food >= 45 && aoe.p[0].gold >= 35) {
                    aoe.p[0].food -= 45; aoe.p[0].gold -= 35; aoe_spawn_unit(0, AOE_U_HOPLITE, sx, sy);
                    aoe_set_msg("Oplita di Bronzo pronto!", 35);
                } else if (c == 3 && aoe.p[0].age >= 2 && aoe.p[0].food >= 50 && aoe.p[0].gold >= 50) {
                    aoe.p[0].food -= 50; aoe.p[0].gold -= 50; aoe_spawn_unit(0, AOE_U_CAVALRY, sx, sy);
                    aoe_set_msg("Cavaliere pronto!", 35);
                } else {
                    aoe_set_msg("Serve Era o risorse!", 45);
                }
            }
            return;
        }
        if (b->type == AOE_B_DOCK && b->built >= 100) {
            const char *opts[3] = {
                "Barca da Pesca (45L)",
                "Galea Guerra (65L 30O)",
                "Trireme Bronzo (80L 60O)"
            };
            int c = z1010_choice_list("Porto - Costruisci Navi", opts, 3, 0);
            if (c >= 0) {
                if (aoe_pop_cur(0) >= aoe_pop_max(0)) { aoe_set_msg("Costruisci una Casa!", 45); return; }
                int wx = 0, wy = 0;
                if (!aoe_find_water_near(b->tx, b->ty, &wx, &wy)) { aoe_set_msg("Nessuna acqua vicina!", 45); return; }
                if (c == 0 && aoe.p[0].wood >= 45) {
                    aoe.p[0].wood -= 45;
                    int si = aoe_spawn_unit(0, AOE_U_FISHBOAT, wx, wy);
                    /* Invia subito a pescare nel banco piu' vicino! */
                    if (si >= 0) {
                        for (int y = 0; y < AOE_MAP_H; y++) {
                            int found = 0;
                            for (int x = 0; x < AOE_MAP_W; x++) {
                                if (aoe.tile[y][x] == AOE_T_FISH && aoe.res_left[y][x] > 0u) {
                                    aoe.u[si].ord = AOE_ORD_GATHER;
                                    aoe.u[si].tx = (int16_t)(x * AOE_TILE + 8);
                                    aoe.u[si].ty = (int16_t)(y * AOE_TILE + 8);
                                    found = 1; break;
                                }
                            }
                            if (found) break;
                        }
                    }
                    aoe_set_msg("Barca da Pesca varata!", 45);
                } else if (c == 1 && aoe.p[0].wood >= 65 && aoe.p[0].gold >= 30) {
                    aoe.p[0].wood -= 65; aoe.p[0].gold -= 30;
                    aoe_spawn_unit(0, AOE_U_GALLEY, wx, wy);
                    aoe_set_msg("Galea da Guerra varata!", 45);
                } else if (c == 2 && aoe.p[0].age >= 2 && aoe.p[0].wood >= 80 && aoe.p[0].gold >= 60) {
                    aoe.p[0].wood -= 80; aoe.p[0].gold -= 60;
                    aoe_spawn_unit(0, AOE_U_TRIREME, wx, wy);
                    aoe_set_msg("Trireme di Bronzo varata!", 45);
                } else {
                    aoe_set_msg("Serve Era o risorse!", 45);
                }
            }
            return;
        }
    }

    const char *opts[3] = { "Vai al Centro Citta'", "Seleziona Esercito/Flotta", "Seleziona un Villico" };
    int c = z1010_choice_list("Azioni rapide", opts, 3, 0);
    if (c == 0) {
        int tc = aoe_find_tc(0);
        if (tc >= 0) {
            aoe.sel_bldg = tc;
            for (int i = 0; i < AOE_MAX_U; i++) aoe.u[i].sel = 0u;
            aoe.cam_x = aoe.b[tc].tx * AOE_TILE - 96;
            aoe.cam_y = aoe.b[tc].ty * AOE_TILE - 96;
        }
    } else if (c == 1) {
        aoe.sel_bldg = -1;
        for (int i = 0; i < AOE_MAX_U; i++)
            aoe.u[i].sel = (aoe.u[i].alive && aoe.u[i].owner == 0 && aoe.u[i].type != AOE_U_VILLAGER && aoe.u[i].type != AOE_U_FISHBOAT) ? 1u : 0u;
    } else if (c == 2) {
        aoe.sel_bldg = -1;
        for (int i = 0; i < AOE_MAX_U; i++) aoe.u[i].sel = 0u;
        for (int i = 0; i < AOE_MAX_U; i++)
            if (aoe.u[i].alive && aoe.u[i].owner == 0 && aoe.u[i].type == AOE_U_VILLAGER) { aoe.u[i].sel = 1u; break; }
    }
}

static void aoe_handle_click(void) {
    int wx = aoe.cam_x + aoe.mx;
    int wy = aoe.cam_y + (aoe.my - AOE_VIEW_Y);
    int wtx = wx / AOE_TILE, wty = wy / AOE_TILE;

    if (aoe.build_mode >= 0) {
        int sz = (aoe.build_mode == AOE_B_TC || aoe.build_mode == AOE_B_WONDER) ? 3 : 2;
        if (!aoe_can_place_bldg(aoe.build_mode, wtx, wty, sz)) {
            aoe_set_msg(aoe.build_mode == AOE_B_DOCK ? "Metti il Porto sulla riva!" : "Terreno non valido!", 40);
            if (!set_silent) (void)zap_api_play_tone(240, 40);
            return;
        }
        if (aoe.build_mode == AOE_B_HOUSE) aoe.p[0].wood -= 30;
        else if (aoe.build_mode == AOE_B_FARM) aoe.p[0].wood -= 50;
        else if (aoe.build_mode == AOE_B_BARRACKS) aoe.p[0].wood -= 80;
        else if (aoe.build_mode == AOE_B_DOCK) aoe.p[0].wood -= 60;
        else if (aoe.build_mode == AOE_B_MARKET) aoe.p[0].wood -= 70;
        else if (aoe.build_mode == AOE_B_TOWER) { aoe.p[0].wood -= 40; aoe.p[0].stone -= 50; }
        else if (aoe.build_mode == AOE_B_WONDER) { aoe.p[0].wood -= 250; aoe.p[0].gold -= 200; aoe.p[0].stone -= 200; }

        int bi = aoe_spawn_bldg(0, aoe.build_mode, wtx, wty, 10);
        aoe.build_mode = -1;
        if (bi >= 0) {
            for (int i = 0; i < AOE_MAX_U; i++) {
                if (aoe.u[i].alive && aoe.u[i].sel && aoe.u[i].type == AOE_U_VILLAGER) {
                    aoe.u[i].ord = AOE_ORD_BUILD;
                    aoe.u[i].target_idx = (int8_t)bi;
                }
            }
            aoe_set_msg("Cantiere avviato!", 40);
            if (!set_silent) (void)zap_api_play_tone(660, 35);
        }
        return;
    }

    /* 1. Seleziona nostra unita' o nave */
    for (int i = 0; i < AOE_MAX_U; i++) {
        if (!aoe.u[i].alive || aoe.u[i].owner != 0) continue;
        if (aoe_abs(aoe.u[i].x - wx) <= 11 && aoe_abs(aoe.u[i].y - wy) <= 12) {
            for (int j = 0; j < AOE_MAX_U; j++) aoe.u[j].sel = 0u;
            aoe.u[i].sel = 1u;
            aoe.sel_bldg = -1;
            if (!set_silent) (void)zap_api_play_tone(720, 20);
            return;
        }
    }

    int any_sel = 0;
    for (int i = 0; i < AOE_MAX_U; i++) if (aoe.u[i].alive && aoe.u[i].sel) { any_sel = 1; break; }

    /* 2. Seleziona nostro edificio o ripara/costruisci cantiere */
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive || aoe.b[i].owner != 0) continue;
        int bx0 = aoe.b[i].tx * AOE_TILE, by0 = aoe.b[i].ty * AOE_TILE;
        int bw  = aoe.b[i].size * AOE_TILE;
        if (wx >= bx0 && wx < bx0 + bw && wy >= by0 && wy < by0 + bw) {
            if (aoe.b[i].built < 100 && any_sel) {
                for (int u = 0; u < AOE_MAX_U; u++) {
                    if (aoe.u[u].alive && aoe.u[u].sel && aoe.u[u].type == AOE_U_VILLAGER) {
                        aoe.u[u].ord = AOE_ORD_BUILD;
                        aoe.u[u].target_idx = (int8_t)i;
                    }
                }
                return;
            }
            for (int j = 0; j < AOE_MAX_U; j++) aoe.u[j].sel = 0u;
            aoe.sel_bldg = i;
            if (!set_silent) (void)zap_api_play_tone(640, 20);
            return;
        }
    }

    if (!any_sel) return;

    /* 3. Attacca nemico OPPURE caccia Cervo! */
    for (int i = 0; i < AOE_MAX_U; i++) {
        if (!aoe.u[i].alive || aoe.u[i].owner == 0) continue;
        if (aoe_abs(aoe.u[i].x - wx) <= 12 && aoe_abs(aoe.u[i].y - wy) <= 12) {
            for (int u = 0; u < AOE_MAX_U; u++) {
                if (aoe.u[u].alive && aoe.u[u].sel && aoe.u[u].atk > 0u) {
                    aoe.u[u].ord = AOE_ORD_ATTACK_U;
                    aoe.u[u].target_idx = (int8_t)i;
                }
            }
            aoe_set_msg(aoe.u[i].type == AOE_U_DEER ? "Caccia al Cervo!" : "All'attacco!", 35);
            if (!set_silent) (void)zap_api_play_tone(480, 30);
            return;
        }
    }
    for (int i = 0; i < AOE_MAX_B; i++) {
        if (!aoe.b[i].alive || aoe.b[i].owner == 0) continue;
        int bx0 = aoe.b[i].tx * AOE_TILE, by0 = aoe.b[i].ty * AOE_TILE;
        int bw  = aoe.b[i].size * AOE_TILE;
        if (wx >= bx0 && wx < bx0 + bw && wy >= by0 && wy < by0 + bw) {
            for (int u = 0; u < AOE_MAX_U; u++) {
                if (aoe.u[u].alive && aoe.u[u].sel && aoe.u[u].atk > 0u) {
                    aoe.u[u].ord = AOE_ORD_ATTACK_B;
                    aoe.u[u].target_idx = (int8_t)i;
                }
            }
            aoe_set_msg("Assedio edificio nemico!", 35);
            return;
        }
    }

    /* 4. Risorsa (Albero/Bacche/Oro/Pietra per Villici, Pesci per Barca da Pesca!) */
    if ((unsigned)wtx < AOE_MAP_W && (unsigned)wty < AOE_MAP_H && aoe.res_left[wty][wtx] > 0u) {
        int is_fish = (aoe.tile[wty][wtx] == AOE_T_FISH);
        int sent = 0;
        for (int u = 0; u < AOE_MAX_U; u++) {
            if (!aoe.u[u].alive || !aoe.u[u].sel) continue;
            if ((is_fish && aoe.u[u].type == AOE_U_FISHBOAT) || (!is_fish && aoe.u[u].type == AOE_U_VILLAGER)) {
                aoe.u[u].ord = AOE_ORD_GATHER;
                aoe.u[u].tx  = (int16_t)(wtx * AOE_TILE + 8);
                aoe.u[u].ty  = (int16_t)(wty * AOE_TILE + 8);
                sent = 1;
            }
        }
        if (sent) {
            aoe_set_msg(is_fish ? "Pesca in corso..." : "Raccolta risorse...", 30);
            if (!set_silent) (void)zap_api_play_tone(820, 20);
            return;
        }
    }

    /* 5. Muovi unita' / navi */
    for (int u = 0; u < AOE_MAX_U; u++) {
        if (aoe.u[u].alive && aoe.u[u].sel) {
            aoe.u[u].ord = AOE_ORD_MOVE;
            aoe.u[u].tx  = (int16_t)wx;
            aoe.u[u].ty  = (int16_t)wy;
        }
    }
    if (!set_silent) (void)zap_api_play_tone(580, 15);
}

/* =========================================================================
 * MOTORE DI SALVATAGGIO MULTI-SLOT (3 Slot indipendenti su SD/Memoria)
 * File: E:\Z1010\AOESAV1..3.BIN (o D:\Z1010\AOESAV1..3.BIN se senza SD)
 * ========================================================================= */
typedef struct {
    uint8_t  magic[4];   /* 'A','O','E','S' */
    uint8_t  ver;        /* 1 */
    uint8_t  age;        /* 0..3 */
    uint8_t  vs_cpu;     /* 0/1 */
    uint8_t  diff;       /* 0..2 */
    uint32_t elapsed_s;  /* secondi di gioco al momento del salvataggio */
    uint32_t payload_sz; /* sizeof(aoe) */
    uint32_t csum;       /* FNV-1a checksum del payload */
    uint32_t reserved;
} aoe_save_hdr_t;

static uint32_t aoe_fnv1a(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

static void aoe_slot_path(char path[96], int slot) {
    snprintf(path, 96, "/persist/apps/z1010/age-%d.sav", slot + 1);
}

static int aoe_host_save_slot(int slot, const aoe_save_hdr_t *header) {
    char path[96];
    aoe_slot_path(path, slot);
    static uint8_t bytes[sizeof(*header) + sizeof(aoe)];
    memcpy(bytes, header, sizeof(*header));
    memcpy(bytes + sizeof(*header), &aoe, sizeof(aoe));
    return save_write(path, bytes, sizeof(bytes));
}

static int aoe_host_read_slot(int slot, aoe_save_hdr_t *header, int load_body) {
    char path[96];
    aoe_slot_path(path, slot);
    static uint8_t bytes[sizeof(*header) + sizeof(aoe)];
    if (!save_read(path, bytes, sizeof(bytes))) return 0;
    memcpy(header, bytes, sizeof(*header));
    const uint8_t *body = bytes + sizeof(*header);
    if (memcmp(header->magic, "AOES", 4) || header->ver != 1 ||
        header->payload_sz != sizeof(aoe) || aoe_fnv1a(body, sizeof(aoe)) != header->csum)
        return 0;
    if (load_body) memcpy(&aoe, body, sizeof(aoe));
    return 1;
}

static int aoe_save_slot(int slot) {
    aoe_save_hdr_t hdr;
    hdr.magic[0] = 'A'; hdr.magic[1] = 'O'; hdr.magic[2] = 'E'; hdr.magic[3] = 'S';
    hdr.ver = 1u;
    hdr.age = (uint8_t)(aoe.p[0].age & 3);
    hdr.vs_cpu = (uint8_t)(aoe.vs_cpu ? 1 : 0);
    hdr.diff = (uint8_t)(aoe.diff & 3);
    hdr.elapsed_s = (fw_sci_get_tick() - aoe.start_ms) / 1000u;
    hdr.payload_sz = (uint32_t)sizeof(aoe);
    hdr.csum = aoe_fnv1a(&aoe, sizeof(aoe));
    hdr.reserved = 0u;
    return aoe_host_save_slot(slot, &hdr);

}

static int aoe_probe_slot(int slot, aoe_save_hdr_t *hdr) {
    return aoe_host_read_slot(slot, hdr, 0);

}

static int aoe_load_slot(int slot) {
    aoe_save_hdr_t hdr;
    int ok = 0;
    ok = aoe_host_read_slot(slot, &hdr, 1);

    if (ok) {
        aoe.start_ms = fw_sci_get_tick() - hdr.elapsed_s * 1000u;
        aoe.build_mode = -1;
        aoe_set_msg("Partita caricata!", 55);
    }
    return ok;
}

static void aoe_fmt_slot_label(int slot, char *out) {
    static const char *const ages[4] = { "PIETRA", "UTENS.", "BRONZO", "FERRO" };
    aoe_save_hdr_t h;
    out[0] = 'S'; out[1] = 'l'; out[2] = 'o'; out[3] = 't'; out[4] = ' ';
    out[5] = (char)('1' + slot); out[6] = ':'; out[7] = ' ';
    if (!aoe_probe_slot(slot, &h)) {
        const char *e = "(Vuoto)";
        int i = 0; while (e[i]) { out[8 + i] = e[i]; i++; }
        out[8 + i] = 0;
        return;
    }
    int p = 8;
    const char *ag = ages[h.age & 3];
    for (int i = 0; ag[i]; i++) out[p++] = ag[i];
    out[p++] = ' ';
    char tb[8]; aoe_fmt_timer(h.elapsed_s, tb);
    for (int i = 0; tb[i]; i++) out[p++] = tb[i];
    out[p++] = ' ';
    const char *md = h.vs_cpu ? "CPU" : "SOLO";
    for (int i = 0; md[i]; i++) out[p++] = md[i];
    out[p] = 0;
}

static int aoe_pick_slot_menu(const char *title) {
    char s0[32], s1[32], s2[32];
    aoe_fmt_slot_label(0, s0);
    aoe_fmt_slot_label(1, s1);
    aoe_fmt_slot_label(2, s2);
    const char *opts[3] = { s0, s1, s2 };
    return z1010_choice_list(title, opts, 3, 0);
}

static void aoe_popup(const char *title, const char *l1, const char *l2, const char *l3) {
    u32_rect(14, 78, 212, 134, U32_RGB(0x2A, 0x1C, 0x10));
    u32_rect(14, 78, 212, 2, U32_RGB(0xE8, 0xB8, 0x48));
    u32_rect(14, 210, 212, 2, U32_RGB(0xE8, 0xB8, 0x48));
    u32_rect(14, 78, 2, 134, U32_RGB(0xE8, 0xB8, 0x48));
    u32_rect(224, 78, 2, 134, U32_RGB(0xE8, 0xB8, 0x48));
    u32_rect(16, 80, 208, 22, U32_RGB(0x52, 0x36, 0x16));
    se_draw_text(24, 84, title, U32_RGB(0xFF, 0xEC, 0x90), 1);
    if (l1) se_draw_text(22, 112, l1, U32_RGB(0xFF, 0xFF, 0xFF), 1);
    if (l2) se_draw_text(22, 132, l2, U32_RGB(0xE8, 0xE0, 0xC8), 1);
    if (l3) se_draw_text(22, 152, l3, U32_RGB(0xE8, 0xE0, 0xC8), 1);
    se_draw_text(64, 184, "Premi OK...", U32_RGB(0xFF, 0xD8, 0x60), 1);
    u32_present();
    while (u32_poll_key() == 0) { fw_sci_sleep(20); }
}

static void run_aoe_game(void) {
    while (1) {
        const char *modes[4] = {
            "Continua Partita (Carica)",
            "Nuova: vs CPU (Normale)",
            "Nuova: vs CPU (Difficile)",
            "Nuova: Libera (Solo)"
        };
        aoe_save_hdr_t htmp;
        int any_save = (aoe_probe_slot(0, &htmp) || aoe_probe_slot(1, &htmp) || aoe_probe_slot(2, &htmp));
        int m = z1010_choice_list("Age of Z1010 (RTS)", modes, 4, any_save ? 0 : 1);
        if (m < 0) return;
        if (m == 0) {
            int sl = aoe_pick_slot_menu("Carica Partita");
            if (sl < 0) continue;
            if (!aoe_load_slot(sl)) {
                aoe_popup("Slot Vuoto", "Nessuna partita salvata", "in questo slot!", "Scegli un altro slot.");
                continue;
            }
            break;
        } else {
            aoe_init_world(m < 3 ? 1 : 0, m == 2 ? 2 : 1);
            break;
        }
    }

    int vill_cycle = 0;
    while (1) {
        aoe_sim_tick();

        int max_cx = AOE_MAP_W * AOE_TILE - U32_SCREEN_W;
        int max_cy = AOE_MAP_H * AOE_TILE - AOE_VIEW_H;
        if (aoe.cam_x < 0) aoe.cam_x = 0;
        if (aoe.cam_y < 0) aoe.cam_y = 0;
        if (aoe.cam_x > max_cx) aoe.cam_x = max_cx;
        if (aoe.cam_y > max_cy) aoe.cam_y = max_cy;

        aoe_render();

        if (aoe.p[0].wonder_ticks >= 600) {
            aoe_popup("VITTORIA MERAVIGLIA!", "La tua Meraviglia ha", "resistito al tempo!", "Sei padrone della Storia!");
            return;
        }
        if (aoe.vs_cpu && aoe_find_tc(1) < 0) {
            aoe_popup("VITTORIA MILITARE!", "Hai distrutto il Centro", "Citta' nemico!", "Gloria al tuo Impero!");
            return;
        }
        if (aoe_find_tc(0) < 0 && aoe_pop_cur(0) == 0) {
            aoe_popup("SCONFITTA!", "Il tuo impero e'", "caduto in battaglia.", "Riprova ancora!");
            return;
        }

        uint32_t k = u32_poll_key();
        if (k == KEY_SOFTR) {
            const char *p_opts[5] = {
                "Riprendi partita",
                "Salva partita (Slot 1-3)",
                "Salva ed Esci",
                "Guida comandi",
                "Esci senza salvare"
            };
            int pc = z1010_choice_list("Pausa - Age of Z1010", p_opts, 5, 0);
            if (pc == 1 || pc == 2) {
                int sl = aoe_pick_slot_menu("Scegli Slot Salvataggio");
                if (sl >= 0) {
                    if (aoe_save_slot(sl)) {
                        if (!set_silent) (void)zap_api_play_tone(1046, 70);
                        aoe_popup("SALVATAGGIO OK!", "Partita salvata nello", sl == 0 ? "Slot 1 con successo!" : (sl == 1 ? "Slot 2 con successo!" : "Slot 3 con successo!"), "Puoi riprenderla quando vuoi.");
                        if (pc == 2) return;
                    } else {
                        aoe_popup("Errore Salvataggio", "Impossibile scrivere", "sulla memoria/microSD.", "Verifica lo spazio libero.");
                    }
                }
            } else if (pc == 3) {
                aoe_popup("Guida Comandi", "Frecce:Mouse OK:Clic", "SoftL:Costruisci/Porto", "0:Villico *:Soldati 5:TC");
            } else if (pc == 4) {
                return;
            }
        } else if (k == KEY_LEFT)  { aoe.mx -= 12; if (aoe.mx < 10) { aoe.mx = 10; aoe.cam_x -= 24; } }
        else if (k == KEY_RIGHT)   { aoe.mx += 12; if (aoe.mx > 228) { aoe.mx = 228; aoe.cam_x += 24; } }
        else if (k == KEY_UP)      { aoe.my -= 12; if (aoe.my < AOE_VIEW_Y + 8) { aoe.my = AOE_VIEW_Y + 8; aoe.cam_y -= 24; } }
        else if (k == KEY_DOWN)    { aoe.my += 12; if (aoe.my > AOE_VIEW_Y + AOE_VIEW_H - 12) { aoe.my = AOE_VIEW_Y + AOE_VIEW_H - 12; aoe.cam_y += 24; } }
        else if (k == KEY_2)       aoe.cam_y -= 48;
        else if (k == KEY_8)       aoe.cam_y += 48;
        else if (k == KEY_4)       aoe.cam_x -= 48;
        else if (k == KEY_6)       aoe.cam_x += 48;
        else if (k == KEY_5) {
            int tc = aoe_find_tc(0);
            if (tc >= 0) { aoe.cam_x = aoe.b[tc].tx * AOE_TILE - 96; aoe.cam_y = aoe.b[tc].ty * AOE_TILE - 96; }
        } else if (k == KEY_0) {
            aoe.sel_bldg = -1;
            for (int i = 0; i < AOE_MAX_U; i++) aoe.u[i].sel = 0u;
            for (int t = 0; t < AOE_MAX_U; t++) {
                int idx = (vill_cycle + t) % AOE_MAX_U;
                if (aoe.u[idx].alive && aoe.u[idx].owner == 0 && aoe.u[idx].type == AOE_U_VILLAGER) {
                    aoe.u[idx].sel = 1u;
                    aoe.cam_x = aoe.u[idx].x - 120;
                    aoe.cam_y = aoe.u[idx].y - 110;
                    vill_cycle = (idx + 1) % AOE_MAX_U;
                    break;
                }
            }
        } else if (k == KEY_STAR) {
            aoe.sel_bldg = -1;
            int cnt = 0;
            for (int i = 0; i < AOE_MAX_U; i++) {
                if (aoe.u[i].alive && aoe.u[i].owner == 0 && aoe.u[i].type != AOE_U_VILLAGER && aoe.u[i].type != AOE_U_FISHBOAT) {
                    aoe.u[i].sel = 1u; cnt++;
                } else aoe.u[i].sel = 0u;
            }
            if (cnt > 0) aoe_set_msg("Esercito & Flotta pronti!", 35);
            else aoe_set_msg("Crea soldati o navi!", 45);
        } else if (k == KEY_HASH) {
            aoe.build_mode = -1;
            aoe.sel_bldg = -1;
            for (int i = 0; i < AOE_MAX_U; i++) aoe.u[i].sel = 0u;
        } else if (k == KEY_OK) {
            aoe_handle_click();
        } else if (k == KEY_SOFTL || k == KEY_1) {
            aoe_action_menu();
        }

        fw_sci_sleep(45);
    }
}

#endif /* Z1010_AOE_H */
