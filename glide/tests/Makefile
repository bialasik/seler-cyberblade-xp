# CONFORM.EXE: testy zgodności Glide z RetroGPU (scripts/fetch-retrogpu.sh) dla Win98.
CT      ?= ../../work/ext/RetroGPU/glide/tests/conform
CC      := i686-w64-mingw32-gcc
B       := build
CFLAGS  := -O2 -march=pentium2 -mtune=pentium3 -std=gnu99 -fno-strict-aliasing -mcrtdll=msvcrt-os \
           -Wno-unknown-pragmas -I$(B) -I. -I$(CT)
LDFLAGS := -nostdlib -mcrtdll=msvcrt-os -s -Wl,--entry,_WinMainCRTStartup -Wl,--subsystem,windows:4.0 \
           -Wl,--major-os-version,4 -Wl,--minor-os-version,0 -Wl,--disable-dynamicbase,--disable-nxcompat
LIBS    := -lmingwex -lmsvcrt-os -lgcc -lmingwex -lmsvcrt-os -lkernel32 -luser32 -lgdi32
SRC     := ct t_basic t_alpha t_tex t_fog t_lfb t_combine t_bench
OBJ     := $(SRC:%=$(B)/%.o) $(B)/hx.o $(B)/t_tmu.o $(B)/ct3.o $(B)/ct1.o $(B)/texfmt.o $(B)/crt9x.o

all: $(B)/conform.exe $(B)/glrule.exe $(B)/glrules.exe $(B)/steer.exe $(B)/keyinj.vxd $(B)/sdkrun.exe

$(B)/glapi.inc: ../glide2x.def
	@mkdir -p $(B)
	sed -n 's/^ *"_\([A-Za-z0-9]*\)@\([0-9]*\)".*/F(\1, \2)/p' $< > $@

$(B)/%.o: $(CT)/%.c $(B)/glapi.inc hx.h glbind.h ../glide2.h
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/ct.o: CFLAGS += -Dmain=ct_main
$(B)/hx.o: hx.c $(B)/glapi.inc hx.h imgpack.h glbind.h ../glide2.h
	$(CC) $(CFLAGS) -Wall -c -o $@ $<
$(B)/t_tmu.o: t_tmu.c $(B)/glapi.inc hx.h glbind.h ../glide2.h
	$(CC) $(CFLAGS) -Wall -c -o $@ $<
$(B)/ct3.o: ct3.c $(B)/glapi.inc hx.h glbind.h ../glide2.h ../glide3.h ../g2.h ../gutex.c
	$(CC) $(CFLAGS) -Wall -c -o $@ $<
$(B)/ct1.o: ct1.c $(B)/glapi.inc hx.h glbind.h ../glide2.h
	$(CC) $(CFLAGS) -Wall -c -o $@ $<
$(B)/texfmt.o: ../texfmt.c ../texfmt.h ../g2.h
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/crt9x.o: ../../gl/crt9x.c
	$(CC) $(CFLAGS) -w -c -o $@ $<

$(B)/conform.exe: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LIBS)
	python3 -I ../../tools/pe9x.py fixup-exe $@

$(B)/glrule.exe: t_rule.c
	$(CC) $(CFLAGS) -Wall $(LDFLAGS) -o $@ $< -lkernel32
	python3 -I ../../tools/pe9x.py fixup-exe $@ >/dev/null
$(B)/glrules.exe: t_rule.c ../build/glide2x.dll
	$(CC) $(CFLAGS) -Wall -DON_IMPORT $(LDFLAGS) -o $@ $< ../build/glide2x.dll -lkernel32
	python3 -I ../../tools/pe9x.py fixup-exe $@ >/dev/null
$(B)/steer.exe: steer.c
	$(CC) $(CFLAGS) -Wall $(LDFLAGS) -o $@ $< $(LIBS)
	python3 -I ../../tools/pe9x.py fixup-exe $@ >/dev/null
$(B)/sdkrun.exe: sdkrun.c imgpack.h
	$(CC) $(CFLAGS) -Wall $(LDFLAGS) -o $@ $< $(LIBS)
	python3 -I ../../tools/pe9x.py fixup-exe $@ >/dev/null
$(B)/keyinj.vxd: keyinj.s ../../tools/mkvxd.py
	@mkdir -p $(B)
	i686-w64-mingw32-as --32 -o $(B)/keyinj.o $<
	i686-w64-mingw32-objcopy -O binary -j .text $(B)/keyinj.o $(B)/keyinj.bin
	python3 -I ../../tools/mkvxd.py $(B)/keyinj.bin $@ KEYINJ "KEYINJ - key injection for STEER" 18

clean:
	rm -rf $(B)
.PHONY: all clean
