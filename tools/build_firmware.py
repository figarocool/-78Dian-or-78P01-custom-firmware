#!/usr/bin/env python3
"""
build_firmware.py - Multi-partition builder for PSP Phone OS (MUCH Snail 78P01)

Generates clean, ready-to-flash images in release/:
  - boot-pspphone.img    -> flash to BOOTIMG  (10 MiB slot: Linux 6.18.37 + initramfs)
  - system-pspphone.img  -> flash to ANDROID  (800 MiB slot: /system ext4 OS rootfs)
  - persist-pspphone.img -> flash to APP      (200 MiB slot: /persist ext4 settings/apps)
  - usrdata-pspphone.img -> flash to USRDATA  (13.5 GB memory stick, FAT32, sparse)

User data stays untouched on USRDATA (13.5 GiB, /mnt/internal) & MicroSD (/mnt/sdcard).
"""
import tempfile
import os
import tarfile, sys, struct, shutil, subprocess, gzip, hashlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RELEASE = os.path.join(ROOT, "release")
STAGE_SYS = os.path.join(ROOT, "work/stage-system")
# Mesa rebuilt for the phone (emu/build.sh: NEON, lima fixes in
# emu/patches/mesa-78p01.patch). Wins over the Alpine copy in the sysroot.
MESA_LIB = os.path.join(ROOT, "emu/mesa/install/usr/lib")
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

def rebuild_appended_dtb():
    """Compile the 78P01 DTB and replace the stale appended DTB in zImage-dtb.

    The kernel build tree's zImage-dtb can predate edits to our out-of-tree DTS.
    Rebuild it on every firmware build so enabled I2C controllers and other
    board changes actually reach BOOTIMG.
    """
    kernel_src = os.path.join(ROOT, "kernel/src-6.18")
    kernel_out = os.path.join(ROOT, "kernel/build-6.18")
    dts = os.path.join(ROOT, "kernel/device-tree/mt6592-much-78p01.dts")
    dtb = os.path.join(kernel_out, "mt6592-much-78p01.dtb")
    zimage_dtb = os.path.join(kernel_out, "zImage-dtb")
    dtc = os.path.join(kernel_out, "scripts/dtc/dtc")
    if not all(os.path.isfile(p) for p in (dts, dtb, zimage_dtb, dtc)):
        raise ValueError("Kernel zImage-dtb, dtc o DTS 78P01 mancante")

    with tempfile.TemporaryDirectory(prefix="78p01-dtb-") as temp:
        preprocessed = os.path.join(temp, "mt6592-much-78p01.pp.dts")
        with open(preprocessed, "wb") as out:
            subprocess.run([
                "cpp", "-nostdinc",
                "-I" + os.path.join(kernel_src, "include"),
                "-I" + os.path.join(kernel_src, "arch/arm/boot/dts"),
                "-I" + os.path.join(kernel_src, "arch/arm/boot/dts/mediatek"),
                "-I" + os.path.join(kernel_src, "arch/arm/boot/dts/include"),
                "-undef", "-D__DTS__", "-x", "assembler-with-cpp", dts,
            ], stdout=out, check=True)
        subprocess.run([dtc, "-I", "dts", "-O", "dtb", "-o", dtb, preprocessed], check=True)

    with open(zimage_dtb, "rb") as f:
        image = f.read()
    marker = b"\xd0\x0d\xfe\xed"
    offset = image.rfind(marker)
    if offset <= 0 or len(image) - offset < 8:
        raise ValueError("DTB appeso a zImage-dtb non trovato")
    old_size = struct.unpack_from(">I", image, offset + 4)[0]
    if old_size < 40 or offset + old_size > len(image) or image[offset + old_size:].strip(b"\0"):
        raise ValueError("DTB appeso a zImage-dtb non valido")
    with open(dtb, "rb") as f:
        new_dtb = f.read()
    with open(zimage_dtb, "wb") as f:
        f.write(image[:offset])
        f.write(new_dtb)
    print(f"Rebuilt 78P01 DTB ({len(new_dtb)} bytes); I2C1/I2C2 enabled")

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
ANDROID_NDK = os.environ.get("ANDROID_NDK_ROOT", "/home/stefano/Android/Sdk/ndk/28.2.13676358")
ANDROID_NDK_BIN = os.path.join(ANDROID_NDK, "toolchains/llvm/prebuilt/linux-x86_64/bin")
ANDROID_NDK_SYSROOT = os.path.join(ANDROID_NDK, "toolchains/llvm/prebuilt/linux-x86_64/sysroot")


def elf_needed(path):
    out = subprocess.run([READELF, "-d", path], capture_output=True, text=True, check=True).stdout
    return [l.split("[", 1)[1].split("]", 1)[0] for l in out.splitlines() if "(NEEDED)" in l]


def install_mtk_gps():
    """Install the stock MTK GPS HAL/MNL under its Bionic linker and start
    it from the XMB through the init-compatible mnld socket supervisor."""
    stock = os.path.join(ROOT, "work/much-system")
    os.makedirs(os.path.join(STAGE_SYS, "lib/hw"), exist_ok=True)
    os.makedirs(os.path.join(STAGE_SYS, "xbin"), exist_ok=True)
    shutil.copy2(os.path.join(stock, "bin/linker"), os.path.join(STAGE_SYS, "bin/linker"))

    for src, dst in [
        ("xbin/mnld", "xbin/mnld"),
        ("xbin/libmnlp_mt6592", "xbin/libmnlp_mt6592"),
        ("lib/hw/gps.default.so", "lib/hw/gps.default.so"),
    ]:
        shutil.copy2(os.path.join(stock, src), os.path.join(STAGE_SYS, dst))

    pending = [
        os.path.join(STAGE_SYS, "xbin/mnld"),
        os.path.join(STAGE_SYS, "xbin/libmnlp_mt6592"),
        os.path.join(STAGE_SYS, "lib/hw/gps.default.so"),
    ]
    seen = set()
    while pending:
        elf = pending.pop()
        for soname in elf_needed(elf):
            if soname in seen:
                continue
            seen.add(soname)
            dest = os.path.join(STAGE_SYS, "lib", soname)
            if os.path.exists(dest):
                continue
            src = os.path.join(stock, "lib", soname)
            if not os.path.isfile(src):
                raise ValueError(f"Libreria Bionic GPS mancante nel firmware stock: {soname}")
            shutil.copy2(src, dest)
            pending.append(dest)

    for name in ("gps.conf", "agps_profiles_conf.xml"):
        src = os.path.join(stock, "etc", name)
        if os.path.isfile(src):
            shutil.copy2(src, os.path.join(STAGE_SYS, "etc", name))

    runner_src = os.path.join(ROOT, "tools/gps_hal_runner.c")
    runner_dst = os.path.join(STAGE_SYS, "bin/gps_hal_runner")
    clang = os.path.join(ANDROID_NDK_BIN, "armv7a-linux-androideabi22-clang")
    if not os.path.isfile(clang):
        raise ValueError(f"Android NDK clang mancante: {clang}")
    subprocess.run([
        clang, "-mcpu=cortex-a7", "-O2",
        "-fPIE", "-pie", runner_src, "-ldl", "-pthread", "-o", runner_dst,
    ], check=True)

    # LD_PRELOAD shim: answers init.svc.mnld for the HAL (no Android property
    # service here) and routes MediaTek xlog to stderr when PSP_GPS_XLOG=1.
    subprocess.run([
        clang, "-mcpu=cortex-a7", "-O2", "-fPIC", "-shared", "-nostdlib++",
        os.path.join(ROOT, "tools/gps_props_preload.c"),
        "-o", os.path.join(STAGE_SYS, "lib/libpsp_gpsprops.so"),
    ], check=True)

    mnld_src = os.path.join(ROOT, "tools/gps_mnld_socket.c")
    mnld_dst = os.path.join(STAGE_SYS, "bin/gps_mnld_socket")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -static "
        f"-fuse-ld=/usr/lib/llvm-15/bin/ld.lld {mnld_src} -o {mnld_dst}"
    )
    script_src = os.path.join(ROOT, "tools/gps_start.sh")
    script_dst = os.path.join(STAGE_SYS, "bin/gps_start.sh")
    shutil.copy2(script_src, script_dst)
    os.chmod(script_dst, 0o755)

    # The stock MTK mnld expects these sysfs controls, and the stock GPS HAL
    # opens /dev/gps. gps_start.sh aliases that node to the 78P01 driver's
    # /dev/stpgps character device before launching mnld and the HAL runner.
    module_dir = os.path.join(ROOT, "drivers/mt6592-gps-compat")
    kernel_src = os.path.join(ROOT, "kernel/src-6.18")
    kernel_out = os.path.join(ROOT, "kernel/build-6.18")
    subprocess.run([
        "make", "-C", kernel_src, f"O={kernel_out}", f"M={module_dir}",
        "ARCH=arm", "LLVM=/usr/lib/llvm-18/bin/",
        "LD=/usr/bin/ld.lld-15", "HOSTLD=/usr/bin/ld.lld-15", "modules",
    ], check=True)
    module_dst = os.path.join(STAGE_SYS, "lib/modules/mt6592_gps_compat.ko")
    shutil.copy2(os.path.join(module_dir, "mt6592_gps_compat.ko"), module_dst)


