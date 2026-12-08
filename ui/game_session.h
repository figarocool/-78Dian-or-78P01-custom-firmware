/*
 * Game session for PBPX (SDK) and PPSSPP games.
 *
 * The firmware stays in control while a game runs:
 *  - the phone buttons and analog stick are forwarded to a virtual gamepad
 *    (/dev/uinput), because Linux has no keypad driver for the 78P01 and the
 *    buttons are only readable from GPIO here;
 *  - HOME is never forwarded: it pauses the game (SIGSTOP) and shows the
 *    PSP-style "quit game?" dialog drawn by the firmware;
 *  - PPSSPP is started with its own GUI unreachable: no pause/back mapping,
 *    --pause-menu-exit so the process ends when the game ends, and its
 *    settings rewritten before every launch.
 */
#ifndef GAME_SESSION_H
#define GAME_SESSION_H

/* Linux input codes (include/uapi/linux/input-event-codes.h) */
#define GS_EV_SYN 0x00
#define GS_EV_KEY 0x01
#define GS_EV_ABS 0x03
#define GS_ABS_X 0x00
#define GS_ABS_Y 0x01
#define GS_ABS_RX 0x03
#define GS_ABS_RY 0x04
#define GS_BTN_SOUTH 0x130
#define GS_BTN_EAST 0x131
#define GS_BTN_NORTH 0x133
#define GS_BTN_WEST 0x134
#define GS_BTN_TL 0x136
#define GS_BTN_TR 0x137
#define GS_BTN_SELECT 0x13a
#define GS_BTN_START 0x13b
#define GS_BTN_THUMBL 0x13d /* virtual-only: Save State trigger (10-198 in PPSSPP) */
#define GS_BTN_DPAD_UP 0x220
#define GS_BTN_DPAD_DOWN 0x221
#define GS_BTN_DPAD_LEFT 0x222
#define GS_BTN_DPAD_RIGHT 0x223

/* uinput ioctls, ARM 32-bit encoding */
#define GS_UI_SET_EVBIT 0x40045564
#define GS_UI_SET_KEYBIT 0x40045565
#define GS_UI_SET_ABSBIT 0x40045567
#define GS_UI_DEV_CREATE 0x5501
#define GS_UI_DEV_DESTROY 0x5502

#define GS_PIN_HOME 3

/* Phone GPIO -> gamepad button. The SDL3 evdev mapping turns these into
 * PSP buttons through the controls.ini written by gs_write_ppsspp_config(). */
typedef struct { int pin; int code; } gs_button_t;
static const gs_button_t gs_buttons[] = {
    { 114, GS_BTN_DPAD_UP },  { 82, GS_BTN_DPAD_DOWN },
    { 83, GS_BTN_DPAD_LEFT }, { 81, GS_BTN_DPAD_RIGHT },
    { 167, GS_BTN_SOUTH },    /* Croce */
    { 92, GS_BTN_EAST },      /* Cerchio */
    { 168, GS_BTN_WEST },     /* Quadrato (as in the SMS editor) */
    { 5, GS_BTN_NORTH },      /* Triangolo */
    { 117, GS_BTN_TL },       /* L */
    { 118, GS_BTN_TR },       /* R */
    { PSP_PIN_START, GS_BTN_START },
    { PSP_PIN_SELECT, GS_BTN_SELECT },
};
#define GS_NBUTTONS ((int)(sizeof(gs_buttons) / sizeof(gs_buttons[0])))
static const int gs_axis_codes[HW_STICK_AXES] = { GS_ABS_X, GS_ABS_Y, GS_ABS_RX, GS_ABS_RY };

static int gs_pressed(int pin) {
    return (gpio_base && (uint8_t)gpio_read_raw(pin) != idle_gpio[pin]) || remote_view_key_down(pin);
}

typedef struct {
    uint32_t sec, usec;
    uint16_t type, code;
    int32_t value;
} gs_input_event_t;

static void gs_emit(int ufd, int type, int code, int value) {
    gs_input_event_t ev = { 0, 0, (uint16_t)type, (uint16_t)code, value };
    sc3(4, ufd, (long)&ev, sizeof(ev));
}

/* Legacy uinput setup: write struct uinput_user_dev, then UI_DEV_CREATE. */
static int gs_pad_create(void) {
    int ufd = (int)sc3(5, (long)"/dev/uinput", 2 | 04000 /* O_RDWR|O_NONBLOCK */, 0);
    if (ufd < 0) return -1;
    sc3(54, ufd, GS_UI_SET_EVBIT, GS_EV_KEY);
    sc3(54, ufd, GS_UI_SET_EVBIT, GS_EV_ABS);
    for (int i = 0; i < GS_NBUTTONS; i++) sc3(54, ufd, GS_UI_SET_KEYBIT, gs_buttons[i].code);
    sc3(54, ufd, GS_UI_SET_KEYBIT, GS_BTN_THUMBL);
    for (int i = 0; i < HW_STICK_AXES; ++i)
        sc3(54, ufd, GS_UI_SET_ABSBIT, gs_axis_codes[i]);

    struct {
        char name[80];
        uint16_t bustype, vendor, product, version;
        uint32_t ff_effects_max;
        int32_t absmax[64], absmin[64], absfuzz[64], absflat[64];
    } dev;
    uint8_t *raw = (uint8_t *)&dev;
    for (unsigned i = 0; i < sizeof(dev); i++) raw[i] = 0;
    const char *name = "78P01 PSP Pad";
    for (int i = 0; name[i]; i++) dev.name[i] = name[i];
    dev.bustype = 0x06; /* BUS_VIRTUAL */
    dev.vendor = 0x7801;
    dev.product = 0x0001;
    dev.version = 1;
    for (int i = 0; i < HW_STICK_AXES; ++i) {
        dev.absmax[gs_axis_codes[i]] = 255;
        /* The ADC already removes its center jitter. A kernel flat zone here
         * stacks with PPSSPP's deadzone and can swallow a modest stick move. */
        dev.absflat[gs_axis_codes[i]] = 0;
    }
    if (sc3(4, ufd, (long)&dev, sizeof(dev)) != (long)sizeof(dev) ||
        sc3(54, ufd, GS_UI_DEV_CREATE, 0) < 0) {
        sc1(6, ufd);
        return -1;
    }
    for (int i = 0; i < HW_STICK_AXES; ++i)
        gs_emit(ufd, GS_EV_ABS, gs_axis_codes[i], 128);
    gs_emit(ufd, GS_EV_SYN, 0, 0);
    return ufd;
}

