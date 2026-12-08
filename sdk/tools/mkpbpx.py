#!/usr/bin/env python3
"""
mkpbpx.py - Pack an ARMv7 ELF binary into MUCH 78P01 native EBOOT.PBPX format.

Format (72-byte little-endian header + raw ELF payload):
  0x00: char[4]   magic      = "PBPX"
  0x04: uint32    version    = 1
  0x08: char[32]  title      (UTF-8/ASCII, zero-padded)
  0x28: char[24]  author     (UTF-8/ASCII, zero-padded)
  0x40: uint32    elf_offset = 72
  0x44: uint32    elf_size   = len(elf)

An optional PBXM trailer follows the ELF: magic, three uint32 lengths
(icon PNG, cover PNG, preview MPG), then the corresponding bytes.

An optional PBXF block follows the media: magic and a uint32 of flags.
Bit 0 shows the app among the games (XMB GIOCO and the phone games list),
bit 1 shows it as an icon in the phone menu. Without it the app is a game.
Firmware that predates PBXF ignores it.
"""
import argparse, struct
from pathlib import Path

def main():
    ap = argparse.ArgumentParser(description="Build 78P01 native EBOOT.PBPX package")
    ap.add_argument("elf", help="Input ARMv7 ELF executable")
    ap.add_argument("out", help="Output EBOOT.PBPX path")
    ap.add_argument("--title", default="78P01 APP", help="Display title (max 31 chars)")
    ap.add_argument("--author", default="78P01 SDK", help="Author (max 23 chars)")
    ap.add_argument("--icon", type=Path, help="PNG icon (up to 144x80)")
    ap.add_argument("--cover", type=Path, help="PNG background (up to 480x272)")
    ap.add_argument("--preview", type=Path, help="Short MPEG-1 program stream")
    ap.add_argument("--place", choices=("giochi", "menu", "entrambi"), default="giochi",
                    help="where the app is shown: giochi (default), menu (phone menu icon) or entrambi")
    ap.add_argument("--game-menu-chord", action="store_true",
                    help=argparse.SUPPRESS)
    args = ap.parse_args()

    media = []
    for path, limit, dimensions in (
        (args.icon, 400 * 1024, (144, 80)),
        (args.cover, 400 * 1024, (480, 272)),
        (args.preview, 8 * 1024 * 1024, None),
    ):
        data = path.read_bytes() if path else b""
        if path and not 0 < len(data) <= limit:
            ap.error(f"{path}: expected a nonempty file of at most {limit} bytes")
        if path and dimensions:
            if len(data) < 33 or data[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR":
                ap.error(f"{path}: expected a PNG image")
            width, height = struct.unpack_from(">II", data, 16)
            if not (0 < width <= dimensions[0] and 0 < height <= dimensions[1]):
                ap.error(f"{path}: maximum dimensions are {dimensions[0]}x{dimensions[1]}")
        if path and not dimensions and not data.startswith(b"\x00\x00\x01\xba"):
            ap.error(f"{path}: expected an MPEG program stream")
        media.append(data)

    place = {"giochi": 1, "menu": 2, "entrambi": 3}[args.place]
    trailer = b""
    if any(media) or place != 1:
        trailer = struct.pack("<4sIII", b"PBXM", *(len(data) for data in media)) + b"".join(media)
    if place != 1:
        trailer += struct.pack("<4sI", b"PBXF", place)

    elf_bytes = Path(args.elf).read_bytes()
    if elf_bytes[:4] != b"\x7fELF":
        raise SystemExit("Error: input file is not an ELF binary")

    title_b = args.title.encode("ascii", errors="replace")[:31].ljust(32, b"\x00")
    author_b = args.author.encode("ascii", errors="replace")[:23].ljust(24, b"\x00")
    hdr = struct.pack("<4sI32s24sII", b"PBPX", 1, title_b, author_b,
                      72, len(elf_bytes))
    assert len(hdr) == 72

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(hdr + elf_bytes + trailer)
    print(f"Created {out} ({len(hdr) + len(elf_bytes) + len(trailer)} bytes): title={args.title!r}, place={args.place}, elf={len(elf_bytes)} bytes")

if __name__ == "__main__":
    main()
