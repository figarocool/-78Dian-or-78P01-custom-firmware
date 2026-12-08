/*
 * mt6592_wifi.h - Wi-Fi manager of the PSP Phone firmware (wlan0, MT6592 CONNSYS).
 *
 * Everything is done by helper processes, never inside PID 1:
 *   wpa_supplicant  (/system/bin, Alpine)  association, WPA/WPA2 handshake, scans
 *   wpa_cli         scan / scan_results / status / signal_poll / list_networks
 *   busybox udhcpc  IPv4 address, default route and DNS (/etc/resolv.conf)
 * Jobs run one at a time and are polled with wait4(WNOHANG) from the main loop,
 * so the UI never freezes while a scan or a connection is in progress.
 *
 * Saved networks: /persist/wifi/saved, one per line "SEC\tSSID\tPASSWORD".
 * The wpa_supplicant configuration is regenerated from it at every change
 * (/persist/wifi/wpa.conf; network id = line index, newest = top priority).
 */
#ifndef MT6592_WIFI_H
#define MT6592_WIFI_H

#ifndef WIFI_DIR
#define WIFI_DIR      "/persist/wifi"
#endif
#define WIFI_SAVED    WIFI_DIR "/saved"
#define WIFI_CONF     WIFI_DIR "/wpa.conf"
#define WIFI_OFF_FLAG WIFI_DIR "/off"
#define WIFI_CTRL     "/tmp/wpa"
#define WIFI_OUT      "/tmp/wifi_job.txt"
#define WIFI_IPFILE   "/tmp/wifi_ip"
#define WIFI_DHCP_SH  "/tmp/udhcpc.sh"

/* ------------------------------------------------------------ security */
enum {
    WSEC_OPEN = 0, WSEC_WEP, WSEC_WPA, WSEC_WPA2, WSEC_WPA_WPA2,
    WSEC_WPA2_WPA3, WSEC_WPA3, WSEC_ENT, WSEC_NUM
};
static const char *const wifi_sec_names[WSEC_NUM] = {
    "APERTA", "WEP", "WPA", "WPA2", "WPA/WPA2", "WPA2/WPA3", "WPA3", "ENTERPRISE"
};
/* WPA3-only (SAE) and 802.1X need features this 2013 firmware/driver lacks;
 * WEP is compiled out of Alpine's wpa_supplicant 2.11 (a WEP network block
 * makes it reject the whole configuration), and it is insecure anyway. */
static int wifi_sec_supported(int sec) { return sec != WSEC_WPA3 && sec != WSEC_ENT && sec != WSEC_WEP; }
static int wifi_sec_needs_pass(int sec) { return sec != WSEC_OPEN; }

/* ---------------------------------------------------------------- state */
typedef struct {
    char ssid[33];
    int  signal;        /* dBm */
    int  freq;          /* MHz */
    int  sec;
    int  saved;         /* index in wifi_saved[] or -1 */
} wifi_ap_t;

typedef struct {
    char ssid[33];
    char pass[65];
    int  sec;
    int  hidden;
} wifi_net_t;

#define WIFI_MAX_AP    20
#define WIFI_MAX_SAVED 12

static wifi_ap_t  wifi_aps[WIFI_MAX_AP];
static int        wifi_ap_cnt;
static wifi_net_t wifi_saved[WIFI_MAX_SAVED];
static int        wifi_saved_cnt;

enum { WST_OFF = 0, WST_LOADING, WST_STARTING, WST_IDLE, WST_CONNECTING, WST_DHCP, WST_CONNECTED, WST_FAILED };
static int  wifi_state = WST_OFF;
static int  wifi_enabled = 1;
static char wifi_cur_ssid[33];       /* associated or target network */
static int  wifi_cur_signal = -100;
static char wifi_ip[20];
static const char *wifi_msg = "";    /* last event shown on the Wi-Fi screen */
static int  wifi_scanning;
static unsigned wifi_last_scan, wifi_dhcp_started;
static unsigned wifi_scan_at;        /* when scan_results may be read */
static unsigned wifi_next_poll;
static unsigned wifi_connect_since;
static int  wifi_target = -1;        /* saved index being connected */
static int  wifi_wrong_key;
static unsigned wifi_loading_since;

/* --------------------------------------------------------- small helpers */
static int wifi_strlen(const char *s) { int n = 0; while (s && s[n]) n++; return n; }
static void wifi_strcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}
static int wifi_streq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static int wifi_startswith(const char *s, const char *p) {
    while (*p) if (*s++ != *p++) return 0;
    return 1;
}
static int wifi_contains(const char *s, const char *p) {
    for (; *s; s++) if (wifi_startswith(s, p)) return 1;
    return 0;
}
static int wifi_atoi(const char *s) {
    int neg = 0, v = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}
static int wifi_read_file(const char *path, char *buf, int cap) {
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) { buf[0] = 0; return -1; }
    int n = 0;
    for (;;) {
        long r = sc3(3, fd, (long)(buf + n), cap - 1 - n);
        if (r <= 0) break;
        n += (int)r;
        if (n >= cap - 1) break;
    }
    sc1(6, fd);
    buf[n] = 0;
    return n;
}
static int wifi_exists(const char *path) { return sc3(33, (long)path, 0, 0) == 0; }

