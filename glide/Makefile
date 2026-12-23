# Glide dla Windows 98 (docs-pl/43-plan-glide.md): glide2x.dll, glide3x.dll i glide.dll (2.1.1) rysujące wprost
# listami układu.
#
#   make            trzy biblioteki w build/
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
           -Wl,--disable-dynamicbase,--disable-nxcompat,--enable-reloc-section \
           -Wl,--major-subsystem-version,4 -Wl,--minor-subsystem-version,0 \
           -Wl,--major-os-version,4 -Wl,--minor-os-version,0 -Wl,--subsystem,windows:4.0
LIBS    := -ldxguid -lmingwex -lmsvcrt-os -lgcc -lmingwex -lmsvcrt-os -lkernel32 -luser32 -lgdi32

SRC     := api.c draw.c lfb.c guutil.c gutex.c gu3df.c texfmt.c tex.c comb.c cb.c win.c chipglue.c hang.c replay.c rules.c trace.c
OBJ     := $(addprefix $(B)/,$(SRC:.c=.o)) $(B)/gl_hw.o $(B)/gl_crt9x.o
# glide3x.dll: ten sam rdzeń, api.c z GLIDE3X (tożsamość 3.x) i glide3.c zamiast eksportów, które się różnią.
OBJ3    := $(filter-out $(B)/api.o,$(OBJ)) $(B)/api3.o $(B)/glide3.o

# glide.dll: rdzeń 2.x i dziesięć starszych funkcji.
OBJ1    := $(OBJ) $(B)/glide1.o

all: $(B)/glide2x.dll $(B)/glide3x.dll $(B)/glide.dll

HDR     := ../gl/texlayout.h g2.h glide2.h glide3.h cb.h texfmt.h apiscan.h hang.h ../gl/tgl.h

$(B)/%.o: %.c $(HDR)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/api3.o: api.c $(HDR)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -DGLIDE3X -c -o $@ $<

$(B)/gl_%.o: ../gl/%.c ../gl/tgl.h ../gl/cpuprof.h ../hal/tridicd.h ../hal/w16lock.h
	@mkdir -p $(B)
	$(CC) $(GLFLAGS) -c -o $@ $<

$(B)/%_rc.o: %.rc
	@mkdir -p $(B)
	$(RC) -o $@ $<

$(B)/glide2x.dll: $(OBJ) $(B)/glide2x_rc.o glide2x.def
	$(CC) $(LDFLAGS) -Wl,--image-base,0x65000000,-Map,$(B)/glide2x.map -o $@ $(OBJ) $(B)/glide2x_rc.o glide2x.def $(LIBS)
	python3 -I ../tools/pe9x.py fixup-glide $@
	python3 -I ../tools/pe9x.py check-glide $@

$(B)/glide3x.dll: $(OBJ3) $(B)/glide3x_rc.o glide3x.def
	$(CC) $(LDFLAGS) -Wl,--image-base,0x66000000,-Map,$(B)/glide3x.map -o $@ $(OBJ3) $(B)/glide3x_rc.o glide3x.def $(LIBS)
	python3 -I ../tools/pe9x.py fixup-glide $@
	python3 -I ../tools/pe9x.py check-glide3 $@

$(B)/glide.dll: $(OBJ1) $(B)/glide1_rc.o glide1.def
	$(CC) $(LDFLAGS) -Wl,--image-base,0x67000000,-Map,$(B)/glide1.map -o $@ $(OBJ1) $(B)/glide1_rc.o glide1.def $(LIBS)
	python3 -I ../tools/pe9x.py fixup-glide $@
	python3 -I ../tools/pe9x.py check-glide1 $@

clean:
	rm -rf $(B)

.PHONY: all clean
