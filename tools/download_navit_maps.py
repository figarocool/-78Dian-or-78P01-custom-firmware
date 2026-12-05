#!/usr/bin/env python3
"""Download current prebuilt Navit OSM maps into a removable MAPS folder."""
import argparse
import hashlib
import json
import os
import pathlib
import tempfile
import urllib.request

API = "https://api.github.com/repos/navit-gps/gh-actions-mapserver/releases/latest"
REPO = "https://github.com/navit-gps/gh-actions-mapserver"
ITALY_PREFIX = "europe-italy-"


def get_json(url):
    req = urllib.request.Request(url, headers={"User-Agent": "PSPPhone-Navit-Map-Installer"})
    with urllib.request.urlopen(req, timeout=60) as response:
        return json.load(response)


def download(asset, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    fd, temp_name = tempfile.mkstemp(prefix=target.name + ".", suffix=".part", dir=target.parent)
    os.close(fd)
    temp = pathlib.Path(temp_name)
    digest = hashlib.sha256()
    try:
        req = urllib.request.Request(asset["browser_download_url"], headers={"User-Agent": "PSPPhone-Navit-Map-Installer"})
        with urllib.request.urlopen(req, timeout=180) as source, temp.open("wb") as dest:
            count = 0
            while True:
                block = source.read(1024 * 1024)
                if not block:
                    break
                dest.write(block)
                count += len(block)
                digest.update(block)
            dest.flush()
            os.fsync(dest.fileno())
        if count != asset["size"]:
            raise RuntimeError(f"dimensione inattesa per {asset['name']}: {count}/{asset['size']} byte")
        temp.replace(target)
        return digest.hexdigest()
    except Exception:
        temp.unlink(missing_ok=True)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", help="cartella MAPS della Memory Stick o una cartella temporanea")
    parser.add_argument("--region", choices=("italy", "centro", "isole", "nord-est", "nord-ovest", "sud"), default="italy",
                        help="area da scaricare; italy scarica tutte le 5 regioni")
    args = parser.parse_args()
    release = get_json(API)
    assets = [a for a in release.get("assets", []) if a["name"].startswith(ITALY_PREFIX) and a["name"].endswith(".bin")]
    if args.region != "italy":
        slug = args.region.replace("-", "-")
        assets = [a for a in assets if f"-italy-{slug}-" in a["name"]]
    if not assets:
        raise SystemExit(f"Nessuna mappa italiana trovata nella release {release.get('tag_name', '?')}")
    dest = pathlib.Path(args.destination).expanduser().resolve()
    dest.mkdir(parents=True, exist_ok=True)
    total = sum(a["size"] for a in assets)
    print(f"Release {release['tag_name']}: {len(assets)} file, {total / (1024**3):.2f} GiB, destinazione {dest}")
    manifest = []
    for asset in sorted(assets, key=lambda a: a["name"]):
        target = dest / asset["name"]
        if target.is_file() and target.stat().st_size == asset["size"]:
            print(f"Gia presente: {target.name}")
            digest = hashlib.sha256()
            with target.open("rb") as source:
                for block in iter(lambda: source.read(1024 * 1024), b""):
                    digest.update(block)
            checksum = digest.hexdigest()
        else:
            print(f"Scarico: {target.name} ({asset['size'] / (1024**2):.0f} MiB)", flush=True)
            checksum = download(asset, target)
        published_digest = asset.get("digest", "")
        if published_digest.startswith("sha256:") and checksum != published_digest.split(":", 1)[1]:
            raise RuntimeError(f"SHA-256 non corrispondente per {asset['name']}")
        manifest.append({"name": asset["name"], "size": asset["size"], "sha256": checksum,
                         "url": asset["browser_download_url"]})
    (dest / "SOURCE.txt").write_text(
        "Mappe vettoriali Navit generate da dati OpenStreetMap.\n"
        "Dati © OpenStreetMap contributors, distribuiti secondo ODbL 1.0.\n"
        f"Fonte mappe: {REPO}\nRelease: {release['tag_name']}\n"
        "Attribuzione OSM: https://www.openstreetmap.org/copyright\n",
        encoding="utf-8")
    (dest / "manifest.json").write_text(json.dumps({"release": release["tag_name"], "assets": manifest}, indent=2) + "\n", encoding="utf-8")
    print("Completato. Copia i file .bin in Memory Stick/MAPS e riapri MAPS OFFLINE.")


if __name__ == "__main__":
    main()
