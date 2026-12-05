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
static void tap(int pin, int wait_before) { sleep_ms(wait_before); set_pin(pin, !idle_gpio[pin]); sleep_ms(120); set_pin(pin, idle_gpio[pin]); }

static int test_ps1_formats(void) {
    uint8_t pbp[50] = {0, 'P', 'B', 'P'};
    pbp[36] = 40;
    int fd = (int)sc3(5, (long)"/tmp/test.pbp", 01102 /* O_RDWR|O_CREAT|O_TRUNC */, 0600);
    if (fd < 0) return 0;
    int ok = 1;
    const char *signatures[] = { "PSISOIMG00", "PSTITLEIMG", "~PSP" };
    for (int i = 0; i < 3; i++) {
        const char *sig = signatures[i];
        int j = 0;
        for (; sig[j]; j++) pbp[40 + j] = sig[j];
        for (; j < 10; j++) pbp[40 + j] = 0;
        sc3(19, fd, 0, 0);
        if (sc3(4, fd, (long)pbp, sizeof(pbp)) != sizeof(pbp) ||
            ps1_pbp(fd, pbp, 40) != (i < 2)) ok = 0;
    }
    sc1(6, fd);
    return ok && ps1_disc_extension("disc.CHd") && !ps1_disc_extension("disc.iso") &&
           ps1_directory("/mnt/internal/ps1/disc.iso") && !ps1_directory("/mnt/internal/ISO/disc.iso");
}

static int test_memory_stick_games(void) {
    int ps1 = (int)sc3(5, (long)"/mnt/internal/PSP/GAME/ps1.iso", 0, 0);
    int psp = (int)sc3(5, (long)"/mnt/internal/PSP/GAME/psp.iso", 0, 0);
    if (ps1 < 0 || psp < 0) return 0;
    int formats = ps1_iso(ps1) && !ps1_iso(psp);
    sc1(6, ps1);
    sc1(6, psp);

    load_psp_files_for_selection(4, 0);
    unsigned found = 0;
    for (int i = 0; i < file_count; i++) {
        const char *path = file_paths[i];
        if (p_strend_ci(path, "/ps1.iso")) found |= 1;
        if (p_strend_ci(path, "/psp.iso")) found |= 2;
        if (p_strend_ci(path, "/legacy.cue")) found |= 4;
        if (p_strend_ci(path, "/native.pbpx")) found |= 8;
        if (p_strend_ci(path, "/legacy.bin") || p_strend_ci(path, "/BIOS") ||
            p_strend_ci(path, ".png")) return 0;
    }
    return formats && found == 15;
}

void _start(void) {
    if (test_ps1_formats()) say("PS1_FORMATS_PASS\n");
    pgm_load_game_meta("/preview.cue");
    if (pgm_has_icon && pgm_has_pic1 && pgm_pic1_px[0] == 0xf800) {
        pgm_load_game_meta("/preview.bin");
        if (pgm_has_icon && pgm_has_pic1 && pgm_pic1_px[0] == 0xf800)
            say("DISC_COVER_PASS\n");
    }
    if (test_memory_stick_games()) say("MEMORY_STICK_PASS\n");
    long a = sc6(192, 0, 4096, 3, 0x21 /* MAP_SHARED|MAP_ANONYMOUS */, -1, 0);
    gpio_base = (volatile uint8_t *)a;
    set_pin(PSP_PIN_SELECT, 1);
    init_gpio_baseline();
    if (sc1(2, 0) == 0) {
        tap(167, 1500);  /* Croce: must reach the game */
        tap(GS_PIN_HOME, 500); /* opens "Vuoi uscire dal gioco?" */
        tap(92, 500);    /* Cerchio: back to the game */
        tap(11, 500);    /* START: must reach the game after resume */
        sleep_ms(350);
        set_pin(PSP_PIN_SELECT, 0);
        set_pin(PSP_PIN_START, 1);
        sleep_ms(120);
        set_pin(PSP_PIN_START, 0);
        set_pin(PSP_PIN_SELECT, 1);
        tap(92, 250);    /* close VSH */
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
    gs_session(nf, (uint16_t *)0, "/game.sh", "/fake.iso", 1);
    say("SESSION_END\n");
    sleep_ms(800);
    int status = 0;
    sc4(114, -1, (long)&status, 0, 0); /* reap helper */
    sc4(88, 0xfee1deadL, 672274793L, 0x4321fedcL, 0);
}
