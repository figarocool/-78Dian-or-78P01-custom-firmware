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
static int  md_registration = -1;     /* +CREG status of the selected stack */
static int  md_csq_rssi = 99;        /* 0..31, 99=unknown */
static int  md_sig_bars = 0;         /* 0..5 */
static char md_operator[32] = "";
static char md_imei[24] = "";
static char md_imsi[2][20] = { "", "" };
static int  md_expect_cimi = -1;
static int  md_expect_spn = -1;      /* slot whose EF_SPN read (AT+CRSM) is pending */
static char md_spn[2][20];           /* service provider name from the SIM (e.g. "HO.") */
static char md_spn_tried[2];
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
/* Unanswered incoming call: the caller hanging up does not always produce
 * NO CARRIER, so the ringing state is also checked with +CLCC and a RING
 * timeout (the network repeats RING every ~3-5 s). */
static unsigned md_last_ring_ms = 0;
static int md_clcc_incoming = 0;     /* this +CLCC listing showed an MT call */
static int md_ring_gone = 0;         /* consecutive +CLCC without the MT call */
static int md_ring_clcc_seen = 0;    /* +CLCC listed this MT call at least once */
static char md_caller_id[32] = "";
static char md_call_number[32] = "";
static char md_call_name[32] = "";
static unsigned md_call_start_ms = 0;
static int  md_call_stat = -1;        /* +CLCC stat: 0 active, 2 dialing, 3 alerting */
static int  md_clcc_pending = 0, md_clcc_found = 0;
static int  md_ceer_pending = 0;
static char md_call_end_msg[40] = ""; /* shown on the call screen after it ends */
static unsigned md_call_end_ms = 0;
static int  md_external_call_event = 0; /* call found by +CLCC, not started here */

static char md_rx_line[160];
static int  md_rx_len = 0;
static int  md_init_step = 0;
/* Init sequence: a simple step goes on as soon as the modem answers
 * (OK/ERROR) instead of after a fixed 800 ms. */
static int md_init_wait, md_init_got;
static unsigned md_init_sent;
static int  md_cpin_sim = -1;
static unsigned md_next_poll_ms = 0;
/* Asynchronous SMS send state. The modem parser owns the AT channel, so the
 * alert sender is advanced from md_process_line/md_poll rather than blocking
 * PID 1 while the modem prompts for the message body. */
static int md_sms_state;
static unsigned md_sms_quiet_ms;
static char md_sms_pdu[400];      /* SMS-SUBMIT PDU in hex (this modem refuses text-mode CMGS) */
static int  md_sms_pdu_octets;    /* AT+CMGS=<n>: octets after the SMSC field */
static int  md_sms_cfg_step;
static unsigned md_sms_deadline_ms;
static char md_sms_number[32];
static char md_sms_body[161];
static char md_sms_status[24] = "PRONTO";
/* Incoming SMS (+CMT, text mode with CSDH=1): header line, then the text. */
/* md_sms_cfg_step (declared above): CMGF / CSDH / CNMI sent after init */
static int  md_sms_rx_expect = 0;    /* next line is the text of a +CMT */
static int  md_sms_rx_dcs = 0;
static int  md_sms_rx_event = 0;     /* a message is ready for the UI */
static char md_sms_rx_num[24] = "";
static char md_sms_rx_text[161] = "";
static int  p_sms_unread = 0;        /* badge on the home bar */
static int md_cnum_query;
static unsigned md_cnum_deadline_ms;
static char md_cnum_number[32];

/* SIM phonebook (ADN, storage "SM") copy, asynchronous like the SMS sender:
 *   1 quiet period (replies to periodic queries drain), 2 AT+CPBS="SM",
 *   3 AT+CPBS? (used/total), 4 AT+CPBW=? (index range, max number and name
 *   length), 5 AT+CPBR=first,last (occupied slots and their numbers),
 *   6 capacity known: the UI decides, 8 writing AT+CPBW=slot,"num",type,"name"
 *   one entry at a time, 9 done, 10 error. */
#define MD_PB_SLOTS 512
static int md_pb_state;
static unsigned md_pb_deadline, md_pb_quiet;
static int md_pb_total, md_pb_used, md_pb_first, md_pb_last, md_pb_nlen, md_pb_tlen;
static unsigned char md_pb_slot[MD_PB_SLOTS + 2];   /* 1 = occupied */
static char md_pb_sim_num[MD_PB_SLOTS][12];          /* last 9 digits of SIM numbers */
static int  md_pb_sim_cnt;
static char md_pb_wr_num[MD_PB_SLOTS][24], md_pb_wr_name[MD_PB_SLOTS][24];
static int  md_pb_wr_cnt, md_pb_wr_pos, md_pb_wr_ok, md_pb_wr_fail, md_pb_wr_slot;
static const char *md_pb_err = "";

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

/* USB debug: lines received until md_at_log_until go to /tmp/md-at.log */
static unsigned md_at_log_until;
static void md_at_log(const char *line) {
    int fd = (int)sc3(5, (long)"/tmp/md-at.log", 02101 /* WRONLY|CREAT|APPEND */, 0644);
    if (fd < 0) return;
    int n = 0;
    while (line[n]) n++;
    sc3(4, fd, (long)line, n);
    sc3(4, fd, (long)"\n", 1);
    sc1(6, fd);
}

static int md_send_at(const char *cmd) {
    char line[512];
    if (md_tty_fd < 0 || !cmd) return 0;
    int n = 0;
    while (cmd[n] && n < (int)sizeof(line) - 1) { line[n] = cmd[n]; ++n; }
    if (cmd[n]) return 0;
    if (md_at_log_until && (int)(now_ms() - md_at_log_until) < 0) {
        char t[132]; t[0] = '>'; t[1] = '>'; t[2] = ' ';
        for (int k = 0; k < n && k < 127; k++) t[k + 3] = line[k];
        t[n + 3 < 130 ? n + 3 : 130] = 0;
        md_at_log(t);
    }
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
    {
        /* SMS-SUBMIT PDU: no SMSC (SIM default), first octet 01, MR 00,
         * destination, PID 00, DCS 00 (GSM 7-bit), UDL, packed septets. */
        static const char hx[] = "0123456789ABCDEF";
        unsigned char oct[180];
        int no = 0;
        oct[no++] = 0x00;                          /* SMSC length: use the SIM's */
        oct[no++] = 0x01;                          /* SMS-SUBMIT */
        oct[no++] = 0x00;                          /* message reference */
        const char *d = md_sms_number;
        int intl = d[0] == '+';
        if (intl) d++;
        int nd = 0;
        while (d[nd]) nd++;
        oct[no++] = (unsigned char)nd;
        oct[no++] = intl ? 0x91 : 0x81;
        for (int i = 0; i < nd; i += 2) {
            int lo = d[i] - '0', hi = i + 1 < nd ? d[i + 1] - '0' : 0xF;
            oct[no++] = (unsigned char)(hi << 4 | lo);
        }
        oct[no++] = 0x00;                          /* PID */
        oct[no++] = 0x00;                          /* DCS: GSM 7-bit default alphabet */
        unsigned char sep[160];
        int ns = 0;
        for (const char *t = md_sms_body; *t && ns < 160; t++) {
            unsigned char c = (unsigned char)*t;
            if (c == '@') c = 0x00; else if (c == '$') c = 0x02; else if (c == '_') c = 0x11;
            else if (c < 32 || c > 126 || c == '[' || c == ']' || c == '\\' || c == '^' || c == '`' ||
                     c == '{' || c == '}' || c == '|' || c == '~') c = '?';
            sep[ns++] = c;
        }
        oct[no++] = (unsigned char)ns;              /* UDL in septets */
        unsigned acc = 0;
        int bits = 0;
        for (int i = 0; i < ns; i++) {
            acc |= (unsigned)(sep[i] & 0x7F) << bits;
            bits += 7;
            while (bits >= 8) { oct[no++] = (unsigned char)(acc & 0xFF); acc >>= 8; bits -= 8; }
        }
        if (bits > 0) oct[no++] = (unsigned char)(acc & 0xFF);
        int h = 0;
        for (int i = 0; i < no && h < (int)sizeof(md_sms_pdu) - 2; i++) {
            md_sms_pdu[h++] = hx[oct[i] >> 4];
            md_sms_pdu[h++] = hx[oct[i] & 15];
        }
        md_sms_pdu[h] = 0;
        md_sms_pdu_octets = no - 1;
    }
    /* State 9 = queued: periodic queries stop and their replies drain for
     * 1.2 s, so an ERROR meant for them cannot abort this message. md_poll
     * then sends AT+CMGF=1 (state 1). */
    md_sms_state = 9;
    md_sms_quiet_ms = now + 1200u;
    md_sms_deadline_ms = now + 20000u;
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
    md_sms_cfg_step = 0;   /* back to text mode (CMGF=1, CSDH, CNMI) for incoming SMS */
    md_strcpy(md_sms_status, status, sizeof(md_sms_status));
}

