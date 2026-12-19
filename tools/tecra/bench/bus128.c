/*
 * BUS128.EXE: próba trybu szyny 128-bit (0x2126 bit 1) na kilka milisekund.
 * Diagnoza na życzenie użytkownika (docs/33). Kod własny.
 *
 *   BUS128 [plik_wyników]
 *   BUS128 plik_wyników hold PROGRAM [argumenty]   (0x2126 bit 1 na czas działania programu)
 *   BUS128 plik_wyników gflag PROGRAM [argumenty]  (flaga 128-bit w G+0x5E bit 2 i 0x2126 bit 1;
 *       sterownik sam utrzymuje tryb; bez ponawiania, tylko zapis zgaszeń)
 *
 * Pod blokadą powierzchni ekranu (Win16Mutex) i przy bezczynnym układzie:
 *  1. zapisuje wzór do powierzchni 256x256x16 w pamięci karty i sprawdza go (tryb bieżący),
 *  2. ustawia 0x2126 bit 1, czyta stary wzór, zapisuje nowy i sprawdza go, liczy błędy
 *     osobno dla każdego z 16 bajtów w grupie 16-bajtowej,
 *  3. przywraca poprzednią wartość 0x2126 i sprawdza, czy pamięć znów działa.
 * Cała zmiana trwa kilka milisekund; ekran może mignąć przez jedną klatkę.
 *
 * Wynik: C:\TRIDTEST\BUS128.TXT. Kod wyjścia: 0 = OK, 1-9 błąd przygotowania.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define W 256
#define H 256

static volatile BYTE *M;

static int idle(void)
{
    DWORD i, ok = 0;
    for (i = 0; i < 2000000 && ok < 5; i++)
        ok = (!(*(volatile DWORD *)(M + 0x2370) & 0x100) &&
              (*(volatile DWORD *)(M + 0x2800) & 0x80000001u) == 0x80000001u) ? ok + 1 : 0;
    return ok >= 5;
}

static BYTE pat(DWORD i, DWORD seed) { return (BYTE)((i * 7u + (i >> 8) * 13u + seed) ^ (seed >> 3)); }

static void fill(volatile BYTE *p, LONG pitch, DWORD seed)
{
    DWORD y, x;
    for (y = 0; y < H; y++)
        for (x = 0; x < W * 2; x += 4) {
            DWORD i = y * W * 2 + x;
            *(volatile DWORD *)(p + y * pitch + x) =
                pat(i, seed) | pat(i + 1, seed) << 8 | pat(i + 2, seed) << 16 | (DWORD)pat(i + 3, seed) << 24;
        }
}

static DWORD check(volatile BYTE *p, LONG pitch, DWORD seed, DWORD lane[16])
{
    DWORD y, x, bad = 0;
    for (x = 0; x < 16; x++)
        lane[x] = 0;
    for (y = 0; y < H; y++)
        for (x = 0; x < W * 2; x++) {
            DWORD i = y * W * 2 + x;
            if (p[y * pitch + x] != pat(i, seed)) {
                bad++;
                lane[(DWORD)(y * pitch + x) & 15]++;
            }
        }
    return bad;
}

static void report(const char *what, DWORD bad, const DWORD lane[16])
{
    out("%-34s bledne bajty %6lu z %lu; wg bajtu w grupie 16 B:", what, bad, (DWORD)(W * H * 2));
    {
        int k;
        for (k = 0; k < 16; k++)
            out(" %lu", lane[k]);
    }
    out("\r\n");
}

/* Silnik 2D przez Blt (w trybie new: nasz HAL, MMIO): kopia A->B ze sprawdzeniem
 * oraz czas N wypełnień i N kopii dużej powierzchni. Wołane bez blokad powierzchni. */
static LPDIRECTDRAWSURFACE g_a, g_b, g_c, g_d;
static LONG g_cw, g_ch;

static double now_us(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1e6 / (double)f.QuadPart;
}

