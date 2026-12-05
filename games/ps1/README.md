# PlayStation su PSP Phone OS

Il firmware include PCSX ReARMed con ricompilatore ARMv7 e GPU software NEON.
Copia i giochi in `PSP/GAME/`. Nella XMB compaiono insieme agli altri in
**Gioco → Memory Stick** per la memoria interna o **Gioco → Scheda microSD**.
La stessa lista include i giochi già copiati in `PS1/`.

- Immagini supportate: `.iso`, `.cue` con i relativi file `.bin`, `.bin` a
  traccia singola, `.img`, `.chd` e playlist `.m3u`. Per un CD con più tracce,
  seleziona il CUE e lascia accanto tutti i file indicati nel CUE.
- I pacchetti PS1 `.pbp` compatibili con PCSX ReARMed si possono mettere in
  `PSP/GAME/` o, come `EBOOT.PBP`, in `PSP/GAME/NomeGioco/`. I giochi PSP in
  `ISO/` continuano ad aprirsi con PPSSPP. I pacchetti nativi `.PBPX` si
  copiano in `PSP/GAME/`.
- **HOME** apre la conferma di uscita. **Start + Select** apre il VSH Menu.
  **Select + L** e **Select + R** emulano L2 e R2 sui comandi del telefono.
  Su un gamepad SDL puoi usare i grilletti corrispondenti.
- La memory card per gioco viene salvata in `/persist/apps/ps1/`. Il core ha
  un BIOS integrato HLE. Per i giochi che richiedono un BIOS originale puoi
  mettere una copia del tuo BIOS, per esempio `scph5502.bin` (Europa) o
  `scph5501.bin` (USA), in `PS1/BIOS/` sulla memoria interna o sulla microSD.
  Il core mantiene anche il percorso precedente `/persist/apps/ps1/` come
  alternativa. I file BIOS non sono inclusi nel firmware.

Per mostrare una copertina nella XMB, copia un PNG con lo stesso nome del
disco nella stessa cartella, ad esempio `FIFA 98.cue`, `FIFA 98.bin` e
`FIFA 98.png`. Usa un PNG non interlacciato a 8 bit, fino a 512 × 300 pixel.
Il gioco viene visualizzato in 16:9.

La compilazione del firmware richiama `games/ps1/build.sh`, che usa il sysroot
ARMv7 e la SDL2 già usati da PPSSPP. I sorgenti del core vengono scaricati dalla
[revisione PCSX ReARMed indicata nello script](https://github.com/notaz/pcsx_rearmed/tree/cb0b145bd7bf5bd41f35c7750ed8ac373b4868dc).
