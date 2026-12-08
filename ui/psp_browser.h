/*
 * psp_browser.h - Native HTTPS Web Browser for MUCH 78P01 PSP Phone OS
 *   - PS Vita-style floating touch + gamepad QWERTY keyboard (auto-opens on launch)
 *   - Real HTTPS/TLS 1.3 + HTTP/2 fetching via /system/bin/curl
 *   - Smart URL / DuckDuckGo Lite search bar
 *   - HTML parser with headings, wrapped text, entity decoding & clickable links
 *   - Back history stack + quick bookmarks
 *
 * Included from psp_phone_ui.h (uses portrait 720x1280 chrome, touch & gamepad).
 */
#ifndef PSP_BROWSER_H
#define PSP_BROWSER_H

#define BR_MAX_LINES  260
#define BR_LINE_LEN   86
#define BR_MAX_LINKS  96
#define BR_MAX_HIST   16
#define BR_HTML_CAP   (256 * 1024)

typedef struct {
    char text[BR_LINE_LEN];
    uint8_t kind;     /* 0 = body, 1 = heading, 2 = link */
    int16_t link_idx; /* >= 0 if kind == 2 */
} br_line_t;

static br_line_t br_lines[BR_MAX_LINES];
static int br_line_cnt = 0;
static char br_links[BR_MAX_LINKS][192];
static int br_link_cnt = 0;
static int br_scroll = 0;
static int br_sel_line = 0;

static char br_url[192] = "https://lite.duckduckgo.com/lite/";
static char br_title[64] = "BROWSER INTERNET";
static char br_status[48] = "PRONTO";
static unsigned br_wifi_started, br_wifi_last_scan;
static int br_wifi_waiting, br_wifi_page_pending;
static int br_origin_portrait, br_origin_screen;




static void br_request_wifi(void) {
    if (md_data_step == 7) return;   /* already online with the SIM */
    if (opt_airplane || !wifi_saved_cnt || wifi_state == WST_CONNECTED || br_wifi_waiting) return;
    if (!wifi_enabled) return;       /* switched off by the user: SIM only */
    else if (wifi_state == WST_FAILED && wifi_daemon_running()) wifi_state = WST_IDLE;
    br_wifi_started = now_ms();
    br_wifi_last_scan = br_wifi_started - 8000u;
    br_wifi_waiting = 1;
}

static char br_hist[BR_MAX_HIST][192];
static int  br_hist_cnt = 0;

static long br_fetch_pid = -1;
static unsigned br_fetch_start = 0;

/* PS Vita-style keyboard state */
static int  br_kbd_open = 1;
static int  br_kbd_layer = 0; /* 0=abc, 1=ABC, 2=123/sym */
static int  br_kbd_sel = 10;  /* 0..39 main keys, 40..47 quick/action row */
static char br_input[192] = "";

static uint8_t br_html_buf[BR_HTML_CAP];

static void br_web_stop(void);
static void br_return_to_origin(void) {
    br_web_stop();
    is_portrait = br_origin_portrait;
    p_screen = br_origin_portrait ? br_origin_screen : PS_HOME;
    sub_open = 0;
    br_kbd_open = 0;
    br_wifi_waiting = 0;
    br_wifi_page_pending = 0;
}

static void br_strcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int br_strlen(const char *s) { int n = 0; while (s && s[n]) n++; return n; }

static int br_ncaseeq(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (!ca || !cb) return ca == cb;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
    }
    return 1;
}

/* Resolve relative href against current br_url */
static void br_resolve_url(const char *base, const char *href, char *out, int cap) {
    if (!href || !href[0]) { out[0] = 0; return; }
    if (br_ncaseeq(href, "http://", 7) || br_ncaseeq(href, "https://", 8)) {
        br_strcpy(out, href, cap);
        return;
    }
    if (href[0] == '/' && href[1] == '/') {
        int o = 0;
        const char *p = "https:";
        while (*p && o < cap - 1) out[o++] = *p++;
        while (*href && o < cap - 1) out[o++] = *href++;
        out[o] = 0;
        return;
    }
    /* Extract scheme://host from base */
    int host_end = 0;
    int slashes = 0;
    for (int i = 0; base[i]; i++) {
        if (base[i] == '/') {
            slashes++;
            if (slashes == 3) { host_end = i; break; }
        }
    }
    if (slashes < 3) host_end = br_strlen(base);

    int o = 0;
    if (href[0] == '/') {
        for (int i = 0; i < host_end && o < cap - 1; i++) out[o++] = base[i];
        for (int i = 0; href[i] && o < cap - 1; i++) out[o++] = href[i];
        out[o] = 0;
    } else {
        int last_sl = host_end;
        for (int i = host_end; base[i] && base[i] != '?' && base[i] != '#'; i++)
            if (base[i] == '/') last_sl = i;
        for (int i = 0; i <= last_sl && base[i] && o < cap - 1; i++) out[o++] = base[i];
        if (o > 0 && out[o - 1] != '/' && o < cap - 1) out[o++] = '/';
        for (int i = 0; href[i] && o < cap - 1; i++) out[o++] = href[i];
        out[o] = 0;
    }
}

static void br_add_line(const char *txt, int len, uint8_t kind, int16_t lidx) {
    while (len > 0 && txt[0] == ' ') { txt++; len--; }
    while (len > 0 && txt[len - 1] == ' ') len--;
    if (len <= 0 || br_line_cnt >= BR_MAX_LINES) return;
    br_line_t *l = &br_lines[br_line_cnt++];
    int n = len < BR_LINE_LEN - 1 ? len : BR_LINE_LEN - 1;
    for (int i = 0; i < n; i++) l->text[i] = txt[i];
    l->text[n] = 0;
    l->kind = kind;
    l->link_idx = lidx;
}

static void br_load_bookmarks(void) {
    br_line_cnt = 0;
    br_link_cnt = 0;
    br_scroll = 0;
    br_sel_line = 0;
    br_strcpy(br_title, "PAGINA INIZIALE PSP", sizeof(br_title));
    br_add_line("PREFERITI RAPIDI (TOCCA O PREMI X):", 35, 1, -1);

    static const char *const names[5] = {
        "WIKIPEDIA ITALIA",
        "DUCKDUCKGO LITE (RICERCA)",
        "ANSA NOTIZIE",
        "HACKER NEWS",
        "EXAMPLE.COM (TEST HTTPS)"
    };
    static const char *const urls[5] = {
        "https://it.m.wikipedia.org/wiki/Pagina_principale",
        "https://lite.duckduckgo.com/lite/",
        "https://www.ansa.it/",
        "https://news.ycombinator.com/",
        "https://example.com/"
    };
    for (int i = 0; i < 5; i++) {
        br_strcpy(br_links[br_link_cnt], urls[i], sizeof(br_links[0]));
        br_add_line(names[i], br_strlen(names[i]), 2, (int16_t)br_link_cnt);
        br_link_cnt++;
    }
    br_add_line("SCRIVI UN INDIRIZZO O UNA RICERCA", 33, 0, -1);
    br_add_line("CON LA TASTIERA PS VITA QUI SOTTO.", 34, 0, -1);
}

