/*
 * TEXSCALE.EXE: skalowanie teksturowanym prostokątem w silniku 3D przez MMIO (docs/11,
 * Tibia 7.6: 480x352 -> 788x577). Kod własny; rejestry według docs/08 (stan 3D, gniazda
 * tekstur, format wierzchołka) i docs/03.
 *   TEXSCALE [plik_wyników] [warianty]
 * Wyniki domyślnie w C:\TRIDTEST\TEXSCALE.TXT. Warianty to litery (domyślnie "abcdt"):
 *   a  cały prostokąt 480x352 -> 788x577, próbki HEL (jak skalowanie 2D w HAL-u), przesunięcie
 *      współrzędnych wyśrodkowane w przedziale, który daje te same próbki
 *   b  to samo bez wyśrodkowania (wzór HEL wprost)
 *   c  tylko oś X: 480x352 -> 788x352, wiersze teksela w środku (oś Y robi potem 2D)
 *   d  jak a, ale przy założeniu środka piksela w +0,5 (sprawdzenie konwencji: powinno dać
 *      dużo różnic)
 *   t  czas: cztery prostokąty 788x577 jeden po drugim, średnia na prostokąt
 *   1-6  jak a, ale przesunięcie osi X (w 1/788 teksela) -0,5, -1,5, -2, -2,5, -3, -4 zamiast
 *      wyśrodkowanego -1 (jak zaokrągla układ)
 *   e  jeden trójkąt z pionową lewą i poziomą górną krawędzią, dwa razy większy od celu,
 *      przycięty prostokątem obcinania układu (0x2C80/0x2C84) do celu; przesunięcie wyśrodkowane
 *   f  jak e, przesunięcie przy dolnej granicy przedziału (-reszta_min + 1/4)
 *   g  jak e, wzór HEL wprost
 *   u  czas: cztery razy jak e
 *   w  czas po rozgrzaniu: jak e, potem bezczynność i jeszcze raz (mierzony tylko drugi raz,
 *      bez ponownego ustawiania stanu)
 *   x  jak w, ale prostokąt z dwóch trójkątów (jak a)
 *   y  jak w, ale cel tylko 788x352 (sama oś X, jak c)
 * Dla każdego wariantu z błędami także lista kolumn (x i liczba złych pikseli w kolumnie).
 * Źródło: powierzchnia 480x352 (16 bpp) z wzorem piksel = x | (y & 0x7F) << 9, tekstura
 * 512x512 w gnieździe 0 z pitchem powierzchni (bez kopiowania), próbkowanie najbliższe,
 * kombiner: kolor i alfa z tekstury. Cel: powierzchnia 788x577 wypełniona przed każdym
 * wariantem kolorem 0xFFFF. Wszystko pod blokadą ekranu (Win16Mutex), kolejka zapisów
 * wyłączona na czas próby i przywrócona. Po wariancie porównanie z próbkami HEL: liczby
 * pikseli z błędem dx, dy (z wzoru) i nietkniętych.
 * Wymaga naszego trid9910.dll (adresy z pamięci współdzielonej) i pulpitu w 16 bpp.
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = układ nie wrócił do bezczynności.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define SRCW 480
#define SRCH 352
#define DSTW 788
#define DSTH 577
#define TEXLOG 9                            /* tekstura 512x512 */
#define TEXN (1u << TEXLOG)

#define R_STATUS 0x2120
#define R_CMD    0x2124
#define R_FLAGS  0x2128
#define R_DSTXY  0x2138
#define R_SIZE   0x2140
#define R_DST    0x2150
#define R_FG     0x2158
#define R_BG     0x215C
#define R_ENGINE 0x2800
#define R_3DEN   0x2C04
#define Q_EN     0x00400000u

#define IDLE_MASK 0xC1FF77FFu
#define IDLE_WANT 0x80AA02FFu

static volatile BYTE *M;
static DWORD g_extra;
static unsigned long long g_cyc_us;

typedef struct SURF {
    LPDIRECTDRAWSURFACE s;
    WORD *p;
    DWORD off, pitch, w, h;
} SURF;

static SURF ssrc, sdst;

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }
static inline void W(DWORD r, DWORD v) { *(volatile DWORD *)(M + r) = v; }
static inline void WF(DWORD r, float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    W(r, u.d);
}

static inline WORD *px(const SURF *s, DWORD x, DWORD y)
{
    return (WORD *)((BYTE *)s->p + y * s->pitch) + x;
}

