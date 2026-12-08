/* WhatsApp notifications (apps/whatsapp).
 *
 * While the phone is on and the account is linked, init starts
 * "/system/bin/psp_whatsapp --bg" every WA_BG_INTERVAL ms. That is the
 * client's own background check (is_bg_poll): it connects, stores the new
 * messages and writes /persist/apps/whatsapp/notify.txt:
 *     <unread> <alert>
 *     <count>\t<chat name>\t<last message>     (up to 3 chats)
 * A new message makes the WhatsApp icon blink in the phone and XMB status
 * bars until WhatsApp is opened. With opt_wa_widget the phone home screen
 * shows a widget with the chats, and the XMB a small one.
 */
#define WA_DIR          "/persist/apps/whatsapp"
#define WA_SESSION      WA_DIR "/D/Z1010/WA_SESS.DAT"
#define WA_NOTIFY_FILE  WA_DIR "/notify.txt"
#define WA_BG_BIN       "/system/bin/psp_whatsapp"
#define WA_BG_INTERVAL  120000u
#define WA_BG_MAX_MS    90000u

static int opt_wa_widget;          /* 0 = icon only, 1 = icon + widgets (cfg) */
static long wa_bg_pid;
static unsigned wa_bg_started, wa_next_check = 30000u;
static int wa_unread, wa_blink, wa_notify_event;
static int wa_rows_n;
static int wa_rows_cnt[3];
static char wa_rows_name[3][28], wa_rows_text[3][44];

static int wa_linked(void) { return sc3(33 /* access */, (long)WA_SESSION, 0, 0) == 0; }

static void wa_notify_read(int from_bg) {
    static char b[600];
    int fd = (int)sc3(5, (long)WA_NOTIFY_FILE, 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)b, sizeof(b) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    b[n] = 0;
    const char *p = b;
    int unread = 0, alert = 0;
    while (*p >= '0' && *p <= '9') unread = unread * 10 + (*p++ - '0');
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9') alert = alert * 10 + (*p++ - '0');
    while (*p && *p != '\n') p++;
    if (*p) p++;
    wa_rows_n = 0;
    while (*p && wa_rows_n < 3) {
        int c = 0;
        while (*p >= '0' && *p <= '9') c = c * 10 + (*p++ - '0');
        if (*p == '\t') p++;
        int k = 0;
        while (*p && *p != '\t' && *p != '\n') {
            if (k < 27) wa_rows_name[wa_rows_n][k++] = *p;
            p++;
        }
        wa_rows_name[wa_rows_n][k] = 0;
        if (*p == '\t') p++;
        k = 0;
        while (*p && *p != '\n') {
            if (k < 43) wa_rows_text[wa_rows_n][k++] = *p;
            p++;
        }
        wa_rows_text[wa_rows_n][k] = 0;
        if (*p) p++;
        wa_rows_cnt[wa_rows_n++] = c;
    }
    int more = unread > wa_unread;
    wa_unread = unread;
    if (!unread) wa_blink = 0;
    else if (from_bg && alert && more) { wa_blink = 1; wa_notify_event = 1; }
}

static void wa_bg_stop(void) {
    if (wa_bg_pid <= 0) return;
    sc2(37 /* kill */, wa_bg_pid, 9);
    int st;
    sc4(114 /* wait4 */, wa_bg_pid, (long)&st, 0, 0);
    wa_bg_pid = 0;
}