def install_mtk_camera():
    """Build the camera driver as a module so it can be updated over USB."""
    kernel_src = os.path.join(ROOT, "kernel/src-6.18")
    kernel_out = os.path.join(ROOT, "kernel/build-6.18")
    module_dir = os.path.join(kernel_src, "drivers/misc")
    subprocess.run([
        "make", "-C", kernel_src, f"O={kernel_out}", f"M={module_dir}",
        "ARCH=arm", "LLVM=/usr/lib/llvm-18/bin/",
        "LD=/usr/bin/ld.lld-15", "HOSTLD=/usr/bin/ld.lld-15", "modules",
    ], check=True)
    module_dst = os.path.join(STAGE_SYS, "lib/modules/mt6592_cam.ko")
    shutil.copy2(os.path.join(module_dir, "mt6592_cam.ko"), module_dst)
    # CCCI/MD1 is a module too: firmware, daemon and modem driver can now be
    # refreshed together from the driver update package without a kernel flash.
    md1_dst = os.path.join(STAGE_SYS, "lib/modules/mt6592_md1.ko")
    shutil.copy2(os.path.join(module_dir, "mt6592_md1.ko"), md1_dst)
    # VDEC/M4U/SMI hardware video decoder: out-of-tree module, not loaded at
    # boot; whoever needs /dev/Vcodec inserts it on demand.
    vcodec_dir = os.path.join(ROOT, "drivers/mt6592-vcodec")
    subprocess.run([
        "make", "-C", kernel_src, f"O={kernel_out}", f"M={vcodec_dir}",
        "ARCH=arm", "LLVM=/usr/lib/llvm-18/bin/",
        "LD=/usr/bin/ld.lld-15", "HOSTLD=/usr/bin/ld.lld-15", "modules",
    ], check=True)
    shutil.copy2(os.path.join(vcodec_dir, "mt6592_vcodec.ko"),
                 os.path.join(STAGE_SYS, "lib/modules/mt6592_vcodec.ko"))
    install_mtk_vdec()


def install_mtk_vdec():
    """Hardware video decoding for the player: the stock MTK libvcodecdrv
    (Bionic) driven by psp_vdec_helper, which the musl player starts with
    LD_LIBRARY_PATH=/system/lib/vdec:/system/lib. The decoder's libraries
    stay in lib/vdec so names like libz/libutils never shadow musl ones;
    Bionic core libraries already installed for the GPS are shared."""
    import filecmp
    stock = os.path.join(ROOT, "work/much-system")
    vdec_lib = os.path.join(STAGE_SYS, "lib/vdec")
    os.makedirs(vdec_lib, exist_ok=True)
    if not os.path.isfile(os.path.join(STAGE_SYS, "bin/linker")):
        shutil.copy2(os.path.join(stock, "bin/linker"), os.path.join(STAGE_SYS, "bin/linker"))
    pending = ["libvcodecdrv.so", "libvcodec_utility.so"]   # dlopen()ed by the helper
    seen = set()
    while pending:
        soname = pending.pop()
        if soname in seen:
            continue
        seen.add(soname)
        src = os.path.join(stock, "lib", soname)
        if not os.path.isfile(src):
            raise ValueError(f"Libreria Bionic VDEC mancante nel firmware stock: {soname}")
        shared = os.path.join(STAGE_SYS, "lib", soname)
        if not (os.path.isfile(shared) and filecmp.cmp(src, shared, shallow=False)):
            shutil.copy2(src, os.path.join(vdec_lib, soname))
        pending.extend(elf_needed(src))
    clang = os.path.join(ANDROID_NDK_BIN, "armv7a-linux-androideabi22-clang")
    if not os.path.isfile(clang):
        raise ValueError(f"Android NDK clang mancante: {clang}")
    subprocess.run([
        clang, "-mcpu=cortex-a7", "-mfpu=neon", "-O2", "-fPIE", "-pie",
        os.path.join(ROOT, "tools/psp_vdec_helper.c"), "-ldl",
        "-o", os.path.join(STAGE_SYS, "bin/psp_vdec_helper"),
    ], check=True)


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
        for d in (os.path.join(ROOT, "emu/sdl2-install/lib"), MESA_LIB, os.path.join(SYSROOT, "usr/lib"), os.path.join(SYSROOT, "lib")):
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
    # Bluetooth headphones: while an A2DP device is connected the firmware
    # writes /tmp/bt-audio.conf (mt6592_bt.h), which turns "default" into the
    # bluez-alsa PCM. A missing file is ignored (errors false).
    BT_AUDIO_HOOK = ("@hooks [\n\t{\n\t\tfunc load\n\t\tfiles [ \"/tmp/bt-audio.conf\" ]\n"
                     "\t\terrors false\n\t}\n]\n")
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
            "ctl.!default {\n\ttype hw\n\tcard 0\n}\n"
            + BT_AUDIO_HOOK)
    # Web browser: "default" is the bare AFE DL1 (44.1 kHz S16 stereo only), so
    # GStreamer resamples the page audio itself (YouTube is 48 kHz Opus). Through
    # "plug" the resampled period sizes break the AFE's 32-byte steps and
    # hw_params fails (silent video); dmix would avoid it but needs SysV IPC.
    with open(os.path.join(alsa, "pspphone-web.conf"), "w") as f:
        f.write(
            "# PSP Phone browser: card 0 device 0 without plug (see build_firmware.py)\n"
            "pcm.hw {\n\t@args [ CARD DEV SUBDEV ]\n"
            "\t@args.CARD { type string default \"0\" }\n"
            "\t@args.DEV { type integer default 0 }\n"
            "\t@args.SUBDEV { type integer default -1 }\n"
            "\ttype hw\n\tcard $CARD\n\tdevice $DEV\n\tsubdevice $SUBDEV\n}\n"
            "ctl.hw {\n\t@args [ CARD ]\n\t@args.CARD { type string default \"0\" }\n"
            "\ttype hw\n\tcard $CARD\n}\n"
            "pcm.!default {\n\ttype hw\n\tcard 0\n\tdevice 0\n}\n"
            "ctl.!default {\n\ttype hw\n\tcard 0\n}\n"
            + BT_AUDIO_HOOK)
    shutil.copy2(os.path.realpath(os.path.join(SYSROOT, "lib/ld-musl-armhf.so.1")),
                 os.path.join(lib, "ld-musl-armhf.so.1"))
    # Built-in PSP boot and gameboot WAV sounds
    snd_dst = os.path.join(STAGE_SYS, "share/pspphone")
    os.makedirs(snd_dst, exist_ok=True)
    for fn in ("boot.wav", "gameboot.wav"):
        src_wav = os.path.join(ROOT, "assets/sounds", fn)
        if os.path.exists(src_wav):
            shutil.copy2(src_wav, os.path.join(snd_dst, fn))
    install_ringtones(os.path.join(snd_dst, "ringtones"))
    install_speech_params(os.path.join(snd_dst, "speech"))
    install_apns(os.path.join(STAGE_SYS, "share/pspphone/apns.txt"))
    os.symlink("ld-musl-armhf.so.1", os.path.join(lib, "libc.musl-armv7.so.1"))
    link = os.path.join(INITRAMFS, "lib/ld-musl-armhf.so.1")
    os.makedirs(os.path.dirname(link), exist_ok=True)
    if os.path.lexists(link):
        os.remove(link)
    os.symlink("/system/lib/ld-musl-armhf.so.1", link)


# Modem speech enhancement parameters (NB 1444 bytes, WB 2416 bytes): the stock
# NVRAM defaults from libcustom_nvram.so, sent to MD1 by ui/modem_ctl.h at each
# modem boot as stock SpeechDriverLAD does. Extracted here, not stored in git.
SPEECH_PARAMS = [("speech_custom_default", 1444, "nb.bin"),
                 ("wb_speech_custom_default", 2416, "wb.bin")]


