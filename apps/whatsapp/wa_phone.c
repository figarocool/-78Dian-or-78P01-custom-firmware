/*
 * wa_phone.c - WhatsApp for the 78P01 PSP Phone.
 *
 * Runs the WhatsApp client written for the Sony Ericsson Z1010 custom
 * firmware (src/whatsapp_zap.c, copied from u32firmware/u32sdk) as a native
 * Linux program. This file is the "firmware" side: it implements the
 * z1010_api_t table the client expects, on top of the phone:
 *
 *   - screen: the client draws on a 240x320 RGB565 surface; it is shown x3
 *     (720x960) in the portrait framebuffer, between a status bar and a bar
 *     of touch controls drawn in the colours of the phone theme;
 *   - input: PSP buttons (GPIO), analog stick and the FT5336 touch panel,
 *     read directly because the launcher does not use them while an app runs;
 *   - text: full-screen keyboard with Italian accents;
 *   - photos: rear/front camera (/dev/mt6592_cam*) or the gallery
 *     (PICTURE/DCIM), re-encoded as a JPEG of at most 640 px;
 *   - voice notes: libopus decoding, playback on the AFE PCM;
 *   - files: D:\ and E:\ of the Z1010 map to /persist/apps/whatsapp/D;
 *   - network: ordinary TCP/UDP sockets (Wi-Fi or mobile data);
 *   - phonebook: /persist/contacts.bin of the phone.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <sound/asound.h>
#include <setjmp.h>
#include <jpeglib.h>
#include <opus/opus.h>

#define U32SDK_H
#define WA_BG_BUDGET_MS 25000u
static int host_view_jpeg(const char *dos_path);   /* full-resolution viewer */
#define WA_HOST_VIEW_JPEG host_view_jpeg
static int host_play_video(const char *dos_path);  /* phone video player */
static long host_file_size(const char *dos_path);
#define WA_HOST_PLAY_VIDEO host_play_video
#define WA_HOST_FILE_SIZE host_file_size
/* y (client pixels, 0..319) of the last tap that became KEY_OK; -1 = a key */
static int g_tap_y = -1;
#define WA_HOST_TAP_Y g_tap_y
#include "src/whatsapp_zap.c"

#define u32_fb live_fb
/* Client surface: 240x320 in portrait (x3); in landscape it is as wide as
 * the 16:9 screen allows at x2 (WA_LAND_W x 320), and the client lays its
 * screens out on G->screen_w. */
#define WA_LAND_W 624
static int CW = 240;
#define U32_SCREEN_W CW
#define U32_SCREEN_H 320
static uint16_t live_fb[WA_LAND_W * 320];
#include "src/z1010_font.h"

static unsigned now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)(t.tv_sec * 1000ull + t.tv_nsec / 1000000u);
}
#include "../../ui/mt6592_sticks.h"

#define DATA_DIR "/persist/apps/whatsapp"
/* Screen layout. Portrait (phone): status bar, client x3 (720x960), touch
 * controls below. Landscape (opened from the XMB, like Maps and the
 * browser): client x2 (480x640) on the left, controls on the right; the
 * canvas is drawn in landscape and rotated into the portrait framebuffer. */
static int land;
static int SW = 720, SH = 1280;
#define PW SW
#define PH SH
/* No on-screen D-pad: the client is driven by touch (tap, swipe, its own
 * soft keys at the bottom) and the PSP buttons; the client is centred. */
static int TOP_H = 72, APP_X = 0, APP_Y = 196, APP_S = 3, APP_H = 960, BAR_Y = 1280;
static int KB_Y = 650, KB_KH = 112;
#define LCTL_X 520                /* landscape: controls column */
static void layout(void) {
    if (!land) return;
    SW = 1280; SH = 720;
    CW = WA_LAND_W;
    TOP_H = 60; APP_S = 2; APP_X = (1280 - 2 * WA_LAND_W) / 2; APP_Y = 68; APP_H = 640; BAR_Y = SH;
    KB_Y = 290; KB_KH = 84;
}

/* ------------------------------------------------------------------ theme */
typedef struct { uint8_t r, g, b; } rgb_t;
/* Order written by the launcher in /tmp/psp-theme: bg, desk, title, t_fg,
 * hi, hi_fg, soft, txt, acc. Defaults: WINTER NIGHT. */
static rgb_t th[9] = {
    {0x15,0x18,0x39}, {0x20,0x21,0x55}, {0x19,0x1B,0x2F}, {0xFF,0xFF,0xFF},
    {0x4A,0x90,0xE2}, {0xFF,0xFF,0xFF}, {0x19,0x24,0x44}, {0xD8,0xE8,0xFA}, {0x4A,0x90,0xE2}
};
enum { T_BG, T_DESK, T_TITLE, T_TFG, T_HI, T_HIFG, T_SOFT, T_TXT, T_ACC };
static uint16_t tc(int i) { return RGB565(th[i].r, th[i].g, th[i].b); }
static void theme_load(void) {
    uint8_t b[28];
    int fd = open("/tmp/psp-theme", O_RDONLY);
    if (fd < 0) return;
    ssize_t n = read(fd, b, sizeof b);
    if (n >= 27) memcpy(th, b, 27);
    if (n >= 28) land = b[27] == 'L';      /* launched from the XMB */
    close(fd);
}

/* ------------------------------------------------------------------ hardware */
static uint16_t *fbmap;
static uint16_t canvas[1280 * 720];
static volatile uint32_t *wdt;
static volatile uint8_t *gpio;
static volatile uint32_t *i2c0;

static void wdt_kick(void) { if (wdt) { wdt[0] = 0x22000000u; wdt[2] = 0x1971u; } }

static int gpio_raw(int pin) {
    if (!gpio) return 1;
    uint32_t v = *(volatile uint32_t *)(gpio + 0x500 + ((pin >> 4) << 4));
    return (int)((v >> (pin & 15)) & 1);
}

static int i2c_xfer(volatile uint32_t *base, uint8_t addr, int rd, uint8_t *buf, int len) {
    base[0x50/4] = 1; base[0x38/4] = 1; base[0x08/4] = 0; base[0x0C/4] = 0xFF;
    base[0x40/4] = 0; base[0x20/4] = 0x1020; base[0x10/4] = 0x0028;
    base[0x04/4] = (uint32_t)((addr << 1) | (rd ? 1 : 0));
    base[0x14/4] = (uint32_t)len; base[0x18/4] = 1; base[0x1C/4] = 2;
    if (!rd) for (int i = 0; i < len; i++) base[0] = buf[i];
    base[0x24/4] = 1;
    for (int t = 0; t < 25000; t++) {
        uint32_t st = base[0x0C/4];
        if (st & 3) {
            base[0x0C/4] = 0xFF;
            if (st & 2) return -6;
            if (rd) for (int i = 0; i < len; i++) buf[i] = (uint8_t)(base[0] & 0xFF);
            return 0;
        }
    }
    return -110;
}

/* FT5336: 1 = finger down at (*x,*y) in portrait pixels. */
static int touch_read(int *x, int *y) {
    if (!i2c0) return 0;
    uint8_t reg = 0x02, b[5];
    if (i2c_xfer(i2c0, 0x38, 0, &reg, 1) < 0 || i2c_xfer(i2c0, 0x38, 1, b, 5) < 0) return 0;
    int n = b[0] & 0x0F;
    if (n <= 0 || n > 5) return 0;
    int tx = ((b[1] & 0x0F) << 8) | b[2], ty = ((b[3] & 0x0F) << 8) | b[4];
    if (land) { *x = ty; *y = 719 - tx; }     /* same mapping as the XMB */
    else { *x = tx; *y = ty; }
    return 1;
}

static void hw_init(void) {
    int fd = open("/dev/fb0", O_RDWR);
    if (fd >= 0) {
        void *p = mmap(NULL, 720 * 1280 * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED) fbmap = p;
    }
    int m = open("/dev/mem", O_RDWR | O_SYNC);
    if (m >= 0) {
        void *g = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x10005000);
        if (g != MAP_FAILED) gpio = g;
        void *w = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x10007000);
        if (w != MAP_FAILED) wdt = w;
        void *i = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x11007000);
        if (i != MAP_FAILED) i2c0 = i;
        void *a = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0x11001000);
        if (a != MAP_FAILED) auxadc_mmio = a;
        close(m);
    }
}

/* ------------------------------------------------------------------ drawing */
static void c_rect(int x, int y, int w, int h, uint16_t c) {
    int x1 = x + w > PW ? PW : x + w, y1 = y + h > PH ? PH : y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    for (int yy = y; yy < y1; yy++) {
        uint16_t *d = canvas + yy * PW;
        for (int xx = x; xx < x1; xx++) d[xx] = c;
    }
}
static void c_border(int x, int y, int w, int h, int t, uint16_t c) {
    c_rect(x, y, w, t, c); c_rect(x, y + h - t, w, t, c);
    c_rect(x, y, t, h, c); c_rect(x + w - t, y, t, h, c);
}
static int c_width(const char *s, int sc) { return z1010_str_width_f(&z1010_font_e20b, s, sc); }
static void c_text(int x, int y, const char *s, uint16_t c, int sc) {
    z1010_draw_str_buf(canvas, PW, PH, &z1010_font_e20b, x, y, s, c, sc);
}
static void c_text_center(int x, int y, int w, const char *s, uint16_t c, int sc) {
    c_text(x + (w - c_width(s, sc)) / 2, y, s, c, sc);
}
/* Arrow triangle: dir 0 up, 1 down, 2 left, 3 right. */
static void c_arrow(int cx, int cy, int dir, uint16_t c) {
    for (int i = 0; i < 22; i++) {
        int half = i;
        if (dir == 0) c_rect(cx - half, cy - 11 + i, half * 2 + 1, 1, c);
        else if (dir == 1) c_rect(cx - half, cy + 11 - i, half * 2 + 1, 1, c);
        else if (dir == 2) c_rect(cx - 11 + i, cy - half, 1, half * 2 + 1, c);
        else c_rect(cx + 11 - i, cy - half, 1, half * 2 + 1, c);
    }
}
static void c_button(int x, int y, int w, int h, const char *label, int hot) {
    c_rect(x, y, w, h, hot ? tc(T_HI) : tc(T_TITLE));
    c_border(x, y, w, h, 2, tc(T_ACC));
    if (label) c_text_center(x, y + (h - 34) / 2 - 2, w, label, hot ? tc(T_HIFG) : tc(T_TFG), 2);
}

static void present_canvas(void) {
    wdt_kick();
    if (!fbmap) return;
    if (!land) { memcpy(fbmap, canvas, sizeof canvas); return; }
    /* landscape (x,y) -> framebuffer (719 - y, x) */
    for (int x = 0; x < 1280; x++) {
        uint16_t *d = fbmap + x * 720 + 719;
        const uint16_t *s = canvas + x;
        for (int y = 0; y < 720; y++) { *d-- = *s; s += 1280; }
    }
}

/* ------------------------------------------------------------------ status bar + controls */
static int ctl_hot = -1;      /* control drawn pressed */
static unsigned ctl_hot_until;

