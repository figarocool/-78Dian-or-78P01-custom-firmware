/*
 * mt6592_clk.h - Hardware CPU (ARMPLL) & GPU (MFG) frequency scaling for MUCH 78P01 (MT6592).
 *
 * ARMPLL_CON1 (0x10209204):
 *   Bit 31 = SDM_PCW_CHG (glitchless fractional PLL update)
 *   Bits 26:24 = POSDIV (0 = /1, 1 = /2)
 *   Bits 20:0  = PCW (F_vco = 26 MHz * PCW / 16384)
 *
 * GPU (Mali-450 MP4) via TOPCKGEN CLK_CFG_1 (0x10000050) bits [7:0] (mfg_sel):
 *   4 = SYSPLL_D3 (~364 MHz), 3 = MAINPLL_D2 (~546 MHz), 1 = MMPLL (~700 MHz)
 */
#ifndef MT6592_CLK_H
#define MT6592_CLK_H

static volatile uint32_t *apmixed_mmio = (volatile uint32_t *)0;
static volatile uint32_t *topck_mmio   = (volatile uint32_t *)0;

#define CPU_CLK_STEPS 6
static const int cpu_clk_mhz[CPU_CLK_STEPS] = { 728, 1040, 1300, 1664, 1794, 1924 };
static const char *const cpu_clk_str[CPU_CLK_STEPS] = {
    "728 MHZ (ECO)", "1040 MHZ", "1300 MHZ", "1664 MHZ (STOCK)", "1794 MHZ (OC)", "1924 MHZ (OC+)"
};
/* ARMPLL_CON1 values: bit 31 = SDM_PCW_CHG; 728 MHz uses POSDIV=1 (/2 of 1456 MHz) */
static const uint32_t cpu_armpll_con1[CPU_CLK_STEPS] = {
    0x810E0000u, /* 728 MHz  (VCO 1456 / 2) */
    0x800A0000u, /* 1040 MHz */
    0x800C8000u, /* 1300 MHz */
    0x80100000u, /* 1664 MHz (stock) */
    0x80114000u, /* 1794 MHz (OC +8%) */
    0x80128000u, /* 1924 MHz (OC +15%) */
};

#define GPU_CLK_STEPS 3
static const char *const gpu_clk_str[GPU_CLK_STEPS] = {
    "364 MHZ (ECO)", "546 MHZ (MEDIO)", "700 MHZ (MAX)"
};
static const uint8_t gpu_mfg_sel[GPU_CLK_STEPS] = { 4, 3, 1 };

static const char *const fps_mode_str[3] = { "OFF", "SOLO FPS", "FPS + VELOCITA" };

#define PPSSPP_SPEED_STEPS 4
static const char *const ppsspp_speed_str[PPSSPP_SPEED_STEPS] = {
    "NORMALE", "125%", "150%", "200%"
};

/* AUTO skips only busy 3D frames (PPSSPP patch); DISATTIVATO draws every
 * frame, so heavy scenes slow down instead. Index order kept for saved cfgs. */
#define PPSSPP_FRAMESKIP_STEPS 5
static const char *const ppsspp_frameskip_str[PPSSPP_FRAMESKIP_STEPS] = {
    "AUTO", "MANUALE 1", "MANUALE 2", "MANUALE 3", "DISATTIVATO"
};

static int opt_cpu_xmb  = 2; /* 1300 MHz default in XMB (cool & snappy) */
static int opt_cpu_game = 3; /* 1664 MHz stock default in games */
static int opt_gpu_clk  = 2; /* 700 MHz max default */
static int opt_fps_mode = 0; /* FPS overlay disabled by default; enable it in the VSH menu */
static int opt_ppsspp_speed = 0; /* PPSSPP game speed: original speed by default */
static int opt_ppsspp_frameskip = 0; /* PPSSPP automatic frameskip by default */
static int cur_cpu_idx  = 3;

static void mt6592_clk_init(int mfd) {
    if (mfd < 0) return;
    long a = sc6(192, 0, 4096, 3, 1, mfd, 0x10209); /* APMIXEDSYS 0x10209000 */
    if (!(a < 0 && a > -4096)) apmixed_mmio = (volatile uint32_t *)a;
    long t = sc6(192, 0, 4096, 3, 1, mfd, 0x10000); /* TOPCKGEN 0x10000000 */
    if (!(t < 0 && t > -4096)) topck_mmio = (volatile uint32_t *)t;
}

static void mt6592_set_cpu_clk(int idx) {
    if (idx < 0) idx = 0;
    if (idx >= CPU_CLK_STEPS) idx = CPU_CLK_STEPS - 1;
    cur_cpu_idx = idx;
    if (!apmixed_mmio) return;

    /* For overclock (>=1794 MHz), raise MT6322 VPROC slightly before frequency step:
     * MT6322 VPROC_CON9 (0x021E) VOSEL = (V - 0.70V) / 0.00625V -> 1.25V = 0x58, 1.20V = 0x50 */
    if (idx >= 4 && pwrap_mmio) {
        uint16_t target_v = (idx == 5) ? 0x58 : 0x54; /* 1.25V / 1.225V */
        uint16_t cur_v = 0;
        if (pmic_read_checked(pwrap_mmio, 0x021E, &cur_v) && (cur_v & 0x7Fu) < target_v) {
            pmic_wrap_rmw(pwrap_mmio, 0x021E, target_v, 0x007Fu);
            sleep_ms(2);
        }
    }

    /* Step safely: avoid switching POSDIV directly from high OC */
    uint32_t cur = apmixed_mmio[0x204 / 4];
    uint32_t want = cpu_armpll_con1[idx];
    if (((cur ^ want) & (7u << 24)) != 0) {
        /* Pass through 1040 MHz (POSDIV=0) first so VCO stays in lock range */
        apmixed_mmio[0x204 / 4] = cpu_armpll_con1[1];
        sleep_ms(1);
    }
    apmixed_mmio[0x204 / 4] = want;
    sleep_ms(1);
}

static void mt6592_set_gpu_clk(int idx) {
    if (idx < 0) idx = 0;
    if (idx >= GPU_CLK_STEPS) idx = GPU_CLK_STEPS - 1;
    opt_gpu_clk = idx;
    if (!topck_mmio) return;
    uint32_t v = topck_mmio[0x050 / 4]; /* CLK_CFG_1 */
    topck_mmio[0x050 / 4] = (v & ~0xFFu) | (uint32_t)gpu_mfg_sel[idx];
}

#endif
