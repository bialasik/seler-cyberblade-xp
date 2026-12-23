/*
 * PIPETEST.EXE: ile pikseli na takt robi każdy stopień silnika 3D osobno (docs/40).
 * Kod własny, kodowanie z docs/08. Tylko rejestry używane na co dzień przez ICD: bez zegarów,
 * timingów i konfiguracji pamięci.
 *
 *   PIPETEST [plik_wyników] [s|f|g|z]   s: tylko paski (szerokość kroku rasteryzatora)
 *                                      f: tylko formaty: kolor 16 i 32 bpp razy cztery formaty Z
 *                                         i bit 29 rejestru 0x2C84 (docs/42)
 *                                      g: odstęp między początkiem koloru a początkiem Z
 *                                      z: Z wierzchołka a słowo w buforze Z24S8 (docs/42)
 *
 * Własne listy w pożyczonym buforze AGP (agplist.h), cel 1024x768 poza ekranem. Każdy wariant
 * to N prostokątów na cały cel w jednej liście; czas to najkrótszy z trzech przebiegów.
 * Zapis koloru da się wyłączyć maską 0x2C94 = 0, a cały fragment testem alfa „nigdy”: zostaje
 * wtedy czas samego rasteryzatora i jednostek tekstur, bez ruchu do pamięci.
 */
#define PROBE_SIDE 1920
#include "agplist.h"

#define MCLK_KHZ 133041u                    /* 14318,18 * 223 / 24 (SR16/SR17 = D7/84) */
#define WD 1024u
#define HT 768u
#define TEXOFF (PROBE_SIDE * PROBE_SIDE * 2u - 0x40000u)

enum { ZNONE, ZWRITE, ZTEST, ZREJ, ZONLYW };
enum { BL_NONE, ADDB, ALPHAB };

struct variant {
    const char *name;
    BYTE bpp, z, units, texlog, mag, linear, blend, cmask, never;
};

static const struct variant V[] = {
    /* nazwa                 bpp  z     j  log mag lin blend  maska never */
    { "raster (maska 0)",     16, ZNONE, 0, 0, 1, 0, BL_NONE, 0, 0 },
    { "raster (alfa nigdy)",  16, ZNONE, 0, 0, 1, 0, BL_NONE, 1, 1 },
    { "raster 32 (maska 0)",  32, ZNONE, 0, 0, 1, 0, BL_NONE, 0, 0 },
    { "kolor 16",             16, ZNONE, 0, 0, 1, 0, BL_NONE, 1, 0 },
    { "kolor 32",             32, ZNONE, 0, 0, 1, 0, BL_NONE, 1, 0 },
    { "Z odrzuca",            16, ZREJ,  0, 0, 1, 0, BL_NONE, 1, 0 },
    { "Z test, maska 0",      16, ZTEST, 0, 0, 1, 0, BL_NONE, 0, 0 },
    { "Z test+zapis, maska 0",16, ZWRITE,0, 0, 1, 0, BL_NONE, 0, 0 },
    { "Z zawsze+zapis, m. 0", 16, ZONLYW,0, 0, 1, 0, BL_NONE, 0, 0 },
    { "Z test, kolor 16",     16, ZTEST, 0, 0, 1, 0, BL_NONE, 1, 0 },
    { "Z test+zapis, kolor",  16, ZWRITE,0, 0, 1, 0, BL_NONE, 1, 0 },
    { "mieszanie ONE/ONE",    16, ZNONE, 0, 0, 1, 0, ADDB,   1, 0 },
    { "mieszanie ALFA 32",    32, ZNONE, 0, 0, 1, 0, ALPHAB, 1, 0 },
    { "1 tex 8 blisko, m. 0", 16, ZNONE, 1, 3, 1, 0, BL_NONE, 0, 0 },
    { "1 tex 8 lin, m. 0",    16, ZNONE, 1, 3, 1, 1, BL_NONE, 0, 0 },
    { "1 tex 8 lin x8, m. 0", 16, ZNONE, 1, 3, 8, 1, BL_NONE, 0, 0 },
    { "2 tex 8 blisko, m. 0", 16, ZNONE, 2, 3, 1, 0, BL_NONE, 0, 0 },
    { "2 tex 8 lin, m. 0",    16, ZNONE, 2, 3, 1, 1, BL_NONE, 0, 0 },
    { "2 tex 8 lin x8, m. 0", 16, ZNONE, 2, 3, 8, 1, BL_NONE, 0, 0 },
    { "1 tex 8 blisko",       16, ZNONE, 1, 3, 1, 0, BL_NONE, 1, 0 },
    { "1 tex 8 lin",          16, ZNONE, 1, 3, 1, 1, BL_NONE, 1, 0 },
    { "2 tex 8 lin",          16, ZNONE, 2, 3, 1, 1, BL_NONE, 1, 0 },
    { "1 tex 64 lin",         16, ZNONE, 1, 6, 1, 1, BL_NONE, 1, 0 },
    { "1 tex 256 lin",        16, ZNONE, 1, 8, 1, 1, BL_NONE, 1, 0 },
    { "1 tex 256 lin, m. 0",  16, ZNONE, 1, 8, 1, 1, BL_NONE, 0, 0 },
    { "2 tex 256 lin, m. 0",  16, ZNONE, 2, 8, 1, 1, BL_NONE, 0, 0 },
    { "2 tex 256 lin",        16, ZNONE, 2, 8, 1, 1, BL_NONE, 1, 0 },
    { "2 tex 8 lin, Z",       16, ZWRITE,2, 3, 1, 1, BL_NONE, 1, 0 },
    { "1 tex 8 lin, kolor 32",32, ZNONE, 1, 3, 1, 1, BL_NONE, 1, 0 },
};
#define NV (sizeof V / sizeof V[0])

