/*
 * modem_ctl.h - MT6592 MD1 modem manager over /dev/ttyC0 (AT commands + Dual SIM)
 *
 * Handles:
 *   - Launching /system/bin/md1_fsd (NVRAM proxy) and booting MD1
 *   - Non-blocking AT channel on /dev/ttyC0
 *   - Dual SIM switching (AT+ESUO=4 / AT+ESUO=5)
 *   - SIM PIN / PUK detection & unlock (AT+CPIN? / AT+CPIN=...)
 *   - Signal strength (AT+CSQ), operator (AT+COPS?), IMEI (AT+CGSN)
 *   - Network mode: 2G only / 3G only / Auto (AT+ERAT)
 *   - Radio bands (AT+EPBSE)
 *   - Voice calls (ATD / ATA / ATH) + ALSA "Modem Call Switch"
 */
#ifndef MODEM_CTL_H
#define MODEM_CTL_H

enum {
    SIM_ST_UNKNOWN = 0,
    SIM_ST_ABSENT,
    SIM_ST_READY,
    SIM_ST_PIN,
    SIM_ST_PUK,
    SIM_ST_BUSY,
};

static int  md_boot_tried = 0;
static long md_fsd_pid = -1;
static int  md_tty_fd = -1;
static char md_hw_state[20] = "OFF";
static int  md_ready = 0;

static int  md_sim_mode = 2;         /* 0=Solo SIM 1, 1=Solo SIM 2, 2=Entrambe (Dual SIM) */
static int  md_active_sim = 0;       /* 0 = SIM 1, 1 = SIM 2 */
static int  md_sim_state[2] = { SIM_ST_UNKNOWN, SIM_ST_UNKNOWN };
static int  md_pin_prompted[2] = { 0, 0 };
static int  md_pin_pending_sim = -1; /* >=0: UI should show PS_SIM_PIN */
static char md_pin_err[40] = "";

static int  md_rat_mode = 2;         /* 0=Solo 2G, 1=Solo 3G, 2=2G/3G Auto */
static int  md_actual_rat = -1;      /* COPS AcT: 0=GSM/2G, 2=UTRAN/3G */
static int  md_band_preset = 0;      /* 0=Tutte, 1=GSM 900/1800, 2=WCDMA 2100, 3=WCDMA 900/2100 */
static int  md_csq_rssi = 99;        /* 0..31, 99=unknown */
static int  md_sig_bars = 0;         /* 0..5 */
static char md_operator[32] = "";
static char md_imei[24] = "";
static char md_imsi[2][20] = { "", "" };
static int  md_expect_cimi = -1;
static int  md_imsi_changed_event = -1;
static int  md_in_call = 0;
static int  md_ringing = 0;
static int  md_call_answered = 0;
static int  md_gprs_on = 0;
static int  md_gprs_step = 0;
static char md_gprs_ip[24] = "";
static int  md_missed_cnt = 0;
static int  md_missed_event = 0;
static char md_last_missed_num[32] = "";
static char md_caller_id[32] = "";
static char md_call_number[32] = "";
static char md_call_name[32] = "";
static unsigned md_call_start_ms = 0;

static char md_rx_line[160];
static int  md_rx_len = 0;
static int  md_init_step = 0;
static int  md_cpin_sim = -1;
static unsigned md_next_poll_ms = 0;
/* Asynchronous SMS send state. The modem parser owns the AT channel, so the
 * alert sender is advanced from md_process_line/md_poll rather than blocking
 * PID 1 while the modem prompts for the message body. */
static int md_sms_state;
static unsigned md_sms_deadline_ms;
static char md_sms_number[32];
static char md_sms_body[161];
static char md_sms_status[24] = "PRONTO";
static int md_cnum_query;
static unsigned md_cnum_deadline_ms;
static char md_cnum_number[32];