def install_apns(dst):
    """mccmnc -> internet APN for any SIM (ui/modem_ctl.h md_data_apn).
    Sources: tools/data/apns-conf.xml (LineageOS, with MVNO entries matched
    by SPN or IMSI), then the stock Android apns-conf.xml for networks the
    first one lacks. Line format: "<mccmnc> <apn>[ spn|imsi <value>]"."""
    import re
    lines, base_seen = [], set()
    for src in (os.path.join(ROOT, "tools/data/apns-conf.xml"),
                os.path.join(ROOT, "work/much-system/etc/apns-conf.xml")):
        if not os.path.isfile(src):
            print(f"APN: {src} assente")
            continue
        xml = open(src, encoding="utf-8", errors="replace").read()
        new_base = set()
        for body in re.findall(r"<apn\b(.*?)/?>", xml, re.S):
            a = dict(re.findall(r'(\w+)="([^"]*)"', body))
            types = [t.strip() for t in a.get("type", "default").split(",")]
            if not ("default" in types or "*" in types or not a.get("type")):
                continue
            key = a.get("mcc", "") + a.get("mnc", "")
            apn = a.get("apn", "").strip()
            if not key.isdigit() or not apn or " " in apn:
                continue
            mv, val = a.get("mvno_type", ""), a.get("mvno_match_data", "").strip()
            if mv in ("spn", "imsi") and val:
                lines.append(f"{key} {apn} {mv} {val}")
            elif not mv and key not in base_seen:
                new_base.add(key)
                lines.append(f"{key} {apn}")
                base_seen.add(key)
        base_seen |= new_base
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    # MVNO lines first so they win over the plain network entry
    lines.sort(key=lambda l: (l.count(" ") < 2,))
    with open(dst, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"APN: {len(lines)} voci ({len(base_seen)} reti)")


def install_speech_params(dst):
    lib = os.path.join(ROOT, "work/much-system/lib/libcustom_nvram.so")
    if not os.path.isfile(lib):
        raise ValueError("libcustom_nvram.so stock mancante: chiamate senza audio")
    data = open(lib, "rb").read()
    syms = subprocess.run(["readelf", "-Ws", "--dyn-syms", lib], check=True,
                          capture_output=True, text=True).stdout
    secs = subprocess.run(["readelf", "-WS", lib], check=True,
                          capture_output=True, text=True).stdout
    sections = []
    for line in secs.splitlines():
        f = line.replace("[ ", "[").split()
        if len(f) > 5 and f[0].startswith("[") and f[2] in ("PROGBITS", "NOBITS"):
            sections.append((int(f[3], 16), int(f[4], 16), int(f[5], 16)))
    os.makedirs(dst, exist_ok=True)
    for name, size, out in SPEECH_PARAMS:
        addr = None
        for line in syms.splitlines():
            f = line.split()
            if len(f) >= 8 and f[7] == name and int(f[2]) == size:
                addr = int(f[1], 16)
        if addr is None:
            raise ValueError(f"{name} ({size} byte) non trovato in libcustom_nvram.so")
        off = next(o + addr - va for va, o, sz in sections if va <= addr < va + sz)
        with open(os.path.join(dst, out), "wb") as f:
            f.write(data[off:off + size])
    print("Speech params: NB 1444 + WB 2416 byte da libcustom_nvram.so")


# Incoming-call ringtones for ui/ringer.h: stock Android ringtones of the phone,
# converted to the 44.1 kHz 16-bit mono WAV the UI player maps directly.
RINGTONES = [
    ("01_CrazyFish_DIY.mp3", "CRAZYFISH.WAV"),  # stock default (ro.config.ringtone)
    ("Ring_Classic_02.ogg", "RING_CLASSIC.WAV"),
    ("Ring_Digital_02.ogg", "RING_DIGITAL.WAV"),
    ("Ring_Synth_04.ogg", "RING_SYNTH.WAV"),
    ("Backroad.ogg", "BACKROAD.WAV"),
    ("CrayonRock.ogg", "CRAYON_ROCK.WAV"),
    ("Champagne_Edition.ogg", "CHAMPAGNE.WAV"),
]


def install_ringtones(dst):
    src_dir = os.path.join(ROOT, "work/much-system/media/audio/ringtones")
    os.makedirs(dst, exist_ok=True)
    for src, name in RINGTONES:
        src_path = os.path.join(src_dir, src)
        if not os.path.exists(src_path):
            print(f"suoneria mancante: {src_path}")
            continue
        # Long tracks are cut to 20 s with a fade, the ringer loops them.
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", src_path,
                        "-t", "20", "-af", "afade=t=out:st=19:d=1",
                        "-ar", "44100", "-ac", "1", "-c:a", "pcm_s16le",
                        os.path.join(dst, name)], check=True)
    install_z1010_ringtones(dst)


# Sony Ericsson Z1010 MIDI ringtones from the u32firmware project (the default
# ringtone there is sony_ericsson.mid). Its .mp3 tones are truncated stubs.
Z1010_RINGTONES_DIR = os.environ.get(
    "Z1010_RINGTONES", os.path.expanduser("~/Scrivania/sorgenti/u32firmware/z1010_assets/fs/ringtones"))
Z1010_RINGTONES = [("sony_ericsson.mid", "SONY_ERICSSON.WAV"),
                   ("celesta.mid", "CELESTA.WAV"),
                   ("greeting.mid", "GREETING.WAV")]
SOUNDFONT = "/usr/share/sounds/sf2/FluidR3_GM.sf2"


def install_z1010_ringtones(dst):
    if not shutil.which("fluidsynth") or not os.path.isfile(SOUNDFONT):
        print("fluidsynth/FluidR3_GM.sf2 assente: suonerie Z1010 saltate")
        return
    with tempfile.TemporaryDirectory(prefix="z1010-rt-") as tmp:
        for src, name in Z1010_RINGTONES:
            mid = os.path.join(Z1010_RINGTONES_DIR, src)
            if not os.path.isfile(mid):
                print(f"suoneria Z1010 mancante: {mid}")
                continue
            raw = os.path.join(tmp, name)
            subprocess.run(["fluidsynth", "-ni", "-g", "1.0", "-r", "44100", "-F", raw,
                            SOUNDFONT, mid], check=True, capture_output=True)
            # Normalised (MIDI renders are quiet), cut to 20 s, mono 44.1 kHz.
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", raw,
                            "-t", "20", "-af", "loudnorm=I=-9:TP=-1,afade=t=out:st=19:d=1",
                            "-ar", "44100", "-ac", "1", "-c:a", "pcm_s16le",
                            os.path.join(dst, name)], check=True)


def install_busybox():
    """Static busybox (Alpine busybox-static, armv7) in the initramfs for the
    USB serial debug shell: it works even when /system does not mount."""
    apk = os.path.join(ROOT, "qemu/tools/busybox.apk")
    bindir = os.path.join(INITRAMFS, "bin")
    os.makedirs(bindir, exist_ok=True)
    os.makedirs(os.path.join(INITRAMFS, "sbin"), exist_ok=True)
    with tarfile.open(apk, "r:gz") as t:
        data = t.extractfile("bin/busybox.static").read()
    target = os.path.join(bindir, "busybox")
    with open(target, "wb") as f:
        f.write(data)
    os.chmod(target, 0o755)
    applets = subprocess.check_output(["qemu-arm-static", target, "--list"], text=True).split()
    for name in applets:
        if name == "busybox" or "/" in name:
            continue
        link = os.path.join(bindir, name)
        if os.path.lexists(link):
            os.remove(link)
        os.symlink("busybox", link)


