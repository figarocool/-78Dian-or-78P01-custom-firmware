# PPSSPP nel firmware PSP Phone

PPSSPP v1.20.4 compilato per il MT6592 (Cortex-A7, NEON, musl) e incluso in
`/system/ppsspp`. La XMB lo avvia per `.iso`, `.cso` ed `EBOOT.PBP`; la GUI di
PPSSPP non è mai raggiungibile.

## Compilazione
`emu/build.sh`: clona PPSSPP, applica `patches/ppsspp-78p01.patch`, compila SDL2
2.32.8 ridotto (KMS/DRM + GLES, evdev, ALSA) e PPSSPP con clang 18 sul sysroot
Alpine armv7 (`tools/make_sysroot.py`). `tools/build_firmware.py` copia eseguibile,
asset e librerie (Mesa, SDL2, musl) in `/system`.

## Percorso video
LK lascia il pannello acceso a 0xff300000 (RGB565 720x1280). Il kernel usa
`simpledrm` su quella memoria: PPSSPP disegna con la GPU Mali-450 (Mesa
`lima`, abbinata al display da `kmsro`) tramite SDL2 `kmsdrm`. Il firmware usa
ancora `/dev/fb0` (emulazione fbdev, aggiornamento portato da 50 a ~16 ms).
L'immagine PSP è ruotata dalla GPU (`InternalScreenRotation = 4`), come la XMB
in orizzontale. Se `lima` non parte, Mesa ripiega su `kms_swrast`: lento ma visibile.

## Patch a PPSSPP (`patches/ppsspp-78p01.patch`)
- `PSPPHONE_KIOSK`: qualunque schermata diversa dal gioco chiude PPSSPP
  (fine gioco, errori di avvio, menu di pausa), quindi si torna alla XMB.
- `PSPPHONE_MEMSTICK`: memory stick scelta dal firmware (salvataggi in `PSP/SAVEDATA`).
- SIGUSR1: PPSSPP salva la configurazione del CRTC, rilascia il DRM master e si
  ferma. Con SIGCONT riprende il master e ripristina il CRTC (un page flip legacy
  non può cambiare formato RGB565 -> XRGB8888). Serve per HOME e chiamate.
- CMake: GLES tramite SDL2, senza EGL/X11 diretti.

## Test (QEMU, Cortex-A7)
- `emu/test-qemu.sh` -> `PPSSPP_QEMU_PASS`: pspautotests CPU/FPU/VFPU con JIT ARM.
  Differenze note: 4 test non risolti anche upstream (`tests_next`) e il NaN di `vh2f`.
- `emu/test/run.py` -> `VIDEO_TEST_PASS`: simple-framebuffer + simpledrm come sul
  telefono, PPSSPP reale (Mesa software in QEMU). Verifica uscita a fine gioco,
  animazione sullo schermo, dialogo HOME del firmware, ripresa e orientamento.
- `ui/test/run.sh` -> `GS_TEST_PASS`: tasti, HOME, chiamata in arrivo durante il gioco.

## Audio
SDL2 usa ALSA: `default` = `plug` su `hw:0,0` (AFE DL1), vedi
`drivers/audio-reverse/MT6592_78P01_AUDIO.md`.

## Non ancora fatto
- GPU `lima` e velocità reali da provare sul telefono (QEMU non ha la Mali-450).
- Mesa di Alpine porta LLVM/X11 (~116 MiB in `/system/lib`): una Mesa con solo
  lima/kmsro sarebbe molto più piccola.
- Conversione XRGB8888 -> RGB565 fatta da simpledrm sulla CPU a ogni fotogramma.
