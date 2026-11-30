#!/usr/bin/env python3
"""
build_firmware.py - Multi-partition builder for PSP Phone OS (MUCH Snail 78P01)

Generates clean, ready-to-flash images in release/:
  - boot-pspphone.img    -> flash to BOOTIMG  (10 MiB slot: Linux 6.18.37 + initramfs)
  - system-pspphone.img  -> flash to ANDROID  (800 MiB slot: /system ext4 OS rootfs)
  - persist-pspphone.img -> flash to APP      (200 MiB slot: /persist ext4 settings/apps)

User data stays untouched on USRDATA (13.5 GiB, /mnt/internal) & MicroSD (/mnt/sdcard).
"""
import tempfile
import os, sys, struct, shutil, subprocess, gzip, hashlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RELEASE = os.path.join(ROOT, "release")
STAGE_SYS = os.path.join(ROOT, "work/stage-system")
STAGE_PER = os.path.join(ROOT, "work/stage-persist")
INITRAMFS = os.path.join(ROOT, "work/initramfs-linux618")

def run(cmd):
    subprocess.check_call(cmd, shell=True)

def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()

def mtk_hdr(name, size):
    h = bytearray(512)
    struct.pack_into("<II32s", h, 0, 0x58881688, size, name.encode("ascii"))
    for i in range(40, 512): h[i] = 0xFF
    return bytes(h)

def pad(data, align=2048):
    rem = len(data) % align
    return data if rem == 0 else data + b"\x00" * (align - rem)

def stock_md1_layout(lk):
    # The 78P01 LK DFO table stores a 32-byte name and a little-endian u32.
    entry = struct.Struct("<32sI")
    first = b"MTK_ENABLE_MD1".ljust(32, b"\0")
    pos = lk.find(first)
    if pos < 0 or lk.count(first) != 1 or len(lk) - pos < 8 * entry.size:
        raise ValueError("Tabella modem DFO del bootloader non riconosciuta")
    values = {}
    for index in range(8):
        name, value = entry.unpack_from(lk, pos + index * entry.size)
        values[name.rstrip(b"\0")] = value
    if values.get(b"MTK_ENABLE_MD1") != 1:
        raise ValueError("MD1 disabilitato nella tabella DFO")
    return values[b"MD1_SIZE"], values[b"MD1_SMEM_SIZE"], values[b"MTK_MD1_SUPPORT"]


def install_md1_firmware():
    name = "modem_1_wg_n.img"
    src = os.path.join(ROOT, "work/much-system/etc/firmware", name)
    with open(src, "rb") as f:
        image = f.read()
    header = struct.Struct("<12sIII16s64s64sBB2xIIII")
    if len(image) < header.size:
        raise ValueError("Immagine MD1 troncata")
    magic, version, _, radio, platform, _, _, modem, _, ram, payload, _, size = header.unpack_from(image, len(image) - header.size)
    if (magic != b"CHECK_HEADER" or version != 2 or size != header.size or
            platform.rstrip(b"\0") != b"MT6592_S00" or modem != 1 or radio != 3 or
            not 0 < payload <= len(image) - size or payload > ram):
        raise ValueError("Header del firmware incompatibile con MD1 del 78P01")
    with open(os.path.join(ROOT, "firmware/lk.bin"), "rb") as lk:
        private_size, shared_size, radio_type = stock_md1_layout(lk.read())
    if ram > private_size or not shared_size or radio != radio_type:
        raise ValueError("Il firmware radio non corrisponde alla configurazione MD1 di LK")
    shutil.copyfile(src, os.path.join(STAGE_SYS, "lib/firmware", name))


SYSROOT = os.path.join(ROOT, "sdk/sysroot-armv7")
PPSSPP_BUILD = os.path.join(ROOT, "emu/build-armv7")
READELF = "/usr/lib/llvm-18/bin/llvm-readelf"
STRIP = "/usr/lib/llvm-18/bin/llvm-strip"


def elf_needed(path):
    out = subprocess.run([READELF, "-d", path], capture_output=True, text=True, check=True).stdout
    return [l.split("[", 1)[1].split("]", 1)[0] for l in out.splitlines() if "(NEEDED)" in l]


