#!/bin/sh
# PSPPUP78 offline firmware installer. This script lives in initramfs so it
# remains available if /system is damaged and can unmount that partition.
set -u
BB=/bin/busybox
STATE=/persist/firmware-update
UPDATE_ROOT=/mnt/internal/PSP/UPDATE
TXN=$STATE/txn
STATUS=$STATE/status
PROGRESS=$STATE/progress
BOOT_OFFSET_SECTORS=60672        # scatter 0x01da0000 / 512
BOOT_REGION_BYTES=10485760       # 10 MiB BOOTIMG slot, before RECOVERY
SYSTEM_CAPACITY_BYTES=838860800  # mmcblk0p5 / ANDROID from scatter
mkdir -p "$STATE" || exit 1
status() { printf '%s\n' "$1" > "$STATUS"; sync; printf '%s\n' "$1"; }
set_progress() { printf '%s\n' "$1" > "$PROGRESS"; }
fail() {
    # If XMB stopped Wi-Fi for this update, restore it if installation aborts.
    : > "$STATE/renderer-stop"
    if [ -f "$STATE/restore-wifi" ]; then rm -f /persist/wifi/off; fi
    status "$1"
    exit 1
}
get_header_value() { sed -n "s/^$1=//p" "$2" | head -n 1 | tr -d '\r'; }
sha_file() { "$BB" sha256sum "$1" | cut -d ' ' -f 1; }
is_78p01() {
    [ -r /proc/device-tree/compatible ] && tr '\000' '\n' < /proc/device-tree/compatible | grep -q '^much,78p01$'
}
write_status_file() { status "$1" >/dev/null; }
restore_live_system() {
    backup=$1
    if restore_from "$backup"; then
        rm -f "$TXN"
        "$BB" mount -t ext4 -o ro /dev/mmcblk0p5 /system >/dev/null 2>&1 || true
        sync
        return 0
    fi
    return 1
}
restore_from() {
    backup=$1
    [ -f "$backup/system.raw.img" ] && [ -f "$backup/boot.raw.img" ] || return 1
    "$BB" umount /system >/dev/null 2>&1 || true
    "$BB" dd if="$backup/system.raw.img" of=/dev/mmcblk0p5 bs=4M conv=fsync || return 1
    "$BB" dd if="$backup/boot.raw.img" of=/dev/mmcblk0 bs=512 seek="$BOOT_OFFSET_SECTORS" conv=notrunc,fsync || return 1
    sync
}
valid_backup_path() {
    case "$1" in
        /mnt/internal/PSP/UPDATE/ROLLBACK-[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9]) return 0;;
        *) return 1;;
    esac
}
verify_backup() {
    valid_backup_path "$1" && [ -f "$1/manifest.sha256" ] &&
        (cd "$1" && "$BB" sha256sum -c manifest.sha256 >/dev/null 2>&1)
}
case "${1:-}" in
recover)
    if [ -f "$TXN" ]; then
        backup=$(cat "$TXN")
        if verify_backup "$backup" && restore_from "$backup"; then
            rm -f "$TXN"
            write_status_file 'AGGIORNAMENTO INTERROTTO: FIRMWARE PRECEDENTE RIPRISTINATO'
        else
            write_status_file 'ERRORE RIPRISTINO FIRMWARE: USA SP FLASH TOOL'
            exit 1
        fi
    fi
    exit 0
    ;;
rollback)
    backup=${2:-}
    verify_backup "$backup" || fail 'PERCORSO BACKUP NON VALIDO O DANNEGGIATO'
    for proc in psp_remote_view wpa_supplicant udhcpc dropbear ftpd smbd nmbd md1_fsd mnld gps_hal_runner; do
        "$BB" killall "$proc" >/dev/null 2>&1 || true
    done
    sleep 1
