# Glide 2.x dla Windows 98 (docs-pl/43-plan-glide.md): glide2x.dll rysująca wprost listami układu.
#
#   make            build/glide2x.dll
#   make clean

CC      := i686-w64-mingw32-gcc
RC      := i686-w64-mingw32-windres
B       := build

ARCH    := -march=pentium2 -mtune=pentium3
CFLAGS  := -O2 $(ARCH) -std=gnu99 -fno-strict-aliasing -mcrtdll=msvcrt-os \
           -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-implicit-fallthrough
# hw.c i crt9x.c to pliki ICD (gl/), kompilowane tak jak tam.
GLFLAGS := -O2 $(ARCH) -std=gnu99 -fno-strict-aliasing -mcrtdll=msvcrt-os -w
LDFLAGS := -shared -nostdlib -mcrtdll=msvcrt-os -s \
           -Wl,--entry,_DllMain@12 -Wl,--enable-stdcall-fixup \
           -Wl,--image-base,0x65000000 -Wl,-Map,$(B)/glide2x.map \
           -Wl,--disable-dynamicbase,--disable-nxcompat,--enable-reloc-section \
           -Wl,--major-subsystem-version,4 -Wl,--minor-subsystem-version,0 \
           -Wl,--major-os-version,4 -Wl,--minor-os-version,0 -Wl,--subsystem,windows:4.0
LIBS    := -ldxguid -lmingwex -lmsvcrt-os -lgcc -lmingwex -lmsvcrt-os -lkernel32 -luser32 -lgdi32

SRC     := api.c draw.c lfb.c guutil.c gutex.c gu3df.c texfmt.c tex.c comb.c cb.c win.c chipglue.c hang.c replay.c rules.c trace.c
OBJ     := $(addprefix $(B)/,$(SRC:.c=.o)) $(B)/gl_hw.o $(B)/gl_crt9x.o $(B)/glide2x_rc.o

all: $(B)/glide2x.dll

$(B)/%.o: %.c ../gl/texlayout.h g2.h glide2.h cb.h texfmt.h apiscan.h hang.h ../gl/tgl.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/gl_%.o: ../gl/%.c ../gl/tgl.h ../gl/cpuprof.h ../hal/tridicd.h ../hal/w16lock.h
	@mkdir -p $(B)
	$(CC) $(GLFLAGS) -c -o $@ $<

$(B)/%_rc.o: %.rc
	@mkdir -p $(B)
	$(RC) -o $@ $<

$(B)/glide2x.dll: $(OBJ) glide2x.def
	$(CC) $(LDFLAGS) -o $@ $(OBJ) glide2x.def $(LIBS)
	python3 -I ../tools/pe9x.py fixup-glide $@
	python3 -I ../tools/pe9x.py check-glide $@

clean:
	rm -rf $(B)

.PHONY: all clean
