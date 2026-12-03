/*
 * ntp_sync.h - Automatic NTP date/time synchronization over Wi-Fi or 4G.
 *
 * Uses BusyBox `ntpd -n -q` in a non-blocking background child process whenever
 * a default route exists (Wi-Fi, 4G/cellular, or USB net), then updates the UI
 * clock from CLOCK_REALTIME converted to Europe/Rome (CET/CEST with EU DST).
 */
#ifndef NTP_SYNC_H
#define NTP_SYNC_H

static int opt_ntp = 1;            /* 1 = ATTIVO (default), 0 = DISATTIVO */
static int ntp_synced = 0;         /* 0 = not yet, 1 = synced */
static long ntp_pid = -1;          /* running busybox ntpd child pid */
static unsigned ntp_next_try = 0;  /* ms timestamp for next retry/resync */
static unsigned ntp_started_at = 0;

static int ntp_is_leap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

/* Day of week for (y, m, d): 0=Sunday .. 6=Saturday (Sakamoto's algorithm). */
static int ntp_dow(int y, int m, int d) {
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static int ntp_last_sunday(int y, int m) {
    int dow = ntp_dow(y, m, 31);
    return 31 - dow;
}

static void ntp_epoch_to_ymdhms(uint32_t sec, int *Y, int *M, int *D, int *h, int *m, int *s) {
    uint32_t days = sec / 86400u;
    uint32_t rem = sec % 86400u;
    *h = (int)(rem / 3600u); rem %= 3600u;
    *m = (int)(rem / 60u);
    *s = (int)(rem % 60u);

    int y = 1970;
    for (;;) {
        uint32_t dy = ntp_is_leap(y) ? 366u : 365u;
        if (days < dy) break;
        days -= dy;
        y++;
    }
    static const uint32_t md[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    int mo = 1;
    for (int i = 0; i < 12; i++) {
        uint32_t dm = md[i] + (i == 1 && ntp_is_leap(y) ? 1u : 0u);
        if (days < dm) { mo = i + 1; break; }
        days -= dm;
    }
    *Y = y; *M = mo; *D = (int)days + 1;
}

/* Convert UTC Unix epoch -> Europe/Rome (UTC+1 winter, UTC+2 summer EU DST). */
static void ntp_apply_system_clock(void) {
    long ts[2] = { 0, 0 };
    if (sc3(263, 0 /* CLOCK_REALTIME */, (long)ts, 0) < 0) return;
    uint32_t utc = (uint32_t)ts[0];
    if (utc < 1700000000u) return; /* ignore unset 1970 clock */

    int y, mo, d, h, mi, se;
    ntp_epoch_to_ymdhms(utc, &y, &mo, &d, &h, &mi, &se);
    int dst = 0;
    if (mo > 3 && mo < 10) {
        dst = 1;
    } else if (mo == 3) {
        int ls = ntp_last_sunday(y, 3);
        if (d > ls || (d == ls && h >= 1)) dst = 1;
    } else if (mo == 10) {
        int ls = ntp_last_sunday(y, 10);
        if (d < ls || (d == ls && h < 1)) dst = 1;
    }
    uint32_t local = utc + (dst ? 7200u : 3600u);
    ntp_epoch_to_ymdhms(local, &y, &mo, &d, &h, &mi, &se);
    clk_day  = d;
    clk_mon  = mo;
    clk_hour = h;
    clk_min  = mi;
    clk_sec  = se;
}

/* Returns 1 if Wi-Fi is connected OR kernel has any IPv4 default route (4G/Wi-Fi). */
static int ntp_has_network(void) {
    if (wifi_state == WST_CONNECTED) return 1;
    int fd = (int)sc3(5, (long)"/proc/net/route", 0, 0);
    if (fd < 0) return 0;
    char buf[1024];
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    /* Each route line: Iface\tDestination\tGateway... Default route has Destination == "00000000". */
    const char *p = buf;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
    while (*p) {
        while (*p && *p != '\t' && *p != '\n') p++;
        if (*p == '\t') {
            p++;
            int z = 1;
            for (int i = 0; i < 8; i++) if (p[i] != '0') { z = 0; break; }
            if (z && p[8] == '\t') return 1;
        }
        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
    }
    return 0;
}

static const char *ntp_status_str(void) {
    if (!opt_ntp) return "OFF (MANUALE)";
    if (ntp_pid > 0) return "SINCRONIZZAZIONE...";
    if (ntp_synced) return "ON (SINCRONIZZATA)";
    return "ON (ATTESA RETE)";
}

static void ntp_toggle(void) {
    opt_ntp = !opt_ntp;
    if (opt_ntp) {
        ntp_synced = 0;
        ntp_next_try = 0;
    } else if (ntp_pid > 0) {
        sc3(37, ntp_pid, 9 /* SIGKILL */, 0);
    }
}

static void ntp_poll(unsigned now) {
    if (ntp_pid > 0) {
        int st = 0;
        long r = sc4(114, ntp_pid, (long)&st, 1 /* WNOHANG */, 0);
        if (r == ntp_pid || r == -10 /* ECHILD */) {
            ntp_pid = -1;
            if (r == -10 || ((st & 0xff) == 0 && ((st >> 8) & 0xff) == 0)) {
                ntp_synced = 1;
                ntp_apply_system_clock();
                ntp_next_try = now + 21600000u; /* re-sync in 6 hours */
            } else {
                ntp_next_try = now + 30000u;    /* retry in 30 s */
            }
        } else if (now - ntp_started_at > 20000u) {
            /* Timeout after 20 s so ntpd never hangs forever */
            sc3(37, ntp_pid, 9 /* SIGKILL */, 0);
        }
        return;
    }

    if (!opt_ntp) return;

    if (ntp_synced) {
        static unsigned last_clk_refresh;
        if (!last_clk_refresh || now - last_clk_refresh >= 10000u) {
            last_clk_refresh = now ? now : 1;
            ntp_apply_system_clock();
        }
    }

    if (ntp_next_try && (int)(now - ntp_next_try) < 0) return;
    if (!ntp_has_network()) return;

    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        const char *argv[] = {
            "/bin/busybox", "ntpd", "-n", "-q",
            "-p", "pool.ntp.org",
            "-p", "time.google.com",
            "-p", "216.239.35.0",
            (const char *)0
        };
        const char *envp[] = { "PATH=/bin:/sbin:/usr/bin", (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid > 0) {
        ntp_pid = pid;
        ntp_started_at = now;
    } else {
        ntp_next_try = now + 30000u;
    }
}

#endif
