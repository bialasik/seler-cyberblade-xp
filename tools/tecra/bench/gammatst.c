/*
 * GAMMATST.EXE [plik_wyników] [sekundy]
 * GAMMATST.EXE plik_wyników c limit_s program [argumenty...]
 *
 * Rampa gammy GDI a tablica DAC (Quake 3 w pełnym ekranie ustawia SetDeviceGammaRamp, docs/09).
 * Kolejno: GetDeviceGammaRamp pulpitu i odczyt tablicy DAC (porty 0x3C7/0x3C9), maski pikseli
 * 0x3C6 i SR99 (bit 0: tablica DAC w trybach powyżej 8 bpp, według .drv); potem
 * SetDeviceGammaRamp z rampą tożsamościową (wartość i*257, jak Quake 3 przy r_gamma 1) i ten
 * sam odczyt; po podanym czasie (domyślnie 5 s, obraz pulpitu do oceny) poprzednia rampa wraca
 * i odczyt jeszcze raz. Odczyt DAC pod blokadą powierzchni ekranu (Win16Mutex), żeby .drv nie
 * pisał w tym czasie palety. Do DAC nie piszemy sami; zapisuje tylko .drv przez GDI.
 * Z „c”: uruchamia program (np. Quake 3) jako proces potomny i dopóki działa (najwyżej limit_s),
 * co 250 ms czyta SR99, maskę i tablicę DAC; zapisuje każdą zmianę z czasem od startu.
 * Wynik: C:\TRIDTEST\GAMMATST.TXT. Kod wyjścia: 0 OK, 2 błąd argumentów, 3-6 błąd DirectDraw,
 * 7 GetDeviceGammaRamp nieudane.
 */
#include "bench.h"
#include <ddraw.h>
#include "../../../hal/w16lock.h"
#include "../../../hal/tridicd.h"

static LPDIRECTDRAW g_dd;
static LPDIRECTDRAWSURFACE g_prim;