static WORD pattern(DWORD x, DWORD y)
{
    return (WORD)((x & 0x1FF) | (y & 0x7F) << 9);
}

/* Wybór próbek HEL jak w hal/newhal.c (scale_axis, sample_at). */
typedef struct AXIS {
    DWORD src, dst, bias;
} AXIS;

static AXIS axis(DWORD src, DWORD dst, int vertical)
{
    AXIS a = { src, dst, src > dst ? src / (2 * dst) * dst + dst / 2 : (src - !vertical) / 2 };
    return a;
}

static DWORD sample(AXIS a, DWORD p)
{
    return (p * a.src + a.bias) / a.dst;
}

/* Przesunięcie (w jednostkach 1/dst teksela), które środkuje reszty (p*src + bias) mod dst
 * w przedziale [0, dst): ten sam wybór próbek z największym zapasem. */
static float center_delta(AXIS a)
{
    DWORD p, r, rmin = a.dst, rmax = 0;

    for (p = 0; p < a.dst; p++) {
        r = (p * a.src + a.bias) % a.dst;
        if (r < rmin) rmin = r;
        if (r > rmax) rmax = r;
    }
    return ((float)a.dst - (float)rmax - (float)rmin) * 0.5f;
}

static int wait_idle(DWORD ms)
{
    unsigned long long t0 = rdtsc();

    while ((R(R_ENGINE) & IDLE_MASK) != IDLE_WANT)
        if (rdtsc() - t0 > g_cyc_us * 1000 * ms)
            return -1;
    return 0;
}

static void fill_dst(void)
{
    W(R_DST, (sdst.off >> 4 & 0x1FFFFF) | (sdst.pitch >> 4) << 22);
    W(R_FG, 0xFFFFFFFFu);
    W(R_DSTXY, 0);
    W(R_SIZE, sdst.w << 16 | sdst.h);
    W(R_FLAGS, 0x4000);
    W(R_BG, 0xFFFF);
    W(R_CMD, 0xF0000000u | g_extra | 1 << 8 | 2);
}

/* Stan 3D dla jednego prostokąta: cel = sdst, tekstura = ssrc (gniazdo 0), bez Z, mieszania,
 * mgły, ditheringu i cullingu (docs/08). */
static void set_state(void)
{
    W(0x2C00, 0x10);
    W(0x2C04, 0x028405C0u);                 /* bity stałe 6, 7, 8, 18, 23, 25 + tekstura 0 */
    W(0x2C28, 0xE0000000u);
    W(0x2C50, sdst.off);
    W(0x2C54, 0x0C110000u | (sdst.pitch & 0x1FFF));
    W(0x2C80, sdst.h | 0x8000u);            /* dół = wysokość, góra 0 */
    W(0x2C84, sdst.w | 0x20000000u);        /* prawa = szerokość, lewa 0 */
    W(0x2C94, 0xFFFFFFFFu);
    W(0x2D00, 0x1Bu | 0x21u << 10 | 0x800u << 18);  /* obcięcie U i V, R5G6B5, alfa = arg 2 */
    W(0x2D04, 0x0C000000u | 2u << 8 | 2u << 1);     /* kolor = arg 2 = tekstura, alfa jw. */
    W(0x2D0C, 0x30000000u);
    W(0x2D10, 0xC0000400u);
    W(0x2D38, 0);
    W(0x2D50, ssrc.off);
    W(0x2D80, (ssrc.pitch | 0x2000u) << 16 | 0x2000u);
    W(0x2D98, (DWORD)(TEXLOG << 12 | TEXN) << 16);
    W(0x2DB0, (DWORD)(TEXLOG << 12 | TEXN) << 16);
    W(0x2DC8, (DWORD)TEXLOG << 28 | (DWORD)TEXLOG << 20 | 0xFFu);
    W(0x2DD4, (4096u / TEXN) << 16 | 4096u / TEXN);
    W(0x2D30, 0);                           /* jedno gniazdo, filtry najbliższe */
}

/* Najmniejsza reszta (p*src + bias) mod dst. */
static float low_delta(AXIS a)
{
    DWORD p, r, rmin = a.dst;

    for (p = 0; p < a.dst; p++) {
        r = (p * a.src + a.bias) % a.dst;
        if (r < rmin) rmin = r;
    }
    return 0.25f - (float)rmin;
}

