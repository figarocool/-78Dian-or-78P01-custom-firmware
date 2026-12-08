/* Persistent device PIN and SIM-change SMS alert. */
#ifndef PSP_DEVICE_SECURITY_H
#define PSP_DEVICE_SECURITY_H

#define SEC_FILE "/persist/device_security.bin"
#define SEC_MAGIC 0x53454331u
typedef struct {
    uint32_t magic;
    uint32_t pin_hash;
    uint8_t pin_enabled, lock_enabled, theft_enabled, reserved;
    char trusted_number[32];
    char known_imsi[2][20];
} device_security_store_t;

static device_security_store_t sec_store;
static int sec_locked;
static int sec_sel, sec_pad_sel = 10;
static int sec_return_portrait, sec_return_screen = PS_SETTINGS;
static int sec_input_kind; /* 1=PIN, 2=trusted phone, 3=lock-screen PIN */
static int sec_pin_stage;  /* 1=verify old, 2=first new PIN, 3=confirm, 4=unlock */
static int sec_pin_digits;
static char sec_entry[32];
static char sec_first_pin[9];
static char sec_error[48];
static char sec_status[48] = "PROTEZIONE DISATTIVATA";
static int sec_pending_alert, sec_alert_slot, sec_cnum_started;
/* A SIM may itself be PIN-locked after replacement. Permit its PIN keypad
 * while the device lock remains active so the modem can register and send
 * the theft alert; all other firmware screens remain inaccessible. */
static int sec_sim_unlock_active, sec_sim_unlock_slot;
static int sec_alert_phase; /* 0=send SIM alert, 1=await GPS fix, 2=send location */
static int sec_gps_started_for_alert;
static unsigned sec_alert_start_ms;
static unsigned sec_retry_after_ms;
static unsigned sec_sms_retry_at;
static int sec_pin_failures, sec_sms_tries;