/* Append to a growing text buffer. */
typedef struct { char *p; int n, cap; } wbuf_t;
static void wb_add(wbuf_t *b, const char *s) {
    while (*s && b->n < b->cap - 1) b->p[b->n++] = *s++;
    b->p[b->n] = 0;
}
static void wb_char(wbuf_t *b, char c) { if (b->n < b->cap - 1) { b->p[b->n++] = c; b->p[b->n] = 0; } }
static void wb_num(wbuf_t *b, int v) {
    char t[12]; int i = 0;
    if (v < 0) { wb_char(b, '-'); v = -v; }
    do t[i++] = '0' + v % 10; while (v /= 10);
    while (i) wb_char(b, t[--i]);
}
static void wb_hex(wbuf_t *b, const char *s) {
    static const char hx[] = "0123456789abcdef";
    for (; *s; s++) { wb_char(b, hx[(unsigned char)*s >> 4]); wb_char(b, hx[*s & 15]); }
}
static int wifi_write_file(const char *path, const char *data, int len) {
    int fd = (int)sc3(5, (long)path, 01101 /* O_WRONLY|O_CREAT|O_TRUNC */, 0600);
    if (fd < 0) return 0;
    int ok = sc3(4, fd, (long)data, len) == len;
    sc1(118, fd); /* fsync: /persist must survive a battery cut */
    sc1(6, fd);
    return ok;
}

/* ------------------------------------------------------------ processes */
static char *const wifi_envp[] = { "PATH=/bin:/sbin:/system/bin", "LD_LIBRARY_PATH=/system/lib", "HOME=/", 0 };
static long wifi_job_pid;
static int  wifi_job_kind;
enum { WJ_NONE = 0, WJ_START, WJ_SCAN, WJ_RESULTS, WJ_STATUS, WJ_SIGNAL, WJ_LIST, WJ_RECONF, WJ_SELECT, WJ_DHCP, WJ_MISC };

static long wifi_spawn(const char *path, char *const argv[], const char *out) {
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        int fd = (int)sc3(5, (long)(out ? out : "/dev/null"), out ? 01101 : 2, 0644);
        if (fd >= 0) { sc3(63, fd, 1, 0); sc3(63, fd, 2, 0); if (fd > 2) sc1(6, fd); }
        int nul = (int)sc3(5, (long)"/dev/null", 0, 0);
        if (nul >= 0) { sc3(63, nul, 0, 0); if (nul > 2) sc1(6, nul); }
        sc3(11, (long)path, (long)argv, (long)wifi_envp);
        sc1(1, 127);
    }
    return pid;
}
static int wifi_job_busy(void) {
    if (!wifi_job_pid) return 0;
    if (wifi_job_pid < 0) return 0;     /* already reaped by wifi_poll() */
    int st;
    long r = sc4(114, wifi_job_pid, (long)&st, 1 /* WNOHANG */, 0);
    if (r == 0) return 1;           /* still running */
    return 0;
}
static int wifi_job_start(int kind, const char *path, char *const argv[]) {
    if (wifi_job_pid && wifi_job_busy()) return 0;
    wifi_job_pid = wifi_spawn(path, argv, WIFI_OUT);
    wifi_job_kind = wifi_job_pid > 0 ? kind : WJ_NONE;
    if (wifi_job_pid < 0) wifi_job_pid = 0;
    return wifi_job_pid > 0;
}
static int wifi_cli(int kind, const char *a1, const char *a2) {
    static char *argv[8];
    argv[0] = "wpa_cli"; argv[1] = "-p"; argv[2] = WIFI_CTRL; argv[3] = "-i"; argv[4] = "wlan0";
    argv[5] = (char *)a1; argv[6] = (char *)a2; argv[7] = 0;
    return wifi_job_start(kind, "/system/bin/wpa_cli", argv);
}
static int wifi_daemon_running(void) { return wifi_exists(WIFI_CTRL "/wlan0"); }
static int wifi_iface_present(void) { return wifi_exists("/sys/class/net/wlan0"); }

static void wifi_kill_pidfile(const char *path) {
    char b[16];
    if (wifi_read_file(path, b, sizeof(b)) > 0) {
        int pid = wifi_atoi(b);
        if (pid > 1) sc3(37 /* kill */, pid, 15, 0);
    }
    sc1(10 /* unlink */, (long)path);
}

/* --------------------------------------------------------- saved networks */
static void wifi_save_list(void) {
    static char out[WIFI_MAX_SAVED * 120];
    wbuf_t b = { out, 0, sizeof(out) };
    for (int i = 0; i < wifi_saved_cnt; i++) {
        wb_num(&b, wifi_saved[i].sec); wb_char(&b, '\t');
        wb_add(&b, wifi_saved[i].ssid); wb_char(&b, '\t');
        wb_add(&b, wifi_saved[i].pass); wb_char(&b, '\t');
        wb_num(&b, wifi_saved[i].hidden); wb_char(&b, '\n');
    }
    sc3(39, (long)WIFI_DIR, 0700, 0);
    wifi_write_file(WIFI_SAVED, out, b.n);
}

static void wifi_load_list(void) {
    static char in[WIFI_MAX_SAVED * 120];
    wifi_saved_cnt = 0;
    if (wifi_read_file(WIFI_SAVED, in, sizeof(in)) <= 0) return;
    char *p = in;
    while (*p && wifi_saved_cnt < WIFI_MAX_SAVED) {
        wifi_net_t *n = &wifi_saved[wifi_saved_cnt];
        char *f[4] = { p, 0, 0, 0 };
        int k = 1;
        while (*p && *p != '\n') { if (*p == '\t' && k < 4) { *p = 0; f[k++] = p + 1; } p++; }
        if (*p) *p++ = 0;
        if (k < 3) continue;
        n->sec = wifi_atoi(f[0]);
        wifi_strcpy(n->ssid, f[1], sizeof(n->ssid));
        wifi_strcpy(n->pass, f[2], sizeof(n->pass));
        n->hidden = f[3] ? wifi_atoi(f[3]) : 0;
        if (n->ssid[0] && n->sec >= 0 && n->sec < WSEC_NUM) wifi_saved_cnt++;
    }
}

static int wifi_find_saved(const char *ssid) {
    for (int i = 0; i < wifi_saved_cnt; i++) if (wifi_streq(wifi_saved[i].ssid, ssid)) return i;
    return -1;
}

