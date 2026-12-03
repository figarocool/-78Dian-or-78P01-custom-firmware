/*
 * mt6592_bt.h - Bluetooth manager for MUCH 78P01 (MT6592 CONNSYS + BlueZ).
 *
 * Mirrors mt6592_wifi.h: never blocks PID 1, runs BlueZ helpers (hciconfig,
 * hcitool, bluetoothctl) in background jobs and polls via wait4(WNOHANG).
 */
#ifndef MT6592_BT_H
#define MT6592_BT_H

#define BT_DIR      "/persist/bt"
#define BT_OFF_FLAG BT_DIR "/off"
#define BT_OUT      "/tmp/bt_job.txt"
#define BT_MAX_DEVS 16

typedef struct {
    char mac[20];
    char name[36];
    int  paired;
    int  connected;
} bt_dev_t;

enum { BST_OFF = 0, BST_STARTING, BST_IDLE, BST_SCANNING, BST_CONNECTING, BST_CONNECTED, BST_FAILED };
enum { BJ_NONE = 0, BJ_START, BJ_SCAN, BJ_CONNECT };

static int  bt_enabled = 0;
static int  bt_discoverable = 1;
static int  bt_state = BST_OFF;
static const char *bt_msg = "DISATTIVATO";
static bt_dev_t bt_devs[BT_MAX_DEVS];
static int  bt_dev_cnt = 0;
static int  bt_target = -1;
static long bt_job_pid = 0;
static int  bt_job_kind = BJ_NONE;
static char bt_txt[4096];

static void bt_strcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int bt_exists(const char *p) {
    int fd = (int)sc3(5, (long)p, 0, 0);
    if (fd >= 0) { sc1(6, fd); return 1; }
    return 0;
}