static void vertex(float x, float y, float u, float v)
{
    WF(0x2820, x);
    WF(0x2824, y);
    W(0x2828, 0);
    WF(0x282C, 1.0f);
    WF(0x2830, u);
    WF(0x2834, v);
}

/* Prostokąt celu [x0, x0 + w) x [y0, y0 + h); u, v w tekselach w rogach (x0 - 0,5, y0 - 0,5)
 * i (x0 + w - 0,5, y0 + h - 0,5); cx = przesunięcie środka piksela (0 dla konwencji D3D). */
static void quad(float x0, float y0, float w, float h, float u0, float v0, float u1, float v1,
                 float cx)
{
    float xa = x0 - 0.5f + cx, ya = y0 - 0.5f + cx, xb = xa + w, yb = ya + h;
    float s = 1.0f / (float)TEXN;

    W(0x2818, 0x3CC20u);
    W(0x281C, 0x8001u);
    vertex(xa, ya, u0 * s, v0 * s);
    vertex(xb, ya, u1 * s, v0 * s);
    vertex(xb, yb, u1 * s, v1 * s);
    vertex(xa, ya, u0 * s, v0 * s);
    vertex(xb, yb, u1 * s, v1 * s);
    vertex(xa, yb, u0 * s, v1 * s);
}

/* Jeden trójkąt (xa,ya), (xa+2w,ya), (xa,ya+2h): krawędź lewa pionowa, górna pozioma, przeciwprostokątna
 * przechodzi przez róg (xa+w, ya+h), więc obejmuje wszystkie środki pikseli celu; resztę obcina
 * prostokąt obcinania układu ustawiony na cel. */
static void tri(DWORD x0, DWORD y0, DWORD w, DWORD h, float u0, float v0, float u1, float v1)
{
    float xa = (float)x0 - 0.5f, ya = (float)y0 - 0.5f;
    float s = 1.0f / (float)TEXN;

    W(0x2C80, (y0 + h) | y0 << 16 | 0x8000u);
    W(0x2C84, (x0 + w) | x0 << 16 | 0x20000000u);
    W(0x2818, 0x3CC20u);
    W(0x281C, 0x8001u);
    vertex(xa, ya, u0 * s, v0 * s);
    vertex(xa + 2.0f * (float)w, ya, (2.0f * u1 - u0) * s, v0 * s);
    vertex(xa, ya + 2.0f * (float)h, u0 * s, (2.0f * v1 - v0) * s);
}

typedef struct RES {
    DWORD us, stuck, rows;
    DWORD err[5][5];                        /* dy + 2, dx + 2 */
    DWORD other, untouched, outside;        /* outside: zmienione poza prostokątem */
    DWORD first_bad;                        /* x << 16 | y */
    WORD colbad[DSTW];
} RES;

static RES g_res[8];