static inline BYTE inb(WORD port)
{
    BYTE v;
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline void outb(WORD port, BYTE v)
{
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"(port));
}

/* Tablica DAC, maska pikseli i SR99 pod blokadą ekranu. */
/* Odczyt bez blokady: wołający trzyma Win16Mutex albo blokadę ekranu.
 * mask == NULL: bez odczytu 0x3C6. Kilka kolejnych odczytów 0x3C6 przełącza ten port na ukryty
 * rejestr trybu DAC (próbka zwróciła 0x30 zamiast 0xFF); następny zapis maski przez .drv
 * trafiłby wtedy w tryb kolorów. W pętli trybu „c” maski więc nie czytamy.
 * Tablicę czytamy od początku powrotu pionowego (0x3DA bit 3), jak .drv przy zapisie: odczyt
 * DAC w czasie rysowania obrazu daje przy włączonej tablicy białe kropki („śnieg”). */
static void dac_read_raw(BYTE lut[768], BYTE *mask, BYTE *sr99)
{
    BYTE sr_old;
    int i;

    if (mask) {
        *mask = inb(0x3C6);
        (void)inb(0x3C8);                   /* zeruje licznik odczytów 0x3C6 */
    }
    sr_old = inb(0x3C4);
    outb(0x3C4, 0x99);
    *sr99 = inb(0x3C5);
    outb(0x3C4, sr_old);
    for (i = 0; i < 100000 && (inb(0x3DA) & 8); i++)
        ;
    for (i = 0; i < 100000 && !(inb(0x3DA) & 8); i++)
        ;
    outb(0x3C7, 0);
    for (i = 0; i < 768; i++)
        lut[i] = inb(0x3C9);
}

static int dac_read(BYTE lut[768], BYTE *mask, BYTE *sr99)
{
    DDSURFACEDESC d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(g_prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    dac_read_raw(lut, mask, sr99);
    IDirectDrawSurface_Unlock(g_prim, NULL);
    return 0;
}

static void dac_report(const char *what)
{
    static const int k_at[] = { 0, 1, 2, 4, 8, 16, 32, 64, 96, 128, 160, 192, 224, 254, 255 };
    BYTE lut[768], mask, sr99;
    int i, c, ident = 0, x4 = 0;

    if (dac_read(lut, &mask, &sr99)) {
        out("%s: blokada ekranu nieudana\r\n", what);
        return;
    }
    for (i = 0; i < 256; i++)
        for (c = 0; c < 3; c++) {
            ident += lut[i * 3 + c] == i;
            x4 += lut[i * 3 + c] == i >> 2;
        }
    out("%s: maska 3C6 %02x, SR99 %02x, wpisów = i %d/768, = i/4 %d/768\r\n", what, mask, sr99,
        ident, x4);
    for (c = 0; c < 3; c++) {
        out("  DAC %c:", "RGB"[c]);
        for (i = 0; i < (int)(sizeof k_at / sizeof k_at[0]); i++)
            out(" %d:%d", k_at[i], lut[k_at[i] * 3 + c]);
        out("\r\n");
    }
}

static void ramp_report(const char *what, WORD r[3][256])
{
    static const int k_at[] = { 0, 1, 64, 128, 192, 255 };
    int i, c;

    for (c = 0; c < 3; c++) {
        out("  %s %c:", what, "RGB"[c]);
        for (i = 0; i < (int)(sizeof k_at / sizeof k_at[0]); i++)
            out(" %d:%04x", k_at[i], r[c][k_at[i]]);
        out("\r\n");
    }
}

/* Proces potomny i próbki co 250 ms; zapis przy każdej zmianie SR99, maski albo tablicy. */
static int watch(DWORD limit, char *cmdline)
{
    static BYTE lut[768], prev[768];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    W16LOCK w16;
    HANDLE map;
    TRIDICD *icd = NULL;
    volatile DWORD *g = NULL;
    DWORD gf[4] = { 0 }, pgf[4] = { 0 };
    DWORD t0, t, n = 0;
    BYTE mask, sr99, pmask = 0, psr99 = 0;
    int first = 1, i, ident;

    /* Win16Mutex zamiast blokady ekranu: działa też przy pełnym ekranie innego programu,
     * a .drv (GDI, GAMMARAMPCONTROL) nie wejdzie w środek odczytu indeksu i tablicy. */
    if (w16_init(&w16))
        return 3;
    /* Słowa flag G (+0x56, +0x5A, +0x5E, +0x62) z bloku naszego HAL-a, jeśli jest. */
    map = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME);
    if (map)
        icd = (TRIDICD *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    if (icd && icd->magic == TRIDICD_MAGIC && icd->g_flat)
        g = (volatile DWORD *)(icd->g_flat + 0x56);
    out("flagi G: %s\r\n", g ? "z bloku HAL-a" : "niedostępne");
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    out("program: %s\r\n", cmdline);
    if (!CreateProcessA(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        out("CreateProcess nieudane (%lu)\r\n", GetLastError());
        return 8;
    }
    t0 = GetTickCount();
    for (;;) {
        DWORD w = WaitForSingleObject(pi.hProcess, first ? 0 : 250);
        t = GetTickCount() - t0;
        if (w == WAIT_OBJECT_0 || t > limit * 1000)
            break;
        w16.enter(w16.lock);
        mask = 0xFF;
        dac_read_raw(lut, NULL, &sr99);
        if (g)
            for (i = 0; i < 4; i++)
                gf[i] = g[i];
        w16.leave(w16.lock);
        n++;
        if (first || mask != pmask || sr99 != psr99 || memcmp(lut, prev, 768)
            || memcmp(gf, pgf, sizeof gf)) {
            for (ident = 0, i = 0; i < 768; i++)
                ident += lut[i] == i / 3;
            out("%6lu ms: SR99 %02x, wpisów = i %d/768; R 0:%d 64:%d 128:%d 192:%d 255:%d"
                " G 64:%d 128:%d B 128:%d\r\n", t, sr99, ident, lut[0], lut[64 * 3],
                lut[128 * 3], lut[192 * 3], lut[255 * 3], lut[64 * 3 + 1], lut[128 * 3 + 1],
                lut[128 * 3 + 2]);
            if (g)
                out("          G+56 %08lx +5A %08lx +5E %08lx +62 %08lx\r\n", gf[0], gf[1], gf[2],
                    gf[3]);
            CopyMemory(prev, lut, 768);
            CopyMemory(pgf, gf, sizeof gf);
            pmask = mask;
            psr99 = sr99;
            first = 0;
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) != WAIT_OBJECT_0) {
        out("limit czasu: program kończony\r\n");
        TerminateProcess(pi.hProcess, 0xDEAD);
    }
    out("próbek %lu, koniec po %lu ms\r\n", n, GetTickCount() - t0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

static int run(DWORD secs)
{
    static WORD old[3][256], ident[3][256], now[3][256];
    DDSURFACEDESC d;
    HDC dc;
    int i, c, code = 0;
    BOOL ok;

    if (DirectDrawCreate(NULL, &g_dd, NULL) != DD_OK)
        return 3;
    if (IDirectDraw_SetCooperativeLevel(g_dd, NULL, DDSCL_NORMAL) != DD_OK)
        return 4;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(g_dd, &d, &g_prim, NULL) != DD_OK)
        return 5;
    dc = GetDC(NULL);
    out("tryb: %dx%d, %d bpp\r\n", GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES),
        GetDeviceCaps(dc, BITSPIXEL));
    if (!GetDeviceGammaRamp(dc, old)) {
        out("GetDeviceGammaRamp nieudane (%lu)\r\n", GetLastError());
        ReleaseDC(NULL, dc);
        return 7;
    }
    ramp_report("rampa przed", old);
    dac_report("DAC przed");
    for (c = 0; c < 3; c++)
        for (i = 0; i < 256; i++)
            ident[c][i] = (WORD)(i * 257);
    ok = SetDeviceGammaRamp(dc, ident);
    out("SetDeviceGammaRamp(tożsamość) = %d\r\n", ok);
    if (GetDeviceGammaRamp(dc, now))
        ramp_report("rampa po", now);
    dac_report("DAC po tożsamości");
    Sleep(secs * 1000);
    dac_report("DAC po czekaniu");
    ok = SetDeviceGammaRamp(dc, old);
    out("SetDeviceGammaRamp(poprzednia) = %d\r\n", ok);
    dac_report("DAC po przywróceniu");
    ReleaseDC(NULL, dc);
    IDirectDrawSurface_Release(g_prim);
    IDirectDraw_Release(g_dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\GAMMATST.TXT";
    DWORD secs = 5;
    int code;

    if ((a = next_arg(&p)))
        path = a;
    while (*p == ' ')
        p++;
    if (p[0] == 'c' && p[1] == ' ') {
        DWORD limit = 0;
        p += 2;
        a = next_arg(&p);
        for (; a && *a >= '0' && *a <= '9'; a++)
            limit = limit * 10 + (DWORD)(*a - '0');
        while (*p == ' ')
            p++;
        if (!limit || !*p)
            ExitProcess(2);
        if (bench_open(path) < 0)
            ExitProcess(255);
        out("GAMMATST c\r\n");
        code = watch(limit, p);
        out("koniec, kod %d\r\n", code);
        bench_close();
        ExitProcess((UINT)code);
    }
    if ((a = next_arg(&p)))
        for (secs = 0; *a >= '0' && *a <= '9'; a++)
            secs = secs * 10 + (DWORD)(*a - '0');
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("GAMMATST\r\n");
    code = run(secs);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
