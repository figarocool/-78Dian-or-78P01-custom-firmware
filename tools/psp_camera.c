/*
 * psp_camera.c - Live Camera Viewfinder & Photo Capture for MUCH Snail 78P01
 * Reads 408x306 RGB565 frames from /dev/mt6592_cam (OV8858 + SENINF + CAM_ISP),
 * renders full-screen landscape onto /dev/fb0 (720x1280 rotated), controls LED
 * Torch/Flash (/sys/class/misc/mt6592_flash/torch), and saves BMPs to
 * /mnt/internal/PICTURE/.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include "../games/nes/font5x7.h"

#define FB_PHYS_W  720
#define FB_PHYS_H  1280
#define SCR_W      1280
#define SCR_H      720
#define CAM_W      408
#define CAM_H      306

static uint16_t *fb_mem;
static volatile uint16_t *gpio_base;

static inline void putpx(int x, int y, uint16_t c) {
    if ((unsigned)x >= SCR_W || (unsigned)y >= SCR_H) return;
    int px = (FB_PHYS_W - 1) - y;
    int py = x;
    fb_mem[py * FB_PHYS_W + px] = c;
}

static void fill_rect(int x, int y, int w, int h, uint16_t c) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            putpx(x + i, y + j, c);
}

static void camera_label(int x, int y, const char *text, uint16_t color) {
    for (; *text; ++text, x += 12) {
        const uint8_t *rows = font5x7[(unsigned char)*text - 32];
        for (int j = 0; j < 7; ++j)
            for (int i = 0; i < 5; ++i)
                if (rows[j] & (1u << (4 - i))) fill_rect(x + i * 2, y + j * 2, 2, 2, color);
    }
}

static int open_camera(int front) {
    return open(front ? "/dev/mt6592_cam_front" : "/dev/mt6592_cam", O_RDONLY);
}

static int gpio_raw(int pin) {
    if (!gpio_base) return 1;
    int bank = pin >> 4, bit = pin & 15;
    uint16_t v = gpio_base[(0x0500 + bank * 0x10) / 2];
    return (v >> bit) & 1;
}

static void set_torch(int mode) {
    int fd = open("/sys/class/misc/mt6592_flash/torch", O_WRONLY);
    if (fd >= 0) {
        char buf[4];
        int n = snprintf(buf, sizeof(buf), "%d\n", mode);
        write(fd, buf, n);
        close(fd);
    }
}

static int save_bmp(const uint16_t *rgb565) {
    mkdir("/mnt/internal/PICTURE", 0755);
    char path[128];
    int idx = 1;
    for (; idx < 9999; idx++) {
        snprintf(path, sizeof(path), "/mnt/internal/PICTURE/CAM_%04d.bmp", idx);
        if (access(path, F_OK) != 0) break;
    }
    if (idx == 9999) return 0;
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int row_bytes = ((CAM_W * 3 + 3) & ~3);
    uint32_t img_sz = (uint32_t)(row_bytes * CAM_H);
    uint32_t file_sz = 54 + img_sz;
    uint8_t hdr[54] = {0};
    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(hdr + 2, &file_sz, 4);
    hdr[10] = 54;
    hdr[14] = 40;
    uint32_t w = CAM_W, h = CAM_H;
    memcpy(hdr + 18, &w, 4);
    memcpy(hdr + 22, &h, 4);
    hdr[26] = 1;
    hdr[28] = 24;
    memcpy(hdr + 34, &img_sz, 4);
    int ok = fwrite(hdr, 1, sizeof(hdr), f) == sizeof(hdr);
    uint8_t row[CAM_W * 3 + 4];
    for (int y = CAM_H - 1; y >= 0 && ok; y--) {
        memset(row, 0, row_bytes);
        for (int x = 0; x < CAM_W; x++) {
            uint16_t p = rgb565[y * CAM_W + x];
            row[x * 3 + 0] = (uint8_t)((p & 0x1F) << 3);
            row[x * 3 + 1] = (uint8_t)(((p >> 5) & 0x3F) << 2);
            row[x * 3 + 2] = (uint8_t)(((p >> 11) & 0x1F) << 3);
        }
        ok = fwrite(row, 1, row_bytes, f) == (size_t)row_bytes;
    }
    if (fclose(f) != 0) ok = 0;
    if (!ok) unlink(path);
    return ok;
}

int main(void) {
    int fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0) return 1;
    fb_mem = mmap(NULL, FB_PHYS_W * FB_PHYS_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_mem == MAP_FAILED) return 1;

    int memfd = open("/dev/mem", O_RDWR | O_SYNC);
    if (memfd >= 0) {
        void *m = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, memfd, 0x10005000);
        if (m != MAP_FAILED) gpio_base = (volatile uint16_t *)m;
    }

    int front = 0;
    int camfd = open_camera(front);
    if (camfd < 0) {
        front = 1;
        camfd = open_camera(front);
    }
    uint16_t *frame = calloc(CAM_W * CAM_H, sizeof(*frame));
    if (!frame) return 1;

    int torch = 0;
    int idle_x = gpio_raw(167), idle_tri = gpio_raw(5), idle_o = gpio_raw(92), idle_home = gpio_raw(3);
    int prev_x = 1, prev_tri = 1, prev_o = 1, prev_home = 1;
    int flash_hud = 0, switch_notice = 0;
    int idle_select = gpio_raw(74), prev_select = 1;

    while (1) {
        size_t frame_size = CAM_W * CAM_H * sizeof(*frame);
        ssize_t bytes = camfd >= 0 ? read(camfd, frame, frame_size) : -1;
        int frame_ready = bytes == (ssize_t)frame_size;
        /* Blit 408x306 scaled to 960x720 centered in 1280x720 */
        int x0 = (SCR_W - 960) / 2;
        for (int y = 0; y < SCR_H; y++) {
            int sy = (y * CAM_H) / SCR_H;
            const uint16_t *srow = frame + sy * CAM_W;
            for (int x = 0; x < 960; x++) {
                int sx = (x * CAM_W) / 960;
                putpx(x0 + x, y, srow[sx]);
            }
        }
        /* Sidebars + shutter indicator */
        fill_rect(0, 0, x0, SCR_H, 0x0841);
        fill_rect(x0 + 960, 0, SCR_W - (x0 + 960), SCR_H, 0x0841);
        camera_label(12, 24, front ? "ANTERIORE" : "POSTERIORE", 0xffff);
        camera_label(12, 50, "SELECT", 0x07ff);
        camera_label(12, 70, "CAMBIA", 0x07ff);
        if (!frame_ready) {
            fill_rect(410, 320, 460, 60, 0x0841);
            camera_label(430, 342, camfd < 0 ? "SENSORE NON DISPONIBILE" : "ATTESA IMMAGINE", 0xffff);
        }
        if (switch_notice > 0) {
            fill_rect(410, 380, 460, 40, 0x0841);
            camera_label(430, 394, "CAMBIO SENSORE NON RIUSCITO", 0xffff);
            --switch_notice;
        }
        /* Viewfinder reticle */
        fill_rect(SCR_W / 2 - 20, SCR_H / 2 - 1, 40, 2, 0x07FF);
        fill_rect(SCR_W / 2 - 1, SCR_H / 2 - 20, 2, 40, 0x07FF);
        /* Torch indicator dot (top right) */
        fill_rect(SCR_W - 50, 20, 28, 28, torch == 0 ? 0x4208 : (torch == 1 ? 0xFFE0 : 0xFFFF));
        if (flash_hud > 0) {
            fill_rect(0, 0, SCR_W, 12, 0x07E0);
            flash_hud--;
        }

        int cur_x = (gpio_raw(167) != idle_x);
        int cur_tri = (gpio_raw(5) != idle_tri);
        int cur_o = (gpio_raw(92) != idle_o);
        int cur_home = (gpio_raw(3) != idle_home);

        int cur_select = gpio_raw(74) != idle_select;
        if (cur_select && !prev_select) {
            int target = !front;
            set_torch(0);
            torch = 0;
            if (camfd >= 0) close(camfd);
            camfd = open_camera(target);
            if (camfd >= 0) front = target;
            else {
                camfd = open_camera(front);
                switch_notice = 45;
            }
            memset(frame, 0, frame_size);
            frame_ready = 0;
        }
        prev_select = cur_select;

        if (cur_x && !prev_x && frame_ready) {
            if (torch == 2) { set_torch(2); usleep(80000); }
            int saved = save_bmp(frame);
            if (torch == 2) set_torch(0);
            if (saved) flash_hud = 6;
        }
        if (!front && cur_tri && !prev_tri) {
            torch = (torch + 1) % 3;
            set_torch(torch == 1 ? 1 : 0);
        }
        if ((cur_o && !prev_o) || (cur_home && !prev_home)) break;

        prev_x = cur_x; prev_tri = cur_tri; prev_o = cur_o; prev_home = cur_home;
        usleep(33000);
    }

    set_torch(0);
    if (camfd >= 0) close(camfd);
    free(frame);
    return 0;
}
