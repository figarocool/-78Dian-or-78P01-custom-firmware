/* Charging settings and live measurement (FAN5405 + MT6322 AUXADC).
 *
 * FAN5405 (Rsense 68 mOhm on the 78P01):
 *   CON1 bits 7:6 IINLIM  00=100 mA 01=500 mA 10=800 mA 11=no limit
 *   CON4 bits 6:4 IOCHARGE 550 + 100 * code mA (550..1250, capped by
 *        CON6 ISAFE = 0x77 -> 1250 mA)
 * The charger output feeds the battery AND the running phone, so the
 * "measured" current below (ISENSE - VBAT over 68 mOhm) is the total
 * the charger delivers, not the net current into the cell.
 *
 * Stock Android profile: PC 500 mA input / 550 mA, wall charger
 * unlimited / 650 mA. Android's screen sleeps, so that is enough there;
 * this UI keeps the panel lit, so the defaults are higher.
 *
 * Included after mt6592_hw.h (needs hw_read_battery_adc()).
 */

#ifndef CHARGE_CTL_H
#define CHARGE_CTL_H

static const int chg_pc_limit_ma[3] = { 500, 800, 0 };   /* 0 = no limit */
static const char *const chg_pc_limit_str[3] = { "500 MA (STANDARD USB)", "800 MA", "NESSUN LIMITE" };
#define CHG_CUR_STEPS 8
static int chg_pc_limit = 1;     /* default 800 mA from a PC */
static int chg_cur_code = 5;     /* default 1050 mA charge current */
static int chg_reapply = 1;      /* rewrite the FAN5405 setup at the next poll */
static int chg_hot_limited;      /* 1 = above 40 C, current reduced */
static int chg_last_pc = -1;     /* profile used at the last write: 1 PC, 0 wall */

/* Live readings, refreshed by charge_measure() */
static int chg_meas_ma = -1, chg_meas_vbat = -1, chg_meas_vchr = -1, chg_meas_temp = 255;
static char bat_fixer_msg[44] = "RESET FAN5405 + CALIBRAZIONE OCV";

static int charge_current_ma(int code) { return 550 + 100 * code; }

static void charge_measure(void) {
    int sum_i = 0, sum_v = 0, n = 0;
    for (int k = 0; k < 4; k++) {
        int vb = hw_read_battery_adc(7, 0x0714, 7200);
        int vi = hw_read_battery_adc(6, 0x0716, 7200);
        if (vb < 2500 || vi < 2500) continue;
        sum_i += vi - vb; sum_v += vb; n++;
    }
    if (n) {
        int ma = (sum_i * 1000) / (68 * n);
        chg_meas_ma = ma < 0 ? 0 : ma;
        chg_meas_vbat = sum_v / n;
    } else {
        chg_meas_ma = -1; chg_meas_vbat = -1;
    }
    int vc = hw_read_battery_adc(4, 0x0718, 1800);
    /* VCHARGER divider on the MT6322: (330k + 39k) / 39k, as stock */
    chg_meas_vchr = vc < 0 ? -1 : (vc * 369) / 39;
    chg_meas_temp = hw_battery_temperature(hw_read_battery_adc(5, 0x071a, 1800));
}

/* tiny formatter: appends text / unsigned / fixed-point volts */
static char *chg_put(char *o, char *end, const char *s) {
    while (*s && o < end) *o++ = *s++;
    return o;
}
static char *chg_put_int(char *o, char *end, int v) {
    char t[12]; int n = 0;
    if (v < 0) { if (o < end) *o++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 11);
    while (n && o < end) *o++ = t[--n];
    return o;
}
static char *chg_put_volt(char *o, char *end, int mv) {
    if (mv < 0) return chg_put(o, end, "--");
    o = chg_put_int(o, end, mv / 1000);
    if (o < end) *o++ = '.';
    int r = mv % 1000;
    if (o < end) *o++ = (char)('0' + r / 100);
    if (o < end) *o++ = (char)('0' + (r / 10) % 10);
    return chg_put(o, end, " V");
}

static const char *charge_current_str(void) {
    static char b[24];
    char *o = b, *e = b + sizeof(b) - 1;
    o = chg_put_int(o, e, charge_current_ma(chg_cur_code));
    o = chg_put(o, e, chg_cur_code == 0 ? " MA (STOCK PC)" : (chg_cur_code == 1 ? " MA (STOCK AC)" : " MA"));
    *o = 0;
    return b;
}

/* one-line summary for lists: "3.42 V  850 MA  PC 800" */
static const char *charge_summary(void) {
    static char b[48];
    char *o = b, *e = b + sizeof(b) - 1;
    o = chg_put_volt(o, e, chg_meas_vbat);
    o = chg_put(o, e, "  ");
    if (chg_meas_ma >= 0) { o = chg_put_int(o, e, chg_meas_ma); o = chg_put(o, e, " MA"); }
    else o = chg_put(o, e, "-- MA");
    o = chg_put(o, e, chg_last_pc == 1 ? "  PC" : (chg_last_pc == 0 ? "  RETE" : ""));
    *o = 0;
    return b;
}

#endif
