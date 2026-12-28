# glide2x.ovl: Glide 2.x dla gier DOS-owych pod DOS/4GW (docs-pl/43, etap V7).
#
#   make            build/GLIDE2X.OVL
#   make test | fake | prof    niżej
#   make clean

CC      := i686-w64-mingw32-gcc
B       := build
CFLAGS  := -DG2_DOS -O2 -march=pentium2 -mtune=pentium3 -std=gnu99 -fno-strict-aliasing -ffreestanding -mcrtdll=msvcrt-os \
           -fno-asynchronous-unwind-tables -mno-stack-arg-probe -Wall -Wextra -Wno-unused-parameter \
           -Wno-missing-field-initializers -Wno-implicit-fallthrough
COMMON  := api draw lfb guutil gutex gu3df texfmt tex comb cb chipglue trace hang
DOSC    := start w32 vm hw win glue
OBJ     := $(COMMON:%=$(B)/%.o) $(DOSC:%=$(B)/dos_%.o) $(B)/entry.o
HDR     := dos.h ../g2.h ../glide2.h ../cb.h ../texfmt.h ../hang.h ../../gl/tgl.h ../../gl/texlayout.h ../../hal/tridicd.h
LINK    := $(CC) -nostdlib -s -Wl,--enable-stdcall-fixup -Wl,--disable-dynamicbase,--disable-nxcompat \
           -Wl,--enable-reloc-section -Wl,--image-base,0x400000

# Program testowy: sceny zgodności RetroGPU i nasze (../tests) razem z biblioteką w jednym programie.
CT      := ../../work/ext/RetroGPU/glide/tests/conform
CTFLAGS := $(CFLAGS) -D__USE_MINGW_ANSI_STDIO=0 -I$(B) -I../tests -I$(CT) -w
CTOBJ   := $(patsubst %,$(B)/ct/%.o,ct t_basic t_alpha t_tex t_fog t_lfb t_combine t_bench t_tmu hxd)

all: $(B)/GLIDE2X.OVL
test: $(B)/CONFORM.EXE
# Odmiana do emulatora: bez naszego układu, z obrazem na karcie VGA z QEMU.
fake: $(B)/fake/GLIDE2X.OVL $(B)/fake/CONFORM.EXE
# Odmiana z licznikiem czasu każdej funkcji Glide; wyniki w trakcie gry czyta prof.py.
prof: $(B)/prof/GLIDE2X.OVL

$(B)/%.o: ../%.c $(HDR)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c -o $@ $<
$(B)/dos_%.o: %.c $(HDR)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c -o $@ $<
$(B)/entry.o: entry.S
	@mkdir -p $(B)
	$(CC) -c -o $@ $<
$(B)/fake/hw.o: hw.c $(HDR)
	@mkdir -p $(B)/fake
	$(CC) $(CFLAGS) -DDOS_FAKE -c -o $@ $<

# Te same eksporty co w glide2x.dll, tylko grGlideInit przez start.c.
$(B)/ovl.def: ../glide2x.def
	@mkdir -p $(B)
	sed -e 's/^LIBRARY.*/LIBRARY glide2x.dll/' -e 's/= *"grGlideInit@0"/= "dosGlideInit@0"/' $< > $@
$(B)/glapi.inc: ../glide2x.def
	@mkdir -p $(B)
	sed -n 's/^ *"_\([A-Za-z0-9]*\)@\([0-9]*\)".*/F(\1, \2)/p' $< > $@

$(B)/ct/%.o: $(CT)/%.c $(B)/glapi.inc
	@mkdir -p $(B)/ct
	$(CC) $(CTFLAGS) -Dmain=ct_main -c -o $@ $<
$(B)/ct/t_tmu.o: ../tests/t_tmu.c $(B)/glapi.inc
	@mkdir -p $(B)/ct
	$(CC) $(CTFLAGS) -c -o $@ $<
$(B)/ct/hxd.o: hxd.c $(B)/glapi.inc $(HDR) ../tests/imgpack.h
	@mkdir -p $(B)/ct
	$(CC) $(CTFLAGS) -c -o $@ $<

$(B)/ovl.dll: $(OBJ) $(B)/ovl.def
	$(LINK) -shared -Wl,--entry,_ovl_entry -Wl,-Map,$(B)/ovl.map -o $@ $(OBJ) $(B)/ovl.def -lmingwex -lgcc
$(B)/fake/ovl.dll: $(B)/fake/hw.o $(OBJ) $(B)/ovl.def
	$(LINK) -shared -Wl,--entry,_ovl_entry -o $@ $(filter-out $(B)/dos_hw.o,$(OBJ)) $(B)/fake/hw.o $(B)/ovl.def -lmingwex -lgcc
$(B)/prof/stubs.S: ../glide2x.def prof.py
	@mkdir -p $(B)/prof
	python3 -I prof.py gen $< $@ $(B)/prof/ovl.def
$(B)/prof/ovl.dll: $(OBJ) $(B)/prof/stubs.S
	$(CC) -c -o $(B)/prof/stubs.o $(B)/prof/stubs.S
	$(LINK) -shared -Wl,--entry,_ovl_entry -Wl,-Map,$(B)/prof/ovl.map -o $@ $(OBJ) $(B)/prof/stubs.o $(B)/prof/ovl.def -lmingwex -lgcc
$(B)/conform.pe: $(OBJ) $(CTOBJ)
	$(LINK) -Wl,--entry,_exe_entry -o $@ $(OBJ) $(CTOBJ) -lmingwex -lgcc
$(B)/fake/conform.pe: $(B)/fake/hw.o $(OBJ) $(CTOBJ)
	$(LINK) -Wl,--entry,_exe_entry -o $@ $(filter-out $(B)/dos_hw.o,$(OBJ)) $(B)/fake/hw.o $(CTOBJ) -lmingwex -lgcc

%/GLIDE2X.OVL: %/ovl.dll ../../tools/pe2le.py
	python3 -I ../../tools/pe2le.py dll $< $@ glide2x
%/CONFORM.EXE: %/conform.pe ../../tools/pe2le.py
	python3 -I ../../tools/pe2le.py exe $< $@ conform

clean:
	rm -rf $(B)

.PHONY: all test fake prof clean
.SECONDARY:
