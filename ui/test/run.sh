#!/bin/bash
# Usage: ui/test/run.sh  -> expects GS_TEST_PASS
set -eu -o pipefail
cd "$(dirname "$0")"
top=$(cd ../.. && pwd)
out=$top/ui/test/build; rm -rf "$out"; mkdir -p "$out/root"/{bin,dev,sys,proc,tmp,lib/modules}
apk=$top/modem/linux/build/linux-lts.apk
tar xzf "$apk" -C "$out" lib/modules/6.12.119-0-lts/kernel/drivers/input/evdev.ko.gz \
  lib/modules/6.12.119-0-lts/kernel/drivers/input/misc/uinput.ko.gz 2>/dev/null
for m in evdev uinput; do zcat $(find "$out/lib" -name "$m.ko.gz") > "$out/root/lib/modules/$m.ko"; done
/usr/lib/llvm-18/bin/clang --target=arm-linux-gnueabihf -mcpu=cortex-a7 -O2 -ffreestanding -fno-builtin \
  -nostdlib -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld -Wl,--build-id=none -e _start -I../ -idirafter "$top/sdk/sysroot-armv7/usr/include" \
  gs_test.c -o "$out/root/gstest" 2>&1 | grep -E "error|warning: .*game_session" || true
python3 - "$out/root/preview.png" <<'PYPNG'
import struct
import sys
import zlib

def chunk(tag, data):
    return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))

with open(sys.argv[1], 'wb') as png:
    png.write(b'\x89PNG\r\n\x1a\n')
    png.write(chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 2, 0, 0, 0)))
    png.write(chunk(b'IDAT', zlib.compress(b'\0\xff\0\0')))
    png.write(chunk(b'IEND', b''))
PYPNG
python3 - "$out/root" <<'PYGAMES'
import struct
import sys
from pathlib import Path

root = Path(sys.argv[1]) / 'mnt/internal'
games = root / 'PSP/GAME'
games.mkdir(parents=True)
legacy = root / 'PS1'
(legacy / 'BIOS').mkdir(parents=True)
for path in ('legacy.cue', 'legacy.bin', 'legacy.png'):
    (legacy / path).touch()
(games / 'native.pbpx').touch()

def iso(name, root_name, stride, offset):
    image = bytearray(stride * 19)
    pvd = stride * 16 + offset
    image[pvd:pvd+6] = b'\x01CD001'
    struct.pack_into('<I', image, pvd + 158, 18)
    struct.pack_into('<I', image, pvd + 166, 2048)
    directory = stride * 18 + offset
    image[directory] = 33 + len(root_name)
    image[directory + 32] = len(root_name)
    image[directory + 33:directory + 33 + len(root_name)] = root_name
    (games / name).write_bytes(image)

iso('ps1.iso', b'SYSTEM.CNF;1', 2352, 24)
iso('psp.iso', b'PSP_GAME', 2048, 0)
PYGAMES
cp "$top/qemu/root/bin/busybox" "$out/root/bin/"; ln -sf busybox "$out/root/bin/sh"
cat > "$out/root/init" <<'INIT'
#!/bin/sh
bb=/bin/busybox
$bb mount -t devtmpfs devtmpfs /dev; $bb mount -t proc proc /proc; $bb mount -t sysfs sysfs /sys
$bb insmod /lib/modules/evdev.ko; $bb insmod /lib/modules/uinput.ko
exec /gstest
INIT
cat > "$out/root/game.sh" <<'GAME'
#!/bin/sh
bb=/bin/busybox
echo "GAME_ARGS $*"
$bb sleep 0.5
$bb cat /sys/class/input/input*/name | $bb sed 's/^/PAD_NAME /'
$bb cat /persist/apps/ppsspp/PSP/SYSTEM/controls.ini | $bb grep -c " = 10-" | $bb sed 's/^/CONTROLS_LINES /'
trap 'echo GAME_STOPPED; kill -STOP $$; echo GAME_RESUMED' USR1
$bb dd if=/dev/input/event0 bs=16 2>/dev/null | $bb hexdump -v -e '4/4 "%08x " "\n"' &
while :; do wait; done
GAME
chmod +x "$out/root/init" "$out/root/game.sh"
(cd "$out/root" && find . -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip > ../initramfs.gz)
timeout 90 "$top/qemu/tools/usr/bin/qemu-system-arm" -machine virt -cpu cortex-a7 -m 512 -nic none -nographic -no-reboot \
  -kernel "$top/modem/linux/build/boot/vmlinuz-lts" -initrd "$out/initramfs.gz" \
  -append 'console=ttyAMA0 rdinit=/init quiet' > "$out/qemu.log" 2>&1 || true
grep -E "GAME_|PAD_NAME|CONTROLS_LINES|PS1_FORMATS_PASS|DISC_COVER_PASS|MEMORY_STICK_PASS|SESSION_END|^[0-9a-f]{8} " "$out/qemu.log" | tr -d '\r'
python3 - "$out/qemu.log" <<'PY'
import sys,re
log=open(sys.argv[1],errors='replace').read()
ev=[tuple(int(x,16) for x in l.split()) for l in re.findall(r'^([0-9a-f]{8} [0-9a-f]{8} [0-9a-f]{8} [0-9a-f]{8})',log,re.M)]
keys=[((t>>16)&0xffff, v) for s,u,t,v in ev if t&0xffff==1]
want=[(0x130,1),(0x130,0),(0x13b,1),(0x13b,0),(0x13a,1),(0x13a,0)]
ok = keys==want and 'PS1_FORMATS_PASS' in log and 'DISC_COVER_PASS' in log and 'MEMORY_STICK_PASS' in log and 'SESSION_END' in log and 'PAD_NAME 78P01 PSP Pad' in log and '--pause-menu-exit' in log \
     and 'CONTROLS_LINES 17' in log and log.count('GAME_STOPPED') == 4 and log.count('GAME_RESUMED') == 3 and 3 not in [k for k,_ in keys]
print('keys:', [(hex(k),v) for k,v in keys]); print('GS_TEST_PASS' if ok else 'GS_TEST_FAIL'); sys.exit(not ok)
PY