static DWORD g_time[NV], g_pix0[NV], g_z0[NV], g_bad[NV];
static const BYTE g_w[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 16, 24, 32 };
#define NW (sizeof g_w)
static DWORD g_strip[2][4][NW];
static DWORD g_fb16, g_only_strips, g_only_formats, g_repeat = 2;
/* [kolor 16/32][format Z][tryb][bit 29] */
static const BYTE g_fmode[] = { ZNONE, ZREJ, ZTEST, ZWRITE, ZONLYW };
#define NFM (sizeof g_fmode)
static const BYTE g_zbytes[4] = { 2, 3, 4, 4 };
static DWORD g_zfmt, g_no29;                /* format Z z 0x2C28, 0x2C84 bez bitu 29 */
static struct { DWORD us, pix, z, bad; } g_fmt[2][4][NFM][2];
/* Odstępy koloru i Z: pole 1024x384, od 1,5 MB co 128 KB, potem drobno co 1 KB. */
#define GAP_HT      384u
#define GAP_COARSE  34u
#define GAP_FINE    16u
#define GAPS        (GAP_COARSE + GAP_FINE)
static DWORD g_gaps, g_gap_us[3][GAPS], g_gap_bad;
/* Z wierzchołka: granice ósmych zakresu, ich sąsiedzi i kilka zwykłych wartości. */
static const float g_zv[] = { 0.f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 0.99999994f, 1.f,
                              0.12500001f, 0.24999999f, 0.87499994f, 0.87500006f, 0.1f, 0.3f, 0.7f,
                              0.9f, 0.999f, 0.00001f, 0.876953125f, 0.751953125f };
#define NZV (sizeof g_zv / sizeof g_zv[0])
static DWORD g_zconv, g_zraw[2][NZV];
static float g_rect_z = 0.5f;

static DWORD bits(float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    return u.d;
}

#define SET(r,v) do { *p++ = REG(r); *p++ = (v); } while (0)