/* Radio on/off for airplane mode. Stock sends AT+EFUN=1 when only SIM1 is
 * present, AT+EFUN=3 if SIM2 also present, AT+EFUN=0 turns the RF off and
 * keeps the SIMs readable. */
static void md_radio_apply(void) {
    if (opt_airplane) md_send_at("AT+EFUN=0");
    else md_send_at(md_active_sim == 1 ? "AT+EFUN=2" :
                    md_sim_state[1] == SIM_ST_ABSENT ? "AT+EFUN=1" : "AT+EFUN=3");
}

static void md_set_airplane(int on) {
    opt_airplane = on ? 1 : 0;
    if (md_ready && md_init_step > 17) md_radio_apply(); /* else init step 17 applies it */
    if (opt_airplane) { md_operator[0] = 0; md_sig_bars = 0; }
    cfg_save();
}

static void md_query_sim(void) {
    md_cpin_sim = md_send_at("AT+CPIN?") ? md_active_sim : -1;
}

/* Speech enhancement parameters (stock SpeechDriverLAD::
 * SetAllSpeechEnhancementInfoToModem at every modem boot): NB 0x2f71, WB
 * 0x2f73. The blobs are the stock defaults from libcustom_nvram.so,
 * extracted at firmware build time. Without them calls are silent. */
static void md_speech_params(void) {
    static const struct { const char *path; unsigned id; } prm[2] = {
        { "/system/share/pspphone/speech/nb.bin", 0x2f71 },
        { "/system/share/pspphone/speech/wb.bin", 0x2f73 },
    };
    static char buf[2 + 4096];
    for (int k = 0; k < 2; k++) {
        int fd = (int)sc3(5, (long)prm[k].path, 0, 0);
        if (fd < 0) continue;
        long n = sc3(3, fd, (long)(buf + 2), sizeof(buf) - 2);
        sc1(6, fd);
        if (n <= 0) continue;
        buf[0] = (char)(prm[k].id & 0xff);
        buf[1] = (char)(prm[k].id >> 8);
        int out = (int)sc3(5, (long)"/sys/class/misc/mt6592_md1/speech_param", 1, 0);
        if (out < 0) continue;
        sc3(4, out, (long)buf, n + 2);
        sc1(6, out);
    }
}

/* Speech control message to MD1 (stock SpeechDriverLAD over CCCI_PCM_TX). */
static void md_speech(unsigned id, unsigned p16) {
    static const char hx[] = "0123456789abcdef";
    char b[16];
    int n = 0;
    for (int sh = 12; sh >= 0; sh -= 4) b[n++] = hx[(id >> sh) & 15];
    b[n++] = ' ';
    for (int sh = 12; sh >= 0; sh -= 4) b[n++] = hx[(p16 >> sh) & 15];
    b[n] = 0;
    write_file_str("/sys/class/misc/mt6592_md1/speech", b);
}

/* Mode + gains as stock Android: earpiece mode 0, UL gain 0x40, DL 0 dB;
 * loudspeaker mode 2, UL gain 0x34, DL -8. */
static void md_speech_route(int spk) {
    md_speech(0x2f22, spk ? 2 : 0);          /* SetSpeechMode */
    md_speech(0x2f01, spk ? 0x34 : 0x40);    /* SetUplinkGain */
    md_speech(0x2f00, spk ? 0xfff8 : 0);     /* SetDownlinkGain */
}

static int md_speech_on = 0, md_spk_saved = -1;
static void ringer_end(void);   /* ringer.h: restores its own speaker switch */

static void md_call_audio(int on) {
    if (on && !md_speech_on) {
        md_speech_on = 1;
        ringer_end();   /* before routing, or it switches the speaker back */
        md_spk_saved = audio_spk_on;
        /* earpiece unless the VIVAVOCE profile is selected */
        audio_gpio119_speaker(p_profile == 4);
        au_ctl_write("Modem Call Switch", 1);
        md_speech(0x2f10, 16000);            /* SetModemSideSamplingRate */
        md_speech(0x2f22, audio_spk_on ? 2 : 0);
        md_speech(0x2f20, 0);                /* SpeechOn (normal call) */
        md_speech_route(audio_spk_on);
        md_speech(0x2f02, 0);                /* uplink / downlink unmute */
        md_speech(0x2f03, 0);
    } else if (!on && md_speech_on) {
        md_speech_on = 0;
        md_speech(0x2f21, 0);                /* SpeechOff */
        au_ctl_write("Modem Call Switch", 0);
        /* the driver turns the amp off with the call path: always rewrite it */
        audio_gpio119_speaker(md_spk_saved >= 0 ? md_spk_saved : 1);
        md_spk_saved = -1;
    }
}

/* Earpiece <-> loudspeaker during a call. */
static void md_call_toggle_speaker(void) {
    audio_gpio119_speaker(!audio_spk_on);
    if (md_speech_on) md_speech_route(audio_spk_on);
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

/* ---- Mobile data (any SIM) ------------------------------------------------
 * Same AT sequence as the stock MTK RIL: EGTYPE=1, CGDCONT, CGACT, then
 * CGDATA="M-UPS" binds the context to ccmni0; CGPADDR gives the address and
 * CGPRCO? the DNS servers. The route via ccmni0 has a higher metric than
 * Wi-Fi's, so Wi-Fi wins whenever it is connected. One command at a time,
 * driven from the idle poll; md_data_wait marks the command in flight. */
static int  md_data_enabled = 1;      /* DATI MOBILI setting (saved) */
static int  md_data_step = 0;         /* 0 down, 1..6 bringing up, 7 up */
static int  md_data_wait = 0;
static unsigned md_data_next_ms = 0;
static int  md_data_apn_try = 0;      /* 0 = table APN, 1 = network default "" */
static int  md_data_fails = 0;
static unsigned md_data_retry_ms = 0;
static char md_data_dns[2][40];

static int md_ci_eq(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return 0;
    }
    return 1;
}

/* Internet APN for the SIM in use, from /system/share/pspphone/apns.txt
 * (LineageOS + stock lists, built by tools/build_firmware.py install_apns):
 * an MVNO line whose SPN or IMSI pattern matches wins over the plain network
 * line. If nothing is known the network default ("") is used. */
static const char *md_data_apn(void) {
    const char *im = md_imsi[md_active_sim];
    const char *spn = md_spn[md_active_sim];
    if (md_data_apn_try || !im[0]) return "";
    static char apn[64];
    static char buf[160 * 1024];
    static int loaded = -1;
    if (loaded < 0) {
        loaded = 0;
        int fd = (int)sc3(5, (long)"/system/share/pspphone/apns.txt", 0, 0);
        if (fd >= 0) {
            long n, t = 0;
            while ((n = sc3(3, fd, (long)(buf + t), sizeof(buf) - 1 - t)) > 0) t += n;
            sc1(6, fd);
            buf[t] = 0;
            loaded = t > 0;
        }
    }
    const char *base = 0;
    int base_len = 0, base_klen = 0;
    int spn_len = 0;
    while (spn[spn_len]) spn_len++;
    while (spn_len > 0 && spn[spn_len - 1] == ' ') spn_len--;
    for (const char *l = loaded ? buf : ""; *l; ) {
        const char *e = l;
        while (*e && *e != '\n') e++;
        int k = 0;
        while (l[k] >= '0' && l[k] <= '9') k++;
        int match = (k == 5 || k == 6) && l[k] == ' ';
        for (int i = 0; match && i < k; i++) if (l[i] != im[i]) match = 0;
        if (match) {
            const char *a = l + k + 1, *ae = a;
            while (ae < e && *ae != ' ') ae++;
            const char *mv = ae < e ? ae + 1 : e;
            if (mv >= e) {
                /* plain network line: 3-digit MNC preferred for mcc 3xx */
                int better = !base || (k != base_klen && (k > base_klen) == (im[0] == '3'));
                if (better) { base = a; base_len = (int)(ae - a); base_klen = k; }
            } else {
                const char *val = mv;
                while (val < e && *val != ' ') val++;
                if (val < e) val++;
                int vlen = (int)(e - val), hit = 0;
                if (mv[0] == 's' && vlen == spn_len && spn_len) hit = md_ci_eq(val, spn, vlen);
                else if (mv[0] == 'i') {
                    hit = 1;
                    for (int i = 0; i < vlen; i++)
                        if (!im[i] || (val[i] != 'x' && val[i] != 'X' && val[i] != im[i])) { hit = 0; break; }
                }
                if (hit) {
                    int o = 0;
                    for (const char *q = a; q < ae && o < (int)sizeof(apn) - 1; q++) apn[o++] = *q;
                    apn[o] = 0;
                    return apn;
                }
            }
        }
        l = *e ? e + 1 : e;
    }
    /* MVNOs the lists miss on their host network codes */
    if (md_starts(im, "22210") && spn_len >= 2 && md_ci_eq(spn, "HO", 2)) return "web.ho-mobile.it";
    if ((md_starts(im, "22288") || md_starts(im, "22299")) && spn_len >= 4 && md_ci_eq(spn, "VERY", 4)) return "mobile.very.it";
    if (base) {
        int o = 0;
        for (int i = 0; i < base_len && o < (int)sizeof(apn) - 1; i++) apn[o++] = base[i];
        apn[o] = 0;
        return apn;
    }
    if (md_starts(im, "22201")) return "ibox.tim.it";
    if (md_starts(im, "22210")) return "mobile.vodafone.it";
    if (md_starts(im, "22288") || md_starts(im, "22299")) return "internet.it";
    if (md_starts(im, "22250")) return "iliad";
    return "";
}

