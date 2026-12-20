/*
 * WCTEST.EXE [plik_wyników] [b|r|w|a]
 *
 * Czy zapis procesora do pamięci karty idzie z łączeniem zapisów (write-combining, MTRR typu
 * WC)? Diagnoza do docs/33. Bez odczytu MTRR (wymaga ring 0): rozpoznanie po zachowaniu.
 * Przy pamięci niebuforowanej (UC) każdy zapis to osobna transakcja, więc szybkość rośnie
 * z rozmiarem zapisu (4, 8, 16 B). Przy WC procesor składa zapisy w bufory 32 B i szybkość
 * zależy od magistrali, prawie nie od rozmiaru zapisu. Dla porównania zwykła pamięć RAM.
 *
 * Kilka powierzchni 512x256x16 w pamięci karty (różne miejsca, przesunięcie od początku
 * framebuffera G+0x20 w wyniku), na każdej: zapis 256 KB słowami 4 B, MMX 8 B, SSE 16 B
 * (movaps) i SSE bez buforowania (movntps), najlepszy z 5 przebiegów, z sfence na końcu.
 * Rozstrzygnięcie WC: 1 M zapisów pod ten sam adres. Przy WC zapisy łączą się w buforze
 * procesora i prawie nie wychodzą na magistralę (setki milionów na sekundę), przy UC każdy
 * idzie osobno (najwyżej kilkadziesiąt milionów). Do tego odczyt 64 KB słowami 4 B i MMX 8 B.
 *
 * Tryb b: na czas pomiarów karty CR39 |= 0x02 (drugi bit burst; Linux tridentfb ustawia
 * CR39 |= 0x06, oryginalny .drv zostawia 0x05), potem przywrócenie wartości wyjściowej.
 * Wynik 20.12.2026: bit 1 to burst odczytu (odczyt MMX 6 -> 9 MB/s, zapis bez zmian).
 * Tryb r: na czas pomiarów CR55 &= 0x3F i CR62 &= 0xBF, czyli to, co oryginalny .drv robi
 * przy opcji PCIRetryOff (G+0x62 bit 19), potem przywrócenie.
 * Tryb w: pomiar, potem framebuffer karty (FC000000-FDFFFFFF) przeniesiony z okna pamięci
 * mostka AGP 00:01.0 (MBASE/MLIMIT 0x20) do okna prefetchable (PMBASE/PMLIMIT 0x24, na Tecrze
 * wyłączone), pomiar i przywrócenie. Każda zmiana to jeden zapis dworda konfiguracji; przez
 * chwilę oba okna pokrywają framebuffer (oba prowadzą na AGP), luki nie ma. Tylko przy
 * wartościach wyjściowych 0x20 = FDF0F7F0 i 0x24 = 0000FFF0 (stan Tecry 20.12.2026).
 *
 * Na końcu (bez trybu) dwie tekstury 256x256 w pamięci AGP (DDSCAPS_TEXTURE |
 * DDSCAPS_NONLOCALVIDMEM): te same pomiary, jeden Lock na teksturę.
 *
 * Tryb a: mapa sterty tekstur AGP. Sterty DirectDraw z DDRAWI_DIRECTDRAW_GBL (vmiData:
 * flagi, początek, koniec; dla sterty z VMEMHEAP fpGARTLin i fpGARTDev), potem tekstury
 * 256x256 w AGP aż do braku miejsca i dla każdej: adres liniowy, adres AGP
 * (fpPhysicalVidMem z GBL_MORE), zapis 16 KB słowami 4 B i 64 K zapisów pod ten sam adres
 * (WC: setki milionów na sekundę, UC: kilkanaście). Pokazuje, która część apertury ma
 * łączenie zapisów (vgartd.vxd ustawia MTRR WC tylko na część apertury, docs/33).
 *
 * Ekranu nie dotyka. Wynik: C:\TRIDTEST\WCTEST.TXT. Kod wyjścia: 0 = OK.
 */
#include "bench.h"
#include <ddraw.h>
#include <ddrawi.h>
#include <dmemmgr.h>
#include "tridev.h"

#define SW 512
#define SH 256
#define NSURF 6
#define BYTES (SW * SH * 2)