static int wifi_is_hex(const char *s, int len) {
    if (wifi_strlen(s) != len) return 0;
    for (int i = 0; i < len; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return 0;
    }
    return 1;
}

/* wpa_supplicant.conf from the saved list (ssid in hex: no quoting issues). */
static void wifi_write_conf(void) {
    static char out[WIFI_MAX_SAVED * 300 + 256];
    wbuf_t b = { out, 0, sizeof(out) };
    wb_add(&b, "ctrl_interface=" WIFI_CTRL "\nupdate_config=0\nap_scan=1\ncountry=IT\n");
    for (int i = 0; i < wifi_saved_cnt; i++) {
        wifi_net_t *n = &wifi_saved[i];
        if (!wifi_sec_supported(n->sec)) continue; /* would invalidate the whole file */
        wb_add(&b, "network={\n\tssid=");
        wb_hex(&b, n->ssid);
        wb_add(&b, "\n\tpriority=");
        wb_num(&b, WIFI_MAX_SAVED - i);
        wb_add(&b, "\n");
        if (n->hidden) wb_add(&b, "\tscan_ssid=1\n");
        if (n->sec == WSEC_OPEN) {
            wb_add(&b, "\tkey_mgmt=NONE\n");
        } else if (n->sec == WSEC_WEP) {
            wb_add(&b, "\tkey_mgmt=NONE\n\tauth_alg=OPEN SHARED\n\twep_tx_keyidx=0\n\twep_key0=");
            if (wifi_is_hex(n->pass, 10) || wifi_is_hex(n->pass, 26)) wb_add(&b, n->pass);
            else { wb_char(&b, '"'); wb_add(&b, n->pass); wb_char(&b, '"'); }
            wb_add(&b, "\n");
        } else {
            /* WPA, WPA2, mixed WPA/WPA2 and WPA2/WPA3 transition networks */
            wb_add(&b, "\tkey_mgmt=WPA-PSK\n\tproto=RSN WPA\n\tpairwise=CCMP TKIP\n\tgroup=CCMP TKIP\n\tpsk=");
            if (wifi_is_hex(n->pass, 64)) wb_add(&b, n->pass);
            else { wb_char(&b, '"'); wb_add(&b, n->pass); wb_char(&b, '"'); }
            wb_add(&b, "\n");
        }
        wb_add(&b, "}\n");
    }
    sc3(39, (long)WIFI_DIR, 0700, 0);
    wifi_write_file(WIFI_CONF, out, b.n);
}

static void wifi_write_dhcp_script(void) {
    static const char sh[] =
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        " deconfig) ifconfig \"$interface\" 0.0.0.0; rm -f " WIFI_IPFILE ";;\n"
        " bound|renew)\n"
        "  ifconfig \"$interface\" \"$ip\" netmask \"${subnet:-255.255.255.0}\"\n"
        "  if [ -n \"$router\" ]; then route del default dev \"$interface\" 2>/dev/null\n"
        "   for r in $router; do route add default gw \"$r\" dev \"$interface\"; break; done; fi\n"
        "  mkdir -p /etc\n"
        "  : > /etc/resolv.conf\n"
        "  for d in $dns; do echo \"nameserver $d\" >> /etc/resolv.conf; done\n"
        "  echo \"nameserver 1.1.1.1\" >> /etc/resolv.conf\n"
        "  echo \"nameserver 8.8.8.8\" >> /etc/resolv.conf\n"
        "  echo \"$ip\" > " WIFI_IPFILE ";;\n"
        "esac\n";
    int fd = (int)sc3(5, (long)WIFI_DHCP_SH, 01101, 0755);
    if (fd >= 0) { sc3(4, fd, (long)sh, sizeof(sh) - 1); sc1(6, fd); }
    sc3(15 /* chmod */, (long)WIFI_DHCP_SH, 0755, 0);
}

/* ------------------------------------------------------------- actions */
static void wifi_reload_driver(void);

/* Two wpa_supplicant on wlan0 break each other's 4-way handshake (the network
 * ends up TEMP-DISABLED as if the password were wrong). Instances left over
 * by a driver reload, or started before the control socket appeared, are
 * invisible to the pidfile: find every one in /proc before starting anew. */
/* Live (not zombie) wpa_supplicant processes; with kill, SIGKILL every one
 * except keep. Returns how many live ones were found (keep included). */
static int wifi_wpa_scan(int kill, int keep) {
    int dfd = (int)sc3(5, (long)"/proc", 040000 /* O_DIRECTORY (ARM value; 0200000 is O_DIRECT here) */, 0);
    if (dfd < 0) return 0;
    uint8_t buf[1024];
    int live = 0;
    for (;;) {
        long n = sc3(217 /* getdents64 */, dfd, (long)buf, sizeof(buf));
        if (n <= 0) break;
        for (long pos = 0; pos < n;) {
            unsigned short reclen = *(unsigned short *)(buf + pos + 16);
            const char *name = (const char *)(buf + pos + 19);
            pos += reclen;
            int pid = 0, ok = name[0] != 0;
            for (const char *c = name; *c; c++) {
                if (*c < '0' || *c > '9') { ok = 0; break; }
                pid = pid * 10 + (*c - '0');
            }
            if (!ok || pid <= 1) continue;
            /* /proc/<pid>/stat: "pid (comm) S ..." */
            char path[32] = "/proc/", st[96];
            int k = 6;
            for (const char *c = name; *c && k < 20; c++) path[k++] = *c;
            const char *tail = "/stat";
            while (*tail && k < 31) path[k++] = *tail++;
            path[k] = 0;
            if (wifi_read_file(path, st, sizeof(st)) <= 0) continue;
            const char *c = st;
            while (*c && *c != '(') c++;
            if (!wifi_startswith(c, "(wpa_supplicant)")) continue;
            if (c[17] == 'Z') continue; /* zombie: nothing left to kill */
            live++;
            if (kill && pid != keep) sc3(37 /* kill */, pid, 9 /* SIGKILL */, 0);
        }
    }
    sc1(6, dfd);
    return live;
}

