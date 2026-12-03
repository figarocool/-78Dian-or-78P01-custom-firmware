/* gpiodump - all MT6592 GPIOs in the stock /sys mtgpio "pin" format:
 * "N:MODE PULLSEL DIN DOUT PULLEN DIR IES" (IES printed as 1). */
#include <stdint.h>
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
static char buf[200 * 16]; static int n;
static void put(char c) { buf[n++] = c; }
static void dec(int v) { char t[8]; int i = 0; do t[i++] = '0' + v % 10; while (v /= 10); while (i) put(t[--i]); }
void _start(void) {
    int fd = sc3(5, (long)"/dev/mem", 2 | 0x101000, 0);
    long a = sc6(192, 0, 4096, 1, 1, fd, 0x10005);
    if (fd < 0 || (a < 0 && a > -4096)) sc3(1, 1, 0, 0);
    volatile uint32_t *g = (volatile uint32_t *)a;
    for (int p = 0; p < 200; p++) {
        unsigned bank = (p >> 4) * 4, bit = p & 15;   /* VAL_REGS stride 0x10 = 4 words */
        int mode = (g[(0x600 + (p / 5) * 0x10) / 4] >> ((p % 5) * 3)) & 7;
        if (p < 10) put(' '); if (p < 100) put(' ');
        dec(p); put(':');
        dec(mode);
        dec((g[0x200/4 + bank] >> bit) & 1);
        dec((g[0x500/4 + bank] >> bit) & 1);
        dec((g[0x400/4 + bank] >> bit) & 1);
        dec((g[0x100/4 + bank] >> bit) & 1);
        dec((g[0x000/4 + bank] >> bit) & 1);
        put('1'); put('\n');
    }
    sc3(4, 1, (long)buf, n);
    sc3(1, 0, 0, 0);
}