static DWORD *state(DWORD *p, const struct variant *v, DWORD zoff)
{
    DWORD pitch = WD * v->bpp / 8, en = 0x028401c0u;
    DWORD zf = v->z == ZONLYW ? 7u : 3u, i, n = v->texlog, w = 1u << n, tp = w * 2;

    if (v->z)
        en |= 0x100000u;
    if (v->z == ZWRITE || v->z == ZONLYW || v->z == ZREJ)
        en |= 0x080000u;
    if (v->units)
        en |= 0x400u;
    if (v->units == 2)
        en |= 0x200u;
    if (v->blend)
        en |= 2u;
    if (v->never)
        en |= 0x8000u;
    SET(0x2c00, 0x10);
    SET(0x2c04, en);
    SET(0x2c2c, 0x70000000);
    SET(0x2c24, target_off + zoff);
    SET(0x2c28, WD * g_zbytes[g_zfmt] | 0x2000u | g_zfmt << 16 | zf << 29);
    SET(0x2c30, 0);
    SET(0x2c34, v->never ? 0u : 0xe0000000u);
    SET(0x2c38, 0);
    SET(0x2c3c, v->blend == ADDB ? 0x41004100u : v->blend == ALPHAB ? 0x08204920u : 0x41000000u);
    SET(0x2c50, target_off);
    SET(0x2c54, (v->bpp == 32 ? 0x0c320000u : 0x0c110000u) | pitch);
    SET(0x2c80, 0x8000 | HT);
    SET(0x2c84, (g_no29 ? 0u : 0x20000000u) | WD);
    SET(0x2c94, v->cmask ? 0xffffffffu : 0u);
    /* Jak w ICD (gl/hwtri.c): gniazdo 0 dla jednostki 0, gniazdo 1 dla jednostki 1, bez mipmap. */
    for (i = 0; i < v->units; i++) {
        int dual = v->units == 2;

        SET(0x2d00, 0x00208409u | i << 7);
        SET(0x2d38, dual ? 0x01000000u : 0u);
        SET(0x2d50 + 4*i, target_off + TEXOFF + i * 0x20000u);
        SET(0x2d80, dual ? tp << 16 | tp : (tp | 0x2000u) << 16 | 0x2000u);
        SET(0x2d98, (n << 12 | w) * (dual ? 0x10001u : 0x10000u));
        SET(0x2db0, (n << 12 | w) * (dual ? 0x10001u : 0x10000u));
        SET(0x2dc8, n * (dual ? 0x11110000u : 0x10100000u) | 0xff);
        SET(0x2dd4, (4096u >> n) * 0x10001u);
        SET(0x2dd8, (4096u >> n) * 0x10001u);
        SET(0x2d0c, dual ? 0x30000084u : 0x30000000u);
        SET(0x2d10, dual ? 0xc0080400u : 0xc0000400u);
        SET(0x2d30 + 4*i, (i ? 0x10000020u : 0u) | (v->linear ? 0x92400u : 0u));
        SET(0x2d04 + 16*i, i ? 0x00104422 : 0x00102120);
    }
    return p;
}

static DWORD *vert(DWORD *p, const struct variant *v, float x, float y)
{
    float s = (float)((1u << v->texlog) * v->mag);

    *p++ = bits(x - 0.5f);
    *p++ = bits(y - 0.5f);
    *p++ = bits(g_rect_z);
    *p++ = bits(1.f);
    *p++ = v->blend == ALPHAB ? 0x8000ff00u : v->blend == ADDB ? 0xff000800u : 0xff00ff00u;
    if (v->units) {
        *p++ = bits(x / s);
        *p++ = bits(y / s);
    }
    if (v->units == 2) {
        *p++ = bits(x / s);
        *p++ = bits(y / s);
    }
    return p;
}

static DWORD *rect(DWORD *p, const struct variant *v, float x0, float y0, float x1, float y1)
{
    DWORD t = 0xffe80081u | (v->units == 2 ? 0x10u : 0u);

    *p++ = t | 0x8000u;
    p = vert(p, v, x0, y0);
    p = vert(p, v, x1, y0);
    p = vert(p, v, x1, y1);
    *p++ = t | 0x3800u;        /* wachlarz: jeden nowy wierzchołek */
    return vert(p, v, x0, y1);
}

static DWORD format(const struct variant *v)
{
    return 0xffc3e020u | (v->units ? 0xc00u : 0u) | (v->units == 2 ? 0x300u : 0u);
}

static DWORD time_list(DWORD n)
{
    DWORD best = 0xffffffffu, i, t;

    for (i = 0; i < 3; i++) {
        unsigned long long c = run_list(n);
        if (!c)
            return 0;
        t = (DWORD)(c / g_cyc_us);
        if (t < best)
            best = t;
    }
    return best;
}

