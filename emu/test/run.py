#!/usr/bin/env python3
"""Full video path test in QEMU (see video_test.c). Expected: VIDEO_TEST_PASS."""
import os, re, shutil, socket, subprocess, sys, time, glob, gzip, tarfile
HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.abspath(os.path.join(HERE, "../.."))
OUT = os.path.join(HERE, "build")
QEMU = os.path.join(TOP, "qemu/tools/usr/bin/qemu-system-arm")
KERNEL = os.path.join(TOP, "modem/linux/build/boot/vmlinuz-lts")
APK = os.path.join(TOP, "modem/linux/build/linux-lts.apk")
FDTPUT = os.path.join(TOP, "modem/linux/build/host/usr/bin/fdtput")
FB_PHYS, FB_W, FB_H = 0x7f000000, 720, 1280
FB_BYTES = FB_W * FB_H * 2
ENV = dict(os.environ, LD_LIBRARY_PATH=os.path.join(TOP, "modem/linux/build/host/usr/lib/x86_64-linux-gnu"))

shutil.rmtree(OUT, ignore_errors=True)
root = os.path.join(OUT, "root")
for d in ["bin", "dev", "proc", "sys", "tmp", "lib/modules", "t", "persist", "mnt"]:
    os.makedirs(os.path.join(root, d))
shutil.copy2(os.path.join(TOP, "qemu/root/bin/busybox"), os.path.join(root, "bin"))
os.symlink("busybox", os.path.join(root, "bin/sh"))
shutil.copytree(os.path.join(TOP, "work/stage-system"), os.path.join(root, "system"), symlinks=True)
os.symlink("/system/lib/ld-musl-armhf.so.1", os.path.join(root, "lib/ld-musl-armhf.so.1"))
tests = os.path.join(TOP, "emu/ppsspp/pspautotests")
shutil.copy2(os.path.join(tests, "tests/cpu/cpu_alu/cpu_alu.prx"), os.path.join(root, "t"))
for demo in ("cube.pbp", "HelloWorldPSP.pbp", "polyphonic.elf"):
    shutil.copy2(os.path.join(tests, "demos", demo), os.path.join(root, "t"))

mods = ["drm", "drm_kms_helper", "drm_shmem_helper", "simpledrm", "evdev", "uinput",
        "soundcore", "snd", "snd-timer", "snd-pcm"]
with tarfile.open(APK) as t:
    names = {os.path.basename(m.name)[:-6]: m for m in t.getmembers() if m.name.endswith(".ko.gz")}
    for m in mods:
        data = gzip.decompress(t.extractfile(names[m]).read())
        open(os.path.join(root, "lib/modules", m + ".ko"), "wb").write(data)
# The phone's audio driver, built for this kernel, in simulate mode (fake registers).
afe = os.path.join(OUT, "afe")
os.makedirs(afe)
shutil.copy2(os.path.join(TOP, "kernel/src-6.18/sound/arm/mt6592-afe.c"), afe)
open(os.path.join(afe, "Makefile"), "w").write("obj-m += mt6592-afe.o\n")
host = os.path.join(TOP, "modem/linux/build/host")
subprocess.run(["make", "-s", "-C", os.path.join(TOP, "modem/linux/build/usr/src/linux-headers-6.12.119-0-lts"),
                f"M={afe}", "ARCH=arm", "CROSS_COMPILE=arm-linux-gnueabihf-", "CC=arm-linux-gnueabihf-gcc-13",
                "GCC_PLUGINS_CFLAGS=", "modules"], check=True, capture_output=True,
               env=dict(ENV, PATH=os.path.join(host, "usr/bin") + ":" + os.environ["PATH"]))
