/*
 * psp_media.c - Official PSP-style Music Player (MP3/WAV) & Video Player (MPEG-1)
 * for MUCH Snail 78P01 (MT6592, 720x1280 portrait panel rotated 90° CW -> 1280x720).
 *
 * Usage:
 *   psp_media --music <file.mp3|file.wav>
 *   psp_media --video <file.mpg>
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/fb.h>
#include <sound/asound.h>

#define MINIMP3_IMPLEMENTATION
#include "../ui/third_party/minimp3.h"

#define PL_MPEG_IMPLEMENTATION
#include "../ui/third_party/pl_mpeg.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_PSD
#define STBI_NO_TGA
#include "../ui/third_party/stb_image.h"

#define PW 720
#define PH 1280
#define LW 1280
#define LH 720

/* ---- Framebuffer (1280x720 logical -> 720x1280 physical rotated 90° CW) ---- */
static int fb_fd = -1;
static uint16_t *fb_mem = NULL;
static uint16_t frame_buf[LW * LH];

static inline uint16_t rgb565(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static inline void blend_px(int x, int y, int r, int g, int b, int a) {
    if ((unsigned)x >= LW || (unsigned)y >= LH) return;
    if (a >= 250) { frame_buf[y * LW + x] = rgb565(r, g, b); return; }
    if (a <= 0) return;
    uint16_t bg = frame_buf[y * LW + x];
    int br = ((bg >> 11) & 31) << 3;
    int bgc = ((bg >> 5) & 63) << 2;
    int bb = (bg & 31) << 3;
    int ia = 255 - a;
    frame_buf[y * LW + x] = rgb565((r * a + br * ia) >> 8, (g * a + bgc * ia) >> 8, (b * a + bb * ia) >> 8);
}

static void fill_rect(int x, int y, int w, int h, int r, int g, int b, int a) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LW) w = LW - x;
    if (y + h > LH) h = LH - y;
    if (w <= 0 || h <= 0) return;
    if (a >= 250) {
        uint16_t c = rgb565(r, g, b);
        for (int yy = y; yy < y + h; yy++) {
            uint16_t *row = &frame_buf[yy * LW + x];
            for (int xx = 0; xx < w; xx++) row[xx] = c;
        }
    } else {
        for (int yy = y; yy < y + h; yy++)
            for (int xx = x; xx < x + w; xx++)
                blend_px(xx, yy, r, g, b, a);
    }
}

static void draw_border(int x, int y, int w, int h, int t, int r, int g, int b, int a) {
    fill_rect(x, y, w, t, r, g, b, a);
    fill_rect(x, y + h - t, w, t, r, g, b, a);
    fill_rect(x, y, t, h, r, g, b, a);
    fill_rect(x + w - t, y, t, h, r, g, b, a);
}

/* Music in the background, like the PSP: O in the music player goes back to
 * the XMB and the music goes on. The player then stops drawing and reading
 * the keys; the XMB sees MEDIA_BG_FILE (the track playing) and returns to
 * its menu. SIGUSR1 brings the player back to the foreground. */
#define MEDIA_BG_FILE "/tmp/psp_music_bg"
static int media_bg, media_bg_ok, media_paused_now;
static volatile int media_fg_req;
static char media_track[512];

static void media_on_usr1(int sig) { (void)sig; media_fg_req = 1; }

static void media_bg_note(void) {
    if (!media_bg) return;
    FILE *f = fopen(MEDIA_BG_FILE ".tmp", "w");
    if (!f) return;
    fprintf(f, "%s\n", media_track);
    fclose(f);
    rename(MEDIA_BG_FILE ".tmp", MEDIA_BG_FILE);
}

/* Every music player calls this when a new track starts. */
static void media_set_track(const char *path) {
    snprintf(media_track, sizeof(media_track), "%s", path);
    media_bg_note();
}

static void blit_fb(void) {
    if (!fb_mem || media_bg) return;
    /* Rotate 1280x720 landscape CW onto 720x1280 physical portrait panel:
     * px = (PW - 1) - ly, py = lx */
    for (int ly = 0; ly < LH; ly++) {
        int px = (PW - 1) - ly;
        const uint16_t *src = &frame_buf[ly * LW];
        uint16_t *dst = fb_mem + px;
        for (int lx = 0; lx < LW; lx++) {
            *dst = src[lx];
            dst += PW;
        }
    }
}

/* ---- Minimal 5x7 bitmap font ---- */
static const uint8_t font5x7[96][5] = {
    [' '-32]={0,0,0,0,0}, ['!'-32]={0,0,0x5f,0,0}, ['-'-32]={8,8,8,8,8},
    ['.'-32]={0,0x60,0x60,0,0}, ['/'-32]={0x20,0x10,8,4,2}, [':'-32]={0,0x36,0x36,0,0},
    ['<'-32]={8,0x14,0x22,0x41,0}, ['>'-32]={0,0x41,0x22,0x14,8}, ['|'-32]={0,0,0x7f,0,0},
    ['+'-32]={8,8,0x3e,8,8}, ['('-32]={0,0x1c,0x22,0x41,0}, [')'-32]={0,0x41,0x22,0x1c,0},
    ['['-32]={0,0x7f,0x41,0x41,0}, [']'-32]={0,0x41,0x41,0x7f,0}, ['%'-32]={0x23,0x13,8,0x64,0x62},
    ['0'-32]={0x3e,0x51,0x49,0x45,0x3e}, ['1'-32]={0,0x42,0x7f,0x40,0},
    ['2'-32]={0x42,0x61,0x51,0x49,0x46}, ['3'-32]={0x21,0x41,0x45,0x4b,0x31},
    ['4'-32]={0x18,0x14,0x12,0x7f,0x10}, ['5'-32]={0x27,0x45,0x45,0x45,0x39},
    ['6'-32]={0x3c,0x4a,0x49,0x49,0x30}, ['7'-32]={1,0x71,9,5,3},
    ['8'-32]={0x36,0x49,0x49,0x49,0x36}, ['9'-32]={6,0x49,0x49,0x29,0x1e},
    ['A'-32]={0x7e,0x11,0x11,0x11,0x7e}, ['B'-32]={0x7f,0x49,0x49,0x49,0x36},
    ['C'-32]={0x3e,0x41,0x41,0x41,0x22}, ['D'-32]={0x7f,0x41,0x41,0x22,0x1c},
    ['E'-32]={0x7f,0x49,0x49,0x49,0x41}, ['F'-32]={0x7f,9,9,9,1},
    ['G'-32]={0x3e,0x41,0x49,0x49,0x7a}, ['H'-32]={0x7f,8,8,8,0x7f},
    ['I'-32]={0,0x41,0x7f,0x41,0},       ['J'-32]={0x20,0x40,0x41,0x3f,1},
    ['K'-32]={0x7f,8,0x14,0x22,0x41},    ['L'-32]={0x7f,0x40,0x40,0x40,0x40},
    ['M'-32]={0x7f,2,0x0c,2,0x7f},       ['N'-32]={0x7f,4,8,0x10,0x7f},
    ['O'-32]={0x3e,0x41,0x41,0x41,0x3e}, ['P'-32]={0x7f,9,9,9,6},
    ['Q'-32]={0x3e,0x41,0x51,0x21,0x5e}, ['R'-32]={0x7f,9,0x19,0x29,0x46},
    ['S'-32]={0x46,0x49,0x49,0x49,0x31}, ['T'-32]={1,1,0x7f,1,1},
    ['U'-32]={0x3f,0x40,0x40,0x40,0x3f}, ['V'-32]={0x1f,0x20,0x40,0x20,0x1f},
    ['W'-32]={0x3f,0x40,0x38,0x40,0x3f}, ['X'-32]={0x63,0x14,8,0x14,0x63},
    ['Y'-32]={7,8,0x70,8,7},             ['Z'-32]={0x61,0x51,0x49,0x45,0x43},
    ['_'-32]={0x40,0x40,0x40,0x40,0x40},
};

