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

## Fotocamera

`psp78.h` include le funzioni per le due fotocamere. Puoi aprirne una sola
alla volta:

- `psp78_cam_open(PSP78_CAM_FRONT)` o `psp78_cam_open(PSP78_CAM_BACK)` apre
  la fotocamera e restituisce un descrittore. Un valore negativo indica un
  errore; -16 vuol dire che la fotocamera è già in uso.
- `psp78_cam_read(fd, frame)` legge l'anteprima 408×306 RGB565, a circa
  10 fotogrammi al secondo. Esposizione, bilanciamento del bianco e colore
  sono già applicati dal driver. Restituisce 0 nel primo secondo, mentre il
  sensore si avvia.
- `psp78_cam_draw(frame, x, y, w, h, mirror)` disegna l'anteprima scalata;
  `mirror = 1` la mostra a specchio, come si usa per la frontale.
- `psp78_cam_photo(fd, buf, &w, &h)` scatta una foto a piena risoluzione:
  1632×1224 con la posteriore, 1600×1200 con la frontale. `buf` deve essere
  grande `PSP78_CAM_PHOTO_MAX` byte.
- `psp78_cam_torch(1)` accende il LED posteriore, `psp78_cam_torch(0)` lo
  spegne.
- `psp78_cam_close(fd)` chiude la fotocamera.

L'esempio `examples/specchio78` mostra la frontale a schermo intero, come
base per un'app di videochiamata. **Triangolo** cambia fotocamera, **X**
attiva o disattiva lo specchio, **Cerchio** esce. Per una videochiamata
servono ancora audio, rete e compressione video: l'SDK oggi dà solo le
immagini.

## Giochi PSP classici (`.iso`, `.cso`, `EBOOT.PBP`)
Quando selezioni una `.iso`, `.cso` o `EBOOT.PBP` PSP standard, la XMB cerca `PPSSPPSDL` in:
- `/mnt/sdcard/system/ppsspp/PPSSPPSDL`
- `/mnt/internal/media/0/system/ppsspp/PPSSPPSDL`
e lo avvia automaticamente passando il percorso del gioco.

## Sessione di gioco (`ui/game_session.h`)
Durante il gioco il firmware resta attivo:
- **Start + Select** apre il VSH Menu con le impostazioni del clock CPU e GPU anche per i giochi nativi. Il menu funziona con il firmware aggiornato senza codice aggiuntivo nel pacchetto PBPx. Nei giochi SDL2/KMSDRM l’avvio dalla XMB gestisce anche il passaggio del display al menu e il ritorno al gioco.
- In PPSSPP, **HOME → SÌ** chiude il gioco. Il firmware tenta un salvataggio dello stato prima di spegnere o riavviare dal VSH Menu e quando rileva la batteria al minimo.
- i tasti GPIO e lo stick analogico arrivano al gioco come joypad virtuale `78P01 PSP Pad` (`/dev/uinput`);
- **HOME** non arriva mai al gioco: lo mette in pausa e mostra «VUOI USCIRE DAL GIOCO?» (SI/NO);
- **chiamata in arrivo**: il gioco si congela, compare «CHIAMATA IN ARRIVO» (RISPONDI/RIFIUTA); dopo la chiamata «RIPRENDERE IL GIOCO?». Il segnale arriva da `/tmp/chiamata-in-arrivo` (numero del chiamante): lo scriverà il livello modem quando MD1 funzionerà;
- il tasto che chiude un messaggio non viene passato al gioco;
- PPSSPP è dentro il firmware (`/system/ppsspp`, vedi `emu/README.md`) e non mostra mai la sua GUI.

Da verificare sul telefono: il pin GPIO 74 come SELECT e il 168 come Quadrato.
Test: `ui/test/run.sh` (QEMU) deve stampare `GS_TEST_PASS`.

I porting inclusi di NES, SNES e GBA gestiscono sia i salvataggi della cartuccia
sia lo stato per riprendere la partita. Questi salvataggi sono implementati
nei rispettivi emulatori.

## Titolo e anteprima dei giochi nativi

La XMB aggiornata legge il titolo interno dei file `.PBPX`. Per incorporare
una copertina o un breve filmato nello stesso file:

```sh
python3 sdk/tools/mkpbpx.py gioco.elf GIOCO.PBPX --title "Nome del gioco" \
    --icon icona.png --cover copertina.png --preview anteprima.mpg
```

Le tre opzioni sono facoltative. L'icona PNG può essere grande fino a
144×80 pixel e lo sfondo PNG fino a 480×272 pixel. Usa PNG a 8 bit per
canale, senza interlacciamento. La clip deve essere un programma MPEG con
video MPEG-1, fino a 8 MiB. La XMB la riproduce prima dell'avvio per un
massimo di otto secondi. Premi un tasto per saltarla.

### Dove compare l'app: giochi, menu del telefono o entrambi

```sh
python3 sdk/tools/mkpbpx.py app.elf APP.PBPX --title "Meteo" --icon icona.png --place menu
```

- `--place giochi` (predefinito): l'app compare in XMB → GIOCO e nella lista
  GIOCHI del telefono.
- `--place menu`: l'app compare solo come icona nel menu del telefono, dopo
  MAPS. L'icona è quella data con `--icon`; senza icona il firmware disegna
  un riquadro con l'iniziale del titolo. Il menu scorre se le icone non
  entrano in una pagina.
- `--place entrambi`: in tutti e due i posti.

Il file va sempre in `PSP/GAME/` (memoria interna o microSD). Il firmware
rilegge le app del menu ogni 30 secondi, quindi una copia nuova compare
senza riavviare. Il dato sta in un blocco `PBXF` dopo i contenuti `PBXM`:
i firmware precedenti lo ignorano e mostrano l'app tra i giochi.

Copia `GIOCO.PBPX` direttamente in `PSP/GAME/`. Il firmware precedente
può ancora avviare l'ELF dal pacchetto. Il titolo e le anteprime native
richiedono la versione aggiornata della XMB.