static void engine(const char *mode)
{
    DDBLTFX fx;
    DDSURFACEDESC sd;
    DWORD lane[16], bad, i;
    double t0, tf, tc;
    int k;

    if (IDirectDrawSurface_Blt(g_b, NULL, g_a, NULL, DDBLT_WAIT, NULL) != DD_OK) {
        out("%s: Blt A->B nieudany\r\n", mode);
        return;
    }
    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    if (IDirectDrawSurface_Lock(g_b, NULL, &sd, DDLOCK_WAIT, NULL) == DD_OK) {
        bad = check((volatile BYTE *)sd.lpSurface, sd.lPitch, 0x77, lane);
        IDirectDrawSurface_Unlock(g_b, NULL);
        out("%s: kopia silnikiem 2D, ", mode);
        report("bledy", bad, lane);
    }
    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    fx.dwFillColor = 0x1234;
    for (k = 0; k < 2; k++) {
        t0 = now_us();
        for (i = 0; i < 100; i++)
            IDirectDrawSurface_Blt(g_c, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
        while (IDirectDrawSurface_GetBltStatus(g_c, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
            ;
        tf = now_us() - t0;
        t0 = now_us();
        for (i = 0; i < 100; i++)
            IDirectDrawSurface_Blt(g_d, NULL, g_c, NULL, DDBLT_WAIT, NULL);
        while (IDirectDrawSurface_GetBltStatus(g_d, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
            ;
        tc = now_us() - t0;
        out("%s: %ldx%ld x100: wypelnienie %lu us (%lu MB/s zapisu), kopia %lu us (%lu MB/s odczyt+zapis)\r\n",
            mode, g_cw, g_ch, (DWORD)tf, (DWORD)(100.0 * g_cw * g_ch * 2 / tf), (DWORD)tc,
            (DWORD)(200.0 * g_cw * g_ch * 2 / tc));
    }
}

static LPDIRECTDRAWSURFACE mksurf(LPDIRECTDRAW dd, LONG w, LONG h)
{
    DDSURFACEDESC od;
    LPDIRECTDRAWSURFACE s = NULL;
    ZeroMemory(&od, sizeof od);
    od.dwSize = sizeof od;
    od.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    od.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    od.dwWidth = w;
    od.dwHeight = h;
    od.ddpfPixelFormat.dwSize = sizeof od.ddpfPixelFormat;
    od.ddpfPixelFormat.dwFlags = DDPF_RGB;
    od.ddpfPixelFormat.dwRGBBitCount = 16;
    od.ddpfPixelFormat.dwRBitMask = 0xF800;
    od.ddpfPixelFormat.dwGBitMask = 0x07E0;
    od.ddpfPixelFormat.dwBBitMask = 0x001F;
    if (IDirectDraw_CreateSurface(dd, &od, &s, NULL) != DD_OK)
        return NULL;
    return s;
}

static void engine_test(LPDIRECTDRAW dd)
{
    DDSURFACEDESC sd;
    BYTE v;
    g_cw = 1024;
    g_ch = 256;
    g_a = mksurf(dd, W, H);
    g_b = mksurf(dd, W, H);
    g_c = mksurf(dd, g_cw, g_ch);
    g_d = mksurf(dd, g_cw, g_ch);
    if (!g_a || !g_b || !g_c || !g_d) {
        out("brak pamieci na powierzchnie testu silnika\r\n");
        goto end;
    }
    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    if (IDirectDrawSurface_Lock(g_a, NULL, &sd, DDLOCK_WAIT, NULL) != DD_OK)
        goto end;
    fill((volatile BYTE *)sd.lpSurface, sd.lPitch, 0x77);
    IDirectDrawSurface_Unlock(g_a, NULL);

    engine("64-bit ");
    v = M[0x2126];
    if (!idle()) {
        out("uklad nie jest bezczynny, pomijam probe 128-bit silnika\r\n");
        goto end;
    }
    M[0x2126] = (BYTE)(v | 2);
    engine("128-bit");
    idle();
    M[0x2126] = v;
    engine("64-bit ");
    out("0x2126 po tescie silnika: %02x\r\n", M[0x2126]);
end:
    if (g_a) IDirectDrawSurface_Release(g_a);
    if (g_b) IDirectDrawSurface_Release(g_b);
    if (g_c) IDirectDrawSurface_Release(g_c);
    if (g_d) IDirectDrawSurface_Release(g_d);
}

static int run(void)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL, off = NULL;
    DDSURFACEDESC d, od;
    volatile BYTE *p;
    LONG pitch;
    DWORD lane[16], b0, b1, b2, b3, b4, t0, t1;
    BYTE v, v128, vback;
    int code = 0;

    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) { code = 4; goto done; }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) { code = 5; goto done; }
    ZeroMemory(&od, sizeof od);
    od.dwSize = sizeof od;
    od.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    od.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    od.dwWidth = W;
    od.dwHeight = H;
    od.ddpfPixelFormat.dwSize = sizeof od.ddpfPixelFormat;
    od.ddpfPixelFormat.dwFlags = DDPF_RGB;
    od.ddpfPixelFormat.dwRGBBitCount = 16;
    od.ddpfPixelFormat.dwRBitMask = 0xF800;
    od.ddpfPixelFormat.dwGBitMask = 0x07E0;
    od.ddpfPixelFormat.dwBBitMask = 0x001F;
    if (IDirectDraw_CreateSurface(dd, &od, &off, NULL) != DD_OK) { code = 6; goto done; }
    if (!ring || !ring->mmio) {
        out("brak adresu MMIO w pamieci wspoldzielonej (potrzebny posrednik HAL)\r\n");
        code = 1;
        goto done;
    }
    M = (volatile BYTE *)ring->mmio;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) { code = 7; goto done; }
    ZeroMemory(&od, sizeof od);
    od.dwSize = sizeof od;
    if (IDirectDrawSurface_Lock(off, NULL, &od, DDLOCK_WAIT, NULL) != DD_OK) {
        IDirectDrawSurface_Unlock(prim, NULL);
        code = 8;
        goto done;
    }
    p = (volatile BYTE *)od.lpSurface;
    pitch = od.lPitch;

    if (!idle()) {
        IDirectDrawSurface_Unlock(off, NULL);
        IDirectDrawSurface_Unlock(prim, NULL);
        out("uklad nie jest bezczynny, przerywam bez zmian\r\n");
        code = 9;
        goto done;
    }
    v = M[0x2126];
    fill(p, pitch, 0x11);
    b0 = check(p, pitch, 0x11, lane);
    report("64-bit (biezacy), wzor A", b0, lane);
    if (b0) {
        IDirectDrawSurface_Unlock(off, NULL);
        IDirectDrawSurface_Unlock(prim, NULL);
        out("pamiec nie przechodzi testu w trybie biezacym, przerywam bez zmian\r\n");
        code = 9;
        goto done;
    }

    t0 = GetTickCount();
    M[0x2126] = (BYTE)(v | 2);
    v128 = M[0x2126];
    b1 = check(p, pitch, 0x11, lane);
    report("128-bit, odczyt wzoru A", b1, lane);
    fill(p, pitch, 0x5A);
    b2 = check(p, pitch, 0x5A, lane);
    report("128-bit, zapis i odczyt wzoru B", b2, lane);
    M[0x2126] = v;
    t1 = GetTickCount();
    vback = M[0x2126];

    b3 = check(p, pitch, 0x5A, lane);
    report("64-bit po powrocie, odczyt wzoru B", b3, lane);
    fill(p, pitch, 0x33);
    b4 = check(p, pitch, 0x33, lane);
    report("64-bit po powrocie, wzor C", b4, lane);

    IDirectDrawSurface_Unlock(off, NULL);
    IDirectDrawSurface_Unlock(prim, NULL);
    out("0x2126: przed %02x, w probie %02x, po %02x; czas w trybie 128-bit ok. %lu ms\r\n",
        v, v128, vback, t1 - t0);
    if (!b1 && !b2 && !b3 && !b4)
        engine_test(dd);
done:
    if (off)
        IDirectDrawSurface_Release(off);
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (dd)
        IDirectDraw_Release(dd);
    return code;
}

static void cr3a_pulse(void)
{
    BYTE idx = M[0x3D4], v;
    M[0x3D4] = 0x3A;
    v = M[0x3D5];
    M[0x3D5] = (BYTE)(v | 4);       /* CR3A bit 2: reset jednostki AGP (i1), jak mini-VDD */
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D5] = (BYTE)(v | 4);
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D4] = idx;
}