static void draw_status(const char *title) {
    c_rect(0, 0, PW, TOP_H, tc(T_TITLE));
    c_rect(0, TOP_H - 3, PW, 3, tc(T_ACC));
    c_text(24, 10, title, tc(T_TFG), 2);
    time_t t = time(0);
    struct tm tm;
    localtime_r(&t, &tm);
    char clk[8];
    snprintf(clk, sizeof clk, "%02d:%02d", tm.tm_hour, tm.tm_min);
    c_text(PW - 24 - c_width(clk, 2), 10, clk, tc(T_TFG), 2);
    const char *st = g_online ? "IN LINEA" : "OFFLINE";
    int bw = c_width(st, 2) + 28;
    c_rect(PW - 150 - bw, 12, bw, 46, g_online ? RGB565(0x1E, 0x9E, 0x5A) : RGB565(0x80, 0x80, 0x88));
    c_text_center(PW - 150 - bw, 12, bw, st, 0xFFFF, 2);
}

/* Control bar: row 0 = < ^ OK v >, row 1 = OPZIONI | TASTI | INDIETRO. */
enum { CTL_LEFT, CTL_UP, CTL_OK, CTL_DOWN, CTL_RIGHT, CTL_OPT, CTL_PAD, CTL_BACK, CTL_N };
static void ctl_rect(int i, int *x, int *y, int *w, int *h) {
    if (land) {
        if (i < 5) { *w = 140; *h = 118; *x = LCTL_X + i * 150; *y = TOP_H + 24; }
        else { *w = 240; *h = 110; *x = LCTL_X + (i - 5) * 250; *y = TOP_H + 156; }
        return;
    }
    if (i < 5) { *w = 136; *h = 104; *x = 8 + i * 142; *y = BAR_Y + 12; }
    else { *w = 232; *h = 104; *x = 8 + (i - 5) * 238; *y = BAR_Y + 128; }
}
static int in_ctl_area(int x, int y) { (void)x; (void)y; return 0; }
static int in_app_area(int x, int y) {
    return x >= APP_X && x < APP_X + CW * APP_S && y >= APP_Y && y < APP_Y + APP_H;
}
static void draw_pad(void);
static int pad_open;
static void draw_controls(void) {
    if (!pad_open) return;      /* the control bar is gone; only the old pad code is left */
    if (land) {
        c_rect(LCTL_X - 8, TOP_H, PW - LCTL_X + 8, PH - TOP_H, tc(T_BG));
        c_rect(LCTL_X - 8, TOP_H, 3, PH - TOP_H, tc(T_ACC));
    } else {
        c_rect(0, BAR_Y, PW, PH - BAR_Y, tc(T_BG));
        c_rect(0, BAR_Y, PW, 3, tc(T_ACC));
    }
    static const char *lab[CTL_N] = { 0, 0, "OK", 0, 0, "OPZIONI", "TASTI", "INDIETRO" };
    int hot = (ctl_hot >= 0 && (int)(ctl_hot_until - now_ms()) > 0) ? ctl_hot : -1;
    for (int i = 0; i < CTL_N; i++) {
        int x, y, w, h;
        ctl_rect(i, &x, &y, &w, &h);
        c_button(x, y, w, h, lab[i], i == hot);
        uint16_t fg = i == hot ? tc(T_HIFG) : tc(T_TFG);
        if (i == CTL_LEFT) c_arrow(x + w / 2, y + h / 2, 2, fg);
        if (i == CTL_UP) c_arrow(x + w / 2, y + h / 2, 0, fg);
        if (i == CTL_DOWN) c_arrow(x + w / 2, y + h / 2, 1, fg);
        if (i == CTL_RIGHT) c_arrow(x + w / 2, y + h / 2, 3, fg);
    }
    if (land) {
        if (pad_open) draw_pad();
        else {
            c_text(LCTL_X + 10, TOP_H + 310, "X: OK   O: INDIETRO   QUADRATO: OPZIONI", tc(T_TXT), 1);
            c_text(LCTL_X + 10, TOP_H + 340, "SCORRI CON IL DITO SULLA CHAT", tc(T_TXT), 1);
        }
    }
}

static void blit_app(void) {
    c_rect(0, TOP_H, PW, PH - TOP_H, tc(T_DESK));
    for (int y = 0; y < 320; y++) {
        const uint16_t *s = live_fb + y * CW;
        uint16_t *d = canvas + (APP_Y + y * APP_S) * PW + APP_X;
        if (APP_S == 3) for (int x = 0; x < CW; x++) { uint16_t c = s[x]; d[x * 3] = d[x * 3 + 1] = d[x * 3 + 2] = c; }
        else for (int x = 0; x < CW; x++) { uint16_t c = s[x]; d[x * 2] = d[x * 2 + 1] = c; }
        for (int k = 1; k < APP_S; k++) memcpy(d + k * PW, d, (size_t)CW * APP_S * 2);
    }
}

static unsigned last_present;
static int app_dirty;

static int bg_mode;           /* --bg: notification check, no screen or input */
static void compose_and_show(void) {
    if (bg_mode) return;
    draw_status("WHATSAPP");
    blit_app();
    if (pad_open && !land) draw_pad(); else draw_controls();
    present_canvas();
    last_present = now_ms();
    app_dirty = 0;
}

/* ------------------------------------------------------------------ keys */
#define KQ 32
static uint32_t keyq[KQ];
static int kh, kt;
static void key_push(uint32_t k) { if (((kt + 1) % KQ) != kh) { keyq[kt] = k; kt = (kt + 1) % KQ; } }

static struct { int pin; uint32_t key; int idle, held; unsigned repeat; } btn[] = {
    {114, KEY_UP}, {82, KEY_DOWN}, {83, KEY_LEFT}, {81, KEY_RIGHT},
    {167, KEY_OK}, {92, KEY_SOFTR}, {6, KEY_SOFTR}, {168, KEY_SOFTL},
    {5, KEY_HASH}, {11, KEY_OK}, {74, KEY_STAR}, {117, KEY_LEFT}, {118, KEY_RIGHT},
};
static void buttons_init(void) {
    for (unsigned i = 0; i < sizeof btn / sizeof btn[0]; i++)
        btn[i].idle = (btn[i].pin == 74 || btn[i].pin == 117 || btn[i].pin == 118) ? 1 : gpio_raw(btn[i].pin);
}
static int stick[HW_STICK_AXES];

/* Physical buttons -> raw keys (also used by the keyboard and pickers). */
static uint32_t buttons_poll(void) {
    unsigned now = now_ms();
    for (unsigned i = 0; i < sizeof btn / sizeof btn[0]; i++) {
        int down = gpio_raw(btn[i].pin) != btn[i].idle;
        if (!down) { btn[i].held = 0; continue; }
        int rep = btn[i].key >= KEY_UP && btn[i].key <= KEY_RIGHT;
        if (!btn[i].held || (rep && (int)(now - btn[i].repeat) >= 0)) {
            btn[i].repeat = now + (btn[i].held ? 90 : 350);
            btn[i].held = 1;
            return btn[i].key;
        }
    }
    static unsigned axis_rep;
    static uint32_t axis_key;
    if (auxadc_mmio) {
        hw_read_sticks(stick);
        uint32_t a = stick[0] < 70 ? KEY_LEFT : stick[0] > 186 ? KEY_RIGHT :
                     stick[1] < 70 ? KEY_UP : stick[1] > 186 ? KEY_DOWN : 0;
        if (a) {
            if (a != axis_key) { axis_key = a; axis_rep = now + 300; return a; }
            if ((int)(now - axis_rep) >= 0) { axis_rep = now + 120; return a; }
        } else axis_key = 0;
    }
    return 0;
}

/* Touch: finger events with edges. */
static int t_down, t_x, t_y, t_sx, t_sy, t_moved;
static unsigned t_last_poll;
/* Returns 1 on press, 2 on release (t_x/t_y valid), 0 otherwise. */
static int touch_poll(void) {
    unsigned now = now_ms();
    if ((int)(now - t_last_poll) < 12) return 0;
    t_last_poll = now;
    int x, y;
    int d = touch_read(&x, &y);
    if (d) {
        if (x < 0) x = 0;
        if (x >= PW) x = PW - 1;
        if (y < 0) y = 0;
        if (y >= PH) y = PH - 1;
        if (!t_down) { t_down = 1; t_sx = t_x = x; t_sy = t_y = y; t_moved = 0; return 1; }
        t_x = x; t_y = y;
        if (abs(t_x - t_sx) > 30 || abs(t_y - t_sy) > 30) t_moved = 1;
        return 0;
    }
    if (t_down) { t_down = 0; return 2; }
    return 0;
}

static const char pad_keys[12] = { '1','2','3','4','5','6','7','8','9','*','0','#' };
static void pad_rect(int i, int *x, int *y, int *w, int *h) {
    int col = i % 6, row = i / 6;
    if (land) { *x = LCTL_X + col * 124; *y = TOP_H + 290 + row * 110; *w = 118; *h = 102; }
    else { *x = 8 + col * 118; *y = BAR_Y + 12 + row * 116; *w = 112; *h = 106; }
}
static void draw_pad(void) {
    if (!land) {
        c_rect(0, BAR_Y, PW, PH - BAR_Y, tc(T_BG));
        c_rect(0, BAR_Y, PW, 3, tc(T_ACC));
    }
    for (int i = 0; i < 12; i++) {
        int x, y, w, h;
        pad_rect(i, &x, &y, &w, &h);
        char s[2] = { pad_keys[i], 0 };
        c_button(x, y, w, h, s, 0);
    }
}

/* App area tap: the bottom strip holds the client's own soft keys. */
static void app_tap(int x, int y) {
    int ay = (y - APP_Y) / APP_S, ax = (x - APP_X) / APP_S;
    if (ay >= 292) key_push(ax < CW / 3 ? KEY_SOFTL : ax < CW * 2 / 3 ? KEY_OK : KEY_SOFTR);
    else { g_tap_y = ay; key_push(KEY_OK); }
}

static void touch_to_keys(void) {
    int ev = touch_poll();
    if (ev == 1 && in_ctl_area(t_sx, t_sy) && !(pad_open && !land)) {
        for (int i = 0; i < CTL_N; i++) {
            int x, y, w, h;
            ctl_rect(i, &x, &y, &w, &h);
            if (t_sx >= x && t_sx < x + w && t_sy >= y && t_sy < y + h) {
                ctl_hot = i; ctl_hot_until = now_ms() + 160; app_dirty = 1;
            }
        }
    }
    if (ev != 2) return;
    if (in_ctl_area(t_sx, t_sy)) {
        if (pad_open) {
            int hit = -1;
            for (int i = 0; i < 12; i++) {
                int x, y, w, h;
                pad_rect(i, &x, &y, &w, &h);
                if (t_sx >= x && t_sx < x + w && t_sy >= y && t_sy < y + h) hit = i;
            }
            if (hit >= 0) key_push((uint32_t)pad_keys[hit]);
            if (hit >= 0 || !land) { pad_open = 0; app_dirty = 1; return; }
        }
        for (int i = 0; i < CTL_N; i++) {
            int x, y, w, h;
            ctl_rect(i, &x, &y, &w, &h);
            if (t_sx < x || t_sx >= x + w || t_sy < y || t_sy >= y + h) continue;
            static const uint32_t map[CTL_N] = { KEY_LEFT, KEY_UP, KEY_OK, KEY_DOWN, KEY_RIGHT, KEY_SOFTL, 0, KEY_SOFTR };
            if (i == CTL_PAD) { pad_open = !pad_open || !land; app_dirty = 1; }
            else key_push(map[i]);
        }
        return;
    }
    if (in_app_area(t_sx, t_sy)) {
        int dy = t_y - t_sy;
        if (t_moved && abs(dy) > 60 && abs(dy) > abs(t_x - t_sx)) {
            /* swipe: finger up scrolls down, like a phone list */
            int steps = abs(dy) / 90 + 1;
            if (steps > 8) steps = 8;
            for (int i = 0; i < steps; i++) key_push(dy < 0 ? KEY_DOWN : KEY_UP);
        } else if (!t_moved) app_tap(t_sx, t_sy);
    } else if (t_sy < TOP_H && pad_open) { pad_open = 0; app_dirty = 1; }
}