static void md_strcpy(char *d, const char *s, int cap) {
    int i = 0;
    while (s && s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int md_starts(const char *s, const char *p) {
    while (*p) { if (*s++ != *p++) return 0; }
    return 1;
}

static int md_contains(const char *s, const char *sub) {
    for (; *s; s++) {
        const char *a = s, *b = sub;
        while (*b && *a == *b) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
}

static int md_send_at(const char *cmd) {
    char line[64];
    if (md_tty_fd < 0 || !cmd) return 0;
    int n = 0;
    while (cmd[n] && n < (int)sizeof(line) - 1) { line[n] = cmd[n]; ++n; }
    if (cmd[n]) return 0;
    line[n++] = '\r';
    return sc3(4, md_tty_fd, (long)line, n) == n;
}

static int md_sms_send(const char *number, const char *body, unsigned now) {
    int n = 0, b = 0;
    if (md_sms_state || !number || !body || md_tty_fd < 0 || md_init_step < 23 ||
        md_in_call || md_ringing || md_sim_state[md_active_sim] != SIM_ST_READY)
        return 0;
    if (number[0] == '+') n++;
    for (int i = n; number[i]; ++i) {
        if (number[i] < '0' || number[i] > '9' || i >= (int)sizeof(md_sms_number) - 1) return 0;
        n++;
    }
    if (n < 5 || n >= (int)sizeof(md_sms_number)) return 0;
    for (; body[b]; ++b)
        if (b >= 150 || (unsigned char)body[b] < 32 || (unsigned char)body[b] > 126) return 0;
    if (!b) return 0;
    md_strcpy(md_sms_number, number, sizeof(md_sms_number));
    md_strcpy(md_sms_body, body, sizeof(md_sms_body));
    if (!md_send_at("AT+CMGF=1")) return 0;
    md_sms_state = 1;
    md_sms_deadline_ms = now + 8000u;
    md_strcpy(md_sms_status, "INVIO SMS...", sizeof(md_sms_status));
    return 1;
}

static int md_cnum_request(unsigned now) {
    if (md_cnum_query || md_sms_state || md_tty_fd < 0 || md_init_step < 23 ||
        md_sim_state[md_active_sim] != SIM_ST_READY) return 0;
    md_cnum_number[0] = 0;
    if (!md_send_at("AT+CNUM")) return 0;
    md_cnum_query = 1;
    md_cnum_deadline_ms = now + 8000u;
    return 1;
}

static void md_sms_finish(const char *status) {
    md_sms_state = 0;
    md_sms_deadline_ms = 0;
    md_strcpy(md_sms_status, status, sizeof(md_sms_status));
}

static void md_query_sim(void) {
    md_cpin_sim = md_send_at("AT+CPIN?") ? md_active_sim : -1;
}

static void md_call_audio(int on) {
    au_ctl_write("Modem Call Switch", on ? 1 : 0);
}

static void md_boot_start(void) {
    /* The CCCI/MD1 driver is modular so its radio/SIM path can be updated
     * independently from the kernel image. Load it before starting md1_fsd. */
    if (sc3(33, (long)"/sys/class/misc/mt6592_md1/status", 0, 0) != 0) {
        long modpid = sc1(2, 0);
        if (modpid == 0) {
            const char *argv[] = { "/bin/insmod", "/system/lib/modules/mt6592_md1.ko", (const char *)0 };
            const char *envp[] = { "PATH=/bin:/sbin:/system/bin", (const char *)0 };
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            sc1(248, 127);
        }
        if (modpid > 0) {
            int status = -1;
            sc4(114, modpid, (long)&status, 0, 0);
        }
    }
    if (md_fsd_pid <= 0) {
        long pid = sc1(2, 0);
        if (pid == 0) {
            const char *argv[] = { "/system/bin/md1_fsd", (const char *)0 };
            const char *envp[] = { "LD_LIBRARY_PATH=/system/lib", (const char *)0 };
            sc3(11, (long)argv[0], (long)argv, (long)envp);
            sc1(248, 127);
        }
        if (pid > 0) md_fsd_pid = pid;
    }
    write_file_str("/sys/class/misc/mt6592_md1/boot", "1");
    md_boot_tried = 1;
}

static void md_read_hw_status(void) {
    int fd = (int)sc3(5, (long)"/sys/class/misc/mt6592_md1/status", 0, 0);
    if (fd < 0) return;
    char buf[128];
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    buf[n] = 0;
    if (md_starts(buf, "state=")) {
        int i = 0;
        while (buf[6 + i] && buf[6 + i] != ' ' && buf[6 + i] != '\n' && i < 19) {
            md_hw_state[i] = buf[6 + i]; i++;
        }
        md_hw_state[i] = 0;
        md_ready = (md_hw_state[0]=='R' && md_hw_state[1]=='E' && md_hw_state[2]=='A');
    }
}

static void md_apply_rat(void) {
    if (md_rat_mode == 0) md_send_at("AT+ERAT=0");      /* 2G GSM only */
    else if (md_rat_mode == 1) md_send_at("AT+ERAT=1"); /* 3G WCDMA only */
    else md_send_at("AT+ERAT=2,2");                     /* Stock 2G/3G Auto */
}

static void md_apply_bands(void) {
    if (md_band_preset == 1) md_send_at("AT+EPBSE=10,0");        /* GSM 900/1800 */
    else if (md_band_preset == 2) md_send_at("AT+EPBSE=0,1");    /* WCDMA 2100 */
    else if (md_band_preset == 3) md_send_at("AT+EPBSE=0,129");  /* WCDMA 900/2100 */
    else md_send_at("AT+EPBSE=154,131");                         /* All EU/World GSM+WCDMA bands */
}

static const char *md_gprs_apn(void) {
    const char *im = md_imsi[md_active_sim];
    if (md_starts(im, "22201")) return "ibox.tim.it";
    if (md_starts(im, "22288") || md_starts(im, "22299")) return "internet.it";
    if (md_starts(im, "22250")) return "iliad";
    if (md_starts(im, "22207")) return "web.kenamobile.it";
    if (md_starts(im, "22233")) return "wap.postemobile.it";
    return "web.ho-mobile.it";
}

static void md_gprs_apply_ip(const char *ip) {
    char cmd[192];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    const char *s;
    if (!ip || !ip[0] || (ip[0] == '0' && ip[1] == '.')) return;
    md_strcpy(md_gprs_ip, ip, sizeof(md_gprs_ip));
    s = "/bin/ifconfig ccmni0 "; while (*s && o < e) *o++ = *s++;
    s = ip; while (*s && o < e) *o++ = *s++;
    s = " netmask 255.255.255.255 up; /bin/route add default dev ccmni0 2>/dev/null; "
        "printf 'nameserver 8.8.8.8\\nnameserver 1.1.1.1\\n' > /etc/resolv.conf";
    while (*s && o < e) *o++ = *s++;
    *o = 0;
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        const char *argv[4] = { "/bin/sh", "-c", cmd, 0 };
        const char *envp[2] = { "PATH=/system/bin:/bin:/sbin", 0 };
        sc3(11, (long)"/bin/sh", (long)argv, (long)envp);
        sc1(1, 1);
    }
}

static void md_gprs_toggle(void) {
    if (md_gprs_on) {
        md_gprs_on = 0;
        md_gprs_step = 0;
        md_gprs_ip[0] = 0;
        md_send_at("AT+CGACT=0,1");
        long pid = sc1(2, 0);
        if (pid == 0) {
            const char *argv[4] = { "/bin/sh", "-c", "/bin/ifconfig ccmni0 down 2>/dev/null", 0 };
            const char *envp[2] = { "PATH=/system/bin:/bin:/sbin", 0 };
            sc3(11, (long)"/bin/sh", (long)argv, (long)envp);
            sc1(1, 1);
        }
    } else {
        char cmd[96];
        char *o = cmd, *e = cmd + sizeof(cmd) - 1;
        const char *s = "AT+CGDCONT=1,\"IP\",\"";
        while (*s && o < e) *o++ = *s++;
        s = md_gprs_apn();
        while (*s && o < e) *o++ = *s++;
        s = "\"";
        while (*s && o < e) *o++ = *s++;
        *o = 0;
        md_gprs_on = 1;
        md_gprs_step = 1;
        md_gprs_ip[0] = 0;
        md_send_at(cmd);
    }
}

static const char *md_gprs_str(void) {
    if (!md_gprs_on) return "OFF";
    if (md_gprs_ip[0]) return md_gprs_ip;
    return "CONNESSIONE...";
}

static void md_select_sim(int sim) {
    md_active_sim = sim ? 1 : 0;
    md_send_at(md_active_sim == 0 ? "AT+ESUO=4" : "AT+ESUO=5");
    md_query_sim();
}

static void md_submit_pin(int sim, const char *pin, const char *new_pin) {
    char cmd[48];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    const char *p;
    md_active_sim = sim ? 1 : 0;
    md_send_at(md_active_sim == 0 ? "AT+ESUO=4" : "AT+ESUO=5");
    p = "AT+CPIN=\""; while (*p && o < e) *o++ = *p++;
    p = pin; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = '"';
    if (new_pin && new_pin[0]) {
        p = ",\""; while (*p && o < e) *o++ = *p++;
        p = new_pin; while (*p && o < e) *o++ = *p++;
        if (o < e) *o++ = '"';
    }
    *o = 0;
    md_pin_err[0] = 0;
    md_send_at(cmd);
    md_query_sim();
}

static void md_dial(const char *num) {
    if (!num || !num[0]) return;
    char cmd[48];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    const char *p = "ATD"; while (*p && o < e) *o++ = *p++;
    p = num; while (*p && o < e) *o++ = *p++;
    if (o < e) *o++ = ';';
    *o = 0;
    md_send_at(cmd);
    md_strcpy(md_call_number, num, sizeof(md_call_number));
    md_in_call = 1;
    md_call_answered = 1;
    md_call_audio(1);
}

static void md_answer(void) {
    md_send_at("ATA");
    md_ringing = 0;
    md_in_call = 1;
    md_call_answered = 1;
    if (md_caller_id[0]) md_strcpy(md_call_number, md_caller_id, sizeof(md_call_number));
    md_call_audio(1);
}

static void md_hangup(void) {
    md_send_at("ATH");
    md_ringing = 0;
    md_in_call = 0;
    md_call_answered = 0;
    md_call_audio(0);
}

static void md_process_line(const char *line) {
    if (!line[0]) return;
    if (md_cnum_query && md_starts(line, "+CNUM:")) {
        const char *p = line;
        while (*p && *p != ',') ++p;
        while (*p && *p != '"') ++p;
        if (*p == '"') {
            ++p;
            int i = 0;
            while (*p && *p != '"' && i < (int)sizeof(md_cnum_number) - 1) {
                if ((*p >= '0' && *p <= '9') || (*p == '+' && i == 0)) md_cnum_number[i++] = *p;
                ++p;
            }
            md_cnum_number[i] = 0;
        }
    } else if (md_cnum_query && md_starts(line, "OK")) {
        md_cnum_query = 2;
        md_cnum_deadline_ms = 0;
    } else if (md_cnum_query && md_starts(line, "ERROR")) {
        md_cnum_query = 2;
        md_cnum_deadline_ms = 0;
    } else if (md_sms_state && (md_starts(line, "ERROR") || md_starts(line, "+CMS ERROR:"))) {
        md_sms_finish("ERRORE SMS");
    } else if (md_sms_state == 1 && md_starts(line, "OK")) {
        char cmd[64];
        int i = 0;
        const char *p = "AT+CMGS=\"";
        while (*p && i < (int)sizeof(cmd) - 1) cmd[i++] = *p++;
        p = md_sms_number;
        while (*p && i < (int)sizeof(cmd) - 2) cmd[i++] = *p++;
        if (i < (int)sizeof(cmd) - 2) cmd[i++] = '"';
        cmd[i] = 0;
        if (md_send_at(cmd)) { md_sms_state = 2; md_sms_deadline_ms = now_ms() + 12000u; }
        else md_sms_finish("ERRORE SMS");
    } else if (md_sms_state == 3 && md_starts(line, "+CMGS:")) {
        md_sms_state = 4;
        md_sms_deadline_ms = now_ms() + 12000u;
    } else if (md_sms_state == 4 && md_starts(line, "OK")) {
        md_sms_finish("SMS INVIATO");
    } else if (md_sms_state) {
        /* Don't let an in-flight CMGS transaction consume SIM/network lines. */
    } else if (md_starts(line, "+CPIN:")) {
        int s = md_cpin_sim >= 0 ? md_cpin_sim : md_active_sim;
        md_cpin_sim = -1;
        if (md_contains(line, "READY")) {
            md_sim_state[s] = SIM_ST_READY;
            md_pin_err[0] = 0;
        } else if (md_contains(line, "SIM PUK")) {
            md_sim_state[s] = SIM_ST_PUK;
            if (!md_pin_prompted[s]) { md_pin_prompted[s] = 1; md_pin_pending_sim = s; }
        } else if (md_contains(line, "SIM PIN")) {
            md_sim_state[s] = SIM_ST_PIN;
            if (!md_pin_prompted[s]) { md_pin_prompted[s] = 1; md_pin_pending_sim = s; }
        }
    } else if (md_starts(line, "+CME ERROR:")) {
        const char *p = line + 11;
        while (*p == ' ') ++p;
        int code = 0;
        while (*p >= '0' && *p <= '9' && code < 1000) code = code * 10 + *p++ - '0';
        int s = md_cpin_sim;
        md_cpin_sim = -1;
        if (s >= 0 && code == 10) md_sim_state[s] = SIM_ST_ABSENT;
        else if (s >= 0 && code == 14) md_sim_state[s] = SIM_ST_BUSY;
        else if (code == 16) md_strcpy(md_pin_err, "PIN ERRATO! RIPROVA", sizeof(md_pin_err));
        else if (s >= 0 && code == 12) { md_sim_state[s] = SIM_ST_PUK; md_strcpy(md_pin_err, "SERVE CODICE PUK", sizeof(md_pin_err)); }
    } else if (md_starts(line, "ERROR")) {
        /* On this modem firmware an empty SIM slot can answer CPIN? with a
         * plain ERROR (rather than +CME ERROR: 10). Only classify it as
         * absent when ERROR belongs to an outstanding CPIN query; unrelated
         * AT command errors must not change SIM detection. */
        if (md_cpin_sim >= 0 && md_cpin_sim <= 1)
            md_sim_state[md_cpin_sim] = SIM_ST_ABSENT;
        md_cpin_sim = -1;
    } else if (md_starts(line, "+CSQ:") || md_starts(line, "+ECSQ:")) {
        const char *p = line + (line[1] == 'E' ? 6 : 5);
        while (*p == ' ') p++;
        int v = 0;
        while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
        md_csq_rssi = v;
        if (v == 99 || v == 0) md_sig_bars = 0;
        else if (v < 6)  md_sig_bars = 1;
        else if (v < 12) md_sig_bars = 2;
        else if (v < 18) md_sig_bars = 3;
        else if (v < 24) md_sig_bars = 4;
        else             md_sig_bars = 5;
    } else if (md_starts(line, "+COPS:")) {
        /* Access technology is the last field: 0/1=2G, 2/3/4=3G.
         * Keep unknown until the modem actually reports a registered RAT. */
        const char *last = line;
        for (const char *p = line; *p; ++p) if (*p == ',') last = p + 1;
        while (*last == ' ') ++last;
        if (*last >= '0' && *last <= '9') {
            int act = 0;
            while (*last >= '0' && *last <= '9') { act = act * 10 + (*last++ - '0'); if (act > 99) break; }
            if (act == 0 || act == 1) md_actual_rat = 2;
            else if (act == 2 || act == 3 || act == 4) md_actual_rat = 3;
            else md_actual_rat = -1;
        }
        const char *q1 = line;
        while (*q1 && *q1 != '"') q1++;
        if (*q1 == '"') {
            q1++;
            int i = 0;
            while (q1[i] && q1[i] != '"' && i < (int)sizeof(md_operator) - 1) {
                char c = q1[i];
                if (c >= 'a' && c <= 'z') c -= 32;
                md_operator[i] = c;
                i++;
            }
            md_operator[i] = 0;
        }
    } else if (md_starts(line, "+CGPADDR:")) {
        /* +CGPADDR: 1,"10.x.x.x" */
        const char *q1 = line;
        while (*q1 && *q1 != '"') q1++;
        if (*q1 == '"') {
            q1++;
            char ip[24];
            int i = 0;
            while (q1[i] && q1[i] != '"' && i < 23) { ip[i] = q1[i]; i++; }
            ip[i] = 0;
            md_gprs_apply_ip(ip);
            md_gprs_step = 3;
        }
    } else if (md_starts(line, "RING")) {
        if (!md_ringing) md_caller_id[0] = 0;
        md_ringing = 1;
    } else if (md_starts(line, "+CLIP:")) {
        const char *q1 = line;
        while (*q1 && *q1 != '"') q1++;
        if (*q1 == '"') {
            q1++;
            int i = 0;
            while (q1[i] && q1[i] != '"' && i < (int)sizeof(md_caller_id) - 1) {
                md_caller_id[i] = q1[i]; i++;
            }
            md_caller_id[i] = 0;
        }
    } else if (md_starts(line, "NO CARRIER") || md_starts(line, "BUSY") || md_starts(line, "NO ANSWER")) {
        if (md_ringing && !md_call_answered) {
            md_missed_cnt++;
            md_missed_event = 1;
            md_strcpy(md_last_missed_num, md_caller_id[0] ? md_caller_id : "SCONOSCIUTO", sizeof(md_last_missed_num));
        }
        md_ringing = 0;
        md_in_call = 0;
        md_call_answered = 0;
        md_call_audio(0);
    } else if (line[0] >= '0' && line[0] <= '9') {
        int d = 0;
        while (line[d] >= '0' && line[d] <= '9') d++;
        if (d >= 14 && d <= 16) {
            if (md_expect_cimi >= 0 && md_expect_cimi <= 1) {
                int slot = md_expect_cimi;
                if (md_imsi[slot][0] && !md_starts(md_imsi[slot], line))
                    md_imsi_changed_event = slot;
                md_strcpy(md_imsi[slot], line, sizeof(md_imsi[0]));
                md_expect_cimi = -1;
            } else {
                md_strcpy(md_imei, line, sizeof(md_imei));
            }
        }
    }
}

static const char *md_imsi_operator(const char *imsi) {
    if (!imsi || !imsi[0]) return "";
    if (md_starts(imsi, "22210")) return "HO. / VODAFONE";
    if (md_starts(imsi, "22201")) return "TIM";
    if (md_starts(imsi, "22288") || md_starts(imsi, "22299")) return "WINDTRE";
    if (md_starts(imsi, "22250")) return "ILIAD";
    if (md_starts(imsi, "22207")) return "KENA MOBILE";
    if (md_starts(imsi, "22233")) return "POSTEMOBILE";
    if (md_starts(imsi, "22208")) return "FASTWEB";
    if (md_starts(imsi, "22235")) return "LYCAMOBILE";
    if (md_starts(imsi, "22253")) return "COOPVOCE";
    return "";
}

static const char *md_sim_operator_label(int sim) {
    int s = sim ? 1 : 0;
    if (md_sim_state[s] == SIM_ST_READY) {
        if (md_operator[0] && (s == md_active_sim || md_sim_state[1 - s] != SIM_ST_READY))
            return md_operator;
        const char *im = md_imsi_operator(md_imsi[s]);
        if (im[0]) return im;
    }
    return s == 0 ? "SIM 1" : "SIM 2";
}

static int md_active_sim_count(void) {
    int c = 0;
    if (md_sim_state[0] == SIM_ST_READY) c++;
    if (md_sim_state[1] == SIM_ST_READY) c++;
    return c;
}

static int md_first_ready_sim(void) {
    if (md_sim_state[0] == SIM_ST_READY) return 0;
    if (md_sim_state[1] == SIM_ST_READY) return 1;
    return md_active_sim;
}

static const char *md_home_network_label(void) {
    const char *op = md_sim_operator_label(md_first_ready_sim());
    if (md_sim_state[0] == SIM_ST_READY || md_sim_state[1] == SIM_ST_READY)
        return op;
    if (md_actual_rat == 2) return "PSP PHONE 2G";
    if (md_actual_rat == 3) return "PSP PHONE 3G";
    return "PSP PHONE";
}

static void md_poll(unsigned now) {
    if (!md_boot_tried) md_boot_start();
    if (md_next_poll_ms && (int)(now - md_next_poll_ms) < 0) return;

    if (!md_ready) {
        md_read_hw_status();
        md_next_poll_ms = now + 2000u;
        return;
    }

    if (md_tty_fd < 0) {
        md_tty_fd = (int)sc3(5, (long)"/dev/ttyC0", 2 | 04000 /* O_RDWR|O_NONBLOCK */, 0);
        if (md_tty_fd < 0) { md_next_poll_ms = now + 2000u; return; }
        md_init_step = 0;
    }

    /* Drain any incoming bytes from /dev/ttyC0 */
    char rbuf[256];
    long n = sc3(3, md_tty_fd, (long)rbuf, sizeof(rbuf));
    if (n > 0) {
        for (long i = 0; i < n; i++) {
            char c = rbuf[i];
            if (md_sms_state == 2 && c == '>') {
                char msg[164];
                int k = 0;
                while (md_sms_body[k] && k < 150) { msg[k] = md_sms_body[k]; ++k; }
                msg[k++] = 26; /* Ctrl-Z submits the SMS body. */
                if (sc3(4, md_tty_fd, (long)msg, k) == k) {
                    md_sms_state = 3;
                    md_sms_deadline_ms = now + 30000u;
                } else md_sms_finish("ERRORE SMS");
                md_rx_len = 0;
                continue;
            }
            if (c == '\r' || c == '\n') {
                if (md_rx_len > 0) {
                    md_rx_line[md_rx_len] = 0;
                    md_process_line(md_rx_line);
                    md_rx_len = 0;
                }
            } else if (md_rx_len < (int)sizeof(md_rx_line) - 1) {
                md_rx_line[md_rx_len++] = c;
            }
        }
    }

    if (md_cnum_query == 1 && (int)(now - md_cnum_deadline_ms) >= 0) {
        md_cnum_query = 2;
        md_cnum_deadline_ms = 0;
    }
    if (md_sms_state && (int)(now - md_sms_deadline_ms) >= 0)
        md_sms_finish("TIMEOUT SMS");

    /* Exact stock Android RIL init sequence captured from live 78P01 on vodafone IT EDGE */
    md_next_poll_ms = now + 800u;
    switch (md_init_step) {
    case 0: md_send_at("ATE0Q0V1"); break;
    case 1: md_send_at("AT+CMEE=1"); break;
    case 2: md_send_at("AT+ESSP=1"); break;
    case 3: md_send_at("AT+CREG=2"); break;
    case 4: md_send_at("AT+CGREG=1"); break;
    case 5: md_send_at("AT+ECSQ=1"); break;
    case 6: md_send_at("AT+COPS=3,2"); break;
    case 7: md_send_at("AT+ESIMS=1"); break;
    case 8: md_send_at("AT+ESADM=3"); break;
    case 9: md_send_at("AT+EBOOT=1"); break;
    case 10:
        md_send_at("AT+EFUN=0"); /* Stock RIL powers SIM/USIM first before RF */
        md_next_poll_ms = now + 2500u;
        break;
    case 11:
        md_cpin_sim = -1;
        md_active_sim = 0;
        md_send_at("AT+ESUO=4");
        md_next_poll_ms = now + 1500u;
        break;
    case 12:
        md_query_sim();
        md_next_poll_ms = now + 1500u;
        break;
    case 13:
        md_cpin_sim = -1;
        md_active_sim = 1;
        md_send_at("AT+ESUO=5");
        md_next_poll_ms = now + 1500u;
        break;
    case 14:
        md_query_sim();
        md_next_poll_ms = now + 1500u;
        break;
    case 15:
        md_cpin_sim = -1;
        md_active_sim = 0;
        md_send_at("AT+ESUO=4");
        md_next_poll_ms = now + 1000u;
        break;
    case 16:
        /* Stock RIL sends ESIMREC on the SIM channel before enabling RF. */
        md_send_at("AT+ESIMREC=1");
        break;
    case 17:
        /* Stock sends AT+EFUN=1 when only SIM1 is present, AT+EFUN=3 if SIM2 also present */
        md_send_at(md_sim_state[1] != SIM_ST_ABSENT ? "AT+EFUN=3" : "AT+EFUN=1");
        md_next_poll_ms = now + 4500u;
        break;
    case 18: md_send_at("AT+CLIP=1"); break;
    case 19: md_expect_cimi = -1; md_send_at("AT+CGSN"); break;
    case 20:
        if (md_sim_state[0] == SIM_ST_READY) {
            md_expect_cimi = 0;
            md_send_at("AT+CIMI");
        }
        break;
    case 21: md_apply_rat(); break;
    case 22:
        if (md_band_preset != 0) md_apply_bands(); /* Leave calibrated NVRAM bands in Auto */
        break;
    default: {
        static unsigned poll_phase;
        static unsigned next_at_ms;
        if (md_in_call || md_ringing) {
            /* Drain RING/+CLIP/NO CARRIER every 150ms without spamming AT */
            md_next_poll_ms = now + 150u;
            return;
        }
        if (md_sms_state || md_cnum_query == 1) {
            md_next_poll_ms = now + 250u;
            return;
        }
        if (next_at_ms && (int)(now - next_at_ms) < 0) {
            md_next_poll_ms = now + 250u;
            return;
        }
        md_cpin_sim = -1;
        md_expect_cimi = -1;
        unsigned phase = poll_phase++ % 5;
        if (md_gprs_on && md_gprs_step == 1) {
            md_gprs_step = 2;
            md_send_at("AT+CGACT=1,1");
        } else if (md_gprs_on && md_gprs_step == 2) {
            md_send_at("AT+CGPADDR=1");
        } else if (phase == 0 || phase == 2) md_send_at("AT+CSQ");
        else if (phase == 1) md_send_at("AT+COPS?");
        else if (phase == 3 && md_sim_state[md_active_sim] == SIM_ST_READY) {
            md_expect_cimi = md_active_sim;
            md_send_at("AT+CIMI");
        } else {
            md_query_sim();
        }
        next_at_ms = now + 3000u;
        md_next_poll_ms = now + 250u;
        return;
    }
    }
    ++md_init_step;
}

static const char *md_sim_mode_str(void) {
    if (md_sim_mode == 0) return "SOLO SIM 1";
    if (md_sim_mode == 1) return "SOLO SIM 2";
    return "ENTRAMBE (DUAL SIM)";
}

static int md_imei_luhn_ok(const char *s) {
    int sum = 0;
    for (int i = 0; i < 15; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        int d = s[i] - '0';
        if (i & 1) { d *= 2; if (d > 9) d -= 9; }
        sum += d;
    }
    return s[15] == 0 && (sum % 10) == 0;
}

/* Official MediaTek MT6592 Engineer Mode AT command (*#*#3646633#*#*):
 *   SIM 1: AT+EGMR=1,7,"<15-digit-IMEI>"
 *   SIM 2: AT+EGMR=1,10,"<15-digit-IMEI>"
 * Restores a corrupted NVRAM IMEI to the device's original printed IMEI. */
static void md_write_imei(int sim, const char *imei) {
    char cmd[48];
    const char *p = sim ? "AT+EGMR=1,10,\"" : "AT+EGMR=1,7,\"";
    char *o = cmd, *e = cmd + sizeof(cmd) - 3;
    while (*p && o < e) *o++ = *p++;
    for (int i = 0; i < 15 && imei[i] && o < e; i++) *o++ = imei[i];
    *o++ = '"'; *o = 0;
    md_send_at(cmd);
    md_send_at("AT+CGSN");
}

static void md_cycle_sim_mode(void) {
    md_sim_mode = (md_sim_mode + 1) % 3;
    if (md_sim_mode == 0) md_select_sim(0);
    else if (md_sim_mode == 1) md_select_sim(1);
    else md_select_sim(0);
}

static const char *md_sim_state_str(int st) {
    if (st == SIM_ST_READY)  return "PRONTA";
    if (st == SIM_ST_PIN)    return "RICHIEDE PIN";
    if (st == SIM_ST_PUK)    return "BLOCCATA (PUK)";
    if (st == SIM_ST_ABSENT) return "ASSENTE";
    if (st == SIM_ST_BUSY) return "SIM OCCUPATA";
    return "ATTESA...";
}

static const char *md_rat_str(void) {
    if (md_rat_mode == 0) return "SOLO 2G (GSM)";
    if (md_rat_mode == 1) return "SOLO 3G (WCDMA)";
    return "2G / 3G AUTO";
}

static const char *md_band_str(void) {
    if (md_band_preset == 1) return "GSM 900/1800 (EU)";
    if (md_band_preset == 2) return "WCDMA 2100 (EU)";
    if (md_band_preset == 3) return "WCDMA 900/2100 (EU)";
    return "TUTTE LE BANDE (AUTO)";
}

#endif
