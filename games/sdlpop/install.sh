#!/usr/bin/env bash
# Installa PRINCE.PBPX sul MUCH 78P01 via USB seriale.
# Con --run avvia l'ELF estratto dal pacchetto appena installato.
set -euo pipefail
cd "$(dirname "$0")"

ROOT="$(cd ../.. && pwd)"
USB_SHELL="$ROOT/tools/usb_shell.py"
REMOTE_GAME=/mnt/internal/PSP/GAME
REMOTE_PACKAGE="$REMOTE_GAME/PRINCE.PBPX"

./build.sh

python3 "$USB_SHELL" --wait 60 'uname -a'
python3 "$USB_SHELL" "mkdir -p $REMOTE_GAME"
python3 "$USB_SHELL" --push build/PRINCE.PBPX "$REMOTE_PACKAGE.tmp"
package_size=$(stat -c%s build/PRINCE.PBPX)
python3 "$USB_SHELL" "test \"\$(wc -c < $REMOTE_PACKAGE.tmp)\" = $package_size &&
	mv -f $REMOTE_PACKAGE.tmp $REMOTE_PACKAGE && sync"

if [ "${1:-}" = "--run" ]; then
	# L'header prodotto da mkpbpx.py è lungo 72 byte.
	python3 "$USB_SHELL" "(elf=\$(mktemp /tmp/prince-launch.XXXXXX) || exit 1
		trap 'rm -f \"\$elf\"' EXIT
		dd if=$REMOTE_PACKAGE of=\"\$elf\" bs=72 skip=1 &&
		chmod 700 \"\$elf\" &&
		cd /tmp &&
		HOME=/persist LD_LIBRARY_PATH=/system/lib ALSA_CONFIG_PATH=/system/share/alsa/pspphone.conf SDL_VIDEODRIVER=kmsdrm SDL_AUDIODRIVER=alsa \"\$elf\")"
else
	echo "Fatto. Nella XMB: GIOCO -> Memory Stick -> PRINCE."
fi