/* ------------------------------------------------------------------ api: screen */
static void f_clear(uint16_t c) { for (int i = 0; i < CW * 320; i++) live_fb[i] = c; }
static void f_rect(int x, int y, int w, int h, uint16_t c) {
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < 320; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < CW; xx++) live_fb[yy * CW + xx] = c;
}
static void f_text(int x, int y, const char *s, uint16_t c, int sc) { se_draw_text(x, y, s, c, sc); }
static void f_present(void) {
    /* The client may redraw many times per second: show at most 30 fps,
     * the rest is picked up by poll_key. */
    if ((int)(now_ms() - last_present) < 33) { app_dirty = 1; return; }
    compose_and_show();
}
static void f_noop(void) {}
static void f_grid(void) { f_clear(RGB565(0xE8, 0xEC, 0xF0)); }
static void f_chrome(const char *t, const char *l, const char *r) {
    f_rect(0, 0, CW, 29, COL_WA_GREEN);
    int tw = se_text_width(t, 2), tx = (CW - tw) / 2;
    se_draw_text(tx < 8 ? 8 : tx, 2, t, 0xFFFF, 2);
    f_rect(0, 294, CW, 26, COL_WA_GREEN);
    se_draw_text(10, 300, l ? l : "", 0xFFFF, 1);
    se_draw_text(CW - 10 - se_text_width(r ? r : "", 1), 300, r ? r : "", 0xFFFF, 1);
}

static uint32_t f_poll_key(void) {
    if (bg_mode) return 0;
    wdt_kick();
    uint32_t b = buttons_poll();
    if (b) key_push(b);
    touch_to_keys();
    if (app_dirty && (int)(now_ms() - last_present) >= 33) compose_and_show();
    else if ((int)(now_ms() - last_present) >= 1000) compose_and_show();   /* clock, online badge */
    if (kh == kt) return 0;
    uint32_t k = keyq[kh];
    kh = (kh + 1) % KQ;
    return k;
}
static uint32_t f_tick(void) { return now_ms(); }
static void f_sleep(uint32_t ms) {
    if (bg_mode) { usleep(ms * 1000u); return; }
    unsigned end = now_ms() + ms;
    while ((int)(end - now_ms()) > 0) {
        wdt_kick();
        uint32_t b = buttons_poll();
        if (b) key_push(b);
        touch_to_keys();
        if (app_dirty && (int)(now_ms() - last_present) >= 33) compose_and_show();
        unsigned left = end - now_ms();
        usleep((left > 15 ? 15 : left) * 1000u);
    }
}
static int f_lang(void) { return 0; }
static int f_bat(uint8_t *p, uint8_t *c) {
    *p = 80; *c = 0;
    char b[16];
    int fd = open("/sys/class/power_supply/battery/capacity", O_RDONLY);
    if (fd >= 0) { ssize_t n = read(fd, b, sizeof b - 1); if (n > 0) { b[n] = 0; *p = (uint8_t)atoi(b); } close(fd); }
    return 0;
}

/* Blocking wait for any key or tap (popups and pickers). */
static uint32_t wait_any(void) {
    for (;;) {
        wdt_kick();
        uint32_t b = buttons_poll();
        if (b) return b;
        int ev = touch_poll();
        if (ev == 2) return KEY_OK;
        usleep(10000);
    }
}

/* Popup in the phone style, over the client screen. */
static void f_popup(const char *t, const char *a, const char *b, int e) {
    if (bg_mode) return;
    draw_status("WHATSAPP");
    blit_app();
    draw_controls();
    int w = land ? 800 : PW - 80, h = 380, x = (PW - w) / 2, y = (PH - h) / 2;
    c_rect(x + 8, y + 10, w, h, RGB565(0x10, 0x10, 0x18));
    c_rect(x, y, w, h, tc(T_BG));
    c_border(x, y, w, h, 3, e ? RGB565(0xE0, 0x40, 0x40) : tc(T_ACC));
    c_rect(x, y, w, 70, e ? RGB565(0xB0, 0x28, 0x28) : tc(T_TITLE));
    c_text_center(x, y + 16, w, t ? t : "", tc(T_TFG), 2);
    if (a && a[0]) c_text_center(x, y + 110, w, a, tc(T_TXT), 2);
    if (b && b[0]) c_text_center(x, y + 170, w, b, tc(T_TXT), 2);
    c_button(x + w / 2 - 110, y + h - 100, 220, 76, "OK", 1);
    present_canvas();
    while (t_down) { touch_poll(); usleep(10000); }
    wait_any();
    app_dirty = 1;
}

/* ------------------------------------------------------------------ api: keyboard */
static const char *kb_rows[2][4] = {
    { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.?" },
    { "1234567890", "@#&-_:;/()", "\"!+=%*<>[]", "\x80\x81\x82\x83\x84\x85,.?" },
};
/* code 0x80.. in the second page: à è é ì ò ù (font codes) */
static const char *kb_utf8[6] = { "\xC3\xA0", "\xC3\xA8", "\xC3\xA9", "\xC3\xAC", "\xC3\xB2", "\xC3\xB9" };
/* third page: emoji (shown with the font's emoji, ui src/emoji_data.h) */
static const uint32_t kb_emoji[40] = {
    0x1F602, 0x1F60A, 0x1F60D, 0x1F618, 0x1F923, 0x1F609, 0x1F60E, 0x1F914, 0x1F622, 0x1F62D,
    0x1F621, 0x1F631, 0x1F634, 0x1F643, 0x1F644, 0x1F970, 0x1F973, 0x1F92A, 0x1F917, 0x1F605,
    0x1F44D, 0x1F44E, 0x1F44F, 0x1F64F, 0x1F44C, 0x270C, 0x1F4AA, 0x1F44B, 0x1F91D, 0x1F64C,
    0x2764, 0x1F494, 0x1F525, 0x1F389, 0x2728, 0x1F4AF, 0x2705, 0x274C, 0x1F381, 0x1F339,
};
#define KB_EMOJI 0x1000
static int utf8_put(uint32_t cp, char *o) {
    if (cp < 0x80) { o[0] = (char)cp; o[1] = 0; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 63)); o[2] = 0; return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | ((cp >> 6) & 63)); o[2] = (char)(0x80 | (cp & 63)); o[3] = 0; return 3; }
    o[0] = (char)(0xF0 | cp >> 18); o[1] = (char)(0x80 | ((cp >> 12) & 63));
    o[2] = (char)(0x80 | ((cp >> 6) & 63)); o[3] = (char)(0x80 | (cp & 63)); o[4] = 0; return 4;
}
enum { KB_SHIFT = -2, KB_BACK = -3, KB_PAGE = -4, KB_SPACE = -5, KB_OK = -6, KB_CANCEL = -7 };

/* key index -> rectangle and value; 4 rows of 10, then the action row */
static int kb_key(int page, int shift, int idx, int *x, int *y, int *w, int *h, char *label) {
    *h = KB_KH - 8;
    if (idx < 40) {
        int r = idx / 10, c = idx % 10;
        *x = (4 + c * 71) * SW / 720; *y = KB_Y + r * KB_KH; *w = 66 * SW / 720;
        if (page == 2) { utf8_put(kb_emoji[idx], label); return KB_EMOJI + idx; }
        unsigned char ch = (unsigned char)kb_rows[page][r][c];
        if (ch >= 0x80) { snprintf(label, 8, "%s", kb_utf8[ch - 0x80]); if (shift) label[1] -= 0x20; }
        else { label[0] = (char)(shift && ch >= 'a' && ch <= 'z' ? ch - 32 : ch); label[1] = 0; }
        return ch;
    }
    static const struct { int x, w, v; const char *l; } act[6] = {
        {4, 100, KB_SHIFT, "MAIUSC"}, {108, 100, KB_PAGE, "?123"}, {212, 250, KB_SPACE, "SPAZIO"},
        {466, 120, KB_BACK, "CANC"}, {590, 126, KB_OK, "INVIO"}, {0, 0, 0, 0},
    };
    int a = idx - 40;
    if (a < 0 || a >= 5) return 0;
    *x = act[a].x * SW / 720; *y = KB_Y + 4 * KB_KH; *w = act[a].w * SW / 720;
    if (act[a].v == KB_PAGE) {
        if (page == 0) snprintf(label, 8, "?123");
        else if (page == 1) utf8_put(0x1F600, label);     /* next: emoji */
        else snprintf(label, 8, "ABC");
    }
    else snprintf(label, 8, "%s", act[a].l);
    return act[a].v;
}
#define KB_KEYS 45

static int utf8_back(const char *s, int len) {
    if (len <= 0) return 0;
    int i = len - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    return i;
}

static void kb_draw(const char *title, const char *buf, int masked, int page, int shift, int sel) {
    draw_status("WHATSAPP");
    c_rect(0, TOP_H, PW, PH - TOP_H, tc(T_BG));
    c_rect(0, TOP_H, PW, 70, tc(T_DESK));
    c_text(24, TOP_H + 16, title, tc(T_TFG), 2);
    c_button(PW - 200, TOP_H + 6, 190, 58, "ANNULLA", 0);
    /* text box with word wrap */
    int bx = 20, by = TOP_H + (land ? 76 : 90), bw = PW - 40, bh = KB_Y - by - 14;
    c_rect(bx, by, bw, bh, RGB565(0xFF, 0xFF, 0xFF));
    c_border(bx, by, bw, bh, 3, tc(T_ACC));
    char shown[1100];
    int n = 0;
    for (const char *p = buf; *p && n < (int)sizeof shown - 4; p++) {
        if (masked) { if (((unsigned char)*p & 0xC0) != 0x80) shown[n++] = '*'; }
        else shown[n++] = *p;
    }
    shown[n] = 0;
    int line_h = 40, maxl = bh / line_h - 1, lines = 0, x = bx + 14, y = by + 10;
    const char *p = shown;
    /* count lines first to keep the end visible */
    {
        int cx = 0, l = 0;
        const char *q = shown;
        while (*q) {
            const char *s = q;
            int code = z1010_map_utf8(&q);
            (void)s;
            int adv = z1010_char_adv(&z1010_font_e20b, code, 2);
            if (cx + adv > bw - 28) { cx = 0; l++; }
            cx += adv;
        }
        lines = l;
    }
    int skip = lines > maxl ? lines - maxl : 0, l = 0, cx = 0;
    while (*p) {
        const char *s = p;
        int code = z1010_map_utf8(&p);
        int adv = z1010_char_adv(&z1010_font_e20b, code, 2);
        if (cx + adv > bw - 28) { cx = 0; l++; }
        if (l >= skip) z1010_draw_char_buf(canvas, PW, PH, &z1010_font_e20b, x + cx, y + (l - skip) * line_h, code, RGB565(0x10, 0x10, 0x10), 2);
        cx += adv;
        (void)s;
    }
    if (l >= skip) c_rect(x + cx + 2, y + (l - skip) * line_h + 2, 4, 34, tc(T_ACC));
    /* keys */
    for (int i = 0; i < KB_KEYS; i++) {
        int kx, ky, kw, kh2; char lab[8];
        int v = kb_key(page, shift, i, &kx, &ky, &kw, &kh2, lab);
        if (!v) continue;
        int hot = i == sel || (v == KB_SHIFT && shift);
        c_rect(kx, ky, kw, kh2, hot ? tc(T_HI) : tc(T_TITLE));
        c_border(kx, ky, kw, kh2, 2, tc(T_ACC));
        int sc = (v < 0) ? 1 : 2;
        c_text_center(kx, ky + (kh2 - (sc == 2 ? 34 : 17)) / 2 - (sc == 2 ? 2 : 0), kw, lab, hot ? tc(T_HIFG) : tc(T_TFG), sc);
    }
    c_text(24, PH - 34 > KB_Y + 5 * KB_KH ? KB_Y + 5 * KB_KH : PH - 30,
           "X: SCRIVI  O: CANCELLA  START: INVIO", tc(T_TXT), 1);
    present_canvas();
}

