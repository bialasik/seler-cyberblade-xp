/*
 * ENGTEST.EXE: eksperymenty z silnikiem 2D przez MMIO, pytania etapu N1 z
 * docs/06-tryb-new.md. Kod własny; rejestry według opisu w docs/03 i docs/06.
 *
 *   ENGTEST [plik_wyników] [testy]
 *
 * Wyniki domyślnie w C:\TRIDTEST\ENGTEST.TXT. Testy to litery (domyślnie "abcdge"):
 *   a  odczyt rejestrów silnika (czy wracają zapisane wartości)
 *   b  przebieg 0x2800, 0x2120 i 0x2370 w trakcie wypełnienia 512x256
 *   c  kopia w obrębie jednej powierzchni z nakładaniem, cztery kierunki
 *   d  wypełnienia i kopie bez dodatkowych blitów 1x1, sprawdzone odczytem
 *   g  druga operacja zaprogramowana po samym bicie 31 rejestru 0x2800, gdy silnik
 *      jeszcze pracuje (tak czeka oryginał w trybie MMIO): czy obie wychodzą dobrze
 *   e  zapis do 0x216C tej samej wartości (początek obrazu 0): przebieg 0x2120 bit 2
 *   h  to samo przy zgaszonym i zapalonym bicie 2 rejestru CRTC 0x51 (NOVSYNC u oryginału);
 *      CR51 wraca potem do stanu zastanego
 *   f  druga operacja bez żadnego czekania (ryzyko zawieszenia; tylko jawnie)
 *
 * Adresy MMIO, framebuffera i G bierze z pamięci współdzielonej pośrednika HAL-a
 * (tryb measure albo new), więc wymaga naszego trid9910.dll. Działa w oknie, na dwóch
 * powierzchniach 512x256 w pamięci karty, tylko przy pulpicie w 16 bpp. Każdy test idzie
 * pod blokadą powierzchni ekranu: DirectDraw trzyma wtedy Win16Mutex, więc GDI nie
 * programuje silnika w tym samym czasie. W trakcie blokady tylko RDTSC i pamięć;
 * wyniki trafiają do pliku po jej zwolnieniu.
 *
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = silnik nie wrócił do bezczynności.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define SW 512
#define SH 256

#define R_STATUS 0x2120
#define R_CMD    0x2124
#define R_FLAGS  0x2128
#define R_DSTXY  0x2138
#define R_SRCXY  0x213C
#define R_SIZE   0x2140
#define R_DST    0x2150
#define R_SRC    0x2154
#define R_FG     0x2158
#define R_BG     0x215C
#define R_START  0x216C
#define R_LIST   0x2370
#define R_ENGINE 0x2800

/* Bezczynność wg trid9910.drv: 0x2800 & 0xC1FF77FF == 0x80AA02FF (docs/03). */
#define IDLE_MASK 0xC1FF77FFu
#define IDLE_WANT 0x80AA02FFu

static volatile BYTE *M;
static DWORD g_extra;                     /* bity 16 i 17 słowa komendy (z G+0x5E) */
static unsigned long long g_cyc_us;       /* cykle RDTSC na mikrosekundę */
static int g_stuck;                       /* silnik nie wrócił do bezczynności */

typedef struct SURF {
    LPDIRECTDRAWSURFACE s;
    WORD *p;                              /* adres liniowy */
    DWORD off, pitch;                     /* offset od framebuffera, pitch w bajtach */
} SURF;

static SURF s1, s2;

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }
static inline void W(DWORD r, DWORD v) { *(volatile DWORD *)(M + r) = v; }

static DWORD surf_reg(const SURF *s)
{
    return (s->off >> 4 & 0x1FFFFF) | (s->pitch >> 4) << 22;
}

static inline WORD *px(const SURF *s, DWORD x, DWORD y)
{
    return (WORD *)((BYTE *)s->p + y * s->pitch) + x;
}

