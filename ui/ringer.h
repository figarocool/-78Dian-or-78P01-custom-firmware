/*
 * ringer.h - incoming call ringer: looping ringtone, vibration pattern and
 * audio profiles (NORMALE ... SILENZIOSO).
 *
 * ringer_tick() runs every main-loop iteration. It rings while the modem
 * reports RING and the call is neither answered nor rejected, and restores
 * the user's volume/speaker afterwards. Ringtones are 44.1 kHz 16-bit WAVs
 * (stock Android ringtones converted at build time, see build_firmware.py),
 * plus a synthesized one that needs no file and a user file
 * (/mnt/internal/PSP/SUONERIA.WAV or /persist/ringtone.wav).
 */
#ifndef RINGER_H
#define RINGER_H

#define RINGTONE_COUNT 12
static int opt_ringtone = 1; /* Sony Ericsson Z1010 default ringtone */
static const char *const ringtone_names[RINGTONE_COUNT] = {
    "CLASSICA (SINTETIZZATA)", "SONY ERICSSON (Z1010)", "CELESTA (Z1010)", "GREETING (Z1010)",
    "CRAZYFISH (ANDROID)", "RING CLASSIC", "RING DIGITAL",
    "RING SYNTH", "BACKROAD", "CRAYON ROCK", "CHAMPAGNE", "PERSONALIZZATA (DA FILE)"
};
static const char *const ringtone_files[RINGTONE_COUNT] = {
    0,
    "/system/share/pspphone/ringtones/SONY_ERICSSON.WAV",
    "/system/share/pspphone/ringtones/CELESTA.WAV",
    "/system/share/pspphone/ringtones/GREETING.WAV",
    "/system/share/pspphone/ringtones/CRAZYFISH.WAV",
    "/system/share/pspphone/ringtones/RING_CLASSIC.WAV",
    "/system/share/pspphone/ringtones/RING_DIGITAL.WAV",
    "/system/share/pspphone/ringtones/RING_SYNTH.WAV",
    "/system/share/pspphone/ringtones/BACKROAD.WAV",
    "/system/share/pspphone/ringtones/CRAYON_ROCK.WAV",
    "/system/share/pspphone/ringtones/CHAMPAGNE.WAV",
    0,
};

/* Per profile: ring sound, vibration (-1 = follow the VIBRAZIONE option),
 * ring volume (-1 = user volume). Same order as p_profiles[]. */
static const struct { signed char ring, vib, vol; } ring_profiles[8] = {
    { 1, -1, -1 }, /* NORMALE */
    { 0,  1, -1 }, /* RIUNIONE: vibration only */
    { 1,  1,  7 }, /* IN AUTO: loud + vibration */
    { 1,  1,  7 }, /* ESTERNO: loud + vibration */
    { 1, -1, -1 }, /* VIVAVOCE: answers on the loudspeaker */
    { 1, -1, -1 }, /* CASA */
    { 1,  1,  3 }, /* UFFICIO: low + vibration */
    { 0,  0, -1 }, /* SILENZIOSO */
};

static int ringer_active = 0;   /* 1 = ringing an incoming call, 2 = preview */
static int ringer_muted = 0;    /* user silenced this call */
static int ringer_saved_vol = -1, ringer_saved_spk = -1;
static int ringer_step = 0;
static unsigned ringer_step_end = 0, ringer_vib_next = 0, ringer_preview_end = 0;
static int ringer_vib_on = 0, ringer_wav = 0;

/* Classic electromechanical-like bell: fast trill bursts, then a pause.
 * { f1, f2, ms }, f1 == 0 is silence. */
static const short ring_synth[][3] = {
    { 1300, 1600, 1000 }, { 0, 0, 250 }, { 1300, 1600, 1000 }, { 0, 0, 1800 },
};
#define RING_SYNTH_STEPS (int)(sizeof(ring_synth) / sizeof(ring_synth[0]))

static void ringer_vibrate(int on) {
    if (!pwrap_mmio || ringer_vib_on == on) return;
    ringer_vib_on = on;
    hw_vibr_ticks = 0;
    pmic_wrap_write(pwrap_mmio, 0x0542, on ? 0x8000 : 0x0000);
}

/* User choice per profile (Impostazioni > Audio > AVVISO): 0 = profile
 * default, 1 ring + vibration, 2 ring only, 3 vibration only, 4 silent.
 * Saved packed 4 bits per profile in psp_cfg_t.ring_modes. */
static unsigned char ring_mode[8];
static const char *const ring_mode_names[5] = {
    "PREDEFINITO", "SUONERIA + VIBRAZIONE", "SOLO SUONERIA", "SOLO VIBRAZIONE", "SILENZIOSO"
};

