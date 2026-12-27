/*
 * PAGELOCK.EXE: ile DirectDraw dokłada do każdego Blt z pamięci systemowej na blokowanie stron źródła (docs/47).
 *
 *   PAGELOCK [plik_wyników]               czas Blt pamięć systemowa -> karta dla kilku rozmiarów, na przemian z bitem
 *                                         DDCAPS2_NOPAGELOCKREQUIRED w opisie karty i bez niego, z kontrolą treści
 *   PAGELOCK plik_wyników h SEKUNDY 0|1   trzyma ten bit zgaszony albo zapalony przez podany czas (pomiar gry, która w tym
 *                                         czasie działa), potem przywraca poprzednią wartość
 *
 * DDRAW.DLL czyta bit z DDRAWI_DIRECTDRAW_GBL przy każdym Blt i BltFast. Ten opis leży w pamięci wspólnej wszystkich
 * programów, więc zmiana działa od razu, bez wgrywania sterownika. Po zmianie trybu DirectDraw wypełnia go od nowa.
 *
 * Kod wyjścia: 0 = bez pomyłek, 1 = zła treść, 2 = błąd. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <ddrawi.h>

#ifndef DDCAPS2_NOPAGELOCKREQUIRED
#define DDCAPS2_NOPAGELOCKREQUIRED 0x00000800
#endif
#define REPS 60

static LPDIRECTDRAW7 g_dd;
static DWORD g_seed = 1;

static volatile DWORD *caps2(void)
{
    LPDDRAWI_DIRECTDRAW_LCL l = ((LPDDRAWI_DIRECTDRAW_INT)g_dd)->lpLcl;
    return l && l->lpGbl ? &l->lpGbl->ddCaps.dwCaps2 : NULL;
}

static void set(DWORD on)
{
    volatile DWORD *c = caps2();
    *c = on ? *c | DDCAPS2_NOPAGELOCKREQUIRED : *c & ~DDCAPS2_NOPAGELOCKREQUIRED;
}

static LPDIRECTDRAWSURFACE7 make(DWORD w, DWORD h, DWORD where)
{
    LPDIRECTDRAWSURFACE7 s = NULL;
    DDSURFACEDESC2 d;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | where;
    d.dwWidth = w;
    d.dwHeight = h;
    return SUCCEEDED(IDirectDraw7_CreateSurface(g_dd, &d, &s, NULL)) ? s : NULL;
}

/* Zapis wzoru albo jego kontrola; zwraca liczbę złych słów (0xFFFFFFFF = Lock się nie udał). */
static DWORD pattern(LPDIRECTDRAWSURFACE7 s, DWORD bytes, DWORD h, DWORD seed, int check)
{
    DDSURFACEDESC2 d;
    DWORD x, y, bad = 0;
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT, NULL)))
        return 0xFFFFFFFFu;
    for (y = 0; y < h; y++) {
        DWORD *p = (DWORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (x = 0; x < bytes / 4; x++) {
            DWORD v = (seed + y * 1024 + x) * 2654435761u;
            if (!check)
                p[x] = v;
            else
                bad += p[x] != v;
        }
    }
    IDirectDrawSurface7_Unlock(s, NULL);
    return bad;
}

static DWORD test(void)
{
    static const WORD k_size[] = { 16, 32, 64, 128, 256 };
    DDSURFACEDESC2 m;
    DWORD i, k, r, total = 0, cpp;

    m.dwSize = sizeof m;
    if (FAILED(IDirectDraw7_GetDisplayMode(g_dd, &m)))
        return 0xFFFFFFFFu;
    cpp = m.ddpfPixelFormat.dwRGBBitCount / 8;
    out("tryb %lux%lux%lu\r\n", m.dwWidth, m.dwHeight, cpp * 8);
    out("rozmiar      KB   z blokada   bez blokady   roznica (us na Blt)   zla tresc\r\n");
    for (i = 0; i < sizeof k_size / sizeof *k_size; i++) {
        DWORD n = k_size[i], bad = 0, t[2] = { 0, 0 };
        LPDIRECTDRAWSURFACE7 s = make(n, n, DDSCAPS_SYSTEMMEMORY), v = make(n, n, DDSCAPS_VIDEOMEMORY);
        if (!s || !v)
            return 0xFFFFFFFFu;
        for (r = 0; r < 10; r++)
            for (k = 0; k < 2; k++) {
                LONGLONG t0;
                DWORD j;
                HRESULT hr = DD_OK;
                g_seed += 7919;
                bad += pattern(s, n * cpp, n, g_seed, 0);
                set(k);
                t0 = now();
                for (j = 0; j < REPS / 10 && SUCCEEDED(hr); j++)
                    hr = IDirectDrawSurface7_Blt(v, NULL, s, NULL, DDBLT_WAIT, NULL);
                t[k] += us(now() - t0);
                set(0);
                if (FAILED(hr))
                    return 0xFFFFFFFFu;
                bad += pattern(v, n * cpp, n, g_seed, 1);
            }
        out("%3lux%-3lu   %5lu   %9lu   %11lu   %7ld                 %lu\r\n", n, n, n * n * cpp / 1024, t[0] / REPS, t[1] / REPS,
            (LONG)(t[0] - t[1]) / REPS, bad);
        total += bad;
        IDirectDrawSurface7_Release(v);
        IDirectDrawSurface7_Release(s);
    }
    return total;
}

static DWORD hold(DWORD sec, DWORD on)
{
    volatile DWORD *c = caps2();
    DWORD before = *c & DDCAPS2_NOPAGELOCKREQUIRED, want = on ? DDCAPS2_NOPAGELOCKREQUIRED : 0, again = 0, end = GetTickCount() + sec * 1000;
    while ((LONG)(end - GetTickCount()) > 0) {
        if ((*c & DDCAPS2_NOPAGELOCKREQUIRED) != want) {
            set(on);
            again++;
        }
        Sleep(20);
    }
    set(before);
    out("bit trzymany %lu s = %lu, ustawiany %lu razy, przywrocony %lu\r\n", sec, on, again, before != 0);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path = next_arg(&p), *w = next_arg(&p);
    DWORD r = 0xFFFFFFFFu, sec = 0, before = 0;
    if (bench_open(path ? path : "C:\\TRIDTEST\\PAGELOCK.TXT"))
        ExitProcess(2);
    if (SUCCEEDED(DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL))
        && SUCCEEDED(IDirectDraw7_SetCooperativeLevel(g_dd, NULL, DDSCL_NORMAL)) && caps2()) {
        before = *caps2();
        out("ddCaps.dwCaps2 %08lX\r\n", before);
        if (w && *w == 'h') {
            char *a = next_arg(&p), *b = next_arg(&p);
            for (; a && *a >= '0' && *a <= '9'; a++)
                sec = sec * 10 + (DWORD)(*a - '0');
            r = hold(sec, b && *b == '1');
        } else {
            r = test();
            set(before & DDCAPS2_NOPAGELOCKREQUIRED);
        }
        IDirectDraw7_Release(g_dd);
    }
    out(r == 0xFFFFFFFFu ? "BLAD\r\n" : r ? "ZLA TRESC\r\n" : "koniec\r\n");
    bench_close();
    ExitProcess(r == 0xFFFFFFFFu ? 2 : r != 0);
}
