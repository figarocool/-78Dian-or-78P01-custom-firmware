#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
mkdir -p build
build_game() {
    local id="$1" title="$2"
    /usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf \
        --sysroot="$root/sdk/sysroot-armv7" -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
        -O2 -Wall -Wno-unused-function --ld-path=/usr/lib/llvm-15/bin/ld.lld -no-pie \
        "-DGAME_$id" "-DGAME_TITLE=\"$title\"" -I "$root/emu/sdl2-install/include/SDL2" \
        main.c -L "$root/emu/sdl2-install/lib" -lSDL2 -Wl,-rpath,/system/lib -o "build/$id"
    python3 "$root/sdk/tools/mkpbpx.py" "build/$id" "build/$id.PBPX" --title "$title" --author "Z1010"
}
build_game TRIS "Tris"
build_game DAMA "Dama"
build_game SOLITAIRE "Solitario"
build_game PINBALL "Pinball Z1010"
build_game AOE "Age of Z1010"