static void gs_pad_destroy(int ufd) {
    if (ufd < 0) return;
    sc3(54, ufd, GS_UI_DEV_DESTROY, 0);
    sc1(6, ufd);
}

static uint8_t gs_state[GS_NBUTTONS];
static int gs_axes[HW_STICK_AXES];

static void gs_pad_sync(int ufd, int release_all) {
    if (ufd < 0) return;
    int changed = 0;
    for (int i = 0; i < GS_NBUTTONS; i++) {
        uint8_t v = release_all ? 0 : (uint8_t)gs_pressed(gs_buttons[i].pin);
        if (v != gs_state[i]) {
            gs_state[i] = v;
            gs_emit(ufd, GS_EV_KEY, gs_buttons[i].code, v);
            changed = 1;
        }
    }
    int axes[HW_STICK_AXES] = { 128, 128, 128, 128 };
    if (!release_all) hw_read_sticks(axes);
    for (int i = 0; i < HW_STICK_AXES; ++i) {
        if (axes[i] == gs_axes[i]) continue;
        gs_axes[i] = axes[i];
        gs_emit(ufd, GS_EV_ABS, gs_axis_codes[i], axes[i]);
        changed = 1;
    }
    if (changed) gs_emit(ufd, GS_EV_SYN, 0, 0);
}

/* Waits for a press of one of the given pins; returns it. */
static int gs_wait_press(const int *pins, int n) {
    uint8_t prev[8];
    for (int i = 0; i < n; i++) prev[i] = (uint8_t)gs_pressed(pins[i]);
    for (;;) {
        wdt_disarm_and_kick();
        mt6592_audio_pump();
        hw_vibrate_tick();
        for (int i = 0; i < n; i++) {
            uint8_t v = (uint8_t)gs_pressed(pins[i]);
            if (v && !prev[i]) return pins[i];
            prev[i] = v;
        }
        sleep_ms(15);
    }
}

/* PSP-style two-choice dialog drawn by the firmware while the game is frozen.
 * Returns the chosen option (0/1), or -1 for Cerchio/HOME. */
static int gs_dialog(int fbfd, uint16_t *fb, const uint16_t *bg, const char *title,
                     const char *line, const char *opt0, const char *opt1, int sel) {
    int saved_portrait = is_portrait;
    is_portrait = 0;
    static const int pins[] = { 83, 81, 167, 92, GS_PIN_HOME };
    int result = -2;
    while (result == -2) {
        for (int i = 0; i < PW * PH; i++) frame_buf[i] = bg ? bg[i] : 0;
        fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 150);
        fill_rect(frame_buf, 0, 280, LW, 2, 255, 255, 255, 160);
        fill_rect(frame_buf, 0, 440, LW, 2, 255, 255, 255, 160);
        int tl = 0; while (title[tl]) tl++;
        draw_text(frame_buf, LW / 2 - tl * 6, 300, title, 2, 255, 255, 255, 255);
        if (line) { int ll = 0; while (line[ll]) ll++; draw_text(frame_buf, LW / 2 - ll * 9, 330, line, 3, 255, 255, 255, 255); }
        const char *lbl[2] = { opt0, opt1 };
        for (int i = 0; i < 2; i++) {
            if (!lbl[i]) continue;
            int n = 0; while (lbl[i][n]) n++;
            int w = n * 12 + 40, x = opt1 ? (i == 0 ? LW / 2 - 40 - w : LW / 2 + 40) : LW / 2 - w / 2;
            if (i == sel) fill_rect(frame_buf, x, 380, w, 40, 255, 255, 255, 70);
            draw_text(frame_buf, x + 20, 393, lbl[i], 2, 255, 255, 255, i == sel ? 255 : 150);
        }
        draw_text(frame_buf, LW / 2 - 22 * 6, 660, "X CONFERMA   O ANNULLA", 2, 220, 230, 240, 220);
        blit_fb(fbfd, fb);
        int p = gs_wait_press(pins, 5);
        if ((p == 83 || p == 81) && opt1) { sel = !sel; audio_play_xmb_click(); }
        else if (p == 167) { result = sel; audio_play_xmb_confirm(); }
        else if (p == 92 || p == GS_PIN_HOME) { result = -1; audio_play_xmb_back(); }
    }
    is_portrait = saved_portrait;
    return result;
}

static const char *p_contact_find_by_num(const char *num);
static void p_log_call_rx(const char *num);
static void p_log_call_missed(const char *num);

/* Incoming call: live MD1 modem RING/+CLIP or test file /tmp/chiamata-in-arrivo. */
#define GS_CALL_FILE "/tmp/chiamata-in-arrivo"
static int gs_call_pending(char *num, int cap) {
    if (md_ringing) {
        const char *u = md_caller_id[0] ? md_caller_id : "SCONOSCIUTO";
        int i = 0; for (; u[i] && i < cap - 1; i++) num[i] = u[i]; num[i] = 0;
        return 1;
    }
    int fd = (int)sc3(5, (long)GS_CALL_FILE, 0, 0);
    if (fd < 0) return 0;
    long n = sc3(3, fd, (long)num, cap - 1);
    sc1(6, fd);
    sc1(10, (long)GS_CALL_FILE); /* unlink */
    if (n < 0) n = 0;
    while (n > 0 && (num[n - 1] == '\n' || num[n - 1] == '\r')) n--;
    num[n] = 0;
    if (!n) { const char *u = "SCONOSCIUTO"; int i = 0; for (; u[i] && i < cap - 1; i++) num[i] = u[i]; num[i] = 0; }
    return 1;
}

