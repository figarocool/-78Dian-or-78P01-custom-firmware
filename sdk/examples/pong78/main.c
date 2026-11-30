/*
 * PONG78 - First native EBOOT.PBPX game built with the 78P01 SDK (psp78.h)
 * Controls: UP / DOWN to move paddle, CIRCLE to exit back to XMB.
 */
#include "psp78.h"

static void draw_digit(int x, int y, int d, uint16_t c) {
    static const uint8_t dig[10][5] = {
        {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
        {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}
    };
    if (d < 0 || d > 9) return;
    for (int r = 0; r < 5; r++)
        for (int col = 0; col < 3; col++)
            if (dig[d][r] & (1 << (2 - col)))
                psp78_rect(x + col * 14, y + r * 14, 12, 12, c);
}

void _start(void) {
    psp78_init();

    int py = 300, cy = 300;
    int bx = 640, by = 360, vx = 9, vy = 6;
    int pscore = 0, cscore = 0;

    uint16_t bg   = psp78_rgb(8, 22, 46);
    uint16_t line = psp78_rgb(40, 110, 175);
    uint16_t pcol = psp78_rgb(100, 235, 255);
    uint16_t ccol = psp78_rgb(255, 130, 120);
    uint16_t bcol = psp78_rgb(255, 245, 140);

    /* Wait until CROSS is released so we don't exit immediately */
    psp78_sleep_ms(200);

    for (;;) {
        uint32_t btn = psp78_buttons();
        if (btn & PSP78_CIRCLE) psp78_exit(0);
        if (btn & PSP78_UP)   py -= 11;
        if (btn & PSP78_DOWN) py += 11;
        if (py < 24) py = 24;
        if (py > PSP78_H - 164) py = PSP78_H - 164;

        /* Simple CPU AI */
        if (by < cy + 60) cy -= 7;
        else if (by > cy + 80) cy += 7;
        if (cy < 24) cy = 24;
        if (cy > PSP78_H - 164) cy = PSP78_H - 164;

        /* Ball physics */
        bx += vx; by += vy;
        if (by <= 20 || by >= PSP78_H - 40) vy = -vy;
        if (bx <= 84 && bx >= 56 && by + 20 >= py && by <= py + 140 && vx < 0) vx = -vx;
        if (bx >= PSP78_W - 104 && bx <= PSP78_W - 76 && by + 20 >= cy && by <= cy + 140 && vx > 0) vx = -vx;

        if (bx < 0) { cscore = (cscore + 1) % 10; bx = 640; by = 360; vx = 9; }
        if (bx > PSP78_W) { pscore = (pscore + 1) % 10; bx = 640; by = 360; vx = -9; }

        psp78_clear(bg);
        /* Center dashed line */
        for (int y = 20; y < PSP78_H - 20; y += 36) psp78_rect(PSP78_W / 2 - 4, y, 8, 20, line);
        /* Scores */
        draw_digit(PSP78_W / 2 - 120, 36, pscore, pcol);
        draw_digit(PSP78_W / 2 + 78,  36, cscore, ccol);
        /* Paddles & ball */
        psp78_rect(60, py, 22, 140, pcol);
        psp78_rect(PSP78_W - 82, cy, 22, 140, ccol);
        psp78_rect(bx, by, 22, 22, bcol);

        psp78_present();
        psp78_sleep_ms(16);
    }
}
