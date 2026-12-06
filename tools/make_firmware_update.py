#!/usr/bin/env python3
"""Package BOOTIMG + ANDROID as the proprietary PSP Phone .PUP78 update."""
import argparse
import gzip
import hashlib
import io
import struct
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER_SIZE = 512
MAGIC = b"PSPPUP78"

def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def sha256_tail(path: Path, offset: int) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        f.seek(offset)
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, default=ROOT / "release/PSPPhone-update.PUP78")
    a = p.parse_args()
    boot = ROOT / "release/boot-pspphone.img"
    system = ROOT / "release/system-pspphone.img"
    for path in (boot, system):
        if not path.is_file():
            raise SystemExit(f"Build the firmware first; missing {path}")
    if boot.stat().st_size > 0xA00000 or system.stat().st_size <= 40 or system.stat().st_size - 40 > 0x32000000:
        raise SystemExit("Firmware image exceeds the 78P01 BOOTIMG/ANDROID partition limits")
    with system.open("rb") as f:
        sparse = f.read(40)
    if (len(sparse) != 40 or struct.unpack_from("<I", sparse, 0)[0] != 0xED26FF3A or
            struct.unpack_from("<I", sparse, 12)[0] != 4096 or
            struct.unpack_from("<I", sparse, 20)[0] != 1 or
            struct.unpack_from("<H", sparse, 28)[0] != 0xCAC1 or
            struct.unpack_from("<I", sparse, 36)[0] != system.stat().st_size - 28):
        raise SystemExit("ANDROID image is not the expected single-RAW-chunk sparse image")
    kernel = (ROOT / "kernel/build-6.18/include/config/kernel.release").read_text().strip()
    lines = ["FORMAT PSPPUP78-1", "DEVICE MUCH_SNAIL_78P01", f"KERNEL {kernel}"]
    for label, path in (("BOOTIMG", boot), ("ANDROID", system)):
        lines.append(f"{label} {path.name} {path.stat().st_size} {sha256(path)}")
    lines.append("ANDROID_ENCODING SPARSE_SINGLE_RAW_CHUNK")
    lines.append(f"ANDROID_RAW_BYTES {system.stat().st_size - 40}")
    lines.append(f"ANDROID_RAW_SHA256 {sha256_tail(system, 40)}")
    manifest = ("\n".join(lines) + "\n").encode("ascii")
    checksums = "".join(f"{sha256(path)}  {path.name}\n" for path in (boot, system)).encode("ascii")

    a.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryFile() as raw_tar:
        with gzip.GzipFile(fileobj=raw_tar, mode="wb", mtime=0, compresslevel=6) as gz:
            with tarfile.open(fileobj=gz, mode="w|", format=tarfile.USTAR_FORMAT) as tar:
                for name, data in (("manifest.txt", manifest), ("manifest.sha256", checksums)):
                    info = tarfile.TarInfo(name)
                    info.size = len(data)
                    info.mode = 0o644
                    info.mtime = 0
                    tar.addfile(info, io.BytesIO(data))
                for path in (boot, system):
                    info = tarfile.TarInfo(path.name)
                    info.size = path.stat().st_size
                    info.mode = 0o644
                    info.mtime = 0
                    with path.open("rb") as src:
                        tar.addfile(info, src)
        raw_tar.seek(0, 2)
        payload_size = raw_tar.tell()
        raw_tar.seek(0)
        digest = hashlib.sha256()
        while True:
            block = raw_tar.read(1024 * 1024)
            if not block:
                break
            digest.update(block)
        header_text = (f"{MAGIC.decode()}\nVERSION=1\nPAYLOAD_BYTES={payload_size}\n"
                       f"PAYLOAD_SHA256={digest.hexdigest()}\nDEVICE=MUCH_SNAIL_78P01\n").encode("ascii")
        if len(header_text) > HEADER_SIZE:
            raise SystemExit("Internal PUP78 header overflow")
        raw_tar.seek(0)
        with a.output.open("wb") as out:
            out.write(header_text + b" " * (HEADER_SIZE - len(header_text)))
            while True:
                block = raw_tar.read(1024 * 1024)
                if not block:
                    break
                out.write(block)
    print(f"Created {a.output} ({a.output.stat().st_size} bytes), kernel {kernel}")

if __name__ == "__main__":
    main()
