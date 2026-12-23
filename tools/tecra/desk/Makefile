# DESK.EXE: okna, zrzuty, mysz i klawiatura Tecry dla tools/tecra/desk.py
CC      := i686-w64-mingw32-gcc
B       := build
CFLAGS  := -O2 -march=pentium2 -mtune=pentium3 -std=gnu99 -Wall -Wextra -fexec-charset=CP1250 -fno-strict-aliasing -mcrtdll=msvcrt-os
LDFLAGS := -nostdlib -mcrtdll=msvcrt-os -s -Wl,--entry,_WinMainCRTStartup -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4 -Wl,--minor-os-version,0 -Wl,--disable-dynamicbase,--disable-nxcompat
LIBS    := -lgcc -lkernel32 -luser32 -lgdi32 -lshell32

all: $(B)/desk.exe

$(B)/desk.exe: desk.c ../../../hal/tridicd.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIBS)
	python3 -I ../../pe9x.py fixup-exe $@

clean:
	rm -rf $(B)
.PHONY: all clean
