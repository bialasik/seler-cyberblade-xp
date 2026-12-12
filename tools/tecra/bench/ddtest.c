/*
 * DDTEST.EXE: prosty test DirectDraw dla stanowiska na Tecrze (docs/05-testy-na-tecrze.md).
 *
 * Daje ruch w HAL-u, żeby tryb measure pośrednika miał co mierzyć, i mierzy czasy po
 * stronie aplikacji. Pracuje w oknie (DDSCL_NORMAL), nie zmienia trybu ekranu i nie
 * rysuje po pulpicie: tylko powierzchnie poza ekranem w pamięci karty.
 *
 *   DDTEST [plik_wyników] [mnożnik]
 *
 * Wyniki domyślnie w C:\TRIDTEST\DDTEST.TXT. Mnożnik (1-100) zwiększa liczbę powtórzeń.
 * Przed każdym testem znacznik TRIDEV_T_MARK w pierścieniu (a = numer testu), więc
 * zdarzenia pośrednika da się przypisać do testów. Kod wyjścia: 0 = OK, inaczej numer
 * kroku, na którym DirectDraw zwrócił błąd. Bez CRT. Kod własny.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include "tridev.h"

#define SURF_W 256
#define SURF_H 256

static HANDLE g_out;
static TRIDEV_RING *g_ring;
static LARGE_INTEGER g_qpf;

static void out(const char *fmt, ...)
{
    char buf[512];
    DWORD n, w;
    va_list ap;

    va_start(ap, fmt);
    n = (DWORD)wvsprintfA(buf, fmt, ap);
    va_end(ap);
    WriteFile(g_out, buf, n, &w, NULL);
}

static void mark(DWORD test)
{
    DWORD n;
    TRIDEV_REC *r;
    unsigned long long t;

    if (!g_ring)
        return;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    n = __atomic_fetch_add(&g_ring->head, 1, __ATOMIC_RELAXED);
    r = &g_ring->rec[n & (TRIDEV_COUNT - 1)];
    r->type = TRIDEV_T_MARK;
    r->tsc_lo = (DWORD)t;
    r->tsc_hi = (DWORD)(t >> 32);
    r->a = test;
    r->b = r->c = r->d = 0;
    __atomic_store_n(&r->seq, n + 1, __ATOMIC_RELEASE);
}

static void ring_open(void)
{
    HANDLE m = OpenFileMappingA(FILE_MAP_WRITE, FALSE, TRIDEV_NAME);
    TRIDEV_RING *r;

    if (!m)
        return;
    r = (TRIDEV_RING *)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    if (r && r->magic == TRIDEV_MAGIC && r->version == TRIDEV_VERSION && r->count == TRIDEV_COUNT)
        g_ring = r;
}

static LONGLONG now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

/* Mikrosekundy z różnicy liczników QPC. */
static DWORD us(LONGLONG dt)
{
    return (DWORD)(dt * 1000000 / g_qpf.QuadPart);
}

/* Czeka, aż układ skończy pracę na powierzchni (Lock z DDLOCK_WAIT). */
static HRESULT sync(LPDIRECTDRAWSURFACE s)
{
    DDSURFACEDESC d;
    HRESULT hr;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    hr = IDirectDrawSurface_Lock(s, NULL, &d, DDLOCK_WAIT, NULL);
    if (hr == DD_OK)
        IDirectDrawSurface_Unlock(s, NULL);
    return hr;
}

static void report(const char *name, DWORD n, LONGLONG dt)
{
    DWORD t = us(dt);
    out("%-24s %6lu x  %8lu us  %6lu.%01lu us/op\r\n", name, n, t, t / n, (t * 10 / n) % 10);
}

