#!/usr/bin/env bash
# Builds WHATSAPP.PBPX: the Z1010 WhatsApp client on the 78P01 PSP Phone.
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
mkdir -p build
/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf \
    --sysroot="$root/sdk/sysroot-armv7" -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
    -O2 -w -fno-strict-aliasing --ld-path=/usr/lib/llvm-15/bin/ld.lld -no-pie \
    wa_phone.c -ljpeg -lopus -Wl,-rpath,/system/lib -o build/whatsapp
python3 icon.py build/icon.png
python3 "$root/sdk/tools/mkpbpx.py" build/whatsapp build/WHATSAPP.PBPX --title "WhatsApp" \
    --author "PSP Phone" --icon build/icon.png --place entrambi
