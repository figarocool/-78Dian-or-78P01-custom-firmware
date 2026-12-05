# gpSP per PSPPhone

Il pacchetto `build/GBA.PBPX` si copia in `PSP/GAME/` sulla memoria
interna del PSPPhone. Le ROM `.gba` si copiano a parte in `ROMs/GBA/`.
`build/GBA-2D-Wrap-Test.gba` è una ROM tecnica del progetto mGBA per una
prova senza gioco commerciale.

Il frontend condivide video 16:9, audio e controlli SDL con SNES. Supporta
la croce, i due stick e i gamepad riconosciuti da SDL. Croce e Quadrato
sono A e B del GBA. **Start + Select** apre il VSH Menu del firmware.
**L + R + Start** torna all’elenco delle ROM o alla XMB.

Per ricompilare usa `./build.sh`. La build usa il core locale proveniente
da `~/Scrivania/sorgenti/bubble-gpsp/cores/gpsp`, con il dynarec ARMv7 e il
BIOS libero integrato dal core. Imposta `GPSP_SOURCE` per usare un'altra
copia dei sorgenti.


Nell’elenco delle ROM usa **Croce** per riprendere l’ultimo stato disponibile
o **Start** per avviare il gioco da capo. L’emulatore aggiorna lo stato
ogni 30 secondi e all’uscita regolare. I salvataggi della cartuccia sono
separati dallo stato.