/* PPSSPP and SDL games release DRM master before stopping. Framebuffer games
 * can stop directly. */
#define GS_NATIVE_DISPLAY "/tmp/pspphone-native-display"

static int gs_freeze(long pid, int psp_game, int *status) {
    if (psp_game || sc3(33, (long)GS_NATIVE_DISPLAY, 0, 0) == 0) {
        sc3(37, pid, 10 /* SIGUSR1 */, 0);
        int stopped = 0;
        for (int t = 0; t < 100 && !stopped; t++) {
            long r = sc4(114, pid, (long)status, 1 | 2 /* WNOHANG|WUNTRACED */, 0);
            if (r == pid) { if ((*status & 0xff) != 0x7f) return 0; stopped = 1; }
            else sleep_ms(10);
        }
        if (!stopped) sc3(37, pid, 19 /* SIGSTOP */, 0);
    } else {
        sc3(37, pid, 19 /* SIGSTOP */, 0);
    }
    return 1;
}

static void gs_resume(long pid) {
    /* The button that closed the dialog must not reach the game. */
    for (int t = 0; t < 300; t++) {
        int held = gs_pressed(GS_PIN_HOME);
        for (int i = 0; i < GS_NBUTTONS; i++) held |= gs_pressed(gs_buttons[i].pin);
        if (!held) break;
        wdt_disarm_and_kick();
        sleep_ms(10);
    }
    sc3(37, pid, 18 /* SIGCONT */, 0);
}

static void gs_end(long pid, int *status) {
    /* Polite stop first so PPSSPP can finish writing SAVEDATA. */
    sc3(37, pid, 15 /* SIGTERM */, 0);
    sc3(37, pid, 18 /* SIGCONT */, 0);
    for (int t = 0; t < 300; t++) {
        if (sc4(114, pid, (long)status, 1, 0) == pid) return;
        sleep_ms(10);
    }
    sc3(37, pid, 9 /* SIGKILL */, 0);
    sc4(114, pid, (long)status, 0, 0);
}

static void ringer_tick(unsigned now);
static void ringer_end(void);

/* Incoming call over the frozen game: who is calling, with the ringtone and
 * vibration of the current profile. Closes by itself when the caller gives up.
 * Returns 0 = answer, 1 = reject, 2 = the caller hung up first. */
static int gs_call_prompt(int fbfd, uint16_t *fb, const uint16_t *bg,
                          const char *label, const char *num) {
    int saved_portrait = is_portrait;
    is_portrait = 0;
    static const int pins[] = { 83, 81, 167, 92, GS_PIN_HOME };
    uint8_t prev[5];
    for (int i = 0; i < 5; i++) prev[i] = (uint8_t)gs_pressed(pins[i]);
    const int live = md_ringing; /* 0: test call from GS_CALL_FILE */
    int sel = 0, result = -1, redraw = 1;
    unsigned last_poll = now_ms();
    while (result < 0) {
        unsigned now = now_ms();
        if (live && now - last_poll >= 100u) {
            last_poll = now;
            md_poll(now);
            if (!md_ringing) { result = 2; break; }
        }
        if (live) ringer_tick(now);
        if (redraw) {
            redraw = 0;
            for (int i = 0; i < PW * PH; i++) frame_buf[i] = bg ? bg[i] : 0;
            fill_rect(frame_buf, 0, 0, LW, LH, 0, 0, 0, 150);
            fill_rect(frame_buf, 0, 250, LW, 2, 120, 220, 140, 200);
            fill_rect(frame_buf, 0, 470, LW, 2, 120, 220, 140, 200);
            const char *title = "CHIAMATA IN ARRIVO";
            int tl = 0; while (title[tl]) tl++;
            draw_text(frame_buf, LW / 2 - tl * 6, 272, title, 2, 160, 255, 180, 255);
            int ll = 0; while (label[ll]) ll++;
            draw_text(frame_buf, LW / 2 - ll * 9, 305, label, 3, 255, 255, 255, 255);
            if (num && num[0] && !p_str_eq(label, num)) {
                int nl = 0; while (num[nl]) nl++;
                draw_text(frame_buf, LW / 2 - nl * 6, 345, num, 2, 220, 230, 240, 230);
            }
            static const char *const lbl[2] = { "RISPONDI", "RIFIUTA" };
            for (int i = 0; i < 2; i++) {
                int n = 0; while (lbl[i][n]) n++;
                int w = n * 12 + 40, x = i == 0 ? LW / 2 - 40 - w : LW / 2 + 40;
                if (i == sel) fill_rect(frame_buf, x, 395, w, 40, i ? 255 : 120, i ? 120 : 255, 120, 90);
                draw_text(frame_buf, x + 20, 408, lbl[i], 2, 255, 255, 255, i == sel ? 255 : 150);
            }
            const char *hint = "X CONFERMA   O RIFIUTA";
            int hl = 0; while (hint[hl]) hl++;
            draw_text(frame_buf, LW / 2 - hl * 6, 660, hint, 2, 220, 230, 240, 220);
            blit_fb(fbfd, fb);
        }
        wdt_disarm_and_kick();
        mt6592_audio_pump();
        hw_vibrate_tick();
        for (int i = 0; i < 5 && result < 0; i++) {
            uint8_t v = (uint8_t)gs_pressed(pins[i]);
            if (v && !prev[i]) {
                int p = pins[i];
                if (p == 83 || p == 81) { sel = !sel; redraw = 1; audio_play_xmb_click(); }
                else if (p == 167) result = sel;
                else result = 1; /* O / HOME: reject */
            }
            prev[i] = v;
        }
        sleep_ms(15);
    }
    ringer_end();
    is_portrait = saved_portrait;
    return result;
}

/* A call answered during a game: the game stays frozen in RAM (stopped, DRM
 * released) while the main loop runs the normal in-call screen. When the call
 * is over, gs_resume_suspended() asks to continue and resumes the same frame. */