static double now_us(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1e6 / (double)f.QuadPart;
}

static void w4(BYTE *p, DWORD n)
{
    volatile DWORD *d = (volatile DWORD *)p;
    DWORD i;
    for (i = 0; i < n / 4; i++)
        d[i] = i;
}

static void w8(BYTE *p, DWORD n)
{
    __asm__ volatile(
        "pxor %%mm0, %%mm0\n"
        "1: movq %%mm0, (%0)\n movq %%mm0, 8(%0)\n movq %%mm0, 16(%0)\n movq %%mm0, 24(%0)\n"
        "add $32, %0\n sub $32, %1\n jnz 1b\n emms\n"
        : "+r"(p), "+r"(n) : : "memory");
}

static void w16(BYTE *p, DWORD n)
{
    __asm__ volatile(
        "xorps %%xmm0, %%xmm0\n"
        "1: movaps %%xmm0, (%0)\n movaps %%xmm0, 16(%0)\n"
        "add $32, %0\n sub $32, %1\n jnz 1b\n sfence\n"
        : "+r"(p), "+r"(n) : : "memory");
}

static void w16nt(BYTE *p, DWORD n)
{
    __asm__ volatile(
        "xorps %%xmm0, %%xmm0\n"
        "1: movntps %%xmm0, (%0)\n movntps %%xmm0, 16(%0)\n"
        "add $32, %0\n sub $32, %1\n jnz 1b\n sfence\n"
        : "+r"(p), "+r"(n) : : "memory");
}

static void rd4(BYTE *p, DWORD n)
{
    volatile DWORD *d = (volatile DWORD *)p;
    DWORD i, s = 0;
    for (i = 0; i < n / 4; i++)
        s += d[i];
    (void)s;
}

static void rd8(BYTE *p, DWORD n)
{
    __asm__ volatile(
        "1: movq (%0), %%mm0\n movq 8(%0), %%mm1\n movq 16(%0), %%mm2\n movq 24(%0), %%mm3\n"
        "add $32, %0\n sub $32, %1\n jnz 1b\n emms\n"
        : "+r"(p), "+r"(n) : : "memory");
}

/* Zapisy pod ten sam adres: miliony na sekundę. */
static DWORD same_rate(BYTE *p)
{
    volatile DWORD *d = (volatile DWORD *)p;
    double best = 1e30, t;
    DWORD i;
    int k;
    for (k = 0; k < 3; k++) {
        t = now_us();
        for (i = 0; i < 1000000; i++)
            *d = i;
        __asm__ volatile("sfence" ::: "memory");
        t = now_us() - t;
        if (t < best)
            best = t;
    }
    return (DWORD)(1000000.0 / best);
}

static DWORD rate(void (*f)(BYTE *, DWORD), BYTE *p, DWORD n)
{
    double best = 1e30, t;
    int k;
    for (k = 0; k < 5; k++) {
        t = now_us();
        f(p, n);
        t = now_us() - t;
        if (t < best)
            best = t;
    }
    return (DWORD)(n / best);               /* B/µs = MB/s */
}

/* Wzorzec zapisany słowami 4 B i SSE 16 B, sprawdzony odczytem: liczba błędnych słów. */
static DWORD verify(BYTE *p, DWORD n)
{
    volatile DWORD *d = (volatile DWORD *)p;
    DWORD i, bad = 0;
    for (i = 0; i < n / 4; i++)
        d[i] = i * 0x9E3779B1u;
    __asm__ volatile("sfence" ::: "memory");
    for (i = 0; i < n / 4; i++)
        if (d[i] != i * 0x9E3779B1u)
            bad++;
    __asm__ volatile(
        "xorps %%xmm0, %%xmm0\n cmpeqps %%xmm0, %%xmm0\n"   /* jedynki; pcmpeqd xmm to SSE2, P3 go nie ma */
        "1: movntps %%xmm0, (%0)\n movntps %%xmm0, 16(%0)\n"
        "add $32, %0\n sub $32, %1\n jnz 1b\n sfence\n"
        : "+r"(p), "+r"(n) : : "memory");
    return bad;
}