/* Zmiana 0x2126 pod blokadą ekranu, przy bezczynnym układzie, z pulsem CR3A. */
static int set2126(LPDIRECTDRAWSURFACE prim, BYTE val)
{
    DDSURFACEDESC d;
    int ok;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    ok = idle();
    if (ok) {
        M[0x2126] = val;
        cr3a_pulse();
    }
    IDirectDrawSurface_Unlock(prim, NULL);
    return ok ? 0 : -2;
}

static int hold(char *cmd)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD ec = 0, changed = 0;
    BYTE v;
    int r;

    while (*cmd == ' ')
        cmd++;
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)   /* HAL wpisuje MMIO do pierścienia */
        return 3;
    IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK || !ring || !ring->mmio) {
        out("brak powierzchni ekranu albo adresu MMIO\r\n");
        if (prim) IDirectDrawSurface_Release(prim);
        IDirectDraw_Release(dd);
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    v = M[0x2126];
    r = set2126(prim, (BYTE)(v | 2));
    out("0x2126: %02x -> %02x (wynik %d), uruchamiam: %s\r\n", v, M[0x2126], r, cmd);
    if (r == 0) {
        ZeroMemory(&si, sizeof si);
        si.cb = sizeof si;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            DWORD t0 = GetTickCount();
            while (WaitForSingleObject(pi.hProcess, 10) == WAIT_TIMEOUT)
                if (!(M[0x2126] & 2)) {   /* .drv wpisuje 0x2126 przy ponownej inicjalizacji */
                    int rr = set2126(prim, (BYTE)(M[0x2126] | 2));
                    changed++;
                    if (changed <= 20)
                        out("  %lu ms: bit 1 zgaszony, ponowione (wynik %d), 0x2126 = %02x\r\n",
                            GetTickCount() - t0, rr, M[0x2126]);
                }
            GetExitCodeProcess(pi.hProcess, &ec);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else
            out("CreateProcess nieudany, blad %lu\r\n", GetLastError());
        out("program zakonczony, kod %lu; ponowien %lu; 0x2126 = %02x\r\n",
            ec, changed, M[0x2126]);
    }
    r = set2126(prim, v);
    out("0x2126 przywrocone z pulsem CR3A: %02x (wynik %d)\r\n", M[0x2126], r);
    IDirectDrawSurface_Release(prim);
    IDirectDraw_Release(dd);
    return 0;
}

