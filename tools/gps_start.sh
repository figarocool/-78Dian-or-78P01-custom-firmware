#!/bin/sh
set -eu

# The initramfs exposes Android's /data as a symlink to /persist/data. Create
# its target first, otherwise mkdir -p on /data/misc fails on a dangling link.
mkdir -p /dev/socket /persist/data/misc
mkdir -p /data/misc
if [ ! -p /tmp/psp-gps-nmea ]; then
    rm -f /tmp/psp-gps-nmea
    mkfifo /tmp/psp-gps-nmea
fi

if [ ! -e /dev/stpgps ]; then
    /bin/insmod /system/lib/modules/wlan_mt.ko
fi

tries=0
while [ ! -e /dev/stpgps ] && [ "$tries" -lt 30 ]; do
    sleep 1
    tries=$((tries + 1))
done
[ -e /dev/stpgps ] || exit 20

# The stock HAL and libmnlp both open /dev/gps, the mt3326 power-control
# node, while libmnlp alone owns the single-open receiver /dev/stpgps.
# Aliasing /dev/gps to /dev/stpgps made the HAL's open fail with EBUSY.
# mt6592_gps_compat.ko provides /dev/gps plus the sysfs controls mnld writes.
if [ -L /dev/gps ] || { [ -e /dev/gps ] && [ ! -c /dev/gps ]; }; then
    rm -f /dev/gps
fi
if [ ! -e /sys/class/gpsdrv/gps/status ]; then
    /bin/insmod /system/lib/modules/mt6592_gps_compat.ko
fi
[ -e /sys/class/gpsdrv/gps/status ] || exit 22
if [ ! -c /dev/gps ] && [ -r /sys/class/misc/gps/dev ]; then
    devnum=$(cat /sys/class/misc/gps/dev)
    mknod /dev/gps c "${devnum%%:*}" "${devnum##*:}"
fi
[ -c /dev/gps ] || exit 23

if [ ! -S /dev/socket/mnld ] || ! grep -Fq '/dev/socket/mnld' /proc/net/unix; then
    # A previous crash may leave a stale socket node behind. /proc/net/unix
    # tells us whether a process still has the socket bound.
    rm -f /dev/socket/mnld
    /system/bin/gps_mnld_socket >/tmp/mnld.log 2>&1 &
fi
tries=0
while { [ ! -S /dev/socket/mnld ] || ! grep -Fq '/dev/socket/mnld' /proc/net/unix; } && [ "$tries" -lt 20 ]; do
    sleep 1
    tries=$((tries + 1))
done
[ -S /dev/socket/mnld ] && grep -Fq '/dev/socket/mnld' /proc/net/unix || exit 21

# The stock HAL waits for Android's init.svc.mnld property, which only the
# preload shim can answer on this firmware (mnld was started above).
# Keep HAL diagnostics off the framebuffer console.
export LD_PRELOAD=/system/lib/libpsp_gpsprops.so
exec /system/bin/gps_hal_runner 2>/tmp/gps_hal.log