/* Koniec: pełna maska koloru, wyłączony test alfa i nożyczki na cały cel, żeby żaden stan
 * z testu nie został w układzie dla programu, który go nie ustawia. */
static void restore(void)
{
    DWORD *p = g_buf;

    if (g_stuck)
        return;
    SET(0x2c04, 0x028401c0u);
    SET(0x2c34, 0xe0000000u);
    SET(0x2c84, 0x20000000u | WD);
    SET(0x2c94, 0xffffffffu);
    run_list((DWORD)(p - g_buf));
}

/* Kolor 16 i 32 bpp z każdym formatem Z: sam kolor, Z odrzuca, test, test z zapisem, zapis bez
 * testu (ALWAYS). */
static void formats(void)
{
    volatile DWORD *c = target.lpSurface;
    DWORD b, f, m, n, j, *p;

    for (b = 0; b < 2; b++)
        for (f = 0; f < 4; f++)
            for (m = 0; m < NFM; m++)
                for (n = 0; n < 2; n++) {
                    struct variant v = V[3];
                    DWORD size = WD * HT * (b ? 4u : 2u), zs = WD * HT * g_zbytes[f], want, bad = 0;

                    if (!m && f)
                        continue;           /* bez Z format nie ma znaczenia */
                    v.bpp = b ? 32 : 16;
                    v.z = g_fmode[m];
                    g_zfmt = f;
                    g_no29 = n;
                    for (j = 0; j < size / 4; j += 977)
                        c[j] = 0;
                    if (v.z)
                        for (j = 0; j < zs / 4; j++)
                            c[size / 4 + j] = v.z == ZREJ ? 0 : 0xffffffffu;
                    p = state(g_buf, &v, size);
                    *p++ = format(&v);
                    for (j = 0; j < g_repeat; j++)
                        p = rect(p, &v, 0, 0, WD, HT);
                    g_fmt[b][f][m][n].us = time_list((DWORD)(p - g_buf));
                    if (!g_fmt[b][f][m][n].us)
                        return;
                    g_fmt[b][f][m][n].pix = want = c[0];
                    g_fmt[b][f][m][n].z = v.z ? c[size / 4] : 0;
                    for (j = 0; j < size / 4; j += 977)
                        bad += c[j] != want;
                    g_fmt[b][f][m][n].bad = bad + ((want != 0) == (v.z == ZREJ) ? 1000u : 0u);
                }
}

static DWORD gap_of(DWORD i)
{
    return 0x180000u + (i < GAP_COARSE ? i * 0x20000u : (i - GAP_COARSE) * 1024u);
}

static void gaps(void)
{
    static const struct { BYTE bpp, zfmt; } f[3] = { { 16, 0 }, { 32, 0 }, { 32, 3 } };
    volatile DWORD *c = target.lpSurface;
    DWORD i, k, j, *p;

    for (k = 0; k < 3; k++)
        for (i = 0; i < GAPS; i++) {
            struct variant v = V[3];
            DWORD gap = gap_of(i), zs = WD * GAP_HT * g_zbytes[f[k].zfmt];

            if (gap + zs > PROBE_SIDE * PROBE_SIDE * 2u)
                continue;
            v.bpp = f[k].bpp;
            v.z = ZWRITE;
            g_zfmt = f[k].zfmt;
            for (j = 0; j < zs / 4; j++)
                c[gap / 4 + j] = 0xffffffffu;
            p = state(g_buf, &v, gap);
            *p++ = format(&v);
            for (j = 0; j < g_repeat; j++)
                p = rect(p, &v, 0, 0, WD, GAP_HT);
            g_gap_us[k][i] = time_list((DWORD)(p - g_buf));
            if (!g_gap_us[k][i])
                return;
            j = c[gap / 4 + zs / 4 - 1];
            if (j != (g_zfmt ? 0x800000ffu : 0x80008000u))
                g_gap_bad++;
        }
    g_zfmt = 0;
}

