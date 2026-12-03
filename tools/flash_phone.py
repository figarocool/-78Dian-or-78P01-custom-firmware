#!/usr/bin/env python3
"""Flash selected 78P01 partitions with SP Flash Tool v5 (console, Download Only).

  tools/flash_phone.py BOOTIMG ANDROID      then connect the phone switched off

Only the named partitions are written; everything else in the scatter
(preloader, LK, NVRAM, modem...) stays untouched.
"""
import argparse
import os
import re
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
FLASH = ROOT / "tools/spflash/v5/sp_flash_toolLinux"
SCATTER = ROOT / "release/MT6592_PSP_Phone_scatter.txt"
ALLOWED = {"BOOTIMG", "ANDROID", "APP", "USRDATA", "LOGO"}


def partitions():
    text = SCATTER.read_text()
    rows = re.findall(
        r"partition_index: SYS\d+\s+partition_name: (\S+)\s+file_name: (\S+)\s+is_download: (\S+)",
        text,
    )
    dl_idx = 0
    out = []
    for name, file_name, is_dl in rows:
        if is_dl == "true":
            out.append((str(dl_idx), name, file_name))
            dl_idx += 1
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("parts", nargs="+", help="partizioni da scrivere")
    ap.add_argument("--timeout", type=int, default=900)
    a = ap.parse_args()
    want = {p.upper() for p in a.parts}
    if not want <= ALLOWED:
        raise SystemExit(f"Partizioni non permesse: {sorted(want - ALLOWED)}")

    config = ET.Element("flashtool-config", version="1.0")
    general = ET.SubElement(config, "general")
    for key, value in (("chip-name", "MT6592"), ("storage-type", "EMMC"),
                       ("download-agent", FLASH / "MTK_AllInOne_DA.bin"),
                       ("scatter", SCATTER)):
        ET.SubElement(general, key).text = str(value)
    roms = ET.SubElement(general, "rom-list")
    found = set()
    for index, name, file_name in partitions():
        enable = name in want
        rom = ET.SubElement(roms, "rom", enable="true" if enable else "false", index=index)
        if enable:
            image = ROOT / "release" / file_name
            if not image.is_file():
                raise SystemExit(f"Immagine mancante per {name}: {image}")
            rom.text = str(image)
            found.add(name)
            print(f"  {name:8s} <- {image} ({image.stat().st_size} byte)")
    if found != want:
        raise SystemExit(f"Non trovate nello scatter: {sorted(want - found)}")
    ET.SubElement(general, "connection", type="BromUSB", **{"high-speed": "true"})
    commands = ET.SubElement(config, "commands")
    ET.SubElement(commands, "download-only")

    env = os.environ.copy()
    env["LD_LIBRARY_PATH"] = ":".join(map(str, (
        FLASH, FLASH / "lib", FLASH / "libcompat/root/lib/x86_64-linux-gnu")))
    env["QT_QPA_PLATFORM"] = "offscreen"
    with tempfile.TemporaryDirectory(prefix="78p01-flash-") as temp:
        xml = Path(temp) / "download.xml"
        ET.ElementTree(config).write(xml, encoding="utf-8", xml_declaration=True)
        print("Flash pronto. Collega il 78P01 da SPENTO.", flush=True)
        r = subprocess.run([str(FLASH / "flash_tool"), "-i", str(xml), "-r"],
                           cwd=FLASH, env=env, timeout=a.timeout)
    raise SystemExit(r.returncode)


if __name__ == "__main__":
    main()