/* Flaga InternalBusIs128 w G (G+0x5E bit 2): oryginalny HAL i nasz HAL budują z niej bit 17
 * słowa komendy 2D (dword 0x2124, więc bajt 0x2126 bit 1), .drv przy zmianie trybu wpisuje 0x2126. */
static int set_gflag(LPDIRECTDRAWSURFACE prim, volatile BYTE *g5e, int on, BYTE val)
{
    DDSURFACEDESC d;
    int ok;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    ok = idle();
    if (ok) {
        *g5e = (BYTE)(on ? *g5e | 4 : *g5e & ~4);
        M[0x2126] = val;
        cr3a_pulse();
    }
    IDirectDrawSurface_Unlock(prim, NULL);
    return ok ? 0 : -2;
}

static int gflag(char *cmd)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD ec = 0, clears = 0;
    volatile BYTE *g5e;
    BYTE v, last, lastg;
    int r, watch_only;

    while (*cmd == ' ')
        cmd++;
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK || !ring || !ring->mmio
        || !ring->g_flat) {
        out("brak powierzchni ekranu, adresu MMIO albo G\r\n");
        if (prim) IDirectDrawSurface_Release(prim);
        IDirectDraw_Release(dd);
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    g5e = (volatile BYTE *)(ring->g_flat + 0x5E);
    v = M[0x2126];
    out("przed: G+0x5E %02x, 0x2126 %02x\r\n", *g5e, v);
    watch_only = (*g5e & 4) != 0;
    if (watch_only) {
        out("flaga juz ustawiona (HAL bus128=1): tylko obserwacja\r\n");
        r = 0;
    } else
        r = set_gflag(prim, g5e, 1, (BYTE)(v | 2));
    out("po ustawieniu: G+0x5E %02x, 0x2126 %02x (wynik %d), uruchamiam: %s\r\n",
        *g5e, M[0x2126], r, cmd);
    if (r == 0) {
        ZeroMemory(&si, sizeof si);
        si.cb = sizeof si;
        if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            DWORD t0 = GetTickCount();
            last = M[0x2126];
            lastg = *g5e;
            while (WaitForSingleObject(pi.hProcess, 10) == WAIT_TIMEOUT) {
                BYTE now = M[0x2126], g = *g5e;
                if (now != last || ((g ^ lastg) & 4)) {
                    if (!(now & 2) && (last & 2))
                        clears++;
                    if (clears <= 20)
                        out("  %lu ms: 0x2126 %02x -> %02x, G+0x5E %02x -> %02x\r\n",
                            GetTickCount() - t0, last, now, lastg, g);
                    last = now;
                    lastg = g;
                }
            }
            GetExitCodeProcess(pi.hProcess, &ec);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else
            out("CreateProcess nieudany, blad %lu\r\n", GetLastError());
        out("program zakonczony, kod %lu; zgaszen bitu 1: %lu; 0x2126 = %02x\r\n",
            ec, clears, M[0x2126]);
    }
    if (watch_only) {
        out("koniec obserwacji: G+0x5E %02x, 0x2126 %02x\r\n", *g5e, M[0x2126]);
        IDirectDrawSurface_Release(prim);
        IDirectDraw_Release(dd);
        return 0;
    }
    r = set_gflag(prim, g5e, 0, v);
    out("przywrocone z pulsem CR3A: G+0x5E %02x, 0x2126 %02x (wynik %d)\r\n", *g5e, M[0x2126], r);
    IDirectDrawSurface_Release(prim);
    IDirectDraw_Release(dd);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\BUS128.TXT";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("BUS128\r\n");
    a = next_arg(&p);
    if (a && lstrcmpiA(a, "hold") == 0)
        code = hold(p);
    else if (a && lstrcmpiA(a, "gflag") == 0)
        code = gflag(p);
    else
        code = run();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
