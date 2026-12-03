/* memrw - read/write 32-bit physical registers through /dev/mem.
 *   memrw 1400a0a0            read
 *   memrw 1400a0a0=0          write  (also =value/mask) */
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
int main2(int argc, char **argv) {
    int fd = sc3(5, (long)"/dev/mem", 2 | 0x101000, 0);
    if (fd < 0) { out("no /dev/mem\n"); return 1; }
    for (int i = 1; i < argc; i++) {
        const char *p = argv[i]; unsigned addr = parse(&p) & ~3u;
        long a = sc6(192, 0, 4096, 3, 1, fd, addr >> 12);
        if (a < 0 && a > -4096) { out("map fail\n"); return 1; }
        volatile uint32_t *r = (volatile uint32_t *)(a + (addr & 0xfff));
        if (*p == '=') { p++; unsigned v = parse(&p), m = 0xffffffffu; if (*p == '/') { p++; m = parse(&p); } *r = (*r & ~m) | (v & m); }
        out("0x"); hex(addr, 8); out(" = 0x"); hex(*r, 8); out("\n");
        sc3(91, a, 4096, 0);
    }
    return 0;
}
__attribute__((naked)) void _start(void) {
    __asm__ volatile("ldr r0, [sp]\n add r1, sp, #4\n bl main2\n mov r7, #1\n svc #0\n");
}