/* Prostokąt o stałym Z, ALWAYS z zapisem; słowo z bufora Z16 i Z24S8. */
static void zconv(void)
{
    volatile DWORD *c = target.lpSurface;
    struct variant v = V[3];
    DWORD k, i, zoff = WD * HT * 4u, *p;

    v.bpp = 32;
    v.z = ZONLYW;
    for (k = 0; k < 2; k++)
        for (i = 0; i < NZV; i++) {
            g_zfmt = k ? 3 : 0;
            g_rect_z = g_zv[i];
            c[zoff / 4] = 0x5a5a5a5a;
            p = state(g_buf, &v, zoff);
            *p++ = format(&v);
            p = rect(p, &v, 0, 0, 16, 16);
            if (!run_list((DWORD)(p - g_buf)))
                return;
            g_zraw[k][i] = c[zoff / 4];
        }
    g_zfmt = 0;
    g_rect_z = 0.5f;
}

static void execute(const char *tests)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    volatile WORD *c = target.lpSurface;
    volatile WORD *z;
    DWORD i, j, m, a, *p;

    g_only_strips = tests && *tests == 's';
    g_only_formats = tests && *tests == 'f';
    g_gaps = tests && *tests == 'g';
    g_zconv = tests && *tests == 'z';
    g_poll_gap_us = 3;
    if (target.lPitch < 0 || 0x40000u + WD * HT * 8 > PROBE_SIDE * PROBE_SIDE * 2u) {
        g_stuck = 1;
        return;
    }
    if (g_gaps || g_zconv) {
        if (g_gaps)
            gaps();
        else
            zconv();
        restore();
        return;
    }
    if (g_only_formats) {
        formats();
        g_zfmt = g_no29 = 0;
        restore();
        return;
    }
    /* Tekstury: jeden kolor (biały), żeby wynik był znany niezależnie od filtra. */
    for (i = 0; i < 0x40000u / 2; i++)
        c[TEXOFF / 2 + i] = 0xffff;

    for (i = 0; !g_only_strips && i < NV; i++) {
        const struct variant *v = &V[i];
        DWORD size = WD * HT * v->bpp / 8, bad = 0, last = size / 2 - 1;
        WORD want;

        z = c + size / 2;
        for (j = 0; j < size / 2; j++)
            c[j] = 0;
        if (v->z)
            for (j = 0; j < WD * HT; j++)
                z[j] = v->z == ZREJ ? 0 : 0xffff;
        p = state(g_buf, v, size);
        *p++ = format(v);
        for (j = 0; j < g_repeat; j++)
            p = rect(p, v, 0, 0, WD, HT);
        g_time[i] = time_list((DWORD)(p - g_buf));
        if (!g_time[i])
            return;
        g_pix0[i] = v->bpp == 32 ? *(volatile DWORD *)c : c[0];
        g_z0[i] = v->z ? z[0] : 0;
        want = c[0];
        for (j = 0; j <= last; j += 2 * 977)
            if (c[j] != want)
                bad++;
        if ((!v->cmask || v->never || v->z == ZREJ) ? want != 0 : want == 0 && v->blend != ADDB)
            bad += 1000;
        g_bad[i] = bad;
    }

    /* Paski: 32 prostokąty o szerokości w i wysokości 768, przesunięte o a pikseli. */
    for (m = 0; m < 2; m++) {
        struct variant v = V[m ? 3 : 0];

        for (a = 0; a < 4; a++)
            for (i = 0; i < NW; i++) {
                p = state(g_buf, &v, WD * HT * 2);
                *p++ = format(&v);
                for (j = 0; j < 24; j++) {
                    float x = (float)(j * 40 + a);
                    p = rect(p, &v, x, 0, x + g_w[i], HT);
                }
                g_strip[m][a][i] = time_list((DWORD)(p - g_buf));
                if (!g_strip[m][a][i])
                    return;
            }
    }

    restore();

    /* Czy za 16 MB jest druga pamięć: tylko odczyt, jeśli obszar jest zmapowany. */
    if (IsBadReadPtr((void *)(ring->fb + (16u << 20) + target_off), 64)) {
        g_fb16 = 1;
    } else {
        volatile DWORD *lo = (volatile DWORD *)(ring->fb + target_off);
        volatile DWORD *hi = (volatile DWORD *)(ring->fb + (16u << 20) + target_off);
        DWORD same = 0;

        for (i = 0; i < 16; i++)
            lo[i] = 0x51a70000u + i * 0x01010101u;
        for (i = 0; i < 16; i++)
            same += hi[i] == lo[i];
        g_fb16 = 0x100u | same;
    }
}