static void line(const char *name, BYTE *p, DWORD n)
{
    DWORD rn = n < 65536 ? n : 65536, bad, bad2 = 0, i;
    out("%-28s %5lu %5lu %5lu %5lu MB/s  ten sam adres %4lu M/s  odczyt %4lu %4lu MB/s",
        name, rate(w4, p, n), rate(w8, p, n), rate(w16, p, n), rate(w16nt, p, n),
        same_rate(p), rate(rd4, p, rn), rate(rd8, p, rn));
    bad = verify(p, n);
    for (i = 0; i < n / 4; i++)             /* po verify: same jedynki z movntps */
        if (((volatile DWORD *)p)[i] != 0xFFFFFFFFu)
            bad2++;
    out("  bledy %lu/%lu\r\n", bad, bad2);
}

/* Lżejsza wersja dla wielu tekstur: 64 K zapisów pod ten sam adres, 16 KB słowami 4 B. */
static DWORD same_rate_small(BYTE *p)
{
    volatile DWORD *d = (volatile DWORD *)p;
    double best = 1e30, t;
    DWORD i;
    int k;
    for (k = 0; k < 2; k++) {
        t = now_us();
        for (i = 0; i < 65536; i++)
            *d = i;
        __asm__ volatile("sfence" ::: "memory");
        t = now_us() - t;
        if (t < best)
            best = t;
    }
    return (DWORD)(65536.0 / best);
}

#define NAGP 200

static void agp_map(LPDIRECTDRAW dd)
{
    static LPDIRECTDRAWSURFACE t[NAGP];
    LPDDRAWI_DIRECTDRAW_GBL g = NULL;
    DDSURFACEDESC d;
    int nt = 0, k;
    DWORD i;

    for (k = 0; k < NAGP; k++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM;
        d.dwWidth = d.dwHeight = 256;
        if (IDirectDraw_CreateSurface(dd, &d, &t[nt], NULL) != DD_OK)
            break;
        nt++;
    }
    out("tekstur AGP 256x256: %d\r\n", nt);
    if (nt) {
        LPDDRAWI_DDRAWSURFACE_INT si = (LPDDRAWI_DDRAWSURFACE_INT)t[0];
        if (!IsBadReadPtr(si, sizeof *si) && !IsBadReadPtr(si->lpLcl, sizeof *si->lpLcl)
            && !IsBadReadPtr(si->lpLcl->lpGbl, sizeof *si->lpLcl->lpGbl))
            g = si->lpLcl->lpGbl->lpDD;
    }
    if (g && !IsBadReadPtr(g, sizeof *g) && g->vmiData.dwNumHeaps < 16
        && !IsBadReadPtr(g->vmiData.pvmList, g->vmiData.dwNumHeaps * sizeof(VIDMEM))) {
        for (i = 0; i < g->vmiData.dwNumHeaps; i++) {
            LPVIDMEM v = &g->vmiData.pvmList[i];
            LPVMEMHEAP h = v->lpHeap;
            out("sterta %lu: flagi %02lx, %08lx-%08lx, caps %08lx", i, v->dwFlags, v->fpStart,
                v->fpEnd, v->ddsCaps.dwCaps);
            if (h && !IsBadReadPtr(h, 8 * sizeof(DWORD)))
                out(", GARTLin %08lx, GARTDev %08lx, rozmiar %lu KB, zatwierdzone %lu KB",
                    h->fpGARTLin, h->fpGARTDev, h->dwTotalSize >> 10, h->dwCommitedSize >> 10);
            out("\r\n");
        }
    } else
        out("sterty: DDRAWI_DIRECTDRAW_GBL nieczytelny\r\n");
    out("nr  liniowy   AGP       zapis 4 B  ten sam adres\r\n");
    for (k = 0; k < nt; k++) {
        LPDDRAWI_DDRAWSURFACE_INT si = (LPDDRAWI_DDRAWSURFACE_INT)t[k];
        DWORD phys = 0;
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        if (IDirectDrawSurface_Lock(t[k], NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL) != DD_OK)
            continue;
        if (!IsBadReadPtr(si->lpLcl->lpGbl, sizeof *si->lpLcl->lpGbl)) {
            LPDDRAWI_DDRAWSURFACE_GBL sg = si->lpLcl->lpGbl;
            LPDDRAWI_DDRAWSURFACE_GBL_MORE m = NULL;
            if (!IsBadReadPtr((BYTE *)sg - 4, 4))
                m = GET_LPDDRAWSURFACE_GBL_MORE(sg);
            if (m && !IsBadReadPtr(m, 8))
                phys = m->fpPhysicalVidMem;
        }
        {
            BYTE *p = (BYTE *)(((DWORD)d.lpSurface + 31) & ~31u);
            out("%3d %08lx  %08lx  %5lu MB/s  %4lu M/s\r\n", k, (DWORD)d.lpSurface, phys,
                rate(w4, p, 16384), same_rate_small(p));
        }
        IDirectDrawSurface_Unlock(t[k], NULL);
    }
    for (k = 0; k < nt; k++)
        IDirectDrawSurface_Release(t[k]);
}

