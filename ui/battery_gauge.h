/* Battery gauge: port of the stock MediaTek software fuel gauge (OAM,
 * SOC_BY_SW_FG in mediatek/kernel/drivers/power/battery_meter.c), with the
 * battery tables and constants read from the 78P01 Android kernel.
 *
 * The 78P01 has no gauge chip: the cell has only +, - and a thermistor, and
 * the MT6322 coulomb counter is not wired (fgauge_read_columb is a stub in the
 * stock HAL). Like Android, the gauge simulates one: a cell model (open
 * circuit voltage and internal resistance by depth of discharge, by
 * temperature) turns the measured voltage into a current, and that current is
 * integrated over time (oam_run). The shown percentage moves 1 % at a time
 * towards the estimate, only down while discharging and only up while
 * charging (oam_d_5).
 *
 * Start: the PMIC samples the cell voltage at power-on before the phone
 * draws current (AUXADC_ADC8, stock get_hw_ocv); it is checked against the
 * percentage saved at the last shutdown, as stock dod_init does with the RTC
 * spare register. With the cable plugged in the sample is taken while
 * charging and reads high, so then the saved value is used. Here the value is a file on /persist, so the normal boot and
 * power-off charging start from the same number. After a restart the PMIC
 * keeps the old power-on sample, so the saved value is used.
 *
 * The stock tables describe a new cell. An aged one has a higher internal
 * resistance, which makes the estimate read low while discharging and high
 * while charging. The charger current is measured (ISENSE over 68 mOhm), so
 * when it starts or stops the cell current changes by that amount in one
 * step: the voltage step over it is the real resistance. The ratio to the
 * table is kept (bg_r_scale) and saved with the percentage.
 *
 * Every minute a line goes to /persist/battery/log.csv (voltage, charger
 * current, temperature, estimate) to tune the cell model on this battery.
 *
 * Included from mt6592_hw.h before hw_poll_battery().
 */
#ifndef BATTERY_GAUGE_H
#define BATTERY_GAUGE_H

/* Stock fgauge profiles (battery_profile_t0/t2/t3, r_profile_t0/t2/t3 of the
 * 78P01 Android kernel), indexed by depth of discharge 0..100 %. */
