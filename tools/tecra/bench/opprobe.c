/*
 * OPPROBE.EXE: szukanie nieopisanych operacji silnika 2D (docs/11, skalowanie Tibii 7.6).
 * Kod własny; rejestry według docs/03 i docs/06.
 *   OPPROBE [plik_wyników] [od] [do]
 * Wyniki domyślnie w C:\TRIDTEST\OPPROBE.TXT, postęp (zapisywany na dysk przed i po
 * każdym przypadku, żeby po zawieszeniu było wiadomo, który je wywołał) w pliku o tej
 * samej nazwie z rozszerzeniem .LOG. Przypadki od..do (numery z tabeli k_case), domyślnie
 * wszystkie z tabeli. Numery od NCASE (37) do NCASE + 239 to kody operacji 16-255 przy
 * kopii z przycinaniem; z nich wypisywane są tylko te, które dają coś innego niż kopia.
 *
 * Każdy przypadek: druga powierzchnia 512x256 wypełniona kolorem 0xFFFF, potem jedna
 * operacja z pierwszej powierzchni (wzór: piksel = x | (y & 0x7F) << 8, więc wartość
 * mniejsza od 0x8000 mówi, z którego miejsca źródła przyszedł piksel). Parametry stałe:
 * źródło (8,8), cel (100,50), rozmiar 40x30, 0x2144 = 20<<16 | 15 (gdyby jakaś operacja
 * brała stamtąd rozmiar źródła), kolor pierwszego planu 0xF81F, tła 0xC01F, przycinanie
 * sprzętowe (0x2148/0x214C, bit 30 rejestru 0x2128, jak w BITBLT .drv) do całej drugiej
 * powierzchni. Zmienia się kod operacji (bajt 0 rejestru 0x2124), bity 0x2128 albo bity
 * 18-23 słowa komendy. Po operacji czeka na bezczynność (najwyżej 50 ms), czyta całą
 * drugą powierzchnię procesorem i porównuje ze zwykłą kopią: liczba zmienionych
 * pikseli, prostokąt zmian, rodzaje wartości, różnice od kopii i próbki z czterech
 * wierszy prostokąta zmian (współrzędne źródła albo wartość).
 * Kolejność od najbezpieczniejszych: bity flag przy kopii, bity komendy, na końcu kody
 * operacji 0, 2, 3, 5-15 (5-9 w TGUI to wektor, szybka linia, trapez, elipsy; 10-15 bez
 * opisu). Pominięte bity: 0-1 (powierzchnie w AGP), 22 (dane z procesora, silnik by na
 * nie czekał), 30 (przycinanie, zawsze włączone poza przypadkiem 0).
 * Adresy MMIO i framebuffera z pamięci współdzielonej naszego trid9910.dll (measure/new),
 * pulpit w 16 bpp. Każdy przypadek pod blokadą ekranu (Win16Mutex, GDI stoi).
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = silnik nie wrócił do bezczynności
 * (program kończy wtedy pracę od razu).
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
#define R_STYLE  0x2144
#define R_CLIP0  0x2148
#define R_CLIP1  0x214C
#define R_DST    0x2150
#define R_SRC    0x2154
#define R_FG     0x2158
#define R_BG     0x215C
#define R_LIST   0x2370
#define R_ENGINE 0x2800

#define IDLE_MASK 0xC1FF77FFu
#define IDLE_WANT 0x80AA02FFu

#define F_COPY   0x4u
#define F_CLIP   0x40000000u

#define SX 8
#define SY 8
#define DX 100
#define DY 50
#define CW 40
#define CH 30
#define BGVAL 0xFFFFu
#define FGVAL 0xF81Fu
#define BKVAL 0xC01Fu

static volatile BYTE *M;
static DWORD g_extra;
static unsigned long long g_cyc_us;
static HANDLE g_log = INVALID_HANDLE_VALUE;

typedef struct SURF {
    LPDIRECTDRAWSURFACE s;
    WORD *p;
    DWORD off, pitch;
} SURF;

static SURF s1, s2;

typedef struct CASE {
    DWORD op, flags, cmd;
    const char *name;
} CASE;

static const CASE k_case[] = {
    { 1, F_COPY, 0, "kopia bez przycinania" },
    { 1, F_COPY | F_CLIP, 0, "kopia z przycinaniem (wzorzec)" },
    { 1, F_COPY | F_CLIP | 1u << 3, 0, "kopia, 0x2128 bit 3" },
    { 1, F_COPY | F_CLIP | 1u << 4, 0, "kopia, 0x2128 bit 4" },
    { 1, F_COPY | F_CLIP | 1u << 7, 0, "kopia, 0x2128 bit 7" },
    { 1, F_COPY | F_CLIP | 1u << 11, 0, "kopia, 0x2128 bit 11" },
    { 1, F_COPY | F_CLIP | 1u << 17, 0, "kopia, 0x2128 bit 17" },
    { 1, F_COPY | F_CLIP | 1u << 18, 0, "kopia, 0x2128 bit 18" },
    { 1, F_COPY | F_CLIP | 1u << 19, 0, "kopia, 0x2128 bit 19" },
    { 1, F_COPY | F_CLIP | 1u << 20, 0, "kopia, 0x2128 bit 20" },
    { 1, F_COPY | F_CLIP | 1u << 21, 0, "kopia, 0x2128 bit 21" },
    { 1, F_COPY | F_CLIP | 1u << 23, 0, "kopia, 0x2128 bit 23" },
    { 1, F_COPY | F_CLIP | 1u << 24, 0, "kopia, 0x2128 bit 24" },
    { 1, F_COPY | F_CLIP | 1u << 27, 0, "kopia, 0x2128 bit 27" },
    { 1, F_COPY | F_CLIP | 1u << 28, 0, "kopia, 0x2128 bit 28" },
    { 1, F_COPY | F_CLIP | 1u << 29, 0, "kopia, 0x2128 bit 29" },
    { 1, F_COPY | F_CLIP | 1u << 31, 0, "kopia, 0x2128 bit 31" },
    { 1, F_COPY | F_CLIP, 1u << 18, "kopia, komenda bit 18" },
    { 1, F_COPY | F_CLIP, 1u << 19, "kopia, komenda bit 19" },
    { 1, F_COPY | F_CLIP, 1u << 20, "kopia, komenda bit 20" },
    { 1, F_COPY | F_CLIP, 1u << 21, "kopia, komenda bit 21" },
    { 1, F_COPY | F_CLIP, 1u << 22, "kopia, komenda bit 22" },
    { 1, F_COPY | F_CLIP, 1u << 23, "kopia, komenda bit 23" },
    { 0, F_COPY | F_CLIP, 0, "operacja 0" },
    { 2, F_COPY | F_CLIP, 0, "operacja 2 (wypelnienie w .drv), ze zrodlem" },
    { 3, F_COPY | F_CLIP, 0, "operacja 3 (odcinek w .drv)" },
    { 5, F_COPY | F_CLIP, 0, "operacja 5" },
    { 6, F_COPY | F_CLIP, 0, "operacja 6" },
    { 7, F_COPY | F_CLIP, 0, "operacja 7" },
    { 8, F_COPY | F_CLIP, 0, "operacja 8" },
    { 9, F_COPY | F_CLIP, 0, "operacja 9" },
    { 10, F_COPY | F_CLIP, 0, "operacja 10" },
    { 11, F_COPY | F_CLIP, 0, "operacja 11" },
    { 12, F_COPY | F_CLIP, 0, "operacja 12" },
    { 13, F_COPY | F_CLIP, 0, "operacja 13" },
    { 14, F_COPY | F_CLIP, 0, "operacja 14" },
    { 15, F_COPY | F_CLIP, 0, "operacja 15" },
};
#define NCASE (sizeof k_case / sizeof k_case[0])
#define NSWEEP 240u

typedef struct RES {
    DWORD us_idle, stuck, e2800, s2120;
    DWORD changed, x0, y0, x1, y1;          /* prostokąt zmian (włącznie) */
    DWORD n_src, n_fg, n_bk, n_other;       /* rodzaje zmienionych wartości */
    DWORD diff;                             /* piksele różne od zwykłej kopii */
    DWORD first_diff;                       /* x << 16 | y */
    WORD sample[4][8];
    DWORD sx[8], sy[4];
} RES;