/* Czeka na bezczynność, najwyżej 100 ms. 0 = OK. */
static int wait_idle(void)
{
    unsigned long long t0 = rdtsc();

    while ((R(R_ENGINE) & IDLE_MASK) != IDLE_WANT)
        if (rdtsc() - t0 > g_cyc_us * 100000) {
            g_stuck = 1;
            return -1;
        }
    return 0;
}

/* Czeka na bit 31 rejestru 0x2800, najwyżej 100 ms. Zwraca 0x2800 z chwili spełnienia. */
static DWORD wait_b31(void)
{
    unsigned long long t0 = rdtsc();
    DWORD v;

    while (!((v = R(R_ENGINE)) & 0x80000000u))
        if (rdtsc() - t0 > g_cyc_us * 100000) {
            g_stuck = 1;
            break;
        }
    return v;
}

static void fill(const SURF *d, DWORD x, DWORD y, DWORD w, DWORD h, DWORD color)
{
    W(R_DST, surf_reg(d));
    W(R_FG, color);
    W(R_DSTXY, x << 16 | y);
    W(R_SIZE, w << 16 | h);
    W(R_FLAGS, 0x4000);
    W(R_BG, 0xFFFF);
    W(R_CMD, 0xF0000000u | g_extra | 1 << 8 | 2);
}

static void copy(const SURF *d, DWORD dx, DWORD dy, const SURF *s, DWORD sx, DWORD sy,
                 DWORD w, DWORD h)
{
    W(R_DST, surf_reg(d));
    W(R_SRC, surf_reg(s));
    W(R_SRCXY, sx << 16 | sy);
    W(R_DSTXY, dx << 16 | dy);
    W(R_SIZE, w << 16 | h);
    W(R_FLAGS, 4);
    W(R_CMD, 0xCC000000u | g_extra | 1 << 8 | 1);
}

/* Liczba pikseli prostokąta różnych od koloru; *first = pierwszy (x << 16 | y). */
static DWORD check_fill(const SURF *s, DWORD x, DWORD y, DWORD w, DWORD h, WORD c, DWORD *first)
{
    DWORD i, j, bad = 0;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (*px(s, x + i, y + j) != c && !bad++)
                *first = (x + i) << 16 | (y + j);
    return bad;
}

static WORD pattern(DWORD x, DWORD y)
{
    return (WORD)(x * 7 + y * 131 + 0x1234);
}

static void put_pattern(const SURF *s)
{
    DWORD x, y;

    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++)
            *px(s, x, y) = pattern(x, y);
}

static DWORD rnd_state = 12345;
static DWORD rnd(DWORD n)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return (rnd_state >> 8) % n;
}

/* ---------- zapis przebiegu rejestrów ---------- */

typedef struct SAMPLE { DWORD t, e, s, l; } SAMPLE;
static SAMPLE g_tl[256];
static DWORD g_ntl;

/* Próbkuje 0x2800, 0x2120, 0x2370 od t0 i zapisuje zmiany; kończy po us mikrosekundach
 * albo po stop_idle_us ciągłej bezczynności (0: nie kończy przy bezczynności). */
static void timeline(unsigned long long t0, DWORD us_max, DWORD stop_idle_us)
{
    DWORD e0 = 0xFFFFFFFF, s0 = 0xFFFFFFFF, l0 = 0xFFFFFFFF;
    unsigned long long idle_since = 0, t;

    g_ntl = 0;
    for (;;) {
        DWORD e = R(R_ENGINE), s = R(R_STATUS), l = R(R_LIST);
        t = rdtsc();
        if ((e != e0 || s != s0 || l != l0) && g_ntl < 256) {
            g_tl[g_ntl].t = (DWORD)((t - t0) / g_cyc_us);
            g_tl[g_ntl].e = e;
            g_tl[g_ntl].s = s;
            g_tl[g_ntl].l = l;
            g_ntl++;
            e0 = e, s0 = s, l0 = l;
        }
        if (stop_idle_us) {
            if ((e & IDLE_MASK) == IDLE_WANT) {
                if (!idle_since)
                    idle_since = t;
                else if (t - idle_since > g_cyc_us * stop_idle_us)
                    break;
            } else {
                idle_since = 0;
            }
        }
        if (t - t0 > g_cyc_us * us_max)
            break;
    }
}

