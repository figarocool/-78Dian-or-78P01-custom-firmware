/*
 * spam.h - Spam numbers, as on the Z1010 firmware:
 *   - list in /persist/spam.txt ("online 0|1" line, then one number per line)
 *   - calls from a listed number are rejected at once and logged as SPAM
 *   - unknown callers (not in Rubrica, not listed) are looked up online on
 *     tellows.it while the phone rings, if there is a data link: the page
 *     title carries a 1..9 score and the city. Only the calling number is sent.
 *   - mark from the incoming screen or the call log, remove from the list
 *     (Impostazioni > SIM > NUMERI SPAM, or from Rubrica, filtered by search)
 * Included from psp_phone_ui.h after the contacts helpers.
 */
#ifndef PSP_SPAM_H
#define PSP_SPAM_H

#define SPAM_FILE "/persist/spam.txt"
#define SPAM_MAX  64

static char spam_num[SPAM_MAX][24];
static int  spam_cnt;
static int  spam_online = 1;
static int  spam_blocked;          /* calls rejected since boot */
static int  spam_sel;
static char spam_filter[32];       /* from the Rubrica search */
static int  spam_return_screen = PS_SETTINGS;

static void spam_save(void) {
    static char buf[SPAM_MAX * 26 + 32];
    int o = 0;
    const char *h = spam_online ? "online 1\n" : "online 0\n";
    while (*h) buf[o++] = *h++;
    for (int i = 0; i < spam_cnt; i++) {
        for (const char *q = spam_num[i]; *q && o < (int)sizeof(buf) - 2; q++) buf[o++] = *q;
        buf[o++] = '\n';
    }
    int fd = (int)sc3(5, (long)"/persist/spam.tmp", 01101, 0644);
    if (fd < 0) return;
    long n = sc3(4, fd, (long)buf, o);
    sc1(6, fd);
    if (n == o) sc3(38, (long)"/persist/spam.tmp", (long)SPAM_FILE, 0);
}

