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

# The stock 78P01 HAL opens /dev/gps. Our replacement kernel module exposes
# the receiver as a misc device at /dev/stpgps (major 10, minor 266), so a
# major-191 node would point at no driver. Alias the stock name to the real
# device node instead.
if [ "$(readlink /dev/gps 2>/dev/null || true)" != "/dev/stpgps" ]; then
    rm -f /dev/gps
    /bin/ln -s /dev/stpgps /dev/gps
fi

# Stock MTK mnld writes these class attributes before it opens the receiver.
# This firmware's GPS kernel driver uses /dev/stpgps and does not provide them.
if [ ! -e /sys/class/gpsdrv/gps/status ]; then
    /bin/insmod /system/lib/modules/mt6592_gps_compat.ko
fi
[ -e /sys/class/gpsdrv/gps/status ] || exit 22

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

exec /system/bin/gps_hal_runner