shutil.copy2(os.path.join(afe, "mt6592-afe.ko"), os.path.join(root, "lib/modules"))
open(os.path.join(root, "init"), "w").write("""#!/bin/sh
bb=/bin/busybox
$bb mount -t devtmpfs devtmpfs /dev; $bb mount -t proc proc /proc; $bb mount -t sysfs sysfs /sys; $bb mount -t tmpfs tmpfs /tmp
$bb mount -t tmpfs tmpfs /persist
for m in %s; do $bb insmod /lib/modules/$m.ko || echo "INSMOD_FAIL $m"; done
$bb insmod /lib/modules/mt6592-afe.ko simulate=1 || echo "INSMOD_FAIL mt6592-afe"
$bb sleep 1; $bb ls /dev/dri /dev/fb0 2>&1 | $bb tr '\\n' ' '; echo
exec /videotest
""" % " ".join(mods))
os.chmod(os.path.join(root, "init"), 0o755)
subprocess.run(["/usr/lib/llvm-18/bin/clang", "--target=arm-linux-gnueabihf", "-mcpu=cortex-a7", "-O2", "-ffreestanding",
                "-fno-builtin", "-nostdlib", "-static", "-fuse-ld=/usr/lib/llvm-15/bin/ld.lld", "-Wl,--build-id=none",
                "-e", "_start", "-I", os.path.join(TOP, "ui"), "-idirafter", os.path.join(TOP, "sdk/sysroot-armv7/usr/include"), os.path.join(HERE, "video_test.c"),
                "-o", os.path.join(root, "videotest")], check=True)
subprocess.run(f"cd {root} && find . -print0 | cpio --null -o -H newc --owner=0:0 2>/dev/null | gzip -1 > ../initramfs.gz",
               shell=True, check=True)

# Device tree: QEMU virt + a simple-framebuffer in reserved RAM, like LK leaves it on the phone.
dtb = os.path.join(OUT, "virt.dtb")
base = [QEMU, "-machine", "virt", "-cpu", "cortex-a7", "-smp", "4", "-m", "2048", "-nic", "none"]
subprocess.run(base + ["-machine", f"virt,dumpdtb={dtb}", "-display", "none"], capture_output=True)
def fdt(*a): subprocess.run([FDTPUT, *a], check=True, env=ENV)
fdt("-c", dtb, "/reserved-memory")
fdt("-t", "i", dtb, "/reserved-memory", "#address-cells", "2")
fdt("-t", "i", dtb, "/reserved-memory", "#size-cells", "2")
fdt(dtb, "/reserved-memory", "ranges")
fdt("-c", dtb, "/reserved-memory/fb@7f000000")
fdt("-t", "x", dtb, "/reserved-memory/fb@7f000000", "reg", "0", "7f000000", "0", "200000")
fdt(dtb, "/reserved-memory/fb@7f000000", "no-map")
fdt("-c", dtb, "/chosen/framebuffer@7f000000")
fdt("-t", "s", dtb, "/chosen/framebuffer@7f000000", "compatible", "simple-framebuffer")
fdt("-t", "x", dtb, "/chosen/framebuffer@7f000000", "reg", "0", "7f000000", "0", "200000")
fdt("-t", "i", dtb, "/chosen/framebuffer@7f000000", "width", str(FB_W))
fdt("-t", "i", dtb, "/chosen/framebuffer@7f000000", "height", str(FB_H))
fdt("-t", "i", dtb, "/chosen/framebuffer@7f000000", "stride", str(FB_W * 2))
fdt("-t", "s", dtb, "/chosen/framebuffer@7f000000", "format", "r5g6b5")
fdt("-t", "i", dtb, "/chosen", "#address-cells", "2")
fdt("-t", "i", dtb, "/chosen", "#size-cells", "2")
fdt(dtb, "/chosen", "ranges")
fdt("-c", dtb, "/audio-controller@11220000")
fdt("-t", "s", dtb, "/audio-controller@11220000", "compatible", "much,mt6592-afe")
fdt("-t", "x", dtb, "/audio-controller@11220000", "reg", "0", "11220000", "0", "1000", "0", "11221000", "0", "4000")

mon = os.path.join(OUT, "mon.sock")
log = os.path.join(OUT, "qemu.log")
q = subprocess.Popen(base + ["-display", "none", "-no-reboot", "-dtb", dtb, "-kernel", KERNEL,
                             "-initrd", os.path.join(OUT, "initramfs.gz"),
                             "-append", "console=ttyAMA0 rdinit=/init loglevel=7",
                             "-serial", f"file:{log}", "-monitor", f"unix:{mon},server,nowait"])