static int f_text_input_ex(const char *title, char *buf, int cap, int masked, int mode) {
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", buf ? buf : "");
    int len = (int)strlen(tmp);
    int page = (mode == 2 || mode == 3) ? 1 : 0, shift = (mode == 1 && !len), sel = 11;
    int result = -1;
    while (t_down) { touch_poll(); usleep(10000); }
    kb_draw(title ? title : "", tmp, masked, page, shift, sel);
    while (result < 0) {
        wdt_kick();
        int act = 0;           /* key value to apply */
        uint32_t b = buttons_poll();
        if (b == KEY_LEFT) sel = sel % 10 ? sel - 1 : sel + 9;
        else if (b == KEY_RIGHT) sel = (sel < 40) ? (sel % 10 == 9 ? sel - 9 : sel + 1) : (sel == 44 ? 40 : sel + 1);
        else if (b == KEY_UP) sel = sel >= 40 ? 30 + (sel - 40) * 2 : (sel >= 10 ? sel - 10 : sel);
        else if (b == KEY_DOWN) sel = sel >= 30 ? (sel >= 40 ? sel : 40 + (sel % 10) / 2) : sel + 10;
        else if (b == KEY_OK && b) {
            int kx, ky, kw, kh2; char lab[8];
            act = kb_key(page, shift, sel, &kx, &ky, &kw, &kh2, lab);
            if (gpio_raw(11) != btn[9].idle) act = KB_OK;     /* START */
        }
        else if (b == KEY_SOFTR) act = len ? KB_BACK : KB_CANCEL;
        else if (b == KEY_STAR) act = KB_PAGE;
        else if (b == KEY_HASH) act = KB_SHIFT;
        int ev = touch_poll();
        if (ev == 2 && !t_moved) {
            if (t_sy >= TOP_H && t_sy < TOP_H + 70 && t_sx >= PW - 200) act = KB_CANCEL;
            for (int i = 0; i < KB_KEYS; i++) {
                int kx, ky, kw, kh2; char lab[8];
                int v = kb_key(page, shift, i, &kx, &ky, &kw, &kh2, lab);
                if (v && t_sx >= kx && t_sx < kx + kw && t_sy >= ky && t_sy < ky + kh2) { act = v; sel = i; }
            }
        }
        if (b || act) {
            if (act == KB_CANCEL) result = 0;
            else if (act == KB_OK) result = 1;
            else if (act == KB_SHIFT) shift = !shift;
            else if (act == KB_PAGE) page = (page + 1) % 3;
            else if (act == KB_BACK) { len = utf8_back(tmp, len); tmp[len] = 0; }
            else if (act == KB_SPACE) { if (len + 1 < cap && len + 1 < (int)sizeof tmp) { tmp[len++] = ' '; tmp[len] = 0; } }
            else if (act > 0) {
                char add[8] = {0};
                if (act >= KB_EMOJI) utf8_put(kb_emoji[act - KB_EMOJI], add);
                else if (act >= 0x80) { snprintf(add, sizeof add, "%s", kb_utf8[act - 0x80]); if (shift) add[1] -= 0x20; }
                else add[0] = (char)(shift && act >= 'a' && act <= 'z' ? act - 32 : act);
                int al = (int)strlen(add);
                if (len + al < cap && len + al < (int)sizeof tmp) { memcpy(tmp + len, add, (size_t)al + 1); len += al; }
                if (shift && page == 0) shift = 0;
            }
            kb_draw(title ? title : "", tmp, masked, page, shift, sel);
        }
        usleep(8000);
    }
    if (result == 1 && buf) snprintf(buf, (size_t)cap, "%s", tmp);
    app_dirty = 1;
    return result;
}
static int f_input(const char *t, char *b, int c, int numeric) { return f_text_input_ex(t, b, c, 0, numeric ? 2 : 0); }

/* ------------------------------------------------------------------ api: files */
static void host_path(const uint16_t *w, char *out, size_t cap) {
    char a[256];
    int n = 0;
    while (w[n] && n < 255) { a[n] = (char)w[n]; n++; }
    a[n] = 0;
    const char *p = a;
    if (p[0] && p[1] == ':') p += 2;
    /* videos and the download buffer are big: on the memory card, where
     * there is one (/persist is small) */
    int big = n > 4 && (!strcasecmp(a + n - 4, ".MP4") || strstr(a, "WA_MEDIA.TMP"));
    if (big) {
        static const char *const cards[] = { "/mnt/sdcard/PSP", "/mnt/internal/PSP" };
        for (int k = 0; k < 2; k++) {
            if (access(cards[k], F_OK) != 0) continue;
            const char *nm = strrchr(p, '\\');
            snprintf(out, cap, "%.*s/WhatsApp/Media/%s", (int)(strlen(cards[k]) - 4), cards[k], nm ? nm + 1 : p);
            return;
        }
    }
    snprintf(out, cap, "%s/D%s", DATA_DIR, p);
    for (char *q = out; *q; q++) if (*q == '\\') *q = '/';
}
static void mkdirs_for(const char *p) {
    char d[512];
    snprintf(d, sizeof d, "%s", p);
    for (char *q = d + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(d, 0755); *q = '/'; }
}
static uint32_t f_open(const uint16_t *path, uint32_t mode) {
    char p[512];
    host_path(path, p, sizeof p);
    mkdirs_for(p);
    FILE *f = 0;
    if (mode == 0x31u) f = fopen(p, "rb");
    else if (mode == 0x22u) { FILE *t = fopen(p, "rb"); if (t) { fclose(t); f = fopen(p, "wb"); } }
    else if (mode == 0x12u) f = fopen(p, "wb");
    else { f = fopen(p, "r+b"); if (!f) f = fopen(p, "w+b"); }
    return (uint32_t)(uintptr_t)f;
}
static uint32_t f_read(uint32_t h, void *b, uint32_t n, uint32_t *got) { *got = (uint32_t)fread(b, 1, n, (FILE *)(uintptr_t)h); return 0; }
static uint32_t f_write(uint32_t h, const void *b, uint32_t n, uint32_t *w) { *w = (uint32_t)fwrite(b, 1, n, (FILE *)(uintptr_t)h); return 0; }
static void f_close(uint32_t h) { if (h) { FILE *f = (FILE *)(uintptr_t)h; fflush(f); fsync(fileno(f)); fclose(f); } }
static int f_fs_find(const uint16_t *pattern, int index, uint16_t *name, int cap, uint32_t *size) {
    char p[512];
    host_path(pattern, p, sizeof p);
    char *star = strrchr(p, '/');
    if (!star) return 0;
    char ext[16] = "";
    const char *dot = strrchr(star, '.');
    if (dot) snprintf(ext, sizeof ext, "%s", dot);
    *star = 0;
    DIR *d = opendir(p);
    if (!d) return 0;
    struct dirent *e;
    int i = 0;
    while ((e = readdir(d))) {
        const char *ed = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !ed || strcasecmp(ed, ext)) continue;
        if (i++ != index) continue;
        int k = 0;
        for (; e->d_name[k] && k + 1 < cap; k++) name[k] = (uint8_t)e->d_name[k];
        name[k] = 0;
        char fp[768];
        snprintf(fp, sizeof fp, "%s/%s", p, e->d_name);
        struct stat st;
        if (size) *size = stat(fp, &st) == 0 ? (uint32_t)st.st_size : 0;
        closedir(d);
        return 1;
    }
    closedir(d);
    return 0;
}

/* ------------------------------------------------------------------ api: network */
static uint32_t f_pdp(void) { return 1; }
static uint32_t f_resolve(const char *h) {
    struct addrinfo hints, *res = 0;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    if (getaddrinfo(h, 0, &hints, &res) != 0 || !res) return 0;
    uint32_t ip = ((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return ip;
}
static int32_t f_sock(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s >= 0) { int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); }
    return s;
}
static int32_t f_conn(int32_t s, uint32_t ip, uint16_t port) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = ip;
    return connect(s, (struct sockaddr *)&a, sizeof a);
}
static int32_t f_send(int32_t s, const void *b, int32_t l) {
    wdt_kick();
    ssize_t r = send(s, b, (size_t)l, MSG_NOSIGNAL);
    return r < 0 ? -1 : (int32_t)r;
}
static int32_t f_recv(int32_t s, void *b, int32_t l) {
    /* Keep the screen and keys alive while the client waits for data;
     * the wait honours the socket's SO_RCVTIMEO (sock_io_timeout). */
    unsigned start = now_ms(), lim = 0;
    {
        struct timeval tv; socklen_t tl = sizeof tv;
        if (getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, &tl) == 0)
            lim = (unsigned)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
    }
    for (;;) {
        struct pollfd p = { s, POLLIN, 0 };
        int r = poll(&p, 1, 50);
        if (bg_mode) {
            if (r > 0) break;
            if (r < 0 && errno != EINTR) return -1;
            if (lim && now_ms() - start >= lim) return -1;
            continue;
        }
        wdt_kick();
        uint32_t k = buttons_poll();
        if (k) key_push(k);
        touch_to_keys();
        if (app_dirty && (int)(now_ms() - last_present) >= 33) compose_and_show();
        if (r > 0) break;
        if (r < 0 && errno != EINTR) return -1;
        if (lim && now_ms() - start >= lim) return -1;
    }
    ssize_t r = recv(s, b, (size_t)l, 0);
    return r <= 0 ? -1 : (int32_t)r;
}
static void f_sclose(int32_t s) { if (s > 0) close(s); }
static int f_timeout(int32_t s, uint32_t ms) {
    if (s <= 0) return -1;
    struct timeval tv = { ms / 1000u, (ms % 1000u) * 1000u };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    return 0;
}
static int32_t f_udp(void) { return socket(AF_INET, SOCK_DGRAM, 0); }
static int32_t f_sendto(int32_t s, const void *b, int32_t l, uint32_t ip, uint16_t port) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = ip;
    return (int32_t)sendto(s, b, (size_t)l, 0, (struct sockaddr *)&a, sizeof a);
}
static int32_t f_recvfrom(int32_t s, void *b, int32_t l, uint32_t *ip, uint16_t *port) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    ssize_t r = recvfrom(s, b, (size_t)l, 0, (struct sockaddr *)&a, &al);
    if (r > 0) { if (ip) *ip = a.sin_addr.s_addr; if (port) *port = ntohs(a.sin_port); }
    return r <= 0 ? -1 : (int32_t)r;
}

