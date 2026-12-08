/*
 * SPECCHIO78 - camera example for the 78P01 SDK (psp78.h).
 * Shows the front camera full screen as a mirror, the starting point for a
 * video-call app. Controls: TRIANGLE switches front/rear camera,
 * CROSS toggles the mirror, CIRCLE exits to the XMB.
 */
#include "psp78.h"

static uint16_t frame[PSP78_CAM_W * PSP78_CAM_H];

void _start(void) {
    psp78_init();

    int which = PSP78_CAM_FRONT, mirror = 1;
    int fd = psp78_cam_open(which);
    uint32_t prev = psp78_buttons();
    uint16_t bg = psp78_rgb(0, 0, 0);

    psp78_clear(bg);
    for (;;) {
        uint32_t b = psp78_buttons(), pressed = b & ~prev;
        prev = b;
        if (pressed & PSP78_CIRCLE) break;
        if (pressed & PSP78_CROSS) mirror = !mirror;
        if (pressed & PSP78_TRIANGLE) {
            psp78_cam_close(fd);
            which = !which;
            mirror = which == PSP78_CAM_FRONT;
            fd = psp78_cam_open(which);
        }
        if (fd >= 0 && psp78_cam_read(fd, frame) == 1) {
            /* 4:3 image, 960x720, centred on the 1280x720 screen. */
            psp78_cam_draw(frame, 160, 0, 960, 720, mirror);
        } else {
            psp78_rect(560, 340, 160, 40, psp78_rgb(40, 40, 40));
        }
        psp78_present();
        psp78_sleep_ms(20);
    }
    psp78_cam_close(fd);
    psp78_exit(0);
}