static const uint16_t bg_ocv_tab[3][101] = {
    { /* 0 C, mV */
        4182, 4170, 4159, 4149, 4136, 4126, 4117, 4108, 4100, 4092,
        4086, 4075, 4067, 4056, 4046, 4036, 4022, 4013, 4005, 3997,
        3990, 3983, 3977, 3969, 3964, 3958, 3953, 3947, 3941, 3935,
        3929, 3922, 3915, 3908, 3901, 3894, 3887, 3878, 3872, 3865,
        3859, 3852, 3845, 3840, 3835, 3830, 3826, 3822, 3818, 3814,
        3811, 3807, 3805, 3802, 3800, 3797, 3795, 3793, 3790, 3789,
        3788, 3786, 3785, 3784, 3783, 3783, 3782, 3781, 3780, 3778,
        3777, 3775, 3773, 3771, 3769, 3765, 3763, 3760, 3757, 3754,
        3750, 3746, 3740, 3735, 3729, 3724, 3718, 3708, 3701, 3695,
        3690, 3686, 3683, 3679, 3672, 3664, 3647, 3616, 3567, 3505,
        3400
    },
    { /* 25 C, mV */
        4176, 4163, 4152, 4141, 4127, 4118, 4108, 4099, 4090, 4082,
        4075, 4065, 4056, 4047, 4037, 4029, 4020, 4011, 4001, 3994,
        3988, 3982, 3976, 3970, 3964, 3957, 3951, 3945, 3939, 3933,
        3928, 3923, 3916, 3911, 3906, 3901, 3895, 3890, 3885, 3877,
        3870, 3863, 3855, 3847, 3840, 3834, 3826, 3822, 3817, 3814,
        3810, 3807, 3804, 3800, 3797, 3795, 3793, 3791, 3788, 3787,
        3784, 3783, 3781, 3780, 3779, 3778, 3777, 3776, 3775, 3774,
        3773, 3771, 3769, 3767, 3765, 3762, 3758, 3755, 3751, 3745,
        3742, 3739, 3735, 3730, 3724, 3717, 3710, 3704, 3696, 3688,
        3685, 3683, 3680, 3676, 3672, 3665, 3651, 3615, 3567, 3504,
        3400
    },
    { /* 50 C, mV */
        4186, 4170, 4156, 4143, 4128, 4117, 4107, 4098, 4089, 4080,
        4071, 4060, 4052, 4044, 4036, 4028, 4020, 4013, 4003, 3996,
        3989, 3982, 3976, 3969, 3963, 3955, 3948, 3942, 3937, 3931,
        3924, 3918, 3913, 3907, 3902, 3898, 3892, 3886, 3881, 3875,
        3869, 3863, 3857, 3850, 3841, 3834, 3828, 3822, 3817, 3813,
        3809, 3805, 3802, 3799, 3796, 3794, 3791, 3789, 3786, 3784,
        3782, 3780, 3778, 3777, 3775, 3773, 3771, 3770, 3769, 3768,
        3767, 3765, 3759, 3752, 3748, 3745, 3742, 3738, 3734, 3729,
        3726, 3722, 3719, 3714, 3709, 3702, 3694, 3689, 3681, 3674,
        3671, 3668, 3665, 3663, 3659, 3652, 3638, 3605, 3543, 3481,
        3400
    },
};
static const uint16_t bg_r_tab[3][101] = {
    { /* 0 C, mOhm */
        236, 236, 240, 242, 246, 250, 253, 255, 257, 260,
        269, 279, 284, 286, 288, 288, 286, 286, 285, 285,
        283, 282, 281, 283, 285, 288, 292, 292, 291, 291,
        295, 289, 288, 286, 285, 282, 280, 276, 273, 269,
        267, 263, 261, 259, 257, 255, 256, 255, 255, 255,
        256, 255, 256, 256, 256, 257, 257, 257, 257, 257,
        258, 260, 261, 264, 269, 272, 277, 282, 291, 298,
        307, 318, 327, 337, 348, 362, 372, 383, 392, 406,
        416, 428, 447, 461, 478, 494, 515, 546, 570, 604,
        640, 682, 735, 800, 909, 1016, 1150, 1311, 1538, 1835,
        2104
    },
    { /* 25 C, mOhm */
        91, 91, 92, 90, 91, 91, 91, 92, 93, 94,
        95, 96, 96, 98, 98, 99, 101, 100, 100, 102,
        101, 103, 104, 105, 106, 107, 109, 108, 103, 105,
        110, 110, 114, 115, 116, 119, 121, 123, 124, 124,
        122, 120, 115, 110, 106, 103, 100, 99, 97, 98,
        96, 96, 93, 90, 90, 90, 91, 91, 91, 91,
        91, 93, 93, 92, 93, 94, 95, 95, 96, 96,
        97, 99, 101, 102, 104, 105, 106, 107, 108, 108,
        108, 110, 113, 112, 113, 112, 114, 116, 117, 118,
        122, 127, 134, 144, 154, 168, 177, 189, 212, 251,
        317
    },
    { /* 50 C, mOhm */
        55, 56, 56, 55, 55, 54, 55, 54, 55, 55,
        55, 56, 55, 56, 56, 56, 57, 56, 57, 57,
        58, 58, 58, 59, 59, 60, 60, 60, 62, 61,
        62, 64, 63, 64, 66, 67, 67, 69, 70, 70,
        71, 71, 69, 67, 63, 60, 59, 58, 56, 55,
        56, 56, 55, 55, 55, 56, 56, 55, 56, 56,
        57, 57, 58, 58, 59, 59, 58, 59, 58, 59,
        60, 59, 55, 53, 55, 55, 55, 56, 55, 55,
        55, 57, 57, 57, 58, 58, 58, 60, 60, 59,
        60, 63, 64, 66, 68, 72, 74, 74, 77, 85,
        91
    },
};