def install_webkit_browser():
    """Compile tools/psp_webkit.c and bundle Cage (Wayland kiosk) + WebKit2GTK 4.1
    (full HTML5, CSS3, JavaScript, WebGL, images) + fonts + GIO TLS."""
    bindir = os.path.join(STAGE_SYS, "bin")
    libdir = os.path.join(STAGE_SYS, "lib")
    libexec = os.path.join(STAGE_SYS, "libexec/webkit2gtk-4.1")
    os.makedirs(libexec, exist_ok=True)

    # 1. Compile psp_webkit
    env = os.environ.copy()
    env["PKG_CONFIG_SYSROOT_DIR"] = SYSROOT
    env["PKG_CONFIG_LIBDIR"] = f"{SYSROOT}/usr/lib/pkgconfig:{SYSROOT}/usr/share/pkgconfig"
    cflags = subprocess.check_output(["pkg-config", "--cflags", "webkit2gtk-4.1", "gtk+-3.0", "x11"], env=env, text=True).strip()
    libs = subprocess.check_output(["pkg-config", "--libs", "webkit2gtk-4.1", "gtk+-3.0", "x11"], env=env, text=True).strip()
    wk_bin = os.path.join(bindir, "psp_webkit")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"-no-pie {ROOT}/tools/psp_webkit.c {cflags} {libs} -o {wk_bin}"
    )
    subprocess.run([STRIP, "--strip-unneeded", wk_bin], check=True)

    if not os.path.isfile(os.path.join(SYSROOT, "usr/bin/Xvfb")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"), "xvfb"], check=True)
    if not os.path.isfile(os.path.join(SYSROOT, "usr/include/X11/extensions/XTest.h")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"), "libxtst-dev"], check=True)
    if not os.path.isfile(os.path.join(SYSROOT, "usr/bin/espeak-ng")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"), "espeak-ng"], check=True)
    maps_input = os.path.join(bindir, "psp_maps_input")
    run(f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"{ROOT}/tools/psp_maps_input.c -lXtst -lX11 -o {maps_input}")
    voice_data = "usr/share/espeak-ng-data"
    for rel in ("phondata", "phonindex", "phontab", "intonations", "it_dict", "lang/roa/it"):
        dst = os.path.join(STAGE_SYS, "share/espeak-ng-data", rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(os.path.join(SYSROOT, voice_data, rel), dst)
    # 2. Copy Xorg (fbdev + evdev for /dev/fb0), xkbcomp, WebKit helpers, GIO TLS, GdkPixbuf loaders
    todo, seen = elf_needed(wk_bin) + elf_needed(maps_input), set()
    bins = [
        ("usr/libexec/Xorg", os.path.join(STAGE_SYS, "libexec/Xorg")),
        ("usr/bin/espeak-ng", os.path.join(bindir, "espeak-ng")),
        ("usr/bin/xkbcomp", os.path.join(bindir, "xkbcomp")),
        ("usr/bin/Xvfb", os.path.join(bindir, "Xvfb")),   # tools/make_sysroot.py xvfb
    ]
    for h in ("WebKitWebProcess", "WebKitNetworkProcess", "WebKitGPUProcess"):
        bins.append((f"usr/libexec/webkit2gtk-4.1/{h}", os.path.join(libexec, h)))
    bins.append((
        "usr/lib/webkit2gtk-4.1/injected-bundle/libwebkit2gtkinjectedbundle.so",
        os.path.join(libdir, "webkit2gtk-4.1/injected-bundle/libwebkit2gtkinjectedbundle.so"),
    ))
    for rel, dst in bins:
        src = os.path.join(SYSROOT, rel)
        if os.path.exists(src):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            subprocess.run([STRIP, "--strip-unneeded", "-o", dst, src], check=True)
            todo += elf_needed(src)

    # WebKit discovers GStreamer plugins at runtime, so ELF dependencies
    # alone do not bring in the demuxers, software decoders or audio sink.
    gst_plugins = (
        "coreelements", "typefindfunctions", "playback", "app", "pbtypes", "mse",
        "adaptivedemux2", "dash", "hls", "soup", "matroska", "isomp4", "ogg",
        "videoparsersbad", "audioparsers", "libav", "vpx", "opus", "vorbis",
        "audioconvert", "audioresample", "videoconvertscale", "autodetect",
        "volume", "alsa",
        # file manager "imposta come suoneria" (psp_ringtone.sh)
        "wavenc", "wavparse", "id3demux", "flac",
    )
    gst_dir = "usr/lib/gstreamer-1.0"
    required = ("libgstlibav.so", "libgstmatroska.so", "libgstisomp4.so")
    if any(not os.path.isfile(os.path.join(SYSROOT, gst_dir, name)) for name in required):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"),
                        "gst-libav", "gst-plugins-good"], check=True)
    gst_files = [
        (f"{gst_dir}/libgst{name}.so", f"lib/gstreamer-1.0/libgst{name}.so")
        for name in gst_plugins
    ]
    gst_files.append(("usr/libexec/gstreamer-1.0/gst-plugin-scanner",
                      "libexec/gstreamer-1.0/gst-plugin-scanner"))
    gst_files.append(("usr/bin/gst-launch-1.0", "bin/gst-launch-1.0"))
    for rel, target in gst_files:
        src = os.path.join(SYSROOT, rel)
        if not os.path.isfile(src):
            print(f"  GStreamer: optional component unavailable: {rel}")
            continue
        dst = os.path.join(STAGE_SYS, target)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        subprocess.run([STRIP, "--strip-unneeded", "-o", dst, src], check=True)
        todo.extend(elf_needed(src))
    for name in required:
        if not os.path.isfile(os.path.join(libdir, "gstreamer-1.0", name)):
            raise ValueError(f"GStreamer: missing required media plugin {name}")
    # pspvdech264: H.264 on the MT6592 hardware decoder (tools/gst_pspvdec.c,
    # through psp_vdec_helper from install_mtk_vdec), ranked above avdec_h264
    if not os.path.isfile(os.path.join(SYSROOT, "usr/include/gstreamer-1.0/gst/video/gstvideodecoder.h")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"),
                        "gstreamer-dev", "gst-plugins-base-dev"], check=True)
    gst_cflags = subprocess.check_output(["pkg-config", "--cflags", "gstreamer-video-1.0"], env=env, text=True).strip()
    gst_libs = subprocess.check_output(["pkg-config", "--libs", "gstreamer-video-1.0"], env=env, text=True).strip()
    pspvdec = os.path.join(libdir, "gstreamer-1.0/libgstpspvdec.so")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -mfpu=neon -O2 -fPIC -shared "
        f"-fuse-ld=/usr/lib/llvm-15/bin/ld.lld {ROOT}/tools/gst_pspvdec.c {gst_cflags} {gst_libs} -o {pspvdec}"
    )
    subprocess.run([STRIP, "--strip-unneeded", pspvdec], check=True)

    # Xorg modules (fbdev + evdev + shadowfb)
    xmod_src = os.path.join(SYSROOT, "usr/lib/xorg/modules")
    xmod_dst = os.path.join(libdir, "xorg/modules")
    for rel in (
        "drivers/fbdev_drv.so",
        "input/evdev_drv.so",
        "libfbdevhw.so",
        "libshadow.so",
        "libshadowfb.so",
        "libwfb.so",
        "libexa.so",
    ):
        s = os.path.join(xmod_src, rel)
        if os.path.exists(s):
            d = os.path.join(xmod_dst, rel)
            os.makedirs(os.path.dirname(d), exist_ok=True)
            subprocess.run([STRIP, "--strip-unneeded", "-o", d, s], check=True)
            todo += elf_needed(s)

    # GIO TLS module (HTTPS for WebKitGTK)
    gio_dst = os.path.join(libdir, "gio/modules")
    os.makedirs(gio_dst, exist_ok=True)
    gio_tls = os.path.join(SYSROOT, "usr/lib/gio/modules/libgiognutls.so")
    if os.path.exists(gio_tls):
        dst = os.path.join(gio_dst, "libgiognutls.so")
        subprocess.run([STRIP, "--strip-unneeded", "-o", dst, gio_tls], check=True)
        todo += elf_needed(gio_tls)

    # GdkPixbuf image loaders
    pix_src = os.path.join(SYSROOT, "usr/lib/gdk-pixbuf-2.0/2.10.0")
    pix_dst = os.path.join(libdir, "gdk-pixbuf-2.0/2.10.0")
    if os.path.exists(pix_src):
        os.makedirs(os.path.join(pix_dst, "loaders"), exist_ok=True)
        for fn in os.listdir(os.path.join(pix_src, "loaders")):
            if fn.endswith(".so"):
                s = os.path.join(pix_src, "loaders", fn)
                d = os.path.join(pix_dst, "loaders", fn)
                subprocess.run([STRIP, "--strip-unneeded", "-o", d, s], check=True)
                todo += elf_needed(s)
        # Alpine creates this cache at package installation. Our sysroot only
        # extracts the archives, so query the ARM loaders before relocating them.
        modules = sorted(os.path.join(pix_src, "loaders", fn)
                         for fn in os.listdir(os.path.join(pix_src, "loaders")) if fn.endswith(".so"))
        cache = subprocess.check_output([
            "qemu-arm", "-L", SYSROOT, "-E", f"LD_LIBRARY_PATH={SYSROOT}/usr/lib:{SYSROOT}/lib",
            os.path.join(SYSROOT, "usr/bin/gdk-pixbuf-query-loaders"), *modules
        ], text=True)
        if "libpixbufloader_svg.so" not in cache:
            raise RuntimeError("GdkPixbuf: manca il loader SVG per le icone di Navit")
        with open(os.path.join(pix_dst, "loaders.cache"), "w") as out:
            out.write(cache.replace(pix_src, "/system/lib/gdk-pixbuf-2.0/2.10.0"))

    # GdkPixbuf uses shared-mime-info to choose the SVG loader, including for
    # Navit assets. Alpine normally generates mime.cache in a post-install hook.
    with tempfile.TemporaryDirectory() as mime_dir:
        shutil.copytree(os.path.join(SYSROOT, "usr/share/mime/packages"), os.path.join(mime_dir, "packages"))
        subprocess.run(["update-mime-database", mime_dir], check=True)
        dst = os.path.join(STAGE_SYS, "share/mime")
        os.makedirs(dst, exist_ok=True)
        shutil.copy2(os.path.join(mime_dir, "mime.cache"), dst)

    # Resolve all shared libraries recursively
    while todo:
        name = todo.pop()
        if name in seen or name.startswith("libc.musl") or name.startswith("ld-musl"):
            continue
        seen.add(name)
        dst = os.path.join(libdir, name)
        if os.path.exists(dst):
            continue
        for d in (MESA_LIB, os.path.join(SYSROOT, "usr/lib"), os.path.join(SYSROOT, "lib")):
            src = next((os.path.join(root, name) for root, _, files in os.walk(d) if name in files), None)
            if src:
                real = os.path.realpath(src)
                subprocess.run([STRIP, "--strip-unneeded", "-o", dst, real], check=True)
                todo += elf_needed(real)
                break

    # Fonts (DejaVu) + ICU data (icudt76l.dat, required by WebKit TextBreakIterator!) + XKB + schemas
    for src_rel, dst_rel in (
        ("usr/share/fonts/dejavu", "share/fonts/dejavu"),
        ("usr/share/icu", "share/icu"),
        ("usr/share/X11/xkb", "share/X11/xkb"),
        ("usr/share/glib-2.0/schemas", "share/glib-2.0/schemas"),
    ):
        s = os.path.join(SYSROOT, src_rel)
        d = os.path.join(STAGE_SYS, dst_rel)
        if os.path.exists(s):
            if os.path.exists(d): shutil.rmtree(d)
            shutil.copytree(s, d)

    os.makedirs(os.path.join(STAGE_SYS, "etc/fonts"), exist_ok=True)
    with open(os.path.join(STAGE_SYS, "etc/fonts/fonts.conf"), "w") as f:
        f.write(
            '<?xml version="1.0"?>\n'
            '<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">\n'
            '<fontconfig>\n'
            '  <dir>/system/share/fonts</dir>\n'
            '  <cachedir>/tmp/fc-cache</cachedir>\n'
            '</fontconfig>\n'
        )

    # Any audio file -> ringtone WAV (44.1 kHz mono, 60 s max)
    with open(os.path.join(bindir, "psp_ringtone.sh"), "w") as f:
        f.write(
            "#!/bin/sh\n"
            "# psp_ringtone.sh <audio file> <out.wav>  (UI file manager)\n"
            "export LD_LIBRARY_PATH=/system/lib\n"
            "export GST_PLUGIN_SYSTEM_PATH_1_0=/system/lib/gstreamer-1.0\n"
            "export GST_PLUGIN_SCANNER=/system/libexec/gstreamer-1.0/gst-plugin-scanner\n"
            "export GST_REGISTRY=/tmp/gst-registry-armv7.bin\n"
            "TMP=\"$2.tmp\"\n"
            "rm -f \"$TMP\"\n"
            "timeout 55 /system/bin/gst-launch-1.0 -q filesrc location=\"$1\" ! decodebin ! audioconvert ! "
            "audioresample ! audio/x-raw,format=S16LE,rate=44100,channels=1 ! "
            "wavenc ! filesink location=\"$TMP\" >/tmp/ringtone.log 2>&1\n"
            "# a WAV header + at least 0.5 s of sound\n"
            "[ \"$(wc -c < \"$TMP\" 2>/dev/null || echo 0)\" -gt 44144 ] || { rm -f \"$TMP\"; exit 1; }\n"
            "# keep the first 60 s (44 header + 60 * 88200 bytes); fix the sizes in the header\n"
            "MAX=5292044\n"
            "SIZE=$(wc -c < \"$TMP\")\n"
            "if [ \"$SIZE\" -gt $MAX ]; then\n"
            "  head -c $MAX \"$TMP\" > \"$TMP.cut\" && mv \"$TMP.cut\" \"$TMP\"\n"
            "fi\n"
            "mv \"$TMP\" \"$2\" && sync\n"
        )
    os.chmod(os.path.join(bindir, "psp_ringtone.sh"), 0o755)

    # Launcher script for Xorg (fbdev /dev/fb0) + WebKitGTK 4.1 (rot=1 -> landscape 90 deg)
    sh_path = os.path.join(bindir, "psp_webkit_launch.sh")
    with open(sh_path, "w") as f:
        f.write(
            "#!/bin/sh\n"
            "URL=\"$1\"\n"
            "ROT=\"$2\"\n"
            "APP=\"$3\"\n"
            "exec >/tmp/browser.log 2>&1\n"
            "mkdir -p /dev/shm /tmp/xdg /tmp/fc-cache /tmp/.X11-unix /persist/apps/browser/data /persist/apps/browser/cache /usr/bin /usr/lib /usr/share /etc/ssl/certs\n"
            "chmod 1777 /dev/shm /tmp/.X11-unix\n"
            "chmod 700 /tmp/xdg\n"
            "if [ ! -s /etc/resolv.conf ]; then printf 'nameserver 1.1.1.1\\nnameserver 8.8.8.8\\n' > /etc/resolv.conf; fi\n"
            "ln -sfn /system/libexec /usr/libexec\n"
            "ln -sfn /system/lib/webkit2gtk-4.1 /usr/lib/webkit2gtk-4.1\n"
            "ln -sfn /system/share/icu /usr/share/icu\n"
            "ln -sfn /system/bin/xkbcomp /usr/bin/xkbcomp\n"
            "ln -sfn /system/etc/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt\n"
            "ln -sfn /system/etc/ca-certificates.crt /etc/ssl/cert.pem\n"
            "export ICU_DATA=/system/share/icu/76.1\n"
            "export XDG_RUNTIME_DIR=/tmp/xdg\n"
            "export LD_LIBRARY_PATH=/system/lib\n"
            "export GST_PLUGIN_SYSTEM_PATH_1_0=/system/lib/gstreamer-1.0\n"
            "export GST_PLUGIN_SCANNER=/system/libexec/gstreamer-1.0/gst-plugin-scanner\n"
            "export GST_REGISTRY=/tmp/gst-registry-armv7.bin\n"
            # alsa-lib has no config in /usr/share: without this, web pages
            # (video, audio) find no output and play silently.
            "export ALSA_CONFIG_PATH=/system/share/alsa/pspphone-web.conf\n"
            "export GDK_BACKEND=x11\n"
            "export EGL_PLATFORM=surfaceless\n"
            "export LIBGL_DRIVERS_PATH=/system/lib/dri\n"
            "export GBM_BACKENDS_PATH=/system/lib/gbm\n"
            "export MESA_SHADER_CACHE_DIR=/persist/apps/ppsspp/shader-cache\n"
            "export DISPLAY=:0\n"
            "export GIO_EXTRA_MODULES=/system/lib/gio/modules\n"
            "export GIO_USE_TLS=gnutls\n"
            "export GDK_PIXBUF_MODULE_FILE=/system/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache\n"
            "export FONTCONFIG_FILE=/system/etc/fonts/fonts.conf\n"
            "export XDG_DATA_DIRS=/system/share:/usr/share\n"
            "export NAVIT_LIBDIR=/system/lib/navit\n"
            "export NAVIT_SHAREDIR=/system/share/navit\n"
            "export NAVIT_USER_DATADIR=/persist/apps/navit\n"
            "export GSETTINGS_SCHEMA_DIR=/system/share/glib-2.0/schemas\n"
            "export WEBKIT_EXEC_PATH=/system/libexec/webkit2gtk-4.1\n"
            "export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1\n"
            "if [ -r /dev/dri/renderD128 ] && [ -w /dev/dri/renderD128 ] && [ \"$APP\" != maps ]; then\n"
            "  export PSP_WEBKIT_GL=1\n"
            "else\n"
            "  export GDK_GL=disable WEBKIT_DISABLE_DMABUF_RENDERER=1 WEBKIT_SKIA_ENABLE_CPU_RENDERING=1\n"
            "fi\n"
            # JavaScriptCore JIT: ~4.6x faster scripts than the interpreter on
            # the Cortex-A7 (measured 2026-12-07, news sites run stable).
            "export JSC_useJIT=1\n"
            # Browser inside the phone UI: WebKit draws on a virtual X screen
            # (Xvfb, memory-mapped in /dev/shm) that the UI copies into its view.
            "if [ \"$APP\" = embed ] || [ \"$APP\" = maps ]; then\n"
            "  H=\"${4:-952}\"\n"
            "  W=\"${5:-720}\"\n"
            "  rm -f /tmp/.X1-lock /tmp/.X11-unix/X1 /dev/shm/Xvfb_screen0 /tmp/psp_web.st\n"
            "  /system/bin/Xvfb :1 -screen 0 ${W}x${H}x24 -fbdir /dev/shm -fp built-ins "
            "-xkbdir /system/share/X11/xkb -nolisten tcp -noreset -dpi 192 &\n"
            "  XPID=$!\n"
            "  trap 'kill $XPID 2>/dev/null; exit 0' TERM INT\n"
            "  i=0\n"
            "  while [ ! -S /tmp/.X11-unix/X1 ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done\n"
            "  if [ \"$APP\" = maps ]; then\n"
            "    export DISPLAY=:1 LANG=it_IT.UTF-8 LANGUAGE=it NAVIT_LOCALEDIR=/system/share/locale\n"
            "    export ESPEAK_DATA_PATH=/system/share/espeak-ng-data ALSA_CONFIG_PATH=/system/share/alsa/pspphone.conf\n"
            "    mkdir -p /persist/apps/navit /mnt/internal/MAPS /mnt/sdcard/MAPS\n"
            "    rm -f /tmp/psp_web.cmd /tmp/psp-map-nmea\n"
            "    mkfifo -m 600 /tmp/psp_web.cmd /tmp/psp-map-nmea || exit 1\n"
            "    exec 3<>/tmp/psp_web.cmd 4<>/tmp/psp-map-nmea\n"
            "    /system/bin/psp_maps_input <&3 &\n"
            "    INPUT_PID=$!\n"
            "    [ -e /persist/apps/navit/navit_layout_car.xml ] || cp /system/share/navit/navit_layout_car.xml /persist/apps/navit/navit_layout_car.xml\n"
            "    /system/bin/psp_maps_config /system/share/navit/psp_navit.xml.template /tmp/navit.xml /mnt/internal/MAPS /mnt/sdcard/MAPS &&\n"
            "      /system/bin/navit -c /tmp/navit.xml\n"
            "    kill $INPUT_PID 2>/dev/null\n"
            "  else\n"
            "    DISPLAY=:1 GDK_SCALE=2 /system/bin/psp_webkit --embed \"$URL\"\n"
            "  fi\n"
            "  kill $XPID 2>/dev/null\n"
            "  wait $XPID 2>/dev/null\n"
            "  exit 0\n"
            "fi\n"
            "EVDEV=\"\"\n"
            "for d in /sys/class/input/event*; do\n"
            "  if grep -q 'FT5336' \"$d/device/name\" 2>/dev/null; then\n"
            "    EVDEV=\"/dev/input/$(basename \"$d\")\"\n"
            "    break\n"
            "  fi\n"
            "done\n"
            "ROT_OPT=\"\"\n"
            "TOUCH_ROT=\"\"\n"
            "if [ \"$ROT\" = \"1\" ]; then\n"
            "  ROT_OPT='Option \"Rotate\" \"CW\"'\n"
            "  TOUCH_ROT='Option \"SwapAxes\" \"true\"\n  Option \"InvertY\" \"true\"'\n"
            "fi\n"
            "cat > /tmp/xorg.conf <<EOF\n"
            "Section \"ServerFlags\"\n"
            "  Option \"AutoAddDevices\" \"false\"\n"
            "  Option \"DontVTSwitch\" \"true\"\n"
            "  Option \"BlankTime\" \"0\"\n"
            "  Option \"StandbyTime\" \"0\"\n"
            "  Option \"SuspendTime\" \"0\"\n"
            "  Option \"OffTime\" \"0\"\n"
            "EndSection\n"
            "Section \"Device\"\n"
            "  Identifier \"FBDev\"\n"
            "  Driver \"fbdev\"\n"
            "  Option \"fbdev\" \"/dev/fb0\"\n"
            "  Option \"ShadowFB\" \"true\"\n"
            "  $ROT_OPT\n"
            "EndSection\n"
            "Section \"Screen\"\n"
            "  Identifier \"Screen0\"\n"
            "  Device \"FBDev\"\n"
            "  DefaultDepth 16\n"
            "EndSection\n"
            "EOF\n"
            "if [ -n \"$EVDEV\" ]; then\n"
            "cat >> /tmp/xorg.conf <<EOF\n"
            "Section \"InputDevice\"\n"
            "  Identifier \"Touch0\"\n"
            "  Driver \"evdev\"\n"
            "  Option \"Device\" \"$EVDEV\"\n"
            "  Option \"CorePointer\" \"true\"\n"
            "  $TOUCH_ROT\n"
            "EndSection\n"
            "Section \"ServerLayout\"\n"
            "  Identifier \"Layout0\"\n"
            "  Screen \"Screen0\"\n"
            "  InputDevice \"Touch0\" \"CorePointer\"\n"
            "EndSection\n"
            "EOF\n"
            "fi\n"
            "rm -f /tmp/.X0-lock /tmp/.X11-unix/X0\n"
            "/system/libexec/Xorg :0 -config /tmp/xorg.conf -modulepath /system/lib/xorg/modules "
            "-logfile /tmp/xorg.log -fp built-ins -xkbdir /system/share/X11/xkb "
            "-noreset -nolisten tcp -novtswitch -sharevts vt1 &\n"
            "XPID=$!\n"
            "trap 'kill $XPID 2>/dev/null; exit 0' TERM INT\n"
            "i=0\n"
            "while [ ! -S /tmp/.X11-unix/X0 ] && [ $i -lt 50 ]; do\n"
            "  sleep 0.1\n"
            "  i=$((i + 1))\n"
            "done\n"
            "  /system/bin/psp_webkit \"$URL\"\n"
            "kill $XPID 2>/dev/null\n"
            "wait $XPID 2>/dev/null\n"
        )
    os.chmod(sh_path, 0o755)