/* Decode basic HTML entities into ASCII for our bitmap font */
static char br_decode_entity(const char *s, int *adv) {
    if (br_ncaseeq(s, "&amp;", 5))   { *adv = 5; return '&'; }
    if (br_ncaseeq(s, "&lt;", 4))    { *adv = 4; return '<'; }
    if (br_ncaseeq(s, "&gt;", 4))    { *adv = 4; return '>'; }
    if (br_ncaseeq(s, "&quot;", 6))  { *adv = 6; return '"'; }
    if (br_ncaseeq(s, "&#39;", 5) || br_ncaseeq(s, "&apos;", 6)) { *adv = s[1]=='#' ? 5 : 6; return '\''; }
    if (br_ncaseeq(s, "&nbsp;", 6))  { *adv = 6; return ' '; }
    if (br_ncaseeq(s, "&agrave;", 8)){ *adv = 8; return 'A'; }
    if (br_ncaseeq(s, "&egrave;", 8) || br_ncaseeq(s, "&eacute;", 8)) { *adv = 8; return 'E'; }
    if (br_ncaseeq(s, "&igrave;", 8)){ *adv = 8; return 'I'; }
    if (br_ncaseeq(s, "&ograve;", 8)){ *adv = 8; return 'O'; }
    if (br_ncaseeq(s, "&ugrave;", 8)){ *adv = 8; return 'U'; }
    /* Skip unknown entity up to ';' */
    for (int i = 1; i < 10 && s[i]; i++) {
        if (s[i] == ';') { *adv = i + 1; return ' '; }
    }
    *adv = 1;
    return '&';
}

static void br_parse_html(const char *html, int hlen) {
    br_line_cnt = 0;
    br_link_cnt = 0;
    br_scroll = 0;
    br_sel_line = 0;
    br_title[0] = 0;

    char cur[BR_LINE_LEN];
    int clen = 0;
    uint8_t cur_kind = 0;
    int16_t cur_link = -1;
    int in_skip = 0, in_title = 0;
    int tlen = 0;
    const int wrap = is_portrait ? 46 : 78;

    for (int i = 0; i < hlen && br_line_cnt < BR_MAX_LINES; ) {
        if (html[i] == '<') {
            /* Find end of tag */
            int j = i + 1;
            while (j < hlen && html[j] != '>') j++;
            const char *tag = html + i + 1;
            int tag_len = j - (i + 1);

            if (br_ncaseeq(tag, "script", 6) || br_ncaseeq(tag, "style", 5) ||
                br_ncaseeq(tag, "noscript", 8) || br_ncaseeq(tag, "svg", 3)) {
                in_skip = 1;
            } else if (br_ncaseeq(tag, "/script", 7) || br_ncaseeq(tag, "/style", 6) ||
                       br_ncaseeq(tag, "/noscript", 9) || br_ncaseeq(tag, "/svg", 4)) {
                in_skip = 0;
            } else if (!in_skip) {
                if (br_ncaseeq(tag, "title", 5)) {
                    in_title = 1; tlen = 0;
                } else if (br_ncaseeq(tag, "/title", 6)) {
                    in_title = 0; br_title[tlen] = 0;
                } else if ((tag[0]=='h'||tag[0]=='H') && tag[1]>='1' && tag[1]<='3') {
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                    cur_kind = 1; cur_link = -1;
                } else if (tag[0]=='/' && (tag[1]=='h'||tag[1]=='H') && tag[2]>='1' && tag[2]<='3') {
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                    cur_kind = 0;
                } else if (br_ncaseeq(tag, "p", 1) && (tag_len == 1 || tag[1]==' ')) {
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                } else if (br_ncaseeq(tag, "/p", 2) || br_ncaseeq(tag, "br", 2) ||
                           br_ncaseeq(tag, "/div", 4) || br_ncaseeq(tag, "/tr", 3) ||
                           br_ncaseeq(tag, "li", 2) || br_ncaseeq(tag, "/li", 3)) {
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                } else if ((tag[0]=='a'||tag[0]=='A') && tag[1]==' ') {
                    /* Extract href="..." */
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                    if (br_link_cnt < BR_MAX_LINKS) {
                        for (int k = 2; k + 6 < tag_len; k++) {
                            if (br_ncaseeq(tag + k, "href=", 5)) {
                                char q = tag[k + 5];
                                int s0 = k + 5 + ((q == '"' || q == '\'') ? 1 : 0);
                                char href[192];
                                int hn = 0;
                                while (s0 + hn < tag_len && hn < 191) {
                                    char c = tag[s0 + hn];
                                    if ((q == '"' || q == '\'') ? (c == q) : (c == ' ' || c == '>')) break;
                                    href[hn++] = c;
                                }
                                href[hn] = 0;
                                if (hn > 0 && href[0] != '#' && !br_ncaseeq(href, "javascript:", 11)) {
                                    br_resolve_url(br_url, href, br_links[br_link_cnt], sizeof(br_links[0]));
                                    cur_link = (int16_t)br_link_cnt++;
                                    cur_kind = 2;
                                }
                                break;
                            }
                        }
                    }
                } else if (br_ncaseeq(tag, "/a", 2)) {
                    if (clen) { br_add_line(cur, clen, cur_kind, cur_link); clen = 0; }
                    cur_kind = 0; cur_link = -1;
                }
            }
            i = (j < hlen) ? (j + 1) : hlen;
            continue;
        }
        if (in_skip) { i++; continue; }

        char c = html[i];
        int adv = 1;
        if (c == '&') c = br_decode_entity(html + i, &adv);
        else if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        else if ((unsigned char)c >= 128) c = ' ';
        i += adv;

        if (c >= 'a' && c <= 'z') c -= 32; /* uppercase for crisp bitmap font */
        if (in_title) {
            if (tlen < (int)sizeof(br_title) - 1 && !(c == ' ' && tlen == 0))
                br_title[tlen++] = c;
            continue;
        }
        if (c == ' ' && (clen == 0 || cur[clen - 1] == ' ')) continue;
        if (c >= 32 && c < 127) {
            cur[clen++] = c;
            if (clen >= (cur_kind == 1 ? 34 : wrap)) {
                br_add_line(cur, clen, cur_kind, cur_link);
                clen = 0;
            }
        }
    }
    if (clen) br_add_line(cur, clen, cur_kind, cur_link);
    if (!br_title[0]) br_strcpy(br_title, br_url, sizeof(br_title));
    if (br_line_cnt == 0) br_add_line("PAGINA VUOTA O NON LEGGIBILE.", 29, 0, -1);
}

/* ---- Virtual /dev/uinput touchscreen bridge (FT5336 I2C -> Wayland/Cage) ---- */
static int br_uinput_touch_create(void) {
    int fd = (int)sc3(5, (long)"/dev/uinput", 2 | 04000 /* O_RDWR|O_NONBLOCK */, 0);
    if (fd < 0) return -1;
    sc3(54, fd, 0x40045564u /* UI_SET_EVBIT */, 1 /* EV_KEY */);
    sc3(54, fd, 0x40045564u /* UI_SET_EVBIT */, 3 /* EV_ABS */);
    sc3(54, fd, 0x40045565u /* UI_SET_KEYBIT */, 0x14a /* BTN_TOUCH */);
    sc3(54, fd, 0x40045567u /* UI_SET_ABSBIT */, 0 /* ABS_X */);
    sc3(54, fd, 0x40045567u /* UI_SET_ABSBIT */, 1 /* ABS_Y */);
    sc3(54, fd, 0x4004556eu /* UI_SET_PROPBIT */, 1 /* INPUT_PROP_DIRECT */);
    struct {
        char name[80];
        uint16_t bustype, vendor, product, version;
        uint32_t ff_max;
        int32_t absmax[64], absmin[64], absfuzz[64], absflat[64];
    } udev;
    for (unsigned i = 0; i < sizeof(udev); i++) ((uint8_t *)&udev)[i] = 0;
    const char *nm = "78P01 FT5336 Touch";
    for (int i = 0; nm[i]; i++) udev.name[i] = nm[i];
    udev.bustype = 0x18; udev.vendor = 0x7801; udev.product = 0x5336; udev.version = 1;
    udev.absmax[0] = PW - 1;
    udev.absmax[1] = PH - 1;
    sc3(4, fd, (long)&udev, sizeof(udev));
    sc3(54, fd, 0x5501u /* UI_DEV_CREATE */, 0);
    return fd;
}