static uint32_t sec_hash(const char *pin) {
    /* Stable salt: this must not depend on modem boot timing/IMEI availability. */
    uint32_t h = 2166136261u ^ 0x78a101f3u;
    for (const char *p = pin; *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
    for (unsigned i = 0; i < 2048; ++i) h = (h ^ (uint8_t)(i + (h >> 24))) * 16777619u;
    return h;
}

static void sec_save(void) {
    sec_store.magic = SEC_MAGIC;
    const char *path = persist_mounted ? SEC_FILE : "/mnt/internal/device_security.bin";
    const char *tmp = persist_mounted ? "/persist/device_security.tmp" : "/mnt/internal/device_security.tmp";
    int fd = (int)sc3(5, (long)tmp, 1 | 64 | 512, 0600);
    if (fd < 0) return;
    long n = sc3(4, fd, (long)&sec_store, sizeof(sec_store));
    if (n == sizeof(sec_store)) sc1(118, fd); /* fsync before atomic rename */
    sc1(6, fd);
    if (n == sizeof(sec_store)) sc3(38, (long)tmp, (long)path, 0);
}

static void sec_load(void) {
    int fd = (int)sc3(5, (long)SEC_FILE, 0, 0);
    if (fd < 0) fd = (int)sc3(5, (long)"/mnt/internal/device_security.bin", 0, 0);
    if (fd >= 0) {
        device_security_store_t in;
        long n = sc3(3, fd, (long)&in, sizeof(in));
        sc1(6, fd);
        if (n == sizeof(in) && in.magic == SEC_MAGIC) {
            sec_store = in;
            sec_store.trusted_number[sizeof(sec_store.trusted_number) - 1] = 0;
            for (int i = 0; i < 2; ++i) sec_store.known_imsi[i][sizeof(sec_store.known_imsi[i]) - 1] = 0;
            sec_store.pin_enabled = !!sec_store.pin_enabled;
            if (sec_store.lock_enabled > 2) sec_store.lock_enabled = 1;  /* 1 boot, 2 boot + screen off */
            sec_store.theft_enabled = !!sec_store.theft_enabled;
        }
    }
    sec_locked = sec_store.pin_enabled && sec_store.lock_enabled;
}

static void sec_input_open(int kind, int stage) {
    sec_input_kind = kind;
    sec_pin_stage = stage;
    sec_entry[0] = 0;
    sec_pin_digits = 0;
    sec_pad_sel = 10;
    sec_error[0] = 0;
    p_screen = PS_SECURITY_INPUT;
}

static void sec_back_to_menu(void) {
    sec_input_kind = sec_pin_stage = 0;
    sec_entry[0] = 0;
    p_screen = sec_return_screen;
    is_portrait = sec_return_portrait;
}

static void sec_lock_entry(void) {
    sec_sim_unlock_active = 0;
    sec_sim_unlock_slot = -1;
    sec_input_open(3, 4);
}

/* Lock again (screen switched off with "PIN anche a schermo spento"). */
static void sec_lock_now(void) {
    if (sec_locked || !sec_store.pin_enabled || sec_store.lock_enabled != 2) return;
    sec_locked = 1;
    sec_return_screen = (p_screen == PS_INCOMING || p_screen == PS_CALLING) ? PS_HOME : p_screen;
    sec_return_portrait = is_portrait;
    sec_lock_entry();
    is_portrait = 1;
}

/* While locked only the PIN pad and the call screens may be shown: a call
 * can be answered and talked, but nothing else of the phone opens. */
static int sec_call_screen(void) {
    return p_screen == PS_INCOMING || p_screen == PS_CALLING;
}

static void sec_enforce(void) {
    if (!sec_locked || sec_call_screen()) return;
    if (sec_sim_unlock_active && p_screen == PS_SIM_PIN) return;
    if (p_screen != PS_SECURITY_INPUT || sec_input_kind != 3) { sec_lock_entry(); is_portrait = 1; }
}

static void sec_pin_ok(void) {
    if (sec_input_kind == 2) {
        int n = p_strlen(sec_entry);
        if (n < 5 || n >= (int)sizeof(sec_store.trusted_number)) {
            p_strcpy(sec_error, "INSERISCI UN NUMERO VALIDO", sizeof(sec_error)); return;
        }
        p_strcpy(sec_store.trusted_number, sec_entry, sizeof(sec_store.trusted_number));
        sec_save();
        p_strcpy(sec_status, "NUMERO FIDATO SALVATO", sizeof(sec_status));
        sec_back_to_menu();
        return;
    }
    if (sec_input_kind == 3) {
        if (sec_retry_after_ms && (int)(now_ms() - sec_retry_after_ms) < 0) {
            p_strcpy(sec_error, "ATTENDI PRIMA DI RIPROVARE", sizeof(sec_error)); return;
        }
        if (sec_hash(sec_entry) == sec_store.pin_hash) {
            sec_locked = 0;
            p_screen = sec_return_screen;
            is_portrait = sec_return_portrait;
            sec_input_kind = sec_pin_stage = 0;
            sec_entry[0] = 0;
            p_strcpy(sec_status, "DISPOSITIVO SBLOCCATO", sizeof(sec_status));
            sec_pin_failures = 0;
        } else {
            sec_entry[0] = 0; sec_pin_digits = 0;
            if (++sec_pin_failures >= 5) { sec_pin_failures = 0; sec_retry_after_ms = now_ms() + 60000u; }
            p_strcpy(sec_error, "PIN ERRATO", sizeof(sec_error));
        }
        return;
    }
    if (sec_pin_stage == 1) {
        if (sec_hash(sec_entry) != sec_store.pin_hash) {
            sec_entry[0] = 0; sec_pin_digits = 0;
            p_strcpy(sec_error, "PIN ATTUALE ERRATO", sizeof(sec_error)); return;
        }
        sec_input_open(1, 2); return;
    }
    if (sec_pin_stage == 5) {
        if (sec_hash(sec_entry) != sec_store.pin_hash) {
            sec_entry[0] = 0; sec_pin_digits = 0;
            p_strcpy(sec_error, "PIN ATTUALE ERRATO", sizeof(sec_error)); return;
        }
        sec_store.pin_hash = 0;
        sec_store.pin_enabled = sec_store.lock_enabled = sec_store.theft_enabled = 0;
        sec_save();
        p_strcpy(sec_status, "PIN RIMOSSO", sizeof(sec_status));
        sec_back_to_menu();
        return;
    }
    if (sec_pin_stage == 2) {
        if (sec_pin_digits < 4 || sec_pin_digits > 8) {
            p_strcpy(sec_error, "IL PIN DEVE AVERE 4-8 CIFRE", sizeof(sec_error)); return;
        }
        p_strcpy(sec_first_pin, sec_entry, sizeof(sec_first_pin));
        sec_input_open(1, 3); return;
    }
    if (sec_pin_stage == 3) {
        int same = 1;
        for (int i = 0; i < 9; ++i) if (sec_first_pin[i] != sec_entry[i]) same = 0;
        if (!same) {
            sec_input_open(1, 2);
            p_strcpy(sec_error, "I PIN NON COINCIDONO", sizeof(sec_error)); return;
        }
        sec_store.pin_hash = sec_hash(sec_entry);
        sec_store.pin_enabled = 1;
        sec_save();
        p_strcpy(sec_status, "PIN DISPOSITIVO SALVATO", sizeof(sec_status));
        sec_back_to_menu();
    }
}

static void sec_pad_activate(int index) {
    if (index >= 0 && index <= 8) {
        char d = (char)('1' + index);
        audio_play_dtmf(d);
        if (sec_input_kind == 2) {
            if (sec_pin_digits < 30) { sec_entry[sec_pin_digits++] = d; sec_entry[sec_pin_digits] = 0; }
        } else if (sec_pin_digits < 8) {
            sec_entry[sec_pin_digits++] = d; sec_entry[sec_pin_digits] = 0;
        }
    } else if (index == 9) {
        if (sec_input_kind == 2 && sec_pin_digits == 0) {
            sec_entry[0] = '+'; sec_entry[1] = 0; sec_pin_digits = 1;
            audio_play_xmb_click();
        } else {
            if (sec_pin_digits > 0) sec_entry[--sec_pin_digits] = 0;
            audio_play_xmb_back();
        }
    } else if (index == 10) {
        audio_play_dtmf('0');
        if (sec_input_kind == 2) {
            if (sec_pin_digits < 30) { sec_entry[sec_pin_digits++] = '0'; sec_entry[sec_pin_digits] = 0; }
        } else if (sec_pin_digits < 8) {
            sec_entry[sec_pin_digits++] = '0'; sec_entry[sec_pin_digits] = 0;
        }
    } else if (index == 11) {
        audio_play_xmb_confirm();
        sec_pin_ok();
    }
}

static void sec_enter_setup(void) {
    if (sec_store.pin_enabled) sec_input_open(1, 1);
    else sec_input_open(1, 2);
}

static void sec_activate(int row) {
    if (row == 0) { sec_enter_setup(); return; }
    if (row == 1) {
        if (!sec_store.pin_enabled) {
            p_strcpy(sec_error, "IMPOSTA PRIMA UN PIN", sizeof(sec_error));
            p_strcpy(sec_status, sec_error, sizeof(sec_status)); return;
        }
        sec_store.lock_enabled = (uint8_t)((sec_store.lock_enabled + 1) % 3);
        sec_save();
        p_strcpy(sec_status, sec_store.lock_enabled == 2 ? "PIN ANCHE A SCHERMO SPENTO" :
                 sec_store.lock_enabled ? "BLOCCO ALL'AVVIO ATTIVO" : "BLOCCO DISATTIVATO", sizeof(sec_status));
        return;
    }
    if (row == 2) { sec_input_open(2, 0); return; }
    if (row == 3) {
        if (!sec_store.pin_enabled || !sec_store.lock_enabled || !sec_store.trusted_number[0]) {
            p_strcpy(sec_status, "SERVONO PIN, BLOCCO E NUMERO", sizeof(sec_status)); return;
        }
        sec_store.theft_enabled = !sec_store.theft_enabled;
        if (sec_store.theft_enabled) {
            for (int i = 0; i < 2; ++i) p_strcpy(sec_store.known_imsi[i], md_imsi[i], sizeof(sec_store.known_imsi[i]));
        }
        sec_save();
        p_strcpy(sec_status, sec_store.theft_enabled ? "ANTIFURTO SIM ATTIVO" : "ANTIFURTO SIM DISATTIVO", sizeof(sec_status));
        return;
    }
    if (row == 4) {
        if (!sec_store.pin_enabled) { p_strcpy(sec_status, "NESSUN PIN DA RIMUOVERE", sizeof(sec_status)); return; }
        sec_input_open(1, 5); return;
    }
    sec_back_to_menu();
}

static void sec_input_key(int pin) {
    if (pin == 83 || pin == 117) { sec_pad_sel = (sec_pad_sel + 11) % 12; audio_play_xmb_click(); }
    else if (pin == 81 || pin == 118) { sec_pad_sel = (sec_pad_sel + 1) % 12; audio_play_xmb_click(); }
    else if (pin == 82) { sec_pad_sel = (sec_pad_sel + 3) % 12; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { sec_pad_sel = (sec_pad_sel + 9) % 12; audio_play_xmb_click(); }
    else if (pin == 167 || pin == 11) sec_pad_activate(sec_pad_sel);
    else if (pin == 92 || pin == 6) {
        audio_play_xmb_back();
        if (sec_input_kind == 3) { sec_entry[0] = 0; sec_pin_digits = 0; }
        else sec_back_to_menu();
    }
}

static void sec_render(int tick) {
    static const char *labels[6] = {"IMPOSTA / CAMBIA PIN", "BLOCCO CON PIN", "NUMERO FIDATO", "ANTIFURTO CAMBIO SIM", "RIMUOVI PIN", "INDIETRO"};
    const char *vals[6] = {
        sec_store.pin_enabled ? "PIN CONFIGURATO" : "NESSUN PIN",
        sec_store.lock_enabled == 2 ? "ALL'AVVIO E A SCHERMO SPENTO" :
            (sec_store.lock_enabled ? "SOLO ALL'AVVIO" : "DISATTIVATO"),
        sec_store.trusted_number[0] ? sec_store.trusted_number : "NON CONFIGURATO",
        sec_store.theft_enabled ? md_sms_status : "DISATTIVATO",
        "RICHIEDE IL PIN ATTUALE",
        sec_status
    };
    const phone_theme_t *th = &p_themes[p_theme_idx];
    p_draw_chrome("SICUREZZA E ANTIFURTO", "SELEZIONA", "INDIETRO", tick);
    for (int i = 0; i < 6; ++i) {
        int y = 145 + i * 162;
        fill_rect(frame_buf, 24, y, PW - 48, 142, i == sec_sel ? th->hi_r : th->title_r,
                  i == sec_sel ? th->hi_g : th->title_g, i == sec_sel ? th->hi_b : th->title_b, i == sec_sel ? 235 : 165);
        draw_border(frame_buf, 24, y, PW - 48, 142, i == sec_sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 210);
        draw_text(frame_buf, 44, y + 20, labels[i], 3, th->txt_r, th->txt_g, th->txt_b, 255);
        draw_text(frame_buf, 44, y + 78, vals[i], 2, th->acc_r, th->acc_g, th->acc_b, 250);
    }
}

static void sec_render_input(int tick) {
    static const char *const keys[12] = {"1","2","3","4","5","6","7","8","9","+ / DEL","0","OK"};
    const phone_theme_t *th = &p_themes[p_theme_idx];
    const char *title = sec_input_kind == 2 ? "NUMERO FIDATO" :
        sec_input_kind == 3 ? "SBLOCCO PSP PHONE" :
        sec_pin_stage == 1 ? "VERIFICA PIN ATTUALE" :
        sec_pin_stage == 5 ? "RIMUOVI PIN: CONFERMA" :
        sec_pin_stage == 3 ? "CONFERMA NUOVO PIN" : "INSERISCI NUOVO PIN";
    p_draw_chrome(title, "INSERISCI", sec_input_kind == 3 ? "CANCELLA" : "ANNULLA", tick);
    for (int i = 0; i < 8; ++i) draw_text(frame_buf, 110 + i * 64, 190, "*", 4,
        i < sec_pin_digits ? th->acc_r : th->txt_r, i < sec_pin_digits ? th->acc_g : th->txt_g, i < sec_pin_digits ? th->acc_b : th->txt_b, 255);
    draw_text(frame_buf, 62, 260, sec_input_kind == 2 ? sec_entry : sec_error, 2, th->txt_r, th->txt_g, th->txt_b, 255);
    for (int i = 0; i < 12; ++i) {
        int col = i % 3, row = i / 3, x = 70 + col * 196, y = 340 + row * 170;
        fill_rect(frame_buf, x, y, 170, 140, i == sec_pad_sel ? th->hi_r : th->title_r,
                  i == sec_pad_sel ? th->hi_g : th->title_g, i == sec_pad_sel ? th->hi_b : th->title_b, 230);
        draw_border(frame_buf, x, y, 170, 140, i == sec_pad_sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 240);
        draw_text(frame_buf, x + 24, y + 38, keys[i], 4, th->txt_r, th->txt_g, th->txt_b, 255);
    }
}

static void sec_input_touch(int tx, int ty) {
    if (tx >= 70 && tx < 658 && ty >= 340 && ty < 1020) {
        int col = (tx - 70) / 196, row = (ty - 340) / 170;
        if (col >= 0 && col < 3 && row >= 0 && row < 4) {
            sec_pad_sel = row * 3 + col;
            sec_pad_activate(sec_pad_sel);
        }
    } else if (ty >= PH - 96) {
        if (tx < 240) sec_pad_activate(11);
        else if (tx > 480) {
            if (sec_input_kind == 3) { sec_entry[0] = 0; sec_pin_digits = 0; }
            else sec_back_to_menu();
        }
    }
}

static void sec_security_touch(int tx, int ty) {
    if (ty >= 145 && ty < 145 + 6 * 162) {
        sec_sel = (ty - 145) / 162;
        audio_play_xmb_click();
        sec_activate(sec_sel);
    } else if (ty >= PH - 96 && tx > 480) {
        audio_play_xmb_back();
        sec_back_to_menu();
    }
}

static void sec_security_key(int pin) {
    if (pin == 92 || pin == 6) { audio_play_xmb_back(); sec_back_to_menu(); }
    else if (pin == 82) { sec_sel = (sec_sel + 1) % 6; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { sec_sel = (sec_sel + 5) % 6; audio_play_xmb_click(); }
    else if (pin == 167 || pin == 11) { audio_play_xmb_confirm(); sec_activate(sec_sel); }
}

static void sec_lock_touch(int tx, int ty) {
    if (tx >= 70 && tx < 658 && ty >= 340 && ty < 1030) {
        int col = (tx - 70) / 196, row = (ty - 340) / 170;
        if (col >= 0 && col < 3 && row >= 0 && row < 4) {
            sec_pad_sel = row * 3 + col;
            sec_pad_activate(sec_pad_sel);
        }
    }
}

static void sec_lock_key(int pin) {
    if (pin == 83 || pin == 117) { sec_pad_sel = (sec_pad_sel + 11) % 12; audio_play_xmb_click(); }
    else if (pin == 81 || pin == 118) { sec_pad_sel = (sec_pad_sel + 1) % 12; audio_play_xmb_click(); }
    else if (pin == 82) { sec_pad_sel = (sec_pad_sel + 3) % 12; audio_play_xmb_click(); }
    else if (pin == 114 || pin == 168) { sec_pad_sel = (sec_pad_sel + 9) % 12; audio_play_xmb_click(); }
    else if (pin == 167 || pin == 11) sec_pad_activate(sec_pad_sel);
}

static void sec_draw_lockscreen(unsigned tick) {
    (void)tick;
    for (int i = 0; i < PW * PH; ++i) frame_buf[i] = 0;
    const phone_theme_t *th = &p_themes[p_theme_idx];
    draw_text(frame_buf, 120, 110, "PSP PHONE BLOCCATO", 4, th->acc_r, th->acc_g, th->acc_b, 255);
    for (int i = 0; i < 8; ++i) draw_text(frame_buf, 130 + i * 58, 220, "*", 4,
        i < sec_pin_digits ? th->acc_r : th->txt_r, i < sec_pin_digits ? th->acc_g : th->txt_g, i < sec_pin_digits ? th->acc_b : th->txt_b, 255);
    draw_text(frame_buf, 50, 280, sec_error, 2, 255, 110, 110, 255);
    static const char *const keys[12] = {"1","2","3","4","5","6","7","8","9","DEL","0","OK"};
    for (int i = 0; i < 12; ++i) {
        int col = i % 3, row = i / 3, x = 70 + col * 196, y = 350 + row * 170;
        fill_rect(frame_buf, x, y, 170, 140, i == sec_pad_sel ? th->hi_r : th->title_r,
                  i == sec_pad_sel ? th->hi_g : th->title_g, i == sec_pad_sel ? th->hi_b : th->title_b, 230);
        draw_border(frame_buf, x, y, 170, 140, i == sec_pad_sel ? 3 : 1, th->acc_r, th->acc_g, th->acc_b, 240);
        draw_text(frame_buf, x + 24, y + 38, keys[i], 4, th->txt_r, th->txt_g, th->txt_b, 255);
    }
    blit_fb(g_fbfd, g_fb);
}

static void sec_format_number(char *out, int cap, int value) {
    char tmp[16]; int digits = 0, neg = value < 0;
    if (neg) value = -value;
    do { tmp[digits++] = (char)('0' + value % 10); value /= 10; } while (value && digits < 15);
    int i = 0;
    if (neg && i < cap - 1) out[i++] = '-';
    while (digits && i < cap - 1) out[i++] = tmp[--digits];
    out[i] = 0;
}

static void sec_coord_text(double coord, char *out, int cap) {
    int neg = coord < 0.0;
    int scaled = (int)((neg ? -coord : coord) * 100000.0 + 0.5);
    int whole = scaled / 100000, frac = scaled % 100000;
    char a[16], b[8]; sec_format_number(a, sizeof(a), whole); sec_format_number(b, sizeof(b), frac);
    int i = 0; if (neg && i < cap - 1) out[i++] = '-';
    for (int j = 0; a[j] && i < cap - 1; ++j) out[i++] = a[j];
    if (i < cap - 1) out[i++] = '.';
    int bl = p_strlen(b); for (int j = bl; j < 5 && i < cap - 1; ++j) out[i++] = '0';
    for (int j = 0; b[j] && i < cap - 1; ++j) out[i++] = b[j];
    out[i] = 0;
}

static void sec_append(char *dst, int cap, const char *s) {
    int n = p_strlen(dst), i = 0;
    while (s && s[i] && n < cap - 1) dst[n++] = s[i++];
    dst[n] = 0;
}

static void sec_poll(unsigned now) {
    if (sec_locked && sec_sim_unlock_active && sec_sim_unlock_slot >= 0 &&
        sec_sim_unlock_slot < 2 && md_sim_state[sec_sim_unlock_slot] == SIM_ST_READY) {
        sec_sim_unlock_active = 0;
        p_screen = PS_SECURITY_INPUT;
        is_portrait = 1;
    }
    for (int i = 0; i < 2; ++i) {
        if (!md_imsi[i][0]) continue;
        if (!sec_store.known_imsi[i][0]) {
            p_strcpy(sec_store.known_imsi[i], md_imsi[i], sizeof(sec_store.known_imsi[i]));
            sec_save();
        } else if (!md_starts(sec_store.known_imsi[i], md_imsi[i]) ||
                   !md_starts(md_imsi[i], sec_store.known_imsi[i])) {
            if (sec_store.theft_enabled && !sec_pending_alert) {
                sec_pending_alert = 1;
                sec_alert_slot = i;
                sec_alert_start_ms = now;
                sec_cnum_started = 0;
                sec_sms_tries = 0;
                sec_sms_retry_at = 0;
                sec_alert_phase = 0;
                md_sms_status[0] = 0;
                p_strcpy(sec_status, "CAMBIO SIM RILEVATO", sizeof(sec_status));
            } else if (!sec_store.theft_enabled) {
                p_strcpy(sec_store.known_imsi[i], md_imsi[i], sizeof(sec_store.known_imsi[i]));
                sec_save();
            }
        }
    }
    md_imsi_changed_event = -1;
    if (!sec_pending_alert) return;
    int fresh_fix = hw_gps_nmea.has_fix && now - hw_gps_nmea.last_fix_ms < 15000u;
    if (!md_sms_state && sec_sms_tries > 0 && md_starts(md_sms_status, "SMS INVIATO")) {
        if (sec_alert_phase == 0 && !fresh_fix) {
            sec_alert_phase = 1;
            sec_sms_tries = 0;
            sec_sms_retry_at = now + 120000u;
            p_strcpy(md_sms_status, "GPS IN ATTESA", sizeof(md_sms_status));
            p_strcpy(sec_status, "SMS INVIATO, GPS IN ATTESA", sizeof(sec_status));
            return;
        }
        p_strcpy(sec_store.known_imsi[sec_alert_slot], md_imsi[sec_alert_slot], sizeof(sec_store.known_imsi[sec_alert_slot]));
        sec_save();
        sec_pending_alert = 0;
        sec_sms_retry_at = 0;
        p_strcpy(sec_status, fresh_fix ? "AVVISO E POSIZIONE INVIATI" : "SMS INVIATO, GPS SENZA FIX", sizeof(sec_status));
        if (sec_gps_started_for_alert) hw_gps_use(GPS_USER_SECURITY, 0);
        sec_gps_started_for_alert = 0;
        return;
    }
    if (!sec_gps_started_for_alert) {
        /* the receiver opens its data a few frames later: claim it once */
        hw_gps_use(GPS_USER_SECURITY, 1);
        sec_gps_started_for_alert = 1;
    }
    if (!sec_cnum_started && md_active_sim == sec_alert_slot && !md_sms_state && md_cnum_query == 0)
        sec_cnum_started = md_cnum_request(now) ? 1 : 0;
    int cnum_ready = !sec_cnum_started || md_cnum_query == 2 || !md_cnum_query;
    if (sec_alert_phase == 1) {
        if (!fresh_fix) {
            if ((int)(now - sec_sms_retry_at) < 0) return;
            p_strcpy(sec_store.known_imsi[sec_alert_slot], md_imsi[sec_alert_slot], sizeof(sec_store.known_imsi[sec_alert_slot]));
            sec_save();
            sec_pending_alert = 0;
            p_strcpy(sec_status, "SMS INVIATO, GPS SENZA FIX", sizeof(sec_status));
            if (sec_gps_started_for_alert) hw_gps_use(GPS_USER_SECURITY, 0);
            sec_gps_started_for_alert = 0;
            return;
        }
        sec_alert_phase = 2;
        sec_sms_tries = 0;
        sec_sms_retry_at = 0;
    }
    int gps_timeout = now - sec_alert_start_ms >= 30000u;
    if (!cnum_ready || (!fresh_fix && !gps_timeout) || md_active_sim != sec_alert_slot || md_in_call || md_ringing) return;
    if (md_sms_state) return;
    if (sec_sms_tries > 0 && sec_sms_retry_at && (int)(now - sec_sms_retry_at) < 0) return;
    if (sec_sms_tries >= 3) { p_strcpy(sec_status, "SMS ANTIFURTO NON INVIATO", sizeof(sec_status)); return; }
    char body[161];
    p_strcpy(body, sec_alert_phase == 2 ? "PSP PHONE: POSIZIONE. IMSI " : "PSP PHONE: SIM CAMBIATA. IMSI ", sizeof(body));
    sec_append(body, sizeof(body), md_imsi[sec_alert_slot]);
    if (md_cnum_number[0]) { sec_append(body, sizeof(body), " MSISDN "); sec_append(body, sizeof(body), md_cnum_number); }
    else sec_append(body, sizeof(body), " NUMERO SIM NON DISPONIBILE");
    if (fresh_fix) {
        char lat[24], lon[24];
        sec_coord_text(hw_gps_nmea.latitude, lat, sizeof(lat));
        sec_coord_text(hw_gps_nmea.longitude, lon, sizeof(lon));
        sec_append(body, sizeof(body), " GPS "); sec_append(body, sizeof(body), lat);
        sec_append(body, sizeof(body), ","); sec_append(body, sizeof(body), lon);
    } else sec_append(body, sizeof(body), " GPS RICERCA IN CORSO");
    if (!md_cnum_query || md_cnum_query == 2) md_cnum_query = 0;
    if (md_sms_send(sec_store.trusted_number, body, now)) {
        ++sec_sms_tries;
        sec_sms_retry_at = now + 60000u;
    } else if (!sec_sms_retry_at || (int)(now - sec_sms_retry_at) >= 0) {
        p_strcpy(md_sms_status, "ERRORE SMS", sizeof(md_sms_status));
        ++sec_sms_tries;
        sec_sms_retry_at = now + 60000u;
    }
}

#endif