/* Jeden wariant pod blokadą. */
static void run_variant(char v, RES *r)
{
    AXIS ax = axis(SRCW, DSTW, 0), ay = axis(SRCH, DSTH, 1);
    float dx = 0, dy = 0, u0, v0, u1, v1, cx = 0;
    DWORD h = DSTH, c04, i, n = 1;
    unsigned long long t0;

    ZeroMemory(r, sizeof *r);
    if (wait_idle(100)) {
        r->stuck = 2;
        return;
    }
    c04 = R(R_3DEN);
    if (c04 & Q_EN)
        W(R_3DEN, c04 & ~Q_EN);
    fill_dst();
    if (wait_idle(100)) {
        r->stuck = 3;
        return;
    }
    if (v == 'a' || v == 'd' || v == 't' || v == 'e' || v == 'u' || v == 'w' || v == 'x'
        || v == 'y') {
        dx = center_delta(ax);
        dy = center_delta(ay);
    }
    if (v == 'd')
        cx = 0.5f;
    if (v == 'f') {
        dx = low_delta(ax);
        dy = low_delta(ay);
    }
    if (v >= '1' && v <= '6') {
        static const float k_dx[6] = { -0.5f, -1.5f, -2.0f, -2.5f, -3.0f, -4.0f };
        dx = k_dx[v - '1'];
        dy = center_delta(ay);
    }
    /* U(p) = (p*src + bias + delta) / dst w tekselach przy środku piksela p (liczba całkowita). */
    u0 = ((float)ax.bias + dx - 0.5f * (float)ax.src) / (float)ax.dst;
    u1 = u0 + (float)ax.src;
    v0 = ((float)ay.bias + dy - 0.5f * (float)ay.src) / (float)ay.dst;
    v1 = v0 + (float)ay.src;
    if (v == 'c') {
        h = SRCH;                           /* wiersz teksela = wiersz celu, środek teksela */
        v0 = 0.0f;
        v1 = (float)SRCH;
    }
    if (v == 't' || v == 'u')
        n = 4;
    if (v == 'y') {
        h = SRCH;
        v0 = 0.0f;
        v1 = (float)SRCH;
    }
    if (v == 'w' || v == 'x' || v == 'y') {
        set_state();
        if (v == 'x')
            quad(0, 0, (float)DSTW, (float)h, u0, v0, u1, v1, 0);
        else
            tri(0, 0, DSTW, h, u0, v0, u1, v1);
        if (wait_idle(200)) {
            r->stuck = 4;
            return;
        }
        t0 = rdtsc();
        if (v == 'x')
            quad(0, 0, (float)DSTW, (float)h, u0, v0, u1, v1, 0);
        else
            tri(0, 0, DSTW, h, u0, v0, u1, v1);
        if (wait_idle(200))
            r->stuck = 1;
        r->us = (DWORD)((rdtsc() - t0) / g_cyc_us);
        r->rows = h;
        if (c04 & Q_EN)
            W(R_3DEN, R(R_3DEN) | Q_EN);
        return;
    }
    t0 = rdtsc();
    set_state();
    for (i = 0; i < n; i++)
        if (v == 'e' || v == 'f' || v == 'g' || v == 'u')
            tri(0, 0, DSTW, h, u0, v0, u1, v1);
        else
            quad(0, 0, (float)DSTW, (float)h, u0, v0, u1, v1, cx);
    if (wait_idle(200))
        r->stuck = 1;
    r->us = (DWORD)((rdtsc() - t0) / g_cyc_us) / n;
    r->rows = h;
    if (c04 & Q_EN) {
        W(R_3DEN, R(R_3DEN) | Q_EN);
    }
}

static void check(char v, RES *r)
{
    AXIS ax = axis(SRCW, DSTW, 0), ay = axis(SRCH, DSTH, 1);
    DWORD x, y;

    for (y = 0; y < DSTH; y++)
        for (x = 0; x < DSTW; x++) {
            WORD got = *px(&sdst, x, y);
            long ex = (long)sample(ax, x), ey = (long)(v == 'c' || v == 'y' ? y : sample(ay, y));
            long gx, gy, ddx, ddy;
            if (y >= r->rows) {
                if (got != 0xFFFF)
                    r->outside++;
                continue;
            }
            if (got == 0xFFFF) {
                r->colbad[x]++;
                r->untouched++;
                if (!r->first_bad)
                    r->first_bad = x << 16 | y | 0x80000000u;
                continue;
            }
            gx = got & 0x1FF;
            gy = got >> 9;
            ddx = gx - ex;
            ddy = ((gy - (ey & 0x7F)) + 64) % 128 - 64;
            if (ddx || ddy || got == 0xFFFF)
                r->colbad[x]++;
            if (ddx < -2 || ddx > 2 || ddy < -2 || ddy > 2) {
                r->other++;
                if (!r->first_bad)
                    r->first_bad = x << 16 | y | 0x80000000u;
                continue;
            }
            r->err[ddy + 2][ddx + 2]++;
            if ((ddx || ddy) && !r->first_bad)
                r->first_bad = x << 16 | y | 0x80000000u;
        }
}

