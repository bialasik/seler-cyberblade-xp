# OpenGL ICD dla Windows 98 (docs/07-opengl.md): rdzeń Mesy 7.8.2 i nasze warstwy.
# Źródła Mesy: scripts/fetch-mesa.sh (work/ext/Mesa-7.8.2), łatki z gl/mesa-patches/.
#
#   make            build/tridgl.dll (etap G0: Mesa z rasteryzacją programową jako ICD)
#   make clean

MESA    ?= ../work/ext/Mesa-7.8.2
M       := $(MESA)/src/mesa
CC      := i686-w64-mingw32-gcc
AR      := i686-w64-mingw32-ar
B       := build

include $(M)/sources.mak

# Kod kompilowany bez SSE (Windows 98 może nie zapisywać rejestrów XMM); asembler SSE
# Mesy włącza się tylko po wykryciu obsługi przez procesor i system (x86/common_x86.c).
ARCH    := -march=pentium2 -mtune=pentium3
CFLAGS  := -O2 $(ARCH) -std=gnu99 -fno-strict-aliasing -fcommon -fno-exceptions \
           -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration \
           -Wno-error=int-conversion -Wno-error=return-mismatch -Wno-error=implicit-int -fpermissive -w \
           -DBUILD_GL32 -D_DLL -DMESA_MINWARN -DNDEBUG -DUSE_EXTERNAL_DXTN_LIB=1 \
           -DUSE_X86_ASM -DUSE_MMX_ASM -DUSE_SSE_ASM -DUSE_3DNOW_ASM -DUSE_MGL_NAMESPACE \
           -I$(B)/gen -I$(MESA)/include -I$(M) -I$(M)/main -I$(M)/glapi
CFLAGS  += -mcrtdll=msvcrt-os
# Ścieżki źródeł w __FILE__ (asercje Mesy) bez katalogu domowego budującego.
CFLAGS  += -fmacro-prefix-map=$(abspath $(MESA))=mesa -fmacro-prefix-map=$(CURDIR)/=gl/
ASFLAGS := $(CFLAGS) -x assembler-with-cpp
LDFLAGS := -shared -nostdlib -mcrtdll=msvcrt-os -s \
           -Wl,--entry,_DllMain@12 -Wl,--enable-stdcall-fixup -Wl,--kill-at \
           -Wl,--image-base,0x64000000 -Wl,-Map,$(B)/tridgl.map \
           -Wl,--disable-dynamicbase,--disable-nxcompat,--enable-reloc-section \
           -Wl,--major-subsystem-version,4 -Wl,--minor-subsystem-version,0 \
           -Wl,--major-os-version,4 -Wl,--minor-os-version,0 -Wl,--subsystem,windows:4.0
LIBS    := -ldxguid -lmingwex -lmsvcrt-os -lgcc -lmingwex -lmsvcrt-os -lkernel32 -luser32 -lgdi32

# Rdzeń bez kompilatora GLSL (slang): Quake 3 i sterowniki klasy TNT2 go nie potrzebują,
# a jego biblioteki wbudowanych funkcji wymagają osobnego narzędzia; zaślepki w glsl_stub.c.
CORE_C  := $(MAIN_SOURCES) $(MATH_SOURCES) $(MATH_XFORM_SOURCES) $(VBO_SOURCES) \
           $(TNL_SOURCES) $(SHADER_SOURCES) $(SWRAST_SOURCES) $(SWRAST_SETUP_SOURCES) \
           $(COMMON_DRIVER_SOURCES) $(GLAPI_SOURCES) \
           x86/common_x86.c x86/x86_xform.c x86/3dnow.c x86/sse.c x86/rtasm/x86sse.c
CORE_S  := $(X86_SOURCES) $(X86_API)

CORE_O  := $(addprefix $(B)/mesa/,$(CORE_C:.c=.o) $(CORE_S:.S=.o))
OWN_O   := $(B)/icd.o $(B)/pbuffer.o $(B)/coverage.o $(B)/cpuprof.o $(B)/swctx.o $(B)/surf.o $(B)/hw.o $(B)/hang.o $(B)/hwtri.o $(B)/hwtex.o $(B)/crt9x.o $(B)/glsl_stub.o