i=0
while grep -q ' /system ' /proc/mounts && [ "$i" -lt 15 ]; do
    # The XMB itself and daemons such as Wi-Fi/modem can have executables or
    # libraries mapped from /system. Some are restarted by init, so keep
    # stopping holders until the mount is actually released.
    "$BB" fuser -km /system >/dev/null 2>&1 || true
    sleep 1
    "$BB" umount /system >/dev/null 2>&1 || true
    i=$((i + 1))
done
grep -q ' /system ' /proc/mounts && fail 'SYSTEM ANCORA IN USO: IMPOSSIBILE RIPRISTINARE'
    printf '%s\n' "$backup" > "$TXN" || fail 'IMPOSSIBILE SALVARE IL JOURNAL DI RECUPERO'
    sync
    restore_from "$backup" || fail 'RIPRISTINO FALLITO: USA SP FLASH TOOL'
    rm -f "$TXN"
    sync
    status 'FIRMWARE PRECEDENTE RIPRISTINATO; RIAVVIO'
    "$BB" reboot -f
    exit 0
    ;;
verify|install) ;;
help|-h|--help)
    echo 'Uso: psp-update verify|install FILE.PUP78'
    echo '     psp-update rollback /mnt/internal/PSP/UPDATE/ROLLBACK-AAAAMMGG-HHMMSS'
    exit 0
    ;;
*) fail 'COMANDO NON VALIDO; USA psp-update --help';;
esac
MODE=$1
PKG=${2:-$UPDATE_ROOT/PSPPhone-update.PUP78}
if [ "$MODE" = install ]; then
    rm -f "$STATE/renderer-stop"
    set_progress 1
    status 'VERIFICA PUP78 IN CORSO'
fi
[ -f "$PKG" ] || fail 'FILE PUP78 NON TROVATO'
[ "$(id -u)" = 0 ] || fail 'SERVONO I PERMESSI ROOT'
is_78p01 || fail 'DISPOSITIVO NON COMPATIBILE: ATTESO MUCH SNAIL 78P01'
mkdir -p "$UPDATE_ROOT/.staging" || fail 'MEMORY STICK NON SCRIVIBILE'
STAGE=$UPDATE_ROOT/.staging
rm -rf "$STAGE/unpacked" "$STAGE/payload.tgz" "$STAGE/header"
"$BB" dd if="$PKG" of="$STAGE/header" bs=512 count=1 2>/dev/null || fail 'HEADER PUP78 ILLEGGIBILE'
[ "$(head -n 1 "$STAGE/header" | tr -d '\r')" = PSPPUP78 ] || fail 'MAGIC PUP78 NON VALIDO'
[ "$(get_header_value VERSION "$STAGE/header")" = 1 ] || fail 'VERSIONE PUP78 NON SUPPORTATA'
[ "$(get_header_value DEVICE "$STAGE/header")" = MUCH_SNAIL_78P01 ] || fail 'PACCHETTO PER UN ALTRO DISPOSITIVO'
payload_expected=$(get_header_value PAYLOAD_BYTES "$STAGE/header")
payload_hash=$(get_header_value PAYLOAD_SHA256 "$STAGE/header")
case "$payload_expected:$payload_hash" in *[!0-9a-f:]*) fail 'HEADER PUP78 NON VALIDO';; esac
[ -n "$payload_expected" ] && [ "${#payload_hash}" -eq 64 ] || fail 'HEADER PUP78 INCOMPLETO'
"$BB" dd if="$PKG" of="$STAGE/payload.tgz" bs=512 skip=1 2>/dev/null || fail 'PAYLOAD PUP78 ILLEGGIBILE'
payload_actual=$(wc -c < "$STAGE/payload.tgz" | tr -d ' ')
[ "$payload_actual" = "$payload_expected" ] || fail 'DIMENSIONE PAYLOAD PUP78 NON CORRISPONDE'
[ "$(sha_file "$STAGE/payload.tgz")" = "$payload_hash" ] || fail 'SHA256 PAYLOAD PUP78 ERRATO'
set_progress 5
"$BB" tar -tzf "$STAGE/payload.tgz" > "$STAGE/list" 2>/dev/null || fail 'ARCHIVIO PUP78 DANNEGGIATO'
while IFS= read -r member; do
    case "$member" in manifest.txt|manifest.sha256|boot-pspphone.img|system-pspphone.img) ;;
        *) fail 'ARCHIVIO PUP78 CONTIENE PERCORSI O FILE NON AMMESSI';;
    esac
