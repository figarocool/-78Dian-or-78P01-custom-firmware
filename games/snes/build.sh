#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
out="$PWD/build"
source_dir="$out/source"
revision=a79dfe9047e7fec58808aefe48ad2bf499c7af11
mkdir -p "$source_dir"
if [ ! -f "$source_dir/Makefile" ]; then
    curl -fsSL "https://codeload.github.com/libretro/snes9x2005/tar.gz/$revision" |
        tar -xz --strip-components=1 -C "$source_dir"
fi

cc=/usr/lib/llvm-18/bin/clang
target=(--target=armv7-alpine-linux-musleabihf --sysroot="$root/sdk/sysroot-armv7"
        -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard)
sdl="$root/emu/sdl2-install"
make -s -C "$source_dir" -j "$(nproc)" platform=unix STATIC_LINKING=1 \
    TARGET="$out/libsnes9x.a" CC="$cc ${target[*]}" AR=/usr/lib/llvm-18/bin/llvm-ar
"$cc" "${target[@]}" -O2 -Wall -fuse-ld=/usr/lib/llvm-15/bin/ld.lld -no-pie \
    -I "$sdl/include/SDL2" -I "$root/ui" -I "$source_dir/libretro-common/include" \
    -I "$PWD" ../common/libretro_frontend.c "$out/libsnes9x.a" -L "$sdl/lib" -lSDL2 -lm -Wl,-rpath,/system/lib -o "$out/snes"
python3 "$root/sdk/tools/mkpbpx.py" "$out/snes" "$out/SNES.PBPX" \
    --title SNES --author "Snes9x team" --game-menu-chord
