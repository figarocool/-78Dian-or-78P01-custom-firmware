# 78P01 Live Root Diagnostics

Dati estratti dal telefono Much Snail 78P01 tramite `work/boot-adb-root.img` (`uid=0(root)`, `ro.adb.secure=1`).

## Dati hardware chiave confermati

- **Kernel cmdline (da LK):** `console=ttyMT0,921600n1 vmalloc=496M slub_max_order=0 lcm=0-fl11280_dsi_vdo_lcm_drv fps=6276 bootprof.pl_t=1606 bootprof.lk_t=1136 printk.disable_uart=1 boot_reason=0`
- **Mappa fisica RAM (`/proc/iomem`):**
  - `0x80000000-0xfbffffff`: System RAM (1984 MiB; kernel code `0x80008000-0x80838fff`)
  - `0xfc000000-0xfd7fffff`: carveout riservato (24 MiB)
  - `0xfd800000-0xff1fffff`: System RAM (26 MiB)
  - `0xff200000-0xff2fffff`: gap riservato (1 MiB)
  - `0xff300000-0xffffffff`: `mtkfb.0` framebuffer (13 MiB)
- **Display / Pannello LCD:** `fl11280_dsi_vdo_lcm_drv` (FL11280 MIPI-DSI Video mode), `720x1280`, 32 bpp, stride `2880`, virtual `720x3840`, ~62.76 fps.
- **Periferiche I2C rilevate:**
  - `i2c-0` (`0x11007000`, IRQ 108): `0x38` **FT5336** (touchscreen capacitivo FocalTech)
  - `i2c-1` (`0x11008000`, IRQ 109): `0x18` FM50AF, `0x1c` ncp6335, `0x60` **fan53555**, `0x6a` **fan5405**, `0x6b` **mt6333**, `0x7f` kd_camera_hw
  - `i2c-2` (`0x11009000`, IRQ 110): `0x23` **LTR_559ALS**, `0x30` **mmc3416x**, `0x33` **leds-BD7710**, `0x68` **MPU6050G**, `0x69` **MPU6050GY**
- **Periferiche SoC MT6592 (MMIO / IRQ GIC):**
  - `mtk-uart.0..3`: `0x11002000`, `0x11003000`, `0x11004000`, `0x11005000`
  - `mt-spi.0`: `0x1100a000` (IRQ 142)
  - `mtk-msdc.0` (eMMC): `0x11230000` (IRQ 103), `mtk-msdc.1` (SD): `0x11240000` (IRQ 104)
  - `Mali-450 MP4`: `0x13040000-0x13057100` (GP/PP0..PP3/MMU/L2/DLBU, IRQ 234..244)
  - `musb-hdrc.0` (USB OTG): IRQ 96
  - `mtk-kpd`: IRQ 188, `pmic_wrap`: IRQ 187, `EINT`: IRQ 177, `mt6592-gpt`: IRQ 176
- **Joystick (`input0`):** driver interno nel kernel (`joystick_work`, `joystick_readproc`, `right_joystick_enable_readproc`, `joystick_mode_readproc`), collegato via AUXADC/GPIO (visibile anche `adc_api` in `dmesg.txt`).

## File raccolti

- `cmdline.txt`, `iomem.txt`, `interrupts.txt`, `meminfo.txt`, `cpuinfo.txt`, `version.txt`
- `hw_summary.txt`, `sysfs_devices.txt`, `input_and_platform_drivers.txt`, `mtgpio_pin.txt`
- `dumchar_info.txt`, `partitions.txt`, `modules.txt`, `clkmgr.txt`, `mtk_proc_nodes.txt`
- `bootprof.txt`, `dmesg.txt`, `kallsyms.txt`, `proc_list.txt`
