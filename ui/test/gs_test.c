/* QEMU test for game_session.h: a helper process "presses" phone buttons on a
 * fake GPIO bank while a fake game reads the virtual gamepad. */
#define _start xmb_real_start
#include "../xmb_fb.c"
#undef _start

static void say(const char *s) { long n = 0; while (s[n]) n++; sc3(4, 1, (long)s, n); }
static void set_pin(int pin, int v) {
    volatile uint32_t *w = (volatile uint32_t *)(gpio_base + 0x500 + ((pin >> 4) << 4));
    if (v) *w |= 1u << (pin & 15); else *w &= ~(1u << (pin & 15));
}
static void tap(int pin, int wait_before) { sleep_ms(wait_before); set_pin(pin, 1); sleep_ms(120); set_pin(pin, 0); }

void _start(void) {
    long a = sc6(192, 0, 4096, 3, 0x21 /* MAP_SHARED|MAP_ANONYMOUS */, -1, 0);
    gpio_base = (volatile uint8_t *)a;
    init_gpio_baseline();
    if (sc1(2, 0) == 0) {
        tap(167, 1500);  /* Croce: must reach the game */
        tap(GS_PIN_HOME, 500); /* opens "Vuoi uscire dal gioco?" */
        tap(92, 500);    /* Cerchio: back to the game */
        tap(11, 500);    /* START: must reach the game after resume */
        sleep_ms(400);   /* incoming call while playing */
        write_file_str(GS_CALL_FILE, "3331234567\n");
        tap(167, 700);   /* RISPONDI */
        tap(167, 400);   /* RIAGGANCIA */
        tap(167, 400);   /* RIPRENDERE IL GIOCO? -> SI */
        tap(74, 500);    /* SELECT: must reach the game after the call */
        tap(GS_PIN_HOME, 500);
        tap(83, 400);    /* select SI */
        tap(167, 400);   /* confirm: game is stopped */
        sc1(248, 0);
    }
    int nf = (int)sc3(5, (long)"/dev/null", 2, 0);
    gs_session(nf, (uint16_t *)0, "/game.sh", "/fake.iso", 0);
    say("SESSION_END\n");
    sleep_ms(800);
    int status = 0;
    sc4(114, -1, (long)&status, 0, 0); /* reap helper */
    sc4(88, 0xfee1deadL, 672274793L, 0x4321fedcL, 0);
}
