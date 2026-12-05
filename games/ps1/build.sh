#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
out="$PWD/build"
source_dir="$out/source"
revision=cb0b145bd7bf5bd41f35c7750ed8ac373b4868dc
mkdir -p "$out"
if [ ! -d "$source_dir/.git" ]; then
    git init -q "$source_dir"
fi
if [ "$(git -C "$source_dir" rev-parse HEAD 2>/dev/null || true)" != "$revision" ]; then
    git -C "$source_dir" fetch --depth 1 https://github.com/notaz/pcsx_rearmed.git "$revision"
    git -C "$source_dir" checkout --detach FETCH_HEAD
fi
git -C "$source_dir" submodule update --init --depth 1 deps/libchdr deps/libretro-common

llvm=/usr/lib/llvm-18/bin
target=(--target=armv7-alpine-linux-musleabihf --sysroot="$root/sdk/sysroot-armv7"
        -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -marm)
sdl="$root/emu/sdl2-install"
make -s -C "$source_dir" -f Makefile.libretro -j "$(nproc)" platform=unix ARCH=arm HAVE_NEON_ASM=1 HAVE_PHYSICAL_CDROM=0 OBJDIR=obj/pspphone-arm     STATIC_LINKING=1 TARGET="$out/libpcsx.a" DYNAREC=ari64 BUILTIN_GPU=neon USE_MINIZ=1     CC="$llvm/clang ${target[*]}" CXX="$llvm/clang++ ${target[*]}" AR="$llvm/llvm-ar"
"$llvm/clang" "${target[@]}" -O2 -Wall --ld-path=/usr/lib/llvm-15/bin/ld.lld -no-pie     -I "$sdl/include/SDL2" -I "$root/ui" -I "$PWD" -I "$source_dir/deps/libretro-common/include"     ../common/libretro_frontend.c "$out/libpcsx.a" -L "$sdl/lib" -lSDL2 -lm -pthread     -Wl,-rpath,/system/lib -o "$out/psp_ps1"