static void md_data_sh(const char *cmd) {
    long pid = sc1(2, 0);
    if (pid == 0) {
        const char *argv[4] = { "/bin/sh", "-c", cmd, 0 };
        const char *envp[2] = { "PATH=/system/bin:/bin:/sbin", 0 };
        sc3(11, (long)"/bin/sh", (long)argv, (long)envp);
        sc1(1, 1);
    }
}

static void md_cat(char **o, char *e, const char *s) { while (*s && *o < e) *(*o)++ = *s++; }

static void md_gprs_apply_ip(const char *ip) {
    static char cmd[512];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    if (!ip || !ip[0] || (ip[0] == '0' && ip[1] == '.')) return;
    md_strcpy(md_gprs_ip, ip, sizeof(md_gprs_ip));
    md_cat(&o, e, "/bin/ifconfig ccmni0 ");
    md_cat(&o, e, ip);
    md_cat(&o, e, " netmask 255.255.255.255 up; /bin/route del default dev ccmni0 2>/dev/null; "
                  "/bin/route add default dev ccmni0 metric 50; ");
    if (wifi_state != WST_CONNECTED) {
        /* Wi-Fi writes its own servers when it connects */
        md_cat(&o, e, "{ ");
        for (int i = 0; i < 2; i++) if (md_data_dns[i][0]) {
            md_cat(&o, e, "echo nameserver "); md_cat(&o, e, md_data_dns[i]); md_cat(&o, e, "; ");
        }
        md_cat(&o, e, "echo nameserver 1.1.1.1; echo nameserver 8.8.8.8; } > /etc/resolv.conf");
    }
    *o = 0;
    md_data_sh(cmd);
}

static void md_data_down(int deactivate, unsigned retry_after) {
    if (deactivate && md_data_step) md_send_at("AT+CGACT=0,1");
    if (md_data_step || md_gprs_ip[0])
        md_data_sh("/bin/route del default dev ccmni0 2>/dev/null; /bin/ifconfig ccmni0 down 2>/dev/null");
    md_data_step = 0;
    md_data_wait = 0;
    md_gprs_on = 0;
    md_gprs_step = 0;
    md_gprs_ip[0] = 0;
    md_data_retry_ms = now_ms() + retry_after;
}

/* Next AT command of the bring-up; 1 if one was sent. */
static int md_data_poll(unsigned now) {
    int can = md_data_enabled && !opt_airplane && md_init_step >= 23 && !md_in_call &&
              md_sim_state[md_active_sim] == SIM_ST_READY &&
              (md_registration == 1 || md_registration == 5) && md_imsi[md_active_sim][0];
    if (!can) {
        if (md_data_step) md_data_down(md_data_enabled && !opt_airplane ? 0 : 1, 3000u);
        return 0;
    }
    if (md_data_wait || md_data_step == 7) return 0;
    if (md_data_step == 0 && md_data_retry_ms && (int)(now - md_data_retry_ms) < 0) return 0;
    char cmd[96];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    switch (md_data_step) {
    case 0: md_data_step = 1; /* fall through */
    case 1: md_cat(&o, e, "AT+EGTYPE=1"); break;
    case 2:
        md_cat(&o, e, "AT+CGDCONT=1,\"IP\",\"");
        md_cat(&o, e, md_data_apn());
        md_cat(&o, e, "\",,0,0");
        break;
    case 3: md_cat(&o, e, "AT+CGACT=1,1"); break;
    case 4: md_cat(&o, e, "AT+CGDATA=\"M-UPS\",1"); break;
    case 5: md_data_dns[0][0] = md_data_dns[1][0] = 0; md_cat(&o, e, "AT+CGPRCO?"); break;
    case 6: md_cat(&o, e, "AT+CGPADDR=1"); break;
    default: return 0;
    }
    *o = 0;
    md_gprs_on = 1;
    md_data_wait = 1;
    return md_send_at(cmd);
}

/* OK / ERROR for the command in flight */
static void md_data_result(int ok) {
    md_data_wait = 0;
    if (ok) {
        if (md_data_step == 6) {
            if (md_gprs_ip[0]) { md_data_step = 7; md_data_fails = 0; md_data_apn_try = 0; }
            else md_data_down(1, 5000u);
        } else md_data_step++;
        return;
    }
    if (md_data_step == 1 || md_data_step == 5) { md_data_step++; return; } /* optional */
    /* activation refused: next time the network default APN, then back off */
    md_data_fails++;
    md_data_apn_try = !md_data_apn_try;
    md_data_down(md_data_step >= 3, md_data_fails < 3 ? 4000u : 60000u);
}

static void md_gprs_toggle(void) {
    md_data_enabled = !md_data_enabled;
    md_data_fails = 0;
    md_data_apn_try = 0;
    md_data_retry_ms = 0;
    if (!md_data_enabled) md_data_down(1, 0);
    cfg_save();
}

static const char *md_gprs_str(void) {
    if (!md_data_enabled) return "OFF";
    if (md_data_step == 7 && md_gprs_ip[0]) return wifi_state == WST_CONNECTED ? "ON (WI-FI IN USO)" : "CONNESSO";
    if (opt_airplane) return "AEREO";
    if (md_sim_state[md_active_sim] != SIM_ST_READY) return "NESSUNA SIM";
    if (md_data_step) return "CONNESSIONE...";
    return md_data_fails ? "IN ATTESA RETE" : "ON";
}

static int md_rat_from_act(const char *p) {
    if (*p < '0' || *p > '6' || (p[1] && p[1] != ',')) return -1;
    return *p == '0' || *p == '1' || *p == '3' ? 2 : 3;
}

static void md_clear_network(void) {
    md_registration = -1;
    md_csq_rssi = 99;
    md_sig_bars = 0;
    md_operator[0] = 0;
    md_actual_rat = -1;
}

static const char *md_registration_label(void) {
    switch (md_registration) {
    case 0: return "NON REGISTRATA";
    case 1: return "REGISTRATA";
    case 2: return "IN RICERCA";
    case 3: return "RETE NEGATA";
    case 5: return "ROAMING";
    default: return "IN ATTESA";
    }
}

static void md_select_sim(int sim) {
    if (md_active_sim != !!sim) md_clear_network();
    md_active_sim = sim ? 1 : 0;
    md_send_at(md_active_sim == 0 ? "AT+ESUO=4" : "AT+ESUO=5");
    md_query_sim();
}

static void md_submit_pin(int sim, const char *pin, const char *new_pin) {
    char cmd[48];
    char *o = cmd, *e = cmd + sizeof(cmd) - 1;
    const char *p;
    if (md_active_sim != !!sim) md_clear_network();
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
    md_call_stat = 2;
    md_call_end_msg[0] = 0;
    md_call_end_ms = 0;
    md_in_call = 1;
    md_call_answered = 1;
    md_call_audio(1);
}

static void md_answer(void) {
    md_send_at("ATA");
    md_call_stat = 0;
    md_call_end_msg[0] = 0;
    md_call_end_ms = 0;
    md_ringing = 0;
    md_in_call = 1;
    md_call_answered = 1;
    if (md_caller_id[0]) md_strcpy(md_call_number, md_caller_id, sizeof(md_call_number));
    md_call_audio(1);
}

static void md_hangup(void) {
    md_send_at("ATH");
    md_call_stat = -1;
    md_ringing = 0;
    md_in_call = 0;
    md_call_answered = 0;
    md_call_audio(0);
}

/* Incoming call ended before it was answered: count it as missed. Stops
 * ringtone and vibration on the next ringer_tick() (md_ringing = 0). */
