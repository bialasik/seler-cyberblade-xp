# TRIDCFG.DLL: zakładki „3D Driver” i „Glide” we właściwościach ekranu (Zaawansowane), Windows 98.
# MinGW-w64 i686, bez CRT, jak HAL. Rejestracja: tridcfg.reg (regedit /s), opis w docs/29.
#
#   make          buduje build/tridcfg.dll i sprawdza go (pe9x.py check-cfg)
#   make clean

CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
OBJDUMP := $(CROSS)objdump
PYTHON  ?= python3 -I

CFLAGS  := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -mtune=pentium3 \
           -ffreestanding -fno-tree-loop-distribute-patterns -fno-stack-protector \
           -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fno-common
LDFLAGS := -shared -nostdlib -s \
           -Wl,--entry,_DllMain@12 \
           -Wl,--image-base,0x10800000 \
           -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4,--minor-os-version,0 \
           -Wl,--major-image-version,0,--minor-image-version,0 \
           -Wl,--file-alignment,0x200,--section-alignment,0x1000 \
           -Wl,--disable-dynamicbase,--disable-nxcompat,--enable-reloc-section \
           -Wl,--kill-at
LIBS    := -lcomctl32 -lcomdlg32 -luser32 -ladvapi32 -lkernel32 -lgcc
DLL     := build/tridcfg.dll

all: $(DLL) check

build/%.o: %.c tridcfg.h ../setup/filehas.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/crt.o: ../hal/crt.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

$(DLL): build/tridcfg.o build/glidepg.o build/crt.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)
	$(PYTHON) ../tools/pe9x.py fixup-cfg $@

check: $(DLL)
	$(PYTHON) ../tools/pe9x.py check-cfg $(DLL)
	@if $(OBJDUMP) -d $(DLL) | grep -q -E '%xmm|%ymm'; then \
	    echo "BŁĄD: kod używa rejestrów SSE/AVX"; exit 1; fi

build:
	mkdir -p build

clean:
	rm -rf build

.PHONY: all check clean
