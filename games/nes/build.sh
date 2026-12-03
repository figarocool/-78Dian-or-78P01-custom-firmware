#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$(cd ../.. && pwd)"
out="$PWD/build"
rom_dir="${NES_ROM_DIR:-$HOME/Scaricati}"
mkdir -p "$out"

python3 - "$out/roms.S" "$rom_dir" <<'PY'
import json
from pathlib import Path
import sys
import zipfile

out, rom_dir = map(Path, sys.argv[1:])
roms = {}
for path in sorted(rom_dir.iterdir()):
    if path.suffix.lower() == ".nes":
        roms[path.stem] = path.read_bytes()
for path in sorted(rom_dir.glob("*.zip")):
    if not zipfile.is_zipfile(path):
        continue
    with zipfile.ZipFile(path) as archive:
        for member in archive.infolist():
            name = Path(member.filename)
            if name.suffix.lower() == ".nes" and name.stem not in roms:
                if 16 <= member.file_size <= 1536 * 1024:
                    roms[name.stem] = archive.read(member)

asm = ['.section .rodata']
declarations = []
entries = []
for title, data in roms.items():
    if not data.startswith(b"NES\x1a") or not 16 <= len(data) <= 1536 * 1024:
        sys.exit(f"ROM iNES non valida: {title}")
    mapper = (data[6] >> 4) | (data[7] & 0xF0)
    if mapper not in (0, 1, 2, 3, 4, 7, 119):
        print(f"Mapper {mapper} non supportato: {title}", file=sys.stderr)
        continue
    symbol = f"rom_{len(entries)}"
    blob = out.with_name(f"{symbol}.nes")
    blob.write_bytes(data)
    quoted = json.dumps(str(blob), ensure_ascii=False)
    asm += ['.balign 4', f'.global {symbol}, {symbol}_end',
            f'{symbol}:', f'.incbin {quoted}', f'{symbol}_end:']
    declarations.append(f'extern const uint8_t {symbol}[], {symbol}_end[];')
    label = json.dumps(title.encode("ascii", "replace").decode())
    entries.append(f'    {{{label}, {symbol}, {symbol}_end}},')
    print(f"ROM: {title}")

if not entries:
    sys.exit("Nessuna ROM NES compatibile")
asm.append('.section .note.GNU-stack,"",%progbits')
out.write_text("\n".join(asm) + "\n")
out.with_name("roms.h").write_text("\n".join(declarations + [
    "static const struct { const char *label; const uint8_t *start, *end; } roms[] = {",
    *entries, "};", "",
]))

PY

cc=/usr/lib/llvm-18/bin/clang
sdl="$root/emu/sdl2-install"
"$cc" --target=armv7-alpine-linux-musleabihf --sysroot="$root/sdk/sysroot-armv7" \
    -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -O2 -Wall \
    -fuse-ld=/usr/lib/llvm-15/bin/ld.lld -no-pie \
    -I "$sdl/include/SDL2" -I "$root/ui" -I "$out" main.c "$out/roms.S" \
    -L "$sdl/lib" -lSDL2 -Wl,-rpath,/system/lib -o "$out/nes"
python3 "$root/sdk/tools/mkpbpx.py" "$out/nes" "$out/EBOOT.PBPX" \
    --title NES --game-menu-chord --author "PSP Phone" --icon z1010/nes_icon.png