def install_wifi_tools():
    """iw + wpa_supplicant (Alpine armv7, in the sysroot via
    tools/make_sysroot.py iw wpa_supplicant) and their shared libraries."""
    bindir = os.path.join(STAGE_SYS, "bin")
    lib = os.path.join(STAGE_SYS, "lib")
    todo = []
    for rel in ("usr/sbin/iw", "sbin/wpa_supplicant", "sbin/wpa_cli",
                "usr/sbin/dropbear", "usr/bin/scp", "bin/busybox-extras",
                "usr/bin/curl",
                "usr/bin/bluetoothctl", "usr/bin/hciconfig", "usr/bin/hcitool",
                "usr/lib/bluetooth/bluetoothd", "usr/lib/bluetooth/obexd",
                "usr/bin/dbus-daemon", "usr/bin/bluealsa", "usr/bin/bluealsa-cli"):
        src = os.path.join(SYSROOT, rel)
        if not os.path.exists(src):
            raise ValueError("Manca " + rel + ": python3 tools/make_sysroot.py iw wpa_supplicant dropbear dropbear-scp busybox-extras curl bluez bluez-deprecated dbus bluez-alsa bluez-alsa-utils bluez-obexd")
        dst = os.path.join(bindir, os.path.basename(rel))
        subprocess.run([STRIP, "--strip-unneeded", "-o", dst, src], check=True)
        todo += elf_needed(src)
    # ALSA BlueALSA PCM/CTL plugins (for Bluetooth A2DP headphones)
    alsa_plug_dst = os.path.join(lib, "alsa-lib")
    os.makedirs(alsa_plug_dst, exist_ok=True)
    for fn in ("libasound_module_pcm_bluealsa.so", "libasound_module_ctl_bluealsa.so"):
        src = os.path.join(SYSROOT, "usr/lib/alsa-lib", fn)
        if os.path.exists(src):
            dst = os.path.join(alsa_plug_dst, fn)
            subprocess.run([STRIP, "--strip-unneeded", "-o", dst, src], check=True)
            todo += elf_needed(src)
    # Minimal root-friendly D-Bus system.conf for bluetoothd + bluealsa + obexd
    dbus_dir = os.path.join(STAGE_SYS, "etc/dbus-1")
    os.makedirs(dbus_dir, exist_ok=True)
    with open(os.path.join(dbus_dir, "system.conf"), "w") as f:
        f.write(
            '<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"\n'
            ' "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">\n'
            '<busconfig>\n'
            '  <type>system</type>\n'
            '  <listen>unix:path=/var/run/dbus/system_bus_socket</listen>\n'
            '  <policy context="default">\n'
            '    <allow send_destination="*" eavesdrop="true"/>\n'
            '    <allow eavesdrop="true"/>\n'
            '    <allow own="*"/>\n'
            '  </policy>\n'
            '</busconfig>\n'
        )
    install_system_libraries(todo)


