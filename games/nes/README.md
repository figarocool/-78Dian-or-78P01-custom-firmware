# NES per PSPPhone

Copia `build/EBOOT.PBPX` come `PSP/GAME/NES.PBPX` nella memoria del
MUCH 78P01 e apri **NES** dalla XMB. Il pacchetto contiene le ROM NES
compatibili trovate in `~/Scaricati`, comprese quelle negli archivi ZIP.

Il video è in 16:9. La croce direzionale e gli stick del telefono
controllano il movimento. Croce corrisponde al tasto NES A e Quadrato
al tasto B. I gamepad riconosciuti da SDL funzionano con croce
direzionale o stick sinistro, A per NES A e X o B per NES B.

**Select + Start** torna al menu delle ROM o alla XMB. Per assegnare questa
combinazione a NES sui comandi integrati del telefono, è necessaria la
versione aggiornata di `release/boot-pspphone.img`.

Per compilare esegui `./build.sh`. Usa `NES_ROM_DIR` per scegliere una
cartella di ROM. Il core e il frontend ZAP di riferimento sono in `z1010/`.