static void print_timeline(void)
{
    DWORD i;

    out("  %8s  %8s  %8s  %8s\r\n", "us", "0x2800", "0x2120", "0x2370");
    for (i = 0; i < g_ntl; i++)
        out("  %8lu  %08lx  %08lx  %08lx\r\n", g_tl[i].t, g_tl[i].e, g_tl[i].s, g_tl[i].l);
    if (g_ntl == 256)
        out("  (bufor pełny)\r\n");
}

/* ---------- testy ---------- */

static void test_a(void)
{
    static const DWORD regs[] = { R_FLAGS, R_DSTXY, R_SRCXY, R_SIZE, R_DST, R_SRC, R_FG, R_BG };
    DWORD before[8], after[8], i;

    for (i = 0; i < 8; i++)
        before[i] = R(regs[i]);
    for (i = 0; i < 8; i++)
        W(regs[i], 0x00120034u + i * 0x00010001u);
    for (i = 0; i < 8; i++)
        after[i] = R(regs[i]);
    for (i = 0; i < 8; i++)
        W(regs[i], before[i]);
    out("a) rejestry: przed, po zapisie 0x00120034+i*0x00010001 (bez komendy)\r\n");
    for (i = 0; i < 8; i++)
        out("  %04lx  %08lx  %08lx%s\r\n", regs[i], before[i], after[i],
            after[i] == 0x00120034u + i * 0x00010001u ? "  (wraca)" : "");
    out("  0x2120 %08lx  0x2124 %08lx  0x216C %08lx  0x2370 %08lx  0x2800 %08lx\r\n",
        R(R_STATUS), R(R_CMD), R(R_START), R(R_LIST), R(R_ENGINE));
}

static void test_b(void)
{
    unsigned long long t0;

    if (wait_idle())
        return;
    t0 = rdtsc();
    fill(&s1, 0, 0, SW, SH, 0x5A5A);
    timeline(t0, 20000, 50);
}

static const struct { DWORD sx, sy, dx, dy; const char *name; } k_dir[] = {
    { 0, 0, 8, 4, "cel w prawo i w dol" },
    { 8, 4, 0, 0, "cel w lewo i w gore" },
    { 0, 4, 8, 0, "cel w prawo i w gore" },
    { 8, 0, 0, 4, "cel w lewo i w dol" },
};
static DWORD g_dir_bad[4], g_dir_first[4];

static void test_c_one(int k)
{
    DWORD x, y, w = 300, h = 200, bad = 0;

    put_pattern(&s1);
    if (wait_idle())
        return;
    copy(&s1, k_dir[k].dx, k_dir[k].dy, &s1, k_dir[k].sx, k_dir[k].sy, w, h);
    if (wait_idle())
        return;
    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++) {
            WORD want = pattern(x, y);
            if (x >= k_dir[k].dx && x < k_dir[k].dx + w && y >= k_dir[k].dy && y < k_dir[k].dy + h)
                want = pattern(x - k_dir[k].dx + k_dir[k].sx, y - k_dir[k].dy + k_dir[k].sy);
            if (*px(&s1, x, y) != want && !bad++)
                g_dir_first[k] = x << 16 | y;
        }
    g_dir_bad[k] = bad;
}

static DWORD g_d_fill_bad, g_d_copy_bad, g_d_first;