static void md_ring_stopped(void) {
    if (md_ringing && !md_call_answered) {
        md_missed_cnt++;
        md_missed_event = 1;
        md_strcpy(md_last_missed_num, md_caller_id[0] ? md_caller_id : "SCONOSCIUTO", sizeof(md_last_missed_num));
    }
    md_ringing = 0;
    md_ring_gone = 0;
    md_ring_clcc_seen = 0;
}

static void md_set_end_msg(const char *m) {
    md_strcpy(md_call_end_msg, m, sizeof(md_call_end_msg));
    md_call_end_ms = now_ms();
    if (!md_call_end_ms) md_call_end_ms = 1;
}

/* 3GPP TS 24.008 cause from AT+CEER, in words. */
static const char *md_cause_text(int c) {
    switch (c) {
    case 16: case 31: return "CHIAMATA TERMINATA";
    case 17: return "NUMERO OCCUPATO";
    case 18: case 19: return "NESSUNA RISPOSTA";
    case 21: return "CHIAMATA RIFIUTATA";
    case 1:  return "NUMERO INESISTENTE";
    case 22: return "NUMERO CAMBIATO";
    case 27: return "DESTINAZIONE NON RAGGIUNGIBILE";
    case 28: return "NUMERO NON VALIDO";
    case 34: case 38: case 41: case 42: case 44: case 47: return "RETE NON DISPONIBILE";
    case 50: case 55: case 57: case 69: return "SERVIZIO NON ABILITATO";
    case 63: case 79: return "SERVIZIO NON DISPONIBILE";
    case 68: return "CREDITO ESAURITO";
    default: return "CHIAMATA NON RIUSCITA";
    }
}

static int md_hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Text of a received SMS for the UI font: UCS2 hex (dcs 8) decoded, accented
 * letters folded to plain ones, anything else outside ASCII becomes '?'. */
static void md_sms_store_text(const char *t);

/* SMS-DELIVER PDU (hex) -> md_sms_rx_num / md_sms_rx_text. */
static void md_sms_decode_pdu(const char *h) {
    unsigned char o[200];
    int n = 0;
    while (h[0] && h[1] && n < (int)sizeof(o)) {
        int a = md_hexv(h[0]), b = md_hexv(h[1]);
        if (a < 0 || b < 0) break;
        o[n++] = (unsigned char)(a << 4 | b);
        h += 2;
    }
    md_sms_rx_num[0] = 0;
    md_strcpy(md_sms_rx_text, "SMS NON LEGGIBILE", sizeof(md_sms_rx_text));
    int p = 0;
    if (n < 2) return;
    p += 1 + o[0];                                   /* SMSC */
    if (p >= n) return;
    int fo = o[p++];
    int nd = p < n ? o[p++] : 0, toa = p < n ? o[p++] : 0;
    int k = 0;
    if ((toa & 0x70) == 0x50) {                      /* alphanumeric sender: GSM 7-bit */
        int ns = nd * 4 / 7;
        for (int i = 0; i < ns && k < (int)sizeof(md_sms_rx_num) - 1; i++) {
            int bit = i * 7, by = p + bit / 8, sh = bit % 8;
            int v = (o[by] >> sh) | (by + 1 < n ? o[by + 1] << (8 - sh) : 0);
            v &= 0x7F;
            md_sms_rx_num[k++] = (char)(v >= 32 && v < 127 ? v : ' ');
        }
    } else {
        if ((toa & 0x70) == 0x10 && k < (int)sizeof(md_sms_rx_num) - 1) md_sms_rx_num[k++] = '+';
        for (int i = 0; i < nd && k < (int)sizeof(md_sms_rx_num) - 1; i++) {
            int byte = o[p + i / 2];
            int dg = (i & 1) ? byte >> 4 : byte & 15;
            if (dg < 10) md_sms_rx_num[k++] = (char)('0' + dg);
        }
    }
    md_sms_rx_num[k] = 0;
    p += (nd + 1) / 2;
    if (p + 10 > n) return;
    p++;                                             /* PID */
    int dcs = o[p++];
    p += 7;                                          /* SCTS */
    int udl = o[p++];
    int ud = p, hdr = 0;
    if ((fo & 0x40) && ud < n) hdr = o[ud] + 1;      /* user data header (long SMS) */
    char txt[400];
    int t = 0;
    if ((dcs & 0x0C) == 0x08) {                      /* UCS2: hand the hex to md_sms_store_text */
        static const char hx[] = "0123456789ABCDEF";
        for (int i = ud + hdr; i < ud + udl && i < n && t < (int)sizeof(txt) - 2; i++) {
            txt[t++] = hx[o[i] >> 4];
            txt[t++] = hx[o[i] & 15];
        }
        txt[t] = 0;
        md_sms_rx_dcs = 8;
    } else if ((dcs & 0x0C) == 0x00) {               /* GSM 7-bit default alphabet */
        int skip = hdr ? (hdr * 8 + 6) / 7 : 0;
        for (int i = skip; i < udl && t < (int)sizeof(txt) - 1; i++) {
            int bit = i * 7, by = ud + bit / 8, sh = bit % 8;
            if (by >= n) break;
            int v = (o[by] >> sh) | (by + 1 < n ? o[by + 1] << (8 - sh) : 0);
            v &= 0x7F;
            if (v == 0x1B) continue;                 /* escape to the extension table */
            char c = v == 0x00 ? '@' : v == 0x02 ? '$' : v == 0x11 ? '_' : (v >= 32 && v < 127) ? (char)v : '?';
            txt[t++] = c;
        }
        txt[t] = 0;
        md_sms_rx_dcs = 0;
    } else {
        for (int i = ud + hdr; i < ud + udl && i < n && t < (int)sizeof(txt) - 1; i++)
            txt[t++] = (char)(o[i] >= 32 && o[i] < 127 ? o[i] : '?');
        txt[t] = 0;
        md_sms_rx_dcs = 0;
    }
    md_sms_store_text(txt);
}

static void md_sms_store_text(const char *t) {
    int o = 0, n = 0;
    while (t[n]) n++;
    int hex = (md_sms_rx_dcs & 0x0c) == 0x08 && n % 4 == 0;
    for (int i = 0; hex && i < n; i++) if (md_hexv(t[i]) < 0) hex = 0;
    for (int i = 0; i < n && o < (int)sizeof(md_sms_rx_text) - 1; ) {
        unsigned c;
        if (hex) {
            c = (unsigned)(md_hexv(t[i]) << 12 | md_hexv(t[i + 1]) << 8 | md_hexv(t[i + 2]) << 4 | md_hexv(t[i + 3]));
            i += 4;
            if (c >= 0xd800 && c < 0xe000) { if (c < 0xdc00) md_sms_rx_text[o++] = '?'; continue; }
        } else {
            c = (unsigned char)t[i++];
        }
        if (c >= 0xe0 && c <= 0xe5) c = 'a';
        else if (c >= 0xe8 && c <= 0xeb) c = 'e';
        else if (c >= 0xec && c <= 0xef) c = 'i';
        else if (c >= 0xf2 && c <= 0xf6) c = 'o';
        else if (c >= 0xf9 && c <= 0xfc) c = 'u';
        else if (c >= 0xc0 && c <= 0xc5) c = 'A';
        else if (c >= 0xc8 && c <= 0xcb) c = 'E';
        else if (c >= 0xcc && c <= 0xcf) c = 'I';
        else if (c >= 0xd2 && c <= 0xd6) c = 'O';
        else if (c >= 0xd9 && c <= 0xdc) c = 'U';
        else if (c == 0x2019 || c == 0x2018) c = '\'';
        else if (c == 0x201c || c == 0x201d) c = '"';
        else if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        else if (c < 32 || c > 126) c = '?';
        md_sms_rx_text[o++] = (char)c;
    }
    md_sms_rx_text[o] = 0;
}

/* USSD (*122#, *123#...): AT+CUSD=1,"code",15; the network answers with an
 * unsolicited +CUSD: m,"text",dcs. dcs 72 (UCS2) comes as hex: decoded to
 * plain ASCII for the font. md_ussd_event tells the UI to show it. */
static char md_ussd_text[400];
static char md_ussd_code[24];
static int  md_ussd_event, md_ussd_wait;   /* wait: 1 standard CUSD, 2 MediaTek ECUSD */
static unsigned md_ussd_deadline;

static int md_is_ussd(const char *num) {
    if (!num || (num[0] != '*' && num[0] != '#')) return 0;
    int n = 0;
    while (num[n]) n++;
    return n >= 2 && num[n - 1] == '#';
}

