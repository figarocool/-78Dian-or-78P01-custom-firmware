/* chgprobe - read-only snapshot of the 78P01 charging path, run over the USB
 * debug shell. Same register access as the UI (ui/xmb_fb.c, ui/mt6592_hw.h):
 * FAN5405 on I2C1 (0x6A), GPIO19 (charger enable), MT6322 CHR_CON0 and the
 * battery voltage/temperature via AUXADC. Build: tools/phone/build.sh */
#include <stdint.h>

static inline long sc1(long n, long a) {
    register long r7 __asm__("r7") = n; register long r0 __asm__("r0") = a;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7) : "memory"); return r0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long r7 __asm__("r7") = n; register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b; register long r2 __asm__("r2") = c;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long r7 __asm__("r7") = n; register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b; register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d; register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory");
    return r0;
}
static void out(const char *s) { int n = 0; while (s[n]) n++; sc3(4, 1, (long)s, n); }
static void hex(unsigned v, int digits) {
    char b[12]; for (int i = digits - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
    b[digits] = 0; out(b);
}
static void dec(int v) {
    char b[12]; int i = 11; b[i] = 0; int neg = v < 0; if (neg) v = -v;
    do { b[--i] = '0' + v % 10; v /= 10; } while (v); if (neg) b[--i] = '-'; out(b + i);
}
static void sleep_ms(int ms) { long ts[2] = { ms / 1000, (ms % 1000) * 1000000L }; sc3(162, (long)ts, 0, 0); }

static volatile uint32_t *map(int fd, unsigned page) {
    long a = sc6(192, 0, 4096, 3, 1, fd, page);
    return (a < 0 && a > -4096) ? 0 : (volatile uint32_t *)a;
}

static int i2c_write(volatile uint32_t *b, uint8_t addr, const uint8_t *buf, int len) {
    b[0x50/4] = 1; b[0x38/4] = 1; b[0x08/4] = 0; b[0x0C/4] = 0xFF; b[0x40/4] = 0;
    b[0x20/4] = 0x1020; b[0x10/4] = 0x0028; b[0x04/4] = addr << 1;
    b[0x14/4] = len; b[0x18/4] = 1; b[0x1C/4] = 2;
    for (int i = 0; i < len; i++) b[0] = buf[i];
    b[0x24/4] = 1;
    for (int t = 0; t < 25000; t++) { uint32_t st = b[0x0C/4]; if (st & 3) { b[0x0C/4] = 0xFF; return (st & 2) ? -6 : 0; } }
    return -110;
}
static int i2c_read(volatile uint32_t *b, uint8_t addr, uint8_t reg, uint8_t *v) {
    int r = i2c_write(b, addr, &reg, 1); if (r < 0) return r;
    b[0x50/4] = 1; b[0x38/4] = 1; b[0x08/4] = 0; b[0x0C/4] = 0xFF; b[0x40/4] = 0;
    b[0x20/4] = 0x1020; b[0x10/4] = 0x0028; b[0x04/4] = (addr << 1) | 1;
    b[0x14/4] = 1; b[0x18/4] = 1; b[0x1C/4] = 2; b[0x24/4] = 1;
    for (int t = 0; t < 25000; t++) { uint32_t st = b[0x0C/4]; if (st & 3) { b[0x0C/4] = 0xFF; if (st & 2) return -6; *v = b[0] & 0xff; return 0; } }
    return -110;
}

static int pw_wait(volatile uint32_t *pw, unsigned st) {
    for (int t = 0; t < 10000; t++) if (((pw[0xa0/4] >> 16) & 7) == st) return 1; return 0;
}
static int pmic_read(volatile uint32_t *pw, uint16_t reg, uint16_t *v) {
    if (!pw_wait(pw, 0)) return 0;
    pw[0x9c/4] = ((uint32_t)reg >> 1) << 16;
    if (!pw_wait(pw, 6)) return 0;
    *v = pw[0xa0/4]; pw[0xa4/4] = 1; return 1;
}
static void pmic_write(volatile uint32_t *pw, uint16_t reg, uint16_t val) {
    if (!pw_wait(pw, 0)) return;
    pw[0x9c/4] = (1u << 31) | (((uint32_t)reg >> 1) << 16) | val;
    pw_wait(pw, 0);
}
static void pmic_rmw(volatile uint32_t *pw, uint16_t reg, uint16_t val, uint16_t mask) {
    uint16_t c; if (!pmic_read(pw, reg, &c)) return; pmic_write(pw, reg, (c & ~mask) | (val & mask));
}
/* hw_read_battery_adc() from ui/mt6592_hw.h */
static int adc(volatile uint32_t *pw, unsigned ch, uint16_t reg, int scale) {
    uint16_t rq = 1u << ch;
    pmic_rmw(pw, 0x0758, 1u << 4, 1u << 4);
    pmic_rmw(pw, 0x076E, 0, rq);
    pmic_rmw(pw, 0x076E, rq, rq);
    for (int i = 0; i < 20; i++) { uint16_t v; sleep_ms(1); if (!pmic_read(pw, reg, &v)) return -1;
        if (v & 0x8000) return ((v & 0x7fff) * scale) / 32768; }
    return -1;
}

void _start(void) {
    int fd = sc3(5, (long)"/dev/mem", 2 | 0x101000 /* O_RDWR|O_SYNC */, 0);
    if (fd < 0) { out("no /dev/mem\n"); sc1(1, 1); }
    volatile uint32_t *i2c1 = map(fd, 0x11008), *gpio = map(fd, 0x10005), *pw = map(fd, 0x1000d);
    out("FAN5405:");
    for (int r = 0; r <= 6; r++) {
        uint8_t v = 0; int e = i2c1 ? i2c_read(i2c1, 0x6A, r, &v) : -19;
        out(" "); hex(r, 1); out("="); if (e) { out("E"); dec(-e); } else hex(v, 2);
    }
    out("\n");
    if (gpio) {
        out("GPIO19: mode="); dec((gpio[0x630/4] >> 12) & 7);
        out(" dir="); dec((gpio[0x010/4] >> 3) & 1);
        out(" dout="); dec((gpio[0x410/4] >> 3) & 1);
        out(" din="); dec((gpio[0x510/4] >> 3) & 1); out("\n");
    }
    if (pw) {
        uint16_t c0 = 0; pmic_read(pw, 0x0000, &c0);
        out("PMIC CHR_CON0=0x"); hex(c0, 4); out("\n");
        int vb = adc(pw, 7, 0x0714, 7200), vi = adc(pw, 6, 0x0716, 7200);
        int vc = adc(pw, 4, 0x0718, 1800);
        out("VBAT mV="); dec(vb); out(" ISENSE mV="); dec(vi);
        out(" BATON mV="); dec(adc(pw, 5, 0x071a, 1800));
        /* stock: Vcharger = VCDT * (R_CHARGER_1 + R_CHARGER_2) / R_CHARGER_2 = 330k/39k */
        out(" VCHARGER mV="); dec(vc < 0 ? vc : vc * 369 / 39);
        /* current into the battery across the 68 mOhm sense resistor */
        out(" IBAT mA="); dec(vb < 0 || vi < 0 ? -1 : (vi - vb) * 1000 / 68); out("\n");
    }
    sc1(1, 0);
}
