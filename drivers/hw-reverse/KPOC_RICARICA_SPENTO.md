# Ricarica a telefono spento (KPOC)

## Stock
- LK (`firmware/lk.bin`, base `0x81E00000`, Thumb) passa al kernel l'ATAG
  `0x41000802` (ATAG_BOOT) con la modalità di avvio: 8 = KERNEL_POWER_OFF_CHARGING,
  9 = LOW_POWER_OFF_CHARGING. Funzione che costruisce gli ATAG: `0x81E18CDC`,
  scrittore di ATAG_BOOT: `0x81E029C8`. In cmdline c'è anche `boot_reason=`.
- Android in quella modalità avvia `/system/bin/ipod` (`libipod.so`): animazione di
  carica, pressione lunga del tasto 500 ms (`check_long_press_duration`, `0x1F4`) ->
  avvio, caricatore scollegato -> "3s countdown to shutdown".
- Spegnimento (`mt_power_off`): RTC MT6322 via PWRAP (`hal_rtc_bbpu_pwdn`: sblocco
  `0x8036` = `0x586A`/`0x9136`, `0x803E` bit 5 se `0x802C & 0x1F00 == 0`,
  `RTC_BBPU 0x8000 = 0x4309`, trigger `0x803C`), poi se il caricatore tiene acceso il
  PMIC `arch_reset(0, "charger")`.
- Riavvio (`wdt_arch_reset(modo)`): `0x10007024` bit 1 = modo (1 normale, 0 = come
  un'accensione col caricatore, LK rientra in KPOC), `WDT_SWRST 0x10007014 = 0x1209`.
- Rilevamento caricatore: PMIC `0x0000` bit 5; tasto accensione: `0x142` bit 1 (attivo basso).

## Nostro firmware
- `arch/arm/boot/compressed/atags_to_fdt.c`: ATAG_BOOT -> `/chosen/mediatek,boot-mode`
  (il kernel usa `CMDLINE_FORCE`, la riga di LK resta in `/chosen/bootargs`).
- `drivers/misc/mt6592_platform_subsys.c`: riavvio e spegnimento come lo stock
  (priorità sopra il watchdog upstream). Prima il riavvio non impostava il bit 1:
  con il caricatore collegato poteva ripartire in ricarica invece che nel sistema.
- `ui/kpoc.h`: schermata di carica al posto di `ipod`; il sistema non viene avviato.
- `ui/xmb_fb.c`: `fb_take_display()` all'avvio. Con simpledrm lo schermo mostra fb0
  solo dopo un mode set: senza, restava l'ultima immagine di LK.
- Test: `ui/test/kpoc_test.py` (QEMU, PMIC finto) -> `KPOC_TEST_PASS`.