/* ------------------------------------------------------------------ api: misc */
static uint32_t f_unix(void) { return (uint32_t)time(0); }
static int bg_alert;
static void f_bg(uint8_t a, uint8_t b) { (void)a; if (b) bg_alert = 1; }

/* For the launcher (ui/wa_notify.h): unread total, alert flag and the
 * first three chats with unread messages. */
static void write_notify(int alert) {
    FILE *f = fopen(DATA_DIR "/notify.tmp", "w");
    if (!f) return;
    fprintf(f, "%u %d\n", wa_total_unread(), alert);
    int rows = 0;
    for (unsigned i = 0; i < db.chat_cnt && rows < 3; i++) {
        wa_chat_t *ch = wa_chat_at(i);
        if (!ch || !ch->unread) continue;
        char name[25], prev[25];
        snprintf(name, sizeof name, "%s", ch->name[0] ? ch->name : ch->jid);
        snprintf(prev, sizeof prev, "%s", ch->preview);
        for (char *q = name; *q; q++) if (*q == '\t' || *q == '\n') *q = ' ';
        for (char *q = prev; *q; q++) if (*q == '\t' || *q == '\n') *q = ' ';
        fprintf(f, "%u\t%s\t%s\n", ch->unread, name, prev);
        rows++;
    }
    fflush(f); fsync(fileno(f));
    fclose(f);
    rename(DATA_DIR "/notify.tmp", DATA_DIR "/notify.txt");
}
static void f_reg(int e) { (void)e; }
static void f_log(const char *l) {
    FILE *f = fopen(DATA_DIR "/log.txt", "a");
    if (f) { fprintf(f, "%s\n", l); fclose(f); }
}
static int f_minus(void) { return -1; }
static int f_pcm_minus(int16_t *p) { (void)p; return -1; }
static int f_pcm_cminus(const int16_t *p) { (void)p; return -1; }
static void f_vstop(void) {}
static int f_keys_held(uint32_t *codes, int max) {
    int n = 0;
    for (unsigned i = 0; i < sizeof btn / sizeof btn[0] && n < max; i++)
        if (gpio_raw(btn[i].pin) != btn[i].idle) codes[n++] = btn[i].key;
    return n;
}

/* Phone calls go through the phone's own dialer: the client cannot reach
 * the modem while it runs. */
static int f_call(const char *n, const char *name) {
    (void)name;
    char l2[48];
    snprintf(l2, sizeof l2, "%s", n ? n : "");
    f_popup("CHIAMATA", "CHIAMA DAL TELEFONO:", l2, 0);
    return -1;
}

/* --- phonebook: /persist/contacts.bin ("PCNT", count, {name[24], num[20]}) */
typedef struct { char name[24]; char num[20]; } pb_entry_t;
static int pb_digits(const char *s, char *out, int cap) {
    int n = 0;
    for (; *s && n < cap - 1; s++) if (*s >= '0' && *s <= '9') out[n++] = *s;
    out[n] = 0;
    return n;
}
static int pb_same(const char *a, const char *b) {
    char x[32], y[32];
    int nx = pb_digits(a, x, sizeof x), ny = pb_digits(b, y, sizeof y);
    if (nx < 6 || ny < 6) return 0;
    int k = nx < ny ? nx : ny;
    if (k > 9) k = 9;
    return !memcmp(x + nx - k, y + ny - k, (size_t)k);
}
static int f_lookup(const char *phone, char *out, int cap) {
    FILE *f = fopen("/persist/contacts.bin", "rb");
    if (!f) return 0;
    uint32_t magic = 0;
    int32_t cnt = 0;
    int found = 0;
    if (fread(&magic, 4, 1, f) == 1 && fread(&cnt, 4, 1, f) == 1 && magic == 0x50434E54u) {
        pb_entry_t e;
        for (int i = 0; i < cnt && fread(&e, sizeof e, 1, f) == 1; i++) {
            e.name[23] = e.num[19] = 0;
            if (pb_same(e.num, phone)) { snprintf(out, (size_t)cap, "%s", e.name); found = 1; break; }
        }
    }
    fclose(f);
    return found;
}
static int f_cadd(const char *name, const char *phone) {
    FILE *f = fopen("/persist/contacts.bin", "r+b");
    uint32_t magic = 0x50434E54u;
    int32_t cnt = 0;
    if (!f) {
        f = fopen("/persist/contacts.bin", "w+b");
        if (!f) return -1;
        fwrite(&magic, 4, 1, f); fwrite(&cnt, 4, 1, f);
    } else if (fread(&magic, 4, 1, f) != 1 || fread(&cnt, 4, 1, f) != 1 || magic != 0x50434E54u || cnt < 0 || cnt >= 4096) {
        fclose(f);
        return -1;
    }
    pb_entry_t e;
    memset(&e, 0, sizeof e);
    for (int i = 0; i < 23 && name[i]; i++) {
        char c = name[i];
        e.name[i] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : ((unsigned char)c < 128 ? c : '?');
    }
    pb_digits(phone, e.num, sizeof e.num);
    fseek(f, 8 + (long)cnt * (long)sizeof e, SEEK_SET);
    int ok = fwrite(&e, sizeof e, 1, f) == 1;
    cnt++;
    fseek(f, 4, SEEK_SET);
    ok = ok && fwrite(&cnt, 4, 1, f) == 1;
    fflush(f); fsync(fileno(f));
    fclose(f);
    return ok ? 0 : -1;
}

/* ------------------------------------------------------------------ api: audio */
static int pcm_open(unsigned rate) {
    int fd = open("/dev/snd/pcmC0D0p", O_RDWR);
    if (fd < 0) return -1;
    struct snd_pcm_hw_params p;
    memset(&p, 0, sizeof p);
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; k++)
        memset(&p.masks[k], 0xff, sizeof p.masks[k]);
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; k++) {
        p.intervals[k].min = 0; p.intervals[k].max = ~0u;
    }
    p.rmask = ~0u;
#define MASK1(par, v) do { memset(&p.masks[par - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(struct snd_mask)); \
        p.masks[par - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] = 1u << (v); } while (0)
#define IVAL(par, v) do { p.intervals[par - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = (v); \
        p.intervals[par - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = (v); \
        p.intervals[par - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1; } while (0)
    MASK1(SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    MASK1(SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    MASK1(SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    IVAL(SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    IVAL(SNDRV_PCM_HW_PARAM_RATE, rate);
    IVAL(SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 1024);
    IVAL(SNDRV_PCM_HW_PARAM_BUFFER_SIZE, 4096);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &p) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0) < 0) { close(fd); return -1; }
    return fd;
}
static void pcm_write(int fd, const int16_t *pcm, int frames) {
    int off = 0;
    while (off < frames) {
        struct snd_xferi x = { 0, (void *)(pcm + off * 2), (snd_pcm_uframes_t)(frames - off) };
        if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) { ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0); break; }
        if (x.result <= 0) break;
        off += (int)x.result;
    }
}

/* WAV (PCM 16 bit, any rate, mono/stereo) in a child process, resampled to
 * 48 kHz stereo; killed by audio_play_stop. */
