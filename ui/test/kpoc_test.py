#!/usr/bin/env python3
"""ui/test/kpoc_test.py: power-off charging screen in QEMU. Expected: KPOC_TEST_PASS."""
import os, re, shutil, socket, subprocess, sys, time, tarfile, gzip, zlib, struct
HERE = os.path.dirname(os.path.abspath(__file__)); TOP = os.path.abspath(os.path.join(HERE, "../.."))
OUT = os.path.join(HERE, "build"); QEMU = os.path.join(TOP, "qemu/tools/usr/bin/qemu-system-arm")
KERNEL = os.path.join(TOP, "modem/linux/build/boot/vmlinuz-lts"); APK = os.path.join(TOP, "modem/linux/build/linux-lts.apk")
FDTPUT = os.path.join(TOP, "modem/linux/build/host/usr/bin/fdtput")
ENV = dict(os.environ, LD_LIBRARY_PATH=os.path.join(TOP, "modem/linux/build/host/usr/lib/x86_64-linux-gnu"))
FB, W, H = 0x7f000000, 720, 1280
shutil.rmtree(OUT, ignore_errors=True)
root = os.path.join(OUT, "root")
for d in ("bin", "dev", "proc", "sys", "tmp", "lib/modules"): os.makedirs(os.path.join(root, d))
shutil.copy2(os.path.join(TOP, "qemu/root/bin/busybox"), os.path.join(root, "bin"))
os.symlink("busybox", os.path.join(root, "bin/sh"))
mods = ["drm", "drm_kms_helper", "drm_shmem_helper", "simpledrm"]
with tarfile.open(APK) as t:
    names = {os.path.basename(m.name)[:-6]: m for m in t.getmembers() if m.name.endswith(".ko.gz")}
    for m in mods:
        open(os.path.join(root, "lib/modules", m + ".ko"), "wb").write(gzip.decompress(t.extractfile(names[m]).read()))
subprocess.run(["/usr/lib/llvm-18/bin/clang", "--target=arm-linux-gnueabihf", "-mcpu=cortex-a7", "-O2", "-ffreestanding",
                "-fno-builtin", "-nostdlib", "-static", "-fuse-ld=/usr/lib/llvm-15/bin/ld.lld", "-Wl,--build-id=none",
                "-e", "_start", "-I", os.path.join(TOP, "ui"), "-idirafter", os.path.join(TOP, "sdk/sysroot-armv7/usr/include"),
                os.path.join(HERE, "kpoc_test.c"), "-o", os.path.join(root, "kpoctest")], check=True)
open(os.path.join(root, "init"), "w").write("""#!/bin/sh
bb=/bin/busybox
$bb mount -t devtmpfs devtmpfs /dev; $bb mount -t proc proc /proc; $bb mount -t sysfs sysfs /sys
for m in %s; do $bb insmod /lib/modules/$m.ko; done
$bb sleep 1
exec /kpoctest
""" % " ".join(mods))
os.chmod(os.path.join(root, "init"), 0o755)
dtb = os.path.join(OUT, "virt.dtb")
base = [QEMU, "-machine", "virt", "-cpu", "cortex-a7", "-smp", "4", "-accel", "tcg,thread=multi", "-m", "1024", "-nic", "none"]
subprocess.run(base + ["-machine", f"virt,dumpdtb={dtb}", "-display", "none"], capture_output=True)
def fdt(*a): subprocess.run([FDTPUT, *a], check=True, env=ENV)
for p, v in (("#address-cells", "2"), ("#size-cells", "2")):
    fdt("-c", dtb, "/reserved-memory") if p == "#address-cells" else None
    fdt("-t", "i", dtb, "/reserved-memory", p, v)
fdt(dtb, "/reserved-memory", "ranges")
fdt("-c", dtb, "/reserved-memory/fb@7f000000"); fdt("-t", "x", dtb, "/reserved-memory/fb@7f000000", "reg", "0", "7f000000", "0", "200000")
fdt(dtb, "/reserved-memory/fb@7f000000", "no-map")
n = "/chosen/framebuffer@7f000000"
fdt("-c", dtb, n); fdt("-t", "s", dtb, n, "compatible", "simple-framebuffer"); fdt("-t", "x", dtb, n, "reg", "0", "7f000000", "0", "200000")
for p, v in (("width", W), ("height", H), ("stride", W * 2)): fdt("-t", "i", dtb, n, p, str(v))
fdt("-t", "s", dtb, n, "format", "r5g6b5")
for p in ("#address-cells", "#size-cells"): fdt("-t", "i", dtb, "/chosen", p, "2")
fdt(dtb, "/chosen", "ranges")
fdt("-t", "i", dtb, "/chosen", "mediatek,boot-mode", "8")   # what the patched decompressor writes
results = {}
for scenario in ("reboot", "unplug"):
    open(os.path.join(root, "scenario"), "w").write(scenario)
    subprocess.run(f"cd {root} && find . -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip -1 > ../initramfs.gz", shell=True, check=True)
    log, mon = os.path.join(OUT, scenario + ".log"), os.path.join(OUT, "mon.sock")
    if os.path.exists(mon): os.remove(mon)
    q = subprocess.Popen(base + ["-display", "none", "-no-reboot", "-dtb", dtb, "-kernel", KERNEL, "-initrd", os.path.join(OUT, "initramfs.gz"),
                                 "-append", "console=ttyAMA0 rdinit=/init", "-serial", f"file:{log}", "-monitor", f"unix:{mon},server,nowait"])
    time.sleep(1); s = socket.socket(socket.AF_UNIX); s.connect(mon); s.settimeout(3)
    done, t0 = False, time.time()
    while q.poll() is None and time.time() - t0 < 90:
        text = open(log, errors="replace").read() if os.path.exists(log) else ""
        if "SNAP kpoc" in text and not done:
            done = True; raw = os.path.join(OUT, f"{scenario}.raw")
            s.sendall(f'pmemsave {FB:#x} {W*H*2:#x} "{raw}"\n'.encode()); time.sleep(1)
        time.sleep(0.2)
    if q.poll() is None: q.kill()
    results[scenario] = open(log, errors="replace").read()
raw = open(os.path.join(OUT, "reboot.raw"), "rb").read()
rows = [b"\0" + bytes(c for x in range(0, W, 2) for p in [raw[(y*W+x)*2] | raw[(y*W+x)*2+1] << 8] for c in ((p >> 11) << 3, ((p >> 5) & 63) << 2, (p & 31) << 3)) for y in range(0, H, 2)]
ch = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xffffffff)
open(os.path.join(OUT, "kpoc.png"), "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", W//2, H//2, 8, 2, 0, 0, 0)) + ch(b"IDAT", zlib.compress(b"".join(rows))) + ch(b"IEND", b""))
r, u = results["reboot"], results["unplug"]
for name, t in results.items():
    print(name, [l.strip() for l in t.splitlines() if re.search(r"KPOC_MODE|SHORT_PRESS|reboot:|Power down|Restarting", l)])
ok = ("KPOC_MODE=1" in r and "SHORT_PRESS_DONE" in r and "Restarting system" in r
      and r.index("SHORT_PRESS_DONE") < r.index("Restarting system")
      and "KPOC_MODE=1" in u and "Power down" in u and "Restarting" not in u)
print("KPOC_TEST_PASS" if ok else "KPOC_TEST_FAIL", os.path.join(OUT, "kpoc.png"))
