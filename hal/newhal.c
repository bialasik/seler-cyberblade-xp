/*
 * Tryb new pośrednika: nasze implementacje callbacków, które sterują układem
 * (docs/06-tryb-new.md). Oryginał zostaje przy DriverInit, stertach i powierzchniach.
 *
 * Etap N0 (ten plik): kontrola wersji oryginału, przełączniki z HAL.INI, liczenie
 * kontekstów D3D oryginału (kto jest właścicielem silnika), czekanie na rejestr z limitem
 * czasu i bajty stanu w G. Implementacje Blt, Lock, Flip i statusów dochodzą w etapie N1.
 *
 * Kod własny, bez kodu Tridenta. Rejestry i pola G opisuje docs/03-analiza-sterownika-win98.md.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include <ddrawi.h>
#include <d3dhal.h>
#include <stddef.h>
#include "tridev.h"
#include "measure.h"
#include "newhal.h"

#define MODE_FILE "C:\\TRIDTEST\\HAL.INI"

/* Oryginał, dla którego opisane są pola G i zachowanie: HAL 6.50.6046 z pakietu Toshiby. */
#define ORIG_TIMESTAMP  0x3A778660u
#define ORIG_IMAGESIZE  0x00069000u

/* Pola G (docs/03). */
#define G_MMIO    0x4C                      /* liniowy adres MMIO */
#define G_FLAGS56 0x56                      /* bit 0: Windows w tle, bit 10: pamięć VGA u DOS-a */
#define G_BUSY    0x88                      /* bajt „silnik zajęty” (flaga dla VDD) */

/* Rejestry stanu (docs/03). */
#define R_STATUS  0x2120
#define R_LIST    0x2370
#define R_ENGINE  0x2800

/* Stan we wspólnej sekcji: callbacki przychodzą z różnych procesów. */
static BYTE *g_G;
static volatile BYTE *g_mmio;
static DWORD g_groups;                      /* NEW_*, z HAL.INI */
static volatile LONG g_contexts;            /* żywe konteksty D3D oryginału */
static unsigned long long g_cyc_ms;         /* cykle RDTSC na milisekundę */

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD rd(DWORD reg)
{
    return *(volatile DWORD *)(g_mmio + reg);
}

/* ---------- silnik: dostęp, czekanie ----------
 * Funkcje inline, bo do etapu N1 część z nich nie ma jeszcze wywołań. */

/* Czy wolno teraz dotykać układu: nie, gdy Windows jest w tle albo pamięć VGA ma DOS. */
static inline int eng_allowed(void)
{
    return !(*(volatile DWORD *)(g_G + G_FLAGS56) & 0x401);
}

/* Bajt G+0x88 na czas zapisu rejestrów: VDD nie przełączy wtedy ekranu (docs/03, mini-VDD). */
static inline void eng_enter(void)
{
    *(volatile BYTE *)(g_G + G_BUSY) = 0xFF;
}

static inline void eng_leave(void)
{
    *(volatile BYTE *)(g_G + G_BUSY) = 0;
}

/* Czeka, aż (rejestr & mask) == want, najwyżej ms milisekund. 0: spełnione, -1: limit
 * (zdarzenie TRIDEV_T_TIMEOUT z rejestrami stanu). */
static inline int eng_wait(DWORD reg, DWORD mask, DWORD want, DWORD ms)
{
    unsigned long long t0, limit;

    if ((rd(reg) & mask) == want)
        return 0;
    t0 = rdtsc();
    limit = g_cyc_ms * ms;
    while ((rd(reg) & mask) != want)
        if (rdtsc() - t0 > limit) {
            measure_event(TRIDEV_T_TIMEOUT, rd(R_STATUS), rd(R_LIST), rd(R_ENGINE), reg);
            return -1;
        }
    return 0;
}

/* Czeka na koniec naszej pracy na układzie, zanim silnik przejmie oryginał albo GDI.
 * W etapie N0 nie zlecamy układowi nic, więc nie ma na co czekać. */
static void new_quiesce(void)
{
}

/* ---------- konteksty D3D: kto jest właścicielem silnika ---------- */

/* Dopóki istnieje kontekst D3D oryginału, silnikiem rządzi oryginał (docs/06). Liczymy
 * konteksty we własnych opakowaniach, nie ze zmiennej oryginału. */