static int bt_job_start(int kind, const char *cmd) {
    if (bt_job_pid > 0) return 0;
    long pid = sc1(2, 0);
    if (pid == 0) {
        int out = (int)sc3(5, (long)BT_OUT, 01101, 0644);
        if (out >= 0) { sc3(63, out, 1, 0); sc3(63, out, 2, 0); sc1(6, out); }
        const char *argv[] = { "/bin/busybox", "sh", "-c", cmd, (const char *)0 };
        const char *envp[] = { "PATH=/system/bin:/bin:/sbin:/usr/bin", "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
        sc3(11, (long)argv[0], (long)argv, (long)envp);
        sc1(248, 127);
    }
    if (pid <= 0) return 0;
    bt_job_pid = pid;
    bt_job_kind = kind;
    return 1;
}

static void bt_power_set(int on) {
    bt_enabled = on ? 1 : 0;
    sc3(39, (long)BT_DIR, 0755, 0);
    if (!bt_enabled) {
        write_file_str(BT_OFF_FLAG, "1\n");
        bt_state = BST_OFF;
        bt_msg = "DISATTIVATO";
        bt_dev_cnt = 0;
        bt_job_start(BJ_NONE,
            "/system/bin/hciconfig hci0 down 2>/dev/null; "
            "killall obexd bluealsa bluetoothd dbus-daemon 2>/dev/null");
        return;
    }
    sc1(10, (long)BT_OFF_FLAG);
    bt_state = BST_STARTING;
    bt_msg = "ACCENSIONE CHIP BLUETOOTH...";
    bt_job_start(BJ_START,
        "if [ ! -d /sys/class/bluetooth/hci0 ]; then "
        "insmod /system/lib/modules/wlan_mt.ko 2>/dev/null; sleep 2; fi; "
        "mkdir -p /var/run/dbus /var/lib/bluetooth /persist/bt /mnt/internal; "
        "rm -f /var/run/dbus/system_bus_socket; "
        "killall obexd bluealsa bluetoothd dbus-daemon 2>/dev/null; "
        "/system/bin/hciconfig hci0 up 2>&1 && "
        "/system/bin/hciconfig hci0 piscan 2>/dev/null && "
        "(/system/bin/dbus-daemon --config-file=/system/etc/dbus-1/system.conf --fork 2>/dev/null; "
        " /system/bin/bluetoothd -n >/tmp/bluetoothd.log 2>&1 & "
        " sleep 1; "
        " /system/bin/bluealsa -p a2dp-source >/tmp/bluealsa.log 2>&1 & "
        " /system/bin/obexd -r /mnt/internal -a >/tmp/obexd.log 2>&1 & ); "
        "/system/bin/hciconfig hci0 2>&1");
}

static void bt_scan(void) {
    if (!bt_enabled || bt_job_pid > 0) return;
    bt_state = BST_SCANNING;
    bt_msg = "RICERCA DISPOSITIVI...";
    bt_job_start(BJ_SCAN, "/system/bin/hcitool scan --flush 2>&1");
}

static void bt_connect_dev(int idx) {
    if (!bt_enabled || idx < 0 || idx >= bt_dev_cnt || bt_job_pid > 0) return;
    bt_target = idx;
    bt_state = BST_CONNECTING;
    bt_msg = "CONNESSIONE IN CORSO...";
    static char cmd[160];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    const char *p = "printf 'pair ";
    while (*p && o < e) *o++ = *p++;
    p = bt_devs[idx].mac; while (*p && o < e) *o++ = *p++;
    p = "\\ntrust "; while (*p && o < e) *o++ = *p++;
    p = bt_devs[idx].mac; while (*p && o < e) *o++ = *p++;
    p = "\\nconnect "; while (*p && o < e) *o++ = *p++;
    p = bt_devs[idx].mac; while (*p && o < e) *o++ = *p++;
    p = "\\nquit\\n' | /system/bin/bluetoothctl 2>&1";
    while (*p && o < e) *o++ = *p++;
    *o = 0;
    bt_job_start(BJ_CONNECT, cmd);
}

static void bt_toggle_vis(void) {
    bt_discoverable = !bt_discoverable;
    if (bt_enabled && bt_job_pid <= 0) {
        bt_job_start(BJ_NONE, bt_discoverable
            ? "/system/bin/hciconfig hci0 piscan 2>/dev/null"
            : "/system/bin/hciconfig hci0 noscan 2>/dev/null");
    }
}

static void bt_parse_scan(const char *txt) {
    bt_dev_cnt = 0;
    const char *p = txt;
    while (*p && bt_dev_cnt < BT_MAX_DEVS) {
        while (*p == ' ' || *p == '\t') p++;
        /* Look for MAC address XX:XX:XX:XX:XX:XX */
        if (p[0] && p[1] && p[2] == ':' && p[5] == ':' && p[8] == ':' && p[11] == ':' && p[14] == ':') {
            bt_dev_t *d = &bt_devs[bt_dev_cnt];
            for (int i = 0; i < 17; i++) d->mac[i] = p[i];
            d->mac[17] = 0;
            p += 17;
            while (*p == ' ' || *p == '\t') p++;
            int n = 0;
            while (*p && *p != '\n' && *p != '\r' && n < 35) {
                char c = *p++;
                if (c >= 'a' && c <= 'z') c -= 32;
                d->name[n++] = (c >= 32 && c < 127) ? c : ' ';
            }
            d->name[n] = 0;
            if (!d->name[0]) bt_strcpy(d->name, d->mac, sizeof(d->name));
            d->paired = 0;
            d->connected = 0;
            bt_dev_cnt++;
        }
        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
    }
}

static void bt_init(void) {
    bt_enabled = !bt_exists(BT_OFF_FLAG) && bt_exists(BT_DIR);
    bt_state = BST_OFF;
    bt_msg = bt_enabled ? "PRONTO" : "DISATTIVATO";
    if (bt_enabled) bt_power_set(1);
}

static void draw_bt_status_icon(uint16_t *dst, int x, int y) {
    if (!bt_enabled) return;
    int active = (bt_state >= BST_IDLE && bt_state != BST_FAILED);
    uint8_t br = active ? 30 : 120, bg = active ? 130 : 100, bb = active ? 235 : 40;
    fill_rect(dst, x, y, 36, 26, br, bg, bb, 225);
    draw_border(dst, x, y, 36, 26, 1, 180, 235, 255, 235);
    draw_text(dst, x + 6, y + 6, "BT", 2, 255, 255, 255, 255);
}

static void bt_poll(void) {
    if (bt_job_pid <= 0) return;
    int st = 0;
    long r = sc4(114, bt_job_pid, (long)&st, 1 /* WNOHANG */, 0);
    if (r != bt_job_pid && r != -10) return;

    int kind = bt_job_kind;
    bt_job_pid = 0;
    bt_job_kind = BJ_NONE;

    bt_txt[0] = 0;
    int fd = (int)sc3(5, (long)BT_OUT, 0, 0);
    if (fd >= 0) {
        long n = sc3(3, fd, (long)bt_txt, sizeof(bt_txt) - 1);
        sc1(6, fd);
        if (n > 0) bt_txt[n] = 0;
    }

    if (kind == BJ_START) {
        if (md_contains(bt_txt, "UP RUNNING") || md_contains(bt_txt, "hci0")) {
            bt_state = BST_IDLE;
            bt_msg = "ATTIVO (HCI0 PRONTO)";
            bt_scan();
        } else {
            bt_state = BST_FAILED;
            bt_msg = "HCI0 NON TROVATO (ATTESA CONNSYS BT)";
        }
    } else if (kind == BJ_SCAN) {
        bt_parse_scan(bt_txt);
        bt_state = BST_IDLE;
        bt_msg = bt_dev_cnt ? "SCANSIONE COMPLETATA" : "NESSUN DISPOSITIVO TROVATO";
    } else if (kind == BJ_CONNECT) {
        if (md_contains(bt_txt, "Connection successful")) {
            if (bt_target >= 0 && bt_target < bt_dev_cnt) {
                bt_devs[bt_target].paired = 1;
                bt_devs[bt_target].connected = 1;
            }
            bt_state = BST_CONNECTED;
            bt_msg = "DISPOSITIVO CONNESSO";
        } else {
            bt_state = BST_IDLE;
            bt_msg = "ABBINAMENTO NON RIUSCITO";
        }
    }
}

static const char *bt_state_str(void) {
    if (!bt_enabled) return "OFF";
    if (bt_state == BST_CONNECTED) return "CONNESSO";
    if (bt_state == BST_SCANNING) return "SCANSIONE...";
    if (bt_state == BST_STARTING) return "AVVIO...";
    if (bt_state == BST_IDLE) return "ON (PRONTO)";
    return "ATTESA HCI";
}

#endif