static int run(DWORD mult)
{
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE a = NULL, b = NULL;
    DDSURFACEDESC d;
    DDBLTFX fx;
    HRESULT hr;
    LONGLONG t0;
    DWORD i, n;
    int step = 0;

#define CHECK(n, x) do { step = (n); hr = (x); if (hr != DD_OK) goto fail; } while (0)

    CHECK(1, DirectDrawCreate(NULL, &dd, NULL));
    CHECK(2, IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(3, IDirectDraw_GetDisplayMode(dd, &d));
    out("tryb ekranu: %lux%lu, %lu bpp\r\n", d.dwWidth, d.dwHeight, d.ddpfPixelFormat.dwRGBBitCount);

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = SURF_W;
    d.dwHeight = SURF_H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    CHECK(4, IDirectDraw_CreateSurface(dd, &d, &a, NULL));
    CHECK(5, IDirectDraw_CreateSurface(dd, &d, &b, NULL));
    out("powierzchnie: 2 x %dx%d w pamieci karty\r\n\r\n", SURF_W, SURF_H);

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;

    /* 1. Wypełnianie kolorem. */
    n = 1000 * mult;
    mark(1);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i * 0x01010101u;
        CHECK(6, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
    }
    CHECK(7, sync(a));
    report("Blt wypelnienie 256x256", n, now() - t0);

    /* 2. Kopia między powierzchniami w pamięci karty. */
    n = 1000 * mult;
    mark(2);
    t0 = now();
    for (i = 0; i < n; i++) {
        CHECK(8, IDirectDrawSurface_Blt(i & 1 ? a : b, NULL, i & 1 ? b : a, NULL, DDBLT_WAIT, NULL));
    }
    CHECK(9, sync(a));
    report("Blt kopia 256x256", n, now() - t0);

    /* 3. Lock i Unlock bez pracy układu w tle. */
    n = 500 * mult;
    mark(3);
    t0 = now();
    for (i = 0; i < n; i++) {
        CHECK(10, sync(a));
    }
    report("Lock+Unlock", n, now() - t0);

    /* 4. Wypełnienie i zaraz Lock: koszt czekania na układ przy dostępie CPU. */
    n = 500 * mult;
    mark(4);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i;
        CHECK(11, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        CHECK(12, sync(a));
    }
    report("Blt wypelnienie + Lock", n, now() - t0);

    /* 5. Status blitu bez czekania (GetBltStatus). */
    n = 1000 * mult;
    mark(5);
    t0 = now();
    for (i = 0; i < n; i++)
        IDirectDrawSurface_GetBltStatus(a, DDGBS_ISBLTDONE);
    report("GetBltStatus", n, now() - t0);

    mark(0);
    IDirectDrawSurface_Release(b);
    IDirectDrawSurface_Release(a);
    IDirectDraw_Release(dd);
    return 0;

fail:
    out("BLAD w kroku %d: hr = %08lx\r\n", step, (DWORD)hr);
    if (b)
        IDirectDrawSurface_Release(b);
    if (a)
        IDirectDrawSurface_Release(a);
    if (dd)
        IDirectDraw_Release(dd);
    return step;
#undef CHECK
}

/* Argumenty: [plik] [mnożnik]; ścieżki bez spacji. */
static char *next_arg(char **p)
{
    char *s = *p, *r;
    while (*s == ' ')
        s++;
    if (!*s)
        return NULL;
    r = s;
    while (*s && *s != ' ')
        s++;
    if (*s)
        *s++ = 0;
    *p = s;
    return r;
}

void WinMainCRTStartup(void)
{
    char cmd[512], *p = cmd, *a, *path = "C:\\TRIDTEST\\DDTEST.TXT";
    DWORD mult = 1;
    int code;

    lstrcpynA(cmd, GetCommandLineA(), sizeof cmd);
    if (*p == '"') {                            /* nazwa programu w cudzysłowie */
        p++;
        while (*p && *p != '"')
            p++;
        if (*p)
            p++;
    } else {
        while (*p && *p != ' ')
            p++;
    }
    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p))) {
        mult = 0;
        while (*a >= '0' && *a <= '9')
            mult = mult * 10 + (DWORD)(*a++ - '0');
        if (mult < 1 || mult > 100)
            mult = 1;
    }
    g_out = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_out == INVALID_HANDLE_VALUE)
        ExitProcess(255);
    QueryPerformanceFrequency(&g_qpf);
    ring_open();
    out("DDTEST, mnoznik %lu, QPF %lu, pierscien %s\r\n", mult, (DWORD)g_qpf.QuadPart,
        g_ring ? "tak" : "nie");
    code = run(mult);
    out("koniec, kod %d\r\n", code);
    CloseHandle(g_out);
    ExitProcess((UINT)code);
}
