/*
 * tridgl.dll: dwie funkcje biblioteki startowej MinGW, których potrzebuje
 * statyczna libmingwex, a których nie bierzemy z dllcrt2.o (patrz Makefile).
 */
#include <windows.h>

void tgl_run_atexit(void);

#define MAX_ATEXIT 16

static void (*g_atexit[MAX_ATEXIT])(void);
static LONG g_natexit;

/* W DLL-u atexit oznacza "przy wyładowaniu biblioteki"; woła je DllMain. */
int atexit(void (*fn)(void))
{
    LONG i = InterlockedIncrement(&g_natexit) - 1;

    if (i >= MAX_ATEXIT) {
        InterlockedDecrement(&g_natexit);
        return -1;
    }
    g_atexit[i] = fn;
    return 0;
}

void tgl_run_atexit(void)
{
    while (g_natexit > 0) {
        void (*fn)(void) = g_atexit[--g_natexit];
        if (fn)
            fn();
    }
}

/* Funkcje matematyczne zgłaszają błąd dziedziny przez _matherr aplikacji;
 * w sterowniku wynik (NaN, inf) wystarcza. */
void __mingw_raise_matherr(int type, const char *name, double a1, double a2,
                           double result)
{
    (void)type; (void)name; (void)a1; (void)a2; (void)result;
}
