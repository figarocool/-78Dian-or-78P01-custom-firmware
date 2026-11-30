#!/bin/bash
# Verifica in QEMU che il kernel copi il firmware MD1 nella memoria riservata
# "md1-staging" e che i byte riletti siano identici. Log atteso: MD1_STAGE_PASS.
set -eu -o pipefail
cd "$(dirname "$0")"
top=../..
t=build/md1-stage; rm -rf "$t"; mkdir -p "$t"
python3 - "$t" <<'PY'
from pathlib import Path
import sys
t=Path(sys.argv[1]);s=Path('../../kernel/src-6.18/drivers/misc/mt6592_platform_subsys.c').read_text()
(t/'mdtest.c').write_text(s[s.index('#include'):s.index('#define SPM_PHYS')]+s[s.index('/* Only write'):s.index('static struct attribute *ccci_attrs')]+'''
static struct miscdevice dev = { .minor=MISC_DYNAMIC_MINOR, .name="mdtest" };
static int __init start(void) {
 int ret=misc_register(&dev);
 if(ret) return ret;
 return device_create_file(dev.this_device,&dev_attr_firmware_stage);
}
module_init(start);
MODULE_LICENSE("GPL");
''')
(t/'Makefile').write_text('obj-m += mdtest.o\n')
PY
export PATH="$PWD/build/host/usr/bin:$PATH" LD_LIBRARY_PATH="$PWD/build/host/usr/lib/x86_64-linux-gnu"
# Gli header Alpine contengono plugin gcc ARM: per il modulo di test vanno disattivati.
make -s -C build/usr/src/linux-headers-6.12.119-0-lts M="$PWD/$t" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- \
  CC=arm-linux-gnueabihf-gcc-13 GCC_PLUGINS_CFLAGS= modules 2>&1 | grep -v -e 'compiler differs' -e 'built by' -e 'You are using' || true
t=$PWD/$t
qemu=../../qemu/tools/usr/bin/qemu-system-arm
args=(-cpu cortex-a7 -m 2048 -nic none -nographic)
"$qemu" "${args[@]}" -machine virt,dumpdtb=$t/test.dtb -kernel build/boot/vmlinuz-lts
dt=$t/test.dtb
fdtput -c "$dt" /reserved-memory
for prop in '#address-cells' '#size-cells'; do fdtput -t i "$dt" /reserved-memory "$prop" 2; done
fdtput "$dt" /reserved-memory ranges
fdtput -c "$dt" /reserved-memory/md1-staging
fdtput -t x "$dt" /reserved-memory/md1-staging size 0 1800000
fdtput -t x "$dt" /reserved-memory/md1-staging alignment 0 2000000
fdtput -t x "$dt" /reserved-memory/md1-staging alloc-ranges 0 88000000 0 20000000
fdtput "$dt" /reserved-memory/md1-staging no-map
root=$t/root
rm -rf "$root"; mkdir -p "$root"/{bin,dev,sys,proc,lib/firmware}
cp ../../qemu/root/bin/busybox "$root/bin/"; ln -sf busybox "$root/bin/sh"
cp "$t/mdtest.ko" "$root/"
cp $top/work/much-system/etc/firmware/modem_1_wg_n.img "$root/lib/firmware/"
cat > "$root/init" <<'INIT'
#!/bin/sh
bb=/bin/busybox
$bb mount -t sysfs sysfs /sys; $bb mount -t proc proc /proc; $bb mount -t devtmpfs devtmpfs /dev
$bb insmod /mdtest.ko
$bb grep -i md1 /proc/iomem
f=/sys/class/misc/mdtest/firmware_stage
echo 1 > $f; echo "rc=$?"
r=$($bb cat $f); echo "$r"
case "$r" in "errno=0 verified_bytes="[1-9]*" phys=0x"*) echo MD1_STAGE_PASS;; esac
echo 1 > $f; echo "rc2=$? $($bb cat $f)"
$bb poweroff -f
INIT
chmod +x "$root/init"
(cd "$root" && find . -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip > $t/initramfs.gz)
timeout 60 "$qemu" "${args[@]}" -machine virt -no-reboot -dtb "$dt" -kernel build/boot/vmlinuz-lts -initrd $t/initramfs.gz -append 'nokaslr console=ttyAMA0 rdinit=/init' > $t/qemu.log 2>&1 || true
grep -iE "md1|mdtest|rc|errno|PASS|reserved mem" $t/qemu.log | tail -30