static RES g_res;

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

static WORD pattern(DWORD x, DWORD y)
{
    return (WORD)((x & 0xFF) | (y & 0x7F) << 8);
}

/* 0 = bezczynny; czas w *t_us. */
static int wait_idle(DWORD ms, DWORD *t_us)
{
    unsigned long long t0 = rdtsc(), t;

    while ((R(R_ENGINE) & IDLE_MASK) != IDLE_WANT) {
        t = rdtsc() - t0;
        if (t > g_cyc_us * 1000 * ms) {
            if (t_us)
                *t_us = (DWORD)(t / g_cyc_us);
            return -1;
        }
    }
    if (t_us)
        *t_us = (DWORD)((rdtsc() - t0) / g_cyc_us);
    return 0;
}

static void fill(const SURF *d, DWORD color)
{
    W(R_DST, surf_reg(d));
    W(R_FG, color);
    W(R_DSTXY, 0);
    W(R_SIZE, (DWORD)SW << 16 | SH);
    W(R_FLAGS, 0x4000);
    W(R_BG, 0xFFFF);
    W(R_CMD, 0xF0000000u | g_extra | 1 << 8 | 2);
}

static void logline(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    DWORD w;
    int n;

    if (g_log == INVALID_HANDLE_VALUE)
        return;
    va_start(ap, fmt);
    n = wvsprintfA(buf, fmt, ap);
    va_end(ap);
    WriteFile(g_log, buf, (DWORD)n, &w, NULL);
    FlushFileBuffers(g_log);
}

