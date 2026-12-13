/*
 * MMIOSCAN.EXE: odczyt obszaru rejestrów układu (BAR1, MMIO) w poszukiwaniu rejestrów, których
 * nie używa żaden znany sterownik (np. jednostki geometrii, T&L). Tylko odczyt. Kod własny.
 *
 *   MMIOSCAN [plik_wyników]
 *
 * Czyta 0x0000-0xFFFF słowami 32-bitowymi dwa razy (drugi raz po ok. 50 ms) pod blokadą
 * powierzchni ekranu (Win16Mutex) i przy bezczynnym układzie. Pomija:
 *   0x0300-0x03FF  lustro portów VGA (odczyt 0x3DA zeruje przerzutnik atrybutów)
 *   0x2160-0x217F  port danych 2D (color expand)
 *   0x2820-0x286F  port wierzchołka 3D
 * Pominięte słowa mają w pliku wartość 0xDEADBEEF. Strony poza odwzorowaniem: IsBadReadPtr.
 *
 * Wynik: C:\TRIDTEST\MMIOSCAN.TXT (opis), C:\TRIDTEST\MMIO1.BIN i MMIO2.BIN (po 64 KB, surowe).
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define SPAN      0x10000u
#define SKIPPED   0xDEADBEEFu

static volatile BYTE *M;
static DWORD g_a[SPAN / 4], g_b[SPAN / 4];

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }

static int skip(DWORD r)
{
    return (r >= 0x0300 && r < 0x0400) || (r >= 0x2160 && r < 0x2180) || (r >= 0x2820 && r < 0x2870);
}

static void scan(DWORD *dst)
{
    DWORD r;
    for (r = 0; r < SPAN; r += 4) {
        if ((r & 0xFFF) == 0 && IsBadReadPtr((const void *)(M + r), 0x1000)) {
            DWORD k;
            for (k = 0; k < 0x1000; k += 4)
                dst[(r + k) / 4] = SKIPPED;
            r += 0x1000 - 4;
            continue;
        }
        dst[r / 4] = skip(r) ? SKIPPED : R(r);
    }
}

static int idle(void)
{
    DWORD i, ok = 0;
    for (i = 0; i < 2000000 && ok < 5; i++)
        ok = (!(R(0x2370) & 0x100) && (R(0x2800) & 0x80000001u) == 0x80000001u) ? ok + 1 : 0;
    return ok >= 5;
}

static void save(const char *path, const DWORD *d)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD n;
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, d, SPAN, &n, NULL);
        CloseHandle(f);
    }
}

static int run(void)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    DWORD r, t0;
    int code = 0, was_idle;

    if (!ring || !ring->mmio) {
        out("brak adresu MMIO w pamieci wspoldzielonej (potrzebny posrednik HAL)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) {
        code = 4;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 5;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
    was_idle = idle();
    scan(g_a);
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 50)
        ;
    scan(g_b);
    IDirectDrawSurface_Unlock(prim, NULL);

    out("MMIO %08lx, uklad bezczynny przed odczytem: %s\r\n", ring->mmio, was_idle ? "tak" : "nie");
    save("C:\\TRIDTEST\\MMIO1.BIN", g_a);
    save("C:\\TRIDTEST\\MMIO2.BIN", g_b);
    for (r = 0x2C00; r < 0x2E00; r += 0x20)
        out("%04lx: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\r\n", r, g_a[r / 4],
            g_a[r / 4 + 1], g_a[r / 4 + 2], g_a[r / 4 + 3], g_a[r / 4 + 4], g_a[r / 4 + 5],
            g_a[r / 4 + 6], g_a[r / 4 + 7]);
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (dd)
        IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\MMIOSCAN.TXT";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("MMIOSCAN, pierscien %s\r\n", bench_ring() ? "tak" : "nie");
    code = run();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
