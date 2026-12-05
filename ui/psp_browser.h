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
    if (opt_airplane || !wifi_saved_cnt || wifi_state == WST_CONNECTED || br_wifi_waiting) return;
    if (!wifi_enabled) wifi_set_enabled(1);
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
static int  br_kbd_sel = 10;  /* 0..39 main keys, 40..46 quick/action row */
static char br_input[192] = "";

static uint8_t br_html_buf[BR_HTML_CAP];

static void br_return_to_origin(void) {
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

static int br_launch_gui(const char *url, int offline_maps) {
    const char *app = offline_maps ? "/system/bin/navit" : "/system/bin/psp_webkit";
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
            offline_maps ? "navit" : "browser", (const char *)0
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

static int br_launch_webkit(const char *url) { return br_launch_gui(url, 0); }
static int br_launch_navit(void) { return br_launch_gui("", 1); }

static void br_navigate(const char *raw_url, int push_hist) {
    if (!raw_url || !raw_url[0]) return;
    if (push_hist && br_url[0] && br_hist_cnt < BR_MAX_HIST) {
        br_strcpy(br_hist[br_hist_cnt++], br_url, sizeof(br_hist[0]));
    }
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
    br_kbd_open = 0;
    br_request_wifi();
    if (br_wifi_waiting && wifi_state != WST_CONNECTED) {
        br_wifi_page_pending = 1;
        br_strcpy(br_status, "CONNESSIONE WI-FI...", sizeof(br_status));
        return;
    }
    if (br_launch_webkit(br_url)) {
        br_strcpy(br_status, "PRONTO", sizeof(br_status));
        return;
    }
    br_strcpy(br_status, "CARICAMENTO...", sizeof(br_status));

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
    if (br_fetch_pid > 0) {
        int bar_x = 16 + ((tick * 16) % (W - 180));
        fill_rect(frame_buf, 16, load_y, W - 32, 6, 24, 36, 56, 200);
        fill_rect(frame_buf, bar_x, load_y, 148, 6, 80, 215, 255, 255);
    }

    /* Rendered HTML viewport */
    int view_top = load_y + 12;
    int ky0 = is_portrait ? 576 : 344;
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

        /* Quick URL & action row (7 Vita-style buttons) */
        static const char *const lnm[3] = { "ABC", "!@#", "abc" };
        const char *qbtns[7] = { lnm[br_kbd_layer], ".COM", ".IT", "/", "SPC", "DEL", "VAI" };
        int qw = (W - 32) / 7;
        int qy = ktop + 4 * krow_h + 6;
        int qh = is_portrait ? 88 : 56;
        for (int i = 0; i < 7; i++) {
            int x = 16 + i * qw;
            int sel = (br_kbd_sel == 40 + i);
            int is_go = (i == 6);
            fill_rect(frame_buf, x + 3, qy, qw - 6, qh,
                      sel ? 70 : (is_go ? 32 : 22),
                      sel ? 185 : (is_go ? 145 : 44),
                      sel ? 255 : (is_go ? 215 : 80), 240);
            draw_border(frame_buf, x + 3, qy, qw - 6, qh, sel ? 3 : 1, 120, 220, 255, 230);
            draw_text(frame_buf, x + (is_portrait ? 14 : 44), qy + (qh - 16) / 2, qbtns[i], 2, 255, 255, 255, 255);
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
            if (br_hist_cnt > 0) {
                br_hist_cnt--;
                audio_play_xmb_back();
                br_navigate(br_hist[br_hist_cnt], 0);
            } else {
                br_return_to_origin(); audio_play_xmb_back();
            }
        } else if (tx >= 104 && tx <= W - 104) {
            br_kbd_open = !br_kbd_open;
            if (br_kbd_open) br_strcpy(br_input, br_url, sizeof(br_input));
            audio_play_xmb_click();
        } else {
            audio_play_xmb_confirm();
            br_navigate(br_url, 0);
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
            int qw = (W - 32) / 7;
            int i = (tx - 16) / qw;
            if (i >= 0 && i < 7) {
                br_kbd_sel = 40 + i;
                br_kbd_press_index(br_kbd_sel);
            }
        }
        return;
    }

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
        if (pin == 92 || pin == 6) { br_kbd_open = 0; audio_play_xmb_back(); }
        else if (pin == 11) { audio_play_xmb_confirm(); br_navigate(br_input, 1); } /* START = GO */
        else if (pin == 117 || pin == 118) { br_kbd_layer = (br_kbd_layer + 1) % 3; audio_play_xmb_click(); }
        else if (pin == 83) { br_kbd_sel = (br_kbd_sel + 46) % 47; audio_play_xmb_click(); }
        else if (pin == 81) { br_kbd_sel = (br_kbd_sel + 1) % 47; audio_play_xmb_click(); }
        else if (pin == 82) {
            if (br_kbd_sel < 30) br_kbd_sel += 10;
            else if (br_kbd_sel < 40) br_kbd_sel = 40 + ((br_kbd_sel - 30) * 7) / 10;
            else br_kbd_sel = ((br_kbd_sel - 40) * 10) / 7;
            audio_play_xmb_click();
        } else if (pin == 114 || pin == 168) {
            if (br_kbd_sel >= 40) br_kbd_sel = 30 + ((br_kbd_sel - 40) * 10) / 7;
            else if (br_kbd_sel >= 10) br_kbd_sel -= 10;
            else br_kbd_sel = 40 + (br_kbd_sel * 7) / 10;
            audio_play_xmb_click();
        } else if (pin == 167) {
            br_kbd_press_index(br_kbd_sel);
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
