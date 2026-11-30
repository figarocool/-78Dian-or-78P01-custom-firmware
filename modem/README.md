# Confronto CCCI MT6592

Sorgenti di riferimento: https://github.com/tpruvot/MT6592-KK-KERNEL/tree/9cd49c406ac8cbd341498bddf619d605abe0f472/mediatek

Conteggio dei nomi delle funzioni definite nel binario che compaiono nei sorgenti C della variante. La corrispondenza dei nomi non dimostra identità di implementazione.

- ccci.ko / ccci: 76 su 242.
- ccci.ko / dual_ccci: 238 su 242.
- ccci_plat.ko / ccci: 11 su 287.
- ccci_plat.ko / dual_ccci: 67 su 287.

## Avvio del modem nel firmware 78P01

Nel dump Android, `work/boot-ramdisk/init.modem.rc` carica in ordine
`ccci_plat.ko` e `ccci.ko`. Entrambi i moduli di `drivers/live-stock/modules`
hanno vermagic 3.4.39. Il mux GSM 07.10 del primo modem usa `/dev/ttyC0`.
La dichiarazione del servizio è marcata disabled: la sua presenza nel ramdisk
non dimostra che sia stato avviato.

Nel binario stock `ccci.ko`, `boot_md` occupa 432 byte nella sezione .text a
offset 0x4dd8. Le rilocazioni ARM dei siti di chiamata mostrano questo ordine
nel codice (i rami di errore possono interrompere l'avvio):

| Offset .text | Funzione chiamata |
| --- | --- |
| 0x4e58 | ccci_load_firmware |
| 0x4e84, 0x4ea0 | register_to_logic_ch |
| 0x4eb4 | ccci_md_wdt_notify_register |
| 0x4ebc | ccci_power_on_md |
| 0x4ec4 | ccci_hal_irq_register |
| 0x4ecc | ccci_start_modem |

Il dump di sistema contiene `/etc/firmware/modem_1_wg_n.img`.
Il modulo sperimentale in `modem/linux` legge solo lo stato e i frame pendenti
dal lato AP. Il test QEMU usa un banco di registri sintetico su Linux 6.12.119.
Nella release 6.18.37 manca il nodo compatibile con questo osservatore e
l'immagine system distribuisce soltanto wlan_mt.ko in /lib/modules.
La prima conferma funzionale richiesta sul telefono è una risposta di avvio
proveniente dal modem dopo il caricamento del firmware.

### Integrazione nel kernel effettivo

Il kernel custom contiene anche un driver built-in, distinto dal modulo QEMU:
`kernel/src-6.18/drivers/misc/mt6592_platform_subsys.c`. La sua miscdevice
`mt6592_ccci` espone solo una lettura di registri; il simbolo `ccci_read` è
presente nel System.map. Non implementa il boot del modem.

Nel kernel stock a 0xc004b9e4, `ccci_md_mem_reserve` chiama
`parse_ccci_dfo_setting` e poi `arm_memblock_steal` a 0xc004ba08.
L'indirizzo fisico deriva dall'allocazione al boot. Il firmware MD1 richiede
0x01200000 byte secondo CHECK_HEADER v2. La dimensione da sola non dimostra
l'indirizzo del modem o della regione condivisa. In particolare, la base
0xfc000000 è già mappata dal driver CONNSYS del kernel custom.

Il builder verifica il trailer stock e installa l'immagine integrale in
/system/lib/firmware/modem_1_wg_n.img. La diagnostica USB verifica il file,
la registrazione della miscdevice e la porta ttyC0 separatamente.

### Dimensioni verificate nel bootloader 78P01

La tabella DFO a offset 0x2a600 contiene gli stessi valori in firmware/lk.bin
e backup-device/uboot.bin: MTK_ENABLE_MD1=1, MTK_ENABLE_MD2=0,
MD1_SIZE=0x01600000, MD1_SMEM_SIZE=0x00200000, MTK_MD1_SUPPORT=3.
Il firmware richiede 18 MiB minimi, contro i 22 MiB privati configurati.
Il kernel stock arrotonda le due dimensioni a multipli di 2 MiB e riserva
la somma (24 MiB) con allineamento 32 MiB. La lacuna 0xfc000000–0xfd7fffff
nella mappa RAM stock soddisfa entrambi i vincoli. È una forte indicazione
dell'uso da parte di MD1, in conflitto con l'uso della stessa base nel
driver CONNSYS custom. La stampa stock che può confermare l'indirizzo
allocato è «md mem reserve successfully,ptr=...,size=...».

### Separazione della memoria CONNSYS

Nel kernel originale, mtk_wcn_consys_memory_reserve (0xc0855bb8) chiama
arm_memblock_steal(0x100000, 0x100000). mtk_wcn_consys_hw_init
(0xc045a3dc) mappa base + 0x80000 per 0x55c00 byte. La sola lacuna da
1 MiB tra i banchi Linux e il framebuffer nel dump iomem inizia a
0xff200000. Il port usa questa base dedotta e mantiene la lacuna da 24 MiB
separata. Se trova un remap CONNSYS già abilitato con una base diversa,
lascia quel registro invariato e interrompe l'inizializzazione.

Nel modulo radio stock ccci_plat.ko, set_md_rom_rw_mem_remap scrive agli
offset 0x300/0x304 e set_md_smem_remap agli offset 0x308/0x30c del blocco
INFRA. Il port acquisisce i due registri MAP0 e il remap CONNSYS prima di
programmare il Wi-Fi; il report USB li legge da
/sys/class/misc/mt6592_ccci/boot_maps. Valori azzerati prima dell'avvio
del modem non attestano un errore del firmware radio.

### Copia del firmware MD1 in memoria riservata (Linux 6.18)

Il DTS riserva il nodo `md1-staging`: 24 MiB, allineamento 32 MiB,
`no-map`, allocati da Linux in 0x88000000–0xa7ffffff. È un'area privata
di prova, non ancora la base usata da Android. Dopo il mount di /system,
la UI scrive `1` in /sys/class/misc/mt6592_ccci/firmware_stage. Il driver
carica `modem_1_wg_n.img`, controlla l'header CHECK_HEADER
(MT6592_S00, MD1, radio 3), copia il payload e lo rilegge pagina per
pagina. Non tocca i registri di remap del modem e non avvia la radio.
La lettura del file riporta `errno=… verified_bytes=… phys=…`, inclusa nel
report USB.

`modem/linux/prova-md1-stage.sh` compila lo stesso codice come modulo per
Linux 6.12 e lo prova in QEMU. Esito del 2026-11-30: area riservata
0xa6000000, `errno=0 verified_bytes=5090448`, `MD1_STAGE_PASS`.

Passi mancanti per l'avvio del modem: programmare MAP0 (INFRA 0x300–0x30c)
verso l'area, togliere il reset/alimentazione MD1 tramite SPM e ricevere il
primo messaggio di avvio sulla mailbox CCIF.
