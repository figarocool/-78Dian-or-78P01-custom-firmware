#!/bin/bash
# Cross-builds PPSSPP v1.20.4 (+ patches/ppsspp-78p01.patch) for the MT6592:
# clang 18, armv7 musl (sdk/sysroot-armv7 from tools/make_sysroot.py), Cortex-A7 NEON.
set -eu -o pipefail
cd "$(dirname "$0")"
[ -d ppsspp ] || { git clone -q --depth 1 --branch v1.20.4 --recurse-submodules --shallow-submodules https://github.com/hrydgard/ppsspp.git ppsspp
                   git -C ppsspp apply ../patches/ppsspp-78p01.patch; }
[ -d ../sdk/sysroot-armv7 ] || python3 ../tools/make_sysroot.py
# SDL2 2.32.8, only what the phone has: KMS/DRM + GLES, evdev, ALSA (no X11/Wayland/udev/dbus).
if [ ! -f sdl2-install/lib/libSDL2-2.0.so.0 ]; then
  [ -d SDL2-2.32.8 ] || curl -sfL https://github.com/libsdl-org/SDL/releases/download/release-2.32.8/SDL2-2.32.8.tar.gz | tar xz
  cmake -S SDL2-2.32.8 -B build-sdl2 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/armv7-alpine.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_INSTALL_PREFIX=$PWD/sdl2-install -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_KMSDRM=ON -DSDL_KMSDRM_SHARED=OFF \
    -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=ON -DSDL_VULKAN=OFF -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON \
    -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_LIBUDEV=OFF -DSDL_DBUS=OFF -DSDL_IBUS=OFF \
    -DSDL_HIDAPI=OFF -DSDL_RPI=OFF -DSDL_VIVANTE=OFF -DSDL_DIRECTFB=OFF -DSDL_OFFSCREEN=OFF -DSDL_LIBSAMPLERATE=OFF >/dev/null
  ninja -C build-sdl2 install >/dev/null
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
