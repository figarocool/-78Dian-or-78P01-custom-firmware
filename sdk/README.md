# MUCH Snail 78P01 Native SDK (`PBPx`)

SDK per compilare app e giochi nativi Linux ARMv7 nel formato **`EBOOT.PBPX`** riconosciuti ed eseguiti direttamente dalla XMB del 78P01.

## Struttura formato `PBPx` v1 (header 72 byte)
- `0x00`: `"PBPX"` (4 byte)
- `0x04`: `version = 1` (`uint32`)
- `0x08`: `title` (32 byte ASCII)
- `0x28`: `author` (24 byte ASCII)
- `0x40`: `elf_offset = 72` (`uint32`)
- `0x44`: `elf_size` (`uint32`)
- `0x48`: binario ELF ARMv7 statico

## Come compilare un'app `EBOOT.PBPX`
```bash
cd sdk/examples/pong78
make
```
Copia il file `EBOOT.PBPX` generato dentro `/PSP/GAME/<NomeGioco>/EBOOT.PBPX` (o `.pbpx` dentro `/ISO/` / `/PSP/GAME/`) sulla memoria interna o microSD: la XMB lo lancerà nativamente e premendo **Cerchio** tornerai subito alla XMB!

## Giochi PSP classici (`.iso`, `.cso`, `EBOOT.PBP`)
Quando selezioni una `.iso`, `.cso` o `EBOOT.PBP` PSP standard, la XMB cerca `PPSSPPSDL` in:
- `/mnt/sdcard/system/ppsspp/PPSSPPSDL`
- `/mnt/internal/media/0/system/ppsspp/PPSSPPSDL`
e lo avvia automaticamente passando il percorso del gioco.

## Sessione di gioco (`ui/game_session.h`)
Durante il gioco il firmware resta attivo:
- i tasti GPIO e lo stick analogico arrivano al gioco come joypad virtuale `78P01 PSP Pad` (`/dev/uinput`);
- **HOME** non arriva mai al gioco: lo mette in pausa e mostra «VUOI USCIRE DAL GIOCO?» (SI/NO);
- **chiamata in arrivo**: il gioco si congela, compare «CHIAMATA IN ARRIVO» (RISPONDI/RIFIUTA); dopo la chiamata «RIPRENDERE IL GIOCO?». Il segnale arriva da `/tmp/chiamata-in-arrivo` (numero del chiamante): lo scriverà il livello modem quando MD1 funzionerà;
- il tasto che chiude un messaggio non viene passato al gioco;
- PPSSPP è dentro il firmware (`/system/ppsspp`, vedi `emu/README.md`) e non mostra mai la sua GUI.

Da verificare sul telefono: il pin GPIO 74 come SELECT e il 168 come Quadrato.
Test: `ui/test/run.sh` (QEMU) deve stampare `GS_TEST_PASS`.
