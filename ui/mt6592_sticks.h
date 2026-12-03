#ifndef MT6592_STICKS_H
#define MT6592_STICKS_H

/* The caller maps AUXADC and provides now_ms(). */
#define HW_STICK_AXES 4
static volatile uint16_t *auxadc_mmio;
static int hw_stick_center[HW_STICK_AXES];
static int hw_stick_right_ready;

/* Stock IMM_auxadc_GetOneChannelValue uses 16-bit CON1 and waits for
 * the previous ready bit to clear before requesting a fresh conversion. */
static int auxadc_wait(volatile uint16_t *reg, uint16_t mask, uint16_t value) {
    const unsigned start = now_ms();
    do {
        for (int i = 0; i < 32; ++i)
            if ((*reg & mask) == value) return 1;
    } while (now_ms() - start < 2);
    return 0;
}

static int auxadc_read_ch(int ch) {
    if (!auxadc_mmio) return -1;
    if (ch >= 14 && !hw_stick_right_ready) {
        /* Stock disables the legacy pen IRQ before sampling 14/15.
         * The phone's FT5336 touchscreen uses its own I2C controller. */
        auxadc_mmio[0x5C / 2] |= 1;
        auxadc_mmio[0x60 / 2] |= 5;
        auxadc_mmio[0x64 / 2] |= 1;
        if (!auxadc_wait(auxadc_mmio + 0x64 / 2, 1, 0)) return -1;
        (void)auxadc_mmio[0x74 / 2];
        hw_stick_right_ready = 1;
    }
    if (!auxadc_wait(auxadc_mmio + 0x10 / 2, 1, 0)) return -1;
    volatile uint16_t *data = auxadc_mmio + (0x14 + ch * 4) / 2;
    const uint16_t bit = 1u << ch;
    auxadc_mmio[0x04 / 2] &= ~bit;
    if (!auxadc_wait(data, 0x1000, 0)) return -1;
    auxadc_mmio[0x04 / 2] |= bit;
    if (!auxadc_wait(data, 0x1000, 0x1000)) return -1;
    return *data & 0x0FFF;
}

static void hw_read_sticks(int axes[HW_STICK_AXES]) {
    static const int channels[HW_STICK_AXES] = { 0, 1, 15, 14 };
    for (int axis = 0; axis < HW_STICK_AXES; ++axis) {
        axes[axis] = 128;
        int raw = auxadc_read_ch(channels[axis]);
        if (raw < 0) continue;
        if (!hw_stick_center[axis]) {
            if (raw >= 320 && raw <= 3600) hw_stick_center[axis] = raw;
            continue;
        }
        int delta = raw - hw_stick_center[axis];
        if ((axis & 1) == 0) delta = -delta; /* stock X axes run high to low */
        if (delta > -96 && delta < 96) continue;
        int value = 128 + delta / 5;
        axes[axis] = value < 0 ? 0 : (value > 255 ? 255 : value);
    }
}

#endif