static long gs_susp_pid;          /* > 0: a frozen game is waiting */
static int  gs_susp_ufd = -1;
static int  gs_susp_game;         /* PPSSPP (virtual pad, savestates) */
static int  gs_susp_orient;
static int  gs_susp_enter;        /* main loop: open the in-call screen */

static void gs_mkdir_p(char *path) {
    for (char *p = path + 1; *p; p++) {
        if (*p == '/') { *p = 0; sc3(39, (long)path, 0755, 0); *p = '/'; }
    }
    sc3(39, (long)path, 0755, 0);
}

static int gs_is_dir(const char *path) {
    int fd = (int)sc3(5, (long)path, ARM_O_DIRECTORY, 0);
    if (fd < 0) return 0;
    sc1(6, fd);
    return 1;
}

/* Memory stick seen by PPSSPP: the same folders the XMB lists (SAVEDATA...). */
static const char *gs_memstick(void) {
    /* A microSD, when present, is the memory stick; otherwise the internal memory. */
    if (sd_mounted) return "/mnt/sdcard";
    if (emmc_mounted && gs_is_dir("/mnt/internal/PSP")) return "/mnt/internal";
    if (gs_is_dir("/mnt/internal/media/0")) return "/mnt/internal/media/0";
    return "/persist/apps/ppsspp";
}

/* Rewritten before every launch, so changes made elsewhere never stick.
 * Codes from PPSSPP SDL/SDLJoystick.cpp: south=BUTTON_2(189), east=3(190),
 * west=4(191), north=1(188), right shoulder=5(192), left shoulder=6(193),
 * start=10(197), back=9(196); pad 0 is device 10; analog axis codes are
 * 4000 + axis*2 + (negative ? 1 : 0). Unlisted actions (Pause, Rewind,
 * save state keys...) stay unmapped, so the PPSSPP menu is unreachable. */
static void gs_trigger_savestate(int ufd) {
    if (ufd < 0) return;
    gs_emit(ufd, GS_EV_KEY, GS_BTN_THUMBL, 1);
    gs_emit(ufd, GS_EV_SYN, 0, 0);
    sleep_ms(120);
    gs_emit(ufd, GS_EV_KEY, GS_BTN_THUMBL, 0);
    gs_emit(ufd, GS_EV_SYN, 0, 0);
    /* Give PPSSPP time to compress & flush the .ppst state file to storage */
    for (int t = 0; t < 160; t++) {
        if ((t & 31) == 0) wdt_disarm_and_kick();
        sleep_ms(10);
    }
}

static int gs_has_savestate(const char *ms, const char *disc_id) {
    if (!ms || !disc_id || !disc_id[0]) return 0;
    char dir[128];
    str_cat_path(dir, sizeof(dir), ms, "PSP/PPSSPP_STATE");
    int dfd = (int)sc3(5, (long)dir, ARM_O_DIRECTORY, 0);
    if (dfd < 0) return 0;
    uint8_t buf[1024];
    int found = 0;
    for (;;) {
        long n = sc3(217, dfd, (long)buf, sizeof(buf));
        if (n <= 0) break;
        long pos = 0;
        while (pos < n) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            const char *nm = de->d_name;
            int match = 1;
            for (int i = 0; disc_id[i]; i++) { if (nm[i] != disc_id[i]) { match = 0; break; } }
            if (match) {
                int ln = 0; while (nm[ln]) ln++;
                if (ln > 5 && nm[ln-5]=='.' && nm[ln-4]=='p' && nm[ln-3]=='p' && nm[ln-2]=='s' && nm[ln-1]=='t') {
                    found = 1; break;
                }
            }
            if (de->d_reclen == 0) break;
            pos += de->d_reclen;
        }
        if (found) break;
    }
    sc1(6, dfd);
    return found;
}

static void gs_write_ppsspp_speed_mode(void) {
    static const char *const values[PPSSPP_SPEED_STEPS] = {
        "0\n", "75\n", "90\n", "120\n"
    };
    int mode = opt_ppsspp_speed;
    if (mode < 0 || mode >= PPSSPP_SPEED_STEPS) mode = 0;
    write_file_str("/tmp/pspphone-ppsspp-speed", values[mode]);
}

static void gs_write_ppsspp_frameskip_mode(void) {
    static const char *const values[PPSSPP_FRAMESKIP_STEPS] = {
        "0\n", "1\n", "2\n", "3\n", "4\n" /* 4 = off */
    };
    int mode = opt_ppsspp_frameskip;
    if (mode < 0 || mode >= PPSSPP_FRAMESKIP_STEPS) mode = 0;
    write_file_str("/tmp/pspphone-ppsspp-frameskip", values[mode]);
}

/* PPSSPP ad hoc play ("GIOCO IN RETE"). PPSSPP joins the games of the same
 * title through an ad hoc server. Internet: the public socom.cc server.
 * Local network: one phone runs PPSSPP's built-in server and announces
 * itself with a UDP broadcast; a phone that hears it within 1.5 s before
 * starting joins that address instead of hosting. */
#define GS_ADHOC_BEACON_PORT 31338
#define GS_ADHOC_MAGIC "PSPPHONE-ADHOC1"
static char gs_adhoc_server[20];
static int gs_adhoc_host, gs_adhoc_sock = -1;
static unsigned gs_adhoc_last;

static int gs_adhoc_socket(void) {
    int s = (int)sc3(281, AF_INET, SOCK_DGRAM | 04000 /* SOCK_NONBLOCK */, 0);
    if (s < 0) return -1;
    int one = 1;
    sc5(294, s, SOL_SOCKET, SO_BROADCAST, (long)&one, sizeof(one));
    sc5(294, s, SOL_SOCKET, 2 /* SO_REUSEADDR */, (long)&one, sizeof(one));
    return s;
}

static void gs_adhoc_close(void) {
    if (gs_adhoc_sock >= 0) sc1(6, gs_adhoc_sock);
    gs_adhoc_sock = -1;
    gs_adhoc_host = 0;
}

