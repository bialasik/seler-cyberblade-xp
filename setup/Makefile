# SETUP.EXE: installer for Seler Driver (Windows 98), MinGW-w64 i686, no C runtime.
#
#   make          builds build/setup.exe and checks it (pe9x.py check-exe)
#   make clean

CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
PYTHON  ?= python3 -I

CFLAGS  := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -mtune=pentium3 \
           -ffreestanding -fno-tree-loop-distribute-patterns -fno-stack-protector \
           -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fno-common
LDFLAGS := -nostdlib -s -mwindows \
           -Wl,--entry,_start@0 \
           -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4,--minor-os-version,0 \
           -Wl,--file-alignment,0x200,--section-alignment,0x1000 \
           -Wl,--disable-dynamicbase,--disable-nxcompat
LIBS    := -luser32 -ladvapi32 -lkernel32 -lgcc
EXE     := build/setup.exe

all: $(EXE) check

build/%.o: %.c filehas.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/crt.o: ../hal/crt.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

$(EXE): build/setup.o build/crt.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)
	$(PYTHON) ../tools/pe9x.py fixup-exe $@

check: $(EXE)
	$(PYTHON) ../tools/pe9x.py check-exe $(EXE)

build:
	mkdir -p build

clean:
	rm -rf build

.PHONY: all check clean