static volatile BYTE *M;
static BYTE cr_rd(BYTE i) { BYTE x = M[0x3D4], v; M[0x3D4] = i; v = M[0x3D5]; M[0x3D4] = x; return v; }
static void cr_wr(BYTE i, BYTE v) { BYTE x = M[0x3D4]; M[0x3D4] = i; M[0x3D5] = v; M[0x3D4] = x; }
static int g_burst, g_retry, g_window, g_agpmap;

static DWORD cfg_rd(DWORD dev, DWORD reg)
{
    DWORD v;
    __asm__ volatile("outl %0, %w1" : : "a"(0x80000000u | dev << 11 | (reg & 0xFC)), "Nd"(0xCF8));
    __asm__ volatile("inl %w1, %0" : "=a"(v) : "Nd"(0xCFC));
    return v;
}

static void cfg_wr(DWORD dev, DWORD reg, DWORD v)
{
    __asm__ volatile("outl %0, %w1" : : "a"(0x80000000u | dev << 11 | (reg & 0xFC)), "Nd"(0xCF8));
    __asm__ volatile("outl %0, %w1" : : "a"(v), "Nd"(0xCFC));
}

static void measure(LPDIRECTDRAWSURFACE *s, int n, DWORD fb)
{
    DDSURFACEDESC d;
    char name[64];
    int i;
    for (i = 0; i < n; i++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        if (IDirectDrawSurface_Lock(s[i], NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL) != DD_OK)
            continue;
        {
            BYTE *p = (BYTE *)(((DWORD)d.lpSurface + 31) & ~31u);
            DWORD len = ((DWORD)d.lPitch * SH - 64) & ~31u;
            wsprintfA(name, "karta +%07lx (pitch %ld)", fb ? (DWORD)d.lpSurface - fb : (DWORD)d.lpSurface,
                      d.lPitch);
            line(name, p, len);
        }
        IDirectDrawSurface_Unlock(s[i], NULL);
    }
}

