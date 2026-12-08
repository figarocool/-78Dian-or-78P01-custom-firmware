CC     = /usr/lib/llvm-18/bin/clang
LD     = /usr/lib/llvm-15/bin/ld.lld
CFLAGS = --target=arm-linux-gnueabihf -mcpu=cortex-a7 -O2 -ffreestanding -fno-builtin -nostdlib -static -I../../include
LDFLAGS = -fuse-ld=$(LD) -Wl,--build-id=none -e _start

all: EBOOT.PBPX

specchio78.elf: main.c ../../include/psp78.h
	$(CC) $(CFLAGS) $(LDFLAGS) main.c -o $@

EBOOT.PBPX: specchio78.elf
	python3 ../../tools/mkpbpx.py specchio78.elf $@ --title "SPECCHIO 78P01" --author "78P01 SDK" --place entrambi

clean:
	rm -f specchio78.elf EBOOT.PBPX
