# SDLPoP per PSP Phone (MUCH 78P01)

Port di SDLPoP 1.24 RC (Prince of Persia) per il firmware PSP Phone
(MT6592, Linux 6.18, musl armv7, SDL2 2.32.8 KMSDRM/GLES).

Il file da copiare sul telefono è `build/PRINCE.PBPX`. Contiene
l'eseguibile ARMv7, i dati di gioco e la configurazione predefinita.

## Installazione

Copia `build/PRINCE.PBPX` in `PSP/GAME/` sulla memoria del telefono,
oppure collegalo via USB seriale (porta "78P01PSP") ed esegui:

```sh
cd games/sdlpop
./install.sh          # compila e trasferisce PRINCE.PBPX
./install.sh --run    # dopo il trasferimento, prova l'avvio dal seriale
```

Al primo avvio il gioco estrae i dati incorporati in
`/persist/games/prince/`, conservando le configurazioni già presenti.

Nella XMB il gioco compare in **GIOCO -> Memory Stick -> PRINCE**.
La XMB avvia l'ELF nativo (nessun emulatore PSP). I salvataggi vanno in
`/persist/.SDLPoP/` (es. `PRINCE.SAV`, `PRINCE.HOF`).

## Compilare

```sh
cd games/sdlpop
./build.sh
```

Prima della compilazione, metti la cartella dei dati di una copia locale di SDLPoP 1.24 RC in `games/sdlpop/data/`, compresi `icon.png` e `light.png`.

Usa lo stesso sysroot di PPSSPP (`sdk/sysroot-armv7`) e la SDL2 gia'
compilata per il telefono (`emu/sdl2-install`). SDL2_image non serve:
`img_compat.c` decodifica i PNG con stb_image (al gioco servono solo
`icon.png` e `light.png`; tutta la grafica DOS e' nei DAT originali).

## Comandi

I tasti del telefono non hanno un driver Linux: sono GPIO letti da
`/dev/mem` (come fanno i giochi nativi dell'SDK). Lo stick analogico e'
invece un joystick evdev normale, letto tramite SDL.

La mappa predefinita:

| Tasto telefono | Tasto SDL | In gioco |
|---|---|---|
| Croce direzionale | frecce | movimento / salto |
| Croce (167) | Left Shift | azione (spada, pozione, porte) |
| Cerchio (92) | Esc | menu / pausa |
| Triangolo (5) | Up | salto |
| Start (11) | Invio | conferma / avvia |
| Select (74) | Esc | menu |
| L (117) | F9 | quick load |
| R (118) | F6 | quick save |
| Stick analogico | frecce | movimento |

Per cambiare un tasto basta modificare `controls.conf` sul telefono
(`/persist/games/prince/controls.conf`) e riavviare il gioco: il formato e'
`<pin GPIO> <nome tasto SDL>`, ad esempio:

```
167 Left Shift
168 NONE
```

I nomi validi sono quelli di `SDL_GetScancodeFromName()` (`LEFT`, `RIGHT`,
`UP`, `DOWN`, `Left Shift`, `RETURN`, `ESCAPE`, `F6`, `F9`, `SPACE`, ...).
La riga `deadzone 8000` regola la soglia dello stick (0..32767).

## Note tecniche

- **Video**: il pannello resta 720x1280 verticale; il frame 320x200 viene
  ruotato di 90 gradi in software prima di `SDL_RenderCopy`, come fa la XMB.
  La SDL2 del telefono usa `kmsdrm` con Mesa lima/kmsro.
- **Watchdog**: il gioco riarma il watchdog MT6592 ad ogni frame (necessario
  se avviato dal seriale; dalla XMB ci pensa gia' il firmware).
- **Audio**: SDL usa ALSA; dalla XMB arriva `ALSA_CONFIG_PATH`/`SDL_AUDIODRIVER`
  gia' impostati. Dal seriale vanno passati a mano (vedi `install.sh --run`).
- **Uscita**: Cerchio apre il menu di pausa di SDLPoP; per tornare alla XMB
  usare HOME (gestito dal firmware) oppure terminare il processo.
- **Pausa/HOME dalla XMB**: il firmware disegna i suoi dialoghi su `/dev/fb0`,
  mentre il gioco usa KMS/DRM; su hardware reale il dialogo di pausa potrebbe
  non essere visibile sopra il gioco. Da verificare sul telefono.
