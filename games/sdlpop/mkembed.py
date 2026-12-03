#!/usr/bin/env python3
"""Impacchetta i dati di gioco dentro l'eseguibile (PBPX autonomo).

Genera:
  build/prince-data.bin   archivio semplice: header + file (nome, modo, dati)
  build/prince-data.S     sorgente assembly con .incbin dell'archivio

Il formato e' volutamente banale: niente zlib, niente tar da interpretare sul
telefono.  L'estrattore in src/embed_data.c lo legge e ricrea la cartella dati
al primo avvio.
"""
import hashlib
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "build")
BIN = os.path.join(OUT, "prince-data.bin")
ASM = os.path.join(OUT, "prince-data.S")

MAGIC = b"PDPDATA1"

# File di configurazione modificabili dall'utente: se esistono gia' non vengono
# sovrascritti durante l'estrazione.
USER_FILES = {"controls.conf", "SDLPoP.ini"}


def collect():
    items = []
    for rel in ("controls.conf", "SDLPoP.ini"):
        path = os.path.join(HERE, rel)
        if os.path.isfile(path):
            items.append((rel, path, 0o644))
    data_dir = os.path.join(HERE, "data")
    for dirpath, dirnames, filenames in os.walk(data_dir):
        dirnames.sort()
        for name in sorted(filenames):
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, HERE).replace(os.sep, "/")
            items.append((rel, path, 0o644))
    items.sort(key=lambda it: it[0])
    return items


def main():
    os.makedirs(OUT, exist_ok=True)
    items = collect()
    if not items:
        sys.exit("mkembed: nessun file da impacchettare")

    h = hashlib.md5()
    payload = bytearray()
    for rel, path, mode in items:
        with open(path, "rb") as f:
            blob = f.read()
        name = rel.encode("utf-8")
        h.update(name)
        h.update(struct.pack("<I", len(blob)))
        h.update(blob)
        payload += struct.pack("<III", len(name), mode, len(blob))
        payload += name
        payload += blob

    # La versione cambia appena un file cambia: l'estrattore confronta il
    # marker sul telefono e riscrive solo quando serve.
    version = int(h.hexdigest()[:8], 16)

    with open(BIN, "wb") as f:
        f.write(MAGIC)
        f.write(struct.pack("<II", version, len(items)))
        f.write(payload)

    with open(ASM, "w") as f:
        f.write("\t.section .rodata\n")
        f.write("\t.global prince_embed_start\n")
        f.write("\t.global prince_embed_end\n")
        f.write("\t.balign 64\n")
        f.write("prince_embed_start:\n")
        f.write('\t.incbin "%s"\n' % BIN.replace("\\", "\\\\"))
        f.write("prince_embed_end:\n")
        f.write("\t.balign 4\n")
        f.write("\t.byte 0\n")

    total = sum(os.path.getsize(p) for _, p, _ in items)
    print("Embedded %d file, %d byte, versione %08x" % (len(items), total, version))


if __name__ == "__main__":
    main()
