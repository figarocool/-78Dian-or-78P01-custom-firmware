/*
 * mt6592_hw.h - Reverse-engineered MUCH Snail 78P01 hardware drivers:
 *   1. Analog Joystick via MT6592 AUXADC (0x11001000, ch 0 & ch 1 from mtkadc @ 0x39d88c)
 *   2. LCD Backlight via MT6592 DISP_BLS (0x1400A000, PWM_DUTY @ +0xA0, 0..1023)
 *   3. Vibrator via MT6322 PMIC VIBR LDO (0x0566 / 0x0542)
 *   4. Real Battery Voltage & % via MT6322 PMIC AUXADC ch 7 (VBAT: 0x0758 / 0x076E)
 */
#ifndef MT6592_HW_H
#define MT6592_HW_H

static volatile uint32_t *auxadc_mmio = (volatile uint32_t *)0;
static volatile uint32_t *bls_mmio    = (volatile uint32_t *)0;

static int hw_joy_ok = 0;
static int hw_joy_cx = 128, hw_joy_cy = 128;
static int hw_joy_x = 128, hw_joy_y = 128;
static int hw_bls_level = 1; /* 0..4 -> 20%, 40%, 60%, 80%, 100% */


static int hw_vibr_ticks = 0;
static int opt_vibrate = 1;

static void mt6592_hw_init(int mfd) {
    if (mfd < 0) return;
    long aaddr = sc6(192, 0, 4096, 3, 1, mfd, 0x11001); /* AUXADC 0x11001000 */
    if (!(aaddr < 0 && aaddr > -4096)) auxadc_mmio = (volatile uint32_t *)aaddr;
    long baddr = sc6(192, 0, 4096, 3, 1, mfd, 0x1400A); /* DISP_BLS 0x1400A000 */
    if (!(baddr < 0 && baddr > -4096)) bls_mmio = (volatile uint32_t *)baddr;
    if (pwrap_mmio) {
        pmic_wrap_write(pwrap_mmio, 0x0566, 0x00A0); /* VIBR 2.8V */
        pmic_wrap_write(pwrap_mmio, 0x0542, 0x0000); /* VIBR OFF */
    }
}

/* 1. LCD Backlight (DISP_BLS PWM_DUTY @ 0x1400A0A0) */
static void hw_set_backlight_level(int lvl) {
    static const uint32_t duties[5] = { 180, 380, 600, 820, 1023 };
    hw_bls_level = lvl % 5;
    if (hw_bls_level < 0) hw_bls_level += 5;
    if (bls_mmio) bls_mmio[0xA0 / 4] = duties[hw_bls_level];
}

/* 2. Vibrator (MT6322 VIBR LDO @ 0x0542) */
static void hw_vibrate_pulse(int frames) {
    if (!opt_vibrate || !pwrap_mmio) return;
    pmic_wrap_write(pwrap_mmio, 0x0542, 0x8000);
    hw_vibr_ticks = frames;
}

static void hw_vibrate_tick(void) {
    if (hw_vibr_ticks > 0) {
        if (--hw_vibr_ticks == 0 && pwrap_mmio) {
            pmic_wrap_write(pwrap_mmio, 0x0542, 0x0000);
        }
    }
}

/* 3. Real Battery Voltage & % via MT6322 PMIC AUXADC ch 7 (VBAT) */
/* Stock fgauge_get_profile(25), indexed by depth of discharge. */
static const uint16_t stock_mv[101] = {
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
};

static int battery_estimate(int mv) {
    for (int i = 0; i < 100; i++)
        if (2 * mv >= stock_mv[i] + stock_mv[i + 1]) return 100 - i;
    return 0;
}

static int filtered_mv;
static void hw_poll_battery(void) {
    hw_bat_pct = -1;
    if (!pwrap_mmio) return;
    pmic_wrap_write(pwrap_mmio, 0x0758, 0x0080); /* trigger ch 7 */
    for (int t = 0; t < 200; t++) {
        uint16_t v = pmic_wrap_read(pwrap_mmio, 0x076E);
        if (v & 0x8000u) {
            int raw = (int)(v & 0x0FFFu);
            int mv = (raw * 7200) / 4096;
            if (mv >= 2800 && mv <= 4600) {
                filtered_mv = filtered_mv ? (3 * filtered_mv + mv + 2) / 4 : mv;
                hw_bat_pct = battery_estimate(filtered_mv);
            }
            break;
        }
    }
}

static void recalibrate_indicator(void) {
    filtered_mv = 0;
    hw_poll_battery();
}

/* 4. Analog Joystick via MT6592 AUXADC (ch 0 = X, ch 1 = Y, 0..255) */
static int auxadc_read_ch(int ch) {
    if (!auxadc_mmio || ch < 0 || ch > 15) return -1;
    uint32_t bit = (1u << ch);
    auxadc_mmio[0x008 / 4] = bit; /* CON1_CLR */
    auxadc_mmio[0x00C / 4] = bit; /* CON1_SET */
    for (int t = 0; t < 500; t++) {
        uint32_t d = auxadc_mmio[(0x014 + ch * 4) / 4];
        if (d & (1u << 12)) return (int)(d & 0x0FFFu);
    }
    return -1;
}

/* Returns virtual GPIO pin (83=LEFT, 81=RIGHT, 114=UP, 82=DOWN) or -1 */
static int hw_poll_joystick_dir(void) {
    static int joy_inited = 0, joy_cd = 0;
    if (joy_cd > 0) joy_cd--;
    int rx = auxadc_read_ch(0);
    int ry = auxadc_read_ch(1);
    if (rx < 0 || ry < 0) return -1;
    int vx = rx >> 4;
    int vy = ry >> 4;
    if (!joy_inited) {
        joy_inited = 1;
        /* Only enable analog stick if idle resting values are genuinely centered (60..200)! */
        if (vx >= 60 && vx <= 200 && vy >= 60 && vy <= 200) {
            hw_joy_cx = vx;
            hw_joy_cy = vy;
            hw_joy_ok = 1;
        }
        return -1;
    }
    if (!hw_joy_ok) return -1;
    hw_joy_x = vx;
    hw_joy_y = vy;
    if (joy_cd > 0) return -1;
    if (vx < hw_joy_cx - 48) { joy_cd = 7; return 83; }  /* LEFT */
    if (vx > hw_joy_cx + 48) { joy_cd = 7; return 81; }  /* RIGHT */
    if (vy < hw_joy_cy - 48) { joy_cd = 7; return 114; } /* UP */
    if (vy > hw_joy_cy + 48) { joy_cd = 7; return 82; }  /* DOWN */
    return -1;
}

#endif
