# Programy testowe dla stanowiska na Tecrze (Windows 98, PE 32-bit, bez CRT).
# Opis: docs/05-testing-on-the-tecra.md.
#
#   make          buduje build/ddtest.exe, build/d3dbench.exe, build/engtest.exe, build/fliptest.exe
#               build/gdistres.exe, build/capdump.exe, build/listtest.exe i build/glbench.exe,
#               sprawdza je
#   make clean

CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
OBJDUMP := $(CROSS)objdump
OBJCOPY := $(CROSS)objcopy
PYTHON  ?= python3 -I
ROOT    := ../../..

CFLAGS  := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -mtune=pentium3 \
           -ffreestanding -fno-tree-loop-distribute-patterns -fno-stack-protector \
           -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fno-common \
           -I..
LDFLAGS := -nostdlib -s \
           -Wl,--entry,_WinMainCRTStartup \
           -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4,--minor-os-version,0 \
           -Wl,--major-image-version,0,--minor-image-version,0 \
           -Wl,--file-alignment,0x200,--section-alignment,0x1000 \
           -Wl,--disable-dynamicbase,--disable-nxcompat
LIBS    := -lddraw -ldxguid -lopengl32 -lgdi32 -luser32 -lkernel32 -lgcc

EXES    := build/ddtest.exe build/ddaccel.exe build/d3dbench.exe build/engtest.exe build/fliptest.exe build/blttex.exe build/alpha0.exe build/bltlag.exe build/blendtst.exe build/edgetst.exe build/emptytst.exe build/pagelock.exe \
           build/gdistres.exe build/capdump.exe build/listtest.exe build/glbench.exe \
           build/stateswp.exe build/w16test.exe build/mmioscan.exe build/vgaregs.exe build/bus128.exe build/agp128.exe build/agpctl.exe build/listfb.exe build/arbtest.exe build/tricost.exe build/pipetest.exe build/framebench.exe build/tribench.exe build/eipprof.exe build/zcaps.exe build/texcache.exe build/gldprobe.exe build/gltexcp.exe build/gpuwd.exe build/marktick.exe build/tnlcaps.exe build/tlprobe.exe build/geoprobe.exe build/vbtrace.exe \
           build/logwait.exe build/mklink.exe build/fpart.exe build/pslist.exe build/agpinfo.exe build/pcihdr.exe build/pciw.exe build/wctest.exe build/mtrrrd.exe build/t76go.exe build/w2dtest.exe build/scltest.exe build/gpubusy.exe build/fbdump.exe build/d3dhang.exe build/opprobe.exe build/texscale.exe build/gammatst.exe

all: $(EXES) build/tridmsr.vxd check

build/d3dbench.o: vbbench.h
build/glbench.o: glb32.inc
build/d3dbench.exe: LIBS += -ladvapi32
build/t76go.exe: LIBS += -lwsock32
build/gpubusy.exe build/eipprof.exe: LIBS += -lwinmm
build/mklink.exe: LIBS += -lole32 -luuid -lshell32
build/listtest.o build/agp128.o build/agpctl.o build/listfb.o build/tricost.o build/pipetest.o build/framebench.o build/tribench.o build/texcache.o build/gldprobe.o build/tlprobe.o build/geoprobe.o build/vbtrace.o: agplist.h
build/geoprobe.o build/vbtrace.o build/tricost.o: geotarget.h
build/gltexcp.o build/gpuwd.o build/d3dhang.o: gpureset.h

build/%.o: %.c bench.h ../tridev.h ../tridcap.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

# TRIDMSR.VXD (odczyt MTRR, PAT i tablic stron, zmiana typu jednego MTRR; docs/33, D7): kod z tridmsr.s jako
# jeden obiekt LE, poprawka adresu procedury sterującej w DDB (offset 0x18).
build/tridmsr.vxd: tridmsr.s $(ROOT)/tools/mkvxd.py | build
	$(CC) -c -o build/tridmsr.o tridmsr.s
	$(OBJCOPY) -O binary -j .text build/tridmsr.o build/tridmsr.bin
	$(PYTHON) $(ROOT)/tools/mkvxd.py build/tridmsr.bin $@ TRIDMSR "TRIDMSR - MTRR and page table tool" 18

build/crt.o: $(ROOT)/hal/crt.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

# Próbna pętla trójkątów (docs/46, p. 3i).
build/tri.o build/tribench.o: tri.h tri.inc
build/tribench.exe: build/tri.o build/empty.o build/dp2.o
build/emptytst.exe: build/empty.o build/dp2.o
build/emptytst.o build/tribench.o build/empty.o build/dp2.o: $(ROOT)/hal/empty.h $(ROOT)/hal/dp2.h
build/empty.o build/dp2.o: build/%.o: $(ROOT)/hal/%.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/%.exe: build/%.o build/bench.o build/crt.o
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)
	$(PYTHON) $(ROOT)/tools/pe9x.py fixup-exe $@

check: $(EXES)
	@for e in $(EXES); do $(PYTHON) $(ROOT)/tools/pe9x.py check-exe $$e || exit 1; done
	@if $(OBJDUMP) -d $(filter-out build/tribench.exe,$(EXES)) | grep -q -E '%xmm|%ymm'; then \
	    echo "BŁĄD: kod używa rejestrów SSE/AVX"; exit 1; fi

build:
	mkdir -p build

clean:
	rm -rf build

.PHONY: all check clean
.SECONDARY:
