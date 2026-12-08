#!/usr/bin/env python3
"""Create a Memory Stick driver package from the just-built system modules."""
import argparse
import hashlib
import os
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = {
    "mt6592_cam.ko": "lib/modules/mt6592_cam.ko",
    "mt6592_gps_compat.ko": "lib/modules/mt6592_gps_compat.ko",
    "mt6592_vcodec.ko": "lib/modules/mt6592_vcodec.ko",
    "mt6592_md1.ko": "lib/modules/mt6592_md1.ko",
    "wlan_mt.ko": "lib/modules/wlan_mt.ko",
    "modem_1_wg_n.img": "lib/firmware/modem_1_wg_n.img",
    "md1_fsd": "bin/md1_fsd",
}

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, default=ROOT / "release/driver-update/DRIVERS")
    a = p.parse_args()
    srcdir = ROOT / "work/stage-system"
    kernel = (ROOT / "kernel/build-6.18/include/config/kernel.release").read_text().strip()
    a.output.mkdir(parents=True, exist_ok=True)
    entries = []
    for name, relative in FILES.items():
        src = srcdir / relative
        if not src.is_file():
            continue
        shutil.copy2(src, a.output / name)
        digest = hashlib.sha256(src.read_bytes()).hexdigest()
        entries.append((digest, name))
    if not entries:
        raise SystemExit(f"No drivers found in {srcdir}; build firmware first")
    (a.output / "manifest.txt").write_text(
        f"KERNEL {kernel}\n" + "".join(f"{h} {name}\n" for h, name in entries),
        encoding="ascii")
    (a.output / "manifest.sha256").write_text(
        "".join(f"{h}  {name}\n" for h, name in entries), encoding="ascii")
    print(f"Package ready: {a.output} (kernel {kernel}; {len(entries)} modules)")

if __name__ == "__main__":
    main()