static void br_uinput_emit(int fd, uint16_t type, uint16_t code, int32_t val) {
    struct { long sec, usec; uint16_t type, code; int32_t value; } ev = { 0, 0, type, code, val };
    sc3(4, fd, (long)&ev, sizeof(ev));
}

static int br_launch_webkit(const char *url) {
    const char *app = "/system/bin/psp_webkit";
    int tfd = (int)sc3(5, (long)app, 0, 0);
    if (tfd < 0) return 0;
    sc1(6, tfd);

    int ufd = br_uinput_touch_create();
    if (ufd >= 0) sleep_ms(80);
    /* Launch Xorg (fbdev /dev/fb0) + WebKitGTK 4.1 in its own session/process group */
    long pid = sc1(2, 0);
    if (pid == 0) {
        sc1(66, 0); /* __NR_setsid: Xorg + psp_webkit + WebKit helpers share PGID = pid */
        const char *argv[] = {
            "/bin/busybox", "sh", "/system/bin/psp_webkit_launch.sh",
            url ? url : "", is_portrait ? "0" : "1",
            "browser", (const char *)0
        };
        const char *envp[] = {
            "PATH=/system/bin:/bin:/sbin:/usr/bin",
            "LD_LIBRARY_PATH=/system/lib",
            "HOME=/persist",
            (const char *)0
        };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid < 0) {
        if (ufd >= 0) { sc3(54, ufd, 0x5502u, 0); sc1(6, ufd); }
        return 0;
    }

    int prev_t = 0, home_prev = 1, status = 0, ticks = 0;
    for (;;) {
        if (sc4(114, pid, (long)&status, 1 /* WNOHANG */, 0) == pid) break;
        if ((++ticks & 63) == 0) wdt_disarm_and_kick();

        /* Forward FT5336 I2C touch to /dev/uinput for Xorg/WebKitGTK */
        if (ufd >= 0) {
            int tx = 0, ty = 0;
            int t = ft5336_read(&tx, &ty);
            if (t) {
                br_uinput_emit(ufd, 3, 0, tx);
                br_uinput_emit(ufd, 3, 1, ty);
                if (!prev_t) br_uinput_emit(ufd, 1, 0x14a, 1);
                br_uinput_emit(ufd, 0, 0, 0);
            } else if (prev_t) {
                br_uinput_emit(ufd, 1, 0x14a, 0);
                br_uinput_emit(ufd, 0, 0, 0);
            }
            prev_t = t;
        }

        /* HOME button kills entire Xorg + WebKit process group cleanly and returns to XMB */
        int home = gpio_base ? (gpio_read_raw(3) != idle_gpio[3]) : 0;
        if (home && !home_prev) {
            sc3(37, -pid, 15 /* SIGTERM to process group */, 0);
            for (int i = 0; i < 20; i++) {
                if (sc4(114, pid, (long)&status, 1, 0) == pid) break;
                sleep_ms(25);
            }
            sc3(37, -pid, 9 /* SIGKILL to process group */, 0);
            sc4(114, pid, (long)&status, 0, 0);
            break;
        }
        home_prev = home;
        sleep_ms(12);
    }

    /* Make sure no stray Xorg/WebKit processes remain */
    sc3(37, -pid, 9, 0);
    if (ufd >= 0) { sc3(54, ufd, 0x5502u /* UI_DEV_DESTROY */, 0); sc1(6, ufd); }
    restore_display_after_game();
    init_gpio_baseline();
    br_return_to_origin();
    return 1;
}


static void br_navigate(const char *raw_url, int push_hist);

/* ---- Web pages inside this UI --------------------------------------------
 * psp_webkit --embed draws the page on an Xvfb screen (720 x BR_WEB_H) that
 * Xvfb keeps memory-mapped in /dev/shm/Xvfb_screen0 (XWD format). We copy it
 * into the browser view and send touches/keys as text commands on a FIFO;
 * the page state (url, progress, text field focus) comes back in a file. */
#define BR_WEB_Y   212
#define BR_WEB_H   950
#define BR_WEB_KBD_H (576 - 12 - BR_WEB_Y)   /* visible height above the keyboard */
/* Landscape (browser opened from the XMB): 1280 x 608 below the URL bar. */
#define BR_WEB_LY  112
#define BR_WEB_LH  (LH - BR_WEB_LY)
#define BR_WEB_LKBD_H (344 - 12 - BR_WEB_LY)
static int br_web_land;             /* the page view is in landscape */
static int br_web_top(void)   { return br_web_land ? BR_WEB_LY : BR_WEB_Y; }
static int br_web_full(void)  { return br_web_land ? BR_WEB_LH : BR_WEB_H; }
static int br_web_kbd_h(void) { return br_web_land ? BR_WEB_LKBD_H : BR_WEB_KBD_H; }
static int br_web_kbd_y(void) { return br_web_land ? 344 : 576; }

static long     br_web_pid = -1;
static int      br_web_fast_clk;    /* CPU raised to the game clock */
static int      br_web_on;          /* the view shows the page, not the list */
static int      br_web_cmd_fd = -1;
static uint8_t *br_web_map;
static long     br_web_map_len;
static const uint8_t *br_web_pix;
static int      br_web_stride, br_web_w, br_web_h;
static int      br_web_load, br_web_prog, br_web_edit, br_web_back, br_web_seq;
static unsigned br_web_started, br_web_next_status;
static int      br_kbd_page;        /* keyboard types into the page, not the URL */
static int      br_web_vis_h = BR_WEB_H;
static int      br_web_down, br_web_drag, br_web_x0, br_web_y0, br_web_ly;

static void br_web_send(const char *cmd, const char *arg) {
    if (br_web_cmd_fd < 0) {
        br_web_cmd_fd = (int)sc3(5, (long)"/tmp/psp_web.cmd", 1 | 04000 /* O_WRONLY|O_NONBLOCK */, 0);
        if (br_web_cmd_fd < 0) return;
    }
    char line[256];
    int n = 0;
    while (*cmd && n < 250) line[n++] = *cmd++;
    if (arg) { line[n++] = ' '; while (*arg && n < 254) line[n++] = *arg++; }
    line[n++] = '\n';
    if (sc3(4, br_web_cmd_fd, (long)line, n) < 0) { sc1(6, br_web_cmd_fd); br_web_cmd_fd = -1; }
}