def install_ppsspp():
    """PPSSPP (emu/, patched for the phone) + Alpine armv7 runtime: musl, SDL2,
    Mesa lima/kmsro on simpledrm. Everything lives in /system; the initramfs
    only gets the musl loader link (the ELF interpreter path is fixed)."""
    exe = os.path.join(PPSSPP_BUILD, "PPSSPPSDL")
    if not os.path.exists(exe):
        raise ValueError("PPSSPP mancante: compila con emu/build.sh")
    dst_dir = os.path.join(STAGE_SYS, "ppsspp")
    os.makedirs(dst_dir, exist_ok=True)
    subprocess.run([STRIP, "--strip-unneeded", "-o", os.path.join(dst_dir, "PPSSPPSDL"), exe], check=True)
    shutil.copytree(os.path.join(ROOT, "emu/ppsspp/assets"), os.path.join(dst_dir, "assets"))
    lib = os.path.join(STAGE_SYS, "lib")
    # Loaded with dlopen(): SDL2 (libdrm, libgbm), Mesa DRI/GBM backends.
    extra = ["libdrm.so.2", "libgbm.so.1", "dri/libdril_dri.so", "gbm/dri_gbm.so", "libasound.so.2"]
    todo, seen = elf_needed(exe) + extra, set()
    while todo:
        name = todo.pop()
        if name in seen or name == "libc.musl-armv7.so.1":
            continue
        seen.add(name)
        # Our own SDL2 build (emu/build.sh) wins over Alpine's: Alpine's crashes at
        # start without udev, and ours carries only kmsdrm/GLES/evdev/ALSA.
        for d in (os.path.join(ROOT, "emu/sdl2-install/lib"), os.path.join(SYSROOT, "usr/lib"), os.path.join(SYSROOT, "lib")):
            src = os.path.join(d, name)
            if os.path.exists(src):
                break
        else:
            raise ValueError("Libreria armv7 mancante nel sysroot: " + name)
        real = os.path.realpath(src)
        out = os.path.join(lib, name)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        subprocess.run([STRIP, "--strip-unneeded", "-o", out, real], check=True)
        todo += elf_needed(real)
    # Mesa picks <kms driver>_dri.so: simpledrm/lima both go to the gallium megadriver,
    # which pairs the simpledrm display with the lima render node (kmsro).
    # kms_swrast: software fallback if lima is not usable (slow, but the game still shows).
    for alias in ("lima_dri.so", "simpledrm_dri.so", "kmsro_dri.so", "kms_swrast_dri.so", "swrast_dri.so"):
        os.symlink("libdril_dri.so", os.path.join(lib, "dri", alias))
    # alsa-lib: only what the phone has. Games/apps get "default" = plug (rate,
    # format and channel conversion) on card 0 device 0 = AFE DL1; the firmware
    # UI uses device 1 (DL2) directly. The hardware mixes both.
    alsa = os.path.join(STAGE_SYS, "share/alsa")
    os.makedirs(alsa, exist_ok=True)
    with open(os.path.join(alsa, "pspphone.conf"), "w") as f:
        f.write(
            "# PSP Phone: card 0 = MT6592 AFE (sound/arm/mt6592-afe.c)\n"
            "pcm.hw {\n\t@args [ CARD DEV SUBDEV ]\n"
            "\t@args.CARD { type string default \"0\" }\n"
            "\t@args.DEV { type integer default 0 }\n"
            "\t@args.SUBDEV { type integer default -1 }\n"
            "\ttype hw\n\tcard $CARD\n\tdevice $DEV\n\tsubdevice $SUBDEV\n}\n"
            "ctl.hw {\n\t@args [ CARD ]\n\t@args.CARD { type string default \"0\" }\n"
            "\ttype hw\n\tcard $CARD\n}\n"
            "pcm.!default {\n\ttype plug\n\tslave.pcm \"hw:0,0\"\n}\n"
            "ctl.!default {\n\ttype hw\n\tcard 0\n}\n")
    shutil.copy2(os.path.realpath(os.path.join(SYSROOT, "lib/ld-musl-armhf.so.1")),
                 os.path.join(lib, "ld-musl-armhf.so.1"))
    os.symlink("ld-musl-armhf.so.1", os.path.join(lib, "libc.musl-armv7.so.1"))
    link = os.path.join(INITRAMFS, "lib/ld-musl-armhf.so.1")
    os.makedirs(os.path.dirname(link), exist_ok=True)
    if os.path.lexists(link):
        os.remove(link)
    os.symlink("/system/lib/ld-musl-armhf.so.1", link)