static int md_ussd_send(const char *code) {
    if (md_tty_fd < 0 || md_init_step < 23 || md_sim_state[md_active_sim] != SIM_ST_READY) return 0;
    char cmd[64];
    int i = 0;
    const char *p = "AT+CUSD=1,\"";
    while (*p) cmd[i++] = *p++;
    int cn = 0;
    for (p = code; *p && i < 50; p++)
        if ((*p >= '0' && *p <= '9') || *p == '*' || *p == '#') { cmd[i++] = *p; if (cn < 23) md_ussd_code[cn++] = *p; }
    md_ussd_code[cn] = 0;
    p = "\",15";
    while (*p) cmd[i++] = *p++;
    cmd[i] = 0;
    if (!md_send_at(cmd)) return 0;
    md_ussd_wait = 1;
    md_ussd_deadline = now_ms() + 30000u;
    md_strcpy(md_ussd_text, "RICHIESTA INVIATA, ATTENDI...", sizeof(md_ussd_text));
    return 1;
}

static int md_ussd_hexv(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* The standard command was refused: MediaTek's own AT+ECUSD (as its RIL). */
static int md_ussd_try_ecusd(void) {
    if (md_ussd_wait != 1 || !md_ussd_code[0]) return 0;
    char cmd[64];
    int i = 0;
    const char *p = "AT+ECUSD=1,1,\"";
    while (*p) cmd[i++] = *p++;
    for (p = md_ussd_code; *p; p++) cmd[i++] = *p;
    cmd[i++] = '"';
    cmd[i] = 0;
    if (!md_send_at(cmd)) return 0;
    md_ussd_wait = 2;
    md_ussd_deadline = now_ms() + 30000u;
    return 1;
}

static void md_ussd_line(const char *line) {
    /* +CUSD: <m>[,"<str>",<dcs>] */
    write_file_str("/tmp/md-ussd-raw.txt", line);
    const char *p = line + 6;
    while (*p == ' ') p++;
    int mode = *p >= '0' && *p <= '9' ? *p - '0' : 0;
    if (mode == 4 && md_ussd_try_ecusd()) return;   /* 4 = operation not supported */
    while (*p && *p != '"') p++;
    char raw[400];
    int n = 0;
    if (*p == '"') for (p++; *p && *p != '"' && n < (int)sizeof(raw) - 1; p++) raw[n++] = *p;
    raw[n] = 0;
    int dcs = 15;
    if (*p == '"') { p++; while (*p == ',' || *p == ' ') p++; if (*p >= '0' && *p <= '9') { dcs = 0; while (*p >= '0' && *p <= '9') dcs = dcs * 10 + (*p++ - '0'); } }
    int hex = n >= 4 && (n % 4) == 0;
    for (int i = 0; i < n && hex; i++) hex = md_ussd_hexv(raw[i]) >= 0;
    int o = 0;
    if ((dcs == 72 || (dcs & 0x0c) == 0x08) && hex) {
        for (int i = 0; i + 3 < n && o < (int)sizeof(md_ussd_text) - 1; i += 4) {
            int u = (md_ussd_hexv(raw[i]) << 12) | (md_ussd_hexv(raw[i + 1]) << 8) | (md_ussd_hexv(raw[i + 2]) << 4) | md_ussd_hexv(raw[i + 3]);
            if (u == 0x20AC) { if (o < (int)sizeof(md_ussd_text) - 4) { md_ussd_text[o++] = 'E'; md_ussd_text[o++] = 'U'; md_ussd_text[o++] = 'R'; } continue; }
            if (u >= 0xE0 && u <= 0xE5) u = 'a'; else if (u >= 0xE8 && u <= 0xEB) u = 'e';
            else if (u >= 0xEC && u <= 0xEF) u = 'i'; else if (u >= 0xF2 && u <= 0xF6) u = 'o';
            else if (u >= 0xF9 && u <= 0xFC) u = 'u';
            md_ussd_text[o++] = (u == 10 || u == 13) ? ' ' : (u >= 32 && u < 127) ? (char)u : ' ';
        }
    } else {
        for (int i = 0; i < n && o < (int)sizeof(md_ussd_text) - 1; i++)
            md_ussd_text[o++] = (raw[i] == 10 || raw[i] == 13) ? ' ' : (unsigned char)raw[i] >= 32 && (unsigned char)raw[i] < 127 ? raw[i] : ' ';
    }
    md_ussd_text[o] = 0;
    for (int i = 0; i < o; i++) if (md_ussd_text[i] >= 'a' && md_ussd_text[i] <= 'z') md_ussd_text[i] -= 32;  /* uppercase font */
    if (!o) md_strcpy(md_ussd_text, mode == 2 ? "SESSIONE USSD TERMINATA" : "NESSUNA RISPOSTA DALLA RETE", sizeof(md_ussd_text));
    if (mode == 1) md_send_at("AT+CUSD=2");          /* menus: end the session, no reply UI yet */
    md_ussd_wait = 0;
    md_ussd_event = 1;
    write_file_str("/tmp/md-ussd.txt", md_ussd_text);   /* last answer, for USB debugging */
}

static int md_pb_num(const char **pp) {
    const char *p = *pp;
    while (*p && (*p < '0' || *p > '9')) p++;
    int v = 0;
    while (*p >= '0' && *p <= '9' && v < 100000) v = v * 10 + (*p++ - '0');
    *pp = p;
    return v;
}

/* Last 9 digits of a number, to compare +39... with the national form. */
static void md_pb_key(const char *num, char *out) {
    char d[32];
    int n = 0;
    for (; num && *num && n < 31; num++) if (*num >= '0' && *num <= '9') d[n++] = *num;
    int s = n > 9 ? n - 9 : 0, k = 0;
    for (int i = s; i < n; i++) out[k++] = d[i];
    out[k] = 0;
}

static int md_pb_start(void) {
    if (md_pb_state >= 1 && md_pb_state <= 8) return 0;
    if (md_tty_fd < 0 || md_init_step < 23 || md_sim_state[md_active_sim] != SIM_ST_READY ||
        md_sms_state || md_cnum_query == 1 || md_data_wait || md_in_call || md_ringing) return 0;
    for (int i = 0; i < MD_PB_SLOTS + 2; i++) md_pb_slot[i] = 0;
    md_pb_total = md_pb_used = md_pb_sim_cnt = 0;
    md_pb_first = 1; md_pb_last = 0; md_pb_nlen = 20; md_pb_tlen = 14;
    md_pb_wr_cnt = md_pb_wr_pos = md_pb_wr_ok = md_pb_wr_fail = 0;
    md_pb_err = "";
    md_pb_quiet = now_ms() + 1500u;
    md_pb_state = 1;
    return 1;
}

static void md_pb_fail(const char *msg) { md_pb_err = msg; md_pb_state = 10; }

/* Next entry to an empty slot; state 9 when the list or the SIM is done. */
static void md_pb_write_next(void) {
    while (md_pb_wr_pos < md_pb_wr_cnt) {
        int s = md_pb_wr_slot + 1;
        while (s <= md_pb_last && s <= MD_PB_SLOTS && md_pb_slot[s]) s++;
        if (s > md_pb_last || s > MD_PB_SLOTS) break;
        md_pb_wr_slot = s;
        char cmd[128];
        int i = 0;
        const char *p = "AT+CPBW=";
        while (*p) cmd[i++] = *p++;
        char t[8]; int tn = 0, v = s;
        do { t[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (tn) cmd[i++] = t[--tn];
        cmd[i++] = ','; cmd[i++] = '"';
        const char *num = md_pb_wr_num[md_pb_wr_pos];
        int intl = num[0] == '+', nl = 0;
        for (p = num; *p && nl < md_pb_nlen && i < 70; p++, nl++) cmd[i++] = *p;
        cmd[i++] = '"'; cmd[i++] = ',';
        p = intl ? "145" : "129";
        while (*p) cmd[i++] = *p++;
        cmd[i++] = ','; cmd[i++] = '"';
        int tl = 0;
        for (p = md_pb_wr_name[md_pb_wr_pos]; *p && tl < md_pb_tlen && i < 120; p++, tl++)
            cmd[i++] = (*p == '"' || (unsigned char)*p < 32 || (unsigned char)*p > 126) ? ' ' : *p;
        cmd[i++] = '"';
        cmd[i] = 0;
        if (md_send_at(cmd)) {
            md_pb_state = 8;
            md_pb_deadline = now_ms() + 6000u;
            return;
        }
        md_pb_wr_fail++;
        md_pb_wr_pos++;
    }
    md_pb_state = 9;
}

/* Lines for the SIM phonebook transaction. 1 if consumed. */
static int md_pb_line(const char *line) {
    int ok = md_starts(line, "OK");
    int err = md_starts(line, "ERROR") || md_starts(line, "+CME ERROR");
    if (md_pb_state == 3 && md_starts(line, "+CPBS:")) {
        const char *p = line + 6;
        while (*p && *p != ',') p++;
        md_pb_used = md_pb_num(&p);
        md_pb_total = md_pb_num(&p);
        return 1;
    }
    if (md_pb_state == 4 && md_starts(line, "+CPBW:")) {
        /* +CPBW: (1-250),40,(129,145),14 */
        const char *p = line + 6;
        md_pb_first = md_pb_num(&p);
        md_pb_last = md_pb_num(&p);
        while (*p && *p != ',') p++;
        int nl = md_pb_num(&p);
        while (*p && *p != ')') p++;
        int tl = md_pb_num(&p);
        if (nl > 0) md_pb_nlen = nl;
        if (tl > 0) md_pb_tlen = tl;
        if (md_pb_nlen > 40) md_pb_nlen = 40;
        if (md_pb_tlen > 23) md_pb_tlen = 23;
        return 1;
    }
    if (md_pb_state == 5 && md_starts(line, "+CPBR:")) {
        const char *p = line + 6;
        int idx = md_pb_num(&p);
        if (idx > 0 && idx <= MD_PB_SLOTS) md_pb_slot[idx] = 1;
        while (*p && *p != '"') p++;
        if (*p == '"' && md_pb_sim_cnt < MD_PB_SLOTS) {
            char num[32]; int n = 0;
            for (p++; *p && *p != '"' && n < 31; p++) num[n++] = *p;
            num[n] = 0;
            md_pb_key(num, md_pb_sim_num[md_pb_sim_cnt]);
            if (md_pb_sim_num[md_pb_sim_cnt][0]) md_pb_sim_cnt++;
        }
        return 1;
    }
    if (!ok && !err) return 0;
    unsigned now = now_ms();
    switch (md_pb_state) {
    case 2:
        if (err) { md_pb_fail("SIM NON PRONTA"); break; }
        md_send_at("AT+CPBS?");
        md_pb_state = 3; md_pb_deadline = now + 6000u;
        break;
    case 3:
        if (err) { md_pb_fail("RUBRICA SIM NON LEGGIBILE"); break; }
        md_send_at("AT+CPBW=?");
        md_pb_state = 4; md_pb_deadline = now + 6000u;
        break;
    case 4: {
        if (err) { md_pb_fail("RUBRICA SIM NON SCRIVIBILE"); break; }
        if (md_pb_last <= 0 || md_pb_last < md_pb_first) md_pb_last = md_pb_first + md_pb_total - 1;
        if (md_pb_last > MD_PB_SLOTS) md_pb_last = MD_PB_SLOTS;
        if (md_pb_first < 1) md_pb_first = 1;
        if (md_pb_total <= 0) md_pb_total = md_pb_last - md_pb_first + 1;
        if (md_pb_last < md_pb_first) { md_pb_fail("RUBRICA SIM NON TROVATA"); break; }
        char cmd[40]; int i = 0;
        const char *p = "AT+CPBR=";
        while (*p) cmd[i++] = *p++;
        int vals[2] = { md_pb_first, md_pb_last };
        for (int k = 0; k < 2; k++) {
            char t[8]; int tn = 0, v = vals[k];
            do { t[tn++] = (char)('0' + v % 10); v /= 10; } while (v);
            while (tn) cmd[i++] = t[--tn];
            if (!k) cmd[i++] = ',';
        }
        cmd[i] = 0;
        md_send_at(cmd);
        md_pb_state = 5; md_pb_deadline = now + 40000u;
        break;
    }
    case 5:
        /* an empty SIM may answer +CME ERROR: 22 (not found) */
        md_pb_used = 0;
        for (int s = md_pb_first; s <= md_pb_last; s++) md_pb_used += md_pb_slot[s];
        md_pb_state = 6;
        break;
    case 8:
        if (ok) { md_pb_wr_ok++; md_pb_slot[md_pb_wr_slot] = 1; md_pb_used++; }
        else md_pb_wr_fail++;
        md_pb_wr_pos++;
        md_pb_write_next();
        break;
    default:
        return 0;
    }
    return 1;
}

/* Called from md_poll: 1 while the transaction owns the AT channel. */
static int md_pb_poll(unsigned now) {
    if (md_pb_state < 1 || md_pb_state > 8 || md_pb_state == 6) return 0;
    if (md_in_call || md_ringing) { md_pb_deadline = now + 6000u; md_pb_quiet = now + 1500u; return 0; }
    if (md_pb_state == 1) {
        if ((int)(now - md_pb_quiet) >= 0) {
            if (md_send_at("AT+CPBS=\"SM\"")) { md_pb_state = 2; md_pb_deadline = now + 6000u; }
            else md_pb_fail("MODEM NON DISPONIBILE");
        }
    } else if (md_pb_state == 7) {
        if ((int)(now - md_pb_quiet) >= 0) md_pb_write_next();
    } else if ((int)(now - md_pb_deadline) >= 0) {
        md_pb_fail("LA SIM NON RISPONDE");
    }
    return 1;
}

static void md_process_line(const char *line) {
    if (!line[0]) return;
    if (md_init_wait && (md_starts(line, "OK") || md_starts(line, "ERROR") || md_starts(line, "+CME ERROR")))
        md_init_got = 1;
    if (md_at_log_until && (int)(now_ms() - md_at_log_until) < 0) md_at_log(line);
    if (md_sms_rx_expect == 2) {
        md_sms_rx_expect = 0;
        md_sms_decode_pdu(line);
        md_sms_rx_event = 1;
        return;
    }
    if (md_sms_rx_expect) {
        md_sms_rx_expect = 0;
        md_sms_store_text(line);
        md_sms_rx_event = 1;
        return;
    }
    if (md_starts(line, "+CMT:")) {
        /* PDU mode (+CMT: [alpha],<len>): the PDU is on the next line. It
         * happens when an SMS arrives while one is being sent (CMGF=0). */
        {
            const char *r = line + 5;
            while (*r == ' ') r++;
            if (*r != '"') { md_sms_rx_expect = 2; return; }
        }
        /* +CMT: "num","alpha","time",toa,fo,pid,dcs,"sca",tosca,len */
        const char *q = line + 5;
        while (*q && *q != '"') q++;
        int i = 0;
        if (*q == '"') {
            q++;
            while (q[i] && q[i] != '"' && i < (int)sizeof(md_sms_rx_num) - 1) { md_sms_rx_num[i] = q[i]; i++; }
        }
        md_sms_rx_num[i] = 0;
        /* dcs = 7th comma-separated field, quotes respected */
        int field = 0, inq = 0;
        md_sms_rx_dcs = 0;
        for (const char *r = line + 5; *r; r++) {
            if (*r == '"') inq = !inq;
            else if (*r == ',' && !inq) {
                field++;
                if (field == 6) {
                    int v = 0;
                    const char *d = r + 1;
                    while (*d >= '0' && *d <= '9') v = v * 10 + (*d++ - '0');
                    md_sms_rx_dcs = v;
                    break;
                }
            }
        }
        md_sms_rx_expect = 1;
        return;
    }
    if (md_starts(line, "+CUSD:") && (md_ussd_wait || md_contains(line, "\""))) { md_ussd_line(line); return; }
    if (md_ussd_wait && !md_clcc_pending && !md_sms_state && !md_data_wait &&
        (md_starts(line, "ERROR") || md_starts(line, "+CME ERROR"))) {
        write_file_str("/tmp/md-ussd-raw.txt", line);
        if (md_ussd_try_ecusd()) return;
        md_ussd_wait = 0;
        md_strcpy(md_ussd_text, "CODICE RIFIUTATO DAL MODEM", sizeof(md_ussd_text));
        md_ussd_event = 1;
        return;
    }
    if (md_pb_state >= 2 && md_pb_state <= 8 && md_pb_state != 6 && !md_clcc_pending && md_pb_line(line)) return;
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
    } else if (md_data_wait && !md_sms_state && !md_clcc_pending &&
               (md_starts(line, "OK") || md_starts(line, "ERROR") || md_starts(line, "+CME ERROR") ||
                md_starts(line, "NO CARRIER"))) {
        md_data_result(md_starts(line, "OK"));
        md_data_next_ms = 0;   /* next step right away */
    } else if (md_sms_state && md_sms_state != 9 && (md_starts(line, "ERROR") || md_starts(line, "+CMS ERROR:"))) {
        md_sms_finish("ERRORE SMS");
    } else if (md_sms_state == 10 && md_starts(line, "OK")) {
        /* MediaTek send: AT+EMGS=<tpdu octets>,"<pdu>" in one line (no '>' prompt),
         * answered by +CMGS: <mr> and OK, exactly as the stock mtk-ril.so does. */
        static char cmd[460];
        int i = 0;
        const char *p = "AT+EMGS=";
        while (*p) cmd[i++] = *p++;
        int v = md_sms_pdu_octets, d = 100;
        while (d > 1 && v < d) d /= 10;
        for (; d; d /= 10) cmd[i++] = (char)('0' + v / d % 10);
        cmd[i++] = ','; cmd[i++] = '"';
        for (p = md_sms_pdu; *p && i < (int)sizeof(cmd) - 3; p++) cmd[i++] = *p;
        cmd[i++] = '"';
        cmd[i] = 0;
        if (md_send_at(cmd)) { md_sms_state = 3; md_sms_deadline_ms = now_ms() + 40000u; }
        else md_sms_finish("ERRORE SMS");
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
    } else if (md_starts(line, "+CREG:")) {
        const char *p = line + 6;
        while (*p == ' ') ++p;
        if (*p < '0' || *p > '5') return;
        int stat = *p++ - '0';
        while (*p == ' ') ++p;
        /* Query: <mode>,<stat>. Unsolicited: <stat>[,"lac",...]. */
        if (*p == ',') {
            do { ++p; } while (*p == ' ');
            if (*p >= '0' && *p <= '5' && (p[1] == ',' || !p[1]))
                stat = *p - '0';
        }
        md_registration = stat;
        /* Stock replies include EDGE (AcT 3) in CREG even when COPS omits AcT. */
        if (stat == 1 || stat == 5) {
            const char *q = p;
            while (*q && *q != '"') ++q;
            for (int quotes = 0; *q && quotes < 4; ++q)
                if (*q == '"') ++quotes;
            while (*q == ' ') ++q;
            if (*q == ',') {
                do { ++q; } while (*q == ' ');
                md_actual_rat = md_rat_from_act(q);
            }
        }
        if (stat != 1 && stat != 5) { md_operator[0] = 0; md_actual_rat = -1; }
    } else if (md_starts(line, "+CSQ:") || md_starts(line, "+ECSQ:")) {
        const char *p = line + (line[1] == 'E' ? 6 : 5);
        while (*p == ' ') p++;
        if (*p < '0' || *p > '9') return;
        int v = 0;
        while (*p >= '0' && *p <= '9') {
            if (v > 99) return;
            v = v * 10 + (*p++ - '0');
        }
        if (*p != ',' || v > 31) v = 99;
        md_csq_rssi = v;
        if (v == 99 || v == 0) md_sig_bars = 0;
        else if (v < 6)  md_sig_bars = 1;
        else if (v < 12) md_sig_bars = 2;
        else if (v < 18) md_sig_bars = 3;
        else if (v < 24) md_sig_bars = 4;
        else             md_sig_bars = 5;
    } else if (md_starts(line, "+CRSM:")) {
        /* +CRSM: 144,0,"00686F2EFFFF..." = EF_SPN: display byte + GSM 7-bit name */
        int slot = md_expect_spn;
        md_expect_spn = -1;
        if (slot < 0 || slot > 1) return;
        const char *q = line + 6;
        while (*q == ' ') ++q;
        if (!md_starts(q, "144")) return;
        while (*q && *q != '"') ++q;
        if (!*q) return;
        q++;
        int n = 0, idx = 0;
        for (; q[0] && q[1] && q[0] != '"'; q += 2, idx++) {
            int hi = q[0] <= '9' ? q[0] - '0' : (q[0] | 32) - 'a' + 10;
            int lo = q[1] <= '9' ? q[1] - '0' : (q[1] | 32) - 'a' + 10;
            int c = hi * 16 + lo;
            if (idx == 0) continue;            /* display condition */
            if (c == 0xff || n >= (int)sizeof(md_spn[0]) - 1) break;
            if (c < 0x20 || c > 0x7e) c = c == 0 ? '@' : ' ';
            md_spn[slot][n++] = c >= 'a' && c <= 'z' ? c - 32 : c;
        }
        while (n > 0 && md_spn[slot][n - 1] == ' ') n--;
        md_spn[slot][n] = 0;
    } else if (md_starts(line, "+COPS:")) {
        const char *q = line + 6;
        while (*q == ' ') ++q;
        if (*q == '(') return;  /* COPS=? scan list, not the serving cell. */
        md_operator[0] = 0;
        while (*q && *q != '"') ++q;
        if (!*q) { md_actual_rat = -1; return; } /* mode only */
        int n = 0;
        for (++q; *q && *q != '"'; ++q) {
            if (n < (int)sizeof(md_operator) - 1)
                md_operator[n++] = *q >= 'a' && *q <= 'z' ? *q - 32 : *q;
        }
        md_operator[n] = 0;
        if (*q++ != '"') return;
        while (*q == ' ') ++q;
        if (*q++ != ',') return;
        while (*q == ' ') ++q;
        md_actual_rat = md_rat_from_act(q);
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
        }
    } else if (md_starts(line, "+CGPRCO:")) {
        /* +CGPRCO: <cid>,"dns1","dns2" */
        const char *q = line;
        for (int k = 0; k < 2; k++) {
            while (*q && *q != '"') q++;
            if (!*q) break;
            q++;
            int i = 0;
            while (q[i] && q[i] != '"' && i < (int)sizeof(md_data_dns[0]) - 1) { md_data_dns[k][i] = q[i]; i++; }
            md_data_dns[k][i] = 0;
            if (md_data_dns[k][0] == '0' && md_data_dns[k][1] == '.') md_data_dns[k][0] = 0;
            q += i;
            if (*q) q++;
        }
    } else if (md_starts(line, "+CGEV:")) {
        /* network or modem dropped the data context: bring it up again */
        if (md_contains(line, "DEACT") || md_contains(line, "DETACH")) md_data_down(0, 3000u);
    } else if (md_starts(line, "RING")) {
        /* A RING already queued when ATA was sent must not reopen the
         * incoming-call screen over the answered call. */
        if (!md_call_answered) {
            if (!md_ringing) { md_caller_id[0] = 0; md_ring_gone = 0; md_ring_clcc_seen = 0; }
            md_ringing = 1;
            md_last_ring_ms = now_ms();
        }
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
    } else if (md_starts(line, "+CLCC:")) {
        /* +CLCC: id,dir,stat,mode,mpty,"number",type  (mode 0 = voice) */
        const char *q = line + 6;
        int f[4] = { 0, 0, 0, 0 };
        for (int k = 0; k < 4; k++) {
            while (*q == ' ') q++;
            while (*q >= '0' && *q <= '9') f[k] = f[k] * 10 + (*q++ - '0');
            if (*q == ',') q++;
        }
        if (f[1] == 1 && (f[2] == 4 || f[2] == 5)) {
            md_clcc_incoming = 1;                     /* MT call still ringing */
            if (md_ringing) { md_last_ring_ms = now_ms(); md_ring_clcc_seen = 1; }
        }
        if (f[3] == 0 && f[2] != 4 && f[2] != 5) {  /* voice, not incoming/waiting */
            md_clcc_found = 1;
            if (md_in_call && md_call_stat != 0 && f[2] == 0) md_call_start_ms = now_ms();
            md_call_stat = f[2];
            if (!md_in_call && !md_ringing) {
                const char *n = line;
                while (*n && *n != '"') n++;
                if (*n == '"') {
                    n++;
                    int i = 0;
                    while (n[i] && n[i] != '"' && i < (int)sizeof(md_call_number) - 1) {
                        md_call_number[i] = n[i]; i++;
                    }
                    md_call_number[i] = 0;
                }
                md_in_call = 1;
                md_call_answered = 1;
                md_call_end_msg[0] = 0;
                if (f[2] == 0) md_call_start_ms = now_ms();
                md_external_call_event = 1;
                md_call_audio(1);
            }
        }
    } else if (md_clcc_pending && md_starts(line, "OK")) {
        md_clcc_pending = 0;
        md_clcc_found = 0;
        /* Two listings in a row without the incoming call: the caller hung up */
        if (md_ringing && !md_call_answered) {
            if (md_clcc_incoming) md_ring_gone = 0;
            else if (md_ring_clcc_seen && ++md_ring_gone >= 2) md_ring_stopped();
        }
        md_clcc_incoming = 0;
    } else if (md_starts(line, "+CEER:")) {
        if (md_ceer_pending) {
            const char *q = line + 6;
            int c = 0;
            while (*q == ' ') q++;
            while (*q >= '0' && *q <= '9') c = c * 10 + (*q++ - '0');
            if (c != 16 || !md_call_end_msg[0]) md_set_end_msg(md_cause_text(c));
            md_ceer_pending = 0;
        }
    } else if (md_starts(line, "NO CARRIER") || md_starts(line, "BUSY") || md_starts(line, "NO ANSWER")) {
        if (md_in_call) {
            if (md_starts(line, "BUSY")) md_set_end_msg("NUMERO OCCUPATO");
            else if (md_starts(line, "NO ANSWER")) md_set_end_msg("NESSUNA RISPOSTA");
            else if (md_call_stat == 0) md_set_end_msg("CHIAMATA TERMINATA");
            else {
                md_set_end_msg("CHIAMATA NON RIUSCITA");
                md_ceer_pending = 1;
                md_send_at("AT+CEER");
            }
        }
        md_call_stat = -1;
        md_ring_stopped();
        md_in_call = 0;
        md_call_answered = 0;
        md_call_audio(0);
    } else if (line[0] >= '0' && line[0] <= '9') {
        int d = 0;
        while (line[d] >= '0' && line[d] <= '9') d++;
        if (d >= 14 && d <= 16) {
            if (md_expect_cimi >= 0 && md_expect_cimi <= 1) {
                int slot = md_expect_cimi;
                if (md_imsi[slot][0] && !md_starts(md_imsi[slot], line)) {
                    md_imsi_changed_event = slot;
                    md_spn[slot][0] = 0;
                    md_spn_tried[slot] = 0;
                }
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

/* Network name for a numeric PLMN (+COPS format 2), else the string as is. */
static const char *md_plmn_name(const char *plmn) {
    if (!plmn[0] || plmn[0] < '0' || plmn[0] > '9') return plmn;
    if (md_starts(plmn, "22201")) return "TIM";
    if (md_starts(plmn, "22210")) return "VODAFONE";
    if (md_starts(plmn, "22288") || md_starts(plmn, "22299")) return "WINDTRE";
    if (md_starts(plmn, "22250")) return "ILIAD";
    return plmn;
}

static const char *md_sim_operator_label(int sim) {
    int s = sim ? 1 : 0;
    if (md_sim_state[s] == SIM_ST_READY) {
        if (md_operator[0] && (s == md_active_sim || md_sim_state[1 - s] != SIM_ST_READY)) {
            /* Home network: show the SIM's own brand (e.g. ho. on Vodafone). */
            if (md_spn[s][0] && md_imsi[s][0] && md_starts(md_imsi[s], md_operator))
                return md_spn[s];
            return md_plmn_name(md_operator);
        }
        if (md_spn[s][0]) return md_spn[s];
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
        md_next_poll_ms = now + 500u;
        return;
    }

    if (md_tty_fd < 0) {
        md_tty_fd = (int)sc3(5, (long)"/dev/ttyC0", 2 | 04000 /* O_RDWR|O_NONBLOCK */, 0);
        if (md_tty_fd < 0) { md_next_poll_ms = now + 500u; return; }
        md_init_step = 0; md_init_wait = 0;
        md_sms_cfg_step = 0;
    }

    /* Drain any incoming bytes from /dev/ttyC0 */
    char rbuf[256];
    long n = sc3(3, md_tty_fd, (long)rbuf, sizeof(rbuf));
    if (n > 0) {
        for (long i = 0; i < n; i++) {
            char c = rbuf[i];
            if (md_sms_state == 2 && c == '>') {
                char msg[404];
                int k = 0;
                while (md_sms_pdu[k] && k < 400) { msg[k] = md_sms_pdu[k]; ++k; }
                msg[k++] = 26; /* Ctrl-Z submits the SMS body. */
                if (md_at_log_until && (int)(now_ms() - md_at_log_until) < 0) md_at_log("PROMPT > : TESTO INVIATO");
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
    if (md_ussd_wait && (int)(now - md_ussd_deadline) >= 0) {
        md_ussd_wait = 0;
        md_strcpy(md_ussd_text, "NESSUNA RISPOSTA DALLA RETE", sizeof(md_ussd_text));
        md_ussd_event = 1;
    }

    /* Exact stock Android RIL init sequence captured from live 78P01 on vodafone IT EDGE */
    if (md_init_wait) {
        if (!md_init_got && (int)(now - md_init_sent) < 800) { md_next_poll_ms = now + 60u; return; }
        md_init_wait = 0;
    }
    unsigned quick = now + 60u;
    md_next_poll_ms = md_init_step < 23 ? quick : now + 800u;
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
        md_active_sim = md_sim_state[0] == SIM_ST_ABSENT &&
                        md_sim_state[1] != SIM_ST_ABSENT;
        md_send_at(md_active_sim ? "AT+ESUO=5" : "AT+ESUO=4");
        md_next_poll_ms = now + 1000u;
        break;
    case 16:
        /* Stock RIL sends ESIMREC on the SIM channel before enabling RF. */
        md_send_at("AT+ESIMREC=1");
        break;
    case 17:
        md_speech_params();
        md_radio_apply();
        md_next_poll_ms = now + 4500u;
        break;
    case 18: md_send_at("AT+CLIP=1"); break;
    case 19: md_expect_cimi = -1; md_send_at("AT+CGSN"); break;
    case 20:
        if (md_sim_state[md_active_sim] == SIM_ST_READY) {
            md_expect_cimi = md_active_sim;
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
            /* Drain RING/+CLIP/NO CARRIER every 150ms; call state once a second */
            static unsigned next_clcc_ms;
            if (md_pb_state >= 1 && md_pb_state <= 8) { md_pb_deadline = now + 6000u; md_pb_quiet = now + 1500u; }
            int ringing = md_ringing && !md_call_answered;
            if (ringing && (int)(now - md_last_ring_ms) >= 12000) {
                md_ring_stopped();              /* no RING for 12 s: caller gone */
                md_next_poll_ms = now + 150u;
                return;
            }
            if ((md_in_call || ringing) && !md_ceer_pending && !md_sms_state &&
                (!next_clcc_ms || (int)(now - next_clcc_ms) >= 0)) {
                md_clcc_pending = 1;
                md_clcc_incoming = 0;
                md_send_at("AT+CLCC");
                next_clcc_ms = now + (ringing ? 1500u : 1000u);
            }
            md_next_poll_ms = now + 150u;
            return;
        }
        if (md_sms_state == 9 && (int)(now - md_sms_quiet_ms) >= 0) {
            /* This modem answers text-mode AT+CMGS="num" with ERROR (also with
             * CSMP 17,167,0,0): send in PDU mode as the stock RIL does. */
            if (md_send_at("AT+CMGF=0")) { md_sms_state = 10; md_sms_deadline_ms = now + 8000u; }
            else md_sms_finish("ERRORE SMS");
        }
        if (md_sms_state || md_cnum_query == 1 || md_ussd_wait) {
            md_next_poll_ms = now + 250u;
            return;
        }
        if (md_pb_poll(now)) {
            md_next_poll_ms = now + 100u;
            return;
        }
        if (md_data_wait) {
            if (md_data_next_ms && (int)(now - md_data_next_ms) >= 0) md_data_result(0); /* timeout */
            md_next_poll_ms = now + 100u;
            return;
        }
        if (next_at_ms && (int)(now - next_at_ms) < 0) {
            md_next_poll_ms = now + 250u;
            return;
        }
        if (md_sms_cfg_step < 4) {
            /* SMS delivery to the UI: text mode, full header (dcs), and
             * +CMT straight to the terminal (not stored on the SIM). */
            static const char *const cfg[4] = { "AT+CMGF=1", "AT+CSDH=1", "AT+CNMI=2,2,0,0,0",
                                                "AT+CGEREP=1" /* +CGEV: data context dropped */ };
            md_send_at(cfg[md_sms_cfg_step++]);
            next_at_ms = now + 500u;
            md_next_poll_ms = now + 250u;
            return;
        }
        md_cpin_sim = -1;
        md_expect_cimi = -1;
        md_expect_spn = -1;
        unsigned phase = poll_phase++ % 7;
        if (md_data_poll(now)) {
            /* CGACT can take seconds; the OK/ERROR clears md_data_next_ms */
            md_data_next_ms = now + (md_data_step == 3 ? 40000u : 10000u);
            next_at_ms = 0;
            md_next_poll_ms = now + 100u;
            return;
        } else if (phase == 0 || phase == 2) md_send_at(phase == 0 ? "AT+CSQ" : "AT+ECSQ");
        else if (phase == 1) md_send_at("AT+COPS?");
        else if (phase == 5) md_send_at("AT+CREG?");
        else if (phase == 6) { md_clcc_pending = 1; md_send_at("AT+CLCC"); }
        else if (phase == 3 && md_sim_state[md_active_sim] == SIM_ST_READY &&
                 md_spn_tried[md_active_sim] < 3 && !md_spn[md_active_sim][0]) {
            md_spn_tried[md_active_sim]++;
            md_expect_spn = md_active_sim;
            md_send_at("AT+CRSM=176,28486,0,0,17"); /* READ BINARY EF_SPN (read only) */
        } else if (phase == 3 && md_sim_state[md_active_sim] == SIM_ST_READY) {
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
    if (md_init_step < 23 && md_next_poll_ms == quick) { md_init_wait = 1; md_init_got = 0; md_init_sent = now; }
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