static void br_web_send_xy(const char *cmd, int x, int y) {
    char a[24];
    int n = 0;
    char t[12];
    int k = 0, v = x < 0 ? 0 : x;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (k) a[n++] = t[--k];
    a[n++] = ' ';
    v = y < 0 ? 0 : y;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (k) a[n++] = t[--k];
    a[n] = 0;
    br_web_send(cmd, a);
}

static void br_web_send_int(const char *cmd, int v) {
    char a[16], t[12];
    int n = 0, k = 0;
    if (v < 0) { a[n++] = '-'; v = -v; }
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (k) a[n++] = t[--k];
    a[n] = 0;
    br_web_send(cmd, a);
}

static void br_web_unmap(void) {
    if (br_web_map) sc2(91 /* munmap */, (long)br_web_map, br_web_map_len);
    br_web_map = 0;
    br_web_pix = 0;
}

static uint32_t br_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void br_web_try_map(void) {
    int fd = (int)sc3(5, (long)"/dev/shm/Xvfb_screen0", 0, 0);
    if (fd < 0) return;
    long len = sc3(19 /* lseek */, fd, 0, 2 /* SEEK_END */);
    if (len > 4096) {
        long a = sc6(192, 0, len, 1 /* PROT_READ */, 1 /* MAP_SHARED */, fd, 0);
        if (a > 0 || a < -4096) {
            const uint8_t *h = (const uint8_t *)a;
            uint32_t hs = br_be32(h), bpp = br_be32(h + 44), bpl = br_be32(h + 48);
            uint32_t w = br_be32(h + 16), ht = br_be32(h + 20), nc = br_be32(h + 76);
            if (hs >= 100 && hs < 4096 && bpp == 32 && w >= 360 && w <= 2048 &&
                (long)(hs + nc * 12u + bpl * ht) <= len) {
                br_web_map = (uint8_t *)a;
                br_web_map_len = len;
                br_web_pix = h + hs + nc * 12u;
                br_web_stride = (int)bpl;
                br_web_w = (int)w;
                br_web_h = (int)ht;
            } else {
                sc2(91, a, len);
            }
        }
    }
    sc1(6, fd);
}

static void br_web_stop(void) {
    if (br_web_pid > 0) {
        if (p_screen != PS_MAPS) br_web_send("Q", 0);
        sleep_ms(60);
        sc3(37, -br_web_pid, 15, 0);
        sleep_ms(120);
        sc3(37, -br_web_pid, 9, 0);
        int st = 0;
        sc4(114, br_web_pid, (long)&st, 0, 0);
    }
    if (br_web_fast_clk) { br_web_fast_clk = 0; mt6592_set_cpu_clk(opt_cpu_xmb); }
    br_web_pid = -1;
    hw_gps_use(GPS_USER_MAPS, 0);
    if (br_web_cmd_fd >= 0) { sc1(6, br_web_cmd_fd); br_web_cmd_fd = -1; }
    br_web_unmap();
    br_web_on = 0;
    br_kbd_page = 0;
    br_web_edit = br_web_load = 0;
    br_web_down = 0;
}

static void br_web_set_visible(int h) {
    if (h == br_web_vis_h) return;
    br_web_vis_h = h;
    br_web_send_int("H", h);
}

static void br_kbd_close(void) {
    br_kbd_open = 0;
    if (br_kbd_page) { br_kbd_page = 0; br_web_set_visible(br_web_full()); }
}

/* Start (or reuse) the embedded WebKit and load url. 0 if unavailable. */
static int br_web_open(const char *url) {
    int maps = p_screen == PS_MAPS;
    if (maps) is_portrait = 1;     /* Navit is laid out for portrait */
    br_web_land = !is_portrait;
    if (br_web_pid > 0) {
        br_web_send("G", url);
        br_web_on = 1;
        return 1;
    }
    int tfd = (int)sc3(5, (long)"/system/bin/Xvfb", 0, 0);
    if (tfd < 0) return 0;
    sc1(6, tfd);
    sc1(10 /* unlink */, (long)"/tmp/psp_web.st");
    long pid = sc1(2, 0);
    if (pid == 0) {
        sc1(66, 0); /* setsid: Xvfb + psp_webkit + WebKit helpers in one group */
        const char *argv[] = {
            "/bin/busybox", "sh", "/system/bin/psp_webkit_launch.sh",
            url, "0", maps ? "maps" : "embed",
            br_web_land ? "608" : "950", br_web_land ? "1280" : "720", (const char *)0
        };
        const char *envp[] = {
            "PATH=/system/bin:/bin:/sbin:/usr/bin", "LD_LIBRARY_PATH=/system/lib",
            "HOME=/persist", (const char *)0
        };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid < 0) return 0;
    br_web_pid = pid;
    br_web_on = 1;
    /* Pages are CPU bound (layout, JavaScript): browse faster than the XMB,
     * back to the XMB clock in br_web_stop(). At most 1300 MHz: video pages
     * load all four cores, and at 1664 MHz with the default VPROC that hung
     * the phone twice (hardware reset, nothing in ramoops). */
    {
        int idx = opt_cpu_game < 2 ? opt_cpu_game : 2;
        mt6592_set_cpu_clk(idx > opt_cpu_xmb ? idx : opt_cpu_xmb);
    }
    br_web_fast_clk = 1;
    br_web_started = now_ms();
    br_web_load = 1;
    br_web_prog = 0;
    br_web_vis_h = br_web_full();
    br_web_seq = 0;
    return 1;
}