static int wifi_wpa_pidfile(void) {
    char b[16];
    return wifi_read_file("/tmp/wpa_supplicant.pid", b, sizeof(b)) > 0 ? wifi_atoi(b) : 0;
}

/* Two wpa_supplicant on wlan0 break each other's 4-way handshake (the network
 * ends up TEMP-DISABLED as if the password were wrong). Instances left over
 * by a driver reload, or started before the control socket appeared, are
 * invisible to the pidfile: find every one in /proc before starting anew.
 * -B daemonizes through two forks, so repeat until none is left. */
static void wifi_kill_stale_wpa(void) {
    for (int i = 0; i < 10 && wifi_wpa_scan(1, 0); i++) sleep_ms(20);
    sc1(10, (long)WIFI_CTRL "/wlan0"); /* stale socket of a killed instance */
    sc1(10, (long)"/tmp/wpa_supplicant.pid");
}

/* Safety net, every few seconds while no start is in progress: if a second
 * daemon slipped through, keep the one that owns the pidfile and the
 * control socket (the last one started) and kill the others. */
static void wifi_dedupe_wpa(void) {
    if (wifi_wpa_scan(0, 0) <= 1) return;
    int keep = wifi_wpa_pidfile();
    wifi_wpa_scan(1, keep > 1 ? keep : 0);
    if (keep <= 1) { sc1(10, (long)WIFI_CTRL "/wlan0"); sc1(10, (long)"/tmp/wpa_supplicant.pid"); return; }
    /* the fight left the network TEMP-DISABLED: reload it, then connect */
    if (wifi_daemon_running()) wifi_cli(WJ_RECONF, "reconfigure", 0);
}

static void wifi_start_daemon(void) {
    static char *argv[] = { "wpa_supplicant", "-B", "-i", "wlan0", "-D", "nl80211",
                            "-c", WIFI_CONF, "-P", "/tmp/wpa_supplicant.pid", 0 };
    if (wifi_job_pid && wifi_job_busy()) return;
    wifi_kill_stale_wpa();
    wifi_write_conf();
    sc3(39, (long)WIFI_CTRL, 0700, 0);
    if (wifi_job_start(WJ_START, "/system/bin/wpa_supplicant", argv)) {
        wifi_state = WST_STARTING;
        wifi_msg = "AVVIO WI-FI...";
    }
}

/* Per-network IPv4 settings, as on the PS Vita: a saved network uses DHCP
 * unless it has a line in WIFI_IPCFG ("ssid<TAB>ip<TAB>mask<TAB>gw<TAB>dns"). */
#define WIFI_IPCFG WIFI_DIR "/ipcfg.txt"
#define WIFI_IPCFG_MAX 16
typedef struct { char ssid[33], ip[16], mask[16], gw[16], dns[16]; } wifi_ipcfg_t;
static wifi_ipcfg_t wifi_ipcfg[WIFI_IPCFG_MAX];
static int wifi_ipcfg_cnt, wifi_ipcfg_loaded;

/* a.b.c.d with every part 0..255: also keeps the shell command safe */
static int wifi_ip_valid(const char *s) {
    int parts = 0;
    while (parts < 4) {
        int v = 0, d = 0;
        while (*s >= '0' && *s <= '9' && d < 4) { v = v * 10 + (*s++ - '0'); d++; }
        if (!d || d > 3 || v > 255) return 0;
        parts++;
        if (parts < 4) { if (*s != '.') return 0; s++; }
    }
    return *s == 0;
}

static void wifi_ipcfg_load(void) {
    static char buf[WIFI_IPCFG_MAX * 110 + 16];
    wifi_ipcfg_loaded = 1;
    wifi_ipcfg_cnt = 0;
    if (wifi_read_file(WIFI_IPCFG, buf, sizeof(buf)) <= 0) return;
    char *p = buf;
    while (*p && wifi_ipcfg_cnt < WIFI_IPCFG_MAX) {
        wifi_ipcfg_t *c = &wifi_ipcfg[wifi_ipcfg_cnt];
        char *f[5] = { c->ssid, c->ip, c->mask, c->gw, c->dns };
        int caps[5] = { 33, 16, 16, 16, 16 };
        for (int k = 0; k < 5; k++) {
            int n = 0;
            while (*p && *p != '\t' && *p != '\n') { if (n < caps[k] - 1) f[k][n++] = *p; p++; }
            f[k][n] = 0;
            if (*p == '\t') p++;
        }
        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
        if (c->ssid[0] && wifi_ip_valid(c->ip) && wifi_ip_valid(c->mask) && wifi_ip_valid(c->gw) &&
            (!c->dns[0] || wifi_ip_valid(c->dns)))
            wifi_ipcfg_cnt++;
    }
}

static void wifi_ipcfg_save(void) {
    static char out[WIFI_IPCFG_MAX * 110 + 16];
    wbuf_t b = { out, 0, sizeof(out) };
    out[0] = 0;
    for (int i = 0; i < wifi_ipcfg_cnt; i++) {
        wb_add(&b, wifi_ipcfg[i].ssid); wb_char(&b, '\t');
        wb_add(&b, wifi_ipcfg[i].ip);   wb_char(&b, '\t');
        wb_add(&b, wifi_ipcfg[i].mask); wb_char(&b, '\t');
        wb_add(&b, wifi_ipcfg[i].gw);   wb_char(&b, '\t');
        wb_add(&b, wifi_ipcfg[i].dns);  wb_char(&b, '\n');
    }
    sc3(39, (long)WIFI_DIR, 0700, 0);
    wifi_write_file(WIFI_IPCFG, out, b.n);
}

