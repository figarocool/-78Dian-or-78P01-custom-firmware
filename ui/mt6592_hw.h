/*
 * mt6592_hw.h - Reverse-engineered MUCH Snail 78P01 hardware drivers:
 *   1. Analog sticks via MT6592 AUXADC (left 0/1, right 15/14)
 *   2. LCD Backlight via MT6592 DISP_BLS (0x1400A000, PWM_DUTY @ +0xA0, 0..1023)
 *   3. Vibrator via MT6322 PMIC VIBR LDO (0x0566 / 0x0542)
 *   4. Real Battery Voltage & % via MT6322 PMIC AUXADC ch 7 (VBAT: 0x0758 / 0x076E / 0x0714)
 */
#ifndef MT6592_HW_H
#define MT6592_HW_H

#include "mt6592_sticks.h"
static volatile uint32_t *bls_mmio    = (volatile uint32_t *)0;

static int hw_bls_level = 1; /* 0..4 -> 20%, 40%, 60%, 80%, 100% */


static int hw_vibr_ticks = 0;
static int opt_vibrate = 1;

static void mt6592_hw_init(int mfd) {
    if (mfd < 0) return;
    long aaddr = sc6(192, 0, 4096, 3, 1, mfd, 0x11001); /* AUXADC 0x11001000 */
    if (!(aaddr < 0 && aaddr > -4096)) auxadc_mmio = (volatile uint16_t *)aaddr;
    long baddr = sc6(192, 0, 4096, 3, 1, mfd, 0x1400A); /* DISP_BLS 0x1400A000 */
    if (!(baddr < 0 && baddr > -4096)) bls_mmio = (volatile uint32_t *)baddr;
    if (pwrap_mmio) {
        pmic_wrap_write(pwrap_mmio, 0x0566, 0x00A0); /* VIBR 2.8V */
        pmic_wrap_write(pwrap_mmio, 0x0542, 0x0000); /* VIBR OFF */
    }
}

/* 1. LCD Backlight (DISP_BLS @ 0x1400A000: PWM_DUTY @ +0xA0, DEBUG @ +0xB0)
 * DISP_REG_BLS_PWM_DUTY is double-buffered; LK disp_bls_set_backlight() sets
 * BLS_DEBUG = 0x3 before writing PWM_DUTY and clears it back to 0x0 so the
 * new duty latches immediately without needing a DDP mutex. */
static int hw_bls_cur_duty = -1;
static void hw_set_backlight_duty(uint32_t duty) {
    if (!bls_mmio) return;
    if (duty > 1023) duty = 1023;
    if ((int)duty == hw_bls_cur_duty) return;
    if (duty > 0 && !(bls_mmio[0] & 0x00010000u)) {
        bls_mmio[0xB0 / 4] = 0x3u;
        bls_mmio[0xA8 / 4] = 0x0u;        /* BLS_PWM_CON */
        bls_mmio[0x00 / 4] = 0x00010000u; /* BLS_EN */
        bls_mmio[0xB0 / 4] = 0x0u;
    }
    bls_mmio[0xB0 / 4] = 0x3u;            /* BLS_DEBUG: direct update */
    bls_mmio[0xA0 / 4] = duty;            /* BLS_PWM_DUTY */
    bls_mmio[0xB0 / 4] = 0x0u;            /* BLS_DEBUG: latch */
    hw_bls_cur_duty = (int)duty;
}