#ifndef BG_DIR
#define BG_DIR        "/persist/battery"
#endif
#define BG_SOC_FILE   BG_DIR "/soc"
#define BG_SOC_TMP    BG_DIR "/soc.tmp"
#define BG_LOG_FILE   BG_DIR "/log.csv"
#define BG_LOG_OLD    BG_DIR "/log.old.csv"
#define BG_LOG_MAX    (4L << 20)
#define BG_STEP_MS    10000   /* stock bat_thread period */
#define BG_D5_STEPS   4       /* stock d5_count: one 1 % step every 40 s */
#define BG_HW_OCV_TUNE 8      /* stock g_hw_ocv_tune_value, mV */
#define BG_POWERON_DELTA 20   /* stock dod_init tolerance (binary: cmp #19) */
#define BG_POWERON_LOW   5
#define BG_VBAT_DELTA    30   /* CUST_POWERON_DELTA_VBAT_TOLRANCE */
#define BG_VBAT_MAX      90   /* CUST_POWERON_MAX_VBAT_TOLRANCE */
#define BG_SYSTEM_OFF_MV 3400 /* stock SYSTEM_OFF_VOLTAGE: 0 % tracking */

static int bg_ready;            /* model initialised */
static int bg_temp = 25;        /* battery temperature used for the tables, C */
static int bg_qmax = 3161;      /* mAh, stock fgauge_get_Q_max(25) */
static int bg_d0;               /* depth of discharge at the start, 0.01 % */
static int bg_car1, bg_car2;    /* integrated model current, 0.1 mA*s */
static int bg_ocv1, bg_ocv2;    /* mV */
static int bg_r1, bg_r2;        /* mOhm */
static int bg_i2;               /* model current, 0.1 mA (+ discharge) */
static int bg_d2, bg_d3;        /* 0.01 % */
static int bg_d5 = -1;          /* shown depth of discharge, % */
static int bg_steps, bg_d5_count;
static int bg_vsum, bg_vn;
static unsigned bg_last_ms;
static int bg_saved_soc = -2;   /* last value written to the file */
static int bg_r_scale = 100;    /* measured / table resistance, % */
static int bg_start_ocv, bg_start_saved, bg_start_src; /* how it started, for the log */

/* Stock fgauge_construct_battery_profile: tables linear in temperature. */
static int bg_tab(const uint16_t t[3][101], int i) {
    int T = bg_temp;
    if (T <= 0) return t[0][i];
    if (T >= 50) return t[2][i];
    if (T <= 25) return t[0][i] + (t[1][i] - t[0][i]) * T / 25;
    return t[1][i] + (t[2][i] - t[1][i]) * (T - 25) / 25;
}

/* fgauge_read_d_by_v, in 0.01 % */
static int bg_d_by_v(int mv) {
    if (mv >= bg_tab(bg_ocv_tab, 0)) return 0;
    for (int i = 0; i < 100; i++) {
        int hi = bg_tab(bg_ocv_tab, i), lo = bg_tab(bg_ocv_tab, i + 1);
        if (mv >= lo) return hi == lo ? (i + 1) * 100 : i * 100 + (hi - mv) * 100 / (hi - lo);
    }
    return 10000;
}

/* fgauge_read_v_by_d, d in 0.01 % */
static int bg_v_by_d(int d) {
    if (d <= 0) return bg_tab(bg_ocv_tab, 0);
    if (d >= 10000) return bg_tab(bg_ocv_tab, 100);
    int i = d / 100, f = d % 100;
    int a = bg_tab(bg_ocv_tab, i), b = bg_tab(bg_ocv_tab, i + 1);
    return a + (b - a) * f / 100;
}