def install_system_libraries(todo):
    lib = os.path.join(STAGE_SYS, "lib")
    seen = set()
    while todo:
        name = todo.pop()
        if name in seen or name.startswith("libc.musl") or name.startswith("ld-musl"):
            continue
        seen.add(name)
        dst = os.path.join(lib, name)
        if os.path.exists(dst):
            continue
        for d in (MESA_LIB, os.path.join(SYSROOT, "usr/lib"), os.path.join(SYSROOT, "lib")):
            src = next((os.path.join(root, name) for root, _, files in os.walk(d) if name in files), None)
            if src:
                real = os.path.realpath(src)
                subprocess.run([STRIP, "--strip-unneeded", "-o", dst, real], check=True)
                todo += elf_needed(real)
                break
        else:
            raise ValueError("Libreria armv7 mancante nel sysroot: " + name)


def install_samba_server():
    """Install the optional SMB2/3 file server and its loadable Samba modules."""
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"),
                    "samba-server", "samba"], check=True)
    for name in ("smbd", "nmbd"):
        src = os.path.join(SYSROOT, "usr/sbin", name)
        dst = os.path.join(STAGE_SYS, "bin", name)
        subprocess.run([STRIP, "--strip-unneeded", "-o", dst, src], check=True)
        install_system_libraries(elf_needed(src))
    src_modules = os.path.join(SYSROOT, "usr/lib/samba")
    dst_modules = os.path.join(STAGE_SYS, "lib/samba")
    if os.path.isdir(dst_modules):
        shutil.rmtree(dst_modules)
    shutil.copytree(src_modules, dst_modules)
    for root, _, files in os.walk(dst_modules):
        for name in files:
            path = os.path.join(root, name)
            if name.endswith(".so"):
                subprocess.run([STRIP, "--strip-unneeded", path], check=True)


