# Nowy trid9910.dll: HAL DirectDraw/Direct3D dla Windows 98 (PE 32-bit).
# Kompilator krzyżowy MinGW-w64 (i686), bez CRT. Opis: docs/04-building-for-win98.md.
#
#   make          buduje build/trid9910.dll i sprawdza go (pe9x.py check)
#   make -j8 test sprawdza na Macu parser poleceń Direct3D (dp2.c), puste trójkąty (empty.c), tekstury (texup.c, texblt.c, texalpha.c) i start układu (kick.c)
#   make clean

CROSS   ?= i686-w64-mingw32-
CC      := $(CROSS)gcc
OBJDUMP := $(CROSS)objdump
PYTHON  ?= python3 -I

# Etap 1 (pośrednik) ładuje też oryginał pod 0xB00B0000, więc bierzemy inną bazę
# we wspólnym obszarze 0x80000000-0xBFFFFFFF.
BASE    ?= 0xB0400000

# pentium2: bez SSE (czy Win98 zachowuje rejestry XMM, sprawdzimy na Tecrze, PIII-M).
# Bez CRT: -ffreestanding, -nostdlib, własne memcpy/memset w crt.c.
CFLAGS  := -std=gnu99 -O2 -Wall -Wextra -march=pentium2 -mtune=pentium3 \
           -ffreestanding -fno-tree-loop-distribute-patterns -fno-stack-protector \
           -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-ident -fno-common \
           -I../tools/tecra
LDFLAGS := -shared -nostdlib -s \
           -Wl,--entry,_DllMain@12 \
           -Wl,--image-base,$(BASE) \
           -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4,--minor-os-version,0 \
           -Wl,--major-image-version,0,--minor-image-version,0 \
           -Wl,--file-alignment,0x200,--section-alignment,0x1000 \
           -Wl,--disable-dynamicbase,--disable-nxcompat,--enable-reloc-section \
           -Wl,--exclude-all-symbols
LIBS    := -lkernel32 -luser32 -lgcc

OBJS    := build/proxy.o build/measure.o build/newhal.o build/dp2.o build/empty.o build/texup.o build/texblt.o build/texalpha.o build/kick.o build/capture.o build/crt.o
DLL     := build/trid9910.dll

all: $(DLL) check

build/%.o: %.c measure.h newhal.h dp2.h empty.h texup.h texblt.h texalpha.h kick.h capture.h ../tools/tecra/tridev.h ../tools/tecra/tridcap.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

$(DLL): $(OBJS) trid9910.def
	$(CC) $(LDFLAGS) -o $@ $(OBJS) trid9910.def $(LIBS)
	$(PYTHON) ../tools/pe9x.py fixup $@

check: $(DLL)
	$(PYTHON) ../tools/pe9x.py check $(DLL)
	@if $(OBJDUMP) -d $(DLL) | grep -q -E '%xmm|%ymm'; then \
	    echo "BŁĄD: kod używa rejestrów SSE/AVX"; exit 1; fi

build:
	mkdir -p build

# Każdy test osobno, żeby `make -j8 test` puszczał je równolegle.
TESTCC := cc -std=gnu99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I.
TEXUPS := tests/texuptest.c texup.c texblt.c texalpha.c dp2.c
TBSMALL := -DTB_PAGE=256u -DTB_PAGES=20u -DTB_RES=8u -DTA_SETS=8u -DTA_WAYS=2u

test: test-dp2 test-empty test-kick test-guard test-texup test-texup2

test-dp2: | build
	$(TESTCC) -o build/dp2test tests/dp2test.c dp2.c -lm
	build/dp2test
test-empty: | build
	$(TESTCC) -o build/emptytest tests/emptytest.c empty.c dp2.c -lm
	build/emptytest 1 100000 & a=$$!; build/emptytest 100001 100000 && wait $$a
test-kick: | build
	$(TESTCC) -o build/kicktest tests/kicktest.c kick.c
	build/kicktest
test-guard: | build
	$(TESTCC) -o build/guardtest tests/guardtest.c dp2.c -lm
	build/guardtest 1 50000 & a=$$!; build/guardtest 50001 50000 & b=$$!; build/guardtest 100001 50000 && wait $$a && wait $$b
test-texup: | build
	$(TESTCC) $(TBSMALL) -o build/texuptest $(TEXUPS)
	build/texuptest 1 3000
test-texup2: | build
	$(TESTCC) -DDP2_MAXSTATE=3u -DTU_LOG=8u -DTU_SEEN=8u -DTU_RANGES=2u -DTU_GAP=0u -DTU_PALS=2u $(TBSMALL) -o build/texuptest2 $(TEXUPS)
	build/texuptest2 3001 3000 & a=$$!; build/texuptest2 6001 3000 && wait $$a

clean:
	rm -rf build

.PHONY: all check test test-dp2 test-empty test-kick test-guard test-texup test-texup2 clean
