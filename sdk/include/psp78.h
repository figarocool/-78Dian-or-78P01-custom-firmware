/*
 * psp78.h - Native C SDK for MUCH Snail 78P01 (Linux 6.18.37, ARMv7 Cortex-A7)
 * Zero-dependency single-header SDK for building native EBOOT.PBPX apps/games.
 *
 * Landscape resolution: 1280x720 RGB565 (auto-rotated to physical 720x1280 /dev/fb0)
 */
#ifndef PSP78_SDK_H
#define PSP78_SDK_H

#include <stdint.h>

#define PSP78_PW 720
#define PSP78_PH 1280
#define PSP78_W  1280
#define PSP78_H  720
#define PSP78_FB_BYTES (PSP78_PW * PSP78_PH * 2)

#define PSP78_LEFT     (1u << 0)
#define PSP78_RIGHT    (1u << 1)
#define PSP78_UP       (1u << 2)
#define PSP78_DOWN     (1u << 3)
#define PSP78_CROSS    (1u << 4)
#define PSP78_CIRCLE   (1u << 5)
#define PSP78_TRIANGLE (1u << 6)

static inline long psp78_sc1(long n, long a) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7) : "memory");
    return r0;
}
static inline long psp78_sc3(long n, long a, long b, long c) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}
static inline long psp78_sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory");
    return r0;
}

static uint16_t psp78_bb[PSP78_PW * PSP78_PH];
static int psp78_fbfd = -1;
static uint16_t *psp78_fbmap = (uint16_t *)0;
static volatile uint8_t *psp78_gpio = (volatile uint8_t *)0;
static volatile uint32_t *psp78_wdt = (volatile uint32_t *)0;

static inline uint16_t psp78_rgb(int r, int g, int b) {
    return (uint16_t)((((r & 255) >> 3) << 11) | (((g & 255) >> 2) << 5) | ((b & 255) >> 3));
}

static inline void psp78_px(int x, int y, uint16_t c) {
    if ((unsigned)x >= PSP78_W || (unsigned)y >= PSP78_H) return;
    psp78_bb[(PSP78_PW - 1 - y) + x * PSP78_PW] = c;
}

static inline void psp78_clear(uint16_t c) {
    uint32_t cc = ((uint32_t)c << 16) | c;
    uint32_t *p = (uint32_t *)psp78_bb;
    for (int i = 0; i < (PSP78_PW * PSP78_PH) / 2; i++) p[i] = cc;
}

static inline void psp78_rect(int x, int y, int w, int h, uint16_t c) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            psp78_px(x + i, y + j, c);
}

static inline void psp78_sleep_ms(int ms) {
    long ts[2] = { ms / 1000, (ms % 1000) * 1000000L };
    psp78_sc3(162, (long)ts, 0, 0);
}

static inline void psp78_exit(int code) {
    psp78_sc1(248, code); /* __NR_exit_group = 248 */
    for (;;) {}
}

static inline void psp78_init(void) {
    psp78_fbfd = (int)psp78_sc3(5, (long)"/dev/fb0", 2, 0);
    if (psp78_fbfd >= 0) {
        long a = psp78_sc6(192, 0, PSP78_FB_BYTES, 3, 1, psp78_fbfd, 0);
        if (!(a < 0 && a > -4096)) psp78_fbmap = (uint16_t *)a;
    }
    int mfd = (int)psp78_sc3(5, (long)"/dev/mem", 2, 0);
    if (mfd >= 0) {
        long g = psp78_sc6(192, 0, 4096, 1, 1, mfd, 0x10005);
        if (!(g < 0 && g > -4096)) psp78_gpio = (volatile uint8_t *)g;
        long w = psp78_sc6(192, 0, 4096, 3, 1, mfd, 0x10007);
        if (!(w < 0 && w > -4096)) psp78_wdt = (volatile uint32_t *)w;
    }
}

static inline void psp78_present(void) {
    if (psp78_wdt) { psp78_wdt[0] = 0x22000000u; psp78_wdt[2] = 0x1971u; }
    uint32_t *s = (uint32_t *)psp78_bb;
    if (psp78_fbmap) {
        uint32_t *d = (uint32_t *)psp78_fbmap;
        for (int i = 0; i < (PSP78_PW * PSP78_PH) / 2; i++) d[i] = s[i];
    } else if (psp78_fbfd >= 0) {
        psp78_sc3(19, psp78_fbfd, 0, 0);
        const char *p = (const char *)psp78_bb;
        long rem = PSP78_FB_BYTES;
        while (rem > 0) {
            long w = psp78_sc3(4, psp78_fbfd, (long)p, rem);
            if (w <= 0) break;
            p += w; rem -= w;
        }
    }
}

static inline int psp78_pin_low(int pin) {
    if (!psp78_gpio) return 0;
    uint32_t off = 0x500 + ((pin >> 4) << 4);
    uint32_t val = *(volatile uint32_t *)(psp78_gpio + off);
    return ((val >> (pin & 15)) & 1) == 0;
}

static inline uint32_t psp78_buttons(void) {
    uint32_t b = 0;
    if (psp78_pin_low(83))  b |= PSP78_LEFT;
    if (psp78_pin_low(81))  b |= PSP78_RIGHT;
    if (psp78_pin_low(168)) b |= PSP78_UP;
    if (psp78_pin_low(82))  b |= PSP78_DOWN;
    if (psp78_pin_low(167)) b |= PSP78_CROSS;
    if (psp78_pin_low(92))  b |= PSP78_CIRCLE;
    if (psp78_pin_low(5))   b |= PSP78_TRIANGLE;
    return b;
}

/* ---- Camera (/dev/mt6592_cam rear OV8858, /dev/mt6592_cam_front GC2235) ----
 * The driver does exposure, white balance and colour itself and hands out
 * ready RGB565 frames:
 *   - preview: 408x306, about 10-12 frames per second (video calls,
 *     viewfinders);
 *   - photo: one full frame, 1632x1224 rear or 1600x1200 front.
 * Only one camera can be open at a time, by one program. */
#define PSP78_CAM_BACK      0
#define PSP78_CAM_FRONT     1
#define PSP78_CAM_W         408
#define PSP78_CAM_H         306
#define PSP78_CAM_FRAME_BYTES (PSP78_CAM_W * PSP78_CAM_H * 2)
#define PSP78_CAM_PHOTO_MAX (1632 * 1224 * 2)

/* Returns a file descriptor, or a negative errno (-16 EBUSY: already in use). */
static inline int psp78_cam_open(int which) {
    return (int)psp78_sc3(5, (long)(which == PSP78_CAM_FRONT ?
                          "/dev/mt6592_cam_front" : "/dev/mt6592_cam"), 0, 0);
}

static inline void psp78_cam_close(int fd) {
    if (fd >= 0) psp78_sc1(6, fd);
}

/* Fills frame[PSP78_CAM_W * PSP78_CAM_H]. Returns 1 for a frame, 0 while
 * the sensor is still starting (about the first second), < 0 on error. */
static inline int psp78_cam_read(int fd, uint16_t *frame) {
    long n = psp78_sc3(3, fd, (long)frame, PSP78_CAM_FRAME_BYTES);
    if (n == PSP78_CAM_FRAME_BYTES) return 1;
    if (n == -11) return 0; /* EAGAIN */
    return n < 0 ? (int)n : -5;
}

/* Full-resolution photo into buf (PSP78_CAM_PHOTO_MAX bytes). Sets *w and
 * *h; returns 1 on success, 0 if not ready yet, < 0 on error. */
static inline int psp78_cam_photo(int fd, uint16_t *buf, int *w, int *h) {
    long n = psp78_sc3(3, fd, (long)buf, PSP78_CAM_PHOTO_MAX);
    if (n == -11) return 0;
    if (n == 1632L * 1224 * 2) { *w = 1632; *h = 1224; return 1; }
    if (n == 1600L * 1200 * 2) { *w = 1600; *h = 1200; return 1; }
    return n < 0 ? (int)n : -5;
}

/* Draws a preview frame scaled into the w x h screen rectangle at x,y.
 * mirror = 1 flips it horizontally (natural for the front camera). */
static inline void psp78_cam_draw(const uint16_t *frame, int x, int y, int w, int h, int mirror) {
    for (int j = 0; j < h; j++) {
        const uint16_t *row = frame + (j * PSP78_CAM_H / h) * PSP78_CAM_W;
        for (int i = 0; i < w; i++) {
            int sx = i * PSP78_CAM_W / w;
            psp78_px(x + i, y + j, row[mirror ? PSP78_CAM_W - 1 - sx : sx]);
        }
    }
}

/* Rear LED: 0 off, 1 torch. */
static inline void psp78_cam_torch(int on) {
    int fd = (int)psp78_sc3(5, (long)"/sys/class/misc/mt6592_flash/torch", 1, 0);
    if (fd < 0) return;
    psp78_sc3(4, fd, (long)(on ? "1\n" : "0\n"), 2);
    psp78_sc1(6, fd);
}

#endif