done < "$STAGE/list"
mkdir -p "$STAGE/unpacked" || fail 'SPAZIO DI AGGIORNAMENTO ESAURITO'
"$BB" tar -xzf "$STAGE/payload.tgz" -C "$STAGE/unpacked" || fail 'ESTRAZIONE PUP78 FALLITA'
cd "$STAGE/unpacked" || fail 'CARTELLA DI AGGIORNAMENTO NON DISPONIBILE'
[ -f manifest.txt ] && [ -f manifest.sha256 ] || fail 'MANIFEST PUP78 ASSENTE'
[ "$(sed -n '1p' manifest.txt)" = 'FORMAT PSPPUP78-1' ] || fail 'FORMATO MANIFEST NON SUPPORTATO'
[ "$(sed -n '2p' manifest.txt)" = 'DEVICE MUCH_SNAIL_78P01' ] || fail 'MANIFEST PER UN ALTRO DISPOSITIVO'
target_kernel=$(sed -n '3p' manifest.txt | sed 's/^KERNEL //')
case "$target_kernel" in ''|*[!0-9.]*|.*|*.) fail 'VERSIONE KERNEL TARGET NON VALIDA';; esac
case "$target_kernel" in *.*.*) ;; *) fail 'VERSIONE KERNEL TARGET NON VALIDA';; esac
[ "$(sed -n '6p' manifest.txt)" = 'ANDROID_ENCODING SPARSE_SINGLE_RAW_CHUNK' ] || fail 'FORMATO IMMAGINE ANDROID NON SUPPORTATO'
"$BB" sha256sum -c manifest.sha256 || fail 'SHA256 IMMAGINI NON CORRETTO'
set_progress 12
boot_size=$(wc -c < boot-pspphone.img | tr -d ' ')
sparse_size=$(wc -c < system-pspphone.img | tr -d ' ')
[ "$boot_size" -gt 0 ] && [ "$boot_size" -le "$BOOT_REGION_BYTES" ] || fail 'BOOTIMG FUORI DAI LIMITI DELLA PARTIZIONE'
[ "$sparse_size" -gt 40 ] || fail 'IMMAGINE ANDROID TROPPO PICCOLA'
raw_size=$((sparse_size - 40))
[ "$raw_size" -le "$SYSTEM_CAPACITY_BYTES" ] && [ $((raw_size % 4096)) -eq 0 ] || fail 'ANDROID FUORI DAI LIMITI DELLA PARTIZIONE'
sparse_magic=$(od -An -tx1 -N4 system-pspphone.img | tr -d ' \n')
sparse_block=$(od -An -tu4 -j12 -N4 system-pspphone.img | tr -d ' ')
sparse_chunks=$(od -An -tu4 -j20 -N4 system-pspphone.img | tr -d ' ')
chunk_type=$(od -An -tu2 -j28 -N2 system-pspphone.img | tr -d ' ')
[ "$sparse_magic" = 3aff26ed ] && [ "$sparse_block" = 4096 ] && [ "$sparse_chunks" = 1 ] && [ "$chunk_type" = 51905 ] || fail 'HEADER ANDROID SPARSE NON VALIDO'
raw_hash=$(sed -n 's/^ANDROID_RAW_SHA256 //p' manifest.txt)
raw_manifest_size=$(sed -n 's/^ANDROID_RAW_BYTES //p' manifest.txt)
[ "$raw_manifest_size" = "$raw_size" ] || fail 'DIMENSIONE EXT4 NEL MANIFEST NON COERENTE'
[ -n "$raw_hash" ] && [ "${#raw_hash}" -eq 64 ] || fail 'SHA256 EXT4 ASSENTE'
cd "$STAGE/unpacked" || fail 'PACCHETTO AGGIORNAMENTO NON DISPONIBILE'
if [ "$MODE" = verify ]; then
    status 'PUP78 VERIFICATO: PSP PHONE 78P01, BOOTIMG E ANDROID OK'
    exit 0