static DWORD impl_context_create(void *data, CB1 orig)
{
    D3DHAL_CONTEXTCREATEDATA *d = data;
    DWORD r;

    new_quiesce();
    r = orig(data);
    if (r == DDHAL_DRIVER_HANDLED && d->ddrval == DD_OK)
        __atomic_add_fetch(&g_contexts, 1, __ATOMIC_RELAXED);
    return r;
}

/* Oryginał opróżnia w ContextDestroy cały swój pierścień list (docs/06), więc po ostatnim
 * kontekście silnik wraca do nas bez dodatkowego czekania. */
static DWORD impl_context_destroy(void *data, CB1 orig)
{
    D3DHAL_CONTEXTDESTROYDATA *d = data;
    DWORD r = orig(data);

    if (r == DDHAL_DRIVER_HANDLED && d->ddrval == DD_OK && g_contexts > 0)
        __atomic_sub_fetch(&g_contexts, 1, __ATOMIC_RELAXED);
    return r;
}

/* ---------- tablica podmian ---------- */

#define FIELD(type, member) (offsetof(type, member) / 4)

static const struct {
    DWORD id;
    DWORD group;                            /* 0: zawsze w trybie new */
    IMPL impl;
} k_impl[] = {
    { TRIDEV_ID(TRIDEV_TAB_D3D, FIELD(D3DHAL_CALLBACKS, ContextCreate)), 0, impl_context_create },
    { TRIDEV_ID(TRIDEV_TAB_D3D, FIELD(D3DHAL_CALLBACKS, ContextDestroy)), 0, impl_context_destroy },
};

IMPL new_impl_for(DWORD id)
{
    unsigned k;

    if (!g_G)
        return NULL;
    for (k = 0; k < sizeof k_impl / sizeof k_impl[0]; k++)
        if (k_impl[k].id == id && (!k_impl[k].group || (g_groups & k_impl[k].group)))
            return k_impl[k].impl;
    return NULL;
}

DWORD new_groups(void)
{
    return g_groups;
}

/* ---------- inicjalizacja ---------- */

/* Czy załadowany oryginał to wersja, dla której opisane jest jego zachowanie. */
static int original_known(HMODULE m)
{
    BYTE *base = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);

    return nt->FileHeader.TimeDateStamp == ORIG_TIMESTAMP
        && nt->OptionalHeader.SizeOfImage == ORIG_IMAGESIZE;
}

/* Cykle RDTSC na milisekundę, z licznika wydajności (2 ms czekania). Zmiana taktowania
 * (SpeedStep) przesuwa limity czekania najwyżej kilkukrotnie, co tu nie przeszkadza. */
static unsigned long long calibrate(void)
{
    LARGE_INTEGER f, a, b;
    unsigned long long t0, t1;

    if (!QueryPerformanceFrequency(&f) || !f.QuadPart)
        return 1000000;                     /* 1 GHz: limity najwyżej trochę za krótkie */
    QueryPerformanceCounter(&a);
    t0 = rdtsc();
    do
        QueryPerformanceCounter(&b);
    while ((b.QuadPart - a.QuadPart) * 500 < f.QuadPart);
    t1 = rdtsc();
    return (t1 - t0) * (unsigned long long)f.QuadPart / ((b.QuadPart - a.QuadPart) * 1000);
}

static DWORD read_groups(void)
{
    static const struct { const char *key; DWORD bit; } k[] = {
        { "blt", NEW_BLT }, { "lock", NEW_LOCK }, { "flip", NEW_FLIP }, { "status", NEW_STATUS },
    };
    DWORD g = 0;
    unsigned i;

    for (i = 0; i < sizeof k / sizeof k[0]; i++)
        if (GetPrivateProfileIntA("new", k[i].key, 1, MODE_FILE))
            g |= k[i].bit;
    return g;
}

int new_init(HMODULE original, BYTE *g)
{
    if (g_G)
        return 0;                           /* drugi DriverInit (np. po zmianie trybu) */
    if (!original_known(original) || !g)
        return -1;
    g_mmio = *(volatile BYTE **)(g + G_MMIO);
    if (!g_mmio)
        return -2;
    g_cyc_ms = calibrate();
    g_groups = read_groups();
    g_G = g;
    return 0;
}