static void spam_load(void) {
    static char buf[SPAM_MAX * 26 + 32];
    int fd = (int)sc3(5, (long)SPAM_FILE, 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    buf[n] = 0;
    spam_cnt = 0;
    for (char *l = buf; *l; ) {
        char *e = l;
        while (*e && *e != '\n') e++;
        char save = *e;
        *e = 0;
        if (l[0] == 'o' && l[1] == 'n') spam_online = l[7] != '0';
        else if (l[0] && spam_cnt < SPAM_MAX) p_strcpy(spam_num[spam_cnt++], l, sizeof(spam_num[0]));
        *e = save;
        l = save ? e + 1 : e;
    }
}

static int spam_find(const char *num) {
    if (!num || !num[0]) return -1;
    for (int i = 0; i < spam_cnt; i++) if (p_num_eq(spam_num[i], num)) return i;
    return -1;
}

static int spam_dialable(const char *num) {
    int d = 0;
    for (; num && *num; num++) if (*num >= '0' && *num <= '9') d++;
    return d >= 5;
}

static void spam_add(const char *num) {
    if (!spam_dialable(num) || spam_find(num) >= 0) return;
    if (spam_cnt == SPAM_MAX) {           /* full: drop the oldest */
        for (int i = 1; i < SPAM_MAX; i++) p_strcpy(spam_num[i - 1], spam_num[i], sizeof(spam_num[0]));
        spam_cnt--;
    }
    p_strcpy(spam_num[spam_cnt++], num, sizeof(spam_num[0]));
    spam_save();
}

static void spam_remove(int i) {
    if (i < 0 || i >= spam_cnt) return;
    for (int k = i + 1; k < spam_cnt; k++) p_strcpy(spam_num[k - 1], spam_num[k], sizeof(spam_num[0]));
    spam_cnt--;
    spam_save();
}

/* ---- online check (tellows.it) ---- */
static long spam_lk_pid = -1;
static char spam_lk_num[24];
static int  spam_lk_state;         /* 0 none, 1 running, 2 found, 3 no answer */
static int  spam_lk_score;
static char spam_lk_city[24];

static void spam_lookup_start(const char *num) {
    if (p_str_eq(spam_lk_num, num) && spam_lk_state) return;   /* same number: keep the result */
    if (spam_lk_pid > 0) { sc3(37, spam_lk_pid, 9, 0); int st; sc4(114, spam_lk_pid, (long)&st, 0, 0); spam_lk_pid = -1; }
    p_strcpy(spam_lk_num, num, sizeof(spam_lk_num));
    spam_lk_state = 3;
    if (!spam_online || !ntp_has_network()) return;
    /* national number: +39 / 0039 prefix removed */
    char d[24];
    int n = 0;
    for (const char *q = num; *q && n < 23; q++) if (*q >= '0' && *q <= '9') d[n++] = *q;
    d[n] = 0;
    const char *nat = d;
    if (num[0] == '+' && d[0] == '3' && d[1] == '9') nat = d + 2;
    else if (d[0] == '0' && d[1] == '0' && d[2] == '3' && d[3] == '9') nat = d + 4;
    if (p_strlen(nat) < 6) return;
    static char url[64];
    p_strcpy(url, "https://www.tellows.it/num/", sizeof(url));
    int u = p_strlen(url);
    for (int i = 0; nat[i] && u < (int)sizeof(url) - 1; i++) url[u++] = nat[i];
    url[u] = 0;
    sc1(10, (long)"/tmp/tellows.html");
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[] = { "/system/bin/curl", "-sLk", "--compressed", "--max-time", "6",
                               "--max-filesize", "400000", "-A", "Mozilla/5.0 (Linux; Android 11; Mobile)",
                               "-o", "/tmp/tellows.html", url, (const char *)0 };
        const char *envp[] = { "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) { spam_lk_pid = pid; spam_lk_state = 1; }
}

static void spam_lookup_parse(void) {
    static char page[16384];
    spam_lk_state = 3;
    int fd = (int)sc3(5, (long)"/tmp/tellows.html", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)page, sizeof(page) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    page[n] = 0;
    /* <title>... da <Citta> | Punteggio del numero telefonico: N</title> */
    int t = -1;
    for (long i = 0; i + 7 < n; i++)
        if (page[i] == '<' && (page[i + 1] == 't' || page[i + 1] == 'T') && page[i + 6] == '>') { t = (int)i + 7; break; }
    if (t < 0) return;
    int end = t;
    while (end < n && page[end] != '<') end++;
    static const char tag[] = "telefonico: ";
    for (int i = t; i + 12 < end; i++) {
        int k = 0;
        while (tag[k] && page[i + k] == tag[k]) k++;
        if (!tag[k] && page[i + k] >= '1' && page[i + k] <= '9') { spam_lk_score = page[i + k] - '0'; spam_lk_state = 2; break; }
    }
    spam_lk_city[0] = 0;
    for (int i = t; i + 4 < end && spam_lk_state == 2; i++) {
        if (page[i] == ' ' && page[i + 1] == 'd' && page[i + 2] == 'a' && page[i + 3] == ' ') {
            int k = 0, j = i + 4;
            while (j < end && page[j] != '|' && k < (int)sizeof(spam_lk_city) - 1) {
                unsigned char c = (unsigned char)page[j++];
                if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
                if (c >= 32 && c < 127) spam_lk_city[k++] = (char)c;
            }
            while (k > 0 && spam_lk_city[k - 1] == ' ') k--;
            spam_lk_city[k] = 0;
            break;
        }
    }
}

/* Called every UI frame: block listed callers, look up unknown ones. */
static void spam_tick(void) {
    if (spam_lk_pid > 0) {
        int st = 0;
        if (sc4(114, spam_lk_pid, (long)&st, 1, 0) == spam_lk_pid) { spam_lk_pid = -1; spam_lookup_parse(); }
    }
    if (!md_ringing || md_call_answered || !md_caller_id[0]) return;
    if (spam_find(md_caller_id) >= 0) {
        md_hangup();                       /* reject */
        if (p_calls_missed_cnt < 12) p_calls_missed_cnt++;
        for (int i = p_calls_missed_cnt - 1; i > 0; i--) p_calls_missed[i] = p_calls_missed[i - 1];
        p_strcpy(p_calls_missed[0].name, "SPAM BLOCCATO", sizeof(p_calls_missed[0].name));
        p_strcpy(p_calls_missed[0].num, md_caller_id, sizeof(p_calls_missed[0].num));
        p_fmt_now(p_calls_missed[0].time);
        p_save_calls_and_sms();
        spam_blocked++;
        md_caller_id[0] = 0;
        return;
    }
    if (p_screen == PS_INCOMING && !p_str_eq(p_call_num, md_caller_id)) {
        /* +CLIP arrived after RING: show who it is */
        const char *cname = p_contact_find_by_num(md_caller_id);
        p_strcpy(p_call_name, cname[0] ? cname : "CHIAMATA IN ARRIVO", sizeof(p_call_name));
        p_strcpy(p_call_num, md_caller_id, sizeof(p_call_num));
    }
    if (!p_contact_find_by_num(md_caller_id)[0]) spam_lookup_start(md_caller_id);
}

/* Line under the number on the incoming screen. */
static void spam_draw_lookup(int x, int y) {
    if (!p_str_eq(spam_lk_num, p_call_num) || !p_call_num[0] || p_contact_find_by_num(p_call_num)[0]) return;
    if (spam_lk_state == 1) { draw_text(frame_buf, x, y, "CONTROLLO NUMERO...", 2, 210, 225, 245, 240); return; }
    if (spam_lk_state != 2) return;
    char line[48];
    int q = 0;
    const char *t = spam_lk_score >= 7 ? "! POSSIBILE SPAM " : (spam_lk_score <= 3 ? "AFFIDABILE " : "TELLOWS ");
    while (*t) line[q++] = *t++;
    line[q++] = (char)('0' + spam_lk_score); line[q++] = '/'; line[q++] = '9';
    if (spam_lk_city[0] && spam_lk_score < 7) {
        line[q++] = ' ';
        for (int k = 0; spam_lk_city[k] && q < 46; k++) line[q++] = spam_lk_city[k];
    }
    line[q] = 0;
    if (spam_lk_score >= 7) draw_text(frame_buf, x, y, line, 3, 255, 90, 90, 255);
    else if (spam_lk_score <= 3) draw_text(frame_buf, x, y, line, 3, 110, 240, 150, 255);
    else draw_text(frame_buf, x, y, line, 3, 255, 220, 120, 255);
}

/* ---- list screen ---- */
static int spam_visible(int i) {
    if (!spam_filter[0]) return 1;
    return p_ci_contains(spam_num[i], spam_filter) || p_num_eq(spam_num[i], spam_filter);
}

static int spam_vis_map(int *map) {
    int n = 0;
    for (int i = 0; i < spam_cnt; i++) if (spam_visible(i)) map[n++] = i;
    return n;
}

static int spam_filter_count(const char *q) {
    if (!q || !q[0]) return 0;
    int n = 0;
    for (int i = 0; i < spam_cnt; i++) if (p_ci_contains(spam_num[i], q) || p_num_eq(spam_num[i], q)) n++;
    return n;
}

static void spam_open(const char *filter, int from) {
    p_strcpy(spam_filter, filter ? filter : "", sizeof(spam_filter));
    spam_return_screen = from;
    spam_sel = 0;
    p_screen = PS_SPAM;
}

static void p_render_spam(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int map[SPAM_MAX];
    int n = spam_vis_map(map);
    if (spam_sel >= n) spam_sel = n > 0 ? n - 1 : 0;
    p_draw_chrome("NUMERI SPAM", n ? "RIMUOVI" : "", "INDIETRO", tick);
    /* online check toggle */
    fill_rect(frame_buf, 28, 132, PW - 56, 84, th->title_r, th->title_g, th->title_b, 230);
    draw_border(frame_buf, 28, 132, PW - 56, 84, 2, th->acc_r, th->acc_g, th->acc_b, 230);
    draw_text(frame_buf, 48, 146, "CONTROLLO ONLINE (TELLOWS)", 2, th->txt_r, th->txt_g, th->txt_b, 255);
    draw_text(frame_buf, 48, 180, spam_online ? "ATTIVO: TOCCA PER SPEGNERE" : "SPENTO: TOCCA PER ATTIVARE", 2,
              spam_online ? 120 : 255, spam_online ? 240 : 140, spam_online ? 160 : 140, 255);
    char info[48];
    int q = 0;
    const char *t = spam_filter[0] ? "RICERCA: " : "BLOCCATE OGGI: ";
    while (*t) info[q++] = *t++;
    if (spam_filter[0]) for (int k = 0; spam_filter[k] && q < 40; k++) info[q++] = spam_filter[k];
    else { int b = spam_blocked > 99 ? 99 : spam_blocked; if (b >= 10) info[q++] = (char)('0' + b / 10); info[q++] = (char)('0' + b % 10); }
    info[q] = 0;
    draw_text(frame_buf, 40, 232, info, 2, th->acc_r, th->acc_g, th->acc_b, 240);
    if (!n) {
        fill_rect(frame_buf, 28, 280, PW - 56, 110, th->title_r, th->title_g, th->title_b, 185);
        draw_text(frame_buf, 80, 322, spam_filter[0] ? "NESSUN NUMERO SPAM TROVATO" : "LISTA SPAM VUOTA", 3,
                  th->t_fg_r, th->t_fg_g, th->t_fg_b, 255);
        return;
    }
    int start = spam_sel > 7 ? spam_sel - 7 : 0;
    for (int vi = 0; vi < 8 && start + vi < n; vi++) {
        int idx = start + vi, y = 270 + vi * 104;
        int sel = idx == spam_sel;
        fill_rect(frame_buf, 28, y, PW - 56, 92, sel ? th->hi_r : th->title_r, sel ? th->hi_g : th->title_g,
                  sel ? th->hi_b : th->title_b, sel ? 240 : 175);
        draw_border(frame_buf, 28, y, PW - 56, 92, sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 50, y + 30, spam_num[map[idx]], 3, sel ? th->hi_fg_r : th->txt_r,
                  sel ? th->hi_fg_g : th->txt_g, sel ? th->hi_fg_b : th->txt_b, 255);
        fill_rect(frame_buf, PW - 196, y + 18, 154, 56, 175, 48, 52, 235);
        draw_text(frame_buf, PW - 182, y + 36, "RIMUOVI", 2, 255, 255, 255, 255);
    }
}

static void spam_remove_visible(int vis) {
    int map[SPAM_MAX];
    int n = spam_vis_map(map);
    if (vis < 0 || vis >= n) return;
    spam_remove(map[vis]);
    audio_play_xmb_back();
}

static void p_spam_touch(int tx, int ty) {
    if (ty >= 132 && ty < 216) { spam_online = !spam_online; spam_save(); audio_play_xmb_click(); return; }
    int map[SPAM_MAX];
    int n = spam_vis_map(map);
    int start = spam_sel > 7 ? spam_sel - 7 : 0;
    if (ty >= 270) {
        int vi = (ty - 270) / 104;
        if (vi >= 0 && vi < 8 && start + vi < n) {
            spam_sel = start + vi;
            if (tx >= PW - 196) spam_remove_visible(spam_sel);
            else audio_play_xmb_click();
        }
    }
}

static void p_spam_key(int pin) {
    int map[SPAM_MAX];
    int n = spam_vis_map(map);
    if (pin == 92 || pin == 6) { p_screen = spam_return_screen; audio_play_xmb_back(); }
    else if (pin == 82 && spam_sel + 1 < n) { spam_sel++; audio_play_xmb_click(); }
    else if (pin == 114 && spam_sel > 0) { spam_sel--; audio_play_xmb_click(); }
    else if (pin == 167) spam_remove_visible(spam_sel);
    else if (pin == 74) { spam_online = !spam_online; spam_save(); audio_play_xmb_click(); }
}

#endif