static int ringer_profile_ring(void) {
    int m = ring_mode[p_profile & 7];
    if (m) return m == 1 || m == 2;
    return ring_profiles[p_profile & 7].ring;
}

static int ringer_profile_vib(void) {
    int m = ring_mode[p_profile & 7];
    if (m) return m == 1 || m == 3;
    int v = ring_profiles[p_profile & 7].vib;
    return v < 0 ? opt_vibrate : v;
}

static const char *ringer_mode_str(void) {
    int m = ring_mode[p_profile & 7];
    if (m) return ring_mode_names[m];
    int r = ring_profiles[p_profile & 7].ring, v = ringer_profile_vib();
    return r ? (v ? "SUONERIA + VIBRAZIONE" : "SOLO SUONERIA") : (v ? "SOLO VIBRAZIONE" : "SILENZIOSO");
}

static void ringer_open_wav(void) {
    const char *f = ringtone_files[opt_ringtone % RINGTONE_COUNT];
    ringer_wav = 0;
    if (opt_ringtone == RINGTONE_COUNT - 1) {
        wav_play("/persist/ringtone.wav");        /* set from the file manager */
        if (!wav_map) wav_play("/mnt/internal/PSP/SUONERIA.WAV");
    } else if (f) {
        wav_play(f);
    }
    if (wav_map) ringer_wav = 1;
}

static void ringer_begin(int mode, unsigned now) {
    ringer_active = mode;
    ringer_step = -1;
    ringer_step_end = now;
    ringer_vib_next = now;
    if (ringer_saved_vol < 0) {
        ringer_saved_vol = audio_vol;
        ringer_saved_spk = audio_spk_on;
    }
    int vol = ring_profiles[p_profile & 7].vol;
    if (vol >= 0) au_ctl_write("Master Playback Volume", vol);
    au_ctl_write("Speaker Playback Switch", 1);   /* always: the driver state may differ from audio_spk_on */
    snd_samples_left = 0;
    ringer_wav = 0;
    if (mode == 2 || ringer_profile_ring()) ringer_open_wav();
}

static void ringer_end(void) {
    if (!ringer_active) return;
    ringer_active = 0;
    snd_samples_left = 0;
    if (ringer_wav) wav_close();
    ringer_wav = 0;
    ringer_vibrate(0);
    if (ringer_saved_vol >= 0) {
        au_ctl_write("Master Playback Volume", ringer_saved_vol);
        au_ctl_write("Speaker Playback Switch", ringer_saved_spk);
    }
    ringer_saved_vol = ringer_saved_spk = -1;
}

/* Silence the current call (volume key / O on the incoming screen). */
static void ringer_mute(void) {
    if (ringer_active != 1) return;
    ringer_muted = 1;
    ringer_end();
}

/* Preview the selected ringtone for 4 s from the settings menu. */
static void ringer_preview(void) {
    if (ringer_active == 1) return;
    ringer_end();
    unsigned now = now_ms();
    ringer_begin(2, now);
    ringer_preview_end = now + 4000u;
}

static void ringer_sound_tick(unsigned now) {
    if (ringer_wav) {
        /* Loop the file with a short pause between repetitions. */
        if (!wav_map) {
            if (ringer_step != -2) { ringer_step = -2; ringer_step_end = now + 400u; }
            else if ((int)(now - ringer_step_end) >= 0) { ringer_open_wav(); ringer_step = -1; }
        }
        return;
    }
    if ((int)(now - ringer_step_end) < 0) return;
    ringer_step = (ringer_step + 1) % RING_SYNTH_STEPS;
    const short *s = ring_synth[ringer_step];
    ringer_step_end = now + (unsigned)s[2];
    if (s[0] && audio_ok) {
        snd_freq1 = s[0];
        snd_freq2 = s[1];
        snd_phase1 = snd_phase2 = 0;
        snd_samples_left = (UI_RATE * s[2]) / 1000;
        snd_amp = 14000;
    }
}

static void ringer_tick(unsigned now) {
    int want = md_ringing && !md_call_answered && !opt_airplane;
    if (!md_ringing) ringer_muted = 0;
    if (ringer_active == 2) {
        if (want || (int)(now - ringer_preview_end) >= 0) ringer_end();
        else { ringer_sound_tick(now); return; }
    }
    if (!want || ringer_muted) { ringer_end(); return; }
    if (!ringer_active) ringer_begin(1, now);
    if (ringer_profile_ring()) ringer_sound_tick(now);
    /* Vibration: 800 ms on, 1200 ms off. */
    if (ringer_profile_vib() && (int)(now - ringer_vib_next) >= 0) {
        ringer_vibrate(!ringer_vib_on);
        ringer_vib_next = now + (ringer_vib_on ? 800u : 1200u);
    }
}

#endif
