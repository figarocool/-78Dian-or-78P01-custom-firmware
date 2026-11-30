#!/usr/bin/env python3
"""
mkpbpx.py - Pack a static ARMv7 ELF binary into MUCH 78P01 native EBOOT.PBPX format.

Format (72-byte little-endian header + raw ELF payload):
  0x00: char[4]   magic      = "PBPX"
  0x04: uint32    version    = 1
  0x08: char[32]  title      (UTF-8/ASCII, zero-padded)
  0x28: char[24]  author     (UTF-8/ASCII, zero-padded)
  0x40: uint32    elf_offset = 72
  0x44: uint32    elf_size   = len(elf)
"""
import argparse, struct
from pathlib import Path

def main():
    ap = argparse.ArgumentParser(description="Build 78P01 native EBOOT.PBPX package")
    ap.add_argument("elf", help="Input static ARMv7 ELF executable")
    ap.add_argument("out", help="Output EBOOT.PBPX path")
    ap.add_argument("--title", default="78P01 APP", help="Display title (max 31 chars)")
    ap.add_argument("--author", default="78P01 SDK", help="Author (max 23 chars)")
    args = ap.parse_args()

    elf_bytes = Path(args.elf).read_bytes()
    if elf_bytes[:4] != b"\x7fELF":
        raise SystemExit("Error: input file is not an ELF binary")

    title_b = args.title.encode("ascii", errors="replace")[:31].ljust(32, b"\x00")
    author_b = args.author.encode("ascii", errors="replace")[:23].ljust(24, b"\x00")
    hdr = struct.pack("<4sI32s24sII", b"PBPX", 1, title_b, author_b, 72, len(elf_bytes))
    assert len(hdr) == 72

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(hdr + elf_bytes)
    print(f"Created {out} ({len(hdr) + len(elf_bytes)} bytes): title={args.title!r}, elf={len(elf_bytes)} bytes")

if __name__ == "__main__":
    main()