static void test_d(void)
{
    DWORD i, first = 0;

    g_d_fill_bad = g_d_copy_bad = 0;
    for (i = 0; i < 300 && !g_stuck; i++) {
        DWORD w = 1 + rnd(SW), h = 1 + rnd(SH), x = rnd(SW - w + 1), y = rnd(SH - h + 1);
        WORD c = (WORD)rnd(0x10000);
        if (wait_idle())
            return;
        fill(&s2, x, y, w, h, c);
        if (wait_idle())
            return;
        if (check_fill(&s2, x, y, w, h, c, &first) && !g_d_fill_bad++)
            g_d_first = first;
    }
    put_pattern(&s1);
    for (i = 0; i < 300 && !g_stuck; i++) {
        DWORD w = 1 + rnd(SW), h = 1 + rnd(SH), sx = rnd(SW - w + 1), sy = rnd(SH - h + 1);
        DWORD dx = rnd(SW - w + 1), dy = rnd(SH - h + 1), a, b, bad = 0;
        if (wait_idle())
            return;
        copy(&s2, dx, dy, &s1, sx, sy, w, h);
        if (wait_idle())
            return;
        for (b = 0; b < h && !bad; b++)
            for (a = 0; a < w; a++)
                if (*px(&s2, dx + a, dy + b) != pattern(sx + a, sy + b)) {
                    bad = 1;
                    break;
                }
        g_d_copy_bad += bad;
    }
}

typedef struct GRES { DWORD e_at_b31, us_b31, us_idle, bad1, bad2; } GRES;
static GRES g_g[40];

/* Druga operacja po bicie 31 (wait_b31) albo bez czekania (nowait). */
static void test_two(GRES *r, int nowait, DWORD i)
{
    unsigned long long t0;
    WORD c1 = (WORD)(0x1000 + i * 77), c2 = (WORD)(0x8000 + i * 33);
    DWORD first = 0;

    if (wait_idle())
        return;
    t0 = rdtsc();
    fill(&s1, 0, 0, SW, SH, c1);
    if (nowait) {
        r->e_at_b31 = R(R_ENGINE);
        r->us_b31 = 0;
    } else {
        r->e_at_b31 = wait_b31();
        r->us_b31 = (DWORD)((rdtsc() - t0) / g_cyc_us);
    }
    fill(&s2, 16, 16, 64, 32, c2);
    if (wait_idle())
        return;
    r->us_idle = (DWORD)((rdtsc() - t0) / g_cyc_us);
    r->bad1 = check_fill(&s1, 0, 0, SW, SH, c1, &first);
    r->bad2 = check_fill(&s2, 16, 16, 64, 32, c2, &first);
}

static DWORD g_e_before, g_e_after;
static int g_e_done;

/* Czeka, aż nie będzie oczekującej zmiany początku obrazu (0x2120 bit 2), najwyżej 50 ms. */
static void eng_wait_flip(void)
{
    unsigned long long t0 = rdtsc();
    while (!(R(R_STATUS) & 4) && rdtsc() - t0 < g_cyc_us * 50000)
        ;
}

/* CRTC przez lustro portów VGA w MMIO (G+0x62 bit 26) albo przez porty, jak oryginał. */
static int g_crtc_mmio;

static BYTE crtc_rd(BYTE idx)
{
    BYTE v;
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3D4) = idx;
        return *(volatile BYTE *)(M + 0x3D5);
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"((WORD)0x3D5));
    return v;
}