static int wifi_ipcfg_find(const char *ssid) {
    if (!wifi_ipcfg_loaded) wifi_ipcfg_load();
    for (int i = 0; i < wifi_ipcfg_cnt; i++)
        if (wifi_streq(wifi_ipcfg[i].ssid, ssid)) return i;
    return -1;
}

/* cfg == 0: back to DHCP for this network */
static void wifi_ipcfg_set(const char *ssid, const wifi_ipcfg_t *cfg) {
    int i = wifi_ipcfg_find(ssid);
    if (!cfg) {
        if (i < 0) return;
        for (int k = i + 1; k < wifi_ipcfg_cnt; k++) wifi_ipcfg[k - 1] = wifi_ipcfg[k];
        wifi_ipcfg_cnt--;
    } else {
        if (i < 0) {
            if (wifi_ipcfg_cnt == WIFI_IPCFG_MAX) return;
            i = wifi_ipcfg_cnt++;
        }
        wifi_ipcfg[i] = *cfg;
        wifi_strcpy(wifi_ipcfg[i].ssid, ssid, sizeof(wifi_ipcfg[i].ssid));
    }
    wifi_ipcfg_save();
}

static void wifi_stop_dhcp(void) {
    wifi_kill_pidfile("/tmp/udhcpc.pid");
    /* drop the address and with it the Wi-Fi default route: traffic moves
     * to the SIM data link (ccmni0) at once */
    static char *flush[] = { "ifconfig", "wlan0", "0.0.0.0", 0 };
    wifi_spawn("/bin/busybox", flush, 0);
    sc1(10, (long)WIFI_IPFILE);
    wifi_ip[0] = 0;
}

static void wifi_start_dhcp(void) {
    static char *argv[] = { "udhcpc", "-i", "wlan0", "-b", "-S", "-s", WIFI_DHCP_SH,
                            "-p", "/tmp/udhcpc.pid", "-t", "6", "-T", "3", 0 };
    wifi_write_dhcp_script();
    wifi_stop_dhcp();
    wifi_dhcp_started = now_ms();
    int sc = wifi_ipcfg_find(wifi_cur_ssid);
    if (sc >= 0) {
        /* static address: same steps as the DHCP script, values checked by wifi_ip_valid */
        static char cmd[512];
        wifi_ipcfg_t *c = &wifi_ipcfg[sc];
        wbuf_t b = { cmd, 0, sizeof(cmd) };
        cmd[0] = 0;
        wb_add(&b, "ifconfig wlan0 "); wb_add(&b, c->ip); wb_add(&b, " netmask "); wb_add(&b, c->mask);
        wb_add(&b, " up; route del default dev wlan0 2>/dev/null; route add default gw "); wb_add(&b, c->gw);
        wb_add(&b, " dev wlan0; mkdir -p /etc; : > /etc/resolv.conf; ");
        if (c->dns[0]) { wb_add(&b, "echo nameserver "); wb_add(&b, c->dns); wb_add(&b, " >> /etc/resolv.conf; "); }
        wb_add(&b, "echo nameserver 1.1.1.1 >> /etc/resolv.conf; echo nameserver 8.8.8.8 >> /etc/resolv.conf; echo ");
        wb_add(&b, c->ip); wb_add(&b, " > " WIFI_IPFILE);
        static char *argv[] = { "sh", "-c", 0, 0 };
        argv[2] = cmd;
        wifi_spawn("/bin/busybox", argv, 0);
        wifi_state = WST_DHCP;
        wifi_msg = "IP STATICO...";
        return;
    }
    long pid = wifi_spawn("/bin/busybox", argv, 0);
    (void)pid; /* udhcpc -b backgrounds itself; the pidfile tracks it */
    wifi_state = WST_DHCP;
    wifi_msg = "RICHIESTA INDIRIZZO IP...";
}

static void wifi_scan(void) {
    if (wifi_state < WST_IDLE) return;
    if (wifi_cli(WJ_SCAN, "scan", 0)) {
        wifi_scanning = 1;
        wifi_last_scan = now_ms();
        wifi_msg = "RICERCA RETI...";
    }
}

/* Connect to saved[idx]: move it to the top (highest priority), rewrite
 * the configuration, reconfigure the daemon and select it. */
static void wifi_connect_saved(int idx) {
    if (idx < 0 || idx >= wifi_saved_cnt) return;
    wifi_net_t n = wifi_saved[idx];
    for (int i = idx; i > 0; i--) wifi_saved[i] = wifi_saved[i - 1];
    wifi_saved[0] = n;
    wifi_save_list();
    wifi_write_conf();
    wifi_target = 0;
    wifi_wrong_key = 0;
    wifi_strcpy(wifi_cur_ssid, n.ssid, sizeof(wifi_cur_ssid));
    wifi_connect_since = now_ms();
    wifi_stop_dhcp();
    wifi_state = WST_CONNECTING;
    wifi_msg = "CONNESSIONE IN CORSO...";
    if (wifi_daemon_running()) {
        wifi_cli(WJ_RECONF, "reconfigure", 0);
    } else if (wifi_iface_present() && !wifi_job_busy()) {
        wifi_start_daemon();
    } else {
        /* Let the normal startup path wait for the interface before starting WPA. */
        wifi_state = WST_LOADING;
        wifi_loading_since = now_ms();
    }
}

/* Save (or update) a network from the password screen and connect. */
static void wifi_add_and_connect(const char *ssid, int sec, const char *pass, int hidden) {
    int i = wifi_find_saved(ssid);
    if (i < 0) {
        if (wifi_saved_cnt >= WIFI_MAX_SAVED) wifi_saved_cnt = WIFI_MAX_SAVED - 1; /* drop the oldest */
        i = wifi_saved_cnt++;
    }
    wifi_strcpy(wifi_saved[i].ssid, ssid, sizeof(wifi_saved[i].ssid));
    wifi_strcpy(wifi_saved[i].pass, pass, sizeof(wifi_saved[i].pass));
    wifi_saved[i].sec = sec;
    wifi_saved[i].hidden = hidden;
    wifi_connect_saved(i);
}