static pid_t play_pid;
static void f_play_stop(void *h) {
    (void)h;
    if (play_pid > 0) { kill(play_pid, SIGKILL); waitpid(play_pid, 0, 0); play_pid = 0; }
}
static void play_wav_child(const char *path, unsigned vol) {
    FILE *f = fopen(path, "rb");
    if (!f) _exit(1);
    uint8_t h[12];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) _exit(1);
    unsigned rate = 16000, ch = 1, bits = 16;
    uint32_t data_len = 0;
    for (;;) {
        uint8_t c[8];
        if (fread(c, 1, 8, f) != 8) _exit(1);
        uint32_t n = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t fm[16];
            if (n < 16 || fread(fm, 1, 16, f) != 16) _exit(1);
            ch = fm[2] | fm[3] << 8; rate = fm[4] | fm[5] << 8 | fm[6] << 16 | (uint32_t)fm[7] << 24;
            bits = fm[14] | fm[15] << 8;
            fseek(f, (long)(n - 16 + (n & 1)), SEEK_CUR);
        } else if (!memcmp(c, "data", 4)) { data_len = n; break; }
        else fseek(f, (long)(n + (n & 1)), SEEK_CUR);
    }
    if (bits != 16 || !ch || ch > 2 || !rate) _exit(1);
    int fd = pcm_open(48000);
    if (fd < 0) _exit(1);
    int gain = vol ? (int)(vol > 7 ? 7 : vol) * 256 / 5 : 256;
    int16_t in[2048], out[8192];
    uint64_t pos = 0;   /* output frame position in 1/65536 input frames */
    uint32_t step = (uint32_t)(((uint64_t)rate << 16) / 48000u);
    size_t got;
    uint32_t left = data_len ? data_len : 0xFFFFFFFFu;
    while (left && (got = fread(in, 2 * ch, sizeof in / (2 * ch), f)) > 0) {
        left = left > got * 2 * ch ? left - (uint32_t)(got * 2 * ch) : 0;
        int n = 0;
        while ((pos >> 16) < got && n < 4096) {
            size_t i = (size_t)(pos >> 16);
            int l = in[i * ch], r = in[i * ch + (ch - 1)];
            l = l * gain / 256; r = r * gain / 256;
            out[n * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            out[n * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
            n++;
            pos += step;
        }
        pos -= (uint64_t)got << 16;
        pcm_write(fd, out, n);
    }
    usleep(300000);
    _exit(0);
}
static void *f_play(const uint16_t *path, uint32_t vol) {
    f_play_stop(0);
    char p[512];
    host_path(path, p, sizeof p);
    if (access(p, R_OK) != 0) return 0;
    pid_t pid = fork();
    if (pid == 0) play_wav_child(p, vol);
    if (pid < 0) return 0;
    play_pid = pid;
    return (void *)1;
}
static void *f_rec_start(uint16_t *o, int m) { (void)o; (void)m; return 0; }
static void f_rec_stop(void *h) { (void)h; }

static OpusDecoder *opus_dec;
static int f_opus_begin(void) {
    int e = 0;
    if (opus_dec) opus_decoder_destroy(opus_dec);
    opus_dec = opus_decoder_create(16000, 1, &e);
    return opus_dec ? 0 : -1;
}
static int f_opus_samples(const uint8_t *p, uint32_t n) { return opus_packet_get_nb_samples(p, (opus_int32)n, 16000); }
static int f_opus_decode(const uint8_t *p, uint32_t n, int16_t *o, uint32_t cap) {
    return opus_dec ? opus_decode(opus_dec, p, (opus_int32)n, o, (int)cap, 0) : -1;
}

static OpusEncoder *opus_enc8;
static OpusDecoder *opus_dec8;
static int f_o8_begin(void) {
    int e = 0;
    if (opus_enc8) opus_encoder_destroy(opus_enc8);
    opus_enc8 = opus_encoder_create(8000, 1, OPUS_APPLICATION_VOIP, &e);
    if (opus_enc8) opus_encoder_ctl(opus_enc8, OPUS_SET_BITRATE(16000));
    return opus_enc8 ? 0 : -1;
}
static int f_o8_encode(const int16_t *pcm, int n, uint8_t *out, int cap) { return opus_enc8 ? opus_encode(opus_enc8, pcm, n, out, cap) : -1; }
static int f_o8_decode(const uint8_t *p, int n, int16_t *pcm, int cap) {
    int e;
    if (!opus_dec8) opus_dec8 = opus_decoder_create(8000, 1, &e);
    return opus_dec8 ? opus_decode(opus_dec8, p, n, pcm, cap, 0) : -1;
}

/* Features the phone does not offer to apps yet: microphone stream,
 * speaker stream, VoIP line, ringing screen. */
static int f_mic_start(void) { return -1; }
static int f_mic_read(int16_t *d, int n) { (void)d; (void)n; return 0; }
static void f_mic_stop(void) {}
static uint32_t f_mic_stats(uint32_t *a, uint32_t *b) { if (a) *a = 0; if (b) *b = 0; return 0; }
static int f_spk_start(uint32_t r) { (void)r; return -1; }
static int f_spk_write(const int16_t *s, int n) { (void)s; (void)n; return -1; }
static void f_spk_stop(void) {}
static uint32_t f_spk_stats(uint32_t *a, uint32_t *b) { if (a) *a = 0; if (b) *b = 0; return 0; }
static void f_route(int on) { (void)on; }
static int f_incoming(const char *label, const char *name, const char *number) {
    (void)label; (void)number;
    f_popup("CHIAMATA WHATSAPP", name ? name : "", "RISPONDI DAL TELEFONO PRINCIPALE", 0);
    return 0;
}
static int f_voip_cfg(const z1010_voip_cfg_t *c) { (void)c; return -1; }
static int f_voip_get(z1010_voip_cfg_t *c) { (void)c; return 0; }
static int f_voip_status(char *t, int cap) { if (t && cap) t[0] = 0; return 0; }
static void f_voip_call(const char *n, const char *num) { (void)n; (void)num; }
static void f_notify_settings(void) { f_popup("NOTIFICHE", "SUONERIA E VIBRAZIONE:", "IMPOSTAZIONI > SUONI DEL TELEFONO", 0); }
static int f_midi(uint8_t i, uint8_t v) { (void)i; (void)v; return -1; }
static int f_stop_audio(void) { f_play_stop(0); return 0; }
static int f_vibrate(uint16_t ms) { (void)ms; return 0; }
static void f_tone(uint32_t id, uint32_t ms) { (void)id; (void)ms; }

/* ------------------------------------------------------------------ api: photos */
#define PH_OUT "D:\\Z1010\\WAFOTO.JPG"
static uint16_t *img;          /* decoded picture, RGB565 */
static int img_w, img_h;

/* Fit w x h into max x max keeping the aspect ratio. */
static void fit(int w, int h, int max, int *ow, int *oh) {
    if (w >= h) { *ow = w > max ? max : w; *oh = (int)((long)h * *ow / w); }
    else { *oh = h > max ? max : h; *ow = (int)((long)w * *oh / h); }
    if (*ow < 1) *ow = 1;
    if (*oh < 1) *oh = 1;
}

static int load_bmp(const char *path, int max) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[54];
    int ok = 0;
    if (fread(h, 1, 54, f) == 54 && h[0] == 'B' && h[1] == 'M') {
        uint32_t off = h[10] | h[11] << 8 | h[12] << 16 | (uint32_t)h[13] << 24;
        int32_t w = (int32_t)(h[18] | h[19] << 8 | h[20] << 16 | (uint32_t)h[21] << 24);
        int32_t hh = (int32_t)(h[22] | h[23] << 8 | h[24] << 16 | (uint32_t)h[25] << 24);
        int bpp = h[28] | h[29] << 8;
        int bottom_up = hh > 0;
        if (hh < 0) hh = -hh;
        if (bpp == 24 && w > 0 && hh > 0 && w < 10000 && hh < 10000) {
            int ow, oh;
            fit(w, hh, max, &ow, &oh);
            int row_bytes = (w * 3 + 3) & ~3;
            uint8_t *row = malloc((size_t)row_bytes);
            free(img);
            img = malloc((size_t)ow * oh * 2);
            if (row && img) {
                for (int y = 0; y < oh; y++) {
                    int sy = (int)((long)y * hh / oh);
                    int fy = bottom_up ? hh - 1 - sy : sy;
                    fseek(f, (long)off + (long)fy * row_bytes, SEEK_SET);
                    if (fread(row, 1, (size_t)row_bytes, f) != (size_t)row_bytes) break;
                    for (int x = 0; x < ow; x++) {
                        const uint8_t *px = row + (size_t)((long)x * w / ow) * 3;
                        img[y * ow + x] = RGB565(px[2], px[1], px[0]);
                    }
                }
                img_w = ow; img_h = oh; ok = 1;
            }
            free(row);
        }
    }
    fclose(f);
    return ok;
}

static jmp_buf jpeg_jmp;
static void jpeg_fail(j_common_ptr c) { (void)c; longjmp(jpeg_jmp, 1); }
static int load_jpeg(const char *path, int max) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static struct jpeg_decompress_struct cinfo;
    static struct jpeg_error_mgr jerr;
    static uint8_t *row;
    row = 0;
    cinfo.err = jpeg_std_error(&jerr);
    jerr.error_exit = jpeg_fail;
    if (setjmp(jpeg_jmp)) {            /* corrupt or unsupported file */
        jpeg_destroy_decompress(&cinfo);
        free(row);
        fclose(f);
        return 0;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, f);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) { jpeg_destroy_decompress(&cinfo); fclose(f); return 0; }
    cinfo.out_color_space = JCS_RGB;
    unsigned d = 1;
    while (d < 8 && cinfo.image_width / (d * 2) >= (unsigned)max && cinfo.image_height / (d * 2) >= (unsigned)max) d *= 2;
    cinfo.scale_num = 1; cinfo.scale_denom = d;
    jpeg_start_decompress(&cinfo);
    int w = (int)cinfo.output_width, h = (int)cinfo.output_height, ow, oh;
    fit(w, h, max, &ow, &oh);
    row = malloc((size_t)w * 3);
    free(img);
    img = malloc((size_t)ow * oh * 2);
    int ok = row && img;
    int next = 0;
    while (ok && cinfo.output_scanline < cinfo.output_height) {
        int sy = (int)cinfo.output_scanline;
        JSAMPROW r = row;
        jpeg_read_scanlines(&cinfo, &r, 1);
        while (next < oh && (int)((long)next * h / oh) == sy) {
            for (int x = 0; x < ow; x++) {
                const uint8_t *px = row + (size_t)((long)x * w / ow) * 3;
                img[next * ow + x] = RGB565(px[0], px[1], px[2]);
            }
            next++;
        }
    }
    if (ok) { img_w = ow; img_h = oh; }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    free(row);
    fclose(f);
    return ok;
}

static int load_picture(const char *path, int max) {
    const char *e = strrchr(path, '.');
    if (e && !strcasecmp(e, ".bmp")) return load_bmp(path, max);
    return load_jpeg(path, max);
}

/* img -> JPEG under 240 KB at D:\Z1010\WAFOTO.JPG; returns 1 on success. */
static int save_wa_jpeg(uint16_t *out_path, int max_chars) {
    static uint8_t jbuf[262144];
    static wje_t enc;
    int len = -1;
    for (int q = 82; q >= 40; q -= 10) {
        len = wje_encode(&enc, img, img_w, img_h, q, jbuf, sizeof jbuf);
        if (len > 0 && len < 240000) break;
        len = -1;
    }
    if (len <= 0) return 0;
    uint16_t up[64];
    to_u16(PH_OUT, up, 64);
    char p[512];
    host_path(up, p, sizeof p);
    mkdirs_for(p);
    FILE *f = fopen(p, "wb");
    if (!f) return 0;
    int ok = fwrite(jbuf, 1, (size_t)len, f) == (size_t)len;
    fflush(f); fsync(fileno(f));
    fclose(f);
    if (!ok) return 0;
    to_u16(PH_OUT, out_path, max_chars);
    return 1;
}

static void draw_img(int x, int y, int w, int h) {
    if (!img) return;
    int ow, oh;
    if ((long)img_w * h > (long)img_h * w) { ow = w; oh = (int)((long)img_h * w / img_w); }
    else { oh = h; ow = (int)((long)img_w * h / img_h); }
    int ox = x + (w - ow) / 2, oy = y + (h - oh) / 2;
    for (int j = 0; j < oh; j++) {
        const uint16_t *s = img + (j * img_h / oh) * img_w;
        uint16_t *d = canvas + (oy + j) * PW + ox;
        for (int i = 0; i < ow; i++) d[i] = s[i * img_w / ow];
    }
}

static void pbtn_draw(const char *const *lab, int n, int hot);
static int pbtn_hit(int n);
static void view_rect(int *x, int *y, int *w, int *h);

static void dos_to_host(const char *dos, char *out, size_t cap) {
    uint16_t up[64];
    to_u16(dos, up, 64);
    host_path(up, out, cap);
}
static long host_file_size(const char *dos_path) {
    char p[512];
    struct stat st;
    dos_to_host(dos_path, p, sizeof p);
    return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

/* Videos: /system/bin/psp_video (ffmpeg + GLES, landscape, controls of
 * the phone's own video player). WhatsApp waits and redraws afterwards. */
static int host_play_video(const char *dos_path) {
    char p[512];
    dos_to_host(dos_path, p, sizeof p);
    if (access("/system/bin/psp_video", X_OK) != 0) return -1;
    f_play_stop(0);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        char *const argv[] = { "/system/bin/psp_video", "--video", p, 0 };
        char *const envp[] = {
            "HOME=/persist", "LD_LIBRARY_PATH=/system/lib", "LIBGL_DRIVERS_PATH=/system/lib/dri",
            "GBM_BACKENDS_PATH=/system/lib/gbm", "MESA_SHADER_CACHE_DIR=/persist/apps/ppsspp/shader-cache",
            "SDL_VIDEODRIVER=kmsdrm", "SDL_KMSDRM_SURFACE_FORMAT=RGB565",
            "ALSA_CONFIG_PATH=/system/share/alsa/pspphone.conf", 0 };
        execve(argv[0], argv, envp);
        _exit(127);
    }
    int st = 0;
    while (waitpid(pid, &st, WNOHANG) == 0) { wdt_kick(); usleep(100000); }
    while (t_down) { touch_poll(); usleep(10000); }
    app_dirty = 1;
    return WIFEXITED(st) && WEXITSTATUS(st) == 127 ? -1 : 0;
}

/* Photo viewer: the original JPEG fitted to the screen; a tap zooms (x2,
 * x4), dragging moves the zoomed photo. SALVA copies it to the memory
 * card PICTURE/WhatsApp folder. Returns 0 if it showed the photo. */
