# Mappe offline PSP Phone

Il navigatore usa Navit e mappe OpenStreetMap in formato Navit `.bin`. I dati
cartografici sono separati dal firmware e si possono aggiornare copiando i file
tramite USB nella cartella `MAPS` della Memory Stick (`/mnt/sdcard/MAPS`). È
supportata anche `/mnt/internal/MAPS`.

All'avvio del navigatore il firmware cerca ricorsivamente i file `.bin` in
entrambe le cartelle e li aggiunge al mapset. Non occorre riflashare per
aggiungere o sostituire una mappa. Le mappe OSM Navit `.bin` preconvertite si
possono scaricare sul PC con:

```sh
python3 tools/download_navit_maps.py "$HOME/Scaricati/PSPPhone-MAPS" --region italy
```

Per una sola area usa `--region centro`, `isole`, `nord-est`, `nord-ovest` o
`sud`. Copia i file `.bin` scaricati nella cartella `MAPS` della Memory Stick.
Lo script registra la release e la fonte nei file `manifest.json` e
`SOURCE.txt`; i dati sono OpenStreetMap sotto licenza ODbL.

Le cinque mappe italiane occupano circa 1,8 GiB. Lascia spazio libero sulla
Memory Stick e mantieni una copia sul PC. Se la cartella è vuota il navigatore
si apre senza cartografia.
