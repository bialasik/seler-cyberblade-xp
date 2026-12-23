/*
 * glide2x.dll: mgła i kody bufora W. Wzory (kod W, tablica mgły, generatory gu) za RetroGPU
 * (MIT, LICENSE.RetroGPU: glide/src/glide/fog.c, depth.c).
 *
 * Mgła idzie na wierzchołkach, a układ rozkłada ją liniowo po trójkącie. Tablica Voodoo jest odcinkami
 * liniowa względem 1/w, a 1/w jest liniowe na ekranie, więc trójkąt przecięty na granicach odcinków
 * (g2_fog_knots, cb.c) ma mgłę jak na Voodoo. Tablica mgły układu (docs/08) nie miesza wpisów.
 */
#include "g2.h"
#include <math.h>

/* Kod Voodoo dla 1/w: 4 bity zer wiodących i 12 odwróconych bitów mantysy, plus 1. */
static unsigned wcode(float oow)
{
    DWORD b = g2_fbits(oow);
    int e = 126 - (int)(b >> 23 & 0xFF);
    unsigned d;

    if (oow >= 1.f)
        return 0;
    if (!(oow > 0) || e > 15)
        return 0xF001;
    d = ((unsigned)e << 12) + (~b >> 11 & 0xFFF) + 1;
    return d > 0xFFFF ? 0xFFFF : d;
}

static float oow_from_code(unsigned code)
{
    unsigned e = ((code - 1) >> 12) & 0xF, m = (code - 1) & 0xFFF;

    if (code == 0)
        return 1.f;
    return (1.f + (float)(~m & 0xFFF) * (1.f / 4096.f)) / (float)(2u << e);
}

/* Przesunięcie dodaje się do kodu. W obrębie oktawy kod jest liniowy względem 1/w, więc bez
 * zaokrąglania 1/w do 12 bitów: krok kodu to 1/4096 najbliższej niższej potęgi dwójki. */
float g2_oow_bias(float oow, int bias)
{
    union { float f; DWORD d; } p;

    p.f = oow;
    p.d &= 0xFF800000u;
    oow -= (float)bias * p.f * (1.f / 4096.f);
    return oow > 1.f ? 1.f : oow < 1.f / 65536.f ? 1.f / 65536.f : oow;
}

/* Tablica: indeks to 6 starszych bitów kodu W, następne 8 miesza z kolejnym wpisem. */
static int table_at(float oow)
{
    unsigned c = wcode(oow), i = c >> 10, frac = c >> 2 & 0xFF;
    int f0 = g2.s.fog[i], f1 = i < 63 ? g2.s.fog[i + 1] : f0;

    return f0 + (((f1 - f0) * (int)frac) >> 8);
}

/* Granice odcinków. Pomijamy te, bez których mgła różni się najwyżej o FOG_TOL; są wspólne dla
 * wszystkich trójkątów, więc sąsiednie dzielą krawędź w tych samych punktach. */
#define FOG_TOL 1.5f
static BYTE fog_seg[64];
static float fog_knot[64];

void g2_fog_knots(void)
{
    static BYTE done[64];
    static int any;
    float w[64];
    int i, a = 0, b, n = 0;

    if (any && !memcmp(done, g2.s.fog, 64))
        return;
    any = 1;
    CopyMemory(done, g2.s.fog, 64);
    for (i = 0; i < 64; i++)
        w[i] = oow_from_code((unsigned)i << 10);
    for (b = 2; b < 64; b++) {
        float f0 = g2.s.fog[a], k = ((float)g2.s.fog[b] - f0) / (w[b] - w[a]);

        for (i = a + 1; i < b; i++) {
            float e = f0 + k * (w[i] - w[a]) - (float)g2.s.fog[i];
            if (e > FOG_TOL || e < -FOG_TOL)
                break;
        }
        if (i < b) {
            for (i = a; i < b - 1; i++)
                fog_seg[i] = (BYTE)n;
            fog_knot[n++] = w[b - 1];
            a = b - 1;
        }
    }
    for (i = a; i < 64; i++)
        fog_seg[i] = (BYTE)n;
}

int g2_fog_seg(float oow) { return fog_seg[wcode(oow) >> 10]; }
float g2_fog_knot(int seg) { return fog_knot[seg]; }

DWORD g2_fog_vertex(const GrVertex *v, int source)
{
    int f;

    switch (source) {
    case GR_FOG_WITH_ITERATED_ALPHA: f = (int)v->a; break;
    case GR_FOG_WITH_ITERATED_Z:     f = (int)(v->ooz * (1.f / 256.f)); break;
    case GR_FOG_WITH_TABLE:          f = table_at(v->oow); break;
    case G2_FOG_COORD:               f = table_at(v->z); break;
    default: return 0;
    }
    return (DWORD)(f < 0 ? 0 : f > 255 ? 255 : f);
}

FX_ENTRY(float) guFogTableIndexToW(int i)
{
    return (float)(1u << (3 + (i >> 2))) / (float)(8 - (i & 3));
}

static GrFog_t fog_byte(double f)
{
    volatile float v = (float)f;        /* pojedyncza precyzja, jak w bibliotece 3dfx */

    return (GrFog_t)(int)((v < 0 ? 0 : v > 1.f ? 1.f : v) * 255.f);
}

FX_ENTRY(void) guFogGenerateExp(GrFog_t t[], float density)
{
    int i;

    for (i = 0; i < GR_FOG_TABLE_SIZE; i++)
        t[i] = fog_byte(1.0 - exp(-(double)density * guFogTableIndexToW(i)));
}

FX_ENTRY(void) guFogGenerateExp2(GrFog_t t[], float density)
{
    int i;

    for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
        double d = (double)density * guFogTableIndexToW(i);
        t[i] = fog_byte(1.0 - exp(-d * d));
    }
}

FX_ENTRY(void) guFogGenerateLinear(GrFog_t t[], float n, float f)
{
    int i;

    for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
        double w = guFogTableIndexToW(i);
        t[i] = f > n ? fog_byte((w - n) / ((double)f - n)) : (GrFog_t)(w >= f ? 255 : 0);
    }
}