static void print(char v, const RES *r)
{
    int i, j;
    DWORD bad = r->other + r->untouched;

    out("%c) %s\r\n", v, v == 'a' ? "480x352 -> 788x577, przesuniecie wysrodkowane" :
        v == 'b' ? "480x352 -> 788x577, wzor HEL wprost" :
        v == 'c' ? "tylko os X: 480x352 -> 788x352" :
        v == 'd' ? "jak a, srodek piksela w +0,5" : v == 't' ? "czas: 4 x 788x577"
        : v == 'e' ? "jeden trojkat z obcinaniem, przesuniecie wysrodkowane"
        : v == 'f' ? "jeden trojkat z obcinaniem, przesuniecie przy dolnej granicy"
        : v == 'g' ? "jeden trojkat z obcinaniem, wzor HEL wprost"
        : v == 'u' ? "czas: 4 x jeden trojkat z obcinaniem"
        : v == 'w' ? "czas po rozgrzaniu, jeden trojkat z obcinaniem"
        : v == 'x' ? "czas po rozgrzaniu, dwa trojkaty"
        : v == 'y' ? "czas po rozgrzaniu, jeden trojkat, tylko os X 788x352"
        : "jak a, inne przesuniecie osi X");
    if (r->stuck) {
        out("   UKLAD NIE WROCIL DO BEZCZYNNOSCI (%lu): 0x2800 %08lx 0x2120 %08lx\r\n", r->stuck,
            R(R_ENGINE), R(R_STATUS));
        return;
    }
    for (i = 0; i < 5; i++)
        for (j = 0; j < 5; j++)
            if (i != 2 || j != 2)
                bad += r->err[i][j];
    out("   %lu us na prostokat; zgodne %lu, rozne %lu (nietkniete %lu, inne %lu), "
        "zmienione poza %lu\r\n", r->us, r->err[2][2], bad, r->untouched, r->other, r->outside);
    if (bad) {
        out("   bledy (wiersze dy -2..2, kolumny dx -2..2):\r\n");
        for (i = 0; i < 5; i++)
            out("   %8lu %8lu %8lu %8lu %8lu\r\n", r->err[i][0], r->err[i][1], r->err[i][2],
                r->err[i][3], r->err[i][4]);
        if (r->first_bad)
            out("   pierwszy rozny piksel x=%lu y=%lu\r\n", (r->first_bad >> 16) & 0x7FFF,
                r->first_bad & 0xFFFF);
        {
            DWORD x, n = 0;
            out("   kolumny:");
            for (x = 0; x < DSTW && n < 24; x++)
                if (r->colbad[x]) {
                    out(" %lu:%lu", x, (DWORD)r->colbad[x]);
                    n++;
                }
            out("\r\n");
        }
    }
}

static int make_surf(LPDIRECTDRAW dd, SURF *s, DWORD w, DWORD h, DWORD fb)
{
    DDSURFACEDESC d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = w;
    d.dwHeight = h;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    if (IDirectDraw_CreateSurface(dd, &d, &s->s, NULL) != DD_OK)
        return -1;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(s->s, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    s->p = d.lpSurface;
    s->pitch = (DWORD)d.lPitch;
    s->w = w;
    s->h = h;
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

static int run(const char *vars)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    int code = 0, k;
    DWORD x, y;

    if (!ring || !ring->mmio || !ring->fb || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie measure albo new)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    {
        DWORD g5e = *(DWORD *)(ring->g_flat + 0x5E);
        g_extra = (g5e & 4 ? 0x20000u : 0) | (g5e & 0x10 ? 0 : 0x10000u);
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
    if (make_surf(dd, &ssrc, SRCW, SRCH, ring->fb) || make_surf(dd, &sdst, DSTW, DSTH, ring->fb)) {
        out("nie udalo sie przygotowac powierzchni\r\n");
        code = 5;
        goto done;
    }
    out("zrodlo %08lx pitch %lu, cel %08lx pitch %lu, zegar %lu MHz\r\n\r\n", ssrc.off, ssrc.pitch,
        sdst.off, sdst.pitch, (DWORD)g_cyc_us);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(ssrc.s, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 7;
        goto done;
    }
    for (y = 0; y < SRCH; y++)
        for (x = 0; x < SRCW; x++)
            *px(&ssrc, x, y) = pattern(x, y);
    IDirectDrawSurface_Unlock(ssrc.s, NULL);

    for (k = 0; vars[k] && k < 8; k++) {
        mark(0x54530000u | (BYTE)vars[k]);
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
            code = 7;
            break;
        }
        run_variant(vars[k], &g_res[k]);
        IDirectDrawSurface_Unlock(prim, NULL);
        if (!g_res[k].stuck)
            check(vars[k], &g_res[k]);
        print(vars[k], &g_res[k]);
        if (g_res[k].stuck) {
            code = 10;
            break;
        }
    }
    mark(0);
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (sdst.s)
        IDirectDrawSurface_Release(sdst.s);
    if (ssrc.s)
        IDirectDrawSurface_Release(ssrc.s);
    IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\TEXSCALE.TXT", *vars = "abcdt";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        vars = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("TEXSCALE, warianty %s\r\n", vars);
    code = run(vars);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