static int run(void)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE s[NSURF];
    DDSURFACEDESC d;
    BYTE *ram;
    DWORD fb = ring ? ring->fb : 0;
    int i, n = 0;

    ram = (BYTE *)VirtualAlloc(NULL, BYTES + 64, MEM_COMMIT, PAGE_READWRITE);
    if (!ram)
        return 1;
    out("kolumny: zapis 4 B, MMX 8 B, SSE 16 B, SSE movntps; framebuffer G+0x20 = %08lx\r\n", fb);
    if ((g_burst || g_retry) && (!ring || !ring->mmio))
        return 4;
    line("RAM (zwykla pamiec)", (BYTE *)(((DWORD)ram + 31) & ~31u), BYTES);
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    if (g_agpmap) {
        agp_map(dd);
        IDirectDraw_Release(dd);
        VirtualFree(ram, 0, MEM_RELEASE);
        return 0;
    }
    for (i = 0; i < NSURF; i++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
        d.dwWidth = SW;
        d.dwHeight = SH;
        if (IDirectDraw_CreateSurface(dd, &d, &s[n], NULL) != DD_OK)
            break;
        n++;
    }
    {
        BYTE cr39 = 0, cr55 = 0, cr62 = 0;
        if (g_retry) {
            M = (volatile BYTE *)ring->mmio;
            cr55 = cr_rd(0x55);
            cr62 = cr_rd(0x62);
            cr_wr(0x55, (BYTE)(cr55 & 0x3F));
            cr_wr(0x62, (BYTE)(cr62 & 0xBF));
            out("CR55 %02x -> %02x, CR62 %02x -> %02x\r\n", cr55, cr_rd(0x55), cr62, cr_rd(0x62));
        }
        if (g_burst) {
            M = (volatile BYTE *)ring->mmio;
            cr39 = cr_rd(0x39);
            cr_wr(0x39, (BYTE)(cr39 | 0x02));
            out("CR39 %02x -> %02x\r\n", cr39, cr_rd(0x39));
        }
    if (g_window) {
        DWORD o20 = cfg_rd(1, 0x20), o24 = cfg_rd(1, 0x24);
        out("przed (okno zwykle):\r\n");
        measure(s, n, fb);
        if (o20 != 0xFDF0F7F0u || o24 != 0x0000FFF0u) {
            out("okna mostka inne niz oczekiwane: 0x20 %08lx, 0x24 %08lx; bez zmian\r\n", o20, o24);
        } else {
            cfg_wr(1, 0x24, 0xFDF0FC00u);   /* prefetchable FC000000-FDFFFFFF */
            cfg_wr(1, 0x20, 0xFBF0F7F0u);   /* zwykle F7F00000-FBFFFFFF */
            out("okna mostka: 0x20 %08lx, 0x24 %08lx\r\n", cfg_rd(1, 0x20), cfg_rd(1, 0x24));
            measure(s, n, fb);
            cfg_wr(1, 0x20, o20);
            cfg_wr(1, 0x24, o24);
            out("przywrocone: 0x20 %08lx, 0x24 %08lx\r\n", cfg_rd(1, 0x20), cfg_rd(1, 0x24));
        }
    } else {
        measure(s, n, fb);
        if (!g_burst && !g_retry) {
            LPDIRECTDRAWSURFACE t[2];
            int nt = 0, k;
            for (k = 0; k < 2; k++) {
                ZeroMemory(&d, sizeof d);
                d.dwSize = sizeof d;
                d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
                d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM;
                d.dwWidth = d.dwHeight = 256;
                if (IDirectDraw_CreateSurface(dd, &d, &t[nt], NULL) != DD_OK) {
                    out("tekstura AGP %d: CreateSurface nie udal sie\r\n", k);
                    break;
                }
                nt++;
            }
            for (k = 0; k < nt; k++) {
                ZeroMemory(&d, sizeof d);
                d.dwSize = sizeof d;
                if (IDirectDrawSurface_GetSurfaceDesc(t[k], &d) == DD_OK)
                    out("tekstura %d: caps %08lx (%s), pitch %ld\r\n", k, d.ddsCaps.dwCaps,
                        (d.ddsCaps.dwCaps & DDSCAPS_NONLOCALVIDMEM) ? "AGP" : "nie AGP", d.lPitch);
            }
            measure(t, nt, fb);
            for (k = 0; k < nt; k++)
                IDirectDrawSurface_Release(t[k]);
        }
    }
        if (g_burst) {
            cr_wr(0x39, cr39);
            out("CR39 przywrocony: %02x\r\n", cr_rd(0x39));
        }
        if (g_retry) {
            cr_wr(0x62, cr62);
            cr_wr(0x55, cr55);
            out("przywrocone: CR55 %02x, CR62 %02x\r\n", cr_rd(0x55), cr_rd(0x62));
        }
    }
    for (i = 0; i < n; i++)
        IDirectDrawSurface_Release(s[i]);
    IDirectDraw_Release(dd);
    VirtualFree(ram, 0, MEM_RELEASE);
    return n ? 0 : 2;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\WCTEST.TXT";
    int code;
    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p))) {
        g_burst = *a == 'b';
        g_retry = *a == 'r';
        g_window = *a == 'w';
        g_agpmap = *a == 'a';
    }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("WCTEST\r\n");
    code = run();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
