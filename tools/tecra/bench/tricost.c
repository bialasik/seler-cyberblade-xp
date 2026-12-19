/*
 * TRICOST.EXE: koszt przygotowania trójkąta w układzie a format wierzchołka i włączniki.
 * Diagnoza do docs/33, punkt D0.2. Kod własny, kodowanie z docs/08.
 *
 *   TRICOST [plik_wyników]
 *
 * Własne listy w pożyczonym buforze AGP oryginału (agplist.h), cel 64x64 RGB565 w pamięci
 * karty (geotarget.h): górna połowa kolor, dolna połowa bufor Z 16 bit. Każdy wariant rysuje
 * N małych trójkątów (2x2 px, chyba że wariant mówi inaczej) dla N = 1000 i 4000; koszt jednego
 * to różnica czasów przez 3000, więc narzut listy się znosi. Obok: ten sam koszt pobrania samych
 * słów (23,3 ns na słowo) i liczba pikseli zmienionych w celu (czy rysuje).
 *
 * Wynik: C:\TRIDTEST\TRICOST.TXT. Kod wyjścia jak LISTTEST (10 = lista stanęła).
 */
#include "geotarget.h"

#define HALF   32                           /* wiersze koloru; Z pod nimi */
#define SLOT3  0x8000u                      /* trzy nowe wierzchołki */
#define SLOT1  0x3800u                      /* jeden nowy: S1 = S2, S2 = nowy (wachlarz) */

static char g_log[6144];
static int g_len;

static void logf(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    if (g_len < (int)sizeof g_log - 256)
        g_len += wvsprintfA(g_log + g_len, f, a);
    va_end(a);
}

struct variant {
    const char *name;
    DWORD fmt;          /* słowo formatu 0x2818 */
    DWORD tri;          /* słowo komendy bez bitów gniazd */
    int fan;            /* 1: jeden nowy wierzchołek na trójkąt */
    int size;           /* bok trójkąta w pikselach, 0 = zdegenerowany */
    int back;           /* 1: odwrotna orientacja */
    int zbuf;           /* 1: test i zapis Z */
    int cull;           /* 1: culling w układzie (0x2C04 bit 27, bit 16 komendy) */
};

#define F_XYZWC FMT                         /* x y z rhw kolor */
#define F_XYZC  (FMT ^ 0x4000u)             /* bez rhw */
/* Bez rhw i koloru (FMT ^ 0x6000) czytnik list staje (20.12.2026), więc tego nie rysujemy. */
#define F_XYZWCS (FMT | 0x1000u)            /* + kolor zwierciadlany */
#define F_XYZWCT (FMT | 0x0C00u)            /* + u0 v0 (bez tekstury w stanie) */
#define T_G   (TRI & ~0xFE00u)              /* Gouraud */
#define T_F   ((TRI & ~0xFE00u & ~0x80u) | 0x20u)   /* płaskie */

static const struct variant variants[] = {
    { "xyzwc osobne",        F_XYZWC, T_G, 0, 2, 0, 0, 0 },
    { "xyzwc wachlarz",      F_XYZWC, T_G, 1, 2, 0, 0, 0 },
    { "xyzc osobne",         F_XYZC,  T_G, 0, 2, 0, 0, 0 },
    { "xyzc wachlarz",       F_XYZC,  T_G, 1, 2, 0, 0, 0 },
    { "xyzc wachl. cull przod", F_XYZC, T_G, 1, 2, 0, 0, 1 },
    { "xyzc wachl. cull tyl", F_XYZC,  T_G, 1, 2, 1, 0, 1 },
    { "xyzwc+spec osobne",   F_XYZWCS, T_G, 0, 2, 0, 0, 0 },
    { "xyzwc+uv osobne",     F_XYZWCT, T_G, 0, 2, 0, 0, 0 },
    { "xyzwc plaskie",       F_XYZWC, T_F, 0, 2, 0, 0, 0 },
    { "xyzwc Z",             F_XYZWC, T_G, 0, 2, 0, 1, 0 },
    { "xyzwc cull przod",    F_XYZWC, T_G, 0, 2, 0, 0, 1 },
    { "xyzwc cull tyl",      F_XYZWC, T_G, 0, 2, 1, 0, 1 },
    { "xyzwc tyl bez cull",  F_XYZWC, T_G, 0, 2, 1, 0, 0 },
    { "xyzwc 0 px",          F_XYZWC, T_G, 0, 0, 0, 0, 0 },
    { "xyzwc 8 px",          F_XYZWC, T_G, 0, 8, 0, 0, 0 },
    { "xyzwc osobne (kontr.)", F_XYZWC, T_G, 0, 2, 0, 0, 0 },
};

static int vwords(DWORD fmt)
{
    int n = 2, b;
    for (b = 15; b >= 8; b--)
        if (fmt & (1u << b))
            n += (b == 11 || b == 9) ? 2 : (b == 10 || b == 8) ? 0 : 1;
    return n;
}

static DWORD *vertex(DWORD *p, DWORD fmt, float x, float y)
{
    *p++ = bits(x);
    *p++ = bits(y);
    if (fmt & 0x8000u) *p++ = bits(0.25f);
    if (fmt & 0x4000u) *p++ = bits(1.0f);
    if (fmt & 0x2000u) *p++ = GREEN;
    if (fmt & 0x1000u) *p++ = 0xff000000u;
    if (fmt & 0x0800u) { *p++ = bits(0.5f); *p++ = bits(0.5f); }
    if (fmt & 0x0200u) { *p++ = bits(0.5f); *p++ = bits(0.5f); }
    return p;
}