PATCHED := $(MESA)/.tridgl-patched
PATCHES := $(sort $(wildcard mesa-patches/*.patch))

all: $(B)/tridgl.dll

# Każda łatka nakładana raz na rozpakowane źródła (znacznik .tridgl-NAZWA w $(MESA)).
# Zmiana łatki już nałożonej: rozpakuj Mesę od nowa (scripts/fetch-mesa.sh).
$(MESA)/.tridgl-%: mesa-patches/%.patch
	@test -d $(M) || { echo "brak $(MESA): uruchom scripts/fetch-mesa.sh"; exit 1; }
	@echo "łatka $<"
	patch -s -N -p1 -d $(MESA) < $<
	touch $@

# Łatki po kolei także przy make -j: część zmienia te same pliki i równoległe nakładanie gubi zmiany.
PREV :=
$(foreach p,$(PATCHES:mesa-patches/%.patch=$(MESA)/.tridgl-%),$(if $(PREV),$(eval $p: | $(PREV)))$(eval PREV := $p))

$(PATCHED): $(patsubst mesa-patches/%.patch,$(MESA)/.tridgl-%,$(PATCHES))
	@test -d $(M) || { echo "brak $(MESA): uruchom scripts/fetch-mesa.sh"; exit 1; }
	touch $@

$(B)/gen/matypes.h: gen_matypes.py $(PATCHED)
	mkdir -p $(dir $@)
	python3 -I gen_matypes.py $(MESA) $(CC) $@ $(filter-out -I$(B)/gen,$(CFLAGS))

$(B)/mesa/%.o: $(M)/%.c $(PATCHED)
	@mkdir -p $(dir $@)
	@echo "CC $*.c"
	@$(CC) $(CFLAGS) -c -o $@ $<

$(B)/mesa/%.o: $(M)/%.S $(PATCHED) $(B)/gen/matypes.h
	@mkdir -p $(dir $@)
	@echo "AS $*.S"
	@$(CC) $(ASFLAGS) -c -o $@ $<

$(B)/%.o: %.c $(PATCHED)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OWN_O): tgl.h
$(B)/coverage.o $(B)/hwtri.o: overdraw.h
$(B)/hwtri.o $(B)/hwtex.o: alphaband.h zbound.h
$(B)/hwtri.o: front.h zbound.h zband.h tricmd.h texstrip.h sqband.h
# Prywatna diagnostyka Quake III, osobne katalogi wynikowe (docs/35).
ifneq ($(filter probe scan,$(WORLD)),)
ifeq ($(B),build)
$(error WORLD wymaga osobnego katalogu B)
endif
$(OWN_O): CFLAGS += -include ../tools/tecra/q3/worldprobe.h
$(OWN_O): ../tools/tecra/q3/worldprobe.h
$(B)/hwtri.o: ../tools/tecra/q3/worldprobe.inc
ifeq ($(WORLD),scan)
$(B)/hwtri.o: CFLAGS += -DTGL_WORLD_SCAN
endif
endif
$(B)/hw.o: ../hal/tridicd.h ../hal/w16lock.h
$(B)/hang.o: ../hal/tridicd.h
# hw.c jest też w Glide, które ma własny reset układu zamiast hang.c.
$(B)/hw.o: CFLAGS += -DTGL_ICD $(if $(LISTCHECK),-DTGL_LISTCHECK)      # LISTCHECK=1: wersja próbna, lcheck.h
$(B)/hw.o: lcheck.h
$(B)/swctx.o $(B)/surf.o $(B)/hwtri.o $(B)/hwtex.o: surf.h
$(B)/swctx.o $(B)/hwtri.o: hwtri.h
$(B)/icd.o $(B)/swctx.o $(B)/hwtri.o $(B)/hw.o $(B)/hwtex.o $(B)/cpuprof.o: cpuprof.h
$(B)/swctx.o $(B)/hwtri.o $(B)/hwtex.o: hwtex.h texlayout.h corners.h alphaclip.h

$(B)/libmesacore.a: $(CORE_O)
	rm -f $@
	$(AR) rcs $@ $^

# Bez startu CRT MinGW (dllcrt2.o ciągnie TLS, którego Win98 nie obsługuje
# w bibliotekach ładowanych przez LoadLibrary): własny DllMain jako wejście,
# funkcje C z msvcrt.dll systemu (msvcrt-os) i statycznej libmingwex.
$(B)/tridgl.dll: $(OWN_O) $(B)/libmesacore.a tridgl.def
	$(CC) $(LDFLAGS) -o $@ $(OWN_O) $(B)/libmesacore.a tridgl.def $(LIBS)
	python3 -I ../tools/pe9x.py fixup-icd $@
	python3 -I ../tools/pe9x.py check-icd $@

clean:
	rm -rf $(B)

.PHONY: all clean
