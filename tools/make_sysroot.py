#!/usr/bin/env python3
"""Build an Alpine armv7 (musl, hard-float) sysroot for cross-compiling and
for the runtime libraries shipped in /system (Mesa/lima, SDL3, libdrm...).

Usage: tools/make_sysroot.py [package ...]
Downloads into sdk/apk-cache and extracts into sdk/sysroot-armv7.
"""
import io, os, re, sys, tarfile, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REL = "v3.22"
MIRROR = "https://dl-cdn.alpinelinux.org/alpine"
REPOS = ["main", "community"]
CACHE = os.path.join(ROOT, "sdk/apk-cache")
SYSROOT = os.path.join(ROOT, "sdk/sysroot-armv7")

DEFAULT = [
    "musl-dev", "libstdc++-dev", "gcc", "linux-headers",
    "sdl3-dev", "mesa-dev", "mesa-dri-gallium", "mesa-gbm", "mesa-egl", "mesa-gles",
    "libdrm-dev", "zlib-dev", "alsa-lib-dev",
]


def fetch(url):
    with urllib.request.urlopen(url, timeout=120) as r:
        return r.read()


def load_index():
    pkgs, provides = {}, {}
    for repo in REPOS:
        path = os.path.join(CACHE, f"APKINDEX-{repo}.tar.gz")
        if not os.path.exists(path):
            os.makedirs(CACHE, exist_ok=True)
            with open(path, "wb") as f:
                f.write(fetch(f"{MIRROR}/{REL}/{repo}/armv7/APKINDEX.tar.gz"))
        with tarfile.open(path) as t:
            text = t.extractfile("APKINDEX").read().decode()
        for block in text.split("\n\n"):
            rec = {}
            for line in block.splitlines():
                if len(line) > 2 and line[1] == ":":
                    rec[line[0]] = line[2:]
            if "P" not in rec:
                continue
            rec["repo"] = repo
            pkgs.setdefault(rec["P"], rec)
            for p in rec.get("p", "").split():
                provides.setdefault(re.split(r"[=<>~]", p)[0], rec["P"])
    return pkgs, provides


def resolve(names, pkgs, provides):
    seen, todo = set(), list(names)
    while todo:
        dep = todo.pop()
        if dep.startswith("!"):
            continue
        name = re.split(r"[=<>~]", dep)[0]
        name = name if name in pkgs else provides.get(name)
        if not name or name in seen:
            continue
        seen.add(name)
        todo.extend(pkgs[name].get("D", "").split())
    return sorted(seen)


def main():
    pkgs, provides = load_index()
    names = resolve(sys.argv[1:] or DEFAULT, pkgs, provides)
    os.makedirs(SYSROOT, exist_ok=True)
    for name in names:
        rec = pkgs[name]
        fn = f"{name}-{rec['V']}.apk"
        path = os.path.join(CACHE, fn)
        if not os.path.exists(path):
            with open(path, "wb") as f:
                f.write(fetch(f"{MIRROR}/{REL}/{rec['repo']}/armv7/{fn}"))
        data = open(path, "rb").read()
        # An .apk is several concatenated gzip streams; the last one holds the files.
        import zlib
        pos, streams = 0, []
        while pos < len(data):
            d = zlib.decompressobj(31)
            out = d.decompress(data[pos:])
            streams.append(out)
            pos = len(data) - len(d.unused_data)
        with tarfile.open(fileobj=io.BytesIO(streams[-1])) as t:
            for m in t.getmembers():
                if m.name.startswith(".") or m.isdev():
                    continue
                if m.issym() and m.linkname.startswith("/"):
                    rel_depth = m.name.strip("/").count("/")
                    m.linkname = ("../" * rel_depth) + m.linkname.lstrip("/")
                try:
                    t.extract(m, SYSROOT, filter="tar")
                except tarfile.OutsideDestinationError:
                    pass
        print(name, rec["V"])


if __name__ == "__main__":
    main()
