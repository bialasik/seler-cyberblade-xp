# Próba ładowania bibliotek w Windows 98 (docs-pl/43, etap V0): glt.c, glt.def.
CC     := i686-w64-mingw32-gcc
CFLAGS := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -ffreestanding -fno-stack-protector \
          -fno-asynchronous-unwind-tables -fno-ident -nostdlib -s \
          -Wl,--subsystem,windows:4.0 -Wl,--major-os-version,4,--minor-os-version,0 \
          -Wl,--file-alignment,0x200,--section-alignment,0x1000 -Wl,--disable-dynamicbase,--disable-nxcompat
LIBS   := ../../../hal/crt.c -luser32 -lkernel32 -lgcc

all: build/id1.dll build/id2.dll build/id3.dll build/id4.dll build/gltdyn.exe build/gltsta.exe

build/id%.dll: glt.c glt.def | build
	$(CC) $(CFLAGS) -shared -DDLL -DID=$* -Wl,--entry,_DllMain@12 -Wl,--enable-reloc-section -o $@ glt.c glt.def $(LIBS)
build/gltdyn.exe: glt.c | build
	$(CC) $(CFLAGS) -DDYN -Wl,--entry,_WinMainCRTStartup -o $@ glt.c $(LIBS)
build/libgltst2x.a: gltimp.def | build
	i686-w64-mingw32-dlltool -d gltimp.def -l $@
build/gltsta.exe: glt.c build/libgltst2x.a
	$(CC) $(CFLAGS) -DSTA -Wl,--entry,_WinMainCRTStartup -o $@ glt.c build/libgltst2x.a $(LIBS)
build:
	mkdir -p build
clean:
	rm -rf build
.PHONY: all clean
