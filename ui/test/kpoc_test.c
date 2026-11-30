/* QEMU test of the power-off charging screen (ui/kpoc.h) with a fake MT6322
 * behind a fake PMIC_WRAP (shared memory served by a helper process).
 * argv-less: the scenario comes from /scenario ("reboot" or "unplug"). */
/* The fake PMIC is a process on another vCPU: give it time to answer. */
#define PMIC_WAIT_SPINS 20000000
#define _start xmb_real_start
#include "../xmb_fb.c"
#undef _start

static void say(const char *s) { long n = 0; while (s[n]) n++; sc3(4, 1, (long)s, n); }
static volatile uint32_t *pw;          /* fake WACS2 registers */
static volatile uint16_t *pmic;        /* fake PMIC register file, index reg/2 */
#define IDLE 0xffffffffu

static void fake_pmic_server(void) {
    for (;;) {
        uint32_t cmd = pw[0x9c / 4];
        if (cmd == IDLE) continue;
        uint16_t reg = (uint16_t)(((cmd >> 16) & 0x7fff) << 1);
        if (cmd & (1u << 31)) {
            pmic[reg / 2] = (uint16_t)cmd;
            /* only clear our own command: the UI may already have written the next one */
            __sync_bool_compare_and_swap(&pw[0x9c / 4], cmd, IDLE);
        } else {
            pw[0xa4 / 4] = 0;
            pw[0xa0 / 4] = (6u << 16) | pmic[reg / 2];
            while (pw[0xa4 / 4] == 0) { }
            pw[0xa0 / 4] = 0;
            pw[0x9c / 4] = IDLE;
        }
    }
}

static void key(int down) { pmic[0x142 / 2] = down ? 0 : 2; }
static void snap(const char *name) { say("SNAP "); say(name); say("\n"); sleep_ms(1500); }

void _start(void) {
    long a = sc6(192, 0, 0x20000, 3, 0x21 /* MAP_SHARED|MAP_ANONYMOUS */, -1, 0);
    pw = (volatile uint32_t *)a;
    pmic = (volatile uint16_t *)(a + 0x1000);
    pw[0x9c / 4] = IDLE;
    pmic[0x0000 / 2] = 1 << 5;  /* charger present */
    key(0);
    if (sc1(2, 0) == 0) fake_pmic_server();
    sleep_ms(300); /* let the fake PMIC server start spinning */
    pwrap_mmio = pw;
    {
        uint16_t v = 0xdead;
        int ok = pmic_read_checked(pw, 0x0000, &v);
        say(ok && v == (1 << 5) ? "PMIC_READ_OK\n" : "PMIC_READ_BAD\n");
        say(kpoc_charger_present() ? "CHG=1\n" : "CHG=0\n");
    }

    char sc[16] = { 0 };
    int sfd = (int)sc3(5, (long)"/scenario", 0, 0);
    sc3(3, sfd, (long)sc, 15);
    int fd = (int)sc3(5, (long)"/dev/fb0", 2, 0);
    long addr = sc6(192, 0, FB_BYTES, 3, 1, fd, 0);
    uint16_t *fb = (addr < 0 && addr > -4096) ? (uint16_t *)0 : (uint16_t *)addr;
    init_sin();
    fb_take_display(fd); /* as _start */
    say(kpoc_is_charging_boot() ? "KPOC_MODE=1\n" : "KPOC_MODE=0\n");
    if (sc1(2, 0) == 0) { /* the "user" */
        sleep_ms(2500);
        snap("kpoc");
        if (sc[0] == 'r') {
            key(1); sleep_ms(150); key(0);   /* short press: must not boot */
            sleep_ms(1500);
            say("SHORT_PRESS_DONE\n");
            key(1); sleep_ms(900);            /* long press: boot */
        } else {
            pmic[0] = 0;                      /* charger unplugged */
        }
        for (;;) sleep_ms(1000);
    }
    kpoc_run(fd, fb);
}