time.sleep(1)
s = socket.socket(socket.AF_UNIX); s.connect(mon); s.settimeout(5)
def monitor(cmd):
    s.sendall((cmd + "\n").encode()); time.sleep(0.5)
    try: print("monitor:", s.recv(65536).decode(errors="replace").strip().splitlines()[-2:])
    except socket.timeout: pass
done, snaps, t0 = set(), {}, time.time()
while q.poll() is None and time.time() - t0 < 600:
    text = open(log, errors="replace").read() if os.path.exists(log) else ""
    for name in re.findall(r"SNAP (\w+)", text):
        if name not in done:
            done.add(name)
            path = os.path.join(OUT, name + ".raw")
            monitor(f"pmemsave {FB_PHYS:#x} {FB_BYTES:#x} \"{path}\"")
            snaps[name] = path
    time.sleep(0.2)
if q.poll() is None:
    q.kill()
text = open(log, errors="replace").read()

def stats(path):
    for _ in range(20):
        if os.path.exists(path) and os.path.getsize(path) == FB_BYTES: break
        time.sleep(0.2)
    d = open(path, "rb").read()
    px = [d[i] | d[i + 1] << 8 for i in range(0, len(d), 2)]
    return sum(p != 0 for p in px), sum(p == 0xFFFF for p in px), len(set(px))
res = {k: stats(v) for k, v in snaps.items()}
for k, v in res.items():
    print(f"snap {k}: nonblack={v[0]} white={v[1]} colors={v[2]}")
for l in text.splitlines():
    if re.search(r"FB0_|RUN\d_END|PSPPHONE|INSMOD_FAIL|/dev/dri|Kiosk|SELF-POWERDOWN|EGL|GLES|Error|error|mt6592-afe|UI_AUDIO|sim DL|ALSA|audio", l):
        print("  " + l.strip()[:160])

same = lambda a, b: open(snaps[a], "rb").read() == open(snaps[b], "rb").read()
need = {"text", "game1", "game2", "dialog", "resumed1", "resumed2"}
def energy(dl):
    m = re.findall(rf"sim DL{dl} frames=(\d+) energy=(\d+)", text)
    return max(((int(f), int(e)) for f, e in m), default=(0, 0), key=lambda x: x[1])
dl1, dl2 = energy(1), energy(2)
print(f"audio DL1 (PPSSPP) frames={dl1[0]} energy={dl1[1]}; DL2 (UI) frames={dl2[0]} energy={dl2[1]}")
ok = ("FB0_OK" in text and all(f"RUN{i}_END" in text for i in (1, 2, 3, 4))
      and "UI_AUDIO ok=1" in text and "UI_AUDIO closed=1" in text and "ALSA lib control" not in text and dl2[0] > 20000 and dl2[1] > 0      # UI tone reached DL2
      and dl1[0] > 44100 and dl1[1] > 0                                  # game audio reached DL1
      and text.count("display taken back (set 0, crtc 0)") >= 2 and "pageflip" not in text
      and need <= res.keys()
      and res["game1"][2] > 8 and not same("game1", "game2")         # PPSSPP animates on the scanout
      and res["dialog"][1] > 500 and not same("dialog", "game2")     # our dialog is on screen
      and res["resumed1"][2] > 8 and not same("resumed1", "resumed2"))  # and the game runs again
for n in snaps:
    subprocess.run([sys.executable, "-c", f"""
import zlib,struct
d=open({snaps[n]!r},'rb').read();W,H=720,1280
rows=[b'\\0'+bytes(c for x in range(0,W,2) for p in [d[(y*W+x)*2]|d[(y*W+x)*2+1]<<8] for c in ((p>>11)<<3,((p>>5)&63)<<2,(p&31)<<3)) for y in range(0,H,2)]
ch=lambda t,b:struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b)&0xffffffff)
open({snaps[n][:-4] + '.png'!r},'wb').write(b'\\x89PNG\\r\\n\\x1a\\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W//2,H//2,8,2,0,0,0))+ch(b'IDAT',zlib.compress(b''.join(rows)))+ch(b'IEND',b''))
"""], check=True)
print("VIDEO_TEST_PASS" if ok else "VIDEO_TEST_FAIL")
