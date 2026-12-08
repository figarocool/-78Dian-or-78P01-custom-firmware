#!/bin/bash
# Cross-builds PPSSPP v1.20.4 (+ patches/ppsspp-78p01.patch) for the MT6592:
# clang 18, armv7 musl (sdk/sysroot-armv7 from tools/make_sysroot.py), Cortex-A7 NEON.
set -eu -o pipefail
cd "$(dirname "$0")"
[ -d ppsspp ] || { git clone -q --depth 1 --branch v1.20.4 --recurse-submodules --shallow-submodules https://github.com/hrydgard/ppsspp.git ppsspp
                   git -C ppsspp apply ../patches/ppsspp-78p01.patch
                   # MT6592 hardware H.264 for PSMF/MPEG movies (tools/psp_vdec_client.h)
                   git -C ppsspp apply ../patches/ppsspp-vdec.patch
                   # VSH menu FPS counter and frameskip live; auto frameskip only on busy 3D frames
                   git -C ppsspp apply ../patches/ppsspp-vsh.patch; }
[ -d ../sdk/sysroot-armv7 ] || python3 ../tools/make_sysroot.py
# SDL2 2.32.8, only what the phone has: KMS/DRM + GLES, evdev, ALSA (no X11/Wayland/udev/dbus).
if [ ! -f sdl2-install/lib/libSDL2-2.0.so.0 ]; then
  [ -d SDL2-2.32.8 ] || { curl -sfL https://github.com/libsdl-org/SDL/releases/download/release-2.32.8/SDL2-2.32.8.tar.gz | tar xz
                          patch -d SDL2-2.32.8 -p1 < patches/sdl2-78p01.patch; }
  cmake -S SDL2-2.32.8 -B build-sdl2 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/armv7-alpine.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_INSTALL_PREFIX=$PWD/sdl2-install -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_KMSDRM=ON -DSDL_KMSDRM_SHARED=OFF \
    -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=ON -DSDL_VULKAN=OFF -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON \
    -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_LIBUDEV=OFF -DSDL_DBUS=OFF -DSDL_IBUS=OFF \
    -DSDL_HIDAPI=OFF -DSDL_RPI=OFF -DSDL_VIVANTE=OFF -DSDL_DIRECTFB=OFF -DSDL_OFFSCREEN=OFF -DSDL_LIBSAMPLERATE=OFF >/dev/null
  ninja -C build-sdl2 install >/dev/null
fi
# Mesa 25.1.9 (same version as Alpine's) rebuilt for the Cortex-A7 with NEON, only
# lima + softpipe, and patches/mesa-78p01.patch: faster lima_job_add_bo() and the
# index min/max scan from a cached copy instead of the write-combined GPU mapping,
# and no 2x2 dither (thin lines on the RGB565 screen).
# tools/build_firmware.py takes these libraries before the sysroot's.
if [ ! -f mesa/install/usr/lib/libgallium-25.1.9.so ]; then
  [ -x mesa/venv/bin/meson ] || { python3 -m venv mesa/venv && mesa/venv/bin/pip install -q meson==1.8.2 mako pyyaml packaging; }
  [ -d mesa-25.1.9 ] || { curl -sfL https://archive.mesa3d.org/mesa-25.1.9.tar.xz | tar xJ
                          patch -d mesa-25.1.9 -p1 < patches/mesa-78p01.patch; }
  R=$PWD/../sdk/sysroot-armv7
  mkdir -p mesa
  cat > mesa/armv7-cross.ini <<MESA_INI
[binaries]
c = ['/usr/lib/llvm-18/bin/clang', '--target=armv7-alpine-linux-musleabihf', '--sysroot=$R']
cpp = ['/usr/lib/llvm-18/bin/clang++', '--target=armv7-alpine-linux-musleabihf', '--sysroot=$R']
ar = '/usr/lib/llvm-18/bin/llvm-ar'
strip = '/usr/lib/llvm-18/bin/llvm-strip'
pkg-config = 'pkg-config'

[built-in options]
c_args = ['-mcpu=cortex-a7', '-mfpu=neon-vfpv4', '-mfloat-abi=hard', '-mthumb']
cpp_args = ['-mcpu=cortex-a7', '-mfpu=neon-vfpv4', '-mfloat-abi=hard', '-mthumb']
c_link_args = ['--ld-path=/usr/bin/ld.lld-15']
cpp_link_args = ['--ld-path=/usr/bin/ld.lld-15']

[properties]
sys_root = '$R'
pkg_config_libdir = '$R/usr/lib/pkgconfig:$R/usr/share/pkgconfig'

[host_machine]
system = 'linux'
cpu_family = 'arm'
cpu = 'cortex-a7'
endian = 'little'
MESA_INI
  [ -d mesa/build ] || PATH=$PWD/mesa/venv/bin:$PATH meson setup mesa/build mesa-25.1.9 --cross-file mesa/armv7-cross.ini \
    --prefix=/usr --libdir=lib --buildtype=release -Db_ndebug=true \
    -Dgallium-drivers=lima,softpipe -Dvulkan-drivers= -Dplatforms=x11,wayland -Dglx=dri -Degl=enabled -Dgbm=enabled \
    -Dgles1=disabled -Dgles2=enabled -Dopengl=true -Dglvnd=disabled -Dllvm=disabled -Dgallium-va=disabled \
    -Dgallium-vdpau=disabled -Dgallium-rusticl=false -Dvideo-codecs= -Dlibunwind=disabled -Dlmsensors=disabled \
    -Dvalgrind=disabled -Dzstd=enabled -Dexpat=enabled -Dtools= -Dbuild-tests=false -Dmicrosoft-clc=disabled >/dev/null
  PATH=$PWD/mesa/venv/bin:$PATH ninja -C mesa/build >/dev/null
  rm -rf mesa/install && DESTDIR=$PWD/mesa/install ninja -C mesa/build install >/dev/null
fi
mkdir -p build-armv7
/usr/lib/llvm-18/bin/clang --target=armv7-alpine-linux-musleabihf --sysroot=$PWD/../sdk/sysroot-armv7 \
  -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -O2 -c musl_lfs64_shim.c -o build-armv7/musl_lfs64_shim.o
cmake -S ppsspp -B build-armv7 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/armv7-alpine.cmake -DCMAKE_BUILD_TYPE=Release \
  -DPSPPHONE=ON -DARMV7=ON -DARM=ON -DUSING_GLES2=ON -DUSING_EGL=OFF -DVULKAN=OFF -DUSING_X11_VULKAN=OFF \
  -DUSE_WAYLAND_WSI=OFF -DUSE_VULKAN_DISPLAY_KHR=OFF -DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF -DUSE_SYSTEM_LIBPNG=OFF \
  -DUSE_SYSTEM_LIBSDL2=ON -DHEADLESS=ON -DUNITTEST=OFF -DUSE_CCACHE=OFF -DUSING_QT_UI=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_X11=ON -DCMAKE_DISABLE_FIND_PACKAGE_Wayland=ON \
  -DCMAKE_EXE_LINKER_FLAGS="--ld-path=/usr/bin/ld.lld-15 -no-pie $PWD/build-armv7/musl_lfs64_shim.o" >/dev/null
ninja -C build-armv7 PPSSPPSDL PPSSPPHeadless