/* key=value lines from psp_webkit */
static void br_web_read_status(void) {
    static char buf[1024];
    int fd = (int)sc3(5, (long)"/tmp/psp_web.st", 0, 0);
    if (fd < 0) return;
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    buf[n] = 0;
    int old_edit = br_web_edit;
    for (char *l = buf; *l; ) {
        char *e = l;
        while (*e && *e != '\n') e++;
        char save = *e;
        *e = 0;
        int v = 0;
        for (const char *q = l; *q && *q != '='; q++) ;
        const char *val = l;
        while (*val && *val != '=') val++;
        if (*val == '=') val++;
        for (const char *q = val; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
        if (br_ncaseeq(l, "seq=", 4)) br_web_seq = v;
        else if (br_ncaseeq(l, "load=", 5)) br_web_load = v;
        else if (br_ncaseeq(l, "prog=", 5)) br_web_prog = v;
        else if (br_ncaseeq(l, "edit=", 5)) br_web_edit = v;
        else if (br_ncaseeq(l, "back=", 5)) br_web_back = v;
        else if (br_ncaseeq(l, "url=", 4) && *val) br_strcpy(br_url, val, sizeof(br_url));
        else if (br_ncaseeq(l, "title=", 6)) {
            /* the UI font is ASCII: keep printable bytes only */
            int o = 0;
            for (const char *q = val; *q && o < (int)sizeof(br_title) - 1; q++)
                if ((unsigned char)*q >= 32 && (unsigned char)*q < 127) br_title[o++] = *q;
            br_title[o] = 0;
            if (!o) br_strcpy(br_title, "BROWSER INTERNET", sizeof(br_title));
        }
        *e = save;
        l = save ? e + 1 : e;
    }
    if (br_web_on && br_web_edit && !old_edit && !(br_kbd_open && !br_kbd_page)) {
        /* a text field on the page got the focus: phone keyboard */
        br_kbd_open = 1;
        br_kbd_page = 1;
        br_web_set_visible(br_web_kbd_h());
    } else if (!br_web_edit && old_edit && br_kbd_page) {
        br_kbd_close();
    }
    br_strcpy(br_status, br_web_load ? "CARICAMENTO..." : "PRONTO", sizeof(br_status));
}

static void br_web_poll(unsigned now) {
    /* Maps uses the GPS only while Navit runs on screen, whatever path left it */
    if ((hw_gps_users & GPS_USER_MAPS) && (br_web_pid <= 0 || p_screen != PS_MAPS))
        hw_gps_use(GPS_USER_MAPS, 0);
    if (br_web_pid <= 0) return;
    if (p_screen != PS_BROWSER && p_screen != PS_MAPS) { br_web_stop(); return; }
    int st = 0;
    if (sc4(114, br_web_pid, (long)&st, 1 /* WNOHANG */, 0) == br_web_pid) {
        br_web_pid = -1;
        br_web_stop();
        br_strcpy(br_status, "BROWSER CHIUSO", sizeof(br_status));
        return;
    }
    if ((int)(now - br_web_next_status) >= 0) {
        br_web_next_status = now + 150u;
        if (!br_web_map && now - br_web_started > 300u) br_web_try_map();
        if (p_screen == PS_BROWSER) br_web_read_status();
    }
}

/* Called every frame with the raw touch state: taps click, drags scroll. */
static void br_web_touch_poll(int touching, int tx, int ty) {
    if (!br_web_on || br_web_pid <= 0) { br_web_down = 0; return; }
    if (br_web_land) { int lx = ty; ty = (PW - 1) - tx; tx = lx; } /* panel -> landscape */
    const int top = br_web_top();
    int in_view = ty >= top && ty < top + br_web_vis_h && !(br_kbd_open && ty >= br_web_kbd_y());
    if (touching && !br_web_down) {
        if (!in_view) return;
        br_web_down = 1;
        br_web_drag = 0;
        br_web_x0 = tx; br_web_y0 = ty; br_web_ly = ty;
    } else if (touching && br_web_down) {
        int dx = tx - br_web_x0, dy = ty - br_web_y0;
        if (!br_web_drag && (dy > 16 || dy < -16 || dx > 16 || dx < -16)) br_web_drag = 1;
        if (br_web_drag && ty != br_web_ly) {
            br_web_send_int("S", br_web_ly - ty);
            br_web_ly = ty;
        }
    } else if (!touching && br_web_down) {
        br_web_down = 0;
        if (!br_web_drag) {
            br_web_send_xy("D", br_web_x0, br_web_y0 - top);
            br_web_send_xy("U", br_web_x0, br_web_y0 - top);
        }
    }
}

static void br_web_blit(void) {
    int h = br_web_vis_h;
    if (!br_web_pix) {
        fill_rect(frame_buf, 0, br_web_top(), is_portrait ? PW : LW, h, 245, 247, 250, 255);
        draw_text(frame_buf, br_web_land ? 480 : 200, br_web_top() + (br_web_land ? 120 : 200),
                  "CARICAMENTO...", 3, 60, 80, 110, 255);
        return;
    }
    if (h > br_web_h) h = br_web_h;
    if (br_web_land) {
        /* landscape pixel (x, y) lives at panel (PW - 1 - y, x), as in blendpx_mode() */
        int w = br_web_w < LW ? br_web_w : LW;
        for (int y = 0; y < h; y++) {
            const uint32_t *src = (const uint32_t *)(br_web_pix + (long)y * br_web_stride);
            uint16_t *dst = frame_buf + (PW - 1 - (BR_WEB_LY + y));
            for (int x = 0; x < w; x++) {
                uint32_t c = src[x];
                dst[x * PW] = (uint16_t)(((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x001f));
            }
        }
        return;
    }
    int w = br_web_w < PW ? br_web_w : PW;
    for (int y = 0; y < h; y++) {
        const uint32_t *src = (const uint32_t *)(br_web_pix + (long)y * br_web_stride);
        uint16_t *dst = frame_buf + (BR_WEB_Y + y) * PW;
        for (int x = 0; x < w; x++) {
            uint32_t c = src[x];
            dst[x] = (uint16_t)(((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x001f));
        }
    }
}

/* "<": page history first, then the start list */
static void br_back(void) {
    if (br_web_on && br_web_back) { br_web_send("B", 0); return; }
    if (br_web_on) { br_kbd_close(); br_web_on = 0; br_strcpy(br_title, "BROWSER INTERNET", sizeof(br_title)); return; }
    if (br_hist_cnt > 0) { br_hist_cnt--; br_navigate(br_hist[br_hist_cnt], 0); return; }
    br_return_to_origin();
}

/* VAI / Enter on the keyboard */
static void br_kbd_go(void) {
    if (br_kbd_page) { br_web_send("K", "RET"); return; }
    br_navigate(br_input, 1);
}

static void br_navigate(const char *raw_url, int push_hist) {
    if (!raw_url || !raw_url[0]) return;
    char prev_url[192];
    br_strcpy(prev_url, br_url, sizeof(prev_url));
    /* Smart URL vs search query */
    char final_url[192];
    int has_dot = 0, has_space = 0;
    for (int i = 0; raw_url[i]; i++) {
        if (raw_url[i] == '.') has_dot = 1;
        if (raw_url[i] == ' ') has_space = 1;
    }
    if (br_ncaseeq(raw_url, "http://", 7) || br_ncaseeq(raw_url, "https://", 8)) {
        br_strcpy(final_url, raw_url, sizeof(final_url));
    } else if (has_dot && !has_space) {
        int o = 0;
        const char *p = "https://";
        while (*p && o < (int)sizeof(final_url) - 1) final_url[o++] = *p++;
        for (int i = 0; raw_url[i] && o < (int)sizeof(final_url) - 1; i++) final_url[o++] = raw_url[i];
        final_url[o] = 0;
    } else {
        int o = 0;
        const char *p = "https://lite.duckduckgo.com/lite/?q=";
        while (*p && o < (int)sizeof(final_url) - 1) final_url[o++] = *p++;
        for (int i = 0; raw_url[i] && o < (int)sizeof(final_url) - 1; i++)
            final_url[o++] = (raw_url[i] == ' ') ? '+' : raw_url[i];
        final_url[o] = 0;
    }

    br_strcpy(br_url, final_url, sizeof(br_url));
    br_strcpy(br_input, final_url, sizeof(br_input));
    br_kbd_close();
    br_request_wifi();
    if (br_wifi_waiting && wifi_state != WST_CONNECTED) {
        br_wifi_page_pending = 1;
        br_strcpy(br_status, "CONNESSIONE WI-FI...", sizeof(br_status));
        return;
    }
    if (br_web_open(br_url)) {
        br_strcpy(br_status, "CARICAMENTO...", sizeof(br_status));
        return;
    }
    if (br_launch_webkit(br_url)) {
        br_strcpy(br_status, "PRONTO", sizeof(br_status));
        return;
    }
    br_strcpy(br_status, "CARICAMENTO...", sizeof(br_status));
    /* text-only fallback keeps its own history */
    if (push_hist && prev_url[0] && br_hist_cnt < BR_MAX_HIST)
        br_strcpy(br_hist[br_hist_cnt++], prev_url, sizeof(br_hist[0]));

    if (br_fetch_pid > 0) {
        sc3(37, br_fetch_pid, 9, 0);
        int st = 0; sc4(114, br_fetch_pid, (long)&st, 0, 0);
        br_fetch_pid = -1;
    }

    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv_ca[] = {
            "/system/bin/curl", "-sL", "--compressed",
            "--max-time", "15",
            "--max-filesize", "262144",
            "--cacert", "/system/etc/ca-certificates.crt",
            "-A", "Mozilla/5.0 (PlayStation Vita 3.74) AppleWebKit/537.73",
            "-o", "/tmp/br_page.html",
            br_url,
            (const char *)0
        };
        const char *argv_k[] = {
            "/system/bin/curl", "-sLk", "--compressed",
            "--max-time", "15",
            "--max-filesize", "262144",
            "-A", "Mozilla/5.0 (PlayStation Vita 3.74) AppleWebKit/537.73",
            "-o", "/tmp/br_page.html",
            br_url,
            (const char *)0
        };
        const char *envp[] = { "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
        sc3(11, (long)"/system/bin/curl", (long)(ntp_synced ? argv_ca : argv_k), (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) {
        br_fetch_pid = pid;
        br_fetch_start = now_ms();
    } else {
        br_strcpy(br_status, "ERRORE AVVIO CURL", sizeof(br_status));
    }
}

static void br_poll(unsigned now) {
    br_web_poll(now);
    if (p_screen != PS_BROWSER) {
        br_wifi_waiting = 0;
        br_wifi_page_pending = 0;
    }
    if (br_wifi_waiting) {
        if (wifi_state == WST_CONNECTED) {
            br_wifi_waiting = 0;
            br_strcpy(br_status, "WI-FI CONNESSO", sizeof(br_status));
            if (br_wifi_page_pending) {
                br_wifi_page_pending = 0;
                br_navigate(br_url, 0);
                return;
            }
        } else if (opt_airplane || now - br_wifi_started >= 35000u) {
            br_wifi_waiting = br_wifi_page_pending = 0;
            br_strcpy(br_status, "WI-FI NON CONNESSO", sizeof(br_status));
        } else if (wifi_state == WST_IDLE && !wifi_scanning && !wifi_job_pid &&
                   now - br_wifi_last_scan >= 8000u) {
            br_wifi_last_scan = now;
            wifi_scan();
        }
    }

    if (br_fetch_pid <= 0) return;
    int st = 0;
    long r = sc4(114, br_fetch_pid, (long)&st, 1 /* WNOHANG */, 0);
    if (r == br_fetch_pid || r == -10 /* ECHILD */) {
        br_fetch_pid = -1;
        int fd = (int)sc3(5, (long)"/tmp/br_page.html", 0, 0);
        if (fd >= 0) {
            long n = sc3(3, fd, (long)br_html_buf, BR_HTML_CAP - 1);
            sc1(6, fd);
            if (n > 0) {
                br_html_buf[n] = 0;
                br_parse_html((const char *)br_html_buf, (int)n);
                br_strcpy(br_status, "OK", sizeof(br_status));
                return;
            }
        }
        br_strcpy(br_status, "CONNESSIONE NON RIUSCITA", sizeof(br_status));
    } else if (now - br_fetch_start > 18000u) {
        sc3(37, br_fetch_pid, 9, 0);
        br_fetch_pid = -1;
        br_strcpy(br_status, "TIMEOUT RETE", sizeof(br_status));
    }
}

static void p_open_browser(void) {
    br_origin_portrait = is_portrait;
    br_origin_screen = p_screen;
    br_hist_cnt = 0;
    br_load_bookmarks();
    br_input[0] = 0;
    br_kbd_open = 0; /* Start on bookmarks list so D-Pad + X scrolls sites immediately; Square/Select opens keyboard */
    br_kbd_layer = 0;
    br_kbd_sel = 10;
    p_screen = PS_BROWSER;
    br_request_wifi();
    if (br_wifi_waiting) br_strcpy(br_status, "CONNESSIONE WI-FI...", sizeof(br_status));
}

/* ---- PS Vita-style keyboard input helpers ---- */
static void br_kbd_append(const char *s) {
    int n = br_strlen(br_input);
    while (*s && n < (int)sizeof(br_input) - 1) br_input[n++] = *s++;
    br_input[n] = 0;
}

static void br_kbd_bs(void) {
    int n = br_strlen(br_input);
    if (n > 0) br_input[n - 1] = 0;
}

static void br_kbd_press_index(int idx) {
    if (br_kbd_page) {
        /* typing into a field of the page */
        if (idx < 40) {
            const char *row = p_wkbd[br_kbd_layer][idx / 10];
            int c = idx % 10;
            if (c < br_strlen(row)) {
                char tmp[2] = { row[c], 0 };
                if (tmp[0] == ' ') br_web_send("K", "SP"); else br_web_send("T", tmp);
                audio_play_xmb_click();
            }
        } else if (idx == 40) { br_kbd_layer = (br_kbd_layer + 1) % 3; audio_play_xmb_click(); }
        else if (idx == 41) { br_web_send("T", ".com"); audio_play_xmb_click(); }
        else if (idx == 42) { br_web_send("T", ".it"); audio_play_xmb_click(); }
        else if (idx == 43) { br_web_send("T", "/"); audio_play_xmb_click(); }
        else if (idx == 44) { br_web_send("K", "SP"); audio_play_xmb_click(); }
        else if (idx == 45) { br_web_send("K", "BS"); audio_play_xmb_back(); }
        else if (idx == 46) { audio_play_xmb_confirm(); br_web_send("K", "RET"); }
        else if (idx == 47) { br_kbd_close(); audio_play_xmb_back(); }
        return;
    }
    if (idx < 40) {
        const char *row = p_wkbd[br_kbd_layer][idx / 10];
        int c = idx % 10;
        if (c < br_strlen(row)) {
            char tmp[2] = { row[c], 0 };
            br_kbd_append(tmp);
            audio_play_xmb_click();
        }
    } else if (idx == 40) { br_kbd_layer = (br_kbd_layer + 1) % 3; audio_play_xmb_click(); }
    else if (idx == 41) { br_kbd_append(".com"); audio_play_xmb_click(); }
    else if (idx == 42) { br_kbd_append(".it"); audio_play_xmb_click(); }
    else if (idx == 43) { br_kbd_append("/"); audio_play_xmb_click(); }
    else if (idx == 44) { br_kbd_append(" "); audio_play_xmb_click(); }
    else if (idx == 45) { br_kbd_bs(); audio_play_xmb_back(); }
    else if (idx == 46) { audio_play_xmb_confirm(); br_navigate(br_input, 1); }
    else if (idx == 47) { br_kbd_close(); audio_play_xmb_back(); }
}

static void p_render_browser(int tick) {
    const phone_theme_t *th = &p_themes[p_theme_idx];
    int W = is_portrait ? PW : LW;
    int H = is_portrait ? PH : LH;

    if (is_portrait) {
        p_draw_chrome(br_title, br_kbd_open ? "VAI" : "TASTIERA", br_kbd_open ? "CHIUDI" : "INDIETRO", tick);
    } else {
        /* Landscape 1280x720 browser chrome */
        uint32_t *d32 = (uint32_t *)frame_buf;
        const uint32_t *s32 = (const uint32_t *)bg_land;
        for (int i = 0; i < (PW * PH) / 2; i++) d32[i] = s32[i];
        fill_rect(frame_buf, 0, 0, W, 48, 12, 22, 40, 235);
        draw_text(frame_buf, 20, 14, br_title, 2, 240, 248, 255, 255);
        draw_clock(frame_buf, W - 360, 12, 2);
        draw_battery(frame_buf, W - 82, 12, tick);
    }

    int tb_y = is_portrait ? 134 : 54;
    int tb_h = is_portrait ? 62 : 48;
    int back_w = 84, rel_w = 84;
    int url_x = 16 + back_w + 8;
    int url_w = W - 32 - back_w - rel_w - 16;

    /* Top URL bar + Back / Reload buttons */
    fill_rect(frame_buf, 16, tb_y, back_w, tb_h, th->title_r, th->title_g, th->title_b, 225);
    draw_border(frame_buf, 16, tb_y, back_w, tb_h, 2, th->acc_r, th->acc_g, th->acc_b, 210);
    draw_text(frame_buf, 46, tb_y + (tb_h - 24) / 2, "<", 3, 255, 255, 255, 255);

    fill_rect(frame_buf, url_x, tb_y, url_w, tb_h, 16, 24, 38, 240);
    draw_border(frame_buf, url_x, tb_y, url_w, tb_h, 2, br_kbd_open ? 90 : th->acc_r, br_kbd_open ? 210 : th->acc_g, 255, 240);
    char udisp[80];
    const char *src_u = br_kbd_open ? br_input : br_url;
    int max_u = is_portrait ? 36 : 74;
    int ulen = br_strlen(src_u);
    int uoff = ulen > max_u ? ulen - max_u : 0;
    br_strcpy(udisp, src_u + uoff, max_u + 1);
    draw_text(frame_buf, url_x + 14, tb_y + (tb_h - 16) / 2, udisp[0] ? udisp : "SCRIVI URL O CERCA...", 2, 235, 248, 255, 255);

    fill_rect(frame_buf, W - 16 - rel_w, tb_y, rel_w, tb_h, th->title_r, th->title_g, th->title_b, 225);
    draw_border(frame_buf, W - 16 - rel_w, tb_y, rel_w, tb_h, 2, th->acc_r, th->acc_g, th->acc_b, 210);
    draw_text(frame_buf, W - 16 - rel_w + 30, tb_y + (tb_h - 24) / 2, "R", 3, 255, 255, 255, 255);

    if (!br_kbd_open)
        draw_text(frame_buf, 24, tb_y - 22, br_status, 2, 210, 230, 255, 235);

    /* Loading bar */
    int load_y = tb_y + tb_h + 4;
    if (br_web_on) {
        br_web_blit();
        if (br_web_load) {
            int pr = br_web_prog < 8 ? 8 : (br_web_prog > 100 ? 100 : br_web_prog);
            fill_rect(frame_buf, 16, load_y, W - 32, 6, 24, 36, 56, 200);
            fill_rect(frame_buf, 16, load_y, (W - 32) * pr / 100, 6, 80, 215, 255, 255);
        }
    } else if (br_fetch_pid > 0) {
        int bar_x = 16 + ((tick * 16) % (W - 180));
        fill_rect(frame_buf, 16, load_y, W - 32, 6, 24, 36, 56, 200);
        fill_rect(frame_buf, bar_x, load_y, 148, 6, 80, 215, 255, 255);
    }

    /* Rendered HTML viewport (text-only list / fallback) */
    int view_top = load_y + 12;
    int ky0 = is_portrait ? 576 : 344;
    if (!br_web_on) {
    int view_bot = br_kbd_open ? (ky0 - 12) : (is_portrait ? (H - 118) : (H - 20));
    int row_h = is_portrait ? 40 : 34;
    int vis_rows = (view_bot - view_top) / row_h;
    fill_rect(frame_buf, 16, view_top - 4, W - 32, view_bot - view_top + 8, 12, 18, 28, 225);
    draw_border(frame_buf, 16, view_top - 4, W - 32, view_bot - view_top + 8, 1, th->acc_r, th->acc_g, th->acc_b, 150);

    for (int r = 0; r < vis_rows && br_scroll + r < br_line_cnt; r++) {
        int idx = br_scroll + r;
        br_line_t *l = &br_lines[idx];
        int y = view_top + r * row_h;
        if (idx == br_sel_line && !br_kbd_open)
            fill_rect(frame_buf, 20, y - 2, W - 40, row_h - 4, th->hi_r, th->hi_g, th->hi_b, 150);
        if (l->kind == 1)
            draw_text(frame_buf, 28, y + 6, l->text, 2, 255, 235, 130, 255);
        else if (l->kind == 2)
            draw_text(frame_buf, 28, y + 6, l->text, 2, 100, 220, 255, 255);
        else
            draw_text(frame_buf, 28, y + 6, l->text, 2, 228, 236, 246, 245);
    }

    }

    /* ---- PS Vita-style Floating Glass Keyboard (Portrait OR Landscape!) ---- */
    if (br_kbd_open) {
        int kh = is_portrait ? 580 : (H - ky0 - 8);
        int krow_h = is_portrait ? 102 : 64;
        int kbox_h = is_portrait ? 90 : 56;
        int ktop = ky0 + (is_portrait ? 46 : 34);
        fill_rect(frame_buf, 8, ky0, W - 16, kh, 14, 28, 52, 242);
        draw_border(frame_buf, 8, ky0, W - 16, kh, 2, 95, 205, 255, 230);
        draw_text(frame_buf, 24, ky0 + 10, "TASTIERA PS VITA", 2, 120, 215, 255, 230);
        draw_text(frame_buf, W - 300, ky0 + 10, br_status, 2, 210, 230, 255, 210);

        /* 4x10 QWERTY keys */
        int kw = (W - 32) / 10;
        for (int r = 0; r < 4; r++) {
            const char *row = p_wkbd[br_kbd_layer][r];
            int len = br_strlen(row);
            int y = ktop + r * krow_h;
            for (int c = 0; c < len && c < 10; c++) {
                int x = 16 + c * kw;
                int sel = (br_kbd_sel == r * 10 + c);
                fill_rect(frame_buf, x + 3, y, kw - 6, kbox_h,
                          sel ? 60 : 26, sel ? 165 : 54, sel ? 245 : 96, sel ? 250 : 225);
                draw_border(frame_buf, x + 3, y, kw - 6, kbox_h, sel ? 3 : 1,
                            sel ? 255 : 95, sel ? 255 : 185, 255, 220);
                char ch[2] = { row[c], 0 };
                draw_text(frame_buf, x + kw / 2 - 9, y + (kbox_h - 24) / 2, ch, 3, 255, 255, 255, 255);
            }
        }

        /* Quick URL & action row (8 Vita-style buttons, the last hides the keyboard) */
        static const char *const lnm[3] = { "ABC", "!@#", "abc" };
        const char *qbtns[8] = { lnm[br_kbd_layer], ".COM", ".IT", "/", "SPC", "DEL", "VAI", "CHIUDI" };
        int qw = (W - 32) / 8;
        int qy = ktop + 4 * krow_h + 6;
        int qh = is_portrait ? 88 : 56;
        for (int i = 0; i < 8; i++) {
            int x = 16 + i * qw;
            int sel = (br_kbd_sel == 40 + i);
            int is_go = (i == 6);
            fill_rect(frame_buf, x + 3, qy, qw - 6, qh,
                      sel ? 70 : (is_go ? 32 : 22),
                      sel ? 185 : (is_go ? 145 : 44),
                      sel ? 255 : (is_go ? 215 : 80), 240);
            draw_border(frame_buf, x + 3, qy, qw - 6, qh, sel ? 3 : 1, 120, 220, 255, 230);
            int tw = br_strlen(qbtns[i]) * 12;
            draw_text(frame_buf, x + 3 + (qw - 6 - tw) / 2, qy + (qh - 16) / 2, qbtns[i], 2, 255, 255, 255, 255);
        }
    }
}

static void p_browser_touch(int tx, int ty) {
    int W = is_portrait ? PW : LW;
    int tb_y = is_portrait ? 134 : 54;
    int tb_h = is_portrait ? 62 : 48;
    int ky0 = is_portrait ? 576 : 344;
    int krow_h = is_portrait ? 102 : 64;
    int ktop = ky0 + (is_portrait ? 46 : 34);
    int qh = is_portrait ? 88 : 56;
    int view_top = tb_y + tb_h + 16;
    int row_h = is_portrait ? 40 : 34;

    /* Top toolbar */
    if (ty >= tb_y - 4 && ty <= tb_y + tb_h + 4) {
        if (tx < 104) {
            audio_play_xmb_back();
            br_back();
        } else if (tx >= 104 && tx <= W - 104) {
            /* address bar: keyboard for the URL */
            if (br_kbd_open && !br_kbd_page) br_kbd_close();
            else {
                if (br_kbd_page) br_kbd_close();
                br_kbd_open = 1;
                br_strcpy(br_input, br_url, sizeof(br_input));
            }
            audio_play_xmb_click();
        } else {
            audio_play_xmb_confirm();
            if (br_web_on) br_web_send("R", 0);
            else br_navigate(br_url, 0);
        }
        return;
    }

    if (br_kbd_open && ty >= ky0) {
        int rel_y = ty - ktop;
        if (rel_y >= 0 && rel_y < 4 * krow_h) {
            int r = rel_y / krow_h;
            int kw = (W - 32) / 10;
            int c = (tx - 16) / kw;
            if (c >= 0 && c < 10) {
                br_kbd_sel = r * 10 + c;
                br_kbd_press_index(br_kbd_sel);
            }
        } else if (rel_y >= 4 * krow_h + 4 && rel_y < 4 * krow_h + 6 + qh) {
            int qw = (W - 32) / 8;
            int i = (tx - 16) / qw;
            if (i >= 0 && i < 8) {
                br_kbd_sel = 40 + i;
                br_kbd_press_index(br_kbd_sel);
            }
        }
        return;
    }

    if (br_web_on) return;   /* the page gets touches from br_web_touch_poll() */

    /* Viewport touch: click link */
    if (ty >= view_top) {
        int r = (ty - view_top) / row_h;
        int idx = br_scroll + r;
        if (idx >= 0 && idx < br_line_cnt) {
            br_sel_line = idx;
            if (br_lines[idx].kind == 2 && br_lines[idx].link_idx >= 0) {
                audio_play_xmb_confirm();
                br_navigate(br_links[br_lines[idx].link_idx], 1);
            }
        }
    }
}

static void p_browser_key_input(int pin) {
    if (br_kbd_open) {
        if (pin == 92 || pin == 6) { br_kbd_close(); audio_play_xmb_back(); }
        else if (pin == 11) { audio_play_xmb_confirm(); br_kbd_go(); } /* START = GO */
        else if (pin == 117 || pin == 118) { br_kbd_layer = (br_kbd_layer + 1) % 3; audio_play_xmb_click(); }
        else if (pin == 83) { br_kbd_sel = (br_kbd_sel + 47) % 48; audio_play_xmb_click(); }
        else if (pin == 81) { br_kbd_sel = (br_kbd_sel + 1) % 48; audio_play_xmb_click(); }
        else if (pin == 82) {
            if (br_kbd_sel < 30) br_kbd_sel += 10;
            else if (br_kbd_sel < 40) br_kbd_sel = 40 + ((br_kbd_sel - 30) * 8) / 10;
            else br_kbd_sel = ((br_kbd_sel - 40) * 10) / 8;
            audio_play_xmb_click();
        } else if (pin == 114 || pin == 168) {
            if (br_kbd_sel >= 40) br_kbd_sel = 30 + ((br_kbd_sel - 40) * 10) / 8;
            else if (br_kbd_sel >= 10) br_kbd_sel -= 10;
            else br_kbd_sel = 40 + (br_kbd_sel * 8) / 10;
            audio_play_xmb_click();
        } else if (pin == 167) {
            br_kbd_press_index(br_kbd_sel);
        }
        return;
    }

    if (br_web_on) {
        if (pin == 92 || pin == 6) { audio_play_xmb_back(); br_back(); }
        else if (pin == 82) br_web_send_int("S", 240);
        else if (pin == 114) br_web_send_int("S", -240);
        else if (pin == 118) br_web_send_int("S", 800);
        else if (pin == 117) br_web_send_int("S", -800);
        else if (pin == 74 || pin == 168 || pin == 167) {
            br_kbd_open = 1; br_kbd_page = 0;
            br_strcpy(br_input, br_url, sizeof(br_input));
            audio_play_xmb_click();
        }
        return;
    }
    int page_rows = is_portrait ? 20 : 15;
    if (pin == 92 || pin == 6) {
        if (br_hist_cnt > 0) { br_hist_cnt--; audio_play_xmb_back(); br_navigate(br_hist[br_hist_cnt], 0); }
        else { br_return_to_origin(); audio_play_xmb_back(); }
    } else if (pin == 74 || pin == 168) { /* SELECT or SQUARE -> open PS Vita keyboard */
        br_kbd_open = 1;
        br_strcpy(br_input, br_url, sizeof(br_input));
        audio_play_xmb_click();
    } else if (pin == 82) { /* DOWN */
        if (br_sel_line + 1 < br_line_cnt) br_sel_line++;
        if (br_sel_line >= br_scroll + page_rows) br_scroll = br_sel_line - page_rows + 1;
        audio_play_xmb_click();
    } else if (pin == 114) { /* UP */
        if (br_sel_line > 0) br_sel_line--;
        if (br_sel_line < br_scroll) br_scroll = br_sel_line;
        audio_play_xmb_click();
    } else if (pin == 118) { /* R1 page down */
        br_sel_line += 10; if (br_sel_line >= br_line_cnt) br_sel_line = br_line_cnt > 0 ? br_line_cnt - 1 : 0;
        if (br_sel_line >= br_scroll + page_rows) br_scroll = br_sel_line - page_rows + 1;
    } else if (pin == 117) { /* L1 page up */
        br_sel_line -= 10; if (br_sel_line < 0) br_sel_line = 0;
        if (br_sel_line < br_scroll) br_scroll = br_sel_line;
    } else if (pin == 167) { /* CROSS -> follow link or open keyboard */
        if (br_sel_line >= 0 && br_sel_line < br_line_cnt &&
            br_lines[br_sel_line].kind == 2 && br_lines[br_sel_line].link_idx >= 0) {
            audio_play_xmb_confirm();
            br_navigate(br_links[br_lines[br_sel_line].link_idx], 1);
        } else {
            br_kbd_open = 1;
            br_strcpy(br_input, br_url, sizeof(br_input));
            audio_play_xmb_click();
        }
    }
}

#endif
