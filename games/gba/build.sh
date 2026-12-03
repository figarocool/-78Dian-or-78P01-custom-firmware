#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
out="$PWD/build"
vita_core="${GPSP_SOURCE:-$HOME/Scrivania/sorgenti/bubble-gpsp/cores/gpsp}"
source_dir="$out/source"
mkdir -p "$source_dir"
rsync -a --exclude=.git --exclude='*.o' "$vita_core/" "$source_dir/"

llvm=/usr/lib/llvm-18/bin
target=(--target=armv7-alpine-linux-musleabihf --sysroot="$root/sdk/sysroot-armv7"
        -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -marm)
sdl="$root/emu/sdl2-install"
make -s -C "$source_dir" -j "$(nproc)" platform=unix STATIC_LINKING=1 \
    CPU_ARCH=arm HAVE_DYNAREC=1 MMAP_JIT_CACHE=1 FRONTEND_SUPPORTS_RGB565=1 \
    TARGET="$out/libgpsp.a" CC="$llvm/clang ${target[*]}" CXX="$llvm/clang++ ${target[*]}" AR="$llvm/llvm-ar"
"$llvm/clang" "${target[@]}" -O2 -Wall -fuse-ld=/usr/lib/llvm-15/bin/ld.lld -no-pie \
    -I "$sdl/include/SDL2" -I "$root/ui" -I "$PWD" -I "$source_dir/libretro/libretro-common/include" \
    ../common/libretro_frontend.c "$out/libgpsp.a" \
    -L "$sdl/lib" -lSDL2 -lm -Wl,-rpath,/system/lib -o "$out/gba"
python3 "$root/sdk/tools/mkpbpx.py" "$out/gba" "$out/GBA.PBPX" \
    --title GBA --author "gpSP team" --game-menu-chord
