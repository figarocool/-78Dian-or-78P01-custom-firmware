# Inventario ADB live del MUCH Snail 78P01

Dati letti dal telefono avviato con la build Much 5.6.24 via ADB. ADB funziona in modalità MTP+ADB; `adb shell` è UID 2000 (`shell`), non root.

## Hardware e kernel

- SoC: MediaTek MT6592, ARMv7 Cortex-A7.
- Kernel: Linux 3.4.39, build 11 ottobre 2014, SMP, compilatore GCC 4.6.
- eMMC: `/dev/block/mmcblk0`, 15,371,264 blocchi da 1 KiB; le partizioni sono elencate in `system-inventory.txt`.
- Moduli caricati al momento dell'inventario: `wlan_mt`, `mtk_wmt_wifi_soc`, `mtk_fm_drv`, `mtk_stp_gps_soc`, `mtk_stp_bt_soc`, `mtk_stp_wmt_soc`, `mali`, `exfat_fs`, `exfat_core`, `ntfs`, `cifs`.
- Il vermagic di `wlan_mt.ko` è `3.4.39 SMP preempt mod_unload ARMv7`: i moduli non sono riutilizzabili direttamente su un kernel Linux moderno.

## Input e sensori

- Joystick analogici e direzioni: `/dev/input/event0`, dispositivo `joystick`; assi ABS_X/Y/Z/RZ e BTN_THUMBL/BTN_THUMBR.
- Tasti: `/dev/input/event1`, `mtk-kpd`.
- Touchscreen: `/dev/input/event4`, `mtk-tpd`, coordinate 720x1280.
- Sensori enumerati: accelerometro Bosch BMA056, prossimità/luminosità ROHM RPR410, giroscopio Invensensor MPU3050c, orientamento/campo magnetico Bosch BMM056.

## File acquisiti

- `modules/`: moduli `.ko` letti da `/system/lib/modules`.
- `lib-hw/hw/` e `vendor-lib-hw/hw/`: HAL Android per audio, Bluetooth, camera, GPS, grafica, alimentazione e sensori.
- `egl/egl/`: librerie EGL/GLES Mali.
- `keylayout/`, `keychars/`: configurazioni Android per mappatura tasti e caratteri.
- `system-inventory.txt`: build, kernel, moduli attivi, mount e partizioni.
- `hardware-inventory.txt`: moduli e HAL disponibili, input, device platform e proprietà hardware.
- `getevent-layout.txt`: capability dettagliate dei device input.
- `sensorservice.txt`: sensori enumerati da Android.

Il link `wlan.ko` sul dispositivo punta a `wlan_mtk_connsys_mt6592.ko`, che non è presente nel filesystem stock; è stato acquisito il modulo effettivo `wlan_mt.ko`. L'accesso shell non root non permette di leggere `/proc/cmdline` né di acquisire partizioni raw.