/* allowed: not in a call, not in an app. */
static void wa_notify_poll(unsigned now, int allowed) {
    if (wa_bg_pid > 0) {
        int st;
        long r = sc4(114, wa_bg_pid, (long)&st, 1 /* WNOHANG */, 0);
        if (r == wa_bg_pid || r < 0) { wa_bg_pid = 0; wa_notify_read(1); }
        else if (now - wa_bg_started > WA_BG_MAX_MS) wa_bg_stop();
        return;
    }
    if (!allowed || (int)(now - wa_next_check) < 0) return;
    wa_next_check = now + WA_BG_INTERVAL;
    if (!wa_linked() || sc3(33, (long)WA_BG_BIN, 1, 0) != 0) return;
    long pid = sc1(2, 0);  /* fork */
    if (pid == 0) {
        int nul = (int)sc3(5, (long)"/dev/null", 2, 0);
        if (nul >= 0) { sc3(63, nul, 0, 0); sc3(63, nul, 1, 0); sc3(63, nul, 2, 0); }
        static char *const argv[] = { "psp_whatsapp", "--bg", 0 };
        static char *const envp[] = { "PATH=/bin:/sbin:/system/bin", "LD_LIBRARY_PATH=/system/lib",
                                      "HOME=/", "TZ=CET-1CEST,M3.5.0,M10.5.0/3", 0 };
        sc3(11, (long)WA_BG_BIN, (long)argv, (long)envp);
        sc1(1, 127);
    }
    if (pid > 0) { wa_bg_pid = pid; wa_bg_started = now; }
}

/* Package to open: memory card first (a newer copy), then the firmware one. */
static const char *wa_package(void) {
    static const char *const pk[] = {
        "/mnt/sdcard/PSP/GAME/WHATSAPP.PBPX", "/mnt/internal/PSP/GAME/WHATSAPP.PBPX",
        "/system/share/games/WHATSAPP.PBPX",
    };
    for (unsigned i = 0; i < sizeof(pk) / sizeof(pk[0]); i++)
        if (sc3(33, (long)pk[i], 0, 0) == 0) return pk[i];
    return pk[2];
}

static void launch_game_file(const char *path);
static void wa_open(void) {
    wa_bg_stop();
    wa_blink = 0;
    launch_game_file(wa_package());
}

/* Called after any native app: WhatsApp rewrites notify.txt when it exits. */
static void wa_after_app(const char *path) {
    int k = 0;
    while (path[k]) k++;
    if (k >= 13 && p_strend_ci(path, "WHATSAPP.PBPX")) { wa_blink = 0; wa_notify_read(0); }
    wa_next_check = now_ms() + WA_BG_INTERVAL;
}

/* Status-bar icon: green bubble and the unread count; blinks while new. */
static void wa_draw_icon(uint16_t *dst, int x, int y, int tick) {
    if (!wa_unread && !wa_blink) return;
    int on = !wa_blink || ((tick / 12) & 1);
    int a = on ? 255 : 90;
    fill_rect(dst, x, y, 34, 26, 37, 211, 102, a);
    fill_rect(dst, x + 7, y + 6, 20, 11, 255, 255, 255, a);
    fill_rect(dst, x + 9, y + 17, 5, 4, 255, 255, 255, a);
    char c[3] = { (char)('0' + (wa_unread > 9 ? 9 : wa_unread)), wa_unread > 9 ? '+' : 0, 0 };
    draw_text(dst, x + 40, y + 4, c, 2, 120, 255, 160, a);
}

static const char *wa_title_line(void) {
    static char t[40];
    if (!wa_unread) return "NESSUN NUOVO MESSAGGIO";
    int n = wa_unread > 99 ? 99 : wa_unread, k = 0;
    if (n >= 10) t[k++] = (char)('0' + n / 10);
    t[k++] = (char)('0' + n % 10);
    const char *s = n == 1 ? " MESSAGGIO NUOVO" : " MESSAGGI NUOVI";
    while (*s) t[k++] = *s++;
    t[k] = 0;
    return t;
}

static void wa_upper(char *d, const char *s, int max) {
    int k = 0;
    for (; s[k] && k < max - 1; k++) {
        unsigned char c = (unsigned char)s[k];
        d[k] = (char)(c >= 'a' && c <= 'z' ? c - 32 : (c < 32 || c > 126) ? '?' : c);
    }
    d[k] = 0;
}