static void draw_text(int x, int y, const char *s, int sc, int r, int g, int b, int a) {
    if (!s) return;
    int cx = x;
    while (*s) {
        char ch = *s++;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 126) ch = ' ';
        const uint8_t *gl = font5x7[ch - 32];
        for (int col = 0; col < 5; col++) {
            uint8_t bits = gl[col];
            for (int row = 0; row < 7; row++) {
                if (bits & (1 << row))
                    fill_rect(cx + col * sc, y + row * sc, sc, sc, r, g, b, a);
            }
        }
        cx += 6 * sc;
    }
}

/* ---- Direct 78P01 GPIO gamepad reader ---- */
static volatile uint8_t *gpio_base = NULL;
static uint8_t idle_gpio[200], prev_gpio[200];
static const int gpins[14] = { 3, 5, 6, 11, 74, 81, 82, 83, 92, 114, 117, 118, 167, 168 };

static int gpio_read_raw(int pin) {
    if (!gpio_base || pin < 0 || pin >= 200) return 0;
    unsigned off = 0x500 + (unsigned)(pin >> 4) * 0x10;
    uint32_t v = *(volatile uint32_t *)(gpio_base + off);
    return (int)((v >> (pin & 15)) & 1);
}

static void gpio_init(void) {
    int mfd = open("/dev/mem", O_RDWR | O_SYNC);
    if (mfd < 0) return;
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0x10005000);
    close(mfd);
    if (p != MAP_FAILED) {
        gpio_base = (volatile uint8_t *)p;
        /* Ensure L1 (GPIO 117) and R1 (GPIO 118) are INPUT + PULL-UP */
        volatile uint32_t *g = (volatile uint32_t *)gpio_base;
        g[0x770 / 4] &= ~((7u << 6) | (7u << 9));
        g[0x078 / 4] = (1u << 5) | (1u << 6);
        g[0x174 / 4] = (1u << 5) | (1u << 6);
        g[0x274 / 4] = (1u << 5) | (1u << 6);
        for (int i = 0; i < 14; i++) {
            int pin = gpins[i];
            uint8_t v = (uint8_t)gpio_read_raw(pin);
            idle_gpio[pin] = (pin == 74 || pin == 117 || pin == 118) ? 1 : v;
            prev_gpio[pin] = v;
        }
    }
}

static int poll_key(void) {
    if (!gpio_base) return -1;
    if (media_bg) {
        if (!media_fg_req) return -1;          /* the XMB owns the keys */
        media_fg_req = 0;
        media_bg = 0;
        unlink(MEDIA_BG_FILE);
        /* keys held while coming back must not act on the player */
        for (int i = 0; i < 14; i++) prev_gpio[gpins[i]] = (uint8_t)gpio_read_raw(gpins[i]);
        return -1;
    }
    for (int i = 0; i < 14; i++) {
        int pin = gpins[i];
        uint8_t v = (uint8_t)gpio_read_raw(pin);
        if (v != prev_gpio[pin]) {
            prev_gpio[pin] = v;
            if (v != idle_gpio[pin]) {
                if (pin == 92 && media_bg_ok && !media_paused_now) {
                    media_bg = 1;               /* O while playing: to the background */
                    media_fg_req = 0;
                    media_bg_note();
                    return -1;
                }
                return pin;
            }
        }
    }
    return -1;
}

static unsigned now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* ---- Direct ALSA PCM (card 0 dev 0 = AFE DL1) + Volume mixer ---- */
static int alsa_fd = -1;
static int vol_level = 5; /* 0..7 */

static void alsa_set_vol(int lvl) {
    if (lvl < 0) lvl = 0;
    if (lvl > 7) lvl = 7;
    vol_level = lvl;
    int cfd = open("/dev/snd/controlC0", O_RDWR);
    if (cfd < 0) return;
    struct snd_ctl_elem_value v;
    memset(&v, 0, sizeof(v));
    v.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    strncpy((char *)v.id.name, "Master Playback Volume", sizeof(v.id.name) - 1);
    v.value.integer.value[0] = lvl * 14;
    ioctl(cfd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v);
    close(cfd);
}

#if defined(PSP_VIDEO_FFMPEG) || defined(PSP_AUDIO_FFMPEG)
/* Bluetooth headphones: the firmware writes /tmp/bt-audio.conf while an A2DP
 * device is connected; then the sound goes through alsa-lib "default"
 * (bluez-alsa), loaded with dlopen because <alsa/asoundlib.h> clashes with
 * the kernel <sound/asound.h> used for the direct AFE path. alsa_fd then
 * holds /dev/null, so the "audio open" checks keep working. */
#include <dlfcn.h>
static void *bt_pcm;
static int  (*bt_close)(void *);
static long (*bt_writei)(void *, const void *, unsigned long);
static int  (*bt_recover)(void *, int, int);

static int bt_audio_open(int rate) {
    if (access("/tmp/bt-audio.conf", R_OK) != 0) return -1;
    static void *lib;
    static int (*p_open)(void **, const char *, int, int);
    static int (*p_set)(void *, int, int, unsigned, unsigned, int, unsigned);
    if (!lib) {
        lib = dlopen("libasound.so.2", RTLD_NOW);
        if (!lib) return -1;
        p_open = (int (*)(void **, const char *, int, int))dlsym(lib, "snd_pcm_open");
        p_set = (int (*)(void *, int, int, unsigned, unsigned, int, unsigned))dlsym(lib, "snd_pcm_set_params");
        bt_writei = (long (*)(void *, const void *, unsigned long))dlsym(lib, "snd_pcm_writei");
        bt_recover = (int (*)(void *, int, int))dlsym(lib, "snd_pcm_recover");
        bt_close = (int (*)(void *))dlsym(lib, "snd_pcm_close");
        if (!p_open || !p_set || !bt_writei || !bt_recover || !bt_close) { lib = 0; return -1; }
    }
    if (bt_pcm) { bt_close(bt_pcm); bt_pcm = 0; }
    setenv("ALSA_CONFIG_PATH", "/system/share/alsa/pspphone.conf", 1);
    /* PLAYBACK = 0, FORMAT_S16_LE = 2, ACCESS_RW_INTERLEAVED = 3, 200 ms latency */
    if (p_open(&bt_pcm, "default", 0, 0) < 0) { bt_pcm = 0; return -1; }
    if (p_set(bt_pcm, 2, 3, 2, (unsigned)rate, 1, 200000) < 0) { bt_close(bt_pcm); bt_pcm = 0; return -1; }
    alsa_fd = open("/dev/null", O_RDWR);
    return alsa_fd >= 0 ? 0 : -1;
}
#else
static void *bt_pcm;
static int bt_audio_open(int rate) { (void)rate; return -1; }
#endif

