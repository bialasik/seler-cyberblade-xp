/*
 * VGAREGS.EXE: zrzut rejestrów indeksowanych SR, CR i GR oraz części MMIO układu.
 * Tylko odczyt. Kod własny.
 *
 *   VGAREGS [plik_wyników]
 *
 * Rejestry indeksowane czyta przez lustro portów VGA w MMIO (BAR1 + 0x3C4/0x3D4/0x3CE),
 * pod blokadą powierzchni ekranu (Win16Mutex), tak żeby .drv nie wszedł w środek pary
 * indeks/dana. Po każdej grupie przywraca poprzedni indeks. Pomija SR0B (odczyt przełącza
 * tryb starych/nowych rejestrów u Tridenta). Nie zapisuje żadnych danych do rejestrów.
 *
 * Wynik: C:\TRIDTEST\VGAREGS.TXT. Kod wyjścia: 0 = OK, 1-9 błąd przygotowania.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

static volatile BYTE *M;

static BYTE rd(DWORD port, BYTE idx)
{
    M[port] = idx;
    return M[port + 1];
}

static void dump(const char *name, DWORD port, int skip_sr0b)
{
    BYTE v[256], old = M[port];
    int i;
    for (i = 0; i < 256; i++)
        v[i] = (skip_sr0b && i == 0x0B) ? 0 : rd(port, (BYTE)i);
    M[port] = old;
    for (i = 0; i < 256; i += 16)
        out("%s%02x: %02x %02x %02x %02x %02x %02x %02x %02x  %02x %02x %02x %02x %02x %02x %02x %02x\r\n",
            name, i, v[i], v[i + 1], v[i + 2], v[i + 3], v[i + 4], v[i + 5], v[i + 6], v[i + 7],
            v[i + 8], v[i + 9], v[i + 10], v[i + 11], v[i + 12], v[i + 13], v[i + 14], v[i + 15]);
}

static void mm(DWORD from, DWORD to)
{
    DWORD r;
    for (r = from; r < to; r += 16)
        out("MM%04lx: %08lx %08lx %08lx %08lx\r\n", r, *(volatile DWORD *)(M + r),
            *(volatile DWORD *)(M + r + 4), *(volatile DWORD *)(M + r + 8),
            *(volatile DWORD *)(M + r + 12));
}

static int run(void)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    int code = 0;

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
    if (!ring || !ring->mmio) {   /* adres wpisuje HAL przy pierwszym DirectDraw */
        out("brak adresu MMIO w pamieci wspoldzielonej (potrzebny posrednik HAL)\r\n");
        code = 1;
        goto done;
    }
    M = (volatile BYTE *)ring->mmio;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
    dump("SR", 0x3C4, 1);
    dump("CR", 0x3D4, 0);
    dump("GR", 0x3CE, 0);
    IDirectDrawSurface_Unlock(prim, NULL);
    mm(0x2100, 0x2160);   /* 0x2160-0x217F to port danych 2D, pomijany */
    mm(0x2F00, 0x2F80);
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (dd)
        IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\VGAREGS.TXT";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("VGAREGS\r\n");
    code = run();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
