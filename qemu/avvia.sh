#!/bin/sh
set -eu
cd "$(dirname "$0")"
exec tools/usr/bin/qemu-system-arm -machine virt -cpu cortex-a7 -m 512 -nic none -nographic -no-reboot -kernel zImage -initrd initramfs.gz -append "console=ttyAMA0 rdinit=/init ${1:-}"