static void gs_adhoc_prepare(void) {
    gs_adhoc_close();
    gs_adhoc_server[0] = 0;
    if (gl_net_mode != GL_NET_LOCAL || !wifi_ip[0]) return;
    int s = gs_adhoc_socket();
    if (s < 0) return;
    struct net_sockaddr_in loc;
    for (int i = 0; i < (int)sizeof(loc); i++) ((uint8_t *)&loc)[i] = 0;
    loc.family = AF_INET;
    loc.port = net_htons(GS_ADHOC_BEACON_PORT);
    if (sc3(282, s, (long)&loc, sizeof(loc)) != 0) { sc1(6, s); return; }
    unsigned t0 = now_ms();
    while (now_ms() - t0 < 1500 && !gs_adhoc_server[0]) {
        char rx[32];
        struct net_sockaddr_in from;
        int flen = sizeof(from);
        long n = sc6(292, s, (long)rx, sizeof(rx) - 1, 0, (long)&from, (long)&flen);
        if (n == (long)sizeof(GS_ADHOC_MAGIC) - 1) {
            rx[n] = 0;
            if (p_str_eq(rx, GS_ADHOC_MAGIC)) {
                const uint8_t *a = (const uint8_t *)&from.addr;
                char *o = gs_adhoc_server, *e = gs_adhoc_server + sizeof(gs_adhoc_server) - 1;
                for (int i = 0; i < 4; i++) { if (i) o = chg_put(o, e, "."); o = chg_put_int(o, e, a[i]); }
                *o = 0;
                if (p_str_eq(gs_adhoc_server, wifi_ip)) gs_adhoc_server[0] = 0; /* our own echo */
            }
        }
        wdt_disarm_and_kick();
        sleep_ms(50);
    }
    if (gs_adhoc_server[0]) { sc1(6, s); return; }
    gs_adhoc_host = 1;           /* nobody around: host, and keep announcing */
    gs_adhoc_sock = s;
    gs_adhoc_last = 0;
}

/* While a hosted game runs: one beacon every 2 s. */
static void gs_adhoc_tick(unsigned now) {
    if (!gs_adhoc_host || gs_adhoc_sock < 0 || now - gs_adhoc_last < 2000) return;
    gs_adhoc_last = now;
    struct net_sockaddr_in dst;
    for (int i = 0; i < (int)sizeof(dst); i++) ((uint8_t *)&dst)[i] = 0;
    dst.family = AF_INET;
    dst.port = net_htons(GS_ADHOC_BEACON_PORT);
    dst.addr = 0xffffffffu;
    sc6(290, gs_adhoc_sock, (long)GS_ADHOC_MAGIC, sizeof(GS_ADHOC_MAGIC) - 1, 0, (long)&dst, sizeof(dst));
}

static char *gs_adhoc_ini(char *o, char *e) {
    if (gl_net_mode == GL_NET_OFF) return chg_put(o, e, "\n[Network]\nEnableWlan = False\n");
    o = chg_put(o, e, "\n[Network]\nEnableWlan = True\nPortOffset = 10000\nEnableUPnP = False\n");
    if (gl_net_mode == GL_NET_INTERNET) {
        o = chg_put(o, e, "EnableAdhocServer = False\nproAdhocServer = socom.cc\n");
    } else if (gs_adhoc_host || !gs_adhoc_server[0]) {
        o = chg_put(o, e, "EnableAdhocServer = True\nproAdhocServer = localhost\n");
    } else {
        o = chg_put(o, e, "EnableAdhocServer = False\nproAdhocServer = ");
        o = chg_put(o, e, gs_adhoc_server);
        o = chg_put(o, e, "\n");
    }
    /* nickname seen by the other players: PSPPHONE + the end of our address */
    o = chg_put(o, e, "[SystemParam]\nNickName = PSPPHONE");
    int dots = 0, i = 0;
    while (wifi_ip[i]) { if (wifi_ip[i] == '.') dots++; i++; }
    if (dots == 3) {
        int k = i; while (k > 0 && wifi_ip[k - 1] != '.') k--;
        o = chg_put(o, e, "-");
        o = chg_put(o, e, wifi_ip + k);
    }
    return chg_put(o, e, "\n");
}