/* Phone home widget (portrait). Returns its height (0 if hidden). */
#define WA_WIDGET_Y 520
static int wa_widget_h(void) {
    if (!opt_wa_widget || !wa_linked()) return 0;
    return wa_rows_n ? 84 + wa_rows_n * 64 : 84;
}
static void wa_draw_widget_phone(uint16_t *dst, int tick) {
    int h = wa_widget_h();
    if (!h) return;
    int x = 40, y = WA_WIDGET_Y, w = 640;
    fill_rect(dst, x, y, w, h, 12, 28, 30, 215);
    draw_border(dst, x, y, w, h, 2, 37, 211, 102, 235);
    fill_rect(dst, x, y, w, 64, 7, 94, 84, 235);
    int on = !wa_blink || ((tick / 12) & 1);
    fill_rect(dst, x + 16, y + 16, 34, 30, 37, 211, 102, on ? 255 : 120);
    fill_rect(dst, x + 23, y + 23, 20, 12, 255, 255, 255, 255);
    draw_text(dst, x + 64, y + 14, "WHATSAPP", 2, 255, 255, 255, 255);
    draw_text(dst, x + 64, y + 38, wa_title_line(), 2, 190, 255, 210, 255);
    for (int i = 0; i < wa_rows_n; i++) {
        int ry = y + 76 + i * 64;
        char nm[28], tx[44];
        wa_upper(nm, wa_rows_name[i], 22);
        wa_upper(tx, wa_rows_text[i], 40);
        draw_text(dst, x + 20, ry + 4, nm, 2, 255, 255, 255, 255);
        if (wa_rows_cnt[i] > 0) {
            char c[4] = { (char)('0' + (wa_rows_cnt[i] > 9 ? 9 : wa_rows_cnt[i])), 0 };
            fill_rect(dst, x + w - 60, ry, 40, 26, 37, 211, 102, 255);
            draw_text(dst, x + w - 46, ry + 5, c, 2, 255, 255, 255, 255);
        }
        draw_text(dst, x + 20, ry + 32, tx, 2, 180, 200, 205, 255);
    }
}

/* XMB mini widget (landscape, bottom left). */
#define WA_XW_X 16
#define WA_XW_Y 520
#define WA_XW_W 330
#define WA_XW_H 96
static int sub_open;
static int wa_xmb_widget_on(void) { return opt_wa_widget && !sub_open && wa_linked(); }
static void wa_draw_widget_xmb(uint16_t *dst, int tick) {
    if (!wa_xmb_widget_on()) return;
    int x = WA_XW_X, y = WA_XW_Y;
    fill_rect(dst, x, y, WA_XW_W, WA_XW_H, 10, 30, 32, 190);
    draw_border(dst, x, y, WA_XW_W, WA_XW_H, 2, 37, 211, 102, 220);
    int on = !wa_blink || ((tick / 12) & 1);
    fill_rect(dst, x + 12, y + 14, 30, 26, 37, 211, 102, on ? 255 : 110);
    fill_rect(dst, x + 18, y + 20, 18, 10, 255, 255, 255, 255);
    draw_text(dst, x + 54, y + 12, wa_title_line(), 2, 210, 255, 220, 255);
    if (wa_rows_n) {
        char l[40], nm[20], tx[40];
        wa_upper(nm, wa_rows_name[0], 14);
        wa_upper(tx, wa_rows_text[0], 30);
        int k = 0;
        for (const char *s = nm; *s && k < 10; s++) l[k++] = *s;
        l[k++] = ':'; l[k++] = ' ';
        for (const char *s = tx; *s && k < 24; s++) l[k++] = *s;
        l[k] = 0;
        draw_text(dst, x + 14, y + 56, l, 2, 235, 240, 245, 255);
    } else draw_text(dst, x + 14, y + 56, "TOCCA PER APRIRE", 2, 170, 190, 200, 230);
}