static WORD expect(DWORD x, DWORD y)
{
    if (x >= DX && x < DX + CW && y >= DY && y < DY + CH)
        return pattern(SX + x - DX, SY + y - DY);
    return BGVAL;
}

/* Jeden przypadek pod blokadą ekranu: tylko rejestry, RDTSC i pamięć. */
static void run_case(const CASE *c, RES *r)
{
    DWORD x, y, i, j;

    ZeroMemory(r, sizeof *r);
    r->x0 = r->y0 = 0xFFFF;
    if (wait_idle(50, NULL)) {
        r->stuck = 2;
        return;
    }
    fill(&s2, BGVAL | BGVAL << 16);
    if (wait_idle(50, NULL)) {
        r->stuck = 3;
        return;
    }
    W(R_CLIP0, 0);
    W(R_CLIP1, (DWORD)(SW - 1) << 16 | (SH - 1));
    W(R_DST, surf_reg(&s2));
    W(R_SRC, surf_reg(&s1));
    W(R_SRCXY, (DWORD)SX << 16 | SY);
    W(R_DSTXY, (DWORD)DX << 16 | DY);
    W(R_SIZE, (DWORD)CW << 16 | CH);
    W(R_STYLE, 20u << 16 | 15);
    W(R_FG, FGVAL | FGVAL << 16);
    W(R_BG, BKVAL | BKVAL << 16);
    W(R_FLAGS, c->flags);
    W(R_CMD, 0xCC000000u | g_extra | c->cmd | 1 << 8 | c->op);
    if (wait_idle(50, &r->us_idle)) {
        r->stuck = 1;
        r->e2800 = R(R_ENGINE);
        r->s2120 = R(R_STATUS);
        return;
    }
    r->e2800 = R(R_ENGINE);
    r->s2120 = R(R_STATUS);
    W(R_CLIP0, 0);
    W(R_CLIP1, 0xFFFFFFFFu);

    for (y = 0; y < SH; y++) {
        const DWORD *row = (const DWORD *)px(&s2, 0, y);
        for (x = 0; x < SW; x += 2) {
            DWORD d = row[x >> 1];
            for (i = 0; i < 2; i++) {
                WORD v = (WORD)(i ? d >> 16 : d), e = expect(x + i, y);
                if (v != e && !r->diff++)
                    r->first_diff = (x + i) << 16 | y;
                if (v == BGVAL)
                    continue;
                r->changed++;
                if (x + i < r->x0) r->x0 = x + i;
                if (x + i > r->x1) r->x1 = x + i;
                if (y < r->y0) r->y0 = y;
                if (y > r->y1) r->y1 = y;
                if (v < 0x8000) r->n_src++;
                else if (v == FGVAL) r->n_fg++;
                else if (v == BKVAL) r->n_bk++;
                else r->n_other++;
            }
        }
    }
    if (!r->changed)
        return;
    for (j = 0; j < 4; j++)
        r->sy[j] = r->y0 + (r->y1 - r->y0) * j / 3;
    for (i = 0; i < 8; i++)
        r->sx[i] = r->x0 + (r->x1 - r->x0) * i / 7;
    for (j = 0; j < 4; j++)
        for (i = 0; i < 8; i++)
            r->sample[j][i] = *px(&s2, r->sx[i], r->sy[j]);
}

