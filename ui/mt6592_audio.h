/*
 * mt6592_audio.h - firmware UI sounds through the kernel ALSA driver.
 *
 * The audio hardware (MT6592 AFE, MT6322 codec, GPIO 119 speaker amp) belongs
 * to sound/arm/mt6592-afe.c, which reproduces the stock power sequences. The UI
 * plays on PCM device 1 (AFE DL2, mixed in hardware with DL1 used by games)
 * with raw ALSA ioctls, opens it only while a sound is playing and sets
 * volume/speaker through the card's mixer controls.
 * The PMIC_WRAP helpers stay here for the vibrator and the battery gauge.
 */
#ifndef MT6592_AUDIO_H
#define MT6592_AUDIO_H

#include <linux/ioctl.h>
#include <sound/asound.h>

#define UI_RATE    44100
#define UI_PERIOD  1024
#define UI_BUFFER  8192
#define UI_TARGET  6144u /* frames kept queued (~140 ms, prevents UI frame-time underruns) */
#define UI_IDLE_CLOSE (UI_RATE * 3 / 2) /* close the PCM after 1.5 s of silence */

static volatile uint32_t *pwrap_mmio = (volatile uint32_t *)0;
static int audio_ok = 0;          /* ALSA card present */
static int audio_dma_running = 0; /* last write accepted by a running stream */
static int audio_vol = 5;         /* 0..7 (7 = MAX); 5 = stock headset gain */
static int audio_spk_on = 1;      /* 1 = speaker amp on, 0 = headphones only */

static int pcm_fd = -1;
static unsigned pcm_idle = 0;
static unsigned pcm_warmup = 0; /* silent lead-in frames on cold open so ext speaker amp unmutes before tone */

/* Sound synthesizer state */
static int snd_freq1 = 0, snd_freq2 = 0;
static int snd_phase1 = 0, snd_phase2 = 0;
static int snd_samples_left = 0;
static int snd_amp = 0;

/* ---- PMIC_WRAP WACS2 (vibrator, battery) ---- */

#ifndef PMIC_WAIT_SPINS
#define PMIC_WAIT_SPINS 10000 /* real PMIC_WRAP answers in a few microseconds */
#endif
static int pmic_wait(volatile uint32_t *pw, unsigned state) {
    for (int t = 0; t < PMIC_WAIT_SPINS; t++)
        if (((pw[0xa0 / 4] >> 16) & 7) == state) return 1;
    return 0;
}

static int pmic_read_checked(volatile uint32_t *pw, uint16_t reg, uint16_t *value) {
    if (!pw || !pmic_wait(pw, 0)) return 0;
    pw[0x9c / 4] = ((uint32_t)reg >> 1) << 16;
    if (!pmic_wait(pw, 6)) return 0;
    *value = (uint16_t)pw[0xa0 / 4];
    pw[0xa4 / 4] = 1;
    return 1;
}

static uint16_t pmic_wrap_read(volatile uint32_t *pw, uint16_t reg) {
    uint16_t value = 0;
    pmic_read_checked(pw, reg, &value);
    return value;
}

static void pmic_wrap_write(volatile uint32_t *pw, uint16_t reg, uint16_t val) {
    if (!pw || !pmic_wait(pw, 0)) return;
    pw[0x9c / 4] = (1u << 31) | (((uint32_t)reg >> 1) << 16) | (uint32_t)val;
    for (int t = 0; t < 10000; t++) if (((pw[0xa0 / 4] >> 16) & 7) == 0) break;
}

static void pmic_wrap_rmw(volatile uint32_t *pw, uint16_t reg, uint16_t val, uint16_t mask) {
    uint16_t cur;
    if (!pmic_read_checked(pw, reg, &cur)) return;
    pmic_wrap_write(pw, reg, (uint16_t)((cur & ~mask) | (val & mask)));
}

/* ---- ALSA ---- */

static void au_zero(void *p, unsigned n) { unsigned char *c = p; while (n--) *c++ = 0; }

/* Mixer control by name on card 0 (Master Playback Volume / Speaker Playback Switch). */
static void au_ctl_write(const char *name, long value) {
    int fd = (int)sc3(5, (long)"/dev/snd/controlC0", 2 /* O_RDWR */, 0);
    if (fd < 0) return;
    static struct snd_ctl_elem_value v;
    au_zero(&v, sizeof(v));
    v.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    for (int i = 0; name[i] && i < (int)sizeof(v.id.name) - 1; i++) v.id.name[i] = (unsigned char)name[i];
    v.value.integer.value[0] = value;
    sc3(54, fd, SNDRV_CTL_IOCTL_ELEM_WRITE, (long)&v);
    sc1(6, fd);
}

static void audio_gpio119_speaker(int on) {
    audio_spk_on = on ? 1 : 0;
    au_ctl_write("Speaker Playback Switch", audio_spk_on);
}

static void audio_apply_hw_volume(void) {
    if (audio_vol < 0) audio_vol = 0;
    if (audio_vol > 7) audio_vol = 7;
    au_ctl_write("Master Playback Volume", audio_vol);
}

