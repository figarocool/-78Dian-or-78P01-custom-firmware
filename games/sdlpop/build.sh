#!/usr/bin/env bash
# Build SDLPoP (Prince of Persia) for the MUCH 78P01 "PSP Phone".
#
# Uses the same sysroot/toolchain as PPSSPP (Cortex-A7, hard-float armv7 musl)
# and the SDL2 2.32.8 built for the phone (KMSDRM + GLES + evdev + ALSA).
# SDL2_image is replaced by img_compat.c (stb_image), so only PNG decoding
# is needed and no extra shared library is required on the device.
set -euo pipefail
cd "$(dirname "$0")"

ROOT="$(cd ../.. && pwd)"
SYSROOT="$ROOT/sdk/sysroot-armv7"
SDL2="$ROOT/emu/sdl2-install"
CC="/usr/lib/llvm-18/bin/clang"
LD="/usr/lib/llvm-15/bin/ld.lld"

OUT="$PWD/build"
OBJ="$OUT/obj"
mkdir -p "$OBJ"

# Dati incorporati nell'ELF: un solo PBPX, nessuna cartella da installare.
python3 mkembed.py

CFLAGS=(
	--target=armv7-alpine-linux-musleabihf
	--sysroot="$SYSROOT"
	-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard
	-O2 -std=c99 -D_GNU_SOURCE=1 -DNDEBUG -DPSPPHONE -DPRINCE_DEBUG_STAGES ${PRINCE_EXTRA_DEFS:-}
	-Wall -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable
	-I "$PWD"
	-I "$PWD/include"
	-I "$SDL2/include"
)

SOURCES=(
	src/main.c src/data.c
	src/seg000.c src/seg001.c src/seg002.c src/seg003.c src/seg004.c
	src/seg005.c src/seg006.c src/seg007.c src/seg008.c src/seg009.c
	src/seqtbl.c src/replay.c src/options.c src/lighting.c src/screenshot.c
	src/menu.c src/midi.c src/opl3.c src/stb_vorbis.c
	psp_platform.c img_compat.c src/embed_data.c
)

for src in "${SOURCES[@]}"; do
	name="$(echo "$src" | sed 's#/#_#g; s#\.c$##')"
	obj="$OBJ/$name.o"
	if [ -f "$obj" ] && [ "$obj" -nt "$src" ]; then
		continue
	fi
	echo "  CC $src"
	"$CC" "${CFLAGS[@]}" -c "$src" -o "$obj"
done

# Il blob cambia a ogni modifica dei dati: va sempre riassemblato.
echo "  CC build/prince-data.S"
"$CC" "${CFLAGS[@]}" -c build/prince-data.S -o "$OBJ/prince-data.o"

echo "  LD build/prince"
"$CC" "${CFLAGS[@]}" -fuse-ld="$LD" -no-pie -o "$OUT/prince" \
	"$OBJ"/*.o -L "$SDL2/lib" -lSDL2 -lm \
	-Wl,-rpath,/system/lib -Wl,--enable-new-dtags

echo "Built: $OUT/prince"
file "$OUT/prince"

python3 "$ROOT/sdk/tools/mkpbpx.py" "$OUT/prince" "$OUT/PRINCE.PBPX" \
	--title "Prince of Persia" --author "SDLPoP" --icon "data/icon.png" "$@"
