#!/usr/bin/env python3
"""Cross-build Navit for the PSP Phone and install it into the system image."""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYSROOT = os.path.join(ROOT, "sdk/sysroot-armv7")
SOURCE = os.path.join(ROOT, "work/navit-psp-src")
BUILD = os.path.join(ROOT, "work/navit-psp-build")
NAVIT_REV = "2ba0ee61b6fa3bc6a76b50060e6e4c6561ab4b83"
STRIP = "/usr/lib/llvm-18/bin/llvm-strip"


def run(args, cwd=None, env=None):
    subprocess.run(args, cwd=cwd, env=env, check=True)


def copy_dependencies(stage):
    roots = (os.path.join(SYSROOT, "usr/lib"), os.path.join(SYSROOT, "lib"))
    libdir = os.path.join(stage, "lib")
    todo = []
    for base, _, names in os.walk(stage):
        for name in names:
            path = os.path.join(base, name)
            if name == "navit" or name.endswith(".so") or ".so." in name:
                try:
                    todo.extend(subprocess.check_output(
                        ["/usr/lib/llvm-18/bin/llvm-readelf", "-d", path], text=True,
                        stderr=subprocess.DEVNULL).split("(NEEDED)") [1:])
                except subprocess.CalledProcessError:
                    continue
    needed = set()
    staged_names = set()
    for base, _, names in os.walk(stage):
        staged_names.update(names)
    for fragment in todo:
        left = fragment.split("]", 1)
        if left:
            name = left[0].split("[", 1)[-1]
            if name:
                needed.add(name)
    resolved = set()
    while needed:
        name = needed.pop()
        if name in resolved or name in staged_names or name.startswith(("libc.musl", "ld-musl")):
            continue
        resolved.add(name)
        if os.path.exists(os.path.join(libdir, name)):
            continue
        source = None
        for root in roots:
            for base, _, files in os.walk(root):
                if name in files:
                    source = os.path.realpath(os.path.join(base, name))
                    break
            if source:
                break
        if not source:
            raise RuntimeError("Navit: libreria ARM mancante: " + name)
        os.makedirs(libdir, exist_ok=True)
        subprocess.run([STRIP, "--strip-unneeded", "-o", os.path.join(libdir, name), source], check=True)
        output = subprocess.check_output(
            ["/usr/lib/llvm-18/bin/llvm-readelf", "-d", source], text=True, stderr=subprocess.DEVNULL)
        for line in output.splitlines():
            if "(NEEDED)" in line and "[" in line:
                needed.add(line.split("[", 1)[1].split("]", 1)[0])


def build(stage):
    os.makedirs(os.path.join(stage, "bin"), exist_ok=True)
    os.makedirs(os.path.join(stage, "lib"), exist_ok=True)
    if not os.path.isdir(os.path.join(SOURCE, ".git")):
        os.makedirs(os.path.dirname(SOURCE), exist_ok=True)
        run(["git", "clone", "--filter=blob:none", "--no-checkout",
             "https://github.com/navit-gps/navit.git", SOURCE])
    run(["git", "fetch", "--depth", "1", "origin", NAVIT_REV], cwd=SOURCE)
    run(["git", "checkout", "--detach", "FETCH_HEAD"], cwd=SOURCE)
    run(["git", "reset", "--hard", NAVIT_REV], cwd=SOURCE)
    run(["git", "clean", "-fdx"], cwd=SOURCE)
    run(["git", "apply", os.path.join(ROOT, "tools/navit-armv7.patch")], cwd=SOURCE)

    os.makedirs(BUILD, exist_ok=True)
    env = os.environ.copy()
    env["PKG_CONFIG_SYSROOT_DIR"] = SYSROOT
    env["PKG_CONFIG_LIBDIR"] = f"{SYSROOT}/usr/lib/pkgconfig:{SYSROOT}/usr/share/pkgconfig"
    env["QEMU_LD_PREFIX"] = SYSROOT
    run([
        "cmake", "-S", SOURCE, "-B", BUILD, "-G", "Ninja",
        "-DCMAKE_TOOLCHAIN_FILE=" + os.path.join(ROOT, "tools/navit-armv7-toolchain.cmake"),
        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_INSTALL_PREFIX=/",
        "-DCMAKE_C_FLAGS=-include " + os.path.join(SOURCE, "navit/types.h"),
        "-Dgui/gtk=OFF", "-Dvehicle/gypsy=OFF", "-DSAMPLE_MAP=OFF",
        "-Dgraphics/gtk_drawing_area=ON", "-Dgui/internal=ON", "-Dmap/binfile=ON",
    ], cwd=BUILD, env=env)
    run(["cmake", "--build", BUILD, "--parallel", str(min(os.cpu_count() or 2, 6))], cwd=BUILD, env=env)
    install_env = env.copy()
    install_root = os.path.join(stage, ".navit-install")
    install_env["DESTDIR"] = install_root
    run(["cmake", "--install", BUILD, "--prefix", "/system"], cwd=BUILD, env=install_env)
    installed = os.path.join(install_root, "system")
    for entry in os.listdir(installed):
        src, dst = os.path.join(installed, entry), os.path.join(stage, entry)
        if os.path.isdir(src) and os.path.isdir(dst):
            shutil.copytree(src, dst, dirs_exist_ok=True)
        elif os.path.isdir(src):
            shutil.move(src, dst)
        else:
            shutil.move(src, dst)
    shutil.rmtree(install_root)
    locales = os.path.join(stage, "share/locale")
    for language in os.listdir(locales):
        if language != "it":
            shutil.rmtree(os.path.join(locales, language))

    os.makedirs(os.path.join(stage, "share/navit"), exist_ok=True)
    shutil.copy2(os.path.join(ROOT, "ui/maps/navit.xml.template"),
                 os.path.join(stage, "share/navit/psp_navit.xml.template"))
    config_tool = os.path.join(stage, "bin/psp_maps_config")
    run([
        "/usr/lib/llvm-18/bin/clang", "--target=armv7-alpine-linux-musleabihf",
        "--sysroot=" + SYSROOT, "-mcpu=cortex-a7", "-O2", "-static",
        "-fuse-ld=/usr/lib/llvm-15/bin/ld.lld",
        os.path.join(ROOT, "tools/psp_maps_config.c"), "-o", config_tool,
    ])

    for path in (os.path.join(stage, "bin/navit"), os.path.join(stage, "bin/psp_maps_config")):
        subprocess.run([STRIP, "--strip-unneeded", path], check=True)
    module_dir = os.path.join(stage, "lib/navit")
    for base, _, files in os.walk(module_dir):
        for name in files:
            if name.endswith(".so"):
                subprocess.run([STRIP, "--strip-unneeded", os.path.join(base, name)], check=True)
    core = os.path.join(stage, "lib/libnavit_core.so")
    if not os.path.isfile(core):
        core = os.path.join(stage, "lib/navit/libnavit_core.so")
    if os.path.isfile(core):
        subprocess.run([STRIP, "--strip-unneeded", core], check=True)
    copy_dependencies(stage)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("uso: build_navit.py <system-stage>")
    build(os.path.abspath(sys.argv[1]))