static void gs_write_ppsspp_config(const char *ms, int auto_load) {
    gs_write_ppsspp_speed_mode();
    gs_write_ppsspp_frameskip_mode();
    char dir[96], path[128];
    str_cat_path(dir, sizeof(dir), ms, "PSP/SYSTEM");
    gs_mkdir_p(dir);
    str_cat_path(dir, sizeof(dir), ms, "PSP/SAVEDATA");
    gs_mkdir_p(dir);
    str_cat_path(dir, sizeof(dir), ms, "PSP/PPSSPP_STATE");
    gs_mkdir_p(dir);
    str_cat_path(path, sizeof(path), ms, "PSP/SYSTEM/controls.ini");
    write_file_str(path,
        "[ControlMapping]\n"
        /* PSP games have one analog stick. Right stick mirrors the D-pad. */
        "Up = 10-19,10-4007\nDown = 10-20,10-4006\nLeft = 10-21,10-4005\nRight = 10-22,10-4004\n"
        "Cross = 10-189\nCircle = 10-190\nSquare = 10-191\nTriangle = 10-188\n"
        "L = 10-193\nR = 10-192\nStart = 10-197\nSelect = 10-196\n"
        "Save State = 10-198\n"
        "An.Up = 10-4003\nAn.Down = 10-4002\nAn.Left = 10-4001\nAn.Right = 10-4000\n");
    static char ini[1536];
    const char *base =
        "[General]\nFirstRun = False\nCheckForNewVersion = False\n"
        "CurrentStateSlot = 0\nAutoLoadSaveState = ";
    char *o = ini, *e = ini + sizeof(ini) - 1;
    while (*base && o < e) *o++ = *base++;
    *o++ = auto_load ? '1' : '0';
    const char *mid =
        "\n[SystemParam]\nButtonPreference = 1\n"
        "[CPU]\nFastMemoryAccess = True\nSeparateSASThread = True\nIOTimingMethod = 0\n"
        "[Control]\nShowTouchControls = False\nAnalogDeadzone = 0.05\n"
        "[Graphics]\nGraphicsBackend = 0 (OPENGL)\nInternalResolution = 1\n"
        "FrameSkip = 1\nAutoFrameSkip = True\nSkipBufferEffects = False\n"
        "HardwareTransform = True\nSoftwareSkinning = True\nHardwareTessellation = False\n"
        "TextureBackoffCache = True\nSplineBezierQuality = 0\n"
        "SkipGPUReadbackMode = 1\nBloomHack = 2\n"
        "InflightFrames = 2\nVSync = False\nRenderDuplicateFrames = False\n"
        "TexScalingLevel = 1\nMultiSampleLevel = 0\nAnisotropyLevel = 0\n"
        "iShowStatusFlags = ";
    while (*mid && o < e) *o++ = *mid++;
    /* PPSSPP 1.20 iShowStatusFlags (ShowFPSCounter no longer exists):
     * bit 1 = FPS counter, bit 2 = speed. 2 = FPS only, 6 = FPS + speed. */
    *o++ = (opt_fps_mode == 1) ? '2' : ((opt_fps_mode == 2) ? '6' : '0');
    const char *layout =
        "InternalScreenRotation = 4\nRotateControlsWithScreen = False\n"
        "DisplayStretch = False\nDisplayIntegerScale = False\nDisplayScale = 1.000000\n"
        "DisplayOffsetX = 0.500000\nDisplayOffsetY = 0.500000\n";
    static const char *const sections[] = { "\n[DisplayLayout.Portrait]\n", "\n[DisplayLayout.Landscape]\n" };
    for (unsigned i = 0; i < sizeof(sections) / sizeof(sections[0]); ++i) {
        const char *section = sections[i];
        while (*section && o < e) *o++ = *section++;
        const char *value = layout;
        while (*value && o < e) *o++ = *value++;
    }
    o = gs_adhoc_ini(o, e);
    *o = 0;
    write_file_str("/tmp/ppsspp-78p01.ini", ini);
}

enum { VSH_RESTART = 1, VSH_SHUTDOWN, VSH_QUIT_GAME };
static int vsh_menu_run(int fbfd, uint16_t *fb, const uint16_t *bg, int in_game);
static void pgm_load_game_meta(const char *path);
static char pgm_disc_id[16];
static void kpoc_draw(int fd, uint16_t *fb, unsigned now, const char *msg);
static void kpoc_power_off(void);

static void gs_wpa_pause(int pause) {
    if (pause && gl_net_mode != GL_NET_OFF) return; /* network play needs Wi-Fi */
    int fd = (int)sc3(5, (long)"/tmp/wpa_supplicant.pid", 0, 0);
    if (fd < 0) return;
    char buf[16];
    long n = sc3(3, fd, (long)buf, sizeof(buf) - 1);
    sc1(6, fd);
    if (n <= 0) return;
    buf[n] = 0;
    long pid = 0;
    for (long i = 0; i < n && buf[i] >= '0' && buf[i] <= '9'; i++) pid = pid * 10 + (buf[i] - '0');
    if (pid > 1) sc3(37, pid, pause ? 19 /* SIGSTOP */ : 18 /* SIGCONT */, 0);
}

static uint16_t gs_shot[PW * PH];

/* Frozen game left waiting for the end of an answered call. */
static void gs_suspend(long pid, int ufd, int game) {
    gs_susp_pid = pid;
    gs_susp_ufd = ufd;
    gs_susp_game = game;
    gs_susp_enter = 1;
    if (game) gs_wpa_pause(0); /* the phone UI needs the network during the call */
    mt6592_set_cpu_clk(opt_cpu_xmb);
}

static void gs_finish(int ufd, int game) {
    gs_pad_destroy(ufd);
    gs_adhoc_close();
    if (game) gs_wpa_pause(0);
    mt6592_set_cpu_clk(opt_cpu_xmb);
}

/* PSP "backlight off automatically" inside games. A PSP game keeps running
 * and only the panel goes dark: its buttons come through our virtual pad, so
 * the press that wakes the screen is kept from it. PS1 and other native games
 * read the GPIO themselves, so they are stopped while the panel is dark and
 * continue only once the waking button is released. It never happens during a hardware-decoded movie
 * (a psp_vdec_helper process exists while PPSSPP plays one). */
#define GS_BL_GAME_MIN_S 300   /* at least 5 minutes in a game */

static int gs_movie_playing(void) {
    int dfd = (int)sc3(5, (long)"/proc", ARM_O_DIRECTORY, 0);
    if (dfd < 0) return 0;
    uint8_t buf[1024];
    int found = 0;
    for (;;) {
        long n = sc3(217, dfd, (long)buf, sizeof(buf));
        if (n <= 0 || found) break;
        for (long pos = 0; pos < n && !found;) {
            struct linux_dirent64_u *de = (struct linux_dirent64_u *)(buf + pos);
            if (de->d_reclen == 0) break;
            pos += de->d_reclen;
            const char *nm = de->d_name;
            if (nm[0] < '1' || nm[0] > '9') continue;
            char path[40], comm[24];
            str_cat_path(path, sizeof(path), "/proc", nm);
            int k = 0; while (path[k]) k++;
            const char *t = "/comm";
            while (*t && k < (int)sizeof(path) - 1) path[k++] = *t++;
            path[k] = 0;
            int r = wifi_read_file(path, comm, sizeof(comm));
            const char *want = "psp_vdec_helper";
            int same = r >= 15;
            for (int i = 0; same && want[i]; i++) if (comm[i] != want[i]) same = 0;
            if (same) found = 1;
        }
    }
    sc1(6, dfd);
    return found;
}

/* Any button held or a stick moved away from the centre. */
static int gs_any_input(void) {
    if (gs_pressed(GS_PIN_HOME)) return 1;
    for (int i = 0; i < GS_NBUTTONS; i++) if (gs_pressed(gs_buttons[i].pin)) return 1;
    int axes[HW_STICK_AXES];
    hw_read_sticks(axes);
    for (int i = 0; i < HW_STICK_AXES; i++) if (axes[i] < 128 - 40 || axes[i] > 128 + 40) return 1;
    return 0;
}

