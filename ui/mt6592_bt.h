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
enum { BJ_NONE = 0, BJ_START, BJ_SCAN, BJ_CONNECT, BJ_CHECK, BJ_DISCONNECT };

/* Bluetooth headphones (A2DP via bluez-alsa): while connected, BT_AUDIO_CONF
 * makes alsa-lib "default" (games, PS1, browser, music and video players)
 * play on them. Firmware sounds and the ringer stay on the speaker. */
#define BT_AUDIO_CONF "/tmp/bt-audio.conf"
static char bt_audio_mac[20];
static char bt_audio_pcm[96];       /* bluez-alsa PCM object path */
static int  bt_vol = 60;            /* headphone volume 0..100 */
static unsigned bt_check_at;
static void bt_audio_clear(void);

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

static int bt_strcpy_eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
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
        bt_audio_clear();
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
        /* dbus authenticates by user name: without /etc/passwd every client
         * hangs. BlueZ and bluez-alsa look for /run/dbus. Pairings live in
         * /persist so headphones stay paired after a reboot. */
        "mkdir -p /etc /var/run/dbus /var/lib /persist/bt/lib /mnt/internal; "
        "[ -s /etc/passwd ] || printf 'root:x:0:0:root:/:/bin/sh\\nmessagebus:x:100:101::/:/bin/false\\n' > /etc/passwd; "
        "[ -s /etc/group ] || printf 'root:x:0:\\nmessagebus:x:101:\\n' > /etc/group; "
        "[ -e /run ] || ln -s /var/run /run; "
        "[ -e /var/lib/bluetooth ] || ln -s /persist/bt/lib /var/lib/bluetooth; "
        "mkdir -p /var/lib/bluealsa; "
        "rm -f /var/run/dbus/system_bus_socket; "
        "killall obexd bluealsa bluetoothd dbus-daemon 2>/dev/null; "
        "/system/bin/hciconfig hci0 up 2>&1 && "
        "/system/bin/hciconfig hci0 piscan 2>/dev/null && "
        "(/system/bin/dbus-daemon --config-file=/system/etc/dbus-1/system.conf --fork 2>/dev/null; "
        " /system/bin/bluetoothd -n >/tmp/bluetoothd.log 2>&1 & "
        " sleep 1; "
        /* the AAC (fdk-aac) codec crashes bluealsa on this build: SBC, aptX, LDAC, Opus */
        " /system/bin/bluealsa -p a2dp-source -c -AAC >/tmp/bluealsa.log 2>&1 & "
        " /system/bin/obexd -r /mnt/internal -a >/tmp/obexd.log 2>&1 & "
        " sleep 1; /system/bin/bluetoothctl --timeout 3 system-alias 'PSP PHONE' >/dev/null 2>&1 ); "
        "/system/bin/hciconfig hci0 2>&1");
}

static void bt_scan(void) {
    if (!bt_enabled || bt_job_pid > 0) return;
    bt_state = BST_SCANNING;
    bt_msg = "RICERCA DISPOSITIVI...";
    bt_job_start(BJ_SCAN, "/system/bin/bluetoothctl devices Paired 2>/dev/null; /system/bin/hcitool scan --flush 2>&1");
}