static void report(void)
{
    DWORD i, m, a, f;

    out("cel %08lx, %lux%lu, %lu warstw na liste, MCLK %lu kHz (z SR16/SR17)\r\n",
        target_off, WD, HT, g_repeat, MCLK_KHZ);
    if (g_gaps) {
        out("odstep;kolor 16 Z16 us;kolor 32 Z16 us;kolor 32 Z24S8 us (1024x%lu, zle Z: %lu)\r\n",
            GAP_HT, g_gap_bad);
        for (i = 0; i < GAPS; i++)
            out("%06lx;%lu;%lu;%lu\r\n", gap_of(i), g_gap_us[0][i], g_gap_us[1][i], g_gap_us[2][i]);
        return;
    }
    if (g_zconv) {
        out("Z wierzcholka (bity float);Z16 (dwa piksele);Z24S8;Z24 razy 2^24;razy 2^24-1\r\n");
        for (i = 0; i < NZV; i++)
            out("%08lx;%08lx;%08lx;%08lx;%08lx\r\n", bits(g_zv[i]), g_zraw[0][i], g_zraw[1][i],
                (DWORD)(g_zv[i] * 16777216.0), (DWORD)(g_zv[i] * 16777215.0 + 0.5));
        return;
    }
    if (g_only_formats) {
        static const char *const zn[4] = { "16", "24", "32", "24+8" };
        static const char *const mn[NFM] = { "bez Z", "Z odrzuca", "Z test", "Z test+zapis",
                                              "Z zawsze+zapis" };

        out("kolor;Z;tryb;bit 29: us;Mpix/s;piksel;Z;bledy;bez bitu 29: us;Mpix/s;bledy\r\n");
        for (i = 0; i < 2; i++)
            for (f = 0; f < 4; f++)
                for (m = f ? 1 : 0; m < NFM; m++) {
                    DWORD t = g_fmt[i][f][m][0].us, u = g_fmt[i][f][m][1].us;
                    DWORD pix = WD * HT * g_repeat;

                    out("%s;%s;%s;%lu;%lu;", i ? "32" : "16", zn[f], mn[m], t, t ? pix / t : 0);
                    out("%08lx;%08lx;%lu;", g_fmt[i][f][m][0].pix, g_fmt[i][f][m][0].z,
                        g_fmt[i][f][m][0].bad);
                    out("%lu;%lu;%lu\r\n", u, u ? pix / u : 0, g_fmt[i][f][m][1].bad);
                }
        return;
    }
    out("nazwa;us;Mpix/s;setne piksela na takt;piksel;Z;bledy\r\n");
    for (i = 0; !g_only_strips && i < NV; i++) {
        DWORD pix = WD * HT * g_repeat, t = g_time[i];
        DWORD mp10 = t ? pix * 10 / t : 0;

        out("%s;%lu;%lu.%lu;%lu;%08lx;%04lx;%lu\r\n", V[i].name, t, mp10 / 10, mp10 % 10,
            mp10 * 10000 / MCLK_KHZ, g_pix0[i], g_z0[i], g_bad[i]);
    }
    for (m = 0; m < 2; m++)
        for (a = 0; a < 4; a++) {
            out("paski %s, przesuniecie %lu [us na 24x768 wierszy]:", m ? "kolor 16" : "maska 0", a);
            for (i = 0; i < NW; i++)
                out(" %u:%lu", g_w[i], g_strip[m][a][i]);
            out("\r\n");
        }
    if (g_fb16 & 0x100)
        out("FB+16 MB: zmapowane, zgodnych slow ze wzorcem z FB+0: %lu z 16\r\n", g_fb16 & 0xff);
    else
        out("FB+16 MB: %s\r\n", g_fb16 ? "niezmapowane" : "nie sprawdzono");
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path = next_arg(&p), *tests = next_arg(&p);
    int code;

    if (bench_open(path ? path : "C:\\TRIDTEST\\PIPETEST.TXT") < 0)
        ExitProcess(255);
    out("PIPETEST\r\n");
    code = run(tests ? tests : "");
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
