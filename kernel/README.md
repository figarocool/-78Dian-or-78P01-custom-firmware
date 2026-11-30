# Kernel moderno: stato del porting 78P01

Base di lavoro: `/usr/src/linux-6.18.37`. Il sorgente include `arch/arm/boot/dts/mediatek/mt6592.dtsi` e il reference board `mt6592-evb.dts`.

## Dati confermati sul telefono (anche via ADB root)

- Much Snail 78P01, build Android 5.6.24, SoC MT6592, ARMv7/Cortex-A7.
- Kernel stock: Linux 3.4.39, SMP, compilato per ARMv7.
- **Mappa fisica RAM** (da `/proc/iomem`, salvata in `drivers/live-root/iomem.txt`):
  - `0x80000000-0xfbffffff` (1984 MiB) System RAM (`Kernel code` a `0x80008000`)
  - `0xfc000000-0xfd7fffff` (24 MiB) carveout riservato
  - `0xfd800000-0xff1fffff` (26 MiB) System RAM
  - `0xff300000-0xffffffff` (13 MiB) `mtkfb.0` framebuffer fisico
- **Cmdline bootloader LK**: `console=ttyMT0,921600n1 ... lcm=0-fl11280_dsi_vdo_lcm_drv fps=6276 ...`
- **Pannello LCD**: `fl11280_dsi_vdo_lcm_drv` (FL11280 MIPI-DSI Video mode), `720x1280`, 32 bpp, stride `2880`, framebuffer attivo a `0xff300000` (utilizzabile con `simple-framebuffer` per i primi boot test su Linux 6.18.37).
- **Periferiche I2C confermate**: `FT5336` touch (`0-0038`), `fan53555` (`1-0060`), `fan5405` (`1-006a`), `mt6333` (`1-006b`), `ncp6335` (`1-001c`), `LTR_559ALS` (`2-0023`), `mmc3416x` (`2-0030`), `leds-BD7710` (`2-0033`), `MPU6050` (`2-0068`/`0069`).
- **GPU**: Mali-450 MP4 a `0x13040000` (compatibile con driver upstream `lima`).
- **eMMC/SD**: `mtk-msdc.0` (`0x11230000`, IRQ 103), `mtk-msdc.1` (`0x11240000`, IRQ 104).
- **Boot protocol**: `firmware/boot.img` ha `dt_size=0`, quindi per avviare Linux 6.18.37 da LK stock si usa **`CONFIG_ARM_APPENDED_DTB=y`** (`zImage-dtb`, DTB accodato al `zImage` dentro il wrapper MTK `KERNEL`).

## Cosa copre il kernel upstream

Il `mt6592.dtsi` Linux 6.18.37 descrive CPU Cortex-A7, timer, GIC/sysirq e quattro UART disabilitate. Il DTS EVB aggiunge solo il modello della scheda e una mappa RAM da 1 GiB. Non va riusata sul 78P01: il telefono ha circa 2 GiB utilizzabili e la mappa fisica non è nota.

Il driver keypad, touchscreen e joystick del kernel Android 3.4, il controller display/pannello, le linee GPIO/regolatori e la sequenza di accensione non sono ancora descritti per questa scheda. I moduli stock sono legati a `3.4.39 SMP preempt mod_unload ARMv7` e non sono caricabili direttamente sul kernel 6.x.

Il confronto blocco per blocco è in `device-tree/support-matrix.md`. Nel sorgente upstream è presente il driver UART MediaTek compatibile, ma non sono stati trovati i driver board-specific `mtk-kpd` e `mtk-tpd` né una descrizione grafica MT6592 del telefono.

## File di lavoro

`device-tree/mt6592-much-78p01.dts` è solo un guscio identificativo che riusa il DTSI SoC upstream. È intenzionalmente incompleto e non avviabile: non contiene una mappa RAM inventata né periferiche con pin/interrupt non verificati.

## Dati mancanti prima di un DTB avviabile

1. Mappa fisica RAM completa, inclusi carveout modem/GPU/secure e indirizzo di boot.
2. Boot protocol effettivo di LK/preloader e modalità per passare DTB al kernel.
3. UART/console e pinmux utilizzabili per ottenere log early boot.
4. GPIO, interrupt, clock, reset, regolatori e timings di pannello/touchscreen.
5. Descrizione e driver upstream o nuovi per keypad, joystick analogico, touchscreen, display, eMMC e PMIC.

Nessun kernel moderno o DTB è stato flashato. Il telefono resta avviabile con Android stock e ADB autorizzato.
