# OpenTyrian per PSPPhone (MUCH 78P01)

Copia `build/EBOOT.PBPX` come `PSP/GAME/OPENTYRIAN.PBPX` nella memoria del telefono e apri il gioco dalla XMB. Il pacchetto contiene l'eseguibile ARMv7 e i dati di Tyrian, compresi musica ed effetti sonori. Al primo avvio il gioco estrae i dati in `/persist/opentyrian/`.

- Croce direzionale o uno dei due stick analogici per muoversi
- Croce per sparare
- Quadrato o Start per confermare e cambiare modalità di fuoco
- Cerchio o Select per tornare indietro
- Triangolo per mettere in pausa
- L e R per i sidekick

## Compilazione

Esegui `./build.sh` da questa cartella. Lo script usa la SDL2 e il sysroot del firmware. Legge i dati da `/usr/share/games/tyrian` o dal percorso indicato in `TYRIAN_DATA`. La build è per il gioco in locale.

La build usa i [sorgenti OpenTyrian](https://github.com/opentyrian/opentyrian/tree/26e40a2012903812f16aae5dd6af2be50b96b5cb). La licenza del motore è in `build/source/COPYING`.