static int alsa_open(int rate) {
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    if (bt_audio_open(rate) == 0) return 0;
    int fd = open("/dev/snd/pcmC0D0p", O_RDWR);
    if (fd < 0) return -1;
    struct snd_pcm_hw_params p;
    memset(&p, 0, sizeof(p));
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; k++)
        memset(&p.masks[k], 0xff, sizeof(p.masks[k]));
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; k++) {
        p.intervals[k].min = 0; p.intervals[k].max = ~0u;
    }
    p.rmask = ~0u; p.cmask = 0;
    /* ACCESS = RW_INTERLEAVED */
    memset(&p.masks[SNDRV_PCM_HW_PARAM_ACCESS - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(struct snd_mask));
    p.masks[SNDRV_PCM_HW_PARAM_ACCESS - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] = 1u << SNDRV_PCM_ACCESS_RW_INTERLEAVED;
    /* FORMAT = S16_LE */
    memset(&p.masks[SNDRV_PCM_HW_PARAM_FORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(struct snd_mask));
    p.masks[SNDRV_PCM_HW_PARAM_FORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] = 1u << SNDRV_PCM_FORMAT_S16_LE;
    /* SUBFORMAT = STD */
    memset(&p.masks[SNDRV_PCM_HW_PARAM_SUBFORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(struct snd_mask));
    p.masks[SNDRV_PCM_HW_PARAM_SUBFORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] = 1u << SNDRV_PCM_SUBFORMAT_STD;
    /* CHANNELS = 2 */
    p.intervals[SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 2;
    p.intervals[SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 2;
    p.intervals[SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    /* RATE */
    p.intervals[SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = rate;
    p.intervals[SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = rate;
    p.intervals[SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    /* PERIOD & BUFFER */
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 1024;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 1024;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    p.intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 4096;
    p.intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 4096;
    p.intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &p) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0) < 0) {
        close(fd); return -1;
    }
    alsa_fd = fd;
    return 0;
}

static void alsa_write(const int16_t *pcm, int frames) {
    if (alsa_fd < 0 || frames <= 0) return;
    int off = 0;
#if defined(PSP_VIDEO_FFMPEG) || defined(PSP_AUDIO_FFMPEG)
    if (bt_pcm) {
        while (off < frames) {
            long r = bt_writei(bt_pcm, pcm + off * 2, (unsigned long)(frames - off));
            if (r < 0) { if (bt_recover(bt_pcm, (int)r, 1) < 0) return; continue; }
            off += (int)r;
        }
        return;
    }
#endif
    while (off < frames) {
        struct snd_xferi x;
        x.buf = (void *)(pcm + off * 2);
        x.frames = frames - off;
        x.result = 0;
        if (ioctl(alsa_fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
            ioctl(alsa_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
            break;
        }
        if (x.result <= 0) break;
        off += (int)x.result;
    }
}

static void fmt_time(char *out, int sec) {
    if (sec < 0) sec = 0;
    snprintf(out, 16, "%02d:%02d", sec / 60, sec % 60);
}

/* ============================================================================
 * OFFICIAL PSP MUSIC PLAYER (MP3 + WAV, Visualizer, EQ, Repeat, Shuffle, OSD)
 * ============================================================================ */
static int has_ext_ci(const char *s, const char *ext) {
    size_t ls = strlen(s), le = strlen(ext);
    if (ls < le) return 0;
    return strcasecmp(s + ls - le, ext) == 0;
}

static int media_natural_cmp(const char *a, const char *b) {
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            unsigned long av = 0, bv = 0;
            while (*a == '0') ++a; while (*b == '0') ++b;
            while (*a >= '0' && *a <= '9') av = av * 10 + (unsigned)(*a++ - '0');
            while (*b >= '0' && *b <= '9') bv = bv * 10 + (unsigned)(*b++ - '0');
            if (av != bv) return av < bv ? -1 : 1;
            continue;
        }
        int ac = (unsigned char)*a++, bc = (unsigned char)*b++;
        if (ac >= 'A' && ac <= 'Z') ac += 32;
        if (bc >= 'A' && bc <= 'Z') bc += 32;
        if (ac != bc) return ac < bc ? -1 : 1;
    }
    return *a ? 1 : (*b ? -1 : 0);
}

static unsigned char *media_album_cover;
static int media_cover_w, media_cover_h;
static void media_load_album_cover(const char *dir) {
    if (media_album_cover) { stbi_image_free(media_album_cover); media_album_cover = NULL; }
    static const char *const names[] = { "cover.jpg", "Cover.jpg", "folder.jpg", "front.jpg", "cover.png" };
    char path[640];
    for (unsigned i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        media_album_cover = stbi_load(path, &media_cover_w, &media_cover_h, NULL, 3);
        if (media_album_cover && media_cover_w > 0 && media_cover_h > 0) return;
        if (media_album_cover) stbi_image_free(media_album_cover);
        media_album_cover = NULL;
    }
}

static void media_draw_album_cover(void) {
    if (!media_album_cover || media_cover_w <= 0 || media_cover_h <= 0) return;
    const int size=150, x0=LW-220, y0=95;
    fill_rect(x0-3,y0-3,size+6,size+6,220,230,240,220);
    for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
        const unsigned char *p=media_album_cover+((size_t)(y*media_cover_h/size)*media_cover_w+x*media_cover_w/size)*3;
        frame_buf[(y0+y)*LW+x0+x]=rgb565(p[0],p[1],p[2]);
    }
}

static int run_music_player(const char *start_path) {
    /* Build playlist from parent directory */
    char dir[512];
    strncpy(dir, start_path, sizeof(dir) - 1); dir[sizeof(dir) - 1] = 0;
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0; else strcpy(dir, ".");
    media_load_album_cover(dir);

    char playlist[64][512];
    int pl_cnt = 0, cur_idx = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) && pl_cnt < 64) {
            if (de->d_name[0] == '.') continue;
            if (has_ext_ci(de->d_name, ".mp3") || has_ext_ci(de->d_name, ".wav")) {
                snprintf(playlist[pl_cnt], sizeof(playlist[0]), "%s/%s", dir, de->d_name);
                if (strcmp(playlist[pl_cnt], start_path) == 0) cur_idx = pl_cnt;
                pl_cnt++;
            }
        }
        closedir(d);
    }
    for (int i = 1; i < pl_cnt; ++i) {
        char item[512]; snprintf(item, sizeof(item), "%s", playlist[i]);
        int j = i;
        while (j > 0 && media_natural_cmp(strrchr(playlist[j-1], '/') ? strrchr(playlist[j-1], '/') + 1 : playlist[j-1],
                                          strrchr(item, '/') ? strrchr(item, '/') + 1 : item) > 0) {
            snprintf(playlist[j], sizeof(playlist[j]), "%s", playlist[j-1]); --j;
        }
        snprintf(playlist[j], sizeof(playlist[j]), "%s", item);
    }
    cur_idx = 0;
    for (int i = 0; i < pl_cnt; ++i) if (!strcmp(playlist[i], start_path)) { cur_idx = i; break; }
    if (pl_cnt == 0) { strncpy(playlist[0], start_path, 511); pl_cnt = 1; cur_idx = 0; }

    int paused = 0, repeat_mode = 2; /* 0=OFF, 1=UNO, 2=TUTTI */
    int shuffle = 0, eq_mode = 0;    /* 0=NORM, 1=HEAVY, 2=POP, 3=JAZZ, 4=UNIQUE */
    int vis_mode = 0;                /* 0=ONDE PSP, 1=SPETTRO, 2=CLASSICO */
    int osd_show = 1, osd_sel = 2;   /* 0..9 */
    static const char *const rep_names[3] = { "OFF", "UNO", "TUTTI" };
    static const char *const eq_names[5]  = { "NORMALE", "HEAVY", "POP", "JAZZ", "UNIQUE" };
    static const char *const vis_names[3] = { "ONDE PSP", "SPETTRO", "CLASSICO" };
    static const char *const osd_lbl[10]  = { "|<<", "<<", "PLAY", ">>", ">>|", "RIPETI", "CASUALE", "EQ", "VIS", "ESCI" };

    mp3dec_t mp3d;
    uint8_t *file_buf = NULL;
    size_t file_size = 0, file_pos = 0;
    int is_wav = 0, sample_rate = 44100, channels = 2;
    int total_sec = 0, cur_sec = 0;
    float bars[32] = {0};
    float lp_l = 0, lp_r = 0;
    int tick = 0;

reload_track:
    media_bg_ok = 1;
    media_set_track(playlist[cur_idx]);
    if (file_buf) { free(file_buf); file_buf = NULL; }
    FILE *fp = fopen(playlist[cur_idx], "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    file_size = (size_t)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    file_buf = (uint8_t *)malloc(file_size + 16);
    if (!file_buf) { fclose(fp); return 0; }
    fread(file_buf, 1, file_size, fp);
    fclose(fp);
    memset(file_buf + file_size, 0, 16);

    is_wav = has_ext_ci(playlist[cur_idx], ".wav");
    file_pos = 0;
    if (is_wav && file_size > 44) {
        sample_rate = *(uint32_t *)(file_buf + 24);
        channels = *(uint16_t *)(file_buf + 22);
        if (sample_rate < 8000 || sample_rate > 96000) sample_rate = 44100;
        if (channels < 1 || channels > 2) channels = 2;
        file_pos = 44;
        total_sec = (int)((file_size - 44) / (sample_rate * channels * 2));
    } else {
        mp3dec_init(&mp3d);
        /* Skip ID3v2 header if present */
        if (file_size > 10 && memcmp(file_buf, "ID3", 3) == 0) {
            size_t tag = ((file_buf[6] & 0x7f) << 21) | ((file_buf[7] & 0x7f) << 14) |
                         ((file_buf[8] & 0x7f) << 7) | (file_buf[9] & 0x7f);
            if (tag + 10 < file_size) file_pos = tag + 10;
        }
        mp3dec_frame_info_t info;
        int16_t tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
        int s = mp3dec_decode_frame(&mp3d, file_buf + file_pos, (int)(file_size - file_pos), tmp, &info);
        sample_rate = (s > 0 && info.hz > 0) ? info.hz : 44100;
        channels = (s > 0 && info.channels > 0) ? info.channels : 2;
        int kbps = (s > 0 && info.bitrate_kbps > 0) ? info.bitrate_kbps : 128;
        total_sec = (int)(((file_size - file_pos) * 8) / (kbps * 1000));
        mp3dec_init(&mp3d);
    }
    alsa_open(sample_rate);
    const char *title = strrchr(playlist[cur_idx], '/');
    title = title ? title + 1 : playlist[cur_idx];

    int16_t pcm_out[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
    for (;;) {
        media_paused_now = paused;
        int key = poll_key();
        if (key == 92 || key == 3 || key == 6) break; /* O / HOME / BACK */
        else if (key == 5) { osd_show = !osd_show; }  /* TRIANGLE */
        else if (key == 168) { vis_mode = (vis_mode + 1) % 3; } /* SQUARE */
        else if (key == 74) { eq_mode = (eq_mode + 1) % 5; }    /* SELECT */
        else if (key == 114) { alsa_set_vol(vol_level + 1); }   /* UP */
        else if (key == 82) { alsa_set_vol(vol_level - 1); }    /* DOWN */
        else if (key == 117) { cur_idx = (cur_idx + pl_cnt - 1) % pl_cnt; goto reload_track; } /* L1 */
        else if (key == 118) { cur_idx = (cur_idx + 1) % pl_cnt; goto reload_track; }          /* R1 */
        else if (key == 83) { /* LEFT */
            if (osd_show) osd_sel = (osd_sel + 9) % 10;
            else { size_t step = file_size / 20; file_pos = file_pos > step ? file_pos - step : (is_wav ? 44 : 0); }
        } else if (key == 81) { /* RIGHT */
            if (osd_show) osd_sel = (osd_sel + 1) % 10;
            else { size_t step = file_size / 20; if (file_pos + step < file_size) file_pos += step; }
        } else if (key == 167 || key == 11) { /* X or START */
            if (!osd_show || key == 11) {
                paused = !paused;
            } else {
                if (osd_sel == 0) { cur_idx = (cur_idx + pl_cnt - 1) % pl_cnt; goto reload_track; }
                else if (osd_sel == 1) { size_t st = file_size / 20; file_pos = file_pos > st ? file_pos - st : (is_wav ? 44 : 0); }
                else if (osd_sel == 2) paused = !paused;
                else if (osd_sel == 3) { size_t st = file_size / 20; if (file_pos + st < file_size) file_pos += st; }
                else if (osd_sel == 4) { cur_idx = (cur_idx + 1) % pl_cnt; goto reload_track; }
                else if (osd_sel == 5) repeat_mode = (repeat_mode + 1) % 3;
                else if (osd_sel == 6) shuffle = !shuffle;
                else if (osd_sel == 7) eq_mode = (eq_mode + 1) % 5;
                else if (osd_sel == 8) vis_mode = (vis_mode + 1) % 3;
                else if (osd_sel == 9) break;
            }
        }

        int frames = 0;
        if (!paused) {
            if (is_wav) {
                size_t want = 1152 * channels * 2;
                if (file_pos + want <= file_size) {
                    const int16_t *src = (const int16_t *)(file_buf + file_pos);
                    frames = 1152;
                    for (int i = 0; i < frames; i++) {
                        pcm_out[i*2]     = src[channels == 2 ? i*2 : i];
                        pcm_out[i*2 + 1] = src[channels == 2 ? i*2 + 1 : i];
                    }
                    file_pos += want;
                }
            } else {
                mp3dec_frame_info_t info;
                int16_t tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
                while (file_pos < file_size) {
                    int s = mp3dec_decode_frame(&mp3d, file_buf + file_pos, (int)(file_size - file_pos), tmp, &info);
                    if (info.frame_bytes <= 0) { file_pos = file_size; break; }
                    file_pos += (size_t)info.frame_bytes;
                    if (s > 0) {
                        frames = s;
                        for (int i = 0; i < s; i++) {
                            pcm_out[i*2]     = tmp[info.channels == 2 ? i*2 : i];
                            pcm_out[i*2 + 1] = tmp[info.channels == 2 ? i*2 + 1 : i];
                        }
                        break;
                    }
                }
            }
            if (frames == 0) {
                /* End of track */
                if (repeat_mode == 1) goto reload_track;
                if (repeat_mode == 2) {
                    cur_idx = shuffle ? (rand() % pl_cnt) : ((cur_idx + 1) % pl_cnt);
                    goto reload_track;
                }
                paused = 1;
            } else {
                /* Simple real-time EQ + spectrum bars extraction */
                float bass_g = (eq_mode == 1) ? 1.45f : (eq_mode == 2 ? 1.15f : (eq_mode == 3 ? 1.25f : 1.0f));
                float treb_g = (eq_mode == 2) ? 1.25f : (eq_mode == 4 ? 1.35f : 1.0f);
                for (int b = 0; b < 32; b++) bars[b] *= 0.78f;
                for (int i = 0; i < frames; i++) {
                    float fl = pcm_out[i*2], fr = pcm_out[i*2+1];
                    lp_l += 0.08f * (fl - lp_l);
                    lp_r += 0.08f * (fr - lp_r);
                    if (eq_mode != 0) {
                        fl = lp_l * bass_g + (fl - lp_l) * treb_g;
                        fr = lp_r * bass_g + (fr - lp_r) * treb_g;
                        if (fl > 32767) fl = 32767; else if (fl < -32768) fl = -32768;
                        if (fr > 32767) fr = 32767; else if (fr < -32768) fr = -32768;
                        pcm_out[i*2] = (int16_t)fl;
                        pcm_out[i*2+1] = (int16_t)fr;
                    }
                    int bi = (i * 32) / frames;
                    float amp = fabsf(fl) / 32768.0f;
                    if (amp > bars[bi]) bars[bi] = amp;
                }
                alsa_write(pcm_out, frames);
            }
        } else {
            for (int b = 0; b < 32; b++) bars[b] *= 0.85f;
            usleep(25000);
        }

        cur_sec = (file_size > 0) ? (int)(((uint64_t)file_pos * (uint64_t)total_sec) / file_size) : 0;

        /* Render Official PSP Music Player UI every 2nd audio chunk (~50ms / 20-30fps) */
        if (!media_bg && ((++tick & 1) == 0 || paused)) {
            /* Deep PSP Sony gradient background */
            for (int y = 0; y < LH; y++) {
                int r = 8 + (y * 16) / LH;
                int g = 18 + (y * 42) / LH;
                int b = 46 + (y * 85) / LH;
                uint16_t c = rgb565(r, g, b);
                uint16_t *row = &frame_buf[y * LW];
                for (int x = 0; x < LW; x++) row[x] = c;
            }
            /* Live Visualizer */
            float energy = 0;
            for (int b = 0; b < 32; b++) energy += bars[b];
            energy /= 32.0f;
            if (vis_mode == 0) {
                /* ONDE PSP */
                for (int layer = 0; layer < 8; layer++) {
                    int amp = (int)(35 + energy * 160 + layer * 8);
                    for (int x = 0; x < LW; x += 2) {
                        float ph = x * 0.008f + tick * 0.08f + layer * 0.45f;
                        int y = LH / 2 + (int)(sinf(ph) * amp + cosf(ph * 1.7f) * (amp * 0.35f));
                        blend_px(x, y, 100 + layer * 16, 200, 255, 165);
                        blend_px(x, y + 1, 100 + layer * 16, 200, 255, 120);
                    }
                }
            } else if (vis_mode == 1) {
                /* SPETTRO BARRE */
                for (int b = 0; b < 32; b++) {
                    int bh = (int)(bars[b] * 320.0f) + 8;
                    int bx = 80 + b * 35;
                    fill_rect(bx, 470 - bh, 24, bh, 50 + b * 6, 220 - b * 3, 255, 225);
                    fill_rect(bx, 470 - bh - 6, 24, 4, 255, 255, 255, 240);
                }
            } else {
                /* CLASSICO pulsing bars */
                int rad = 60 + (int)(energy * 140);
                draw_border(LW/2 - rad, LH/2 - rad/2, rad*2, rad, 3, 120, 220, 255, 210);
                draw_border(LW/2 - rad/2, LH/2 - rad/4, rad, rad/2, 2, 255, 255, 255, 220);
            }

            /* Top PSP Music Header */
            fill_rect(0, 0, LW, 76, 10, 18, 36, 195);
            draw_text(36, 18, title, 3, 255, 255, 255, 255);
            char meta[96];
            snprintf(meta, sizeof(meta), "%s  %d HZ  TRACCIA %d/%d  EQ:%s  VIS:%s  VOL:%d",
                     is_wav ? "WAV" : "MP3", sample_rate, cur_idx + 1, pl_cnt,
                     eq_names[eq_mode], vis_names[vis_mode], vol_level);
            draw_text(36, 52, meta, 2, 145, 215, 255, 235);

            /* Timeline + Timer */
            int bar_y = osd_show ? 520 : 620;
            fill_rect(60, bar_y, LW - 120, 14, 30, 45, 75, 220);
            int prog = (file_size > 0) ? (int)(((uint64_t)file_pos * (LW - 120)) / file_size) : 0;
            fill_rect(60, bar_y, prog, 14, 90, 220, 255, 250);
            char t1[16], t2[16], tline[48];
            fmt_time(t1, cur_sec); fmt_time(t2, total_sec);
            snprintf(tline, sizeof(tline), "%s  /  %s   %s", t1, t2, paused ? "[PAUSA]" : "[PLAY]");
            draw_text(60, bar_y + 24, tline, 2, 240, 248, 255, 245);
            char rinfo[48];
            snprintf(rinfo, sizeof(rinfo), "RIPETI:%s  CASUALE:%s", rep_names[repeat_mode], shuffle ? "ON" : "OFF");
            draw_text(LW - 420, bar_y + 24, rinfo, 2, 165, 235, 255, 235);

            /* Official PSP Floating Control Bar */
            media_draw_album_cover();
            if (osd_show) {
                fill_rect(40, 588, LW - 80, 88, 12, 22, 44, 215);
                draw_border(40, 588, LW - 80, 88, 2, 110, 200, 255, 225);
                for (int i = 0; i < 10; i++) {
                    int bx = 56 + i * 116;
                    int sel = (i == osd_sel);
                    if (sel) fill_rect(bx, 600, 108, 64, 55, 145, 235, 230);
                    else fill_rect(bx, 600, 108, 64, 24, 38, 68, 175);
                    draw_border(bx, 600, 108, 64, sel ? 2 : 1, 150, 220, 255, 210);
                    const char *lb = (i == 2) ? (paused ? "PLAY" : "PAUSA") : osd_lbl[i];
                    draw_text(bx + 12, 624, lb, 2, 255, 255, 255, 255);
                }
            }
            draw_text(40, LH - 30, "X:PLAY/OK  L/R:TRACCIA  SU/GIU:VOL  QUAD:VIS  SEL:EQ  TRI:MENU  O:ESCI", 2, 190, 225, 255, 215);
            blit_fb();
        }
    }
    if (file_buf) free(file_buf);
    if (media_album_cover) { stbi_image_free(media_album_cover); media_album_cover = NULL; }
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    return 0;
}

/* ============================================================================
 * OFFICIAL PSP VIDEO PLAYER (MPEG-1 Video + MP2 Audio via pl_mpeg, 1280x720)
 * ============================================================================ */
static int vid_aspect = 0; /* 0=NORMALE, 1=ZOOM, 2=INTERO */
static int vid_osd = 1;
static unsigned vid_osd_until = 0;
static int vid_paused = 0;
static char vid_title[64] = "";
static int vid_w = 0, vid_h = 0;
static double vid_cur = 0, vid_dur = 0;

static inline uint16_t yuv_to_565(int y, int u, int v) {
    int c = y - 16, d = u - 128, e = v - 128;
    int r = (298 * c + 409 * e + 128) >> 8;
    int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
    int b = (298 * c + 516 * d + 128) >> 8;
    return rgb565(r, g, b);
}

static void vid_draw_frame_and_osd(plm_frame_t *frame) {
    if (frame) {
        int fw = (int)frame->width, fh = (int)frame->height;
        vid_w = fw; vid_h = fh;
        int dw = LW, dh = LH, ox = 0, oy = 0;
        if (vid_aspect == 0 && fw > 0 && fh > 0) {
            /* Aspect-preserving fit */
            if (fw * LH > fh * LW) { dw = LW; dh = (fh * LW) / fw; oy = (LH - dh) / 2; }
            else { dh = LH; dw = (fw * LH) / fh; ox = (LW - dw) / 2; }
            if (ox > 0 || oy > 0) memset(frame_buf, 0, sizeof(frame_buf));
        } else if (vid_aspect == 1) {
            dw = LW; dh = LH; ox = 0; oy = 0; /* zoom/fill */
        }
        const uint8_t *Y = frame->y.data, *Cb = frame->cb.data, *Cr = frame->cr.data;
        int ys = (int)frame->y.width, cs = (int)frame->cb.width;
        for (int dy = 0; dy < dh; dy++) {
            int sy = (dy * fh) / dh;
            const uint8_t *yrow = Y + sy * ys;
            const uint8_t *urow = Cb + (sy >> 1) * cs;
            const uint8_t *vrow = Cr + (sy >> 1) * cs;
            uint16_t *dst = &frame_buf[(oy + dy) * LW + ox];
            for (int dx = 0; dx < dw; dx++) {
                int sx = (dx * fw) / dw;
                dst[dx] = yuv_to_565(yrow[sx], urow[sx >> 1], vrow[sx >> 1]);
            }
        }
    }
    if (vid_osd || vid_paused) {
        static const char *const asp[3] = { "NORMALE", "ZOOM", "INTERO" };
        fill_rect(0, 0, LW, 62, 10, 16, 30, 195);
        draw_text(32, 18, vid_title, 3, 255, 255, 255, 255);
        char info[64];
        snprintf(info, sizeof(info), "%dx%d  SCHERMO:%s  VOL:%d", vid_w, vid_h, asp[vid_aspect], vol_level);
        draw_text(LW - 460, 22, info, 2, 155, 225, 255, 240);

        fill_rect(0, LH - 108, LW, 108, 10, 16, 30, 200);
        fill_rect(44, LH - 84, LW - 88, 14, 40, 55, 80, 230);
        int prog = (vid_dur > 0.1) ? (int)((vid_cur / vid_dur) * (LW - 88)) : 0;
        if (prog > LW - 88) prog = LW - 88;
        fill_rect(44, LH - 84, prog, 14, 90, 225, 255, 255);
        char t1[16], t2[16], tl[48];
        fmt_time(t1, (int)vid_cur); fmt_time(t2, (int)vid_dur);
        snprintf(tl, sizeof(tl), "%s / %s   %s", t1, t2, vid_paused ? "[PAUSA]" : "[PLAY]");
        draw_text(44, LH - 58, tl, 2, 255, 255, 255, 255);
        draw_text(44, LH - 30, "X:PLAY/PAUSA  L/R:-/+10S  QUAD:SCHERMO  SU/GIU:VOL  TRI:OSD  O:ESCI", 2, 180, 225, 255, 225);
    }
    blit_fb();
}

static void on_video_cb(plm_t *plm, plm_frame_t *frame, void *user) {
    (void)plm; (void)user;
    vid_draw_frame_and_osd(frame);
}

static void on_audio_cb(plm_t *plm, plm_samples_t *samples, void *user) {
    (void)plm; (void)user;
    int16_t pcm[PLM_AUDIO_SAMPLES_PER_FRAME * 2];
    for (int i = 0; i < (int)samples->count * 2; i++) {
        float v = samples->interleaved[i] * 32767.0f;
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        pcm[i] = (int16_t)v;
    }
    alsa_write(pcm, (int)samples->count);
}

static int run_video_player(const char *path, int preview) {
    plm_t *plm = plm_create_with_filename(path);
    if (!plm) {
        if (preview) return 1;
        memset(frame_buf, 0, sizeof(frame_buf));
        draw_text(120, 300, "FORMATO VIDEO NON SUPPORTATO (USA .MPG MPEG-1)", 3, 255, 180, 120, 255);
        draw_text(120, 360, "PREMI O PER TORNARE ALLA XMB", 2, 200, 230, 255, 255);
        blit_fb();
        while (poll_key() < 0) usleep(20000);
        return 1;
    }
    const char *bn = strrchr(path, '/');
    strncpy(vid_title, bn ? bn + 1 : path, sizeof(vid_title) - 1);
    vid_dur = plm_get_duration(plm);
    plm_set_video_decode_callback(plm, on_video_cb, NULL);
    plm_set_audio_decode_callback(plm, on_audio_cb, NULL);
    if (plm_get_num_audio_streams(plm) > 0) {
        plm_set_audio_enabled(plm, 1);
        alsa_open(plm_get_samplerate(plm));
    } else {
        plm_set_audio_enabled(plm, 0);
    }
    vid_osd = !preview;
    vid_osd_until = now_ms() + 4000u;
    unsigned last = now_ms();
    unsigned start = last;
    while (!plm_has_ended(plm) && (!preview || now_ms() - start < 8000u)) {
        int key = poll_key();
        if (preview && key >= 0) break;
        if (key == 92 || key == 3 || key == 6) break;
        else if (key == 167 || key == 11) { vid_paused = !vid_paused; vid_osd = 1; vid_osd_until = now_ms() + 4000u; }
        else if (key == 5) { vid_osd = !vid_osd; vid_osd_until = now_ms() + 4000u; }
        else if (key == 168) { vid_aspect = (vid_aspect + 1) % 3; vid_osd = 1; vid_osd_until = now_ms() + 4000u; }
        else if (key == 114) { alsa_set_vol(vol_level + 1); vid_osd = 1; vid_osd_until = now_ms() + 3000u; }
        else if (key == 82) { alsa_set_vol(vol_level - 1); vid_osd = 1; vid_osd_until = now_ms() + 3000u; }
        else if (key == 83 || key == 117) {
            double t = plm_get_time(plm) - 10.0; if (t < 0) t = 0;
            plm_seek(plm, t, 0); vid_osd = 1; vid_osd_until = now_ms() + 4000u;
        } else if (key == 81 || key == 118) {
            double t = plm_get_time(plm) + 10.0; if (t > vid_dur - 1) t = vid_dur - 1;
            plm_seek(plm, t, 0); vid_osd = 1; vid_osd_until = now_ms() + 4000u;
        }
        unsigned cur = now_ms();
        if (vid_osd && !vid_paused && (int)(cur - vid_osd_until) > 0) vid_osd = 0;
        double dt = (cur - last) / 1000.0;
        last = cur;
        if (dt > 0.1) dt = 0.1;
        if (!vid_paused) {
            plm_decode(plm, dt);
            vid_cur = plm_get_time(plm);
        } else {
            vid_draw_frame_and_osd(NULL);
            usleep(25000);
        }
    }
    plm_destroy(plm);
    if (alsa_fd >= 0) { close(alsa_fd); alsa_fd = -1; }
    return 0;
}

/* ============================================================================
 * OFFICIAL PSP PHOTO VIEWER (JPG / PNG / BMP / GIF via stb_image, 1280x720)
 * Controls: L1/R1 (or Left/Right) = Prev/Next photo, Up/Down = Zoom,
 *           Square = Fit/Fill, Triangle = Toggle OSD, Circle/Home = Exit
 * ============================================================================ */
static int is_photo_file(const char *n) {
    const char *dot = strrchr(n, '.');
    if (!dot) return 0;
    return strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0 ||
           strcasecmp(dot, ".png") == 0 || strcasecmp(dot, ".bmp") == 0 ||
           strcasecmp(dot, ".gif") == 0;
}

static int cmp_str_ptr(const void *a, const void *b) {
    return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

static int run_photo_viewer(const char *path) {
    char dirpath[512];
    const char *sl = strrchr(path, '/');
    if (sl && sl > path) {
        size_t dl = (size_t)(sl - path);
        if (dl >= sizeof(dirpath)) dl = sizeof(dirpath) - 1;
        memcpy(dirpath, path, dl);
        dirpath[dl] = 0;
    } else {
        strcpy(dirpath, ".");
    }

    /* Scan all photos in the same folder, sorted alphabetically */
    char *gallery[256];
    int gal_cnt = 0, cur_idx = 0;
    DIR *d = opendir(dirpath);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && gal_cnt < 256) {
            if (de->d_name[0] == '.') continue;
            if (!is_photo_file(de->d_name)) continue;
            char full[640];
            snprintf(full, sizeof(full), "%s/%s", dirpath, de->d_name);
            gallery[gal_cnt++] = strdup(full);
        }
        closedir(d);
    }
    if (gal_cnt == 0) {
        gallery[gal_cnt++] = strdup(path);
    } else {
        qsort(gallery, (size_t)gal_cnt, sizeof(gallery[0]), cmp_str_ptr);
        for (int i = 0; i < gal_cnt; i++) {
            if (strcmp(gallery[i], path) == 0) { cur_idx = i; break; }
        }
    }

    uint8_t *img = NULL;
    int iw = 0, ih = 0, ic = 0;
    int zoom_idx = 0; /* 0=100%, 1=150%, 2=200%, 3=300% */
    static const float zoom_vals[4] = { 1.0f, 1.5f, 2.0f, 3.0f };
    int fill_mode = 0; /* 0=FIT, 1=FILL */
    int pan_x = 0, pan_y = 0;
    int osd_on = 1;
    int need_load = 1, need_draw = 1;
    /* Slideshow (X), like the PSP: next photo every few seconds with a
     * cross-fade; any other key stops it. */
    int slideshow = 0, fade = 0;
    unsigned slide_at = 0;
    static const unsigned slide_ms[3] = { 3000, 5000, 8000 };
    int slide_speed = 1;
    static uint16_t prev_frame[LW * LH];

    for (;;) {
        if (need_load) {
            if (img) { stbi_image_free(img); img = NULL; }
            iw = ih = ic = 0;
            zoom_idx = 0; pan_x = 0; pan_y = 0;
            img = stbi_load(gallery[cur_idx], &iw, &ih, &ic, 3);
            need_load = 0;
            need_draw = 1;
        }
        if (need_draw) {
            memset(frame_buf, 0, sizeof(frame_buf));
            if (img && iw > 0 && ih > 0) {
                float sx = (float)LW / (float)iw;
                float sy = (float)LH / (float)ih;
                float base_scale = fill_mode ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
                float scale = base_scale * zoom_vals[zoom_idx];
                int dw = (int)(iw * scale);
                int dh = (int)(ih * scale);
                int max_px = (dw > LW) ? (dw - LW) / 2 : 0;
                int max_py = (dh > LH) ? (dh - LH) / 2 : 0;
                if (pan_x >  max_px) pan_x =  max_px;
                if (pan_x < -max_px) pan_x = -max_px;
                if (pan_y >  max_py) pan_y =  max_py;
                if (pan_y < -max_py) pan_y = -max_py;
                int ox = (LW - dw) / 2 + pan_x;
                int oy = (LH - dh) / 2 + pan_y;
                int y0 = oy < 0 ? 0 : oy;
                int y1 = (oy + dh) > LH ? LH : (oy + dh);
                int x0 = ox < 0 ? 0 : ox;
                int x1 = (ox + dw) > LW ? LW : (ox + dw);
                float inv = 1.0f / scale;
                for (int dy = y0; dy < y1; dy++) {
                    int syi = (int)((dy - oy) * inv);
                    if (syi < 0) syi = 0; else if (syi >= ih) syi = ih - 1;
                    const uint8_t *srow = img + (size_t)syi * (size_t)iw * 3u;
                    uint16_t *drow = &frame_buf[dy * LW];
                    for (int dx = x0; dx < x1; dx++) {
                        int sxi = (int)((dx - ox) * inv);
                        if (sxi < 0) sxi = 0; else if (sxi >= iw) sxi = iw - 1;
                        const uint8_t *p = srow + sxi * 3;
                        drow[dx] = rgb565(p[0], p[1], p[2]);
                    }
                }
            } else {
                draw_text(180, 320, "IMPOSSIBILE APRIRE L'IMMAGINE", 3, 255, 160, 140, 255);
                draw_text(180, 380, "FORMATI SUPPORTATI: JPG, PNG, BMP, GIF", 2, 190, 220, 255, 240);
            }

            if (fade) {
                /* cross-fade from the previous photo: 8 steps, ~0.3 s */
                static uint16_t next_frame[LW * LH];
                memcpy(next_frame, frame_buf, sizeof(next_frame));
                for (int step = 1; step < 8; step++) {
                    int a = step * 32, b = 256 - a;
                    for (int i = 0; i < LW * LH; i++) {
                        unsigned o = prev_frame[i], n = next_frame[i];
                        unsigned r = (((o >> 11) * b + (n >> 11) * a) >> 8);
                        unsigned g = ((((o >> 5) & 63) * b + ((n >> 5) & 63) * a) >> 8);
                        unsigned bl = (((o & 31) * b + (n & 31) * a) >> 8);
                        frame_buf[i] = (uint16_t)((r << 11) | (g << 5) | bl);
                    }
                    blit_fb();
                    usleep(20000);
                }
                memcpy(frame_buf, next_frame, sizeof(next_frame));
                fade = 0;
            }
            if (slideshow) {
                /* small badge only: the photos stay clean */
                char badge[48];
                snprintf(badge, sizeof(badge), "PRESENTAZIONE  %u S   X:STOP  SU/GIU:VELOCITA", slide_ms[slide_speed] / 1000);
                fill_rect(0, LH - 44, LW, 44, 8, 16, 30, 150);
                draw_text(32, LH - 32, badge, 2, 210, 232, 255, 230);
            } else if (osd_on) {
                const char *bn = strrchr(gallery[cur_idx], '/');
                const char *name = bn ? bn + 1 : gallery[cur_idx];
                char hdr[96], meta[96];
                fill_rect(0, 0, LW, 62, 8, 16, 30, 195);
                snprintf(hdr, sizeof(hdr), "FOTO  [%d / %d]  %s", cur_idx + 1, gal_cnt, name);
                draw_text(32, 18, hdr, 3, 255, 255, 255, 255);

                fill_rect(0, LH - 78, LW, 78, 8, 16, 30, 200);
                snprintf(meta, sizeof(meta), "%dx%d   ZOOM: %d%%   %s",
                         iw, ih, (int)(zoom_vals[zoom_idx] * 100.0f),
                         fill_mode ? "RIEMPI" : "ADATTA");
                draw_text(32, LH - 64, meta, 2, 140, 220, 255, 245);
                draw_text(32, LH - 32,
                          "L1/R1:FOTO   SU/GIU:ZOOM   X:PRESENTAZIONE   QUAD:ADATTA   TRI:INFO   O:ESCI",
                          2, 210, 232, 255, 230);
            }
            blit_fb();
            need_draw = 0;
        }

        int key = poll_key();
        if (slideshow) {
            if (key == 92 || key == 3 || key == 6) break;
            if (key == 114 || key == 82) {             /* Up / Down: speed */
                slide_speed = key == 114 ? (slide_speed > 0 ? slide_speed - 1 : 0) : (slide_speed < 2 ? slide_speed + 1 : 2);
                slide_at = now_ms() + slide_ms[slide_speed];
                need_draw = 1;
            } else if (key == 167 || key == 5 || key == 168 || key == 117 || key == 118 || key == 81 || key == 83) {
                slideshow = 0;                          /* any other key stops it */
                need_draw = 1;
            } else if ((int)(now_ms() - slide_at) >= 0 && gal_cnt > 1) {
                memcpy(prev_frame, frame_buf, sizeof(prev_frame));
                cur_idx = (cur_idx + 1) % gal_cnt;
                need_load = 1;
                fade = 1;
                slide_at = now_ms() + slide_ms[slide_speed];
            }
            usleep(16000);
            continue;
        }
        if (key == 92 || key == 3 || key == 6) break; /* Circle / HOME / Start -> Exit */
        else if (key == 167) {                          /* X: start the slideshow */
            slideshow = 1;
            fill_mode = 0; zoom_idx = 0; pan_x = 0; pan_y = 0;
            slide_at = now_ms() + slide_ms[slide_speed];
            need_draw = 1;
        }
        else if (key == 118 || (key == 81 && zoom_idx == 0)) { /* R1 or Right -> Next photo */
            cur_idx = (cur_idx + 1) % gal_cnt;
            need_load = 1;
        } else if (key == 117 || (key == 83 && zoom_idx == 0)) { /* L1 or Left -> Prev photo */
            cur_idx = (cur_idx - 1 + gal_cnt) % gal_cnt;
            need_load = 1;
        } else if (key == 81 && zoom_idx > 0) { pan_x -= 120; need_draw = 1; }
        else if (key == 83 && zoom_idx > 0) { pan_x += 120; need_draw = 1; }
        else if (key == 114) { if (zoom_idx < 3) { zoom_idx++; need_draw = 1; } } /* Up: Zoom in */
        else if (key == 82)  { if (zoom_idx > 0) { zoom_idx--; need_draw = 1; } } /* Down: Zoom out */
        else if (key == 168) { fill_mode = !fill_mode; zoom_idx = 0; pan_x = 0; pan_y = 0; need_draw = 1; } /* Square */
        else if (key == 5)   { osd_on = !osd_on; need_draw = 1; } /* Triangle: Toggle OSD */
        usleep(16000);
    }

    if (img) stbi_image_free(img);
    for (int i = 0; i < gal_cnt; i++) free(gallery[i]);
    return 0;
}

#ifdef PSP_VIDEO_FFMPEG
#include "psp_video_av.h"
#endif
#ifdef PSP_AUDIO_FFMPEG
#include "psp_audio_av.h"
#endif

#ifdef PSP_AUDIO_FFMPEG
#include "psp_xmb_assets.h"
#endif

int main(int argc, char **argv) {
    if (argc < 3) return 1;
#ifdef PSP_AUDIO_FFMPEG
    /* XMB game extras: no display, no input */
    if (strcmp(argv[1], "--xmb-assets") == 0) return xa_main(argc, argv);
#endif
    signal(SIGUSR1, media_on_usr1);
    fb_fd = open("/dev/fb0", O_RDWR);
    if (fb_fd < 0) return 1;
    fb_mem = (uint16_t *)mmap(NULL, PW * PH * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb_mem == MAP_FAILED) { fb_mem = NULL; close(fb_fd); return 1; }
    gpio_init();
    int rc = 0;
    if (strcmp(argv[1], "--music") == 0) {
#ifdef PSP_AUDIO_FFMPEG
        /* Keep the established MP3 visualizer/EQ controls; route WAV and all
         * additional formats through the general decoder and MIDI synth. */
        rc = has_ext_ci(argv[2], ".mp3") ? run_music_player(argv[2]) : run_av_music_player(argv[2]);
#else
        rc = run_music_player(argv[2]);
#endif
    }
    else if (strcmp(argv[1], "--video") == 0) {
#ifdef PSP_VIDEO_FFMPEG
        rc = run_av_video(argv[2]);
#else
        rc = run_video_player(argv[2], 0);
#endif
    }
    else if (strcmp(argv[1], "--preview") == 0) rc = run_video_player(argv[2], 1);
    else if (strcmp(argv[1], "--photo") == 0) rc = run_photo_viewer(argv[2]);
    munmap(fb_mem, PW * PH * 2);
    close(fb_fd);
    if (media_bg_ok) unlink(MEDIA_BG_FILE);   /* only the music player owns it */
    return rc;
}