def install_remote_view():
    """Install the optional LAN framebuffer viewer/controller (HTTP + JPEG)."""
    jpeg_header = os.path.join(SYSROOT, "usr/include/jpeglib.h")
    if not os.path.isfile(jpeg_header):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"),
                        "libjpeg-turbo-dev"], check=True)
    src = os.path.join(ROOT, "tools/psp_remote_view.c")
    dst = os.path.join(STAGE_SYS, "bin/psp_remote_view")
    run(f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"{src} -ljpeg -o {dst}")
    install_system_libraries(elf_needed(dst))
    subprocess.run([STRIP, "--strip-unneeded", dst], check=True)



def install_video_player():
    """FFmpeg audio/video players. MIDI playback uses FluidSynth with a compact GM soundfont."""
    if not os.path.exists(os.path.join(SYSROOT, "usr/include/libavformat/avformat.h")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"), "ffmpeg-dev"], check=True)
    if not os.path.exists(os.path.join(SYSROOT, "usr/include/fluidsynth.h")):
        subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_sysroot.py"), "fluidsynth-dev"], check=True)
    exe = os.path.join(STAGE_SYS, "bin/psp_video")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -DPSP_VIDEO_FFMPEG -DPSP_VIDEO_GLES2 "
        f"-I{ROOT}/emu/sdl2-install/include/SDL2 -L{ROOT}/emu/sdl2-install/lib "
        f"--ld-path=/usr/lib/llvm-15/bin/ld.lld -Wl,-rpath,/system/lib "
        f"{ROOT}/tools/psp_media.c -lSDL2 -lGLESv2 -lavformat -lavcodec -lavutil -lswresample -lswscale -lm -o {exe}"
    )
    install_system_libraries(elf_needed(exe))
    audio_exe = os.path.join(STAGE_SYS, "bin/psp_audio")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -DPSP_AUDIO_FFMPEG "
        f"--ld-path=/usr/lib/llvm-15/bin/ld.lld -Wl,-rpath,/system/lib "
        f"{ROOT}/tools/psp_media.c -lavformat -lavcodec -lavutil -lswresample -lswscale -lfluidsynth -lm -o {audio_exe}"
    )
    install_system_libraries(elf_needed(audio_exe))
    soundfont = os.path.join(SYSROOT, "usr/share/soundfonts/TimGM6mb.sf2")
    if os.path.isfile(soundfont):
        os.makedirs(os.path.join(STAGE_SYS, "share/sounds"), exist_ok=True)
        shutil.copy2(soundfont, os.path.join(STAGE_SYS, "share/sounds/TimGM6mb.sf2"))

def write_android_sparse(raw_path, image_path):
    block_size = 4096
    size = os.path.getsize(raw_path)
    if not size or size % block_size:
        raise ValueError("Dimensione ext4 non allineata per Android sparse")
    blocks = size // block_size
    with open(raw_path, "rb") as raw, open(image_path, "wb") as image:
        image.write(struct.pack("<I4H4I", 0xED26FF3A, 1, 0, 28, 12,
                                block_size, blocks, 1, 0))
        image.write(struct.pack("<2H2I", 0xCAC1, 0, blocks, size + 12))
        shutil.copyfileobj(raw, image)


# USRDATA (mmcblk0p8) as the PSP "memory stick": FAT32 like a Memory Stick or
# the PSP Go system storage, so it is ready at first boot and Windows reads it
# over USB. Size from the scatter, NOT from Linux: the 6.18 kernel extends p8
# to the end of the eMMC, over the reserved BMTPOOL (last 0x1500000 bytes).
USRDATA_BYTES = 0x35EB00000
USRDATA_DIRS = ["ISO", "PS1", "PSP", "PSP/GAME", "PSP/SAVEDATA", "MUSIC", "PICTURE", "VIDEO", "MAPS"]


def write_sparse_fat(raw_path, image_path):
    """Android sparse image: every 4 KiB block up to the last non-zero one is
    RAW (so FAT tables and all directory clusters, zeros included, are really
    written), the free data area after it is DONT_CARE. ~15 MB instead of
    13.5 GB; old Android data left in DONT_CARE blocks is unreferenced free
    space for FAT."""
    bs = 4096
    size = os.path.getsize(raw_path)
    blocks = size // bs
    last = 0
    with open(raw_path, "rb") as raw:
        for i in range(blocks):
            if raw.read(bs).strip(b"\0"):
                last = i
    used = last + 1
    with open(raw_path, "rb") as raw, open(image_path, "wb") as img:
        chunks = 1 + (1 if used < blocks else 0)
        img.write(struct.pack("<I4H4I", 0xED26FF3A, 1, 0, 28, 12, bs, blocks, chunks, 0))
        img.write(struct.pack("<2H2I", 0xCAC1, 0, used, 12 + used * bs))
        left = used * bs
        while left:
            buf = raw.read(min(left, 1 << 20))
            img.write(buf)
            left -= len(buf)
        if used < blocks:
            img.write(struct.pack("<2H2I", 0xCAC3, 0, blocks - used, 12))
    return used


def build_usrdata():
    raw = os.path.join(ROOT, "work/usrdata-fat32.raw")
    img = os.path.join(RELEASE, "usrdata-pspphone.img")
    if os.path.exists(raw):
        os.remove(raw)
    with open(raw, "wb") as f:
        f.truncate(USRDATA_BYTES)
    # Same parameters as the phone's "FORMATTA FAT32" (busybox mkfs.vfat).
    subprocess.run(["/usr/sbin/mkfs.fat", "-F", "32", "-n", "PSP", "-S", "512", "-s", "16", raw],
                   check=True, stdout=subprocess.DEVNULL)
    for d in USRDATA_DIRS:
        subprocess.run(["mmd", "-i", raw, "::/" + d], check=True)
    subprocess.run(["/usr/sbin/fsck.fat", "-n", raw], check=True, stdout=subprocess.DEVNULL)
    used = write_sparse_fat(raw, img)
    os.remove(raw)
    print(f"  USRDATA  (FAT32 {USRDATA_BYTES >> 20} MiB) -> {img} ({os.path.getsize(img)} bytes, {used} blocchi scritti)")