static void hw_mask_set(struct snd_pcm_hw_params *p, int param, unsigned bit) {
    struct snd_mask *m = &p->masks[param - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    au_zero(m, sizeof(*m));
    m->bits[bit >> 5] = 1u << (bit & 31);
}

static void hw_int_set(struct snd_pcm_hw_params *p, int param, unsigned v) {
    struct snd_interval *i = &p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    i->min = i->max = v;
    i->integer = 1;
}

/* XMB game music (SND0.AT3 decoded to raw 44.1 kHz stereo S16), looped and
 * mixed under the menu sounds, like the PSP. */
static int16_t *bgm_map;
static unsigned bgm_frames, bgm_pos, bgm_bytes;
static unsigned bgm_fade;               /* fade-in, frames left */

static void bgm_stop(void) {
    if (bgm_map) sc3(91, (long)bgm_map, bgm_bytes, 0);
    bgm_map = 0;
}

static int bgm_play(const char *path) {
    bgm_stop();
    if (!audio_ok) return 0;
    int fd = (int)sc3(5, (long)path, 0, 0);
    if (fd < 0) return 0;
    long size = sc3(19, fd, 0, 2);
    long addr = size >= 4096 ? sc6(192, 0, size, 1 /* PROT_READ */, 2 /* MAP_PRIVATE */, fd, 0) : -1;
    sc1(6, fd);
    if (addr < 0 && addr >= -4095) return 0;
    bgm_map = (int16_t *)addr;
    bgm_bytes = (unsigned)size;
    bgm_frames = (unsigned)size / 4;
    bgm_pos = 0;
    bgm_fade = UI_RATE / 2;
    return 1;
}

static void pcm_close(void) {
    bgm_stop(); /* the audio device goes to a game or player */
    if (pcm_fd >= 0) sc1(6, pcm_fd);
    pcm_fd = -1;
    audio_dma_running = 0;
}

/* Like snd_pcm_hw_params_any() followed by set_*(): any value, then pin ours. */
static int pcm_open(void) {
    int fd = (int)sc3(5, (long)"/dev/snd/pcmC0D1p", 2 | 04000 | 02000000 /* O_RDWR|O_NONBLOCK|O_CLOEXEC */, 0);
    if (fd < 0) return 0;
    static struct snd_pcm_hw_params p;
    au_zero(&p, sizeof(p));
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; k++)
        for (int w = 0; w < 8; w++) p.masks[k].bits[w] = ~0u;
    for (int k = 0; k <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; k++) {
        p.intervals[k].min = 0;
        p.intervals[k].max = ~0u;
    }
    p.rmask = ~0u;
    p.info = ~0u;
    hw_mask_set(&p, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    hw_mask_set(&p, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    hw_mask_set(&p, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    hw_int_set(&p, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    hw_int_set(&p, SNDRV_PCM_HW_PARAM_RATE, UI_RATE);
    hw_int_set(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, UI_PERIOD);
    hw_int_set(&p, SNDRV_PCM_HW_PARAM_BUFFER_SIZE, UI_BUFFER);
    if (sc3(54, fd, SNDRV_PCM_IOCTL_HW_PARAMS, (long)&p) < 0 ||
        sc3(54, fd, SNDRV_PCM_IOCTL_PREPARE, 0) < 0) {
        sc1(6, fd);
        return 0;
    }
    pcm_fd = fd;
    pcm_idle = 0;
    pcm_warmup = audio_spk_on ? (UI_RATE / 36) : 0; /* ~28 ms warmup for GPIO119 speaker amp */
    return 1;
}

static void mt6592_audio_init(int mfd) {
    /* PMIC_WRAP stays mapped for the vibrator and the battery gauge. */
    if (mfd >= 0) {
        long pwaddr = sc6(192, 0, 4096, 3, 1, mfd, 0x1000d);
        if (!(pwaddr < 0 && pwaddr > -4096)) pwrap_mmio = (volatile uint32_t *)pwaddr;
    }
    int fd = (int)sc3(5, (long)"/dev/snd/controlC0", 0, 0);
    if (fd < 0) return;
    sc1(6, fd);
    audio_ok = 1;
    audio_apply_hw_volume();
    audio_gpio119_speaker(audio_spk_on);
}

static void audio_play_tone(int f1, int f2, int ms, int amp) {
    if (!audio_ok || !opt_tones) return;
    snd_freq1 = f1;
    snd_freq2 = f2;
    snd_samples_left = (UI_RATE * ms) / 1000;
    snd_amp = amp;
}

static void audio_play_xmb_click(void)   { audio_play_tone(1280, 0, 36, 8500); }
static void audio_play_xmb_confirm(void) { audio_play_tone(880, 1320, 50, 8500); }
static void audio_play_xmb_back(void)    { audio_play_tone(520, 0, 38, 7500); }

static void audio_play_dtmf(char ch) {
    int f1 = 697, f2 = 1209;
    if (ch=='1') { f1=697; f2=1209; } else if (ch=='2') { f1=697; f2=1336; } else if (ch=='3') { f1=697; f2=1477; }
    else if (ch=='4') { f1=770; f2=1209; } else if (ch=='5') { f1=770; f2=1336; } else if (ch=='6') { f1=770; f2=1477; }
    else if (ch=='7') { f1=852; f2=1209; } else if (ch=='8') { f1=852; f2=1336; } else if (ch=='9') { f1=852; f2=1477; }
    else if (ch=='*') { f1=941; f2=1209; } else if (ch=='0') { f1=941; f2=1336; } else if (ch=='#') { f1=941; f2=1477; }
    audio_play_tone(f1, f2, 95, 9500);
}

#include "wav_player.h"

/* Next stereo frame of the tone synthesizer / WAV player. */
static void audio_next_frame(int16_t *l, int16_t *r) {
    if (pcm_warmup > 0) {
        pcm_warmup--;
        *l = 0;
        *r = 0;
        return;
    }
    int16_t s = 0;
    if (snd_samples_left > 0) {
        int env = snd_amp;
        if (snd_samples_left < 220) env = (env * snd_samples_left) / 220;
        int v = (fast_sin(snd_phase1 >> 8) * env) >> 8;
        if (snd_freq2 > 0) v = (v + ((fast_sin(snd_phase2 >> 8) * env) >> 8)) >> 1;
        s = (int16_t)v;
        snd_phase1 += (snd_freq1 * 65536) / UI_RATE;
        if (snd_freq2 > 0) snd_phase2 += (snd_freq2 * 65536) / UI_RATE;
        snd_samples_left--;
    }
    int16_t right = s;
    if (wav_map) {
        s = (int16_t)le16(wav_map + wav_cursor);
        right = wav_channels == 2 ? (int16_t)le16(wav_map + wav_cursor + 2) : s;
        wav_cursor += 2 * wav_channels;
        if (wav_cursor == wav_end) { wav_close(); wav_status = "FINE FILE WAV"; }
    }
    if (bgm_map) {
        /* half level, under the menu sounds; fade in over 0.5 s */
        int g = bgm_fade ? 128 - (int)(bgm_fade * 128u / (UI_RATE / 2)) : 128;
        if (bgm_fade) bgm_fade--;
        int bl = (bgm_map[2 * bgm_pos] * g) >> 8, br = (bgm_map[2 * bgm_pos + 1] * g) >> 8;
        if (++bgm_pos >= bgm_frames) bgm_pos = 0;
        int ml = s + bl, mr = right + br;
        s = (int16_t)(ml > 32767 ? 32767 : (ml < -32768 ? -32768 : ml));
        right = (int16_t)(mr > 32767 ? 32767 : (mr < -32768 ? -32768 : mr));
    }
    *l = s;
    *r = right;
}

/* Keeps ~35 ms queued on DL2 while something plays; closes the PCM when quiet,
 * so the kernel can power the codec and the speaker amp down. */
static void mt6592_audio_pump(void) {
    if (!audio_ok) return;
    int active = snd_samples_left > 0 || wav_map || bgm_map;
    if (pcm_fd < 0) {
        if (!active || !pcm_open()) return;
    }
    snd_pcm_sframes_t delay = 0;
    long r = sc3(54, pcm_fd, SNDRV_PCM_IOCTL_DELAY, (long)&delay);
    if (r == -32 /* EPIPE: underrun */ || r == -86 /* ESTRPIPE */) {
        sc3(54, pcm_fd, SNDRV_PCM_IOCTL_PREPARE, 0);
        delay = 0;
    } else if (r < 0) {
        delay = 0;
    }
    if (delay < 0) delay = 0;
    /* Only silence left after 1.5 s: drop it and let the codec power down. */
    if (!active && pcm_idle >= UI_IDLE_CLOSE) { pcm_close(); return; }
    static int16_t buf[2 * UI_BUFFER];
    unsigned want = (unsigned)delay < UI_TARGET ? UI_TARGET - (unsigned)delay : 0;
    for (unsigned i = 0; i < want; i++) audio_next_frame(&buf[2 * i], &buf[2 * i + 1]);
    pcm_idle = active ? 0 : pcm_idle + want;
    unsigned done = 0;
    for (int tries = 0; done < want && tries < 4; tries++) {
        struct snd_xferi x = { 0, buf + 2 * done, want - done };
        r = sc3(54, pcm_fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, (long)&x);
        if (r == -32 || r == -86) { sc3(54, pcm_fd, SNDRV_PCM_IOCTL_PREPARE, 0); continue; }
        if (r < 0 || x.result <= 0) break;
        done += (unsigned)x.result;
    }
    audio_dma_running = done > 0;
}

static void audio_play_boot_chime(void) {
    if (!audio_ok || !opt_tones) return;
    wav_play("/persist/boot.wav");
    if (!wav_map) wav_play("/system/share/pspphone/boot.wav");
    if (wav_map) { mt6592_audio_pump(); return; }
    static const int notes[4] = { 523, 659, 784, 1046 };
    for (int i = 0; i < 4; i++) {
        audio_play_tone(notes[i], notes[i] / 2, 120, 10000);
        for (int t = 0; t < 6; t++) { mt6592_audio_pump(); sleep_ms(20); }
    }
}

#endif