fi
[ ! -f "$TXN" ] || fail 'AGGIORNAMENTO PRECEDENTE DA RIPRISTINARE AL RIAVVIO'
[ -d /mnt/internal ] && grep -q ' /mnt/internal ' /proc/mounts || fail 'MEMORY STICK NON MONTATA: DISATTIVA USB STORAGE'
free_k=$($BB df -Pk /mnt/internal | tail -n 1 | awk '{print $4}')
need_k=$(((payload_actual + raw_size * 2 + BOOT_REGION_BYTES + 32 * 1024 * 1024) / 1024))
[ "${free_k:-0}" -ge "$need_k" ] || fail 'SPAZIO LIBERO INSUFFICIENTE PER BACKUP E AGGIORNAMENTO'
stamp=$($BB date +%Y%m%d-%H%M%S 2>/dev/null) || fail 'OROLOGIO NON DISPONIBILE'
backup="$UPDATE_ROOT/ROLLBACK-$stamp"
rm -rf "$UPDATE_ROOT"/ROLLBACK-*
mkdir -p "$backup" || fail 'IMPOSSIBILE PREPARARE IL BACKUP'
status 'BACKUP DEL SISTEMA IN CORSO'
blocks=$((raw_size / 4096))
chunk_bytes=$((32 * 1024 * 1024))
offset=0
while [ "$offset" -lt "$raw_size" ]; do
    count=$chunk_bytes
    remain=$((raw_size - offset))
    [ "$remain" -ge "$count" ] || count=$remain
    "$BB" dd if=/dev/mmcblk0p5 of="$backup/system.raw.img" bs=4M \
        iflag=skip_bytes,count_bytes skip="$offset" count="$count" \
        oflag=seek_bytes seek="$offset" conv=notrunc,fsync || fail 'BACKUP ANDROID FALLITO'
    offset=$((offset + count))
    set_progress $((12 + offset * 10 / raw_size))
done
"$BB" dd if=/dev/mmcblk0 of="$backup/boot.raw.img" bs=512 skip="$BOOT_OFFSET_SECTORS" count=$((BOOT_REGION_BYTES / 512)) || fail 'BACKUP BOOTIMG FALLITO'
printf 'DEVICE MUCH_SNAIL_78P01\nSYSTEM_RAW_BYTES %s\n' "$raw_size" > "$backup/manifest.txt"
(cd "$backup" && sha256sum system.raw.img boot.raw.img > manifest.sha256) || fail 'MANIFEST BACKUP FALLITO'
sync
printf '%s\n' "$backup" > "$TXN" || fail 'IMPOSSIBILE SALVARE IL JOURNAL DI RECUPERO'
sync
set_progress 24
status 'CHIUSURA SERVIZI; PREPARAZIONE SCRITTURA'
# The installer runs from initramfs; terminate services whose binaries/libraries
# live in /system before unmounting it. USB shell and PID 1 remain available.
for proc in psp_remote_view wpa_supplicant udhcpc dropbear ftpd smbd nmbd md1_fsd mnld gps_hal_runner; do
    "$BB" killall "$proc" >/dev/null 2>&1 || true
done
sleep 1
attempt=0
while grep -q ' /system ' /proc/mounts && [ "$attempt" -lt 20 ]; do
    # Stop every remaining mapper of /system, including the USB shell helper
    # forked from XMB, then retry in case init respawned a daemon.
    "$BB" fuser -km /system >/dev/null 2>&1 || true
    sleep 1
    "$BB" umount /system >/dev/null 2>&1 || true
    attempt=$((attempt + 1))