def main():
    os.makedirs(RELEASE, exist_ok=True)
    # Fresh checkout: the initramfs tree is generated here.
    for d in ("dev", "proc", "sys", "lib/firmware", "PSP/GAME"):
        os.makedirs(os.path.join(INITRAMFS, d), exist_ok=True)
    # The MediaTek Wi-Fi driver reads its NVRAM (MAC, TX power) from the Android
    # path /data/nvram/APCFG/APRDEB/WIFI: keep it on /persist (device data, never in the image).
    data_link = os.path.join(INITRAMFS, "data")
    if os.path.lexists(data_link) and not os.path.islink(data_link):
        raise ValueError("initramfs/data esiste e non e' un link")
    if not os.path.lexists(data_link):
        os.symlink("/persist/data", data_link)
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

    # Linux USB mass storage requires an emulated CD track of at least 300 sectors.
    diag_iso = os.path.join(INITRAMFS, "diag.iso")
    minimum_cd_size = 300 * 2048
    if os.path.getsize(diag_iso) < minimum_cd_size:
        os.truncate(diag_iso, minimum_cd_size)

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

    os.makedirs(os.path.join(INITRAMFS, "lib"), exist_ok=True)
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -shared -fPIC "
        f"-fuse-ld=/usr/lib/llvm-15/bin/ld.lld -I{ROOT}/emu/sdl2-install/include/SDL2 "
        f"-I{SYSROOT}/usr/include/libdrm {ROOT}/tools/native_display.c "
        f"-ldrm -o {INITRAMFS}/lib/pspphone-native-display.so"
    )

    install_busybox()
    updater = os.path.join(INITRAMFS, "bin/psp-update")
    shutil.copy2(os.path.join(ROOT, "tools/psp_update.sh"), updater)
    os.chmod(updater, 0o755)
    run(
        f"/usr/lib/llvm-18/bin/clang --target=arm-linux-gnueabihf -mcpu=cortex-a7 -O2 "
        f"-ffreestanding -fno-builtin -nostdlib -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"-Wl,--build-id=none -e _start {ROOT}/tools/psp_update_progress.c "
        f"-o {INITRAMFS}/bin/psp-update-progress"
    )

    # 2. Build /system staging directory (for ANDROID partition, /dev/mmcblk0p5, 800 MiB max)
    if os.path.exists(STAGE_SYS): shutil.rmtree(STAGE_SYS)
    for d in ["bin", "etc", "lib/firmware", "lib/modules", "share/games", "share/themes", "share/sounds"]:
        os.makedirs(os.path.join(STAGE_SYS, d), exist_ok=True)

    shutil.copy2(ui_bin, os.path.join(STAGE_SYS, "bin/psp_ui"))
    # Compile MD1 CCCI FS NVRAM daemon (/system/bin/md1_fsd)
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"-no-pie {ROOT}/tools/md1_fsd.c -o {os.path.join(STAGE_SYS, 'bin/md1_fsd')}"
    )
    # Compile Official PSP Music & Video Player (/bin/psp_media in initramfs + /system/bin/psp_media)
    os.makedirs(os.path.join(INITRAMFS, "bin"), exist_ok=True)
    psp_media_out = os.path.join(INITRAMFS, "bin/psp_media")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"{ROOT}/tools/psp_media.c -lm -o {psp_media_out}"
    )
    shutil.copy2(psp_media_out, os.path.join(STAGE_SYS, "bin/psp_media"))
    # Compile PSP Camera app (/bin/psp_camera in initramfs + /system/bin/psp_camera)
    psp_cam_out = os.path.join(INITRAMFS, "bin/psp_camera")
    run(
        f"/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf "
        f"--sysroot={SYSROOT} -mcpu=cortex-a7 -O2 -static -fuse-ld=/usr/lib/llvm-15/bin/ld.lld "
        f"{ROOT}/tools/psp_camera.c -o {psp_cam_out}"
    )
    shutil.copy2(psp_cam_out, os.path.join(STAGE_SYS, "bin/psp_camera"))
    install_md1_firmware()
    install_mtk_gps()
    install_mtk_camera()
    shutil.copy2(os.path.join(ROOT, "tools/driver_update.sh"),
                 os.path.join(STAGE_SYS, "bin/driver_update.sh"))
    os.chmod(os.path.join(STAGE_SYS, "bin/driver_update.sh"), 0o755)
    install_ppsspp()
    subprocess.run([os.path.join(ROOT, "games/ps1/build.sh")], check=True)
    subprocess.run([os.path.join(ROOT, "games/z1010/build.sh")], check=True)
    subprocess.run([os.path.join(ROOT, "apps/whatsapp/build.sh")], check=True)
    subprocess.run([STRIP, "--strip-unneeded", "-o", os.path.join(STAGE_SYS, "bin/psp_ps1"),
                    os.path.join(ROOT, "games/ps1/build/psp_ps1")], check=True)
    install_wifi_tools()
    install_webkit_browser()
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/build_navit.py"), STAGE_SYS], check=True)
    install_samba_server()
    install_remote_view()
    install_video_player()
    ca_src = os.path.join(SYSROOT, "etc/ssl/certs/ca-certificates.crt")
    if os.path.exists(ca_src):
        shutil.copy2(ca_src, os.path.join(STAGE_SYS, "etc/ca-certificates.crt"))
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
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_driver_update.py")], check=True)
    for fw in ["WIFI_RAM_CODE_MT6582", "WMT_SOC.cfg",
               "mt6572_82_patch_e1_0_hdr.bin", "mt6572_82_patch_e1_1_hdr.bin"]:  # CONNSYS ROM patches (WMT)
        src = os.path.join(ROOT, "work/much-system/etc/firmware", fw)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(STAGE_SYS, "lib/firmware", fw))
    pong = os.path.join(INITRAMFS, "PSP/GAME/PONG78.PBPX")
    if os.path.exists(pong):
        shutil.copy2(pong, os.path.join(STAGE_SYS, "share/games/PONG78.PBPX"))
    for game in ("TRIS", "DAMA", "SOLITAIRE", "PINBALL", "AOE"):
        package = os.path.join(ROOT, "games/z1010/build", game + ".PBPX")
        if os.path.isfile(package):
            shutil.copy2(package, os.path.join(STAGE_SYS, "share/games", game + ".PBPX"))
    # WhatsApp (apps/whatsapp): in GIOCHI and as an icon in the phone menu.
    wa_pkg = os.path.join(ROOT, "apps/whatsapp/build/WHATSAPP.PBPX")
    shutil.copy2(wa_pkg, os.path.join(STAGE_SYS, "share/games/WHATSAPP.PBPX"))
    # the same program, started by the launcher with --bg for notifications
    wa_bin = os.path.join(STAGE_SYS, "bin/psp_whatsapp")
    shutil.copy2(os.path.join(ROOT, "apps/whatsapp/build/whatsapp"), wa_bin)
    os.chmod(wa_bin, 0o755)
    install_system_libraries(elf_needed(os.path.join(ROOT, "apps/whatsapp/build/whatsapp")))
    with open(os.path.join(STAGE_SYS, "etc/os-release"), "w") as f:
        f.write('NAME="PSP Phone OS"\nVERSION="1.0 (Linux 6.18.37)"\nDEVICE="MUCH Snail 78P01"\n')

    sys_img = os.path.join(RELEASE, "system-pspphone.img")
    if os.path.exists(sys_img): os.remove(sys_img)
    used = int(subprocess.check_output(["du", "-s", "-B1M", STAGE_SYS]).split()[0])
    size_mb = max(32, used * 5 // 4 + 16)  # ext4 overhead + room
    if size_mb > 800:
        raise ValueError(f"/system troppo grande: {size_mb} MiB > 800 MiB")
    with tempfile.TemporaryDirectory() as tmp:
        raw_system = os.path.join(tmp, "system.ext4")
        run(f"truncate -s {size_mb}M {raw_system} && /usr/sbin/mkfs.ext4 -q -F -L PSP_SYSTEM -d {STAGE_SYS} {raw_system}")
        write_android_sparse(raw_system, sys_img)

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

    build_usrdata()

    # 4. Build boot-pspphone.img (for BOOTIMG, 10 MiB max)
    cpio = subprocess.check_output(f"cd {INITRAMFS} && find . | sort | cpio -o -H newc --quiet", shell=True)
    ramdisk_gz = gzip.compress(cpio, compresslevel=9)
    ramdisk_mtk = mtk_hdr("ROOTFS", len(ramdisk_gz)) + ramdisk_gz

    rebuild_appended_dtb()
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
    subprocess.run([sys.executable, os.path.join(ROOT, "tools/make_firmware_update.py")], check=True)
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