static int host_view_jpeg(const char *dos_path) {
    char path[512];
    dos_to_host(dos_path, path, sizeof path);
    if (bg_mode || !load_jpeg(path, 2048)) return -1;
    int vx, vy, vw, vh;
    view_rect(&vx, &vy, &vw, &vh);
    /* fit scale, 16.16 screen pixels per image pixel */
    int64_t fit = (int64_t)img_w * vh > (int64_t)img_h * vw ? ((int64_t)vw << 16) / img_w : ((int64_t)vh << 16) / img_h;
    int zoom = 1, cx = img_w / 2, cy = img_h / 2, dirty = 1, saved = 0;
    int drag_x = 0, drag_y = 0, dcx = 0, dcy = 0;
    while (t_down) { touch_poll(); usleep(10000); }
    for (;;) {
        wdt_kick();
        if (dirty) {
            int64_t sc = fit * zoom;
            int dw = (int)((img_w * sc) >> 16), dh = (int)((img_h * sc) >> 16);
            /* keep the view inside the picture */
            int hw = (int)(((int64_t)vw << 16) / sc) / 2, hh = (int)(((int64_t)vh << 16) / sc) / 2;
            if (dw > vw) { if (cx < hw) cx = hw; if (cx > img_w - hw) cx = img_w - hw; } else cx = img_w / 2;
            if (dh > vh) { if (cy < hh) cy = hh; if (cy > img_h - hh) cy = img_h - hh; } else cy = img_h / 2;
            draw_status(zoom == 1 ? "FOTO" : zoom == 2 ? "FOTO  ZOOM X2" : "FOTO  ZOOM X4");
            c_rect(vx, vy, vw, vh, 0);
            for (int j = 0; j < vh; j++) {
                int64_t iy = cy + (((int64_t)(j - vh / 2) << 16) / sc);
                if (iy < 0 || iy >= img_h) continue;
                const uint16_t *s = img + iy * img_w;
                uint16_t *d = canvas + (vy + j) * PW + vx;
                int64_t ix0 = ((int64_t)cx << 16) - (int64_t)(vw / 2) * (((int64_t)1 << 32) / sc);
                int64_t step = ((int64_t)1 << 32) / sc;
                for (int i = 0; i < vw; i++) {
                    int64_t ix = (ix0 + i * step) >> 16;
                    if (ix >= 0 && ix < img_w) d[i] = s[ix];
                }
            }
            static const char *lab[3] = { "INDIETRO", "ZOOM", "SALVA" };
            static const char *lab_s[3] = { "INDIETRO", "ZOOM", "SALVATA" };
            pbtn_draw(saved ? lab_s : lab, 3, 1);
            present_canvas();
            dirty = 0;
        }
        uint32_t b = buttons_poll();
        int ev = touch_poll();
        if (b == KEY_SOFTR || b == KEY_SOFTL) break;
        if (b == KEY_OK) { zoom = zoom == 4 ? 1 : zoom * 2; dirty = 1; }
        int64_t sc = fit * zoom;
        int stepk = (int)((80LL << 16) / sc);
        if (b == KEY_LEFT) { cx -= stepk; dirty = 1; }
        if (b == KEY_RIGHT) { cx += stepk; dirty = 1; }
        if (b == KEY_UP) { cy -= stepk; dirty = 1; }
        if (b == KEY_DOWN) { cy += stepk; dirty = 1; }
        if (ev == 1) { drag_x = t_sx; drag_y = t_sy; dcx = cx; dcy = cy; }
        if (t_down && t_moved && zoom > 1 && t_sx >= vx && t_sx < vx + vw && t_sy >= vy && t_sy < vy + vh) {
            int ncx = dcx - (int)(((int64_t)(t_x - drag_x) << 16) / sc);
            int ncy = dcy - (int)(((int64_t)(t_y - drag_y) << 16) / sc);
            if (ncx != cx || ncy != cy) { cx = ncx; cy = ncy; dirty = 1; }
        }
        if (ev == 2 && !t_moved) {
            int h = pbtn_hit(3);
            if (h == 0) break;
            if (h == 1 || (h < 0 && t_sy >= vy && t_sy < vy + vh && t_sx >= vx && t_sx < vx + vw)) {
                if (h < 0 && zoom == 1) {   /* zoom on the tapped point */
                    cx += (int)(((int64_t)(t_sx - vx - vw / 2) << 16) / sc);
                    cy += (int)(((int64_t)(t_sy - vy - vh / 2) << 16) / sc);
                }
                zoom = zoom == 4 ? 1 : zoom * 2;
                dirty = 1;
            }
            if (h == 2 && !saved) {
                static const char *const dirs[] = { "/mnt/sdcard/PICTURE", "/mnt/internal/PICTURE" };
                for (int k = 0; k < 2 && !saved; k++) {
                    struct stat st;
                    if (stat(dirs[k], &st) != 0) continue;
                    char dst[256];
                    snprintf(dst, sizeof dst, "%s/WhatsApp", dirs[k]);
                    mkdir(dst, 0755);
                    const char *base = strrchr(path, '/');
                    snprintf(dst, sizeof dst, "%s/WhatsApp/WA_%ld_%s", dirs[k], (long)time(0), base ? base + 1 : "foto.jpg");
                    FILE *in = fopen(path, "rb"), *out = in ? fopen(dst, "wb") : 0;
                    if (in && out) {
                        static char buf[65536];
                        size_t n;
                        while ((n = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, n, out);
                        saved = fclose(out) == 0;
                        out = 0;
                    }
                    if (out) fclose(out);
                    if (in) fclose(in);
                }
                if (!saved) f_popup("FOTO", "NESSUNA SCHEDA DI MEMORIA", "CARTELLA PICTURE NON TROVATA", 1);
                dirty = 1;
            }
        }
        usleep(8000);
    }
    free(img); img = 0;
    app_dirty = 1;
    return 0;
}

/* Buttons of the photo screens: a bar at the bottom in portrait, a column
 * on the right in landscape. n buttons, button `hot` highlighted. */
#define PHOTO_BAR_Y 1032          /* portrait: top of the photo buttons */
#define PB_COL 960                 /* landscape: x of the button column */
static void pbtn_rect(int i, int n, int *x, int *y, int *w, int *h) {
    if (land) { *w = PW - PB_COL - 24; *h = (PH - TOP_H - 24) / n - 12; *x = PB_COL + 12; *y = TOP_H + 12 + i * (*h + 12); }
    else { *w = (PW - 24) / n - 12; *h = 150; *x = 12 + i * (*w + 12); *y = PHOTO_BAR_Y + 50; }
}
static void pbtn_draw(const char *const *lab, int n, int hot) {
    if (land) c_rect(PB_COL, TOP_H, PW - PB_COL, PH - TOP_H, tc(T_BG));
    else c_rect(0, PHOTO_BAR_Y, PW, PH - PHOTO_BAR_Y, tc(T_BG));
    for (int i = 0; i < n; i++) {
        int x, y, w, h;
        pbtn_rect(i, n, &x, &y, &w, &h);
        c_button(x, y, w, h, lab[i], i == hot);
    }
}
static int pbtn_hit(int n) {
    for (int i = 0; i < n; i++) {
        int x, y, w, h;
        pbtn_rect(i, n, &x, &y, &w, &h);
        if (t_sx >= x && t_sx < x + w && t_sy >= y && t_sy < y + h) return i;
    }
    return -1;
}
/* view area for pictures */
static void view_rect(int *x, int *y, int *w, int *h) {
    if (land) { *x = 0; *y = TOP_H; *w = PB_COL; *h = PH - TOP_H; }
    else { *x = 0; *y = TOP_H; *w = PW; *h = BAR_Y - TOP_H; }
}

/* Camera: preview, shutter, front/back. The sensor is landscape: in
 * landscape the frame is shown as it is; in portrait it uses the mapping
 * of the landscape camera app turned by 90 degrees, so the picture is
 * upright when the phone is held upright. */
#define CAM_W 408
#define CH 306
static int camera_take(void) {
    int front = 0;
    int fd = open("/dev/mt6592_cam", O_RDONLY);
    if (fd < 0) { front = 1; fd = open("/dev/mt6592_cam_front", O_RDONLY); }
    if (fd < 0) { f_popup("FOTOCAMERA", "FOTOCAMERA NON DISPONIBILE", "", 1); return 0; }
    static uint16_t frame[CAM_W * CH];
    static uint16_t photo[1632 * 1224];
    int result = 0, vx, vy, vw, vh;
    view_rect(&vx, &vy, &vw, &vh);
    while (t_down) { touch_poll(); usleep(10000); }
    for (;;) {
        wdt_kick();
        ssize_t n = read(fd, frame, sizeof frame);
        draw_status("SCATTA FOTO");
        c_rect(vx, vy, vw, vh, 0);
        if (n == (ssize_t)sizeof frame) {
            for (int py = 0; py < vh; py++) {
                uint16_t *d = canvas + (vy + py) * PW + vx;
                if (land) {
                    const uint16_t *row = frame + (py * CH / vh) * CAM_W;
                    for (int px = 0; px < vw; px++) { int sx = px * CAM_W / vw; d[px] = row[front ? CAM_W - 1 - sx : sx]; }
                } else {
                    int sx = py * CAM_W / vh;
                    if (front) sx = CAM_W - 1 - sx;          /* selfie view: mirrored */
                    for (int px = 0; px < vw; px++) d[px] = frame[((vw - 1 - px) * CH / vw) * CAM_W + sx];
                }
            }
        } else c_text_center(vx, vy + vh / 2, vw, "AVVIO FOTOCAMERA...", 0xFFFF, 2);
        static const char *lab[3] = { "ANNULLA", "SCATTA", "CAMBIA" };
        pbtn_draw(lab, 3, 1);
        present_canvas();
        uint32_t b = buttons_poll();
        int ev = touch_poll(), act = 0;   /* 1 shoot, 2 cancel, 3 switch */
        if (b == KEY_OK) act = 1;
        else if (b == KEY_SOFTR) act = 2;
        else if (b == KEY_HASH || b == KEY_SOFTL) act = 3;
        if (ev == 2) { int h = pbtn_hit(3); act = h == 0 ? 2 : h == 1 ? 1 : h == 2 ? 3 : 0; }
        if (act == 2) break;
        if (act == 3) {
            close(fd);
            front = !front;
            fd = open(front ? "/dev/mt6592_cam_front" : "/dev/mt6592_cam", O_RDONLY);
            if (fd < 0) { front = !front; fd = open(front ? "/dev/mt6592_cam_front" : "/dev/mt6592_cam", O_RDONLY); }
            if (fd < 0) break;
            continue;
        }
        if (act == 1) {
            static const char *busy[1] = { "SCATTO..." };
            pbtn_draw(busy, 1, 1);
            present_canvas();
            int w = 0, h = 0;
            for (int tries = 0; tries < 60; tries++) {
                ssize_t r = read(fd, photo, sizeof photo);
                if (r == 1632L * 1224 * 2) { w = 1632; h = 1224; break; }
                if (r == 1600L * 1200 * 2) { w = 1600; h = 1200; break; }
                usleep(100000);
                wdt_kick();
            }
            if (!w) { f_popup("FOTOCAMERA", "SCATTO NON RIUSCITO", "", 1); continue; }
            /* landscape 640x480 as shot; portrait turned to 480x640 */
            int ow = land ? 640 : 480, oh = land ? 480 : 640;
            free(img);
            img = malloc((size_t)ow * oh * 2);
            if (!img) break;
            for (int y = 0; y < oh; y++)
                for (int x = 0; x < ow; x++) {
                    int sx, sy;
                    if (land) { sx = x * w / ow; sy = y * h / oh; }
                    else { sx = y * w / oh; sy = (ow - 1 - x) * h / ow; }
                    img[y * ow + x] = photo[sy * w + (front ? w - 1 - sx : sx)];
                }
            img_w = ow; img_h = oh;
            /* confirm */
            draw_status("INVIARE LA FOTO?");
            c_rect(vx, vy, vw, vh, 0);
            draw_img(vx, vy, vw, vh);
            static const char *conf[2] = { "RIFAI", "INVIA" };
            pbtn_draw(conf, 2, 1);
            present_canvas();
            int send = -1;
            while (t_down) { touch_poll(); usleep(10000); }
            while (send < 0) {
                wdt_kick();
                uint32_t k = buttons_poll();
                if (k == KEY_OK) send = 1;
                else if (k == KEY_SOFTR) send = 0;
                if (touch_poll() == 2) { int h2 = pbtn_hit(2); if (h2 >= 0) send = h2; }
                usleep(10000);
            }
            if (send) { result = 1; break; }
        }
        usleep(5000);
    }
    close(fd);
    app_dirty = 1;
    return result;
}

/* Gallery: newest first from the photo folders of memory and microSD. */
#define GAL_MAX 300
static char gal_path[GAL_MAX][160];
static time_t gal_time[GAL_MAX];
static int gal_n;
static void gal_scan_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && gal_n < GAL_MAX) {
        const char *x = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !x || (strcasecmp(x, ".jpg") && strcasecmp(x, ".jpeg") && strcasecmp(x, ".bmp"))) continue;
        snprintf(gal_path[gal_n], sizeof gal_path[0], "%s/%s", dir, e->d_name);
        struct stat st;
        gal_time[gal_n] = stat(gal_path[gal_n], &st) == 0 ? st.st_mtime : 0;
        gal_n++;
    }
    closedir(d);
}
static void gal_scan(void) {
    static const char *dirs[] = {
        "/mnt/internal/PICTURE", "/mnt/internal/DCIM", "/mnt/internal/DCIM/Camera",
        "/mnt/internal/media/0/PICTURE", "/mnt/internal/media/0/Pictures", "/mnt/internal/media/0/DCIM/Camera",
        "/mnt/sdcard/PICTURE", "/mnt/sdcard/DCIM", "/mnt/sdcard/DCIM/Camera", "/mnt/sdcard/Pictures",
        DATA_DIR "/D/Z1010",
    };
    gal_n = 0;
    for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) gal_scan_dir(dirs[i]);
    for (int i = 1; i < gal_n; i++)                  /* insertion sort, newest first */
        for (int j = i; j > 0 && gal_time[j] > gal_time[j - 1]; j--) {
            char t[160]; time_t tt = gal_time[j];
            memcpy(t, gal_path[j], sizeof t); memcpy(gal_path[j], gal_path[j - 1], sizeof t); memcpy(gal_path[j - 1], t, sizeof t);
            gal_time[j] = gal_time[j - 1]; gal_time[j - 1] = tt;
        }
}
static int gallery_pick(void) {
    gal_scan();
    if (!gal_n) { f_popup("GALLERIA", "NESSUNA FOTO TROVATA", "CARTELLE PICTURE E DCIM", 1); return 0; }
    int sel = 0, top = 0, loaded = -1, result = 0;
    /* picture area, list area */
    int ix = 0, iy = TOP_H, iw = PW, ih = 560;
    int lx = 0, ly = TOP_H + 570, lw = PW, rh = 70, vis = 6;
    if (land) { iw = 700; ih = PH - TOP_H; lx = 708; ly = TOP_H + 8; lw = PW - 708; rh = 64; vis = 7; }
    int bh = 96, by = PH - bh - 8;
    while (t_down) { touch_poll(); usleep(10000); }
    for (;;) {
        wdt_kick();
        if (loaded != sel) {
            draw_status("GALLERIA");
            c_rect(ix, iy, iw, ih, 0);
            c_text_center(ix, iy + ih / 2 - 20, iw, "CARICAMENTO...", 0xFFFF, 2);
            present_canvas();
            if (!load_picture(gal_path[sel], 640)) { free(img); img = 0; }
            loaded = sel;
        }
        draw_status("GALLERIA");
        c_rect(ix, iy, iw, ih, 0);
        if (img) draw_img(ix, iy + 4, iw, ih - 8);
        else c_text_center(ix, iy + ih / 2 - 20, iw, "FORMATO NON LEGGIBILE", 0xFFFF, 2);
        c_rect(lx, land ? TOP_H : iy + ih, lw, PH - (land ? TOP_H : iy + ih), tc(T_BG));
        if (sel < top) top = sel;
        if (sel >= top + vis) top = sel - vis + 1;
        for (int r = 0; r < vis && top + r < gal_n; r++) {
            int i = top + r;
            const char *nm = strrchr(gal_path[i], '/');
            nm = nm ? nm + 1 : gal_path[i];
            char shortn[22];
            snprintf(shortn, sizeof shortn, "%s", nm);
            c_rect(lx + 8, ly + r * rh, lw - 16, rh - 6, i == sel ? tc(T_HI) : tc(T_TITLE));
            c_text(lx + 22, ly + r * rh + (rh - 40) / 2, shortn, i == sel ? tc(T_HIFG) : tc(T_TFG), 2);
        }
        int bw = (lw - 24) / 2;
        c_button(lx + 8, by, bw, bh, "ANNULLA", 0);
        c_button(lx + 16 + bw, by, bw, bh, "INVIA", 1);
        present_canvas();
        uint32_t b = buttons_poll();
        int ev = touch_poll();
        if (b == KEY_UP && sel > 0) sel--;
        else if (b == KEY_DOWN && sel + 1 < gal_n) sel++;
        else if (b == KEY_SOFTR) break;
        else if (b == KEY_OK && img) { result = 1; break; }
        if (ev == 2 && !t_moved) {
            if (t_sy >= by && t_sx >= lx) {
                if (t_sx >= lx + 16 + bw) { if (img) { result = 1; break; } }
                else break;
            } else if (t_sx >= lx && t_sy >= ly && t_sy < ly + vis * rh) {
                int r = (t_sy - ly) / rh;
                if (top + r < gal_n) sel = top + r;
            }
        } else if (ev == 2 && t_moved) {
            int dy = t_y - t_sy;
            int steps = abs(dy) / rh;
            sel += dy < 0 ? steps : -steps;
            if (sel < 0) sel = 0;
            if (sel >= gal_n) sel = gal_n - 1;
        }
        usleep(8000);
    }
    app_dirty = 1;
    return result;
}

