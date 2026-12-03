#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

root="$(cd ../.. && pwd)"
out="$PWD/build"
source_dir="$out/source"
data_dir="${TYRIAN_DATA:-/usr/share/games/tyrian}"
revision=26e40a2012903812f16aae5dd6af2be50b96b5cb
mkdir -p "$source_dir"
if [ ! -f "$source_dir/Makefile" ]; then
    curl -fsSL "https://codeload.github.com/opentyrian/opentyrian/tar.gz/$revision" |
        tar -xz --strip-components=1 -C "$source_dir"
fi

for name in tyrian1.lvl tyrian.shp music.mus tyrian.snd voices.snd; do
    test -s "$data_dir/$name" || { echo "File mancante: $data_dir/$name" >&2; exit 1; }
done
archive="$out/tyrian-data.tar.gz"
tar --sort=name --mtime=@0 --owner=0 --group=0 --dereference -czf "$archive" -C "$data_dir" .
hash=$(sha256sum "$archive")
hash=${hash:0:16}
cat > "$out/assets.S" <<ASM
.section .rodata
.global tyrian_assets
.global tyrian_assets_end
.balign 4
tyrian_assets:
.incbin "$archive"
tyrian_assets_end:
.section .note.GNU-stack,"",%progbits
ASM

cc=/usr/lib/llvm-18/bin/clang
target=(--target=armv7-alpine-linux-musleabihf --sysroot="$root/sdk/sysroot-armv7"
        -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard)
sdl="$root/emu/sdl2-install"
"$cc" "${target[@]}" -O2 -Wall -I "$sdl/include/SDL2" -I "$root/ui" -DTYRIAN_DATA_VERSION="\"$hash\"" \
    -c platform.c -o "$out/platform.o"
"$cc" "${target[@]}" -c "$out/assets.S" -o "$out/assets.o"
make -s -C "$source_dir" -j "$(nproc)" WITH_NETWORK=false VCS_IDREV="echo ${revision:0:8}" \
    CC="$cc ${target[*]}" CFLAGS="-O2 -D_GNU_SOURCE -Dmain=tyrian_main" \
    SDL_CPPFLAGS="-I$sdl/include/SDL2" SDL_LDLIBS=-lSDL2 \
    SDL_LDFLAGS="-L$sdl/lib" \
    LDFLAGS="-fuse-ld=/usr/lib/llvm-15/bin/ld.lld -no-pie -Wl,-rpath,/system/lib -Wl,--wrap=SDL_PollEvent,--wrap=SDL_RenderCopy,--wrap=SDL_SetWindowFullscreen,--wrap=SDL_OpenAudioDevice $out/platform.o $out/assets.o" \
    -B
python3 "$root/sdk/tools/mkpbpx.py" "$source_dir/opentyrian" "$out/EBOOT.PBPX" \
    --title OpenTyrian --author "OpenTyrian Team" --icon "$source_dir/linux/icons/tyrian-48.png" "$@"