static void crtc_wr(BYTE idx, BYTE v)
{
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3D4) = idx;
        *(volatile BYTE *)(M + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

static BYTE g_h_cr51;
static SAMPLE g_h_tl[2][32];
static DWORD g_h_n[2];
static int g_h_done;

static void test_h(void)
{
    int k;
    DWORD i;

    g_h_done = 0;
    if (R(R_START) != 0x06000000u || wait_idle())
        return;
    g_h_cr51 = crtc_rd(0x51);
    for (k = 0; k < 2; k++) {
        unsigned long long t0;
        crtc_wr(0x51, k ? (BYTE)(g_h_cr51 | 4) : (BYTE)(g_h_cr51 & ~4));
        eng_wait_flip();
        t0 = rdtsc();
        W(R_START, 0x06000000u);
        timeline(t0, 40000, 0);
        g_h_n[k] = g_ntl < 32 ? g_ntl : 32;
        for (i = 0; i < g_h_n[k]; i++)
            g_h_tl[k][i] = g_tl[i];
    }
    crtc_wr(0x51, g_h_cr51);
    g_h_done = 1;
}

static void test_e(void)
{
    unsigned long long t0;

    g_e_before = R(R_START);
    g_e_done = 0;
    if (g_e_before != 0x06000000u)       /* tylko początek obrazu 0 z bitami 25 i 26 */
        return;
    if (wait_idle())
        return;
    t0 = rdtsc();
    W(R_START, g_e_before);
    timeline(t0, 40000, 0);
    g_e_after = R(R_START);
    g_e_done = 1;
}

/* ---------- przygotowanie ---------- */

static int make_surf(LPDIRECTDRAW dd, SURF *s, DWORD fb)
{
    DDSURFACEDESC d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = SW;
    d.dwHeight = SH;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    if (IDirectDraw_CreateSurface(dd, &d, &s->s, NULL) != DD_OK)
        return -1;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(s->s, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    s->p = d.lpSurface;
    s->pitch = (DWORD)d.lPitch;
    IDirectDrawSurface_Unlock(s->s, NULL);
    s->off = (DWORD)s->p - fb;
    if (s->off >= 16u << 20 || (s->off & 15) || (s->pitch & 15))
        return -1;
    return 0;
}

static void calibrate(void)
{
    LONGLONG a = now(), b;
    unsigned long long t0 = rdtsc();

    do
        b = now();
    while (us(b - a) < 20000);
    g_cyc_us = (rdtsc() - t0) / us(b - a);
    if (!g_cyc_us)
        g_cyc_us = 1;
}

static int run(const char *tests)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    const char *t;
    int code = 0, k;
    DWORD i;

    if (!ring || !ring->mmio || !ring->fb || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie measure albo new)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    {
        DWORD g5e = *(DWORD *)(ring->g_flat + 0x5E);
        DWORD g5a = *(DWORD *)(ring->g_flat + 0x5A), g62 = *(DWORD *)(ring->g_flat + 0x62);
        g_extra = (g5e & 4 ? 0x20000u : 0) | (g5e & 0x10 ? 0 : 0x10000u);
        g_crtc_mmio = (g62 & 0x04000000u) != 0;
        out("MMIO %08lx, framebuffer %08lx, G %08lx, G+0x5E %08lx, bity komendy %08lx\r\n",
            ring->mmio, ring->fb, ring->g_flat, g5e, g_extra);
        out("G+0x56 %08lx, G+0x5A %08lx, G+0x62 %08lx (CRTC przez %s)\r\n",
            *(DWORD *)(ring->g_flat + 0x56), g5a, g62, g_crtc_mmio ? "MMIO" : "porty");
    }
    calibrate();
    out("zegar: %lu MHz\r\n", (DWORD)g_cyc_us);

    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 2;
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) {
        code = 3;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    IDirectDraw_GetDisplayMode(dd, &d);
    if (d.ddpfPixelFormat.dwRGBBitCount != 16) {
        out("pulpit nie jest w 16 bpp (%lu)\r\n", d.ddpfPixelFormat.dwRGBBitCount);
        code = 4;
        goto done;
    }
    if (make_surf(dd, &s1, ring->fb) || make_surf(dd, &s2, ring->fb)) {
        out("nie udalo sie przygotowac powierzchni\r\n");
        code = 5;
        goto done;
    }
    out("powierzchnie: offset %08lx i %08lx, pitch %lu\r\n\r\n", s1.off, s2.off, s1.pitch);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 6;
        goto done;
    }

    for (t = tests; *t && !g_stuck; t++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        mark((DWORD)(BYTE)*t);
        /* Blokada ekranu = Win16Mutex: GDI stoi, dopóki trwa test. */
        if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
            code = 7;
            break;
        }
        switch (*t) {
        case 'a': test_a(); break;
        case 'b': test_b(); break;
        case 'c': for (k = 0; k < 4; k++) test_c_one(k); break;
        case 'd': test_d(); break;
        case 'e': test_e(); break;
        case 'h': test_h(); break;
        case 'g': for (i = 0; i < 20; i++) test_two(&g_g[i], 0, i); break;
        case 'f': for (i = 0; i < 20; i++) test_two(&g_g[20 + i], 1, i); break;
        }
        IDirectDrawSurface_Unlock(prim, NULL);
        switch (*t) {
        case 'b':
            out("b) przebieg rejestrow, wypelnienie 512x256 od t = 0:\r\n");
            print_timeline();
            break;
        case 'c':
            out("c) kopia z nakladaniem 300x200 w jednej powierzchni, flagi 0x2128 = 4:\r\n");
            for (k = 0; k < 4; k++)
                out("  %-24s zle piksele %6lu%s\r\n", k_dir[k].name, g_dir_bad[k],
                    g_dir_bad[k] ? " (pierwszy: zob. nizej)" : "");
            for (k = 0; k < 4; k++)
                if (g_dir_bad[k])
                    out("  %-24s pierwszy zly piksel x=%lu y=%lu\r\n", k_dir[k].name,
                        g_dir_first[k] >> 16, g_dir_first[k] & 0xFFFF);
            break;
        case 'd':
            out("d) bez blitow 1x1: 300 wypelnien, zle %lu; 300 kopii, zle %lu\r\n",
                g_d_fill_bad, g_d_copy_bad);
            if (g_d_fill_bad)
                out("  pierwszy zly piksel wypelnienia x=%lu y=%lu\r\n", g_d_first >> 16,
                    g_d_first & 0xFFFF);
            break;
        case 'e':
            if (!g_e_done) {
                out("e) pominiety: 0x216C = %08lx (oczekiwane 06000000)\r\n", g_e_before);
                break;
            }
            out("e) zapis 0x216C = %08lx, po %08lx; przebieg od zapisu:\r\n", g_e_before, g_e_after);
            print_timeline();
            break;
        case 'h':
            if (!g_h_done) {
                out("h) pominiety: 0x216C = %08lx\r\n", R(R_START));
                break;
            }
            out("h) CR51 zastany %02lx; zapis 0x216C przy CR51 bit 2 = 0, potem = 1:\r\n",
                (DWORD)g_h_cr51);
            for (k = 0; k < 2; k++) {
                out("  CR51 bit 2 = %d:\r\n", k);
                for (i = 0; i < g_h_n[k]; i++)
                    out("  %8lu  %08lx  %08lx  %08lx\r\n", g_h_tl[k][i].t, g_h_tl[k][i].e,
                        g_h_tl[k][i].s, g_h_tl[k][i].l);
            }
            break;
        case 'g':
        case 'f':
            out("%c) druga operacja %s; wypelnienie 512x256, potem 64x32 w drugiej powierzchni:\r\n",
                *t, *t == 'g' ? "po bicie 31 rejestru 0x2800" : "BEZ czekania");
            out("  %3s  %8s  %8s  %8s  %8s  %8s\r\n", "nr", "0x2800", "us b31", "us koniec",
                "zle 1", "zle 2");
            for (i = 0; i < 20; i++) {
                GRES *r = &g_g[(*t == 'g' ? 0 : 20) + i];
                out("  %3lu  %08lx  %8lu  %8lu  %8lu  %8lu\r\n", i, r->e_at_b31, r->us_b31,
                    r->us_idle, r->bad1, r->bad2);
            }
            break;
        }
    }
    if (g_stuck) {
        out("SILNIK NIE WROCIL DO BEZCZYNNOSCI: 0x2120 %08lx 0x2370 %08lx 0x2800 %08lx\r\n",
            R(R_STATUS), R(R_LIST), R(R_ENGINE));
        code = 10;
    }
    mark(0);
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (s2.s)
        IDirectDrawSurface_Release(s2.s);
    if (s1.s)
        IDirectDrawSurface_Release(s1.s);
    IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\ENGTEST.TXT", *tests = "abcdge";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        tests = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("ENGTEST, testy %s, pierscien %s\r\n", tests, bench_ring() ? "tak" : "nie");
    code = run(tests);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
