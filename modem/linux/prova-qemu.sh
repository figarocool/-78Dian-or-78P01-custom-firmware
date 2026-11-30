#!/bin/bash
set -eu -o pipefail
cd "$(dirname "$0")"
export PATH="$PWD/build/host/usr/bin:$PATH"
qemu=../../qemu/tools/usr/bin/qemu-system-arm
args=(-cpu cortex-a7 -m 512 -nic none -nographic)
"$qemu" "${args[@]}" -machine virt,dumpdtb=build/test.dtb -kernel build/boot/vmlinuz-lts
dt=build/test.dtb
fdtput -c "$dt" /reserved-memory
for prop in '#address-cells' '#size-cells'; do fdtput -t i "$dt" /reserved-memory "$prop" 2; done
fdtput "$dt" /reserved-memory ranges
for node in /reserved-memory/test@5ef00000 /ccif@5ef00000; do
 fdtput -c "$dt" "$node"
 fdtput -t x "$dt" "$node" reg 0 5ef00000 0 1000
done
fdtput "$dt" /reserved-memory/test@5ef00000 no-map
fdtput -t s "$dt" /ccif@5ef00000 compatible 78p01psp,ccif-v1-observer
root=build/test-root
mkdir -p "$root"/{bin,dev,sys,proc}
cp ../../qemu/root/bin/busybox "$root/bin/"
ln -sf busybox "$root/bin/sh"
cp mt6592_ccif.ko "$root/"
cat > "$root/init" <<'INIT'
#!/bin/sh
bb=/bin/busybox
$bb mount -t sysfs sysfs /sys
$bb mount -t proc proc /proc
$bb mount -t devtmpfs devtmpfs /dev
$bb uname -r
if $bb insmod /mt6592_ccif.ko; then
 for dir in /sys/bus/platform/devices/*ccif*; do
  busy=$($bb cat "$dir/busy")
  frame=$($bb cat "$dir/pending_frames")
  echo "busy=$busy frame=$frame"
  if [ "$busy" = 0x80 ] && [ "$frame" = '2 12345678 00000002 00000003 00000004' ]; then echo CCIF_TEST_PASS; fi
 done
fi
$bb poweroff -f
INIT
chmod +x "$root/init"
(cd "$root" && find . -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip > ../test-initramfs.gz)
# Stand-in register bank in reserved guest RAM, exclusively for this test.
python3 - <<'PY'
import struct
from pathlib import Path
bank = bytearray(4096)
struct.pack_into('<I', bank, 4, 0x80)
struct.pack_into('<I', bank, 0x10, 1 << 2)
struct.pack_into('<4I', bank, 0x180 + 2*16, 0x12345678, 2, 3, 4)
Path('build/test-bank.bin').write_bytes(bank)
PY
timeout 30 "$qemu" "${args[@]}" -machine virt -no-reboot -dtb "$dt" -kernel build/boot/vmlinuz-lts -initrd build/test-initramfs.gz -append 'nokaslr mem=384M console=ttyAMA0 rdinit=/init' -device loader,file=build/test-bank.bin,addr=0x5ef00000,force-raw=on > prova-qemu.log 2>&1
grep -F CCIF_TEST_PASS prova-qemu.log
