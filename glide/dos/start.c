/*
 * glide2x.ovl: początek i koniec pracy biblioteki.
 *
 * Ustawienia czyta dopiero pierwsze wywołanie gry, a nie wejście modułu: DOS/4GW woła je w środku wczytywania.
 */
#include "dos.h"

BOOL WINAPI DllMain(HINSTANCE inst, DWORD why, LPVOID res);
extern DWORD ovl_old21[2];
void ovl_int21(void);

void g2_dos_start(void)
{
    static int done;

    if (!done++)
        DllMain(NULL, DLL_PROCESS_ATTACH, NULL);
}

/* W grGlideInit prawdziwe sterowniki ustawiają też koprocesor. Watcom zostawia włączone wyjątki dzielenia przez
 * zero i przepełnienia, a nasze rachunki na wierzchołkach (1/w) zakładają, że są wyłączone. */
static void fpu(void)
{
    WORD cw;

    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
    cw |= 0x3F;
    __asm__ __volatile__("fnclex; fldcw %0" : : "m"(cw));
}

FX_ENTRY(void) dosGlideInit(void)
{
    g2_dos_start();
    fpu();
    grGlideInit();
}

/* Gra może skończyć bez grSstWinClose: na karcie Voodoo 1 nic złego się wtedy nie działo. */
void g2_dos_hook(int on)
{
    struct dos_r r = { 0x0204, 0x21, 0, 0, 0, 0 };
    WORD cs;
    static int hooked;

    if (on == hooked)
        return;
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    if (dos_dpmi(&r))
        return;
    if (on) {
        ovl_old21[0] = r.d;
        ovl_old21[1] = r.c & 0xFFFF;
        r.c = cs;
        r.d = (DWORD)ovl_int21;
    } else {
        if (r.d != (DWORD)ovl_int21)            /* ktoś dołożył swoje za nami */
            return;
        r.c = ovl_old21[1];
        r.d = ovl_old21[0];
    }
    r.a = 0x0205;
    r.b = 0x21;
    if (!dos_dpmi(&r))
        hooked = on;
}

void g2_dos_exit(void)
{
    if (g2.inited) {
        tgl_log("dos: koniec programu, okno %s", g2.open ? "otwarte" : "zamknięte");
        grGlideShutdown();
    }
    g2_log_close();
}
