/* Game list order and options kept on /persist, as on the PSP:
 *  - the games played last come first (or plain A-Z order), chosen from the
 *    TRIANGLE menu of a game;
 *  - "GIOCO IN RETE" (PPSSPP ad hoc) mode: off, local network or internet.
 * Included from xmb_fb.c after the file list arrays. */
#ifndef GAME_LIBRARY_H
#define GAME_LIBRARY_H

#define GL_RECENT_FILE "/persist/games/recent"
#define GL_PREFS_FILE  "/persist/games/prefs"
#define GL_RECENT_MAX  32

enum { GL_SORT_RECENT, GL_SORT_TITLE, GL_SORT_MODES };
enum { GL_NET_OFF, GL_NET_LOCAL, GL_NET_INTERNET, GL_NET_MODES };
static const char *const gl_sort_names[GL_SORT_MODES] = { "ULTIMI GIOCATI", "ALFABETICO" };
static const char *const gl_net_names[GL_NET_MODES] = { "SPENTO", "RETE LOCALE (WI-FI)", "INTERNET" };

static int gl_sort_mode = GL_SORT_RECENT, gl_net_mode = GL_NET_OFF, gl_loaded;
static char gl_recent[GL_RECENT_MAX][128];
static int gl_recent_cnt;

static int gl_read(const char *path, char *buf, int cap) {
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) { buf[0] = 0; return 0; }
    int n = 0;
    for (long r; n < cap - 1 && (r = sc3(3, fd, (long)(buf + n), cap - 1 - n)) > 0;) n += (int)r;
    sc1(6, fd);
    buf[n] = 0;
    return n;
}

static void gl_load(void) {
    if (gl_loaded) return;
    gl_loaded = 1;
    char b[16];
    if (gl_read(GL_PREFS_FILE, b, sizeof(b)) >= 2) {
        if (b[0] >= '0' && b[0] < '0' + GL_SORT_MODES) gl_sort_mode = b[0] - '0';
        if (b[1] >= '0' && b[1] < '0' + GL_NET_MODES) gl_net_mode = b[1] - '0';
    }
    static char r[GL_RECENT_MAX * 130];
    int n = gl_read(GL_RECENT_FILE, r, sizeof(r)), i = 0;
    gl_recent_cnt = 0;
    while (i < n && gl_recent_cnt < GL_RECENT_MAX) {
        int k = 0;
        while (i < n && r[i] != '\n') { if (k < 127) gl_recent[gl_recent_cnt][k++] = r[i]; i++; }
        i++;
        gl_recent[gl_recent_cnt][k] = 0;
        if (k) gl_recent_cnt++;
    }
}

static void gl_save_prefs(void) {
    char b[4] = { (char)('0' + gl_sort_mode), (char)('0' + gl_net_mode), '\n', 0 };
    sc3(39, (long)"/persist/games", 0755, 0);
    write_file_str(GL_PREFS_FILE, b);
}

/* A game was started: move it to the top of the recent list. */
static void gl_touch_recent(const char *path) {
    gl_load();
    int at = gl_recent_cnt < GL_RECENT_MAX ? gl_recent_cnt : GL_RECENT_MAX - 1;
    for (int i = 0; i < gl_recent_cnt; i++) if (p_str_eq(gl_recent[i], path)) { at = i; break; }
    if (at == gl_recent_cnt) gl_recent_cnt++;
    for (int i = at; i > 0; i--) {
        int k = 0; while ((gl_recent[i][k] = gl_recent[i - 1][k])) k++;
    }
    int k = 0; while (path[k] && k < 127) { gl_recent[0][k] = path[k]; k++; }
    gl_recent[0][k] = 0;
    static char out[GL_RECENT_MAX * 130];
    int o = 0;
    for (int i = 0; i < gl_recent_cnt; i++) {
        for (int j = 0; gl_recent[i][j] && o < (int)sizeof(out) - 2; j++) out[o++] = gl_recent[i][j];
        out[o++] = '\n';
    }
    out[o] = 0;
    sc3(39, (long)"/persist/games", 0755, 0);
    write_file_str(GL_RECENT_FILE, out);
}

static int gl_recent_rank(const char *path) {
    for (int i = 0; i < gl_recent_cnt; i++) if (p_str_eq(gl_recent[i], path)) return i;
    return GL_RECENT_MAX;
}

static int gl_cmp_name(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x) return x - y;
    }
}

/* Orders file_list/file_paths in place (insertion sort, at most MAX_FILES). */
static void gl_sort_files(void) {
    gl_load();
    static int rank[MAX_FILES];
    for (int i = 0; i < file_count; i++)
        rank[i] = gl_sort_mode == GL_SORT_RECENT ? gl_recent_rank(file_paths[i]) : 0;
    for (int i = 1; i < file_count; i++) {
        for (int j = i; j > 0; j--) {
            int c = rank[j - 1] - rank[j];
            if (!c) c = gl_cmp_name(file_list[j - 1], file_list[j]);
            if (c <= 0) break;
            int t = rank[j]; rank[j] = rank[j - 1]; rank[j - 1] = t;
            char tmp[128];
            int k;
            for (k = 0; (tmp[k] = file_list[j][k]); k++) {}
            for (k = 0; (file_list[j][k] = file_list[j - 1][k]); k++) {}
            for (k = 0; (file_list[j - 1][k] = tmp[k]); k++) {}
            for (k = 0; (tmp[k] = file_paths[j][k]); k++) {}
            for (k = 0; (file_paths[j][k] = file_paths[j - 1][k]); k++) {}
            for (k = 0; (file_paths[j - 1][k] = tmp[k]); k++) {}
        }
    }
}

#endif
