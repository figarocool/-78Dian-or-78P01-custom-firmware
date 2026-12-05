#ifndef NES_CORE_H
#define NES_CORE_H
/* NES core for the Z1010 (v406): 6502 CPU (official + common unofficial opcodes),
 * scanline PPU with loopy scrolling, sprite 0 hit and 8x16 sprites, mappers (also 119 TQROM)
 * 0 NROM, 1 MMC1, 2 UxROM, 3 CNROM, 4 MMC3 (scanline IRQ), 7 AxROM.
 * Freestanding C: no libc, no heap. The output is one RGB565 line callback
 * per visible scanline (the caller crops / scales / skips). */
#include <stdint.h>

typedef void (*nes_line_fn)(void *ctx, int y, const uint8_t *pix256);   /* palette indices 0..63 */

typedef struct {
    /* CPU */
    uint16_t pc; uint8_t a, x, y, s, p;
    int64_t cyc;                 /* CPU cycles executed */
    int nmi_pending, irq_line;
    uint8_t ram[2048];
    /* cartridge */
    const uint8_t *prg, *chr_rom; uint32_t prg_size, chr_size;
    uint8_t chr_ram[8192];
    uint8_t *chr;                /* chr_rom or chr_ram */
    uint8_t sram[8192];
    int mapper, mirror, four_screen;
    const uint8_t *prg_bank[4];  /* 8 KB at 8000/A000/C000/E000 */
    uint8_t *chr_bank[8];        /* 1 KB */
    uint8_t chr_wr;              /* bit i: chr_bank[i] is CHR-RAM (writable) */
    uint8_t is_pal;              /* PAL timing: 312 lines, 50 Hz, 1.662 MHz CPU */
    /* mapper state */
    uint8_t m1_shift, m1_count, m1_ctrl, m1_chr0, m1_chr1, m1_prg;
    uint8_t m4_sel, m4_reg[8], m4_irq_latch, m4_irq_counter, m4_irq_en, m4_irq_reload, m4_prg_mode, m4_chr_mode;
    uint8_t m_bank;              /* mappers 2/3/7 */
    /* PPU */
    uint8_t ppu_ctrl, ppu_mask, ppu_status, oam_addr;
    uint16_t v, t; uint8_t fine_x, w, read_buf;
    uint8_t vram[2048];
    uint8_t *nt[4];
    uint8_t pal[32];
    uint8_t oam[256];
    int scanline;
    int frame_odd;
    /* input */
    uint8_t pad, pad_shift, strobe;
    /* APU (v406): 2 pulse, triangle, noise; DMC not emulated */
    struct { uint8_t duty, halt, constv, vol, env_start, env_div, env_vol, sweep_en, sweep_div, sweep_period, sweep_neg, sweep_shift, sweep_reload, len, enabled;
             uint16_t timer; uint32_t phase; } sq[2];
    struct { uint8_t ctrl, lin_reload_val, lin, lin_reload, len, enabled; uint16_t timer; uint32_t phase; } tri;
    struct { uint8_t halt, constv, vol, env_start, env_div, env_vol, mode, period, len, enabled; uint16_t lfsr; uint32_t acc; } noi;
    uint8_t apu_5step;
    int32_t apu_dc;
    /* output */
    nes_line_fn line_cb; void *line_ctx;
    int render_enabled_out;      /* 0 = skip drawing (frame skip), sprite 0 still evaluated */
    uint32_t frames;
} nes_t;

/* ---------------- mappers ---------------- */
static void nes_set_mirror(nes_t *n, int m) {   /* 0 horiz, 1 vert, 2 single A, 3 single B */
    n->mirror = m;
    uint8_t *a = n->vram, *b = n->vram + 1024;
    if (m == 0) { n->nt[0] = a; n->nt[1] = a; n->nt[2] = b; n->nt[3] = b; }
    else if (m == 1) { n->nt[0] = a; n->nt[1] = b; n->nt[2] = a; n->nt[3] = b; }
    else if (m == 2) { n->nt[0] = n->nt[1] = n->nt[2] = n->nt[3] = a; }
    else { n->nt[0] = n->nt[1] = n->nt[2] = n->nt[3] = b; }
}
static void nes_prg8(nes_t *n, int slot, int bank) {
    uint32_t nb = n->prg_size / 8192u;
    if (bank < 0) bank += (int)nb;
    n->prg_bank[slot] = n->prg + ((uint32_t)bank % nb) * 8192u;
}
static void nes_chr1(nes_t *n, int slot, int bank) {
    if (n->mapper == 119) {   /* TQROM: bank bit 6 selects the 8 KB CHR-RAM */
        if (bank & 0x40) { n->chr_bank[slot] = n->chr_ram + (uint32_t)(bank & 7) * 1024u; n->chr_wr |= (uint8_t)(1u << slot); return; }
        n->chr_wr &= (uint8_t)~(1u << slot);
        n->chr_bank[slot] = (uint8_t *)(uintptr_t)n->chr_rom + ((uint32_t)(bank & 0x3F) % (n->chr_size / 1024u)) * 1024u;
        return;
    }
    uint32_t sz = n->chr_rom ? n->chr_size : 8192u;
    uint32_t nb = sz / 1024u;
    n->chr_bank[slot] = n->chr + ((uint32_t)bank % nb) * 1024u;
}
static void nes_m1_update(nes_t *n) {
    static const int mir[4] = {2, 3, 1, 0};
    nes_set_mirror(n, mir[n->m1_ctrl & 3]);
    int pm = (n->m1_ctrl >> 2) & 3, pb = n->m1_prg & 15;
    if (pm < 2) { nes_prg8(n, 0, (pb & ~1) * 2); nes_prg8(n, 1, (pb & ~1) * 2 + 1); nes_prg8(n, 2, (pb | 1) * 2); nes_prg8(n, 3, (pb | 1) * 2 + 1); }
    else if (pm == 2) { nes_prg8(n, 0, 0); nes_prg8(n, 1, 1); nes_prg8(n, 2, pb * 2); nes_prg8(n, 3, pb * 2 + 1); }
    else { nes_prg8(n, 0, pb * 2); nes_prg8(n, 1, pb * 2 + 1); nes_prg8(n, 2, -2); nes_prg8(n, 3, -1); }
    if (n->m1_ctrl & 0x10) { for (int i = 0; i < 4; i++) { nes_chr1(n, i, n->m1_chr0 * 4 + i); nes_chr1(n, 4 + i, n->m1_chr1 * 4 + i); } }
    else for (int i = 0; i < 8; i++) nes_chr1(n, i, (n->m1_chr0 & ~1) * 4 + i);
}
static void nes_m4_update(nes_t *n) {
    if (n->m4_prg_mode) { nes_prg8(n, 0, -2); nes_prg8(n, 2, n->m4_reg[6]); }
    else { nes_prg8(n, 0, n->m4_reg[6]); nes_prg8(n, 2, -2); }
    nes_prg8(n, 1, n->m4_reg[7]); nes_prg8(n, 3, -1);
    int c = n->m4_chr_mode ? 4 : 0;
    nes_chr1(n, c + 0, n->m4_reg[0] & ~1); nes_chr1(n, c + 1, n->m4_reg[0] | 1);   /* bit 6 kept for TQROM */
    nes_chr1(n, c + 2, n->m4_reg[1] & ~1); nes_chr1(n, c + 3, n->m4_reg[1] | 1);
    nes_chr1(n, c ^ 4, n->m4_reg[2]); nes_chr1(n, (c ^ 4) + 1, n->m4_reg[3]);
    nes_chr1(n, (c ^ 4) + 2, n->m4_reg[4]); nes_chr1(n, (c ^ 4) + 3, n->m4_reg[5]);
}
static void nes_mapper_write(nes_t *n, uint16_t a, uint8_t v) {
    switch (n->mapper) {
    case 1:
        if (v & 0x80) { n->m1_shift = 0; n->m1_count = 0; n->m1_ctrl |= 0x0C; nes_m1_update(n); return; }
        n->m1_shift |= (uint8_t)((v & 1) << n->m1_count);
        if (++n->m1_count == 5) {
            uint8_t r = n->m1_shift;
            if (a < 0xA000) n->m1_ctrl = r; else if (a < 0xC000) n->m1_chr0 = r; else if (a < 0xE000) n->m1_chr1 = r; else n->m1_prg = r;
            n->m1_shift = 0; n->m1_count = 0;
            nes_m1_update(n);
        }
        break;
    case 2: n->m_bank = v; nes_prg8(n, 0, (v & 15) * 2); nes_prg8(n, 1, (v & 15) * 2 + 1); break;
    case 3: n->m_bank = v; for (int i = 0; i < 8; i++) nes_chr1(n, i, (v & 3) * 8 + i); break;
    case 7:
        n->m_bank = v;
        nes_prg8(n, 0, (v & 7) * 4); nes_prg8(n, 1, (v & 7) * 4 + 1); nes_prg8(n, 2, (v & 7) * 4 + 2); nes_prg8(n, 3, (v & 7) * 4 + 3);
        nes_set_mirror(n, (v & 0x10) ? 3 : 2);
        break;
    case 4: case 119:
        if (a < 0xA000) {
            if (!(a & 1)) { n->m4_sel = v & 7; n->m4_prg_mode = (v >> 6) & 1; n->m4_chr_mode = (v >> 7) & 1; }
            else n->m4_reg[n->m4_sel] = v;
            nes_m4_update(n);
        } else if (a < 0xC000) {
            if (!(a & 1)) { if (!n->four_screen) nes_set_mirror(n, (v & 1) ? 0 : 1); }
        } else if (a < 0xE000) {
            if (!(a & 1)) n->m4_irq_latch = v; else n->m4_irq_reload = 1;
        } else {
            if (!(a & 1)) { n->m4_irq_en = 0; n->irq_line = 0; } else n->m4_irq_en = 1;
        }
        break;
    }
}
static void nes_m4_scanline(nes_t *n) {
    if (n->m4_irq_counter == 0 || n->m4_irq_reload) { n->m4_irq_counter = n->m4_irq_latch; n->m4_irq_reload = 0; }
    else n->m4_irq_counter--;
    if (n->m4_irq_counter == 0 && n->m4_irq_en) n->irq_line = 1;
}

