#!/bin/sh
# Freestanding static ARM tools for the phone (same toolchain as the UI).
set -e
cd "$(dirname "$0")"
for t in chgprobe pmicrw gpiodump memrw; do
  /usr/lib/llvm-18/bin/clang --target=arm-linux-gnueabihf -mcpu=cortex-a7 -O2 \
    -ffreestanding -fno-builtin -nostdlib -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld \
    -Wl,--build-id=none -e _start $t.c -o $t
done