static DWORD *state(DWORD *p, const struct variant *v)
{
    DWORD i, en = 0x028401c0u;
    for (i = 0; i < 32; i++)
        *p++ = v->fmt;                      /* parser poza rekordem, jak GEOPROBE */
    p = setup(p);
#define SET(r,x) do { *p++ = REG(r); *p++ = (x); } while (0)
    SET(0x2c80, 0x8000 | HALF);             /* tylko górna połowa */
    if (v->zbuf) {
        SET(0x2c24, target_off + HALF * target.lPitch);
        SET(0x2c28, (DWORD)target.lPitch | 0x2000u | 3u << 29);   /* 16 bit, mniejsze lub równe */
        en |= 1u << 19 | 1u << 20;
    }
    if (v->cull)
        en |= 1u << 27;
    SET(0x2c04, en);
#undef SET
    *p++ = v->fmt;
    return p;
}

/* N trójkątów w siatce komórek 4x4 w obszarze 64x32. */
static DWORD *tris(DWORD *p, const struct variant *v, unsigned n)
{
    DWORD cmd = v->tri | (v->cull ? 0x10000u : 0);
    float s = (float)v->size;
    unsigned k;

    if (v->fan) {
        /* wachlarz wokół środka komórki: punkty na okręgu o promieniu 2, kolejne co 45 st. */
        static const float cx[8] = { 2, 1.41f, 0, -1.41f, -2, -1.41f, 0, 1.41f };
        static const float cy[8] = { 0, 1.41f, 2, 1.41f, 0, -1.41f, -2, -1.41f };
        float x0 = 20, y0 = 16, dir = v->back ? -1.0f : 1.0f;   /* tył: odwrotny obieg */
        *p++ = cmd | SLOT3;
        p = vertex(p, v->fmt, x0, y0);
        p = vertex(p, v->fmt, x0 + cx[0], y0 + dir * cy[0]);
        p = vertex(p, v->fmt, x0 + cx[1], y0 + dir * cy[1]);
        for (k = 1; k < n; k++) {
            *p++ = cmd | SLOT1;
            p = vertex(p, v->fmt, x0 + cx[(k + 1) & 7], y0 + dir * cy[(k + 1) & 7]);
        }
        return p;
    }
    for (k = 0; k < n; k++) {
        float x = (float)(4 * (k % 15) + 2), y = (float)(4 * ((k / 15) % 7) + 2);
        *p++ = cmd | SLOT3;
        if (v->back) {
            p = vertex(p, v->fmt, x, y);
            p = vertex(p, v->fmt, x, y + s);
            p = vertex(p, v->fmt, x + s, y);
        } else {
            p = vertex(p, v->fmt, x, y);
            p = vertex(p, v->fmt, x + s, y);
            p = vertex(p, v->fmt, x, y + s);
        }
    }
    return p;
}

/* Czas listy z n trójkątami w cyklach; 0 = stanęła. Zwraca też liczbę słów trójkątów. */
static unsigned long long timed(const struct variant *v, unsigned n, DWORD *words)
{
    DWORD *p = state(g_buf, v), *q = p;
    unsigned long long a;
    p = tris(p, v, n);
    *words = (DWORD)(p - q);
    a = run_list((DWORD)(p - g_buf));
    return a;
}

static void clear_target(void)
{
    unsigned x, y;
    for (y = 0; y < PROBE_SIDE; y++)
        for (x = 0; x < PROBE_SIDE; x++)
            line(y)[x] = y < HALF ? 0x1234 : 0xFFFF;
}

static DWORD changed(void)
{
    unsigned x, y;
    DWORD c = 0;
    for (y = 0; y < HALF; y++)
        for (x = 0; x < PROBE_SIDE; x++)
            c += line(y)[x] != 0x1234;
    return c;
}

static void execute(const char *tests)
{
    unsigned i;
    (void)tests;
    if (wait_done())
        return;
    logf("cel: offset %08lx, pitch %ld; czas na trojkat = (t(4000) - t(1000)) / 3000\r\n",
         target_off, target.lPitch);
    logf("%-22s %6s %5s %9s %9s %9s %6s\r\n", "wariant", "slowa", "w/tri", "ns/tri", "pobranie", "reszta", "px");
    for (i = 0; i < sizeof variants / sizeof variants[0]; i++) {
        const struct variant *v = &variants[i];
        unsigned long long t1, t4;
        DWORD w1, w4, px, wpt, ns, fetch;
        clear_target();
        t1 = timed(v, 1000, &w1);
        if (!t1) { logf("%s: lista stanela\r\n", v->name); return; }
        px = changed();
        t4 = timed(v, 4000, &w4);
        if (!t4) { logf("%s: lista stanela\r\n", v->name); return; }
        wpt = (w4 - w1) / 3000;
        ns = t4 > t1 ? (DWORD)((t4 - t1) * 1000 / g_cyc_us / 3000) : 0;
        fetch = (DWORD)((w4 - w1) * 233 / 3000 / 10);
        logf("%-22s %6lu %5lu %9lu %9lu %9ld %6lu\r\n", v->name, w4, wpt, ns, fetch,
             (long)ns - (long)fetch, px);
        (void)vwords;
    }
}

/* Po wierszu: bufor out() ma 512 B. */
static void report(void)
{
    char *p = g_log, *e;
    while (*p) {
        for (e = p; *e && *e != '\n'; e++)
            ;
        if (*e)
            e++;
        {
            char ln[256];
            int n = (int)(e - p) < 255 ? (int)(e - p) : 255;
            CopyMemory(ln, p, n);
            ln[n] = 0;
            out("%s", ln);
        }
        p = e;
    }
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\TRICOST.TXT";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("TRICOST\r\n");
    code = run("");
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
