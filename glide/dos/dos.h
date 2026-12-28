/*
 * glide2x.ovl: Glide 2.x dla gier DOS-owych (docs-pl/43, etap V7).
 *
 * Te same pliki co w glide2x.dll (api, draw, lfb, tex, comb, cb i reszta), a pod nimi zamiast Windows i naszego
 * HAL-a ten katalog: w32.c (kilkanaście funkcji Win32 na DPMI i INT 21h), hw.c (układ i listy komend wprost ze
 * zwykłej pamięci), win.c (tryb ekranu przez VESA, bufory w pamięci karty). Program pod DOS/4GW widzi pamięć
 * płasko od zera, więc adres liniowy z DPMI jest zwykłym wskaźnikiem.
 */
#ifndef GLIDE_DOS_H
#define GLIDE_DOS_H

#include "../g2.h"

/* Rejestry przerwania trybu rzeczywistego (DPMI 0300h). */
struct dos_rm {
    DWORD edi, esi, ebp, zero, ebx, edx, ecx, eax;
    WORD fl, es, ds, fs, gs, ip, cs, sp, ss;
} __attribute__((packed));

struct dos_r { DWORD a, b, c, d, si, di; };

/* w32.c */
int   dos_dpmi(struct dos_r *r);                /* INT 31h, ES = DS; 0: udane */
int   dos_int(int nr, struct dos_rm *r);        /* przerwanie trybu rzeczywistego */
void *dos_alloc(DWORD bytes);                   /* DPMI 0501h: wyrównane do 4 KB, wyzerowane; NULL: brak */
void  dos_free(void *p);
void *dos_map(DWORD phys, DWORD size);          /* pamięć karty pod adresem liniowym */
void *dos_low(DWORD bytes, WORD *seg);          /* pamięć poniżej 1 MB; zostaje do końca programu */
const char *dos_env(const char *name);
const char *dos_cmdline(void);
int   dos_windows(void);                        /* okno DOS w Windows: kartą rządzi sterownik Windows */

/* vm.c: okno DOS pod Windows */
int   vm_vds(void);                             /* Windows podaje adresy fizyczne (VDS) */
DWORD vm_lists(int n, DWORD max, BYTE **page, DWORD *phys);
void  vm_lists_free(void);
DWORD vm_pci(int bus, int dev, int fn, int reg);

/* start.c */
void  g2_dos_start(void);
FX_ENTRY(void) dosGlideInit(void);
void  g2_dos_hook(int on);                      /* przechwycenie końca programu */

/* hw.c */
int   dos_probe(void);                          /* karta jest i wolno jej użyć */
BYTE  dos_vga_rd(WORD port, BYTE idx);          /* rejestr VGA przez lustro w MMIO (0x3C4, 0x3CE, 0x3D4) */
void  dos_vga_wr(WORD port, BYTE idx, BYTE v);
BYTE *dos_mmio(void);
int   dos_vblank(void);                         /* trwa powrót pionowy */
int   dos_engine_on(void);                      /* po ustawieniu trybu: MMIO i silnik */
void  dos_engine_off(void);                     /* przed wywołaniem BIOS-u karty */

static inline BYTE dos_inb(WORD p)
{
    BYTE v;
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void dos_outb(WORD p, BYTE v) { __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"(p)); }
static inline DWORD dos_ind(WORD p)
{
    DWORD v;
    __asm__ __volatile__("inl %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}
static inline void dos_outd(WORD p, DWORD v) { __asm__ __volatile__("outl %0, %1" : : "a"(v), "Nd"(p)); }

#endif