static void wifi_forget(int idx) {
    if (idx < 0 || idx >= wifi_saved_cnt) return;
    int was_current = wifi_streq(wifi_saved[idx].ssid, wifi_cur_ssid);
    for (int i = idx; i < wifi_saved_cnt - 1; i++) wifi_saved[i] = wifi_saved[i + 1];
    wifi_saved_cnt--;
    wifi_save_list();
    wifi_write_conf();
    if (was_current) { wifi_stop_dhcp(); wifi_cur_ssid[0] = 0; wifi_state = WST_IDLE; }
    wifi_msg = "RETE DIMENTICATA";
    if (wifi_daemon_running()) wifi_cli(WJ_RECONF, "reconfigure", 0);
    for (int a = 0; a < wifi_ap_cnt; a++) wifi_aps[a].saved = wifi_find_saved(wifi_aps[a].ssid);
}

static void wifi_set_enabled(int on) {
    wifi_enabled = on;
    if (!on) {
        sc3(39, (long)WIFI_DIR, 0700, 0);
        wifi_write_file(WIFI_OFF_FLAG, "1\n", 2);
        wifi_stop_dhcp();
        wifi_kill_pidfile("/tmp/wpa_supplicant.pid");
        /* also instances the pidfile no longer names (after a driver error
         * several were left running and kept the next start from connecting) */
        wifi_kill_stale_wpa();
        wifi_state = WST_OFF;
        wifi_ap_cnt = 0;
        wifi_cur_ssid[0] = 0;
        wifi_msg = "WI-FI DISATTIVATO";
        return;
    }
    sc1(10, (long)WIFI_OFF_FLAG);
    sc1(10, (long)"/persist/wifi_disabled");
    sc1(10, (long)"/persist/wifi_crashed");
    wifi_msg = "ATTIVAZIONE...";
    wifi_state = WST_LOADING;
    wifi_loading_since = now_ms();
    if (!wifi_iface_present()) wifi_reload_driver();
}

/* ------------------------------------------------------------- parsing */
/* wpa_cli scan_results: "bssid\tfreq\tsignal\tflags\tssid" */
static int wifi_parse_flags(const char *f) {
    int wpa = wifi_contains(f, "[WPA-"), wpa2 = wifi_contains(f, "[WPA2-") || wifi_contains(f, "[RSN-");
    int sae = wifi_contains(f, "SAE"), psk = wifi_contains(f, "PSK"), eap = wifi_contains(f, "EAP");
    if (eap && !psk && !sae) return WSEC_ENT;
    if (sae && !psk) return WSEC_WPA3;
    if (sae && psk) return WSEC_WPA2_WPA3;
    if (wpa && wpa2) return WSEC_WPA_WPA2;
    if (wpa2) return WSEC_WPA2;
    if (wpa) return WSEC_WPA;
    if (wifi_contains(f, "[WEP]")) return WSEC_WEP;
    return WSEC_OPEN;
}

/* wpa_cli prints SSIDs with printf_encode(): \xNN, \\, \", \e, \n, \r, \t. */
static void wifi_ssid_decode(char *dst, const char *s, int cap) {
    int n = 0;
    while (*s && n < cap - 1) {
        if (s[0] == '\\' && s[1]) {
            s++;
            if (*s == 'x' && s[1] && s[2]) {
                int v = 0;
                for (int k = 1; k <= 2; k++) {
                    char c = s[k];
                    v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
                }
                dst[n++] = (char)v;
                s += 3;
                continue;
            }
            dst[n++] = *s == 'n' ? '\n' : *s == 't' ? '\t' : *s == 'r' ? '\r' : *s == 'e' ? 27 : *s;
            s++;
            continue;
        }
        dst[n++] = *s++;
    }
    dst[n] = 0;
}

static void wifi_parse_results(char *t) {
    wifi_ap_cnt = 0;
    char *line = t;
    while (*line) {
        char *end = line;
        while (*end && *end != '\n') end++;
        char save = *end;
        *end = 0;
        char *f[5] = { line, 0, 0, 0, 0 };
        int k = 1;
        for (char *p = line; *p && k < 5; p++) if (*p == '\t') { *p = 0; f[k++] = p + 1; }
        /* bssid 00:00:00:00:00:00 = the firmware's fake "NVRAM WARNING" beacon */
        if (k == 5 && f[0][2] == ':' && f[4][0] && !wifi_startswith(f[0], "00:00:00:00:00:00")) {
            char ssid[33];
            wifi_ssid_decode(ssid, f[4], sizeof(ssid));
            int sig = wifi_atoi(f[2]), j;
            for (j = 0; j < wifi_ap_cnt; j++) if (wifi_streq(wifi_aps[j].ssid, ssid)) break;
            if (j == wifi_ap_cnt && wifi_ap_cnt < WIFI_MAX_AP) {
                wifi_strcpy(wifi_aps[j].ssid, ssid, sizeof(wifi_aps[j].ssid));
                wifi_aps[j].signal = -200;
                wifi_ap_cnt++;
            }
            if (j < wifi_ap_cnt && sig > wifi_aps[j].signal) {
                wifi_aps[j].signal = sig;
                wifi_aps[j].freq = wifi_atoi(f[1]);
                wifi_aps[j].sec = wifi_parse_flags(f[3]);
            }
        }
        *end = save;
        line = *end ? end + 1 : end;
    }
    /* strongest first */
    for (int a = 1; a < wifi_ap_cnt; a++)
        for (int b = a; b > 0 && wifi_aps[b].signal > wifi_aps[b - 1].signal; b--) {
            wifi_ap_t tmp = wifi_aps[b]; wifi_aps[b] = wifi_aps[b - 1]; wifi_aps[b - 1] = tmp;
        }
    for (int a = 0; a < wifi_ap_cnt; a++) wifi_aps[a].saved = wifi_find_saved(wifi_aps[a].ssid);
}