/* Runs the game until it exits (0) or until an incoming call is answered (1):
 * then the game stays frozen and the display belongs to the firmware. */
static int gs_run(int fbfd, uint16_t *fb, long pid, int ufd, int game, int *status_out) {
    int home_prev = gs_pressed(GS_PIN_HOME), vsh_prev = 0, status = 0, tick = 0, low_bat_hits = 0;
    char num[32];
    unsigned bl_timeout = screensaver_seconds[opt_screensaver];
    if (bl_timeout && bl_timeout < GS_BL_GAME_MIN_S) bl_timeout = GS_BL_GAME_MIN_S;
    bl_timeout *= 1000u;
    unsigned bl_last = now_ms(), bl_check = 0;
    int bl_off = 0, bl_swallow = 0, bl_paused = 0;
    for (;;) {
        if (sc4(114, pid, (long)&status, 1 /* WNOHANG */, 0) == pid) break;
        {
            unsigned now = now_ms();
            int input = gs_any_input();
            if (input) bl_last = now;
            if (bl_off && input) {               /* wake: this press stays with us */
                bl_off = 0;
                bl_swallow = 1;
                hw_set_backlight_level(hw_bls_level);
            } else if (!bl_off && bl_timeout && now - bl_last >= bl_timeout &&
                       now - bl_check >= 2000) {
                bl_check = now;
                if (gs_movie_playing()) bl_last = now;
                else {
                    bl_off = 1;
                    hw_set_backlight_duty(0);
                    if (!game) { sc3(37, pid, 19 /* SIGSTOP */, 0); bl_paused = 1; }
                }
            }
            if (bl_swallow && !input) {
                bl_swallow = 0;
                if (bl_paused) { sc3(37, pid, 18 /* SIGCONT */, 0); bl_paused = 0; }
            }
        }
        if ((++tick & 63) == 0) wdt_disarm_and_kick();
        if ((tick & 15) == 0) {
            unsigned now = now_ms();
            md_poll(now);
            gs_adhoc_tick(now);
            wifi_poll(now);
            wifi_autoload_poll(now);
        }
        /* Emergency low-battery auto-save (~4% / <3.48V while not charging):
         * save exact PPSSPP RAM state to disk, sync, and power off cleanly! */
        if ((tick & 255) == 0) {
            fan5405_poll_charger();
            hw_poll_battery();
            if (chg_state != 1 && battery_sample_mv > 2800 && battery_sample_mv < 3480) low_bat_hits++;
            else low_bat_hits = 0;
            if (low_bat_hits >= 3) {
                gs_pad_sync(ufd, 1);
                if (game) gs_trigger_savestate(ufd);
                gs_end(pid, &status);
                sc1(36, 0); /* sync */
                fb_take_display(fbfd);
                hw_set_backlight_level(hw_bls_level);
                kpoc_draw(fbfd, fb, now_ms(), "BATTERIA AL MINIMO - SPEGNIMENTO");
                sleep_ms(2500);
                kpoc_power_off();
            }
        }
        int home = gs_pressed(GS_PIN_HOME);
        int vsh = gs_pressed(PSP_PIN_SELECT) && gs_pressed(PSP_PIN_START);
        int call = (tick & 15) == 0 && gs_call_pending(num, sizeof(num));
        if (bl_swallow) { home = home_prev; vsh = vsh_prev; } /* the wake press does nothing */
        if (call || (home && !home_prev) || (vsh && !vsh_prev)) {
            if (bl_off) { bl_off = 0; hw_set_backlight_level(hw_bls_level); }
            /* gs_freeze needs the game running to hand over the display */
            if (bl_paused) { sc3(37, pid, 18 /* SIGCONT */, 0); bl_paused = 0; bl_swallow = 0; }
            bl_last = now_ms();
            gs_pad_sync(ufd, 1);
            if (!gs_freeze(pid, game, &status)) break;
            const uint16_t *bg = (const uint16_t *)0;
            if (!game && fb) {
                for (int i = 0; i < PW * PH; i++) gs_shot[i] = fb[i];
                bg = gs_shot;
            }
            fb_take_display(fbfd);
            int power_action = 0;
            int quit = 0;
            if (call) {
                const char *cname = p_contact_find_by_num(num);
                const char *label = (cname && cname[0]) ? cname : num;
                int r = gs_call_prompt(fbfd, fb, bg, label, num);
                if (r == 0) {
                    md_answer();
                    p_log_call_rx(num);
                    *status_out = status;
                    return 1;
                }
                if (r == 1) {
                    md_hangup();
                    p_log_call_missed(num);
                }
                /* r == 2: the main loop logs the missed call (md_missed_event) */
            } else if (home && !home_prev) {
                quit = gs_dialog(fbfd, fb, bg, "VUOI USCIRE DAL GIOCO?",
                                 (const char *)0, "SI", "NO", 1) == 0;
            } else {
                power_action = vsh_menu_run(fbfd, fb, bg, 1);
            }
            if ((power_action == VSH_RESTART || power_action == VSH_SHUTDOWN) && game) {
                gs_resume(pid);
                sleep_ms(80); /* wait for SDL and input to resume */
                gs_trigger_savestate(ufd);
            }
            if (quit || power_action) {
                gs_end(pid, &status);
                sc1(36, 0); /* sync */
                if (power_action == VSH_RESTART) do_reboot();
                if (power_action == VSH_SHUTDOWN) kpoc_power_off();
                break;
            }
            if (bg) for (int i = 0; i < PW * PH; i++) fb[i] = gs_shot[i];
            gs_resume(pid);
            home = 1;
        }
        vsh_prev = vsh;
        home_prev = home;
        gs_pad_sync(ufd, bl_swallow);
        sleep_ms(8);
    }
    *status_out = status;
    return 0;
}

