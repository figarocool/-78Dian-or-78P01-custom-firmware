/* pmicrw - read/write MT6322 registers through PMIC_WRAP (WACS2), as the UI.
 *   pmicrw 506 504 52c          read
 *   pmicrw 506=4000/4000        write value/mask (read-modify-write) */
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
static void out(const char *s) { int n = 0; while (s[n]) n++; sc3(4, 1, (long)s, n); }
static void hex(unsigned v, int d) { char b[12]; for (int i = d - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; } b[d] = 0; out(b); }
static unsigned parse(const char **p) { unsigned v = 0; for (;;) { char c = **p; int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (x < 0) return v; v = v * 16 + x; (*p)++; } }
static volatile uint32_t *pw;
static int w(unsigned st) { for (int t = 0; t < 10000; t++) if (((pw[0xa0/4] >> 16) & 7) == st) return 1; return 0; }
static int rd(unsigned reg, unsigned *v) { if (!w(0)) return 0; pw[0x9c/4] = (reg >> 1) << 16; if (!w(6)) return 0; *v = pw[0xa0/4] & 0xffff; pw[0xa4/4] = 1; return 1; }
static void wr(unsigned reg, unsigned v) { if (!w(0)) return; pw[0x9c/4] = (1u << 31) | ((reg >> 1) << 16) | (v & 0xffff); w(0); }
int main2(int argc, char **argv) {
    int fd = sc3(5, (long)"/dev/mem", 2 | 0x101000, 0);
    long a = sc6(192, 0, 4096, 3, 1, fd, 0x1000d);
    if (fd < 0 || (a < 0 && a > -4096)) { out("no pwrap\n"); return 1; }
    pw = (volatile uint32_t *)a;
    for (int i = 1; i < argc; i++) {
        const char *p = argv[i]; unsigned reg = parse(&p), v;
        if (*p == '=') { p++; unsigned val = parse(&p), mask = 0xffff; if (*p == '/') { p++; mask = parse(&p); }
            if (!rd(reg, &v)) { out("read fail\n"); return 1; } wr(reg, (v & ~mask) | (val & mask)); }
        if (!rd(reg, &v)) { out("read fail\n"); return 1; }
        out("0x"); hex(reg, 4); out(" = 0x"); hex(v, 4); out("\n");
    }
    return 0;
}
__attribute__((naked)) void _start(void) {
    __asm__ volatile("ldr r0, [sp]\n add r1, sp, #4\n bl main2\n mov r7, #1\n svc #0\n");
}
