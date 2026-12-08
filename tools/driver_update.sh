#!/bin/sh
# Transactional updater for kernel and MT6592 modem driver payloads.
set -u
BB=/bin/busybox
STATE=/persist/driver-update
BACKUP=$STATE/previous
SYSTEM=/system
STATUS=$STATE/status
mkdir -p "$STATE" || exit 1
write_status() { printf '%s\n' "$1" > "$STATUS"; sync; }
remount_ro() { "$BB" mount -o remount,ro /system >/dev/null 2>&1 || true; }
path_for() {
    case "$1" in
        mt6592_cam.ko|mt6592_gps_compat.ko|mt6592_vcodec.ko|mt6592_md1.ko|wlan_mt.ko) printf 'lib/modules/%s' "$1";;
        modem_1_wg_n.img) printf 'lib/firmware/%s' "$1";;
        md1_fsd) printf 'bin/%s' "$1";;
        *) return 1;;
    esac
}
restore_transaction() {
    [ -f "$STATE/txn" ] || return 0
    "$BB" mount -o remount,rw /system || return 1
    for name in mt6592_cam.ko mt6592_gps_compat.ko mt6592_vcodec.ko mt6592_md1.ko wlan_mt.ko modem_1_wg_n.img md1_fsd; do
        rel=$(path_for "$name") || continue
        if [ -f "$BACKUP/$rel" ]; then
            mkdir -p "$SYSTEM/${rel%/*}" || { remount_ro; return 1; }
            cp "$BACKUP/$rel" "$SYSTEM/.$name.rollback" || { remount_ro; return 1; }
            mv -f "$SYSTEM/.$name.rollback" "$SYSTEM/$rel" || { remount_ro; return 1; }
        fi
    done
    sync
    rm -f "$STATE/txn"
    remount_ro
    write_status 'AGGIORNAMENTO INTERROTTO: DRIVER PRECEDENTI RIPRISTINATI'
}
case "${1:-}" in
recover)
    if [ -f "$STATE/txn" ]; then
        restore_transaction || write_status 'ERRORE RIPRISTINO DRIVER: NON USARE IL DISPOSITIVO'
    fi
    exit 0
    ;;
install) ;;
*) write_status 'COMANDO AGGIORNAMENTO NON VALIDO'; exit 2 ;;
esac
PKG=${2:-}
[ -d "$PKG" ] || { write_status 'PACCHETTO DRIVER NON TROVATO'; exit 1; }
[ -f "$PKG/manifest.txt" ] && [ -f "$PKG/manifest.sha256" ] || { write_status 'MANIFEST DRIVER ASSENTE'; exit 1; }
[ "$(id -u)" = 0 ] || { write_status 'SERVONO I PERMESSI ROOT'; exit 1; }
restore_transaction || { write_status 'IMPOSSIBILE RIPRISTINARE IL PRECEDENTE AGGIORNAMENTO'; exit 1; }
read key version < "$PKG/manifest.txt"
[ "$key" = KERNEL ] && [ "$version" = "$(uname -r)" ] || { write_status 'DRIVER PER VERSIONE KERNEL DIVERSA'; exit 1; }
files=''
while read hash name; do
    [ -n "${hash:-}" ] || continue
    path_for "$name" >/dev/null || { write_status 'MANIFEST CONTIENE UN FILE NON AMMESSO'; exit 1; }
    [ -f "$PKG/$name" ] || { write_status "FILE DRIVER ASSENTE: $name"; exit 1; }
    files="$files $name"
done < "$PKG/manifest.sha256"
[ -n "$files" ] || { write_status 'PACCHETTO SENZA DRIVER'; exit 1; }
(cd "$PKG" && "$BB" sha256sum -c manifest.sha256) >/tmp/driver-update-check 2>&1 || {
    write_status 'CONTROLLO SHA256 FALLITO'; exit 1;
}
mkdir -p "$STATE/staged" || { write_status 'ERRORE PREPARAZIONE'; exit 1; }
rm -rf "$BACKUP"
mkdir -p "$BACKUP" || { write_status 'ERRORE PREPARAZIONE BACKUP'; exit 1; }
rm -f "$STATE/staged"/*
for name in $files; do
    cp "$PKG/$name" "$STATE/staged/$name" || { write_status 'ERRORE COPIA PACCHETTO'; exit 1; }
done
"$BB" mount -o remount,rw /system || { write_status 'IMPOSSIBILE SCRIVERE SU SYSTEM'; exit 1; }
for name in $files; do
    rel=$(path_for "$name") || { remount_ro; write_status 'FILE DRIVER NON AMMESSO'; exit 1; }
    [ -f "$SYSTEM/$rel" ] || { remount_ro; write_status "DRIVER INSTALLATO ASSENTE: $name"; exit 1; }
    mkdir -p "$BACKUP/${rel%/*}" || { remount_ro; write_status 'ERRORE PREPARAZIONE BACKUP'; exit 1; }
    cp "$SYSTEM/$rel" "$BACKUP/$rel" || { remount_ro; write_status 'ERRORE BACKUP DRIVER'; exit 1; }
done
: > "$STATE/txn"
sync
for name in $files; do
    rel=$(path_for "$name") || { restore_transaction; exit 1; }
    cp "$STATE/staged/$name" "$SYSTEM/.$name.new" || { restore_transaction; write_status 'COPIA DRIVER FALLITA'; exit 1; }
    mv -f "$SYSTEM/.$name.new" "$SYSTEM/$rel" || { restore_transaction; write_status 'SOSTITUZIONE DRIVER FALLITA'; exit 1; }
done
sync
rm -f "$STATE/txn"
remount_ro
write_status 'DRIVER AGGIORNATI; RIAVVIO IN CORSO'
"$BB" reboot -f
exit 0