static void gs_session(int fbfd, uint16_t *fb, const char *exe, const char *content, int psp) {
    const char *game = psp ? content : (const char *)0;
    if (gs_susp_pid > 0) {
        int st = 0;
        gs_end(gs_susp_pid, &st);
        gs_pad_destroy(gs_susp_ufd);
        gs_susp_pid = 0;
        gs_susp_ufd = -1;
        gs_susp_enter = 0;
    }
    mt6592_set_cpu_clk(opt_cpu_game);
    mt6592_set_gpu_clk(opt_gpu_clk);
    if (game) gs_wpa_pause(1);
    const char *ms = game ? gs_memstick() : (const char *)0;
    int auto_load = 0;
    if (game && ms) {
        pgm_load_game_meta(game);
        if (gs_has_savestate(ms, pgm_disc_id)) {
            int ch = gs_dialog(fbfd, fb, (const uint16_t *)0,
                               "PARTITA SALVATA TROVATA", "SCEGLI COME AVVIARE IL GIOCO",
                               "RIPRENDI PARTITA", "NUOVA PARTITA", 0);
            if (ch < 0) { gs_wpa_pause(0); mt6592_set_cpu_clk(opt_cpu_xmb); return; } /* O = cancel launch */
            auto_load = (ch == 0) ? 1 : 0;
        }
        gs_adhoc_prepare();
        gs_write_ppsspp_config(ms, auto_load);
    }
    char msenv[128];
    str_cat_path(msenv, sizeof(msenv), "PSPPHONE_MEMSTICK=", ms ? ms : "");
    /* str_cat_path joins with '/': drop it after '='. */
    for (int i = 0; msenv[i]; i++) if (msenv[i] == '=' && msenv[i + 1] == '/' && msenv[i + 2] == '/') {
        for (int j = i + 1; msenv[j]; j++) msenv[j] = msenv[j + 1]; break; }

    sc1(10, (long)GS_NATIVE_DISPLAY);
    /* Only one emulator runs at a time. A PPSSPP that was killed (power key,
     * low battery, crash) leaves its instance counter in shared memory: the
     * next one would think it is a second copy and mute its audio. */
    if (game) sc1(10, (long)"/dev/shm/PPSSPP_ID");
    long pid = sc1(2, 0); /* fork */
    if (pid == 0) {
        const char *ppsspp_argv[] = { exe, "--fullscreen", "--pause-menu-exit",
                                      "--appendconfig=/tmp/ppsspp-78p01.ini", game, (const char *)0 };
        const char *native_argv[] = { exe, content, (const char *)0 };
        const char *envp[] = {
            "HOME=/persist",
            "PSPPHONE_KIOSK=1",
            msenv,
            "LD_LIBRARY_PATH=/system/lib",
            "LIBGL_DRIVERS_PATH=/system/lib/dri",
            "GBM_BACKENDS_PATH=/system/lib/gbm",
            "MESA_SHADER_CACHE_DIR=/persist/apps/ppsspp/shader-cache",
            "SDL_VIDEODRIVER=kmsdrm",
            /* Native RGB565 scanout: no per-frame CPU conversion in simpledrm */
            "SDL_KMSDRM_SURFACE_FORMAT=RGB565",
            "SDL_AUDIODRIVER=alsa",
            /* default -> plug -> card 0 device 0 (AFE DL1); see tools/build_firmware.py */
            "ALSA_CONFIG_PATH=/system/share/alsa/pspphone.conf",
            game ? (const char *)0 : "LD_PRELOAD=/lib/pspphone-native-display.so",
            (const char *)0
        };
        sc3(11, (long)exe, (long)(game ? ppsspp_argv : native_argv), (long)envp); /* execve */
        sc1(248, 127);
    }
    if (pid < 0) { launch_msg = "AVVIO GIOCO NON RIUSCITO"; return; }

    int ufd = game ? gs_pad_create() : -1; /* SDK games read the GPIO themselves */
    for (int i = 0; i < GS_NBUTTONS; i++) gs_state[i] = 0;
    for (int i = 0; i < HW_STICK_AXES; ++i) gs_axes[i] = 128;
    int status = 0;
    if (gs_run(fbfd, fb, pid, ufd, game != (const char *)0, &status)) {
        gs_suspend(pid, ufd, game != (const char *)0);
        return;
    }
    gs_finish(ufd, game != (const char *)0);
    launch_msg = !psp && content && status == (1 << 8) ? "IMPOSSIBILE AVVIARE IL GIOCO PS1" : "";
}

/* The call is over: offer to continue, then resume the exact frame. */
static void gs_resume_suspended(int fbfd, uint16_t *fb) {
    long pid = gs_susp_pid;
    if (pid <= 0) return;
    int ufd = gs_susp_ufd, game = gs_susp_game;
    gs_susp_pid = 0;
    gs_susp_ufd = -1;
    gs_susp_enter = 0;
    int portrait = is_portrait;
    is_portrait = 0;
    int status = 0;
    const uint16_t *bg = (!game && fb) ? gs_shot : (const uint16_t *)0;
    int ch = gs_dialog(fbfd, fb, bg, "CHIAMATA TERMINATA", (const char *)0,
                       "CONTINUA PARTITA", "ESCI DAL GIOCO", 0);
    if (ch == 1) {
        gs_end(pid, &status);
        sc1(36, 0); /* sync */
        gs_finish(ufd, game);
    } else {
        mt6592_set_cpu_clk(opt_cpu_game);
        mt6592_set_gpu_clk(opt_gpu_clk);
        if (game) gs_wpa_pause(1);
        if (bg) for (int i = 0; i < PW * PH; i++) fb[i] = gs_shot[i];
        gs_resume(pid);
        if (gs_run(fbfd, fb, pid, ufd, game, &status)) {
            gs_suspend(pid, ufd, game); /* another call: stay frozen */
            is_portrait = portrait;
            return;
        }
        gs_finish(ufd, game);
    }
    is_portrait = gs_susp_orient;
    restore_display_after_game();
}

#endif
