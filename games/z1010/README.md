# Giochi Z1010 per PSP Phone

I porting usano i sorgenti del progetto Z1010 in
`Scrivania/sorgenti/u32firmware/u32sdk` e la SDL2 ARMv7 del PSP Phone.
Esegui `./build.sh` e copia i cinque pacchetti in `PSP/GAME/` sulla memoria
interna o sulla microSD.

| Pacchetto | Comandi principali |
|---|---|
| `TRIS.PBPX` | Frecce e Croce per giocare, Quadrato per la funzione del tasto sinistro |
| `DAMA.PBPX` | Frecce e Croce per scegliere e muovere, Quadrato per la difficoltà |
| `SOLITAIRE.PBPX` | Frecce per il cursore, Croce per prendere e lasciare, Quadrato per le mosse rapide |
| `PINBALL.PBPX` | L/R o sinistra/destra per i flipper, Croce per la molla, Select per la classifica |
| `AOE.PBPX` | Frecce per il cursore, Croce per cliccare, Quadrato per costruire, L per selezionare un villico, Triangolo per l’esercito, Start per il centro città |

Cerchio torna indietro o apre la pausa di Age of Z1010. HOME apre la
conferma di uscita del firmware. Start + Select apre il VSH.
La classifica del flipper e i tre slot di Age of Z1010 vengono scritti
in `/persist/apps/z1010/`.
