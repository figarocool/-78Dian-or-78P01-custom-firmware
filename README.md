# PSP Phone OS per MUCH Snail 78P01 / 78Dian (MT6592)

Firmware personalizzato che sostituisce Android 4.2.2 sul **MUCH Snail W1 /
78P01** (noto anche come 78Dian), il telefono Android con controlli da console
basato su MediaTek **MT6592**. Al posto di Android gira **Linux 6.18.37** con
un'interfaccia propria in stile **PSP** (XMB in orizzontale, home da telefono
in verticale) e l'emulatore **PPSSPP** integrato.

> Progetto sperimentale. Molte parti sono state ricostruite per reverse
> engineering del firmware originale e provate in QEMU; la verifica sul
> telefono reale è in corso. Leggere la sezione [Stato](#stato) prima di flashare.

## Indice
- [Hardware](#hardware)
- [Stato](#stato)
- [Architettura](#architettura)
- [Cosa è stato fatto](#cosa-è-stato-fatto)
- [Compilare](#compilare)
- [Aggiornare i driver](#aggiornare-i-driver)
- [Aggiornare il firmware](#aggiornare-il-firmware)
- [Flashare](#flashare)
- [Test](#test)
- [Struttura del repository](#struttura-del-repository)
- [Cosa non è incluso](#cosa-non-è-incluso)

## Hardware

| Componente | Dettaglio |
|---|---|
| SoC | MediaTek MT6592, 8× Cortex-A7, GPU Mali-450 MP4 |
| PMIC | MT6322 (codec audio, RTC, regolatori) via PMIC_WRAP |
| Display | FL11280 MIPI-DSI 720×1280, framebuffer lasciato acceso da LK a `0xff300000` (RGB565) |
| Touch | FT5336 (I2C) |
| Comandi | croce, ✕ ○ □ △, L/R, START/SELECT, HOME su GPIO; stick analogico su AUXADC |
| Sensori | MPU6050 (rotazione) |
| Ricarica | FAN5405 (I2C) |
| Audio | AFE MT6592 + codec MT6322 + amplificatore esterno su GPIO 119 |
| Radio | modem MD1 interno (CCCI/CCIF), Wi-Fi CONNSYS MT6592 |
| Avvio | preloader + LK stock (non modificati), boot.img in formato MediaTek |

## Stato

| Area | Stato |
|---|---|
| Avvio Linux 6.18.37 da LK stock | immagini generate; da verificare sul telefono |
| Interfaccia PSP Phone (XMB + home telefono) | implementata |
| Display (`simpledrm` + fbdev per l'interfaccia) | implementato, provato in QEMU |
| GPU Mali-450 (`lima`) | nel kernel; da verificare sul telefono |
| PPSSPP integrato, senza la sua interfaccia | compilato, provato in QEMU (CPU/JIT, video, audio) |
| Tasti → giochi (joypad virtuale), HOME, pausa | provato in QEMU |
| Audio (driver ALSA ricostruito dallo stock) | provato in QEMU in simulazione; da verificare sul telefono |
| Ricarica a telefono spento (KPOC), spegnimento, riavvio | provati in QEMU con PMIC simulato |
| Chiamata in arrivo durante il gioco | interfaccia pronta; manca il modem |
| Modem (chiamate, SMS) | interfaccia e controllo AT presenti; funzionamento radio da verificare sul telefono |
| Wi-Fi | driver MediaTek portato a 6.18 (`drivers/mt6592-wlan-618`); da verificare |
| Fotocamere (OV8858 posteriore, GC2235 frontale) | anteprima, foto 2 MP, flash, esposizione e colore automatici, provati sul telefono; taratura colori con una scena illuminata da fare |
| Microfono, auricolare, rilevamento cuffie | non fatti |

## Architettura

```
LK stock ──ATAG (cmdline, boot mode)──► Linux 6.18.37 (zImage + DTB accodato)
                                          │
                                          ├─ simpledrm ── fb0 ──► interfaccia PSP (PID 1, C freestanding)
                                          │        └──── KMS ───► PPSSPP (SDL2 kmsdrm + Mesa lima/kmsro)
                                          ├─ mt6592-afe (ALSA) ─► DL1: giochi/app   DL2: suoni interfaccia
                                          ├─ uinput ─────────────► joypad virtuale "78P01 PSP Pad"
                                          └─ mt6592_platform_subsys: GPU on, modem MD1, Wi-Fi, riavvio/spegnimento
```

- `/` (initramfs nel boot.img): l'interfaccia `init` scritta in C senza libc
  (`ui/xmb_fb.c`), che fa da PID 1.
- `/system` (partizione ANDROID, ext4 sola lettura): PPSSPP, librerie armv7
  musl (SDL2, Mesa, alsa-lib), firmware radio e Wi-Fi.
- `/persist` (partizione APP): impostazioni, contatti, dati delle app.
- Memory stick dei giochi PSP: memoria interna (`/mnt/internal/media/0`) o microSD.

## Cosa è stato fatto

### Kernel (`kernel/`)
- Linux 6.18.37 + `kernel/patches/linux-6.18.37-78p01.patch`, configurazione
  completa `kernel/config-6.18.37-78p01` (frammento leggibile in `kernel/78p01_min.config`), device tree `kernel/device-tree/mt6592-much-78p01.dts`.
- Mappa RAM e periferiche dai dump del telefono (`drivers/live-root/`).
- `drivers/misc/mt6592_platform_subsys.c`: accensione della GPU, mailbox del
  modem e copia del firmware MD1, Wi-Fi CONNSYS, **riavvio e spegnimento come
  lo stock** (watchdog, RTC del MT6322).
- `sound/arm/mt6592-afe.c`: **driver audio ALSA** (vedi sotto).
- Decompressore: copia la modalità di avvio di LK (ATAG `0x41000802`) in
  `/chosen/mediatek,boot-mode`.
- `simpledrm` al posto di `simplefb`; aggiornamento fbdev a ~16 ms.

### Interfaccia (`ui/`)
- XMB stile PSP in orizzontale e home da telefono in verticale, 13 temi,
  rubrica, chiamate e SMS (interfaccia), file manager, impostazioni, rotazione
  con MPU6050, retroilluminazione, vibrazione, batteria, USB mass storage e
  rete USB, report diagnostico su USB.
- `ui/game_session.h`: sessione di gioco. Tasti GPIO e stick inviati al gioco
  come joypad virtuale; **HOME** mette in pausa e mostra «VUOI USCIRE DAL
  GIOCO?»; **chiamata in arrivo** congela il gioco, poi chiede se riprendere.
- `ui/kpoc.h`: **ricarica a telefono spento** al posto di `ipod` di Android.
- `ui/mt6592_audio.h`: suoni dell'interfaccia tramite ALSA (DL2).

### PPSSPP (`emu/`)
- PPSSPP v1.20.4 compilato per Cortex-A7 con NEON (clang 18, musl, sysroot
  Alpine armv7), SDL2 2.32.8 ridotto (KMS/DRM, GLES, evdev, ALSA).
- Patch `emu/patches/ppsspp-78p01.patch`: modalità kiosk (nessuna schermata
  di PPSSPP, a fine gioco si torna al firmware), memory stick scelta dal
  firmware, cessione e ripresa del display (DRM master + ripristino CRTC) per
  HOME e chiamate.
- Immagine PSP ruotata dalla GPU per il pannello verticale; tasti touch,
  menu di pausa e salvataggi gestiti dal firmware.

### Player video

Apri i video dalla categoria **Video** della XMB o dal gestore file.
Il player usa FFmpeg per aprire AVI (incluso DivX 3) e MKV, oltre a MP4, MOV,
WebM, MPEG, VOB, TS, WMV, FLV, 3GP e altri contenitori. Ho verificato la
decodifica ARM di un AVI DivX 3 e di un MKV H.264. La decodifica è software:
la Mali-450 non è usata come decoder video; risoluzioni e codec pesanti possono
quindi andare a scatti. La compilazione del firmware installa
`ffmpeg-dev` nel sysroot ARMv7 e copia le librerie necessarie in `/system`.

Quando riapri un video, puoi riprenderlo o ricominciare. I file locali con
ricerca temporale salvano la posizione ogni 5 secondi, all’uscita e quando
il firmware rileva la batteria al minimo. Dopo uno spegnimento improvviso
si riparte dall’ultimo punto scritto. A fine visione la posizione viene
rimossa. I filmati di anteprima degli homebrew usano il lettore MPEG-1.

### Player audio

Il player in **Musica** usa i decoder FFmpeg inclusi in `/system` per MP3,
WAV/PCM, FLAC, Ogg Vorbis, Opus, AAC/M4A, ALAC, WMA, AIFF, APE, WavPack,
TTA, AC-3, DTS, AMR e altri codec audio disponibili nel firmware. Per i file
MIDI standard (`.mid`, `.midi`, `.kar` e `.rmi`) usa FluidSynth e la soundfont
General MIDI TimGM. I formati MIDI standard 0 e 1 sono supportati; il MIDI
tipo 2 non è supportato da FluidSynth.

### PlayStation 1

La XMB elenca i giochi PS1 insieme a quelli PSP in **Gioco → Memory Stick**
o **Gioco → Scheda microSD**. Copia le immagini in `PSP/GAME/`; vengono
riconosciuti anche i giochi già copiati in `PS1/`. Vedi [formati, comandi e salvataggi](games/ps1/README.md).

### Audio (`drivers/audio-reverse/MT6592_78P01_AUDIO.md`)
Sequenze ricostruite dal kernel 3.4.39 stock e da `libaudio.primary.default.so`
(clock AFE e mux TOPCKGEN, parte digitale e analogica del MT6322, DAC,
collegamenti interni, amplificatore). Due uscite mixate in hardware:
`hw:0,0` (DL1, SRAM) per giochi e app, `hw:0,1` (DL2, DRAM) per l'interfaccia.
Controlli `Master Playback Volume` e `Speaker Playback Switch`.

### Ricarica a telefono spento (`drivers/hw-reverse/KPOC_RICARICA_SPENTO.md`)
LK avvia il kernel con modalità 8/9 quando il caricatore accende il telefono.
Il firmware mostra batteria e percentuale; pressione lunga (500 ms) avvia il
sistema; scollegando il caricatore si spegne dopo 3 s, come lo stock.

### Modem (`modem/`)
Firmware radio MD1 verificato contro la configurazione di LK, area di memoria
riservata, copia e verifica nel kernel. Mancano mappatura, accensione e
handshake CCIF. Note in `modem/README.md`.

### SDK (`sdk/`)
Giochi nativi `PBPX` (ELF ARM per la XMB), esempio `sdk/examples/pong78`.
Funzioni per la fotocamera (`psp78_cam_*`), esempio `sdk/examples/specchio78`.

## Compilare

Serve Linux x86_64 con clang/LLVM 18, `ld.lld-15`, cmake, ninja, python3,
ffmpeg, genisoimage, `mkfs.ext4`.

1. **Firmware stock** (non incluso): estrarre il firmware Much 5.6.24 in
   `firmware/` e il filesystem system in `work/much-system/` (serve per il
   firmware radio/Wi-Fi e per alcuni suoni).
2. **Kernel**:
   ```sh
   tar xf linux-6.18.37.tar.xz && mv linux-6.18.37 kernel/src-6.18
   (cd kernel/src-6.18 && patch -p1 < ../patches/linux-6.18.37-78p01.patch)
   mkdir -p kernel/build-6.18 && cp kernel/config-6.18.37-78p01 kernel/build-6.18/.config
   make -C kernel/src-6.18 O=$PWD/kernel/build-6.18 ARCH=arm LLVM=/usr/lib/llvm-18/bin/ \
        LD=/usr/bin/ld.lld-15 HOSTLD=/usr/bin/ld.lld-15 olddefconfig zImage
   ```
   DTB: `cpp` + `dtc` di `kernel/device-tree/mt6592-much-78p01.dts`, poi
   `cat zImage dtb > kernel/build-6.18/zImage-dtb`. `build_firmware.py`
   ricompila e riaccoda automaticamente il DTB aggiornato prima di creare
   BOOTIMG, così le modifiche al device tree non restano fuori dall'immagine.
3. **Sysroot armv7 + PPSSPP**: `python3 tools/make_sysroot.py && emu/build.sh`.
4. **Immagini**: `python3 tools/build_firmware.py` → `release/boot-pspphone.img`,
   `system-pspphone.img`, `persist-pspphone.img` e `PSPPhone-update.PUP78`.

## Aggiornare i driver

La build crea anche `release/driver-update/DRIVERS`, un pacchetto separato per
i moduli camera, GPS, Wi-Fi e modem/SIM MT6592 (CCCI/MD1, firmware radio e
daemon NVRAM). Copia l'intera cartella `DRIVERS` nella Memory
Stick, dentro `PSP/UPDATE/`, poi dal menu XMB apri **Impostazioni →
Impostazioni del sistema → Aggiorna driver da Memory Stick**. Il pacchetto
viene verificato per kernel e SHA-256; i moduli precedenti sono salvati in
`/persist/driver-update/previous`. Al termine il telefono si riavvia. Se
l'alimentazione si interrompe durante la sostituzione, il successivo avvio
ripristina i moduli salvati.

Questa procedura aggiorna i moduli `.ko` in `/system/lib/modules` senza
riflashare le immagini complete. Il telefono deve già avere il firmware che
include `driver_update.sh`; per aggiornare il kernel o la versione principale
del firmware usa il pacchetto PUP78 descritto sotto.

## Aggiornare il firmware

La build produce `release/PSPPhone-update.PUP78`, un file PSP Phone con header
proprietario, hash del payload e manifest per il modello 78P01. Comprende solo
BOOTIMG e ANDROID: lascia intatti APP (`/persist`), USRDATA, NVRAM e modem
stock. Puoi controllarlo senza installarlo con `psp-update verify
/mnt/internal/PSP/UPDATE/PSPPhone-update.PUP78` dalla shell USB.

Copia il file in `PSP/UPDATE/PSPPhone-update.PUP78`, disattiva USB Storage e
poi scegli **Impostazioni → Impostazioni del sistema → Aggiorna firmware PSP
Phone** nell’XMB. Dalla shell USB si può avviare lo stesso aggiornamento con
`psp-update install /mnt/internal/PSP/UPDATE/PSPPhone-update.PUP78`. Per usare
il comando, la Memory Stick deve essere montata e non esposta al PC come disco.
L’installer verifica modello, kernel, formato e hash, crea una copia di
rollback di BOOTIMG e della porzione di ANDROID che sovrascrive, aggiorna prima
ANDROID e poi BOOTIMG, rilegge i dati per verificarli e riavvia. I dati utente
e le impostazioni restano nelle loro partizioni.

Se il sistema rileva un’interruzione prima del completamento, il journal fa
ripristinare il backup all’avvio prima di montare `/system`. La partizione
BOOTIMG si trova in un’area raw e viene scritta per ultima; un’interruzione
proprio durante quella scrittura può richiedere SP Flash Tool per ripristinare
il boot. Conserva quindi una copia del file PUP78 sul PC e non interrompere
l’alimentazione durante l’aggiornamento. Questo installer va prima incluso
con un aggiornamento via SP Flash Tool; i successivi aggiornamenti si fanno
dal PUP78.

## Flashare

SP Flash Tool **v5** (gestisce lo scatter MT6592), scatter
`release/MT6592_PSP_Phone_scatter.txt`. Vengono scritte **BOOTIMG** e
**ANDROID** (APP e USRDATA solo alla prima installazione, vedi sotto); preloader, LK, logo, nvram e modem stock
restano intatti, quindi si può sempre tornare ad Android riflashando lo stock
(Android va poi resettato ai dati di fabbrica, perché USRDATA non è più ext4).
**APP (`/persist`) è deselezionata di default**: contiene impostazioni, reti Wi-Fi salvate e
la NVRAM Wi-Fi (`/persist/data/nvram`, MAC e calibrazione): riflasharla le cancella.

**USRDATA è la "memory stick" interna (13,5 GB, FAT32)**, come la memoria di
sistema della PSP Go: arriva già formattata con le cartelle `ISO`,
`PSP/GAME`, `PSP/SAVEDATA`, `MUSIC`, `PICTURE`, `VIDEO`, e Windows la apre via
USB. `usrdata-pspphone.img` è un'immagine sparse da ~14 MB. Flasharla
**cancella i dati Android** di quella partizione, **compresa `/data/nvram`
(IMEI e calibrazione radio usati dal modem)**: nello scatter è deselezionata
finché `/data/nvram` non è stata salvata (`/mnt/internal/nvram` via shell USB). Si può riformattare dal telefono (Impostazioni → sistema →
*FORMATTA FAT32*, due pressioni come conferma). Il filesystem è grande come
USRDATA nello scatter e non tocca l'area riservata `BMTPOOL` alla fine della eMMC.

## USB: debug e memorie

Dall'avvio il telefono espone un unico gadget USB composito **78P01 PSP Phone**
(`1d6b:0104`, seriale `78P01PSP`):

- **porta seriale** (`/dev/ttyACM*` sul PC) con una shell busybox (`bin/busybox`
  nell'initramfs, funziona anche se `/system` non si monta):
  `tools/usb_shell.py 'dmesg | tail -50'`, oppure `tools/usb_shell.py` per la
  shell interattiva (Ctrl-] per uscire);
- **memoria interna** e **microSD** come dischi rimovibili, vuoti finché sul
  telefono non si sceglie *Connetti USB* (come la modalità USB della PSP: il
  telefono smonta le memorie e le passa al PC; scollegando le rimonta);
- **CD `PSPDIAG`** con il report di *Diagnostica USB*.

La rete USB (ECM) è disattivata finché il gadget composito occupa il controller.

## Controllo remoto Wi-Fi

Da **Impostazioni → Rete** attiva **Schermo + comandi PC**. Dal PC sulla
stessa rete apri `http://IP-DELLA-CONSOLE:8080`: la pagina mostra lo schermo
live, invia i clic del mouse come tocchi sul display e offre i comandi PSP da
mouse o tastiera. Puoi navigare XMB e modalità telefono; durante i giochi usa
croce e tasti virtuali. Dalla rubrica remota si possono inserire contatti e
avviare la procedura di chiamata; la chiamata cellulare effettiva dipende dal
modem, che resta da verificare sul dispositivo. Il servizio resta disattivato
finché non lo abiliti nelle impostazioni.

## Arresto della carica al 100%

Quando il livello letto dal firmware raggiunge il 100%, disabilita sia il bit
CE del FAN5405 sia il pin hardware GPIO19; riattiva la carica quando il livello
scende al 96%. La schermata Ricarica mostra lo stato del blocco. Il nuovo
percorso è incluso nelle immagini appena generate, ma va ancora verificato
leggendo corrente e registri sul telefono collegato al caricatore.

## Mappe offline e sicurezza

Il navigatore Navit usa mappe OSM `.bin` esterne al firmware. Scarica le regioni
italiane con `python3 tools/download_navit_maps.py "$HOME/Scaricati/PSPPhone-MAPS"`
e copia i file nella cartella `MAPS` della memoria interna o della microSD; i
passi sono in [ui/maps/README.md](ui/maps/README.md). Il bundle completo Italia
non è incluso nelle immagini firmware.

All'apertura la mappa occupa tutto lo schermo e mostra l'Italia intera; con il
fix GPS si centra sulla posizione del telefono. Il GPS si accende da solo
quando apri Mappe. Mentre il ricevitore è acceso, la barra di stato mostra
l'indicatore **GPS**: grigio all'avvio, arancione lampeggiante durante la
ricerca dei satelliti, verde con il fix.

### Catena GPS

`gps_start.sh` avvia i componenti stock MediaTek di Android 4.2.2 sotto il loro
linker Bionic: `mnld`, il motore `libmnlp_mt6592` e `gps.default.so`, caricata
da `gps_hal_runner`. `mt6592_gps_compat.ko` fornisce gli attributi sysfs di
`mnld` e `/dev/gps`, il buffer in cui `libmnlp` scrive le frasi NMEA che la HAL
rilegge. Il ricevitore resta su `/dev/stpgps`, che ammette una sola apertura.
`libpsp_gpsprops.so`, caricata con `LD_PRELOAD`, risponde
`init.svc.mnld=running` al posto del servizio proprietà di Android. Il runner
scarica via HTTPS le previsioni orbitali MediaTek quando la HAL le richiede.
Controlla formato e intervallo di validità prima di passarle a `gps-xtra`.
La ricerca prosegue anche offline e il download fallito viene ritentato dopo cinque minuti. Le frasi NMEA arrivano alla FIFO `/tmp/psp-gps-nmea`, letta dalla
XMB e da Navit. Con `PSP_GPS_XLOG=1 gps_start.sh` i log MediaTek finiscono in
`/tmp/mnld.log`; il runner scrive lo stato della HAL in `/tmp/gps_hal.log`.

Da Impostazioni → SIM/GPRS → **Sicurezza / Antifurto** si configura il PIN di
accesso, il blocco all'avvio, il numero fidato e l'avviso al cambio SIM. Se la
SIM ha il proprio numero leggibile via `AT+CNUM`, l'avviso lo include; alcuni
operatori non lo memorizzano sulla SIM. L'avviso include l'IMSI e prova a
mandare la posizione GPS con un secondo SMS quando il fix arriva. Il PIN
protegge l'interfaccia del firmware: non cifra la memoria e non è una protezione
contro chi può riflashare o avviare un sistema diverso sul dispositivo.

## Fotocamera

L'app **Fotocamera** mostra l'anteprima della posteriore o della frontale.

| Tasto | Funzione |
|---|---|
| X | scatta una foto a piena risoluzione (1632×1224 posteriore, 1600×1200 frontale) |
| SELECT | passa tra posteriore e frontale |
| SINISTRA / DESTRA | ruota di 180° |
| SU | specchio (la frontale parte a specchio) |
| TRIANGOLO | flash spento, torcia, flash allo scatto (solo posteriore) |
| CERCHIO / HOME | esce |

Le foto vanno in `PICTURE/CAM_0001.bmp`, `CAM_0002.bmp` e così via, nella
memoria interna. Le trovi in **Foto** e in **Gestione file**. Quando la
memoria è collegata al PC come disco USB, l'app non salva e mostra
«MEMORIA COLLEGATA AL PC». Il driver (`mt6592_cam.ko`) fa esposizione
automatica, bilanciamento del bianco, matrice colore e gamma. Le note di
basso livello sono in `drivers/hw-reverse/MT6592_78P01_HW.md`.

## Test

Tutti girano in QEMU (Cortex-A7) senza il telefono:

| Comando | Cosa prova | Atteso |
|---|---|---|
| `emu/test-qemu.sh` | PPSSPP headless, test ufficiali CPU/FPU/VFPU con JIT ARM | `PPSSPP_QEMU_PASS` |
| `python3 emu/test/run.py` | simpledrm + PPSSPP reale: video, HOME, ripresa, rotazione, audio DL1/DL2 | `VIDEO_TEST_PASS` |
| `ui/test/run.sh` | joypad virtuale, HOME, chiamata in arrivo durante il gioco | `GS_TEST_PASS` |
| `python3 ui/test/kpoc_test.py` | ricarica a telefono spento, riavvio, spegnimento | `KPOC_TEST_PASS` |
| `modem/linux/prova-md1-stage.sh` | copia e verifica del firmware MD1 | `MD1_STAGE_PASS` |

## Struttura del repository

| Cartella | Contenuto |
|---|---|
| `kernel/` | patch, configurazione, device tree, note |
| `ui/` | interfaccia PSP Phone (PID 1) e test |
| `emu/` | build di PPSSPP/SDL2, patch, test |
| `sdk/` | SDK per giochi nativi PBPX |
| `tools/` | `build_firmware.py` (immagini), `make_sysroot.py` |
| `modem/` | modem MD1: note, prototipo CCIF, riferimenti MediaTek |
| `drivers/` | Wi-Fi portato a 6.18, note di reverse engineering (audio, KPOC, hardware), dump testuali dal telefono |
| `drivers/mt6592-connsys-src` | sorgente kernel MediaTek MT6592 pubblico (submodule) |
| `release/` | scatter per SP Flash Tool |

## Cosa non è incluso

Per motivi di licenza e privacy non sono nel repository: il firmware stock
(immagini, librerie, moduli, firmware radio e Wi-Fi), le immagini generate
(contengono quei firmware), i backup del telefono (nvram con IMEI), SP Flash
Tool, il sorgente completo del kernel e di PPSSPP (si scaricano e si applicano
le patch), il sysroot Alpine (si genera con `tools/make_sysroot.py`).

## Licenze

Le modifiche al kernel e i driver sono GPL-2.0 come Linux; la patch a PPSSPP
è GPL-2.0+ come PPSSPP. Il resto del codice del progetto è fornito così com'è
per uso personale e di studio.