def main():
    os.makedirs(RELEASE, exist_ok=True)
    # Fresh checkout: the initramfs tree is generated here.
    for d in ("dev", "proc", "sys", "lib/firmware", "PSP/GAME"):
        os.makedirs(os.path.join(INITRAMFS, d), exist_ok=True)
    pong_src = os.path.join(ROOT, "sdk/examples/pong78/EBOOT.PBPX")
    if os.path.exists(pong_src):
        shutil.copy2(pong_src, os.path.join(INITRAMFS, "PSP/GAME/PONG78.PBPX"))

    # A read-only diagnostic CD with space for a fresh report at runtime.
    with tempfile.TemporaryDirectory() as tmp:
        marker = b"78P01-DIAG-REPORT"
        with open(os.path.join(tmp, "REPORT.TXT"), "wb") as f:
            f.write(marker.ljust(65536, b" "))
        subprocess.run(["genisoimage", "-quiet", "-V", "PSPDIAG", "-o",
                        os.path.join(INITRAMFS, "diag.iso"), tmp], check=True)

    sounds = os.path.join(INITRAMFS, "suoni")
    os.makedirs(sounds, exist_ok=True)
    for src, name in [("ui/Lock", "BLOCCO"), ("ui/Unlock", "SBLOCCO"), ("notifications/Adara", "NOTIFICA")]:
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i",
                        os.path.join(ROOT, "work/much-system/media/audio", src + ".ogg"),
                        "-ar", "44100", "-ac", "2", "-c:a", "pcm_s16le",
                        os.path.join(sounds, name + ".WAV")], check=True)

    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                    "aevalsrc=0.12*sin(2*PI*440*t)*lt(t\\,2)|0.12*sin(2*PI*660*t)*gte(t\\,2):s=44100:d=4",
                    "-c:a", "pcm_s16le", os.path.join(sounds, "STEREO.WAV")], check=True)

    # 1. Compile psp_ui (xmb_fb.c)
    ui_bin = os.path.join(INITRAMFS, "init")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=arm-linux-gnueabihf -mcpu=cortex-a7 -O2 "
        f"-ffreestanding -fno-builtin -nostdlib -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"-idirafter {SYSROOT}/usr/include "  # kernel uapi (sound/asound.h)

        f"-Wl,--build-id=none -e _start -I{ROOT}/ui {ROOT}/ui/xmb_fb.c -o {ui_bin}"
    )

    # 2. Build /system staging directory (for ANDROID partition, /dev/mmcblk0p5, 800 MiB max)
    if os.path.exists(STAGE_SYS): shutil.rmtree(STAGE_SYS)
    for d in ["bin", "etc", "lib/firmware", "lib/modules", "share/games", "share/themes", "share/sounds"]:
        os.makedirs(os.path.join(STAGE_SYS, d), exist_ok=True)

    shutil.copy2(ui_bin, os.path.join(STAGE_SYS, "bin/psp_ui"))
    install_md1_firmware()
    install_ppsspp()
    # Linux firmware_class searches /lib/firmware after /system is mounted.
    md1_link = os.path.join(INITRAMFS, "lib/firmware/modem_1_wg_n.img")
    md1_target = "/system/lib/firmware/modem_1_wg_n.img"
    if not os.path.lexists(md1_link):
        os.symlink(md1_target, md1_link)
    elif not os.path.islink(md1_link) or os.readlink(md1_link) != md1_target:
        raise ValueError("Percorso initramfs MD1 occupato")
    wlan_ko = os.path.join(ROOT, "drivers/mt6592-wlan-618/wlan_mt.ko")
    if os.path.exists(wlan_ko):
        shutil.copy2(wlan_ko, os.path.join(STAGE_SYS, "lib/modules/wlan_mt.ko"))
    for fw in ["WIFI_RAM_CODE", "WMT_SOC.cfg"]:
        src = os.path.join(ROOT, "work/much-system/etc/firmware", fw)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(STAGE_SYS, "lib/firmware", fw))
    pong = os.path.join(INITRAMFS, "PSP/GAME/PONG78.PBPX")
    if os.path.exists(pong):
        shutil.copy2(pong, os.path.join(STAGE_SYS, "share/games/PONG78.PBPX"))
    with open(os.path.join(STAGE_SYS, "etc/os-release"), "w") as f:
        f.write('NAME="PSP Phone OS"\nVERSION="1.0 (Linux 6.18.37)"\nDEVICE="MUCH Snail 78P01"\n')

    sys_img = os.path.join(RELEASE, "system-pspphone.img")
    if os.path.exists(sys_img): os.remove(sys_img)
    used = int(subprocess.check_output(["du", "-s", "-B1M", STAGE_SYS]).split()[0])
    size_mb = max(32, used * 5 // 4 + 16)  # ext4 overhead + room
    if size_mb > 800:
        raise ValueError(f"/system troppo grande: {size_mb} MiB > 800 MiB")
    run(f"truncate -s {size_mb}M {sys_img} && /usr/sbin/mkfs.ext4 -q -F -L PSP_SYSTEM -d {STAGE_SYS} {sys_img}")

    # 3. Build /persist staging directory (for APP partition, /dev/mmcblk0p6, 200 MiB max)
    if os.path.exists(STAGE_PER): shutil.rmtree(STAGE_PER)
    for d in ["contacts", "apps/whatsapp", "apps/telegram", "apps/ppsspp/PSP/SYSTEM", "wifi"]:
        os.makedirs(os.path.join(STAGE_PER, d), exist_ok=True)
    # PPSSPP controls.ini / settings are rewritten by ui/game_session.h at every launch.
    with open(os.path.join(STAGE_PER, "README.txt"), "w") as f:
        f.write("PSP Phone OS persistent data partition (/persist -> mmcblk0p6)\n")

    per_img = os.path.join(RELEASE, "persist-pspphone.img")
    if os.path.exists(per_img): os.remove(per_img)
    run(f"truncate -s 16M {per_img} && /usr/sbin/mkfs.ext4 -q -F -L PSP_PERSIST -d {STAGE_PER} {per_img}")

    # 4. Build boot-pspphone.img (for BOOTIMG, 10 MiB max)
    cpio = subprocess.check_output(f"cd {INITRAMFS} && find . | sort | cpio -o -H newc --quiet", shell=True)
    ramdisk_gz = gzip.compress(cpio, compresslevel=9)
    ramdisk_mtk = mtk_hdr("ROOTFS", len(ramdisk_gz)) + ramdisk_gz

    with open(os.path.join(ROOT, "kernel/build-6.18/zImage-dtb"), "rb") as f:
        zimg = f.read()
    kernel_mtk = mtk_hdr("KERNEL", len(zimg)) + zimg

    pgsz = 2048
    hdr = bytearray(pgsz)
    struct.pack_into("<8sIIIIIIII", hdr, 0,
        b"ANDROID!",
        len(kernel_mtk), 0x10008000,
        len(ramdisk_mtk), 0x11000000,
        0, 0x10f00000,
        0x10000100, pgsz
    )
    boot_bytes = bytes(hdr) + pad(kernel_mtk, pgsz) + pad(ramdisk_mtk, pgsz)
    boot_img = os.path.join(RELEASE, "boot-pspphone.img")
    with open(boot_img, "wb") as f:
        f.write(boot_bytes)
    # Keep work/boot-linux618-test.img synced
    shutil.copy2(boot_img, os.path.join(ROOT, "work/boot-linux618-test.img"))

    for label, part, path in [
        ("BOOTIMG", "10 MiB max", boot_img),
        ("ANDROID", "800 MiB max", sys_img),
        ("APP",     "200 MiB max", per_img),
    ]:
        print(f"  {label:8s} ({part:11s}) -> {path} ({os.path.getsize(path)} bytes) SHA256={sha256(path)[:16]}...")

if __name__ == "__main__":
    main()