static const char *wifi_field(const char *t, const char *key, char *out, int cap) {
    int kl = wifi_strlen(key);
    for (const char *l = t; *l; ) {
        if (wifi_startswith(l, key) && l[kl] == '=') {
            int n = 0;
            for (const char *v = l + kl + 1; *v && *v != '\n' && n < cap - 1; v++) out[n++] = *v;
            out[n] = 0;
            return out;
        }
        while (*l && *l != '\n') l++;
        if (*l) l++;
    }
    out[0] = 0;
    return 0;
}

/* 0..4 bars, Android-like thresholds */
static int wifi_bars(int dbm) {
    if (dbm >= -55) return 4;
    if (dbm >= -66) return 3;
    if (dbm >= -77) return 2;
    if (dbm >= -88) return 1;
    return 0;
}

/* -------------------------------------------------------------- driver */
static void wifi_reload_driver(void) {
    /* Same guard as boot: a marker in /persist detects a load that hangs. */
    if (wifi_exists("/persist/wifi_loading") || wifi_iface_present()) return;
    write_file_str("/persist/wifi_loading", "1\n");
    sc1(36, 0);
    wifi_mark_set_at = now_ms() ? now_ms() : 1;
    long pid = sc1(2, 0);
    if (pid == 0) {
        int wfd = (int)sc3(5, (long)"/system/lib/modules/wlan_mt.ko", 0, 0);
        if (wfd >= 0) sc3(379 /* finit_module */, wfd, (long)"", 0);
        sc1(1, 0);
    }
}

/* ------------------------------------------------------------ main loop */
static char wifi_txt[16384];

static void wifi_init(void) {
    wifi_load_list();
    wifi_enabled = !wifi_exists(WIFI_OFF_FLAG);
    wifi_state = wifi_enabled ? WST_LOADING : WST_OFF;
    wifi_loading_since = now_ms();
    /* the boot guard skipped the driver: say so instead of "loading" forever */
    if (wifi_enabled && !wifi_iface_present() &&
        (wifi_exists("/persist/wifi_disabled") || wifi_exists("/persist/wifi_crashed"))) {
        wifi_state = WST_FAILED;
        wifi_msg = "WI-FI FERMATO DOPO UN ERRORE: SPEGNI E RIACCENDI";
    }
}