/* fgauge_read_r_bat_by_v: the R table shares the voltage column. */
static int bg_r_by_v(int mv) {
    int d = bg_d_by_v(mv);
    int i = d / 100, f = d % 100;
    if (i >= 100) return bg_tab(bg_r_tab, 100) * bg_r_scale / 100;
    int a = bg_tab(bg_r_tab, i), b = bg_tab(bg_r_tab, i + 1);
    return (a + (b - a) * f / 100) * bg_r_scale / 100;
}

/* fgauge_get_Q_max, as compiled in the stock kernel */
static int bg_q_max(int T) {
    if (T <= -10) return 3095;
    if (T <= 0) return 3095 + (T + 10) * 59 / 10;
    if (T <= 25) return 3154 + T * 7 / 25;
    if (T <= 50) return 3161 + (T - 25) * 2 / 25;
    return 3163;
}

/* mtk_imp_tracking: IR drop of the model current, mV (current in 0.1 mA) */
static int bg_imp_tracking(int mv, int i) {
    int v = mv, comp = 0;
    for (int k = 0; k < 5; k++) {
        comp = (i * bg_r_by_v(v) / 1000 + 5) / 10;
        v = mv + comp;
    }
    return (i * bg_r_by_v(v) / 1000 + 5) / 10;
}

static int bg_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* depth of discharge from the integrated charge, 0.01 % */
static int bg_d_by_car(int car) {
    return bg_clamp(bg_d0 + car / (bg_qmax * 36 / 10), 0, 10000);
}

