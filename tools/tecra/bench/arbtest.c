/*
 * ARBTEST.EXE: rejestry arbitrażu pamięci a przepustowość silnika 2D i procesora.
 * Diagnoza do docs/33. Kod własny.
 *
 *   ARBTEST [plik_wyników]
 *
 * Według karty katalogowej CyberBlade i1: CR1A = licznik „kill” kolejki obrazu, CR1B = arbitra
 * wysokiego priorytetu, CR1C = arbitra niskiego priorytetu (ile żądań przyjąć przed oddaniem
 * pamięci innemu agentowi, 00 = bez limitu); CR62 bit 1 / bit 2 = polityka arbitra wysokiego /
 * niskiego priorytetu (0 stała, 1 karuzela). Na Tecrze CR1A 00, CR1B 75, CR1C 9D, CR62 40.
 * SR0D pomijamy: na układach Tridenta jego znaczenie zależy od odczytu SR0B.
 *
 * Dla każdego wariantu: zapis rejestrów pod blokadą ekranu przy bezczynnym układzie, potem
 * 100 wypełnień i 100 kopii 1024x512 silnikiem 2D (Blt) oraz zapis i odczyt 1 MB procesorem,
 * potem przywrócenie wartości wyjściowych. Ekran może migotać przy złym ustawieniu.
 *
 * Wynik: C:\TRIDTEST\ARBTEST.TXT. Kod wyjścia: 0 = OK.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define CW 1024
#define CH 512

static volatile BYTE *M;
static LPDIRECTDRAWSURFACE g_prim, g_c, g_d;

static int idle(void)
{
    DWORD i, ok = 0;
    for (i = 0; i < 2000000 && ok < 5; i++)
        ok = (!(*(volatile DWORD *)(M + 0x2370) & 0x100) &&
              (*(volatile DWORD *)(M + 0x2800) & 0x80000001u) == 0x80000001u) ? ok + 1 : 0;
    return ok >= 5;
}

static BYTE cr_rd(BYTE i) { BYTE x = M[0x3D4], v; M[0x3D4] = i; v = M[0x3D5]; M[0x3D4] = x; return v; }
static void cr_wr(BYTE i, BYTE v) { BYTE x = M[0x3D4]; M[0x3D4] = i; M[0x3D5] = v; M[0x3D4] = x; }

/* Zapis czterech rejestrów pod blokadą ekranu (Win16Mutex: GDI nie ruszy indeksu CRTC). */
static int set_regs(const BYTE r[4])
{
    DDSURFACEDESC d;
    int ok;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(g_prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    ok = idle();
    if (ok) {
        cr_wr(0x1A, r[0]);
        cr_wr(0x1B, r[1]);
        cr_wr(0x1C, r[2]);
        cr_wr(0x62, r[3]);
    }
    IDirectDrawSurface_Unlock(g_prim, NULL);
    return ok ? 0 : -2;
}

static double now_us(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1e6 / (double)f.QuadPart;
}

/* Liczy słowa 16-bit różne od wzorca: c = stały kolor; ref != NULL: porównanie z drugą
 * powierzchnią. Odczyt procesorem z pamięci karty, ok. 0,2 s na 1 MB. */
static DWORD verify(LPDIRECTDRAWSURFACE s, WORD c, LPDIRECTDRAWSURFACE ref)
{
    DDSURFACEDESC a, b;
    DWORD bad = 0, x, y;
    ZeroMemory(&a, sizeof a);
    a.dwSize = sizeof a;
    ZeroMemory(&b, sizeof b);
    b.dwSize = sizeof b;
    if (IDirectDrawSurface_Lock(s, NULL, &a, DDLOCK_WAIT | DDLOCK_READONLY, NULL) != DD_OK)
        return 0xFFFFFFFFu;
    if (ref && IDirectDrawSurface_Lock(ref, NULL, &b, DDLOCK_WAIT | DDLOCK_READONLY, NULL) != DD_OK) {
        IDirectDrawSurface_Unlock(s, NULL);
        return 0xFFFFFFFEu;
    }
    for (y = 0; y < CH; y++) {
        volatile DWORD *p = (volatile DWORD *)((BYTE *)a.lpSurface + y * a.lPitch);
        volatile DWORD *q = ref ? (volatile DWORD *)((BYTE *)b.lpSurface + y * b.lPitch) : NULL;
        for (x = 0; x < CW / 2; x++) {
            DWORD v = p[x], w = q ? q[x] : (DWORD)c << 16 | c;
            bad += ((v ^ w) & 0xFFFF) != 0;
            bad += ((v ^ w) >> 16) != 0;
        }
    }
    if (ref)
        IDirectDrawSurface_Unlock(ref, NULL);
    IDirectDrawSurface_Unlock(s, NULL);
    return bad;
}

static WORD g_color = 0x1111;

static void measure(const char *name, const BYTE r[4])
{
    DDBLTFX fx;
    DDSURFACEDESC sd;
    double t0, tf = 1e30, tc = 1e30, tw = 1e30, tr = 1e30, t;
    DWORD i, sum = 0, bf, bc;
    int k;

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    g_color = (WORD)(g_color * 5 + 0x3B7);
    fx.dwFillColor = g_color;
    for (k = 0; k < 3; k++) {
        t0 = now_us();
        for (i = 0; i < 100; i++)
            IDirectDrawSurface_Blt(g_c, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
        while (IDirectDrawSurface_GetBltStatus(g_c, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
            ;
        t = now_us() - t0;
        if (t < tf) tf = t;
        t0 = now_us();
        for (i = 0; i < 100; i++)
            IDirectDrawSurface_Blt(g_d, NULL, g_c, NULL, DDBLT_WAIT, NULL);
        while (IDirectDrawSurface_GetBltStatus(g_d, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
            ;
        t = now_us() - t0;
        if (t < tc) tc = t;
        ZeroMemory(&sd, sizeof sd);
        sd.dwSize = sizeof sd;
        if (IDirectDrawSurface_Lock(g_c, NULL, &sd, DDLOCK_WAIT, NULL) == DD_OK) {
            volatile DWORD *p = (volatile DWORD *)sd.lpSurface;
            DWORD n = (DWORD)sd.lPitch * CH / 4;
            t0 = now_us();
            for (i = 0; i < n; i++)
                p[i] = i;
            t = now_us() - t0;
            if (t < tw) tw = t;
            t0 = now_us();
            for (i = 0; i < n; i += 8)
                sum += p[i];
            t = now_us() - t0;
            if (t < tr) tr = t;
            IDirectDrawSurface_Unlock(g_c, NULL);
        }
    }
    /* sprawdzenie: wypełnienie kolorem, kopia C->D, porównanie */
    IDirectDrawSurface_Blt(g_c, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    while (IDirectDrawSurface_GetBltStatus(g_c, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
        ;
    bf = verify(g_c, g_color, NULL);
    IDirectDrawSurface_Blt(g_d, NULL, g_c, NULL, DDBLT_WAIT, NULL);
    while (IDirectDrawSurface_GetBltStatus(g_d, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
        ;
    bc = verify(g_d, 0, g_c);
    out("%-20s %02x %02x %02x %02x  wypeln. %4lu us %4lu MB/s bledy %lu  kopia %4lu us %3lu MB/s bledy %lu  CPU zapis %3lu MB/s%s\r\n",
        name, r[0], r[1], r[2], r[3],
        (DWORD)(tf / 100), (DWORD)(100.0 * CW * CH * 2 / tf), bf, (DWORD)(tc / 100),
        (DWORD)(200.0 * CW * CH * 2 / tc), bc, (DWORD)((double)CW * CH * 2 / tw),
        sum == 0x12345678u ? " " : "");
}

#define KEEP 0x100                          /* bez zmian */
#define OR2  0x102                          /* CR62 | 2 */
#define OR4  0x104                          /* CR62 | 4 */
static const struct { const char *name; short d[4]; } variants[] = {
    { "oryginal",            { KEEP, KEEP, KEEP, KEEP } },
    { "CR1C=00",             { KEEP, KEEP, 0x00, KEEP } },
    { "CR1C=01",             { KEEP, KEEP, 0x01, KEEP } },
    { "CR1C=10",             { KEEP, KEEP, 0x10, KEEP } },
    { "CR1C=40",             { KEEP, KEEP, 0x40, KEEP } },
    { "CR1C=80",             { KEEP, KEEP, 0x80, KEEP } },
    { "CR1C=c0",             { KEEP, KEEP, 0xC0, KEEP } },
    { "CR1C=ff",             { KEEP, KEEP, 0xFF, KEEP } },
    { "CR1B=00",             { KEEP, 0x00, KEEP, KEEP } },
    { "CR1B=ff",             { KEEP, 0xFF, KEEP, KEEP } },
    { "CR1B=00 CR1C=00",     { KEEP, 0x00, 0x00, KEEP } },
    { "CR1C=00 CR62|=4",     { KEEP, KEEP, 0x00, OR4 } },
    { "CR62|=2",             { KEEP, KEEP, KEEP, OR2 } },
    { "CR1A=40",             { 0x40, KEEP, KEEP, KEEP } },
    { "CR1A=ff",             { 0xFF, KEEP, KEEP, KEEP } },
    { "oryginal (kontrola)", { KEEP, KEEP, KEEP, KEEP } },
};

static int run(void)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    DDSURFACEDESC d;
    BYTE orig[4], r[4];
    unsigned i, j;
    int code = 0;

    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &g_prim, NULL) != DD_OK || !ring || !ring->mmio) {
        out("brak powierzchni ekranu albo adresu MMIO\r\n");
        code = 1;
        goto done;
    }
    M = (volatile BYTE *)ring->mmio;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    d.dwWidth = CW;
    d.dwHeight = CH;
    if (IDirectDraw_CreateSurface(dd, &d, &g_c, NULL) != DD_OK
        || IDirectDraw_CreateSurface(dd, &d, &g_d, NULL) != DD_OK) {
        out("brak pamieci karty na powierzchnie %dx%d\r\n", CW, CH);
        code = 2;
        goto done;
    }
    orig[0] = cr_rd(0x1A);
    orig[1] = cr_rd(0x1B);
    orig[2] = cr_rd(0x1C);
    orig[3] = cr_rd(0x62);
    out("przed: CR1A %02x CR1B %02x CR1C %02x CR62 %02x; kolumny: CR1A CR1B CR1C CR62\r\n",
        orig[0], orig[1], orig[2], orig[3]);
    for (i = 0; i < sizeof variants / sizeof variants[0]; i++) {
        for (j = 0; j < 4; j++) {
            short v = variants[i].d[j];
            r[j] = v == KEEP ? orig[j] : v > KEEP ? (BYTE)(orig[j] | (v & 0xFF)) : (BYTE)v;
        }
        if (set_regs(r) < 0) {
            out("%s: nie ustawiono (uklad zajety)\r\n", variants[i].name);
            continue;
        }
        measure(variants[i].name, r);
        set_regs(orig);
    }
    out("po: CR1A %02x CR1B %02x CR1C %02x CR62 %02x\r\n", cr_rd(0x1A), cr_rd(0x1B), cr_rd(0x1C), cr_rd(0x62));
done:
    if (g_c) IDirectDrawSurface_Release(g_c);
    if (g_d) IDirectDrawSurface_Release(g_d);
    if (g_prim) IDirectDrawSurface_Release(g_prim);
    IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\ARBTEST.TXT";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("ARBTEST\r\n");
    code = run();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