/* ---------------- PPU memory ---------------- */
static inline uint8_t *nes_ppu_ptr(nes_t *n, uint16_t a) {
    a &= 0x3FFF;
    if (a < 0x2000) return n->chr_bank[a >> 10] + (a & 1023);
    return n->nt[(a >> 10) & 3] + (a & 1023);
}
static uint8_t nes_ppu_read(nes_t *n, uint16_t a) {
    a &= 0x3FFF;
    if (a >= 0x3F00) { uint8_t i = a & 31; if ((i & 3) == 0) i &= 0x0F; return n->pal[i]; }
    return *nes_ppu_ptr(n, a);
}
static void nes_ppu_write(nes_t *n, uint16_t a, uint8_t v) {
    a &= 0x3FFF;
    if (a >= 0x3F00) { uint8_t i = a & 31; if ((i & 3) == 0) i &= 0x0F; n->pal[i] = v & 63; return; }
    if (a < 0x2000) { if ((n->chr_wr >> (a >> 10)) & 1u) n->chr_bank[a >> 10][a & 1023] = v; return; }
    *nes_ppu_ptr(n, a) = v;
}

/* ---------------- APU ---------------- */
static const uint8_t nes_len_table[32] = {10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
static const uint16_t nes_noise_period[16] = {4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068};
static void nes_apu_write(nes_t *n, uint16_t a, uint8_t v) {
    if (a < 0x4008) {
        int i = (a >> 2) & 1;
        switch (a & 3) {
        case 0: n->sq[i].duty = v >> 6; n->sq[i].halt = (v >> 5) & 1; n->sq[i].constv = (v >> 4) & 1; n->sq[i].vol = v & 15; break;
        case 1: n->sq[i].sweep_en = v >> 7; n->sq[i].sweep_period = (v >> 4) & 7; n->sq[i].sweep_neg = (v >> 3) & 1; n->sq[i].sweep_shift = v & 7; n->sq[i].sweep_reload = 1; break;
        case 2: n->sq[i].timer = (uint16_t)((n->sq[i].timer & 0x700) | v); break;
        case 3: n->sq[i].timer = (uint16_t)((n->sq[i].timer & 0xFF) | ((v & 7) << 8));
                if (n->sq[i].enabled) n->sq[i].len = nes_len_table[v >> 3];
                n->sq[i].env_start = 1; n->sq[i].phase = 0; break;
        }
    } else if (a < 0x400C) {
        switch (a & 3) {
        case 0: n->tri.ctrl = v >> 7; n->tri.lin_reload_val = v & 0x7F; break;
        case 2: n->tri.timer = (uint16_t)((n->tri.timer & 0x700) | v); break;
        case 3: n->tri.timer = (uint16_t)((n->tri.timer & 0xFF) | ((v & 7) << 8));
                if (n->tri.enabled) n->tri.len = nes_len_table[v >> 3];
                n->tri.lin_reload = 1; break;
        }
    } else if (a < 0x4010) {
        switch (a & 3) {
        case 0: n->noi.halt = (v >> 5) & 1; n->noi.constv = (v >> 4) & 1; n->noi.vol = v & 15; break;
        case 2: n->noi.mode = v >> 7; n->noi.period = v & 15; break;
        case 3: if (n->noi.enabled) n->noi.len = nes_len_table[v >> 3]; n->noi.env_start = 1; break;
        }
    } else if (a == 0x4015) {
        n->sq[0].enabled = v & 1; n->sq[1].enabled = (v >> 1) & 1; n->tri.enabled = (v >> 2) & 1; n->noi.enabled = (v >> 3) & 1;
        if (!n->sq[0].enabled) n->sq[0].len = 0;
        if (!n->sq[1].enabled) n->sq[1].len = 0;
        if (!n->tri.enabled) n->tri.len = 0;
        if (!n->noi.enabled) n->noi.len = 0;
    } else if (a == 0x4017) {
        n->apu_5step = v >> 7;
    }
}
static void nes_env_clock(uint8_t *start, uint8_t *div, uint8_t *envv, uint8_t vol, uint8_t loop) {
    if (*start) { *start = 0; *envv = 15; *div = vol; return; }
    if (*div) { (*div)--; return; }
    *div = vol;
    if (*envv) (*envv)--; else if (loop) *envv = 15;
}
static void nes_apu_quarter(nes_t *n) {
    for (int i = 0; i < 2; i++) nes_env_clock(&n->sq[i].env_start, &n->sq[i].env_div, &n->sq[i].env_vol, n->sq[i].vol, n->sq[i].halt);
    nes_env_clock(&n->noi.env_start, &n->noi.env_div, &n->noi.env_vol, n->noi.vol, n->noi.halt);
    if (n->tri.lin_reload) n->tri.lin = n->tri.lin_reload_val; else if (n->tri.lin) n->tri.lin--;
    if (!n->tri.ctrl) n->tri.lin_reload = 0;
}
static uint16_t nes_sweep_target(const nes_t *n, int i) {
    uint16_t t = n->sq[i].timer, d = (uint16_t)(t >> n->sq[i].sweep_shift);
    return n->sq[i].sweep_neg ? (uint16_t)(t - d - (i == 0 ? 1 : 0)) : (uint16_t)(t + d);
}
static void nes_apu_half(nes_t *n) {
    for (int i = 0; i < 2; i++) {
        if (n->sq[i].len && !n->sq[i].halt) n->sq[i].len--;
        if (n->sq[i].sweep_div == 0 && n->sq[i].sweep_en && n->sq[i].sweep_shift && n->sq[i].timer >= 8) {
            uint16_t t = nes_sweep_target(n, i);
            if (t <= 0x7FF) n->sq[i].timer = t;
        }
        if (n->sq[i].sweep_div == 0 || n->sq[i].sweep_reload) { n->sq[i].sweep_div = n->sq[i].sweep_period; n->sq[i].sweep_reload = 0; }
        else n->sq[i].sweep_div--;
    }
    if (n->tri.len && !n->tri.ctrl) n->tri.len--;
    if (n->noi.len && !n->noi.halt) n->noi.len--;
}
/* Generate count samples (mono int16) for 1/4 of a frame at the given rate. */
static void nes_apu_samples(nes_t *n, int16_t *out, int count, uint32_t rate) {
    static const uint8_t duty_tab[4] = {0x02, 0x06, 0x1E, 0xF9};   /* 12.5 25 50 75 %, bit 7-step */
    static const uint8_t tri_seq[32] = {15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    /* CPU cycles per sample, 16.16, with 32-bit arithmetic only (no 64-bit division on the ZAP) */
    uint32_t hz = n->is_pal ? 1662607u : 1789773u;
    uint32_t cps = ((hz / rate) << 16) + (((hz % rate) << 16) / rate);
    if (!n->noi.lfsr) n->noi.lfsr = 1;
    for (int s = 0; s < count; s++) {
        int p[2] = {0, 0};
        for (int i = 0; i < 2; i++) {
            uint16_t t = n->sq[i].timer;
            if (!n->sq[i].len || t < 8 || nes_sweep_target(n, i) > 0x7FF) continue;
            n->sq[i].phase += (cps << 8) / ((uint32_t)(t + 1) * 2u);   /* 8 steps of 2^24 */
            int step = (int)((n->sq[i].phase >> 24) & 7);
            if ((duty_tab[n->sq[i].duty] >> step) & 1) p[i] = n->sq[i].constv ? n->sq[i].vol : n->sq[i].env_vol;
        }
        int tv = 0;
        if (n->tri.len && n->tri.lin && n->tri.timer >= 2) {
            n->tri.phase += ((cps << 8) / (uint32_t)(n->tri.timer + 1)) << 3;   /* 32 steps of 2^27 */
        }
        tv = tri_seq[(n->tri.phase >> 27) & 31];
        int nv = 0;
        if (n->noi.len) {
            n->noi.acc += cps >> 16;
            uint32_t per = nes_noise_period[n->noi.period];
            while (n->noi.acc >= per) {
                n->noi.acc -= per;
                int fb = (n->noi.lfsr ^ (n->noi.lfsr >> (n->noi.mode ? 6 : 1))) & 1;
                n->noi.lfsr = (uint16_t)((n->noi.lfsr >> 1) | (fb << 14));
            }
            if (!(n->noi.lfsr & 1)) nv = n->noi.constv ? n->noi.vol : n->noi.env_vol;
        }
        int32_t v = (p[0] + p[1]) * 520 + tv * 600 + nv * 360;    /* approx. 2A03 mixer, max ~33000 */
        n->apu_dc += (v * 256 - n->apu_dc) >> 10;                 /* DC blocker */
        int32_t o = v - (n->apu_dc >> 8);
        if (o > 32767) o = 32767;
        if (o < -32768) o = -32768;
        out[s] = (int16_t)o;
    }
}
/* One frame of audio (rate/60 samples, with the 240 Hz frame sequencer). Returns the count. */
static int nes_apu_frame(nes_t *n, int16_t *out, uint32_t rate, uint32_t frame_no) {
    uint32_t fps = n->is_pal ? 50u : 60u;
    int total = (int)((rate * (frame_no + 1)) / fps - (rate * frame_no) / fps), done = 0;
    for (int q = 0; q < 4; q++) {
        int c = (total * (q + 1)) / 4 - (total * q) / 4;
        nes_apu_samples(n, out + done, c, rate);
        done += c;
        nes_apu_quarter(n);
        if (q == 1 || q == 3) nes_apu_half(n);
    }
    return done;
}

/* ---------------- CPU memory ---------------- */
static uint8_t nes_ppu_reg_read(nes_t *n, uint16_t a) {
    switch (a & 7) {
    case 2: { uint8_t r = (n->ppu_status & 0xE0) | (n->read_buf & 0x1F); n->ppu_status &= 0x7F; n->w = 0; return r; }
    case 4: return n->oam[n->oam_addr];
    case 7: {
        uint16_t va = n->v & 0x3FFF;
        uint8_t r;
        if (va >= 0x3F00) { r = nes_ppu_read(n, va); n->read_buf = *nes_ppu_ptr(n, va & 0x2FFF); }
        else { r = n->read_buf; n->read_buf = nes_ppu_read(n, va); }
        n->v += (n->ppu_ctrl & 4) ? 32 : 1;
        return r;
    }
    }
    return 0;
}
static void nes_ppu_reg_write(nes_t *n, uint16_t a, uint8_t v) {
    switch (a & 7) {
    case 0:
        if ((v & 0x80) && !(n->ppu_ctrl & 0x80) && (n->ppu_status & 0x80)) n->nmi_pending = 1;
        n->ppu_ctrl = v; n->t = (uint16_t)((n->t & 0xF3FF) | ((v & 3) << 10)); break;
    case 1: n->ppu_mask = v; break;
    case 3: n->oam_addr = v; break;
    case 4: n->oam[n->oam_addr++] = v; break;
    case 5:
        if (!n->w) { n->t = (uint16_t)((n->t & 0xFFE0) | (v >> 3)); n->fine_x = v & 7; n->w = 1; }
        else { n->t = (uint16_t)((n->t & 0x8C1F) | ((v & 7) << 12) | ((v & 0xF8) << 2)); n->w = 0; }
        break;
    case 6:
        if (!n->w) { n->t = (uint16_t)((n->t & 0x00FF) | ((v & 0x3F) << 8)); n->w = 1; }
        else { n->t = (uint16_t)((n->t & 0xFF00) | v); n->v = n->t; n->w = 0; }
        break;
    case 7: nes_ppu_write(n, n->v, v); n->v += (n->ppu_ctrl & 4) ? 32 : 1; break;
    }
}
static inline uint8_t nes_rd(nes_t *n, uint16_t a) {
    if (a >= 0x8000) return n->prg_bank[(a >> 13) & 3][a & 0x1FFF];
    if (a < 0x2000) return n->ram[a & 0x7FF];
    if (a < 0x4000) return nes_ppu_reg_read(n, a);
    if (a == 0x4016) { uint8_t r = n->strobe ? (n->pad & 1) : (n->pad_shift & 1); if (!n->strobe) n->pad_shift = (uint8_t)((n->pad_shift >> 1) | 0x80); return r | 0x40; }
    if (a == 0x4017) return 0x40;
    if (a == 0x4015) return (uint8_t)((n->sq[0].len ? 1 : 0) | (n->sq[1].len ? 2 : 0) | (n->tri.len ? 4 : 0) | (n->noi.len ? 8 : 0));
    if (a >= 0x6000) return n->sram[a & 0x1FFF];
    return 0;
}
static void nes_wr(nes_t *n, uint16_t a, uint8_t v) {
    if (a < 0x2000) { n->ram[a & 0x7FF] = v; return; }
    if (a < 0x4000) { nes_ppu_reg_write(n, a, v); return; }
    if (a == 0x4014) {                                   /* OAM DMA */
        uint16_t base = (uint16_t)(v << 8);
        for (int i = 0; i < 256; i++) n->oam[(n->oam_addr + i) & 255] = nes_rd(n, (uint16_t)(base + i));
        n->cyc += 513 + (n->cyc & 1);
        return;
    }
    if (a == 0x4016) { n->strobe = v & 1; if (n->strobe) n->pad_shift = n->pad; return; }
    if (a < 0x4018) { nes_apu_write(n, a, v); return; }
    if (a < 0x6000) return;
    if (a < 0x8000) { n->sram[a & 0x1FFF] = v; return; }
    nes_mapper_write(n, a, v);
}

/* ---------------- 6502 ---------------- */
#define NF 0x80
#define VF 0x40
#define BF 0x10
#define DF 0x08
#define IF_ 0x04
#define ZF 0x02
#define CF 0x01
static inline void nes_push(nes_t *n, uint8_t v) { n->ram[0x100 | n->s--] = v; }
static inline uint8_t nes_pop(nes_t *n) { return n->ram[0x100 | ++n->s]; }
static inline void nes_nz(nes_t *n, uint8_t v) { n->p = (uint8_t)((n->p & ~(NF | ZF)) | (v & NF) | (v ? 0 : ZF)); }
static void nes_interrupt(nes_t *n, uint16_t vec, int brk) {
    nes_push(n, n->pc >> 8); nes_push(n, n->pc & 0xFF);
    nes_push(n, (uint8_t)((n->p | 0x20 | (brk ? BF : 0)) & ~(brk ? 0 : BF)));
    n->p |= IF_;
    n->pc = (uint16_t)(nes_rd(n, vec) | (nes_rd(n, (uint16_t)(vec + 1)) << 8));
    n->cyc += 7;
}
static const uint8_t nes_cycles[256] = {
    7,6,2,8,3,3,5,5,3,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,3,2,2,2,3,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,2,8,3,3,5,5,4,2,2,2,5,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,6,2,6,4,4,4,4,2,5,2,5,5,5,5,5,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 2,5,2,5,4,4,4,4,2,4,2,4,4,4,4,4,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 2,5,2,8,4,4,6,6,2,4,2,7,4,4,7,7,
};

/* Run the CPU until n->cyc >= target. */
static void nes_cpu_run(nes_t *n, int64_t target) {
    while (n->cyc < target) {
        if (n->nmi_pending) { n->nmi_pending = 0; nes_interrupt(n, 0xFFFA, 0); continue; }
        if (n->irq_line && !(n->p & IF_)) { nes_interrupt(n, 0xFFFE, 0); continue; }
        uint8_t op = nes_rd(n, n->pc++);
        int c = nes_cycles[op];
        uint16_t ad = 0; uint8_t m, t;
#define IMM  (ad = n->pc++)
#define ZP   (ad = nes_rd(n, n->pc++))
#define ZPX  (ad = (uint8_t)(nes_rd(n, n->pc++) + n->x))
#define ZPY  (ad = (uint8_t)(nes_rd(n, n->pc++) + n->y))
#define ABS  (ad = (uint16_t)(nes_rd(n, n->pc) | (nes_rd(n, (uint16_t)(n->pc + 1)) << 8)), n->pc += 2)
#define ABX_R { uint16_t b_ = (uint16_t)(nes_rd(n, n->pc) | (nes_rd(n, (uint16_t)(n->pc + 1)) << 8)); n->pc += 2; ad = (uint16_t)(b_ + n->x); if ((b_ ^ ad) & 0xFF00) c++; }
#define ABY_R { uint16_t b_ = (uint16_t)(nes_rd(n, n->pc) | (nes_rd(n, (uint16_t)(n->pc + 1)) << 8)); n->pc += 2; ad = (uint16_t)(b_ + n->y); if ((b_ ^ ad) & 0xFF00) c++; }
#define ABX_W { uint16_t b_ = (uint16_t)(nes_rd(n, n->pc) | (nes_rd(n, (uint16_t)(n->pc + 1)) << 8)); n->pc += 2; ad = (uint16_t)(b_ + n->x); }
#define ABY_W { uint16_t b_ = (uint16_t)(nes_rd(n, n->pc) | (nes_rd(n, (uint16_t)(n->pc + 1)) << 8)); n->pc += 2; ad = (uint16_t)(b_ + n->y); }
#define IZX  { uint8_t z_ = (uint8_t)(nes_rd(n, n->pc++) + n->x); ad = (uint16_t)(n->ram[z_] | (n->ram[(uint8_t)(z_ + 1)] << 8)); }
#define IZY_R { uint8_t z_ = nes_rd(n, n->pc++); uint16_t b_ = (uint16_t)(n->ram[z_] | (n->ram[(uint8_t)(z_ + 1)] << 8)); ad = (uint16_t)(b_ + n->y); if ((b_ ^ ad) & 0xFF00) c++; }
#define IZY_W { uint8_t z_ = nes_rd(n, n->pc++); uint16_t b_ = (uint16_t)(n->ram[z_] | (n->ram[(uint8_t)(z_ + 1)] << 8)); ad = (uint16_t)(b_ + n->y); }
#define RD   (m = nes_rd(n, ad))
#define WR(v) nes_wr(n, ad, (v))
#define ADC_(v) { uint8_t v_ = (v); uint16_t s_ = (uint16_t)(n->a + v_ + (n->p & CF)); n->p = (uint8_t)((n->p & ~(CF | VF)) | (s_ > 0xFF ? CF : 0) | ((~(n->a ^ v_) & (n->a ^ s_) & 0x80) ? VF : 0)); n->a = (uint8_t)s_; nes_nz(n, n->a); }
#define SBC_(v) ADC_((uint8_t)~(v))
#define CMP_(r, v) { uint8_t v_ = (v); uint16_t d_ = (uint16_t)((r) - v_); n->p = (uint8_t)((n->p & ~CF) | ((r) >= v_ ? CF : 0)); nes_nz(n, (uint8_t)d_); }
#define ASL_(v) (n->p = (uint8_t)((n->p & ~CF) | ((v) >> 7)), (uint8_t)((v) << 1))
#define LSR_(v) (n->p = (uint8_t)((n->p & ~CF) | ((v) & 1)), (uint8_t)((v) >> 1))
#define ROL_(v) (t = (uint8_t)(((v) << 1) | (n->p & CF)), n->p = (uint8_t)((n->p & ~CF) | ((v) >> 7)), t)
#define ROR_(v) (t = (uint8_t)(((v) >> 1) | ((n->p & CF) << 7)), n->p = (uint8_t)((n->p & ~CF) | ((v) & 1)), t)
#define BR(cond) { int8_t o_ = (int8_t)nes_rd(n, n->pc++); if (cond) { uint16_t np_ = (uint16_t)(n->pc + o_); c += 1 + (((np_ ^ n->pc) & 0xFF00) ? 1 : 0); n->pc = np_; } }
        switch (op) {
        /* loads/stores */
        case 0xA9: IMM; n->a = RD; nes_nz(n, n->a); break;
        case 0xA5: ZP; n->a = RD; nes_nz(n, n->a); break;
        case 0xB5: ZPX; n->a = RD; nes_nz(n, n->a); break;
        case 0xAD: ABS; n->a = RD; nes_nz(n, n->a); break;
        case 0xBD: ABX_R; n->a = RD; nes_nz(n, n->a); break;
        case 0xB9: ABY_R; n->a = RD; nes_nz(n, n->a); break;
        case 0xA1: IZX; n->a = RD; nes_nz(n, n->a); break;
        case 0xB1: IZY_R; n->a = RD; nes_nz(n, n->a); break;
        case 0xA2: IMM; n->x = RD; nes_nz(n, n->x); break;
        case 0xA6: ZP; n->x = RD; nes_nz(n, n->x); break;
        case 0xB6: ZPY; n->x = RD; nes_nz(n, n->x); break;
        case 0xAE: ABS; n->x = RD; nes_nz(n, n->x); break;
        case 0xBE: ABY_R; n->x = RD; nes_nz(n, n->x); break;
        case 0xA0: IMM; n->y = RD; nes_nz(n, n->y); break;
        case 0xA4: ZP; n->y = RD; nes_nz(n, n->y); break;
        case 0xB4: ZPX; n->y = RD; nes_nz(n, n->y); break;
        case 0xAC: ABS; n->y = RD; nes_nz(n, n->y); break;
        case 0xBC: ABX_R; n->y = RD; nes_nz(n, n->y); break;
        case 0x85: ZP; WR(n->a); break;
        case 0x95: ZPX; WR(n->a); break;
        case 0x8D: ABS; WR(n->a); break;
        case 0x9D: ABX_W; WR(n->a); break;
        case 0x99: ABY_W; WR(n->a); break;
        case 0x81: IZX; WR(n->a); break;
        case 0x91: IZY_W; WR(n->a); break;
        case 0x86: ZP; WR(n->x); break;
        case 0x96: ZPY; WR(n->x); break;
        case 0x8E: ABS; WR(n->x); break;
        case 0x84: ZP; WR(n->y); break;
        case 0x94: ZPX; WR(n->y); break;
        case 0x8C: ABS; WR(n->y); break;
        /* transfers */
        case 0xAA: n->x = n->a; nes_nz(n, n->x); break;
        case 0xA8: n->y = n->a; nes_nz(n, n->y); break;
        case 0x8A: n->a = n->x; nes_nz(n, n->a); break;
        case 0x98: n->a = n->y; nes_nz(n, n->a); break;
        case 0xBA: n->x = n->s; nes_nz(n, n->x); break;
        case 0x9A: n->s = n->x; break;
        /* stack */
        case 0x48: nes_push(n, n->a); break;
        case 0x08: nes_push(n, n->p | 0x30); break;
        case 0x68: n->a = nes_pop(n); nes_nz(n, n->a); break;
        case 0x28: n->p = (uint8_t)((nes_pop(n) & ~BF) | 0x20); break;
        /* logic */
#define LOGIC(code, mode, opx) case code: mode; RD; n->a opx m; nes_nz(n, n->a); break;
        LOGIC(0x29, IMM, &=) LOGIC(0x25, ZP, &=) LOGIC(0x35, ZPX, &=) LOGIC(0x2D, ABS, &=)
        LOGIC(0x09, IMM, |=) LOGIC(0x05, ZP, |=) LOGIC(0x15, ZPX, |=) LOGIC(0x0D, ABS, |=)
        LOGIC(0x49, IMM, ^=) LOGIC(0x45, ZP, ^=) LOGIC(0x55, ZPX, ^=) LOGIC(0x4D, ABS, ^=)
        case 0x3D: ABX_R; RD; n->a &= m; nes_nz(n, n->a); break;
        case 0x39: ABY_R; RD; n->a &= m; nes_nz(n, n->a); break;
        case 0x21: IZX; RD; n->a &= m; nes_nz(n, n->a); break;
        case 0x31: IZY_R; RD; n->a &= m; nes_nz(n, n->a); break;
        case 0x1D: ABX_R; RD; n->a |= m; nes_nz(n, n->a); break;
        case 0x19: ABY_R; RD; n->a |= m; nes_nz(n, n->a); break;
        case 0x01: IZX; RD; n->a |= m; nes_nz(n, n->a); break;
        case 0x11: IZY_R; RD; n->a |= m; nes_nz(n, n->a); break;
        case 0x5D: ABX_R; RD; n->a ^= m; nes_nz(n, n->a); break;
        case 0x59: ABY_R; RD; n->a ^= m; nes_nz(n, n->a); break;
        case 0x41: IZX; RD; n->a ^= m; nes_nz(n, n->a); break;
        case 0x51: IZY_R; RD; n->a ^= m; nes_nz(n, n->a); break;
        case 0x24: ZP; RD; n->p = (uint8_t)((n->p & ~(NF | VF | ZF)) | (m & (NF | VF)) | ((n->a & m) ? 0 : ZF)); break;
        case 0x2C: ABS; RD; n->p = (uint8_t)((n->p & ~(NF | VF | ZF)) | (m & (NF | VF)) | ((n->a & m) ? 0 : ZF)); break;
        /* arithmetic */
        case 0x69: IMM; ADC_(RD); break; case 0x65: ZP; ADC_(RD); break; case 0x75: ZPX; ADC_(RD); break;
        case 0x6D: ABS; ADC_(RD); break; case 0x7D: ABX_R; ADC_(RD); break; case 0x79: ABY_R; ADC_(RD); break;
        case 0x61: IZX; ADC_(RD); break; case 0x71: IZY_R; ADC_(RD); break;
        case 0xE9: case 0xEB: IMM; SBC_(RD); break; case 0xE5: ZP; SBC_(RD); break; case 0xF5: ZPX; SBC_(RD); break;
        case 0xED: ABS; SBC_(RD); break; case 0xFD: ABX_R; SBC_(RD); break; case 0xF9: ABY_R; SBC_(RD); break;
        case 0xE1: IZX; SBC_(RD); break; case 0xF1: IZY_R; SBC_(RD); break;
        case 0xC9: IMM; CMP_(n->a, RD); break; case 0xC5: ZP; CMP_(n->a, RD); break; case 0xD5: ZPX; CMP_(n->a, RD); break;
        case 0xCD: ABS; CMP_(n->a, RD); break; case 0xDD: ABX_R; CMP_(n->a, RD); break; case 0xD9: ABY_R; CMP_(n->a, RD); break;
        case 0xC1: IZX; CMP_(n->a, RD); break; case 0xD1: IZY_R; CMP_(n->a, RD); break;
        case 0xE0: IMM; CMP_(n->x, RD); break; case 0xE4: ZP; CMP_(n->x, RD); break; case 0xEC: ABS; CMP_(n->x, RD); break;
        case 0xC0: IMM; CMP_(n->y, RD); break; case 0xC4: ZP; CMP_(n->y, RD); break; case 0xCC: ABS; CMP_(n->y, RD); break;
        /* inc/dec */
        case 0xE6: ZP; RD; m++; WR(m); nes_nz(n, m); break; case 0xF6: ZPX; RD; m++; WR(m); nes_nz(n, m); break;
        case 0xEE: ABS; RD; m++; WR(m); nes_nz(n, m); break; case 0xFE: ABX_W; RD; m++; WR(m); nes_nz(n, m); break;
        case 0xC6: ZP; RD; m--; WR(m); nes_nz(n, m); break; case 0xD6: ZPX; RD; m--; WR(m); nes_nz(n, m); break;
        case 0xCE: ABS; RD; m--; WR(m); nes_nz(n, m); break; case 0xDE: ABX_W; RD; m--; WR(m); nes_nz(n, m); break;
        case 0xE8: n->x++; nes_nz(n, n->x); break; case 0xC8: n->y++; nes_nz(n, n->y); break;
        case 0xCA: n->x--; nes_nz(n, n->x); break; case 0x88: n->y--; nes_nz(n, n->y); break;
        /* shifts */
        case 0x0A: n->a = ASL_(n->a); nes_nz(n, n->a); break;
        case 0x4A: n->a = LSR_(n->a); nes_nz(n, n->a); break;
        case 0x2A: n->a = ROL_(n->a); nes_nz(n, n->a); break;
        case 0x6A: n->a = ROR_(n->a); nes_nz(n, n->a); break;
#define SHIFT(code, mode, fn) case code: mode; RD; m = fn(m); WR(m); nes_nz(n, m); break;
        SHIFT(0x06, ZP, ASL_) SHIFT(0x16, ZPX, ASL_) SHIFT(0x0E, ABS, ASL_)
        SHIFT(0x46, ZP, LSR_) SHIFT(0x56, ZPX, LSR_) SHIFT(0x4E, ABS, LSR_)
        SHIFT(0x26, ZP, ROL_) SHIFT(0x36, ZPX, ROL_) SHIFT(0x2E, ABS, ROL_)
        SHIFT(0x66, ZP, ROR_) SHIFT(0x76, ZPX, ROR_) SHIFT(0x6E, ABS, ROR_)
        case 0x1E: ABX_W; RD; m = ASL_(m); WR(m); nes_nz(n, m); break;
        case 0x5E: ABX_W; RD; m = LSR_(m); WR(m); nes_nz(n, m); break;
        case 0x3E: ABX_W; RD; m = ROL_(m); WR(m); nes_nz(n, m); break;
        case 0x7E: ABX_W; RD; m = ROR_(m); WR(m); nes_nz(n, m); break;
        /* jumps */
        case 0x4C: ABS; n->pc = ad; break;
        case 0x6C: { ABS; uint16_t hi = (uint16_t)((ad & 0xFF00) | ((ad + 1) & 0xFF)); n->pc = (uint16_t)(nes_rd(n, ad) | (nes_rd(n, hi) << 8)); } break;
        case 0x20: { uint16_t ret = (uint16_t)(n->pc + 1); ABS; nes_push(n, ret >> 8); nes_push(n, ret & 0xFF); n->pc = ad; } break;
        case 0x60: n->pc = (uint16_t)(nes_pop(n) | (nes_pop(n) << 8)); n->pc++; break;
        case 0x40: n->p = (uint8_t)((nes_pop(n) & ~BF) | 0x20); n->pc = (uint16_t)(nes_pop(n) | (nes_pop(n) << 8)); break;
        case 0x00: n->pc++; nes_interrupt(n, 0xFFFE, 1); c = 0; break;
        /* branches */
        case 0x10: BR(!(n->p & NF)); break; case 0x30: BR(n->p & NF); break;
        case 0x50: BR(!(n->p & VF)); break; case 0x70: BR(n->p & VF); break;
        case 0x90: BR(!(n->p & CF)); break; case 0xB0: BR(n->p & CF); break;
        case 0xD0: BR(!(n->p & ZF)); break; case 0xF0: BR(n->p & ZF); break;
        /* flags */
        case 0x18: n->p &= ~CF; break; case 0x38: n->p |= CF; break;
        case 0x58: n->p &= ~IF_; break; case 0x78: n->p |= IF_; break;
        case 0xB8: n->p &= ~VF; break; case 0xD8: n->p &= ~DF; break; case 0xF8: n->p |= DF; break;
        case 0xEA: break;
        /* unofficial NOPs */
        case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: break;
        case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2: n->pc++; break;
        case 0x04: case 0x44: case 0x64: n->pc++; break;
        case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4: n->pc++; break;
        case 0x0C: n->pc += 2; break;
        case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC: ABX_R; break;
        /* unofficial: LAX SAX DCP ISB SLO RLA SRE RRA */
        case 0xA7: ZP; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0xB7: ZPY; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0xAF: ABS; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0xBF: ABY_R; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0xA3: IZX; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0xB3: IZY_R; n->a = n->x = RD; nes_nz(n, n->a); break;
        case 0x87: ZP; WR(n->a & n->x); break; case 0x97: ZPY; WR(n->a & n->x); break;
        case 0x8F: ABS; WR(n->a & n->x); break; case 0x83: IZX; WR(n->a & n->x); break;
#define RMW_U(code, mode, body) case code: mode; RD; body; break;
#define DCP_ m--; WR(m); CMP_(n->a, m)
#define ISB_ m++; WR(m); SBC_(m)
#define SLO_ m = ASL_(m); WR(m); n->a |= m; nes_nz(n, n->a)
#define RLA_ m = ROL_(m); WR(m); n->a &= m; nes_nz(n, n->a)
#define SRE_ m = LSR_(m); WR(m); n->a ^= m; nes_nz(n, n->a)
#define RRA_ m = ROR_(m); WR(m); ADC_(m)
        RMW_U(0xC7, ZP, DCP_) RMW_U(0xD7, ZPX, DCP_) RMW_U(0xCF, ABS, DCP_) RMW_U(0xDF, ABX_W, DCP_) RMW_U(0xDB, ABY_W, DCP_) RMW_U(0xC3, IZX, DCP_) RMW_U(0xD3, IZY_W, DCP_)
        RMW_U(0xE7, ZP, ISB_) RMW_U(0xF7, ZPX, ISB_) RMW_U(0xEF, ABS, ISB_) RMW_U(0xFF, ABX_W, ISB_) RMW_U(0xFB, ABY_W, ISB_) RMW_U(0xE3, IZX, ISB_) RMW_U(0xF3, IZY_W, ISB_)
        RMW_U(0x07, ZP, SLO_) RMW_U(0x17, ZPX, SLO_) RMW_U(0x0F, ABS, SLO_) RMW_U(0x1F, ABX_W, SLO_) RMW_U(0x1B, ABY_W, SLO_) RMW_U(0x03, IZX, SLO_) RMW_U(0x13, IZY_W, SLO_)
        RMW_U(0x27, ZP, RLA_) RMW_U(0x37, ZPX, RLA_) RMW_U(0x2F, ABS, RLA_) RMW_U(0x3F, ABX_W, RLA_) RMW_U(0x3B, ABY_W, RLA_) RMW_U(0x23, IZX, RLA_) RMW_U(0x33, IZY_W, RLA_)
        RMW_U(0x47, ZP, SRE_) RMW_U(0x57, ZPX, SRE_) RMW_U(0x4F, ABS, SRE_) RMW_U(0x5F, ABX_W, SRE_) RMW_U(0x5B, ABY_W, SRE_) RMW_U(0x43, IZX, SRE_) RMW_U(0x53, IZY_W, SRE_)
        RMW_U(0x67, ZP, RRA_) RMW_U(0x77, ZPX, RRA_) RMW_U(0x6F, ABS, RRA_) RMW_U(0x7F, ABX_W, RRA_) RMW_U(0x7B, ABY_W, RRA_) RMW_U(0x63, IZX, RRA_) RMW_U(0x73, IZY_W, RRA_)
        default: break;   /* KIL and rare unofficial opcodes: ignored */
        }
        n->cyc += c;
    }
}

/* ---------------- PPU rendering (one scanline) ---------------- */
/* Line buffer with an 8-pixel margin on each side: tiles are written whole
 * (8 pixels at a time) without bounds checks; pixel x is at nes_lbuf[x + 8]. */
static uint8_t nes_lbuf[256 + 24];
static uint8_t nes_bgc[256 + 24];           /* background colour index 0..3 (0 = transparent) */
#define nes_line (nes_lbuf + 8)
static uint32_t nes_spread_lo[256], nes_spread_hi[256];   /* bit b of a byte -> bit 0/8/16/24 of two words */
static uint8_t nes_tables_ready;
static void nes_init_tables(void) {
    for (int v = 0; v < 256; v++) {
        uint32_t lo = 0, hi = 0;   /* pixel 0 = bit 7 ... pixel 7 = bit 0; lo = pixels 0-3, hi = 4-7 */
        for (int p = 0; p < 4; p++) { lo |= (uint32_t)((v >> (7 - p)) & 1) << (8 * p); hi |= (uint32_t)((v >> (3 - p)) & 1) << (8 * p); }
        nes_spread_lo[v] = lo; nes_spread_hi[v] = hi;
    }
    nes_tables_ready = 1;
}
static void nes_render_line(nes_t *n, int y, int draw) {
    int bg_on = n->ppu_mask & 0x08, sp_on = n->ppu_mask & 0x10;
    if (!nes_tables_ready) nes_init_tables();
    uint8_t bgcol = n->pal[0];
    if (bg_on) {
        uint16_t v = n->v;
        int fy = (v >> 12) & 7;
        const uint16_t pt = (uint16_t)(((n->ppu_ctrl & 0x10) ? 0x1000 : 0) + fy);
        uint8_t *dst = nes_lbuf + 8 - n->fine_x, *cdst = nes_bgc + 8 - n->fine_x;
        for (int tile = 0; tile < 33; tile++, dst += 8, cdst += 8) {
            const uint8_t *ntp = n->nt[(v >> 10) & 3];
            uint8_t ti = ntp[v & 0x3FF];
            uint8_t at = ntp[0x3C0 | ((v >> 4) & 0x38) | ((v >> 2) & 7)];
            int shift = ((v >> 4) & 4) | (v & 2);
            const uint8_t *pal = n->pal + (((at >> shift) & 3) << 2);
            uint16_t pa = (uint16_t)(pt + ti * 16);
            const uint8_t *cb = n->chr_bank[pa >> 10] + (pa & 1023);
            uint8_t lo = cb[0], hi = cb[8];
            uint32_t c0 = nes_spread_lo[lo] | (nes_spread_lo[hi] << 1), c1 = nes_spread_hi[lo] | (nes_spread_hi[hi] << 1);
            uint8_t px[8] = {(uint8_t)c0, (uint8_t)(c0 >> 8), (uint8_t)(c0 >> 16), (uint8_t)(c0 >> 24),
                             (uint8_t)c1, (uint8_t)(c1 >> 8), (uint8_t)(c1 >> 16), (uint8_t)(c1 >> 24)};
            for (int b = 0; b < 8; b++) { cdst[b] = px[b]; dst[b] = px[b] ? pal[px[b]] : bgcol; }
            if ((v & 0x1F) == 31) { v &= (uint16_t)~0x1F; v ^= 0x0400; } else v++;
        }
        if (!(n->ppu_mask & 0x02)) for (int x = 0; x < 8; x++) { nes_line[x] = bgcol; nes_bgc[x + 8] = 0; }
    } else {
        for (int x = 0; x < 256; x++) { nes_line[x] = bgcol; nes_bgc[x + 8] = 0; }
    }
    if (sp_on) {
        int h = (n->ppu_ctrl & 0x20) ? 16 : 8, count = 0;
        uint8_t done[256 + 8];
        int done_clear = 0;
        const uint8_t *bgc = nes_bgc + 8;
        for (int i = 0; i < 64 && count < 8; i++) {
            const uint8_t *o = n->oam + i * 4;
            int row = y - (o[0] + 1);
            if ((unsigned)row >= (unsigned)h) continue;
            count++;
            if (!done_clear) { for (int x = 0; x < 256; x += 4) *(uint32_t *)(void *)(done + x) = 0; done_clear = 1; }
            uint8_t tile = o[1], attr = o[2];
            int sx = o[3];
            if (attr & 0x80) row = h - 1 - row;
            uint16_t pa;
            if (h == 16) pa = (uint16_t)(((tile & 1) ? 0x1000 : 0) + (tile & 0xFE) * 16 + (row >= 8 ? 16 : 0) + (row & 7));
            else pa = (uint16_t)(((n->ppu_ctrl & 0x08) ? 0x1000 : 0) + tile * 16 + row);
            const uint8_t *cb = n->chr_bank[pa >> 10] + (pa & 1023);
            uint8_t lo = cb[0], hi = cb[8];
            if (!(lo | hi)) continue;
            const uint8_t *spal = n->pal + 0x10 + ((attr & 3) << 2);
            for (int b = 0; b < 8; b++) {
                int x = sx + b;
                if (x >= 256) break;
                int bit = (attr & 0x40) ? b : 7 - b;
                int c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!c || done[x]) continue;
                if (x < 8 && !(n->ppu_mask & 0x04)) continue;
                done[x] = 1;
                if (i == 0 && bg_on && bgc[x] && x != 255) n->ppu_status |= 0x40;   /* sprite 0 hit */
                if (!(attr & 0x20) || !bgc[x]) nes_line[x] = spal[c];
            }
        }
        if (count >= 8) n->ppu_status |= 0x20;
    }
    if (draw && n->line_cb) n->line_cb(n->line_ctx, y, nes_line);
}

/* sprite 0 hit only (skipped frames): render the lines that sprite 0 covers */
static int nes_line_has_sprite0(const nes_t *n, int y) {
    int h = (n->ppu_ctrl & 0x20) ? 16 : 8, sy = n->oam[0] + 1;
    return y >= sy && y < sy + h;
}

/* Run one frame (262 scanlines, 312 in PAL mode). */
static void nes_frame(nes_t *n, int draw) {
    int rendering;
    const int lines = n->is_pal ? 312 : 262;
    for (int line = 0; line < lines; line++) {
        n->scanline = line;
        /* NTSC 113.67 CPU cycles per line; PAL 106.5625 (vblank of 70 lines, which
         * PAL games such as Pin Bot (Europe) use to load the graphics) */
        int64_t target = n->cyc + (n->is_pal ? ((line & 15) < 9 ? 107 : 106) : (line % 3 == 2 ? 114 : 113));
        rendering = (n->ppu_mask & 0x18) != 0;
        if (line < 240) {
            nes_cpu_run(n, target - 28);          /* most of the line, then the PPU reads v */
            if (rendering) {
                int vis = draw && line >= 8 && line < 232;   /* the phone shows lines 8..231 */
                if (vis || (!(n->ppu_status & 0x40) && nes_line_has_sprite0(n, line))) nes_render_line(n, line, vis);
                /* end of line: vertical increment, horizontal copy from t */
                uint16_t v = n->v;
                if ((v & 0x7000) != 0x7000) v += 0x1000;
                else {
                    v &= (uint16_t)~0x7000;
                    int cy = (v & 0x03E0) >> 5;
                    if (cy == 29) { cy = 0; v ^= 0x0800; } else if (cy == 31) cy = 0; else cy++;
                    v = (uint16_t)((v & ~0x03E0) | (cy << 5));
                }
                n->v = (uint16_t)((v & ~0x041F) | (n->t & 0x041F));
                if (n->mapper == 4 || n->mapper == 119) nes_m4_scanline(n);
            } else if (draw && n->line_cb && line >= 8 && line < 232) {
                for (int x = 0; x < 256; x++) nes_line[x] = n->pal[0];
                n->line_cb(n->line_ctx, line, nes_line);
            }
            nes_cpu_run(n, target);
        } else if (line == 241) {
            n->ppu_status |= 0x80;
            if (n->ppu_ctrl & 0x80) n->nmi_pending = 1;
            nes_cpu_run(n, target);
        } else if (line == lines - 1) {
            n->ppu_status &= (uint8_t)~0xE0;
            if (rendering) n->v = (uint16_t)((n->v & ~0x7BE0) | (n->t & 0x7BE0));
            nes_cpu_run(n, target);
        } else nes_cpu_run(n, target);
    }
    n->frames++;
}

/* PAL guess: NES 2.0 timing byte, iNES byte 9, or "(E)", "(Europe)", "(PAL)" in the name */
static int nes_guess_pal(const uint8_t *rom, const char *name) {
    if ((rom[7] & 0x0C) == 0x08) return (rom[12] & 3) == 1;
    if (rom[9] & 1) return 1;
    for (const char *p = name; p && *p; p++) {
        if (p[0] != '(') continue;
        const char *q = p + 1;
        if ((q[0] == 'E' && q[1] == ')') || (q[0] == 'E' && q[1] == 'u' && q[2] == 'r') ||
            (q[0] == 'P' && q[1] == 'A' && q[2] == 'L') || (q[0] == 'G' && q[1] == ')') ||
            (q[0] == 'I' && q[1] == ')') || (q[0] == 'F' && q[1] == ')')) return 1;
    }
    return 0;
}
/* Load an iNES image (kept in caller memory). 0 = ok. */
static int nes_load(nes_t *n, const uint8_t *rom, uint32_t size) {
    uint8_t *z = (uint8_t *)n;
    for (uint32_t i = 0; i < sizeof(*n); i++) z[i] = 0;
    if (size < 16 || rom[0] != 'N' || rom[1] != 'E' || rom[2] != 'S' || rom[3] != 0x1A) return -1;
    uint32_t prg = rom[4] * 16384u, chr = rom[5] * 8192u, off = 16 + ((rom[6] & 4) ? 512 : 0);
    if (!prg || off + prg + chr > size) return -2;
    n->mapper = (rom[6] >> 4) | (rom[7] & 0xF0);
    if (n->mapper != 0 && n->mapper != 1 && n->mapper != 2 && n->mapper != 3 && n->mapper != 4 && n->mapper != 7 && n->mapper != 119) return -3;
    n->prg = rom + off; n->prg_size = prg;
    n->chr_rom = chr ? rom + off + prg : 0; n->chr_size = chr;
    n->chr = chr ? (uint8_t *)(uintptr_t)(rom + off + prg) : n->chr_ram;
    if (n->mapper == 119 && !chr) return -3;
    n->chr_wr = chr ? 0u : 0xFFu;
    n->four_screen = (rom[6] & 8) != 0;
    nes_set_mirror(n, (rom[6] & 1) ? 1 : 0);
    nes_prg8(n, 0, 0); nes_prg8(n, 1, 1); nes_prg8(n, 2, -2); nes_prg8(n, 3, -1);
    for (int i = 0; i < 8; i++) nes_chr1(n, i, i);
    if (n->mapper == 1) { n->m1_ctrl = 0x0C; nes_m1_update(n); }
    if (n->mapper == 4 || n->mapper == 119) { for (int i = 0; i < 8; i++) n->m4_reg[i] = (uint8_t)i; nes_m4_update(n); }
    if (n->mapper == 7) { nes_prg8(n, 0, 0); nes_prg8(n, 1, 1); nes_prg8(n, 2, 2); nes_prg8(n, 3, 3); nes_set_mirror(n, 2); }
    n->s = 0xFD; n->p = 0x24;
    n->pc = (uint16_t)(nes_rd(n, 0xFFFC) | (nes_rd(n, 0xFFFD) << 8));
    return 0;
}

/* NES palette -> RGB565 (2C02 standard colours) */
static const uint16_t nes_rgb565[64] = {
    0x73AE,0x20D1,0x0015,0x4013,0x880E,0xA802,0xA000,0x7840,0x4160,0x0220,0x0280,0x01E2,0x19EB,0x0000,0x0000,0x0000,
    0xBDF7,0x039D,0x21DD,0x801E,0xB817,0xE00B,0xD940,0xCA61,0x8B80,0x04A0,0x0540,0x0487,0x0411,0x0000,0x0000,0x0000,
    0xFFDF,0x3DFF,0x5C9F,0x445F,0xF3DF,0xFB96,0xFB8C,0xFCC7,0xF5C7,0x8682,0x4EC9,0x5FD3,0x075B,0x630C,0x0000,0x0000,
    0xFFFF,0xAF3F,0xC6BF,0xD65F,0xFE3F,0xFE3B,0xF6F6,0xFED5,0xFF34,0xE7F4,0xAF97,0xB7F9,0x9FFE,0xBDF7,0x0000,0x0000,
};

#endif