static void wifi_poll(unsigned now) {
    /* Only reap our own wifi_job_pid so we never steal exit status from
     * curl (browser), ntpd, dropbear, or ftpd child processes. */
    if (wifi_job_pid > 0) {
        int st;
        long r = sc4(114, wifi_job_pid, (long)&st, 1 /* WNOHANG */, 0);
        if (r == wifi_job_pid || r == -10 /* ECHILD */) wifi_job_pid = -wifi_job_pid;
    }
    if (!wifi_enabled) return;

    /* Duplicate wpa_supplicant on wlan0 never connect (each one undoes the
     * other's handshake). Check every 3 s whatever the state machine is
     * doing (a stuck job used to skip this for good), except while the
     * daemon itself is being started. */
    {
        static unsigned next_dedupe;
        if ((int)(now - next_dedupe) >= 0 && !(wifi_job_kind == WJ_START && wifi_job_pid > 0)) {
            next_dedupe = now + 3000;
            wifi_dedupe_wpa();
        }
    }

    /* finished job? */
    if (wifi_job_pid && !wifi_job_busy()) {
        int kind = wifi_job_kind;
        wifi_job_pid = 0;
        wifi_job_kind = WJ_NONE;
        wifi_read_file(WIFI_OUT, wifi_txt, sizeof(wifi_txt));
        char v[64];
        if (kind == WJ_START) {
            if (wifi_state == WST_STARTING) {
                wifi_state = wifi_target >= 0 ? WST_CONNECTING : WST_IDLE;
                if (wifi_state == WST_IDLE) wifi_msg = wifi_saved_cnt ? "RICERCA RETI SALVATE..." : "PRONTO";
                wifi_next_poll = now + 500;
            }
            wifi_scan();
            return;
        } else if (kind == WJ_SCAN) {
            wifi_scan_at = now + 3500;
        } else if (kind == WJ_RESULTS) {
            wifi_parse_results(wifi_txt);
            wifi_scanning = 0;
            if (wifi_state == WST_IDLE && wifi_saved_cnt > 0 && !opt_airplane) {
                /* Auto-connect to highest-priority saved network in range (PSP style!) */
                int best = -1;
                for (int i = 0; i < wifi_ap_cnt; i++) {
                    if (wifi_aps[i].saved >= 0 && (best < 0 || wifi_aps[i].saved < best))
                        best = wifi_aps[i].saved;
                }
                if (best >= 0) {
                    wifi_connect_saved(best);
                    return;
                }
            }
            if (wifi_state != WST_CONNECTING && wifi_state != WST_DHCP)
                wifi_msg = wifi_ap_cnt ? "" : "NESSUNA RETE TROVATA";
        } else if (kind == WJ_RECONF) {
            if (wifi_target >= 0) {
                char id[4] = { (char)('0' + wifi_target), 0, 0, 0 };
                wifi_cli(WJ_SELECT, "select_network", id);
                return;
            }
        } else if (kind == WJ_STATUS) {
            wifi_field(wifi_txt, "wpa_state", v, sizeof(v));
            int completed = wifi_streq(v, "COMPLETED");
            char ssid[40];
            if (wifi_field(wifi_txt, "ssid", ssid, sizeof(ssid)) && completed)
                wifi_ssid_decode(wifi_cur_ssid, ssid, sizeof(wifi_cur_ssid));
            if (completed) {
                if (wifi_state == WST_CONNECTING || wifi_state == WST_IDLE || wifi_state == WST_FAILED) {
                    wifi_target = -1;
                    wifi_start_dhcp();
                }
                char ipb[24];
                if (wifi_read_file(WIFI_IPFILE, ipb, sizeof(ipb)) > 0) {
                    int n = 0;
                    while (ipb[n] && ipb[n] != '\n' && n < 19) n++;
                    ipb[n] = 0;
                    wifi_strcpy(wifi_ip, ipb, sizeof(wifi_ip));
                    if (wifi_state != WST_CONNECTED) { wifi_state = WST_CONNECTED; wifi_msg = "CONNESSO"; }
                } else if (wifi_state == WST_CONNECTED) {
                    wifi_state = WST_DHCP;
                } else if (wifi_state == WST_DHCP && now - wifi_dhcp_started >= 20000u) {
                    wifi_msg = "WI-FI ASSOCIATO, DHCP SENZA INDIRIZZO";
                }
            } else {
                if (wifi_state == WST_CONNECTED || wifi_state == WST_DHCP) {
                    wifi_stop_dhcp();
                    wifi_state = WST_IDLE;
                    wifi_msg = "CONNESSIONE PERSA";
                }
                if (wifi_state == WST_CONNECTING) {
                    if (now - wifi_connect_since > 30000) {
                        wifi_state = WST_FAILED;
                        wifi_msg = wifi_wrong_key ? "PASSWORD ERRATA" : "CONNESSIONE NON RIUSCITA";
                    } else {
                        wifi_cli(WJ_LIST, "list_networks", 0);
                        return;
                    }
                }
            }
            if (completed) { wifi_cli(WJ_SIGNAL, "signal_poll", 0); return; }
        } else if (kind == WJ_SIGNAL) {
            if (wifi_field(wifi_txt, "RSSI", v, sizeof(v))) wifi_cur_signal = wifi_atoi(v);
        } else if (kind == WJ_LIST) {
            /* "0\tssid\tbssid\t[CURRENT]" ; a wrong key shows [TEMP-DISABLED] */
            const char *l0 = wifi_txt;
            while (*l0 && !(l0[0] == '0' && l0[1] == '\t' && (l0 == wifi_txt || l0[-1] == '\n'))) l0++;
            int temp_disabled = 0;
            for (const char *q = l0; *l0 && *q && *q != '\n'; q++)
                if (wifi_startswith(q, "TEMP-DISABLED")) temp_disabled = 1;
            if (temp_disabled) {
                wifi_wrong_key = 1;
                wifi_state = WST_FAILED;
                wifi_msg = "PASSWORD ERRATA";
            }
        }
    }
    if (wifi_job_pid) return;

    /* driver / daemon bring-up */
    if (wifi_state == WST_LOADING) {
        if (!wifi_iface_present() && now - wifi_loading_since > 30000) {
            wifi_state = WST_FAILED;
            wifi_msg = "IL CHIP WI-FI NON RISPONDE";
            return;
        }
        if (wifi_iface_present()) {
            if (wifi_daemon_running()) { wifi_state = WST_IDLE; wifi_scan(); }
            else wifi_start_daemon();
        }
        return;
    }
    if (wifi_state == WST_STARTING) return;
    if (!wifi_daemon_running()) {
        if (wifi_iface_present() && now > wifi_next_poll) { wifi_next_poll = now + 5000; wifi_start_daemon(); }
        return;
    }

    if (wifi_scanning && wifi_scan_at && now >= wifi_scan_at) {
        wifi_scan_at = 0;
        wifi_cli(WJ_RESULTS, "scan_results", 0);
        return;
    }
    if (wifi_state == WST_IDLE && wifi_saved_cnt > 0 && !opt_airplane &&
        !wifi_scanning && now - wifi_last_scan >= 15000u) {
        wifi_scan();
        if (wifi_scanning) return;
    }
    if (now >= wifi_next_poll) {
        wifi_next_poll = now + (wifi_state == WST_CONNECTING || wifi_state == WST_DHCP ? 1500 : 4000);
        wifi_cli(WJ_STATUS, "status", 0);
    }
}

/* ------------------------------------------------------------- icons */
/* 4 bars like the PSP/Android status bar. mode 0: Wi-Fi off (nothing),
 * 1: on but not connected (hollow), 2: connected (filled up to bars). */
static void draw_wifi_bars(uint16_t *dst, int x, int y, int bars, int mode, int scale) {
    if (mode == 0) return;
    for (int i = 0; i < 4; i++) {
        int h = (6 + i * 4) * scale, w = 5 * scale;
        int bx = x + i * 8 * scale, by = y + 18 * scale - h;
        if (mode == 2 && i < bars) fill_rect(dst, bx, by, w, h, 235, 248, 255, 245);
        else draw_border(dst, bx, by, w, h, 1, 235, 248, 255, mode == 2 ? 120 : 170);
    }
}

static void draw_padlock(uint16_t *dst, int x, int y, int r, int g, int b) {
    draw_border(dst, x + 4, y, 12, 12, 3, r, g, b, 240);      /* shackle */
    fill_rect(dst, x, y + 10, 20, 16, r, g, b, 240);          /* body */
    fill_rect(dst, x + 8, y + 15, 4, 6, 20, 20, 30, 220);     /* keyhole */
}

/* Status bar icon (phone chrome + XMB). */
static void draw_wifi_status_icon(uint16_t *dst, int x, int y) {
    if (!wifi_enabled || wifi_state == WST_OFF) return;
    int connected = wifi_state == WST_CONNECTED || wifi_state == WST_DHCP;
    draw_wifi_bars(dst, x, y, connected ? wifi_bars(wifi_cur_signal) : 0, connected ? 2 : 1, 1);
}

#endif