done
grep -q ' /system ' /proc/mounts && {
    rm -f "$TXN"; sync; fail 'SYSTEM ANCORA IN USO: AGGIORNAMENTO ANNULLATO'
}
set_progress 25
status 'SCRITTURA ANDROID IN CORSO'
# This renderer is in initramfs, so it remains alive after the XMB and
# /system have been unmounted. It paints progress directly to /dev/fb0.
if [ -x /bin/psp-update-progress ]; then
    /bin/psp-update-progress >/dev/null 2>&1 &
fi
offset=0
while [ "$offset" -lt "$raw_size" ]; do
    count=$chunk_bytes
    remain=$((raw_size - offset))
    [ "$remain" -ge "$count" ] || count=$remain
    "$BB" dd if=system-pspphone.img of=/dev/mmcblk0p5 bs=4M \
        iflag=skip_bytes,count_bytes skip=$((40 + offset)) count="$count" \
        oflag=seek_bytes seek="$offset" conv=notrunc,fsync || {
            restore_live_system "$backup" || fail 'SCRITTURA ANDROID FALLITA: RECUPERO AL PROSSIMO AVVIO'
            fail 'SCRITTURA ANDROID FALLITA: FIRMWARE RIPRISTINATO'
        }
    offset=$((offset + count))
    set_progress $((25 + offset * 55 / raw_size))
done
sync
set_progress 82
status 'ANDROID SCRITTO; AGGIORNAMENTO BOOT'
"$BB" dd if=boot-pspphone.img of=/dev/mmcblk0 bs=512 seek="$BOOT_OFFSET_SECTORS" conv=notrunc,fsync || {
    restore_live_system "$backup" || fail 'SCRITTURA BOOTIMG FALLITA: RECUPERO AL PROSSIMO AVVIO'; fail 'SCRITTURA BOOTIMG FALLITA: FIRMWARE RIPRISTINATO'
}
sync
# Verify the actual bytes on the eMMC before clearing the recovery journal.
set_progress 88
status 'VERIFICA ANDROID SCRITTO'
written_raw_hash=$("$BB" dd if=/dev/mmcblk0p5 bs=4096 count="$blocks" 2>/dev/null | "$BB" sha256sum | cut -d ' ' -f 1)
[ "$written_raw_hash" = "$raw_hash" ] || {
    restore_live_system "$backup" || fail 'VERIFICA ANDROID FALLITA: RECUPERO AL PROSSIMO AVVIO'; fail 'VERIFICA ANDROID FALLITA: FIRMWARE RIPRISTINATO'
}
set_progress 96
status 'VERIFICA BOOTIMG SCRITTO'
written_boot_hash=$("$BB" dd if=/dev/mmcblk0 bs=1M iflag=skip_bytes,count_bytes skip=$((BOOT_OFFSET_SECTORS * 512)) count="$boot_size" 2>/dev/null | "$BB" sha256sum | cut -d ' ' -f 1)
expected_boot_hash=$(awk '$2=="boot-pspphone.img" {print $1}' manifest.sha256)
[ "$written_boot_hash" = "$expected_boot_hash" ] || {
    restore_live_system "$backup" || fail 'VERIFICA BOOTIMG FALLITA: RECUPERO AL PROSSIMO AVVIO'; fail 'VERIFICA BOOTIMG FALLITA: FIRMWARE RIPRISTINATO'
}
if rm -rf "$backup"; then
    final_status='FIRMWARE AGGIORNATO E VERIFICATO; BACKUP ELIMINATO; RIAVVIO'
else
    final_status='FIRMWARE AGGIORNATO E VERIFICATO; BACKUP DA ELIMINARE; RIAVVIO'
fi
rm -f "$TXN"
if [ -f "$STATE/restore-wifi" ]; then
    rm -f /persist/wifi/off "$STATE/restore-wifi"
fi
set_progress 100
sync
status "$final_status"
"$BB" reboot -f
exit 0