static void hw_set_backlight_level(int lvl) {
    static const uint32_t duties[5] = { 180, 380, 600, 820, 1023 };
    hw_bls_level = lvl % 5;
    if (hw_bls_level < 0) hw_bls_level += 5;
    hw_set_backlight_duty(duties[hw_bls_level]);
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
static int battery_sample_mv = -1;
/* MT6322 AUXADC: the stock driver pulses the channel request and waits for RDY. */
static int hw_read_battery_adc(unsigned channel, uint16_t result_reg, int scale_mv) {
    if (!pwrap_mmio) return -1;
    uint16_t request = 1u << channel;
    pmic_wrap_rmw(pwrap_mmio, 0x0758, 1u << 4, 1u << 4);
    pmic_wrap_rmw(pwrap_mmio, 0x076E, 0, request);
    pmic_wrap_rmw(pwrap_mmio, 0x076E, request, request);
    for (int attempt = 0; attempt < 20; attempt++) {
        uint16_t value;
        sleep_ms(1);
        if (!pmic_read_checked(pwrap_mmio, result_reg, &value)) return -1;
        if (value & 0x8000u) return ((value & 0x7fffu) * scale_mv) / 32768;
    }
    return -1;
}

/* Stock BattVoltToTemp and the -40 through 60 C thermistor table. */
static int hw_battery_temperature(int mv) {
    static const int resistance[] = {
        201879, 190716, 180247, 170423, 161201, 152540, 144402, 136752, 129558, 122789,
        116419, 110420, 104769, 99444, 94424, 89689, 85222, 81005, 77024, 73263,
        69709, 66350, 63173, 60168, 57325, 54633, 52084, 49669, 47381, 45212,
        43155, 41204, 39353, 37596, 35927, 34343, 32837, 31407, 30047, 28754,
        27523, 26353, 25239, 24178, 23169, 22206, 21290, 20416, 19583, 18789,
        18031, 17308, 16618, 15960, 15331, 14730, 14156, 13608, 13083, 12582,
        12103, 11645, 11206, 10786, 10385, 10000, 9632, 9279, 8941, 8617,
        8306, 8009, 7723, 7449, 7187, 6935, 6693, 6461, 6238, 6024,
        5818, 5620, 5430, 5248, 5073, 4904, 4742, 4586, 4436, 4291,
        4152, 4018, 3890, 3766, 3646, 3531, 3420, 3314, 3211, 3111,
        3016
    };
    if (mv <= 0 || mv >= 1800) return 255;
    int parallel = (16900 * mv) / (1800 - mv);
    if (parallel >= 27000) return 255;
    int ohms = (27000 * parallel) / (27000 - parallel);
    for (unsigned i = 0; i < sizeof(resistance) / sizeof(resistance[0]); i++) {
        if (ohms >= resistance[i]) return (int)i - 40;
    }
    return 60;
}

#include "battery_gauge.h"

static void hw_poll_battery(void) {
    battery_sample_mv = hw_read_battery_adc(7, 0x0714, 7200);
    if (battery_sample_mv < 2800 || battery_sample_mv > 4600) {
        if (hw_bat_pct < 0) hw_bat_pct = -1;
        return;
    }
    int screen_on = (hw_bls_cur_duty < 0 || hw_bls_cur_duty > 150);
    bg_poll(battery_sample_mv, screen_on);
    if (hw_bat_pct >= 100) chg_full_latch = 1;
    else if (hw_bat_pct <= 96) chg_full_latch = 0;
    /* Stock MT6322 Red Charging LED on ISINK1 (verified from live Android dump:
     * 0x0338=0x0F00, 0x0352=0x0004, 0x0356=0x0002) */
    if (pwrap_mmio) {
        static int last_chg_led = -1;
        int want = (chg_state == 1 && !chg_full_latch) ? 1 : 0;
        if (want != last_chg_led) {
            last_chg_led = want;
            if (want) {
                pmic_wrap_write(pwrap_mmio, 0x0338, 0x0F00); /* ISINK1_CON0: 16mA + step */
                pmic_wrap_write(pwrap_mmio, 0x0352, 0x0004); /* ISINK_SFSTR */
                pmic_wrap_write(pwrap_mmio, 0x0356, 0x0002); /* ISINK_EN_CTRL: ISINK1 ON (RED) */
            } else {
                pmic_wrap_write(pwrap_mmio, 0x0356, 0x0000); /* ISINK OFF */
            }
        }
    }
}

/* Either stick can navigate the XMB. Pick the most deflected axis. */
static int hw_poll_joystick_dir(void) {
    static int repeat;
    int axes[HW_STICK_AXES];
    hw_read_sticks(axes);
    if (repeat > 0) { --repeat; return -1; }
    int direction = -1, strongest = 47;
    for (int axis = 0; axis < HW_STICK_AXES; ++axis) {
        int delta = axes[axis] - 128;
        int magnitude = delta < 0 ? -delta : delta;
        if (magnitude <= strongest) continue;
        strongest = magnitude;
        direction = (axis & 1) ? (delta < 0 ? 114 : 82) : (delta < 0 ? 83 : 81);
    }
    if (direction >= 0) repeat = 7;
    return direction;
}

#endif