static int bt_mac_valid(const char *m) {
    for (int i = 0; i < 17; i++) {
        char c = m[i];
        if (i % 3 == 2) { if (c != ':') return 0; }
        else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return m[17] == 0;
}

static void bt_cat(char **o, char *e, const char *s) { while (*s && *o < e) *(*o)++ = *s++; **o = 0; }

static void bt_audio_clear(void) {
    sc1(10, (long)BT_AUDIO_CONF);
    bt_audio_mac[0] = 0;
    bt_audio_pcm[0] = 0;
}

static void bt_audio_write_conf(const char *mac) {
    static char conf[640];
    char *o = conf, *e = conf + sizeof(conf) - 1;
    bt_cat(&o, e, "pcm_type.bluealsa { lib \"/system/lib/alsa-lib/libasound_module_pcm_bluealsa.so\" }\n"
                  "ctl_type.bluealsa { lib \"/system/lib/alsa-lib/libasound_module_ctl_bluealsa.so\" }\n"
                  "pcm.!default {\n\ttype plug\n\tslave.pcm {\n\t\ttype bluealsa\n\t\tdevice \"");
    bt_cat(&o, e, mac);
    bt_cat(&o, e, "\"\n\t\tprofile \"a2dp\"\n\t\tcodec \"unchanged\"\n\t\tvolume \"unchanged\"\n"
                  "\t\tsoftvol \"unchanged\"\n\t\tdelay 0\n\t\tservice \"org.bluealsa\"\n\t}\n}\n");
    write_file_str(BT_AUDIO_CONF, conf);
    bt_strcpy(bt_audio_mac, mac, sizeof(bt_audio_mac));
}

/* bluez-alsa volume is 0..127 */
static void bt_apply_volume(void) {
    if (!bt_audio_pcm[0] || bt_job_pid > 0) return;
    static char cmd[200];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    char v[8]; int n = 0, x = bt_vol * 127 / 100;
    do { v[n++] = (char)('0' + x % 10); x /= 10; } while (x);
    char vs[8]; int k = 0; while (n) vs[k++] = v[--n]; vs[k] = 0;
    bt_cat(&o, e, "/system/bin/bluealsa-cli volume ");
    bt_cat(&o, e, bt_audio_pcm);
    bt_cat(&o, e, " ");
    bt_cat(&o, e, vs);
    bt_cat(&o, e, " 2>&1");
    bt_job_start(BJ_NONE, cmd);
}

static void bt_volume_step(void) {
    bt_vol = bt_vol >= 100 ? 0 : bt_vol + 10;
    bt_apply_volume();
}

static void bt_disconnect(void) {
    if (!bt_audio_mac[0] && bt_state != BST_CONNECTED) return;
    if (bt_job_pid > 0) return;
    static char cmd[96];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    bt_cat(&o, e, "/system/bin/bluetoothctl disconnect ");
    bt_cat(&o, e, bt_audio_mac[0] ? bt_audio_mac : (bt_target >= 0 && bt_target < bt_dev_cnt ? bt_devs[bt_target].mac : ""));
    bt_cat(&o, e, " 2>&1");
    bt_audio_clear();
    for (int i = 0; i < bt_dev_cnt; i++) bt_devs[i].connected = 0;
    bt_state = BST_IDLE;
    bt_msg = "DISCONNESSO";
    bt_job_start(BJ_DISCONNECT, cmd);
}

static void bt_connect_dev(int idx) {
    if (!bt_enabled || idx < 0 || idx >= bt_dev_cnt || bt_job_pid > 0) return;
    if (!bt_mac_valid(bt_devs[idx].mac)) return;
    if (bt_devs[idx].connected) { bt_disconnect(); return; }
    bt_target = idx;
    bt_state = BST_CONNECTING;
    bt_msg = "ABBINAMENTO... (CUFFIE IN MODALITA ABBINAMENTO)";
    /* one bluetoothctl per step: each waits for its reply; NoInputNoOutput =
     * "just works" pairing as headphones expect. Then look for the A2DP PCM. */
    static char cmd[900];
    const char *m = bt_devs[idx].mac;
    char u[20];
    for (int i = 0; i < 18; i++) u[i] = m[i] == ':' ? '_' : m[i];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    bt_cat(&o, e, "B=/system/bin/bluetoothctl; M="); bt_cat(&o, e, m);
    bt_cat(&o, e, "; U="); bt_cat(&o, e, u);
    bt_cat(&o, e, "; $B --timeout 30 --agent=NoInputNoOutput pair $M 2>&1; "
                  "$B trust $M 2>&1; $B --timeout 20 connect $M 2>&1; "
                  "i=0; while [ $i -lt 8 ]; do "
                  "P=$(/system/bin/bluealsa-cli list-pcms 2>/dev/null | grep -i \"dev_$U/a2dpsrc/sink\" | head -n 1); "
                  "[ -n \"$P\" ] && { echo \"BT_PCM=$P\"; break; }; sleep 1; i=$((i+1)); done");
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
        if (p[0] == 'D' && p[1] == 'e' && p[2] == 'v' && p[3] == 'i' && p[4] == 'c' && p[5] == 'e' && p[6] == ' ') p += 7;
        int dup = 0;
        for (int k = 0; k < bt_dev_cnt && p[0] && p[1] && p[16]; k++) {
            int same = 1;
            for (int j = 0; j < 17 && same; j++) same = (bt_devs[k].mac[j] == p[j]);
            if (same) dup = 1;
        }
        if (dup) { while (*p && *p != '\n') p++; if (*p == '\n') p++; continue; }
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
            d->connected = bt_audio_mac[0] && bt_strcpy_eq(d->mac, bt_audio_mac);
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
    if (bt_job_pid <= 0 && bt_audio_pcm[0]) {
        /* still connected? bluez-alsa drops the PCM when the headphones go */
        unsigned now = now_ms();
        if ((int)(now - bt_check_at) >= 0) {
            bt_check_at = now + 5000u;
            bt_job_start(BJ_CHECK, "/system/bin/bluealsa-cli list-pcms 2>&1");
        }
        return;
    }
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
    } else if (kind == BJ_CHECK) {
        if (bt_audio_pcm[0] && !md_contains(bt_txt, bt_audio_pcm)) {
            bt_audio_clear();
            for (int i = 0; i < bt_dev_cnt; i++) bt_devs[i].connected = 0;
            bt_state = BST_IDLE;
            bt_msg = "CUFFIE SCOLLEGATE: AUDIO SULLO SPEAKER";
        }
    } else if (kind == BJ_CONNECT) {
        const char *pp = bt_txt;
        int has_pcm = 0;
        while (*pp) {
            if (pp[0] == 'B' && pp[1] == 'T' && pp[2] == '_' && pp[3] == 'P' && pp[4] == 'C' && pp[5] == 'M' && pp[6] == '=') {
                int n = 0;
                pp += 7;
                while (*pp && *pp != '\n' && *pp != '\r' && n < (int)sizeof(bt_audio_pcm) - 1) bt_audio_pcm[n++] = *pp++;
                bt_audio_pcm[n] = 0;
                has_pcm = n > 0;
                break;
            }
            pp++;
        }
        if (has_pcm || md_contains(bt_txt, "Connection successful")) {
            if (bt_target >= 0 && bt_target < bt_dev_cnt) {
                bt_devs[bt_target].paired = 1;
                bt_devs[bt_target].connected = 1;
                if (has_pcm) bt_audio_write_conf(bt_devs[bt_target].mac);
            }
            bt_state = BST_CONNECTED;
            bt_msg = has_pcm ? "CUFFIE CONNESSE: AUDIO IN CUFFIA" : "DISPOSITIVO CONNESSO (NON AUDIO)";
            bt_check_at = now_ms() + 5000u;
            if (has_pcm) bt_apply_volume();
        } else {
            bt_state = BST_IDLE;
            bt_msg = "ABBINAMENTO NON RIUSCITO";
        }
    }
}

static const char *bt_vol_str(void) {
    static char s[32];
    const char *p = "VOLUME CUFFIE BT: ";
    int n = 0;
    while (*p) s[n++] = *p++;
    if (bt_vol >= 100) { s[n++] = '1'; s[n++] = '0'; s[n++] = '0'; }
    else { if (bt_vol >= 10) s[n++] = (char)('0' + bt_vol / 10); s[n++] = (char)('0' + bt_vol % 10); }
    s[n++] = '%';
    s[n] = 0;
    return s;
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
