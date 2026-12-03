#!/usr/bin/env python3
"""Read the 78P01 APP partition and print the diagnostic report."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
FLASH = ROOT / "tools/spflash/v5/sp_flash_toolLinux"
APP_SIZE = 0x0C800000


def read_app(image):
    if image.exists():
        raise SystemExit(f"Il file esiste già: {image}")
    config = ET.Element("flashtool-config", version="1.0")
    general = ET.SubElement(config, "general")
    for key, value in (
        ("chip-name", "MT6592"),
        ("storage-type", "EMMC"),
        ("download-agent", FLASH / "MTK_AllInOne_DA.bin"),
        ("scatter", ROOT / "release/MT6592_PSP_Phone_scatter.txt"),
    ):
        ET.SubElement(general, key).text = str(value)
    roms = ET.SubElement(general, "rom-list")
    ET.SubElement(roms, "rom", enable="false", index="0")
    ET.SubElement(general, "connection", type="BromUSB", **{"high-speed": "true"})
    commands = ET.SubElement(config, "commands")
    readback = ET.SubElement(commands, "readback")
    ET.SubElement(readback, "physical-readback", **{"is-physical-readback": "false"})
    entries = ET.SubElement(readback, "readback-list")
    ET.SubElement(entries, "readback-rom-item", {
        "start-address": "0x37000000", "readback-length": hex(APP_SIZE),
        "readback-index": "0", "readback-enable": "true",
        "readback-flag": "NUTL_READ_PAGE_ONLY", "addr-flag": "NUTL_ADDR_LOGICAL",
        "part-id": "EMMC_USER",
    }).text = str(image)
    env = os.environ.copy()
    env["LD_LIBRARY_PATH"] = ":".join(map(str, (
        FLASH, FLASH / "lib", FLASH / "libcompat/root/lib/x86_64-linux-gnu",
    )))
    env["QT_QPA_PLATFORM"] = "offscreen"
    with tempfile.TemporaryDirectory(prefix="78p01-readback-") as temp:
        xml = Path(temp) / "readback.xml"
        ET.ElementTree(config).write(xml, encoding="utf-8", xml_declaration=True)
        print("Readback pronto. Collega il 78P01 da spento.", flush=True)
        subprocess.run([str(FLASH / "flash_tool"), "-i", str(xml), "-r"],
                       cwd=FLASH, env=env, check=True, timeout=300)
    if not image.is_file() or image.stat().st_size != APP_SIZE:
        raise SystemExit("Readback APP incompleto.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="Percorso del dump APP")
    parser.add_argument("--readback", action="store_true", help="Legge APP via preloader")
    args = parser.parse_args()
    image = args.image.resolve()
    if args.readback:
        read_app(image)
    result = subprocess.run(["debugfs", "-R", "cat /diagnostica.txt", str(image)],
                            capture_output=True, check=True)
    if not result.stdout.startswith(b"MUCH 78P01"):
        raise SystemExit(result.stderr.decode(errors="replace").strip())
    print(result.stdout.decode(errors="replace"), end="")


if __name__ == "__main__":
    main()
