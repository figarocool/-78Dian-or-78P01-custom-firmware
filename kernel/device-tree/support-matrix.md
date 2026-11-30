# Compatibilità hardware: kernel 6.18.37

Esito della ricerca nel sorgente locale `/usr/src/linux-6.18.37` e del confronto con l'inventario ADB stock.

| Blocco | Evidenza sul 78P01 | Stato upstream trovato | Prossimo dato/lavoro |
|---|---|---|---|
| SoC, CPU, timer, GIC, sysirq | MT6592, ARMv7, 8 Cortex-A7 | Base presente in `mediatek/mt6592.dtsi` | Serve il boot protocol e il DTB della scheda |
| UART | `/dev/ttyMT0`–`ttyMT3`; quattro controller nel DTSI | Compatibile `mediatek,mt6577-uart` supportato dal driver 8250 MediaTek | Identificare quale UART è console e ricostruire pinmux/clock |
| eMMC | `mmcblk0`, due boot area e partizioni enumerate | Nessun binding/controller MT6592 individuato nella descrizione SoC | Mappare controller, clock, pinctrl, bus width e reset |
| Tasti fisici | `mtk-kpd` su event1 | Nessun driver `mtk-kpd`/MT6592 trovato | Ottenere key matrix e GPIO dal sorgente/vendor kernel |
| Joystick | `joystick` su event0, ABS_X/Y/Z/RZ e due thumb button | Nessun driver omonimo trovato | Tracciare chip, bus, registri e calibrazione dal kernel stock |
| Touchscreen | `mtk-tpd`, event4, coordinate 720x1280 | Nessun driver `mtk-tpd` trovato | Identificare controller I2C/SPI, indirizzo e interrupt |
| Display | 1280x720 dichiarati dal prodotto; touch ruotato 720x1280 | Nessun nodo MT6592 phone/display nel DTSI upstream | Identificare panel, interfaccia MIPI/DSI, timings, reset e backlight |
| GPU | `mali.ko`, HAL Mali, Mali-450MP4 da inventario firmware | Nessuna integrazione DRM MT6592 trovata | Separare prima framebuffer/display; non assumere compatibilità HAL Android |
| Sensori | BMA056, RPR410, MPU3050c, BMM056 via SensorService | Chip riconoscibili ma bus/indirizzi non ricavati | Mappare I2C, interrupt, alimentazioni e orientamento |
| Modem | CCCI/MTK, script stock su `/dev/ttyC0` | Nessun binding CCCI MT6592 pronto per questa scheda | Leggere CCCI/proprietary protocol con privilegi e memoria mappata |

Questa matrice non certifica che un driver upstream sia utilizzabile senza adattamento: richiede comunque un DT valido e le risorse elettriche/mux corrette.