static void print_res(DWORD k, const CASE *c, const RES *r)
{
    DWORD i, j;

    out("%2lu %-44s op %2lu 0x2128 %08lx kom +%08lx\r\n", k, c->name, c->op, c->flags, c->cmd);
    if (r->stuck) {
        out("   SILNIK NIE WROCIL DO BEZCZYNNOSCI (%lu) po %lu us: 0x2800 %08lx 0x2120 %08lx\r\n",
            r->stuck, r->us_idle, r->e2800, r->s2120);
        return;
    }
    out("   %lu us, zmienione %lu", r->us_idle, r->changed);
    if (r->changed)
        out(" w %lu,%lu..%lu,%lu (%lux%lu): zrodlo %lu, fg %lu, tlo %lu, inne %lu",
            r->x0, r->y0, r->x1, r->y1, r->x1 - r->x0 + 1, r->y1 - r->y0 + 1,
            r->n_src, r->n_fg, r->n_bk, r->n_other);
    out("\r\n   roznice od kopii %lu", r->diff);
    if (r->diff)
        out(" (pierwsza %lu,%lu)", r->first_diff >> 16, r->first_diff & 0xFFFF);
    out("\r\n");
    if (!r->changed || !r->diff)
        return;
    for (j = 0; j < 4; j++) {
        out("   y=%3lu:", r->sy[j]);
        for (i = 0; i < 8; i++) {
            WORD v = r->sample[j][i];
            if (v < 0x8000)
                out(" %3lu:%3lu,%-3lu", r->sx[i], (DWORD)(v & 0xFF), (DWORD)(v >> 8));
            else
                out(" %3lu:#%04lx  ", r->sx[i], (DWORD)v);
        }
        out("\r\n");
    }
}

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

static DWORD parse_num(const char *s, DWORD def)
{
    DWORD v = 0;

    if (!s || !*s)
        return def;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (DWORD)(*s++ - '0');
    return v;
}

static int run(DWORD from, DWORD to)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    int code = 0;
    DWORD k, x, y, n_alias = 0;

    if (!ring || !ring->mmio || !ring->fb || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie measure albo new)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    {
        DWORD g5e = *(DWORD *)(ring->g_flat + 0x5E);
        g_extra = (g5e & 4 ? 0x20000u : 0) | (g5e & 0x10 ? 0 : 0x10000u);
        out("MMIO %08lx, framebuffer %08lx, bity komendy %08lx\r\n", ring->mmio, ring->fb, g_extra);
    }
    calibrate();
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
    out("powierzchnie: zrodlo %08lx, cel %08lx, pitch %lu; przypadki %lu..%lu\r\n\r\n",
        s1.off, s2.off, s1.pitch, from, to);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
    /* Wzór źródła procesorem, poza blokadą ekranu (zwykły Lock powierzchni). */
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(s1.s, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 7;
        goto done;
    }
    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++)
            *px(&s1, x, y) = pattern(x, y);
    IDirectDrawSurface_Unlock(s1.s, NULL);

    for (k = from; k <= to && k < NCASE + NSWEEP; k++) {
        CASE sw = { k - NCASE + 16, F_COPY | F_CLIP, 0, "operacja z przegladu" };
        const CASE *c = k < NCASE ? &k_case[k] : &sw;
        logline("%lu start %s\r\n", k, c->name);
        mark(0x4F500000u | k);
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
            code = 7;
            break;
        }
        run_case(c, &g_res);
        IDirectDrawSurface_Unlock(prim, NULL);
        logline("%lu koniec %s\r\n", k, g_res.stuck ? "ZAWIESZONY" : "ok");
        if (k < NCASE || g_res.stuck || g_res.diff)
            print_res(k, c, &g_res);
        else
            n_alias++;
        if (g_res.stuck) {
            code = 10;
            break;
        }
    }
    if (n_alias)
        out("operacje z przegladu identyczne z kopia: %lu\r\n", n_alias);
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
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\OPPROBE.TXT", logpath[MAX_PATH];
    DWORD from = 0, to = NCASE - 1;
    int code, n;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        from = parse_num(a, 0);
    if ((a = next_arg(&p)))
        to = parse_num(a, NCASE - 1);
    lstrcpynA(logpath, path, MAX_PATH - 4);
    n = lstrlenA(logpath);
    if (n > 4 && logpath[n - 4] == '.')
        n -= 4;
    lstrcpyA(logpath + n, ".LOG");
    if (bench_open(path) < 0)
        ExitProcess(255);
    g_log = CreateFileA(logpath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    out("OPPROBE, %lu przypadkow\r\n", (DWORD)NCASE);
    code = run(from, to);
    out("koniec, kod %d\r\n", code);
    if (g_log != INVALID_HANDLE_VALUE)
        CloseHandle(g_log);
    bench_close();
    ExitProcess((UINT)code);
}