static int f_pick(int mode, uint16_t *out, int max) {
    int ok = mode == 1 ? camera_take() : gallery_pick();
    if (!ok || !img) return 0;
    if (img_w > 640 || img_h > 640) {      /* gallery pictures are already fitted */
        int ow, oh;
        fit(img_w, img_h, 640, &ow, &oh);
        uint16_t *s = malloc((size_t)ow * oh * 2);
        if (!s) return 0;
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++) s[y * ow + x] = img[(y * img_h / oh) * img_w + x * img_w / ow];
        free(img); img = s; img_w = ow; img_h = oh;
    }
    draw_status("WHATSAPP");
    c_rect(0, TOP_H, PW, PH - TOP_H, tc(T_BG));
    c_text_center(0, 600, PW, "PREPARAZIONE FOTO...", tc(T_TFG), 2);
    present_canvas();
    return save_wa_jpeg(out, max);
}

/* ------------------------------------------------------------------ main */
static z1010_api_t api;

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    bg_mode = argc > 1 && !strcmp(argv[1], "--bg");
    if (!getenv("TZ")) setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);   /* the launcher clock is Italian time */
    tzset();
    mkdir("/persist/apps", 0755);
    mkdir(DATA_DIR, 0755);
    mkdir(DATA_DIR "/D", 0755);
    mkdir(DATA_DIR "/D/Z1010", 0755);
    if (!bg_mode) {
        theme_load();
        layout();
        hw_init();
        buttons_init();
        if (auxadc_mmio) hw_read_sticks(stick);
    }
    api.abi_version = 16; api.screen_w = (uint16_t)CW; api.screen_h = 320; api.fb = live_fb; api.sub_fb = 0;
    api.clear = f_clear; api.rect = f_rect; api.draw_text = f_text; api.draw_chrome = f_chrome;
    api.draw_grid_bg = f_grid; api.popup_message = f_popup; api.present = f_present; api.present_sub = f_noop;
    api.poll_key = f_poll_key; api.get_tick = f_tick; api.sleep_ms = f_sleep; api.get_lang = f_lang; api.get_battery = f_bat;
    api.fs_open = f_open; api.fs_read = f_read; api.fs_write = f_write; api.fs_close = f_close;
    api.net_ensure_pdp = f_pdp; api.net_resolve_ipv4 = f_resolve; api.sock_open_tcp = f_sock;
    api.sock_connect_ipv4 = f_conn; api.sock_send = f_send; api.sock_recv = f_recv; api.sock_close = f_sclose;
    api.text_input = f_input; api.text_input_ex = f_text_input_ex;
    api.get_unix_time = f_unix; api.set_bg_notify = f_bg; api.register_bg_service = f_reg;
    api.sock_io_timeout = f_timeout; api.contact_lookup = f_lookup; api.contact_add = f_cadd;
    api.make_call = f_call; api.debug_log = f_log;
    api.sock_open_udp = f_udp; api.sock_sendto_ipv4 = f_sendto; api.sock_recvfrom_ipv4 = f_recvfrom;
    api.opus_begin = f_opus_begin; api.opus_packet_samples = f_opus_samples; api.opus_decode_packet = f_opus_decode;
    api.audio_play_start = f_play; api.audio_play_stop = f_play_stop;
    api.audio_rec_start = f_rec_start; api.audio_rec_stop = f_rec_stop;
    api.pick_photo = f_pick;
    api.keys_held = f_keys_held; api.fs_find = f_fs_find;
    api.volte_start = f_minus; api.volte_read_pcm = f_pcm_minus; api.volte_write_pcm = f_pcm_cminus; api.volte_stop = f_vstop;
    api.opus_8k_begin = f_o8_begin; api.opus_8k_encode = f_o8_encode; api.opus_8k_decode = f_o8_decode;
    api.mic_pcm_start = f_mic_start; api.mic_pcm_read = f_mic_read; api.mic_pcm_stop = f_mic_stop; api.mic_pcm_stats = f_mic_stats;
    api.spk_pcm_start = f_spk_start; api.spk_pcm_write = f_spk_write; api.spk_pcm_stop = f_spk_stop; api.spk_pcm_stats = f_spk_stats;
    api.audio_route_speaker = f_route; api.app_incoming_call = f_incoming;
    api.voip_configure = f_voip_cfg; api.voip_get_config = f_voip_get; api.voip_status = f_voip_status; api.voip_call = f_voip_call;
    api.notify_settings = f_notify_settings;
    api.play_midi = f_midi; api.stop_audio = f_stop_audio; api.vibrate = f_vibrate; api.play_tone = f_tone;
    api.opened_from_notice = 0; api.is_bg_poll = (uint8_t)bg_mode;
    f_clear(RGB565(0xE8, 0xEC, 0xF0));
    compose_and_show();
    zap_main(&api);
    f_play_stop(0);
    if (wa.sess.paired) write_notify(bg_mode && bg_alert);
    if (bg_mode) fprintf(stderr, "wa bg: paired=%d unread=%u alert=%d err=%s\n",
                         wa.sess.paired, wa_total_unread(), bg_alert, wa.last_err);
    return 0;
}