/* ---- tiny file helpers (no libc) ---- */
static char *bg_put(char *o, char *e, const char *s) { while (*s && o < e) *o++ = *s++; return o; }
static char *bg_int(char *o, char *e, int v) {
    char t[12]; int n = 0;
    if (v < 0) { if (o < e) *o++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
    while (n && o < e) *o++ = t[--n];
    return o;
}

static int bg_read_saved(int *reboot, int *rscale) {
    char b[32];
    int fd = (int)sc3(5, (long)BG_SOC_FILE, 0, 0);
    if (fd < 0) return -1;
    long n = sc3(3, fd, (long)b, sizeof(b) - 1);
    sc1(6, fd);
    if (n <= 0) return -1;
    b[n] = 0;
    int v = 0, i = 0, any = 0;
    while (b[i] >= '0' && b[i] <= '9') { v = v * 10 + (b[i++] - '0'); any = 1; }
    *reboot = 0;
    for (; b[i] && (b[i] < '0' || b[i] > '9'); i++) if (b[i] == 'R') *reboot = 1;
    int r = 0;
    while (b[i] >= '0' && b[i] <= '9') r = r * 10 + (b[i++] - '0');
    if (r >= 70 && r <= 400) *rscale = r;
    return any && v <= 100 ? v : -1;
}

/* flag: 'R' restart (the PMIC power-on sample will be stale), 'O' power off,
 * 'U' running (a crash or a pulled battery leaves this one). */
static void bg_write_saved(int soc, char flag) {
    char b[24], *o = b, *e = b + sizeof(b) - 1;
    o = bg_int(o, e, soc); *o++ = ' '; *o++ = flag; *o++ = ' ';
    o = bg_int(o, e, bg_r_scale); *o++ = '\n';
    sc3(39, (long)BG_DIR, 0755, 0);
    int fd = (int)sc3(5, (long)BG_SOC_TMP, 01101, 0644);
    if (fd < 0) return;
    long w = sc3(4, fd, (long)b, o - b);
    sc1(118, fd); /* fsync */
    sc1(6, fd);
    if (w == o - b) sc3(38, (long)BG_SOC_TMP, (long)BG_SOC_FILE, 0);
    bg_saved_soc = soc;
}

static void bg_log(int vbat, int screen_on) {
    static unsigned last;
    unsigned now = now_ms();
    if (last && now - last < 60000) return;
    last = now ? now : 1;
    int isense = hw_read_battery_adc(6, 0x0716, 7200);
    char b[160], *o = b, *e = b + sizeof(b) - 1;
    static int header_done;
    sc3(39, (long)BG_DIR, 0755, 0);
    int fd = (int)sc3(5, (long)BG_LOG_FILE, 02101 /* O_WRONLY|O_CREAT|O_APPEND */, 0644);
    if (fd < 0) return;
    long size = sc3(19, fd, 0, 2);
    if (size > BG_LOG_MAX) {
        sc1(6, fd);
        sc3(38, (long)BG_LOG_FILE, (long)BG_LOG_OLD, 0);
        fd = (int)sc3(5, (long)BG_LOG_FILE, 02101, 0644);
        if (fd < 0) return;
        size = 0;
    }
    if (size == 0 || !header_done) {
        o = bg_put(o, e, size == 0 ? "ms,vbat,isense,temp,chg,screen,i2_01ma,d2,d3,soc,r_scale,start_ocv,start_saved,start_src\n" : "# boot\n");
        header_done = 1;
    }
    o = bg_int(o, e, (int)now); *o++ = ',';
    o = bg_int(o, e, vbat); *o++ = ',';
    o = bg_int(o, e, isense); *o++ = ',';
    o = bg_int(o, e, bg_temp); *o++ = ',';
    o = bg_int(o, e, chg_state); *o++ = ',';
    o = bg_int(o, e, screen_on); *o++ = ',';
    o = bg_int(o, e, bg_i2); *o++ = ',';
    o = bg_int(o, e, bg_d2); *o++ = ',';
    o = bg_int(o, e, bg_d3); *o++ = ',';
    o = bg_int(o, e, 100 - bg_d5); *o++ = ',';
    o = bg_int(o, e, bg_r_scale); *o++ = ',';
    o = bg_int(o, e, bg_start_ocv); *o++ = ',';
    o = bg_int(o, e, bg_start_saved); *o++ = ',';
    o = bg_int(o, e, bg_start_src); *o++ = '\n';
    sc3(4, fd, (long)b, o - b);
    sc1(6, fd);
}

static int bg_read_temp(void) {
    int t = hw_battery_temperature(hw_read_battery_adc(5, 0x071a, 1800));
    return (t == 255 || t < -20 || t > 70) ? 25 : t;
}

static int bg_vbat_avg(int n) {
    int sum = 0, k = 0;
    for (int i = 0; i < n; i++) {
        int v = hw_read_battery_adc(7, 0x0714, 7200);
        if (v >= 2800 && v <= 4600) { sum += v; k++; }
    }
    return k ? sum / k : -1;
}

/* oam_init + dod_init */
static void bg_init(void) {
    int vbat = bg_vbat_avg(5);
    if (vbat < 0) return;
    bg_temp = bg_read_temp();
    bg_qmax = bg_q_max(bg_temp);

    uint16_t raw = 0;
    int ocv = -1;
    if (pmic_read_checked(pwrap_mmio, 0x0724, &raw) && (raw & 0x8000u))
        ocv = (int)((raw & 0x7fffu) * 7200u / 32768u) + BG_HW_OCV_TUNE;
    if (ocv < 3000 || ocv > 4500) ocv = vbat;
    int cap_v = 100 - (bg_d_by_v(ocv) + 50) / 100;
    int vbat_cap = 100 - (bg_d_by_v(vbat) + 50) / 100;
    uint16_t chr = 0;
    int charger = pmic_read_checked(pwrap_mmio, 0x0000, &chr) && ((chr >> 5) & 1);
    /* stock oam_init: cable plugged in and ZCV far from VBAT -> use VBAT */
    if (charger && ((cap_v == 100 && vbat_cap < BG_VBAT_MAX) ||
                    (cap_v - vbat_cap > BG_VBAT_DELTA || vbat_cap - cap_v > BG_VBAT_DELTA))) {
        ocv = vbat; cap_v = vbat_cap;
    }

    int reboot = 0, saved = bg_read_saved(&reboot, &bg_r_scale), soc = cap_v;
    bg_start_ocv = ocv; bg_start_saved = saved; bg_start_src = 0;
    if (saved > 0 && (reboot || charger)) {
        /* Restart: the PMIC sample is old. Cable plugged in: it was taken
         * while charging (seen: 3806 mV at a real 20 %, read as 49 %).
         * Starting low is safe, the charge brings it up. */
        soc = saved; bg_start_src = 2;
    } else if (saved > 0) {
        /* stock dod_init (78P01 build) */
        int diff = saved - cap_v;
        if (diff >= 0 && diff < BG_POWERON_DELTA && cap_v > BG_POWERON_LOW) {
            if (diff > BG_POWERON_DELTA * 2 / 3) soc = (saved * 2 + cap_v) / 3;
            else if (diff > BG_POWERON_DELTA / 2) soc = (saved + cap_v) / 2;
            else soc = saved;
            bg_start_src = 1;
        } else if (diff < 0 && -diff < BG_POWERON_DELTA && cap_v > BG_POWERON_LOW) {
            soc = (saved == 1 && cap_v >= 4) ? 4 : saved;
            bg_start_src = 1;
        }
    }
    if (soc == 0 && charger) soc = 1;

    bg_d5 = 100 - soc;
    bg_d0 = bg_d5 * 100;
    bg_ocv1 = bg_ocv2 = bg_v_by_d(bg_d0);
    bg_r1 = bg_r2 = bg_r_by_v(ocv);
    bg_car1 = bg_car2 = 0;
    bg_d2 = bg_d3 = bg_d0;
    bg_steps = bg_d5_count = 0;
    bg_vsum = bg_vn = 0;
    bg_last_ms = now_ms();
    bg_ready = 1;
    bg_write_saved(soc, 'U');
}

/* Charger reported full: anchor the model at 0 % depth of discharge
 * (stock battery_meter_reset after the 100 % tracking). */
static void bg_anchor_full(void) {
    bg_d0 = 0; bg_car1 = bg_car2 = 0;
    bg_ocv1 = bg_ocv2 = bg_v_by_d(0);
    bg_r1 = bg_r2 = bg_r_by_v(bg_ocv1);
}

/* oam_run, once per BG_STEP_MS with the voltage averaged since the last step */
static void bg_step(int vbat, int dt_s) {
    int T = bg_read_temp();
    if (T != bg_temp) {
        bg_temp = T;
        bg_qmax = bg_q_max(T);
        bg_r1 = bg_r_by_v(bg_ocv1);
        bg_ocv2 = bg_v_by_d(bg_d2);
        bg_r2 = bg_r_by_v(bg_ocv2);
    }
    int i1 = (bg_ocv1 - vbat) * 10000 / (bg_r1 > 0 ? bg_r1 : 100);
    int i2 = (bg_ocv2 - vbat) * 10000 / (bg_r2 > 0 ? bg_r2 : 100);
    bg_i2 = i2;
    bg_car1 += i1 * dt_s;
    bg_car2 += i2 * dt_s;
    bg_d2 = bg_d_by_car(bg_car2);
    bg_ocv1 = vbat + bg_imp_tracking(vbat, i2);
    bg_d3 = bg_d_by_v(bg_ocv1);
    bg_r1 = bg_r_by_v(bg_ocv1);
    bg_ocv2 = bg_v_by_d(bg_d2);
    bg_r2 = bg_r_by_v(bg_ocv2);

    int charging = i1 < 0 || i2 < 0;
    int d3 = (bg_d3 + 50) / 100;
    int full = chg_state == 2;
    int empty = !charging && chg_state != 1 && vbat < BG_SYSTEM_OFF_MV;
    if (++bg_d5_count >= BG_D5_STEPS || full || empty) {
        bg_d5_count = 0;
        if (full) {                               /* stock 100 % tracking */
            if (bg_d5 > 0) bg_d5--;
            if (bg_d5 == 0) bg_anchor_full();
        } else if (empty) {                       /* stock 0 % tracking */
            if (bg_d5 < 100) bg_d5++;
        } else if (!charging) {
            if (d3 > bg_d5) bg_d5++;
        } else {
            if (bg_d5 > d3) bg_d5--;
        }
    }
}

/* Charger start/stop: R = voltage step / charger current. */
static void bg_learn_r(int vbat) {
    static int prev_v = -1, prev_i = 0, prev_chg = -1;
    static unsigned prev_ms;
    unsigned now = now_ms();
    int chg = chg_state == 1;
    int i_ma = 0;
    if (chg) {
        int isense = hw_read_battery_adc(6, 0x0716, 7200);
        i_ma = isense > vbat ? (isense - vbat) * 1000 / 68 : 0;
    }
    if (prev_v > 0 && prev_chg >= 0 && chg != prev_chg && now - prev_ms <= 3000) {
        int di = chg ? i_ma : prev_i;            /* the charger current that appeared/vanished */
        int dv = chg ? vbat - prev_v : prev_v - vbat;
        if (di >= 300 && dv > 0) {
            int r = dv * 1000 / di;              /* mOhm */
            int table = 0;
            { int keep = bg_r_scale; bg_r_scale = 100; table = bg_r_by_v(bg_ocv1); bg_r_scale = keep; }
            if (table > 0 && r > 40 && r < 1000) {
                int scale = bg_clamp(r * 100 / table, 70, 400);
                static int learned;              /* the first step replaces the default */
                bg_r_scale = learned++ ? (bg_r_scale + scale + 1) / 2 : scale;
                bg_r1 = bg_r_by_v(bg_ocv1);
                bg_r2 = bg_r_by_v(bg_ocv2);
                bg_write_saved(bg_clamp(100 - bg_d5, 0, 100), 'U');
            }
        }
    }
    prev_v = vbat; prev_i = i_ma; prev_chg = chg; prev_ms = now;
}

/* Called from hw_poll_battery() with each fresh VBAT sample. */
static void bg_poll(int vbat, int screen_on) {
    if (!bg_ready) { bg_init(); if (!bg_ready) return; }
    bg_learn_r(vbat);
    bg_vsum += vbat; bg_vn++;
    unsigned now = now_ms();
    unsigned dt = now - bg_last_ms;
    if (dt >= BG_STEP_MS) {
        bg_last_ms = now;
        int v = bg_vsum / bg_vn;
        bg_vsum = bg_vn = 0;
        bg_step(v, dt > 600000u ? 600 : (int)(dt / 1000));
        bg_log(v, screen_on);
    }
    hw_bat_pct = bg_clamp(100 - bg_d5, 0, 100);
    if (hw_bat_pct != bg_saved_soc) bg_write_saved(hw_bat_pct, 'U');
}

/* "3.81 V A RIPOSO, 25 C": the model's open circuit voltage */
static const char *bg_status_text(void) {
    static char b[40];
    char *o = b, *e = b + sizeof(b) - 1;
    if (!bg_ready) return "IN AVVIO";
    int mv = bg_ocv1;
    o = bg_int(o, e, mv / 1000); o = bg_put(o, e, ".");
    if ((mv % 1000) / 10 < 10) o = bg_put(o, e, "0");
    o = bg_int(o, e, (mv % 1000) / 10);
    o = bg_put(o, e, " V A RIPOSO, ");
    o = bg_int(o, e, bg_temp);
    o = bg_put(o, e, " C");
    *o = 0;
    return b;
}

/* Before a restart or power off: keep the percentage for the next start. */
static void bg_shutdown(int reboot) {
    if (bg_ready) bg_write_saved(bg_clamp(100 - bg_d5, 0, 100), reboot ? 'R' : 'O');
    sc1(36, 0); /* sync */
}

#endif
