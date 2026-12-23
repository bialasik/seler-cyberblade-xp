# UIDRIVE.EXE: obsługa okien Windows 98 w próbach zakładki i instalatora na Tecrze (uidrive.c).
CC      := i686-w64-mingw32-gcc
CFLAGS  := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -ffreestanding -fno-tree-loop-distribute-patterns \
           -fno-stack-protector -fno-asynchronous-unwind-tables -fno-ident -I../../tools/tecra
LDFLAGS := -nostdlib -s -Wl,--entry,_WinMainCRTStartup -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4,--minor-os-version,0 -Wl,--file-alignment,0x200,--section-alignment,0x1000 \
           -Wl,--disable-dynamicbase,--disable-nxcompat
SRC     := uidrive.c ../../tools/tecra/bench/bench.c ../../hal/crt.c

build/uidrive.exe: $(SRC)
	mkdir -p build
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC) -lgdi32 -luser32 -lkernel32 -lgcc
	python3 -I ../../tools/pe9x.py fixup-exe $@
	python3 -I ../../tools/pe9x.py check-exe $@ | tail -1

clean:
	rm -rf build
.PHONY: clean
