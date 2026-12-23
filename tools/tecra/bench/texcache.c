/*
 * TEXCACHE.EXE: pamięć podręczna tekstur układu (docs/40): pojemność, konflikty adresów,
 * pitch, format, kierunek przechodzenia. Kod własny, kodowanie z docs/08 i gl/hwtri.c.
 * Tylko rejestry używane na co dzień przez ICD.
 *
 *   TEXCACHE [plik_wyników] [grupy]    grupy: s rozmiar, k konflikt jednostek, p pitch i bity,
 *                                      f format, r kierunek i skala, q jak świat Quake 3,
 *                                      a kąt tekstury i pamięć pod FB + 16 MB,
 *                                      t szerokości pasów, w kąty z pasami i bez,
 *                                      z bufor Z z pasami i bez (docs/41, etap 0; samodzielnie),
 *                                      u to samo z jedną teksturą (samodzielnie)
 *                                      y gdzie leżą piksele z błędnym Z, x to samo dla kątów
 *                                      i skal tekstury, v siatka jak w grze i jedna tekstura
 *                                      (samodzielnie), g, h, i tabela do reguły wyboru pasów
 *                                      (docs/41, etap 1; samodzielnie)
 *
 * Cel 1024x768 RGB565 poza ekranem, jeden prostokąt na cały cel, lista w AGP (agplist.h).
 * Zapis koloru wyłączony maską 0x2C94 = 0 (poza grupą q), więc czas to sam potok z odczytem
 * tekstur. Bez tekstury: 265 Mpix/s = 2 piksele na takt.
 */
#define PROBE_SIDE 1920
#include "agplist.h"

#define WD 1024u
#define HT 768u
#define SURF (PROBE_SIDE * PROBE_SIDE * 2u)
#define TEX0 0x300000u                      /* za kolorem i Z (2 * 1,5 MB) */

struct tex { DWORD off, pitch, lw, lh, code; };
struct job {
    char name[44];
    struct tex t[2];
    int units, bits13, rot, real, deg;           /* real: zapis koloru, test i zapis Z */
    float tpp, tpp1;                        /* teksele na piksel, jednostka 0 i 1 */
    DWORD us, bad, first, val, sum;
    int cmp; DWORD ndiff, maxdiff;          /* porównanie z obrazem poprzedniego wariantu */
    int strip, noise, pos;                  /* pasy nożyczek, tekstura z szumem, u/v dodatnie */
};

static struct job J[160];
static DWORD g_hi[4][8], g_hi_state;
static int g_n;

static DWORD bits(float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    return u.d;
}

#define SET(r,v) do { *p++ = REG(r); *p++ = (v); } while (0)

static DWORD *state(DWORD *p, const struct job *j)
{
    const struct tex *a = &j->t[0], *b = &j->t[1];
    int i, dual = j->units == 2;
    DWORD en = 0x028401c0u | (j->real ? 0x180000u : 0) | 0x400u | (dual ? 0x200u : 0);
    DWORD f = j->bits13 ? 0x2000u : 0;

    SET(0x2c00, 0x10);
    SET(0x2c04, en);
    SET(0x2c2c, 0x70000000);
    SET(0x2c24, target_off + WD * HT * 2);
    SET(0x2c28, WD * 2 | 0x2000u | 3u << 29);
    SET(0x2c30, 0);
    SET(0x2c34, 0xe0000000u);
    SET(0x2c38, 0);
    SET(0x2c3c, 0x41000000u);
    SET(0x2c50, target_off);
    SET(0x2c54, 0x0c110000u | WD * 2);
    SET(0x2c80, 0x8000 | HT);
    SET(0x2c84, 0x20000000 | WD);
    SET(0x2c94, j->real ? 0xffffffffu : 0u);
    for (i = 0; i < j->units; i++) {
        SET(0x2d00, 0x00200009u | a->code << 10 | (DWORD)i << 7);
        SET(0x2d38, dual ? 0x01000000u : 0u);
        SET(0x2d50 + 4*i, target_off + j->t[i].off);
        SET(0x2d80, (a->pitch | f) << 16 | (dual ? b->pitch | f : 0x2000u));
        SET(0x2d98, (a->lw << 12 | 1u << a->lw) << 16 | (dual ? b->lw << 12 | 1u << b->lw : 0));
        SET(0x2db0, (a->lh << 12 | 1u << a->lh) << 16 | (dual ? b->lh << 12 | 1u << b->lh : 0));
        SET(0x2dc8, a->lw << 28 | a->lh << 20 | (dual ? b->lw << 24 | b->lh << 16 : 0) | 0xff);
        SET(0x2dd4, (4096u >> a->lw) << 16 | 4096u >> a->lh);
        SET(0x2dd8, dual ? (4096u >> b->lw) << 16 | 4096u >> b->lh : (4096u >> a->lw) << 16 | 4096u >> a->lh);
        SET(0x2d0c, 0x30000000u | (dual ? b->code << 2 : 0));
        SET(0x2d10, dual ? 0xc0080400u : 0xc0000400u);
        SET(0x2d30 + 4*i, (i ? 0x10000020u : 0u) | 0x92400u);
        SET(0x2d04 + 16*i, i ? 0x00104422 : 0x00102120);
    }
    return p;
}

static DWORD *vert(DWORD *p, const struct job *j, float x, float y)
{
    int i;

    *p++ = bits(x - 0.5f);
    *p++ = bits(y - 0.5f);
    *p++ = bits(0.5f);
    *p++ = bits(1.f);
    *p++ = 0xff00ff00u;
    for (i = 0; i < j->units; i++) {
        float s = i ? j->tpp1 : j->tpp, a = j->rot ? y : x, b = j->rot ? x : y;

        if (j->deg && !i) {                 /* obrót jednostki 0 o kąt z tabeli */
            static const float cs[] = { 1.f, .966f, .866f, .707f, .5f, .259f, 0.f };
            float co = cs[j->deg / 15], si = cs[6 - j->deg / 15];
            a = x * co - y * si;
            b = x * si + y * co;
            if (j->pos)
                a += 1024.f;                /* 4 pełne powtórzenia: ten sam obraz, u > 0 */
        }
        *p++ = bits(a * s / (float)(1u << j->t[i].lw));
        *p++ = bits(b * s / (float)(1u << j->t[i].lh));
    }
    return p;
}

/* Różnice względem kopii obrazu (cmp = 1) albo zapamiętanie kopii (cmp = 0, real). */
static WORD g_copy[WD * HT];

static void compare(struct job *j)
{
    volatile WORD *c = target.lpSurface;
    DWORD k;

    for (k = 0; k < WD * HT; k += 5) {
        WORD a = c[k], b = g_copy[k];
        if (!j->cmp)
            g_copy[k] = a;
        else if (a != b) {
            int r = (a >> 11) - (b >> 11), g = ((a >> 5) & 63) - ((b >> 5) & 63), l = (a & 31) - (b & 31);
            DWORD m;
            r = r < 0 ? -r : r; g = g < 0 ? -g : g; l = l < 0 ? -l : l;
            m = (DWORD)(r > l ? r : l);
            m = (DWORD)((g + 1) / 2) > m ? (DWORD)((g + 1) / 2) : m;
            j->ndiff++;
            if (m > j->maxdiff)
                j->maxdiff = m;
        }
    }
}

/* Tekstura bazowa: biała albo szum RGB565 (do porównania obrazów). */
static void noise(int on)
{
    static int cur = 0;
    volatile DWORD *c = (volatile DWORD *)((BYTE *)target.lpSurface + TEX0);
    DWORD i, r = 0x12345678u;

    if (on == cur)
        return;
    cur = on;
    for (i = 0; i < 0x20000u / 4; i++) {
        r = r * 1664525u + 1013904223u;
        c[i] = on ? (r ^ r >> 13) : 0xffffffffu;
    }
}

static void one(struct job *j)
{
    volatile WORD *c = target.lpSurface;
    DWORD *p = state(g_buf, j), t = 0xffe80081u | (j->units == 2 ? 0x10u : 0), i, k;

    *p++ = 0xffc3e020u | 0xc00u | (j->units == 2 ? 0x300u : 0);
    for (i = 0; i < WD; i += j->strip ? (DWORD)j->strip : WD) {
        if (j->strip) {
            DWORD r = i + (DWORD)j->strip;
            SET(0x2c84, 0x20000000u | i << 16 | (r > WD ? WD : r));
        }
        *p++ = t | 0x8000u;
        p = vert(p, j, 0, 0);
        p = vert(p, j, WD, 0);
        p = vert(p, j, WD, HT);
        *p++ = t | 0x3800u;
        p = vert(p, j, 0, HT);
    }
    noise(j->noise);
    j->us = 0xffffffffu;
    for (i = 0; i < 2; i++) {
        unsigned long long cy;

        if (j->real)
            for (k = 0; k < WD * HT; k++)
                c[WD * HT + k] = 0xffff;
        cy = run_list((DWORD)(p - g_buf));
        if (!cy) {
            j->us = 0;
            return;
        }
        if ((DWORD)(cy / g_cyc_us) < j->us)
            j->us = (DWORD)(cy / g_cyc_us);
    }
    if (j->real && j->noise && j->cmp >= 0)
        compare(j);
    if (j->real)
        for (k = 0; k < WD * HT; k += j->noise ? 7 : 1931) {
            WORD v = c[k];
            j->sum = (j->sum << 5 | j->sum >> 27) ^ v;
            if (!j->noise && v != 0x07e0) {
                if (!j->bad++) {
                    j->first = k;
                    j->val = v;
                }
            }
        }
}

static struct job *add(const char *name)
{
    struct job *j = &J[g_n < 159 ? g_n++ : 159];

    lstrcpynA(j->name, name, sizeof j->name);
    j->units = 1;
    j->tpp = j->tpp1 = 1.f;
    j->bits13 = 1;
    return j;
}

static struct tex T(DWORD off, DWORD lw, DWORD lh)
{
    struct tex t = { TEX0 + off, 2u << lw < 16 ? 16 : 2u << lw, lw, lh, 0x21 };
    return t;
}

static void plan(const char *g)
{
    char n[64];
    DWORD i, k;
    struct job *j;

    for (; *g; g++) {
        if (*g == 's') {
            static const BYTE sz[][2] = { {3,3},{4,4},{5,5},{5,6},{6,5},{6,6},{5,7},{7,5},{6,7},{7,6},
                {7,7},{5,8},{8,4},{8,5},{8,6},{8,8},{9,5},{9,8},{10,3},{10,8} };
            for (i = 0; i < sizeof sz / 2; i++) {
                wsprintfA(n, "rozmiar %ux%u (%u B)", 1u << sz[i][0], 1u << sz[i][1], 2u << (sz[i][0] + sz[i][1]));
                add(n)->t[0] = T(0, sz[i][0], sz[i][1]);
            }
        } else if (*g == 'k') {
            /* Dwie tekstury po 2 KB (32x32), druga przesunięta. */
            static const DWORD of[] = { 0, 2048, 2112, 2304, 2560, 3072, 4096, 5120, 6144, 8192, 10240, 12288,
                16384, 18432, 32768, 34816, 65536, 67584, 131072, 1048576, 1050624 };
            for (i = 0; i < sizeof of / 4; i++) {
                wsprintfA(n, "2 x 32x32, odstep %lu", of[i]);
                j = add(n);
                j->units = 2;
                j->bits13 = 0;
                j->t[0] = T(0, 5, 5);
                j->t[1] = T(of[i], 5, 5);
            }
        } else if (*g == 'p') {
            static const DWORD pi[] = { 512, 528, 544, 576, 640, 768, 1024, 2048, 4096 };
            for (i = 0; i < sizeof pi / 4; i++) {
                wsprintfA(n, "256x256 pitch %lu", pi[i]);
                j = add(n);
                j->t[0] = T(0, 8, 8);
                j->t[0].pitch = pi[i];
            }
            j = add("256x256 pitch 512, bity 13/29 = 0");
            j->t[0] = T(0, 8, 8);
            j->bits13 = 0;
            for (k = 16; k <= 4096; k *= 4) {
                wsprintfA(n, "256x256 adres + %lu", k);
                add(n)->t[0] = T(k, 8, 8);
            }
        } else if (*g == 'f') {
            static const struct { const char *n; BYTE code, sh; } fm[] = {
                { "L8", 0x08, 0 }, { "565", 0x21, 1 }, { "4444", 0x23, 1 }, { "8888", 0x25, 2 } };
            for (i = 0; i < 4; i++)
                for (k = 6; k <= 8; k += 2) {
                    wsprintfA(n, "format %s %ux%u", fm[i].n, 1u << k, 1u << k);
                    j = add(n);
                    j->t[0] = T(0, k, k);
                    j->t[0].code = fm[i].code;
                    j->t[0].pitch = (1u << k) << fm[i].sh;
                }
        } else if (*g == 'r') {
            static const float sc[] = { 0.125f, 0.25f, 0.5f, 0.75f, 1.f, 1.5f, 2.f };
            for (k = 0; k < 2; k++)
                for (i = 0; i < 7; i++) {
                    wsprintfA(n, "256x256 %s, %u/1000 teksela na piksel", k ? "obrocona" : "prosta",
                              (unsigned)(sc[i] * 1000));
                    j = add(n);
                    j->t[0] = T(0, 8, 8);
                    j->tpp = sc[i];
                    j->rot = (int)k;
                }
        } else if (*g == 'a') {
            /* Kąt osi u względem wiersza ekranu, 1 teksel na piksel; potem świat Quake 3. */
            for (k = 0; k < 2; k++)
                for (i = 0; i <= 90; i += 15) {
                    wsprintfA(n, "%s, kat %lu", k ? "swiat (Z, 2 tekstury, kolor)" : "256x256", i);
                    j = add(n);
                    j->t[0] = T(0, 8, 8);
                    j->deg = (int)i;
                    if (k) {
                        j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
                        j->t[1] = T(0x20000, 7, 7);
                    }
                }
            for (k = 4; k <= 8; k++) {
                wsprintfA(n, "%lux%lu, kat 90", 1ul << k, 1ul << k);
                j = add(n);
                j->t[0] = T(0, k, k);
                j->deg = 90;
            }
            for (k = 0; k < 2; k++) {
                j = add(k ? "swiat, kat 90, 0,5 teksela" : "swiat, kat 0, 0,5 teksela");
                j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f; j->tpp = 0.5f;
                j->t[0] = T(0, 8, 8);
                j->t[1] = T(0x20000, 7, 7);
                j->deg = k ? 90 : 0;
            }
            j = add("L8 256x256, kat 90");
            j->t[0] = T(0, 8, 8);
            j->t[0].code = 0x08;
            j->t[0].pitch = 256;
            j->deg = 90;
        } else if (*g == 'w') {
            /* Kąty co 15 stopni, baza 256 i 128, bez pasów i z pasami 64 px; różnice obrazu. */
            for (i = 0; i < 2; i++)
                for (k = 0; k <= 90; k += 15) {
                    int q;
                    for (q = 0; q < 2; q++) {
                        wsprintfA(n, "swiat %u, kat %lu, pas %u", i ? 128 : 256, k, q ? 64 : 0);
                        j = add(n);
                        j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
                        j->t[0] = T(0, 8 - i, 8 - i);
                        j->t[1] = T(0x20000, 7, 7);
                        j->deg = (int)k; j->strip = q ? 64 : 0; j->noise = 1; j->pos = 1; j->cmp = q;
                    }
                }
            j = add("swiat 256, kat 45, bez pasow drugi raz");
            j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
            j->t[0] = T(0, 8, 8);
            j->t[1] = T(0x20000, 7, 7);
            j->deg = 45; j->noise = 1; j->pos = 1;
            add("")[0] = *j;
            j++;
            lstrcpynA(j->name, "swiat 256, kat 45, powtorka", sizeof j->name);
            j->cmp = 1;
            j = add("swiat bialy, kat 45");
            j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
            j->t[0] = T(0, 8, 8);
            j->t[1] = T(0x20000, 7, 7);
            j->deg = 45; j->pos = 1; j->cmp = -1;
        } else if (*g == 't') {
            /* Pionowe pasy nożyczek; suma kontrolna obrazu musi być taka sama jak bez pasów. */
            static const WORD st[] = { 0, 256, 128, 96, 64, 32 };
            for (k = 0; k <= 90; k += 45)
                for (i = 0; i < 6; i++) {
                    wsprintfA(n, "swiat szum, kat %lu, pas %u", k, st[i]);
                    j = add(n);
                    j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
                    j->t[0] = T(0, 8, 8);
                    j->t[1] = T(0x20000, 7, 7);
                    j->deg = (int)k; j->strip = st[i]; j->noise = 1; j->pos = 1;
                }
            for (k = 45; k <= 90; k += 45)
                for (i = 0; i < 6; i += 2) {
                    wsprintfA(n, "1 tekstura maska 0, kat %lu, pas %u", k, st[i]);
                    j = add(n);
                    j->t[0] = T(0, 8, 8);
                    j->deg = (int)k; j->strip = st[i]; j->pos = 1;
                }
            for (i = 0; i < 2; i++) {
                j = add(i ? "swiat bialy, kat 90, u > 0" : "swiat bialy, kat 90, u < 0");
                j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
                j->t[0] = T(0, 8, 8);
                j->t[1] = T(0x20000, 7, 7);
                j->deg = 90; j->pos = (int)i;
            }
        } else if (*g == 'q') {
            /* Świat Quake 3: baza 256x256 i mapa 128x128 powiększona, Z i kolor. */
            static const DWORD of[] = { 0x20000, 0x20800, 0x21000, 0x22000, 0x24000, 0x28000, 0x30000, 0x100000, 0x100800 };
            for (i = 0; i < sizeof of / 4; i++) {
                wsprintfA(n, "swiat, mapa + %05lx", of[i]);
                j = add(n);
                j->units = 2;
                j->bits13 = 0;
                j->real = 1;
                j->t[0] = T(0, 8, 8);
                j->t[1] = T(of[i], 7, 7);
                j->tpp1 = 0.1f;
            }
            j = add("swiat, baza 64x64");
            j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f;
            j->t[0] = T(0, 6, 6);
            j->t[1] = T(0x20000, 7, 7);
            j = add("swiat, baza 0,5 teksela");
            j->units = 2; j->bits13 = 0; j->real = 1; j->tpp1 = 0.1f; j->tpp = 0.5f;
            j->t[0] = T(0, 8, 8);
            j->t[1] = T(0x20000, 7, 7);
        }
    }
}

/* ------------------------------------------------ z: czy pasy zmieniają bufor Z (docs/41) */

/* Płaszczyzna jest opisana przez 1/w = r0 + rx*X + ry*Y, gdzie (X, Y, 1) to promień przez piksel.
 * Z, 1/w, u/w i v/w są wtedy liniowe na ekranie, jak po rzutowaniu perspektywicznym w grze. */
struct zvert { float x, y, z, w, t[4]; };
struct zpoly { struct zvert v[4]; int n; };
struct zres { DWORD us, cover, zdiff, zmax, zless, edge, cdiff, cmax, hole, neq, first; };

#define ZSCENES 7
#define ZVARS   6
#define ZPOLYS  800                          /* siatka 32 px: 768 */
#define ZRANDOM 160
static const char *const zs_name[ZSCENES] = { "sciana skosna", "podloga", "podloga, przechyl", "sufit, tekstura 90",
    "plasko (rhw 1), Z skosne", "losowe trojkaty", "losowe, strome Z" };
static const char *const zv_name[ZVARS] = { "wzorzec (wachlarz)", "powtorka", "osobne trojkaty",
    "osobne, inna kolejnosc", "pasy 64", "pasy 32" };
static struct zpoly g_poly[ZPOLYS];
static struct zres g_zr[ZSCENES][ZVARS];
static WORD g_zcopy[WD * HT];
static int g_npoly, g_z_done, g_z_big, g_zunits = 2;
static DWORD g_seed;

static float fsinf(float a) { __asm__ ("fsin" : "+t"(a)); return a; }
static float fcosf(float a) { __asm__ ("fcos" : "+t"(a)); return a; }
static float froot(float a) { __asm__ ("fsqrt" : "+t"(a)); return a; }

static float rnd(float lo, float hi)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(g_seed >> 16) / 65536.f;
}

/* n wierzchołków (x, y) na płaszczyźnie r; skala: teksele na piksel tam, gdzie 1/w = wref. */
static float g_side = 256.f;                /* bok tekstury jednostki 0 */

static int zpoly_add(const float *xy, int n, const float r[3], float zb, float deg, float wref)
{
    struct zpoly *q = &g_poly[g_npoly];
    float a[3], b[3], len, c = fcosf(deg * .01745329f), s = fsinf(deg * .01745329f), k = 512.f * wref;
    int i, d;

    /* Dwa prostopadłe kierunki w płaszczyźnie o normalnej r = (rx, ry, r0). */
    a[0] = r[2]; a[1] = 0.f; a[2] = -r[0];
    len = froot(a[0]*a[0] + a[2]*a[2]);
    if (len < 1e-3f)
        return 0;
    a[0] /= len; a[2] /= len;
    b[0] = r[1]*a[2] - r[2]*a[1]; b[1] = r[2]*a[0] - r[0]*a[2]; b[2] = r[0]*a[1] - r[1]*a[0];
    len = froot(b[0]*b[0] + b[1]*b[1] + b[2]*b[2]);
    for (i = 0; i < 3; i++)
        b[i] /= len;
    for (i = 0; i < n; i++) {
        struct zvert *v = &q->v[i];
        float ray[3], w, p = 0.f, t = 0.f;
        ray[0] = (xy[2*i] - 512.f) / 512.f; ray[1] = (xy[2*i+1] - 384.f) / 512.f; ray[2] = 1.f;
        w = r[2] + r[0]*ray[0] + r[1]*ray[1];
        if (w < 0.05f)
            return 0;
        for (d = 0; d < 3; d++) {
            p += ray[d] * a[d];
            t += ray[d] * b[d];
        }
        p /= w; t /= w;
        v->x = xy[2*i]; v->y = xy[2*i+1]; v->w = w;
        v->z = 1.f - zb * w;
        if (v->z < 0.f)
            return 0;
        v->t[0] = (p*c - t*s) * k / g_side; v->t[1] = (p*s + t*c) * k / g_side;
        v->t[2] = p * k / 1280.f; v->t[3] = t * k / 1280.f;
    }
    q->n = n;
    g_npoly++;
    return 1;
}

static void zscene(int sc)
{
    static const float full[] = { -100.3f, -40.7f, 1131.6f, -20.2f, 1140.9f, 801.4f, -90.1f, 790.8f };
    static const float low[] = { -100.3f, 411.7f, 1131.6f, 420.2f, 1140.9f, 801.4f, -90.1f, 790.8f };
    static const float high[] = { -100.3f, -40.7f, 1131.6f, -20.2f, 1140.9f, 350.4f, -90.1f, 341.8f };
    static const float pl[5][3] = { { .6f, .1f, 1.f }, { 0.f, 1.f, .1f }, { .3f, 1.f, .4f }, { .02f, -1.f, .1f }, { 0.f, 0.f, 1.f } };
    int i;

    g_npoly = 0;
    g_seed = 0x5eed0000u + (DWORD)sc;
    if (sc < 4) {
        zpoly_add(sc == 1 || sc == 2 ? low : sc == 3 ? high : full, 4, pl[sc], sc & 1 ? .5f : .0625f,
                  sc == 0 ? 20.f : sc == 1 ? 30.f : sc == 2 ? 70.f : 90.f, sc == 0 ? .4f : .15f);
    } else if (sc == 4) {
        zpoly_add(full, 4, pl[4], .5f, 45.f, 1.f);
        for (i = 0; i < 4; i++)             /* rhw = 1, Z niezależne od perspektywy */
            g_poly[0].v[i].z = .2f + .0005f * g_poly[0].v[i].x + .0003f * g_poly[0].v[i].y + .1f;
    } else {
        for (i = 0; i < 4000 && g_npoly < ZRANDOM; i++) {
            float xy[6], r[3], cx = rnd(0.f, 1024.f), cy = rnd(0.f, 768.f), rad = rnd(40.f, 380.f);
            int k;
            for (k = 0; k < 6; k++)
                xy[k] = (k & 1 ? cy : cx) + rnd(-rad, rad);
            r[0] = rnd(-.7f, .7f); r[1] = rnd(-.7f, .7f); r[2] = rnd(.5f, 1.2f);
            zpoly_add(xy, 3, r, sc == 5 ? .0625f : rnd(.2f, .45f), rnd(0.f, 360.f), .7f);
        }
    }
}

static DWORD *zput(DWORD *p, const struct zvert *v, DWORD color)
{
    int i;

    *p++ = bits(v->x - .5f);
    *p++ = bits(v->y - .5f);
    *p++ = bits(v->z);
    *p++ = bits(v->w);
    *p++ = color;
    for (i = 0; i < 2 * g_zunits; i++)
        *p++ = bits(v->t[i]);
    return p;
}

#define ZTRI (g_zunits == 2 ? 0xffe88091u : 0xffe88081u)    /* trzy nowe wierzchołki, 1 albo 2 tekstury */
#define ZFMT (g_zunits == 2 ? 0xffc3ef20u : 0xffc3ec20u)

/* Trójkąt a, b, c w całości albo pasami na wspólnej siatce ekranu. */
static DWORD *ztri(DWORD *p, const struct zvert *a, const struct zvert *b, const struct zvert *c, DWORD color, int strip)
{
    int l = 0, r = WD, x;

    if (strip) {
        float lo = a->x < b->x ? a->x : b->x, hi = a->x > b->x ? a->x : b->x;
        lo = c->x < lo ? c->x : lo; hi = c->x > hi ? c->x : hi;
        l = lo < 1.f ? 0 : (int)lo - 1;
        r = hi > (float)WD - 2.f ? (int)WD : (int)hi + 2;
    }
    for (x = l; x < r; x = strip ? x - x % strip + strip : r) {
        if (strip) {
            int e = x - x % strip + strip;
            SET(0x2c84, 0x20000000u | (DWORD)x << 16 | (DWORD)(e > r ? r : e));
        }
        *p++ = ZTRI;
        p = zput(p, a, color);
        p = zput(p, b, color);
        p = zput(p, c, color);
    }
    if (strip)
        SET(0x2c84, 0x20000000u | WD);
    return p;
}

static DWORD *zdraw(DWORD *p, int var, DWORD color)
{
    int i, strip = var == 4 ? 64 : var == 5 ? 32 : 0;

    for (i = 0; i < g_npoly; i++) {
        const struct zvert *v = g_poly[i].v;
        if ((DWORD)(p - g_buf) > MAX_BYTES / 4 - 4096) {
            g_z_big = 1;
            return p;
        }
        p = var == 3 ? ztri(p, &v[1], &v[2], &v[0], color, 0) : ztri(p, &v[0], &v[1], &v[2], color, strip);
        if (g_poly[i].n == 3)
            continue;
        if (var < 2) {                      /* jak ICD: czwarty wierzchołek jako wachlarz */
            *p++ = (ZTRI & ~0xfe00u) | 0x3800u;
            p = zput(p, &v[3], color);
        } else
            p = var == 3 ? ztri(p, &v[2], &v[3], &v[0], color, 0) : ztri(p, &v[0], &v[2], &v[3], color, strip);
    }
    return p;
}

static DWORD g_rc[WD * HT / 2], g_rz[WD * HT / 2];

/* Kopia 1,5 MB z pamięci karty odczytami po 8 B (dokładne dla liczb całkowitych 64-bit). */
static void grab(WORD *dst, volatile void *src)
{
    volatile long long *a = src;
    long long *b = (long long *)dst;
    DWORD k;

    for (k = 0; k < WD * HT / 4; k++)
        __asm__ __volatile__("fildll %1\n\tfistpll %0" : "=m"(b[k]) : "m"(a[k]) : "st");
}

static void zcompare(struct zres *z, int ref)
{
    DWORD *c = g_rc, *d = g_rz;
    DWORD k, i;

    grab((WORD *)c, target.lpSurface);
    grab((WORD *)d, (BYTE *)target.lpSurface + WD * HT * 2);
    for (k = 0; k < WD * HT / 2; k++) {
        DWORD v = d[k];
        for (i = 0; i < 2; i++, v >>= 16) {
            WORD a = (WORD)v, *b = &g_zcopy[2*k + i];
            if (a != 0xffff)
                z->cover++;
            if (ref)
                *b = a;
            else if (a != *b) {
                DWORD m = a > *b ? a - *b : *b - a;
                if (!z->zdiff++)
                    z->first = 2*k + i;
                if (a == 0xffff || *b == 0xffff)
                    z->edge++;
                else {
                    z->zless += a < *b;
                    z->zmax = m > z->zmax ? m : z->zmax;
                }
            }
        }
    }
    for (k = 0; k < WD * HT / 2; k++) {
        DWORD v;
        if (k & (WD / 2))                   /* kolor: co drugi wiersz */
            continue;
        v = c[k];
        for (i = 0; i < 2; i++, v >>= 16) {
            WORD a = (WORD)v, *b = &g_copy[2*k + i];
            if (ref)
                *b = a;
            else if (a != *b) {
                int r = (a >> 11) - (*b >> 11), g = ((a >> 6) & 31) - ((*b >> 6) & 31), l = (a & 31) - (*b & 31);
                DWORD m;
                r = r < 0 ? -r : r; g = g < 0 ? -g : g; l = l < 0 ? -l : l;
                m = (DWORD)(r > g ? r : g); m = (DWORD)l > m ? (DWORD)l : m;
                z->cdiff++;
                z->cmax = m > z->cmax ? m : z->cmax;
            }
        }
    }
}

static void zstrips(void)
{
    struct job base, white;
    volatile DWORD *c = target.lpSurface, *d = c + WD * HT / 2;
    int sc, var;

    ZeroMemory(&base, sizeof base);
    base.units = g_zunits; base.real = 1;
    base.t[0] = T(0, 8, 8);
    base.t[1] = T(0x20000, 7, 7);
    white = base;
    white.t[0] = T(0x40000, 8, 8);
    noise(1);
    for (sc = 0; sc < ZSCENES; sc++) {
        zscene(sc);
        for (var = 0; var < ZVARS; var++) {
            struct zres *z = &g_zr[sc][var];
            unsigned long long cy;
            DWORD k, *p;

            if (g_zunits == 1 && (var == 2 || var == 3)) {
                g_z_done++;
                continue;
            }
            p = state(g_buf, &base);
            for (k = 0; k < WD * HT / 2; k++) {
                c[k] = 0;
                d[k] = 0xffffffffu;
            }
            *p++ = ZFMT;
            p = zdraw(p, var, 0xffffffffu);
            if (g_z_big || !(cy = run_list((DWORD)(p - g_buf))))
                return;
            z->us = (DWORD)(cy / g_cyc_us);
            zcompare(z, var == 0);
            /* Drugi przebieg po tej samej geometrii, zawsze bez pasów i bez zapisu Z: LEQUAL na
             * czerwono, potem EQUAL na zielono. Czarny piksel z zapisanym Z to dziura. */
            for (k = 0; k < WD * HT / 2; k++)
                c[k] = 0;
            p = state(g_buf, &white);
            SET(0x2c04, 0x028401c0u | 0x100000u | (g_zunits == 2 ? 0x600u : 0x400u));
            *p++ = ZFMT;
            p = zdraw(p, 0, 0xffff0000u);
            SET(0x2c28, WD * 2 | 0x2000u | 2u << 29);
            p = zdraw(p, 0, 0xff00ff00u);
            if (g_z_big || !run_list((DWORD)(p - g_buf)))
                return;
            grab((WORD *)g_rc, c);
            for (k = 0; k < WD * HT / 2; k++) {
                DWORD v = g_rc[k], zz = g_rz[k], i;
                for (i = 0; i < 2; i++, v >>= 16, zz >>= 16)
                    if ((WORD)zz != 0xffff) {
                        z->hole += !(WORD)v;
                        z->neq += !(v & 0x7e0);
                    }
            }
            g_z_done++;
        }
    }
}

static void zreport(void)
{
    int sc, var;

    out("scena;wariant;us;piksele z Z;inne Z;najwiecej o;blizsze niz wzorzec;inne pokrycie;"
        "inny kolor (co 2. wiersz);najwiecej o/31;dziury LEQUAL;niezdane EQUAL\r\n");
    for (sc = 0; sc < ZSCENES; sc++)
        for (var = 0; var < ZVARS; var++) {
            const struct zres *z = &g_zr[sc][var];
            if (sc * ZVARS + var >= g_z_done)
                break;
            if (!z->us)
                continue;
            out("%s;%s;%lu;%lu;%lu;%lu;%lu;%lu;%lu;%lu;%lu;%lu", zs_name[sc], zv_name[var], z->us, z->cover,
                z->zdiff, z->zmax, z->zless, z->edge, z->cdiff, z->cmax, z->hole, z->neq);
            if (z->zdiff)
                out(";pierwszy x %lu y %lu", z->first % WD, z->first / WD);
            out("\r\n");
        }
    if (g_z_big)
        out("lista za dluga\r\n");
}

/* ---- y: piksele, w których Z odbiega od płaszczyzny, zależnie od stanu i pasów ---- */
struct yres { char name[64]; DWORD us, bad[4], col[64], n, rec[12][2], minus; int dz[12]; };
static struct yres g_y[40];
static int g_ny;

/* Płaski prostokąt na cały cel, rhw = 1, Z = 0,15 + 0,0005 x + 0,0003 y. */
static void zscene_flat(float deg, float scale, int cell)
{
    static const float full[] = { -100.3f, -40.7f, 1131.6f, -20.2f, 1140.9f, 801.4f, -90.1f, 790.8f };
    static const float flat[3] = { 0.f, 0.f, 1.f };
    int i, k;

    g_npoly = 0;
    if (!cell)
        zpoly_add(full, 4, flat, .5f, deg, scale);
    else {
        /* Siatka z poprzesuwanymi wierzchołkami wspólnymi dla sąsiadów. */
        int nx = (int)WD / cell, ny = (int)HT / cell, x, y;
        for (y = 0; y < ny; y++)
            for (x = 0; x < nx; x++) {
                float xy[8];
                for (k = 0; k < 4; k++) {
                    int gx = x + (k == 1 || k == 2), gy = y + (k >= 2);
                    xy[2*k] = (float)(gx * cell) + (gx % nx ? (float)((gx * 37 + gy * 91) & 15) * .7f - 5.3f : 0.f);
                    xy[2*k+1] = (float)(gy * cell) + (gy % ny ? (float)((gx * 53 + gy * 29) & 15) * .7f - 5.3f : 0.f);
                }
                zpoly_add(xy, 4, flat, .5f, deg, scale);
            }
    }
    for (k = 0; k < g_npoly; k++)
        for (i = 0; i < 4; i++)
            g_poly[k].v[i].z = .15f + .0005f * g_poly[k].v[i].x + .0003f * g_poly[k].v[i].y;
}

static void ystudy(int angles)
{
    static const struct { const char *n; DWORD en, func, mask; int strip, tex; } v[] = {
        { "swiat", 0x180600, 3, ~0u, 0, 1 }, { "swiat, pasy 64", 0x180600, 3, ~0u, 64, 1 },
        { "swiat, pasy 32", 0x180600, 3, ~0u, 32, 1 },
        { "bez tekstur", 0x180000, 3, ~0u, 0, 0 }, { "bez tekstur, pasy 64", 0x180000, 3, ~0u, 64, 0 },
        { "bez koloru", 0x180600, 3, 0, 0, 1 }, { "bez koloru, pasy 64", 0x180600, 3, 0, 64, 1 },
        { "Z zawsze", 0x180600, 7, ~0u, 0, 1 }, { "Z zawsze, pasy 64", 0x180600, 7, ~0u, 64, 1 },
        { "bez tekstur i koloru, pasy 64", 0x180000, 7, 0, 64, 0 } };
    /* x: ten sam pomiar w zwykłym stanie świata dla kątów i skal, bez pasów i z pasami. */
    static const struct { BYTE deg, scale10, strip, units; } wx[] = {
        { 0,10,0,2 }, { 0,10,64,2 }, { 7,10,0,2 }, { 7,10,64,2 }, { 15,10,0,2 }, { 15,10,64,2 },
        { 30,10,0,2 }, { 30,10,64,2 }, { 45,10,0,2 }, { 45,10,64,2 }, { 45,10,48,2 }, { 60,10,0,2 }, { 60,10,64,2 },
        { 60,10,32,2 }, { 75,10,0,2 }, { 75,10,64,2 }, { 90,10,0,2 }, { 90,10,64,2 },
        { 0,5,0,2 }, { 0,5,64,2 }, { 45,5,0,2 }, { 45,5,64,2 }, { 90,5,0,2 }, { 90,5,64,2 },
        { 0,7,0,2 }, { 20,3,0,2 }, { 45,3,0,2 }, { 90,3,0,2 }, { 45,10,0,1 }, { 45,10,64,1 } };
    /* v: świat pocięty na siatkę czworokątów (jak w grze) bez pasów, potem jedna tekstura. */
    static const struct { BYTE deg, scale10, strip, units, cell; } wv[] = {
        { 0,10,0,2,128 }, { 0,10,0,2,64 }, { 0,10,0,2,32 }, { 45,10,0,2,128 }, { 45,10,0,2,64 }, { 45,10,0,2,32 },
        { 45,10,64,2,128 }, { 0,10,64,1,0 }, { 15,10,64,1,0 }, { 30,10,64,1,0 }, { 60,10,64,1,0 }, { 75,10,64,1,0 },
        { 90,10,64,1,0 }, { 90,5,64,1,0 }, { 45,10,32,1,0 }, { 90,10,32,1,0 }, { 45,10,0,1,64 }, { 45,10,0,1,32 } };
    struct { BYTE deg, scale10, strip, units, cell; } w[40];
    int nv = angles == 2 ? (int)(sizeof wv / sizeof *wv) : angles ? (int)(sizeof wx / sizeof *wx)
        : (int)(sizeof v / sizeof *v), reps = angles ? 2 : 4;
    struct job base;
    volatile DWORD *c = target.lpSurface, *d = c + WD * HT / 2;
    int q, r, x, y, i;

    ZeroMemory(&base, sizeof base);
    ZeroMemory(w, sizeof w);
    for (q = 0; angles && q < nv; q++)
        CopyMemory(&w[q], angles == 2 ? (const void *)&wv[q] : (const void *)&wx[q], angles == 2 ? 5 : 4);
    base.units = 2; base.real = 1;
    base.t[0] = T(0, 8, 8);
    base.t[1] = T(0x20000, 7, 7);
    noise(1);
    for (q = 0; q < nv; q++) {
        struct yres *t = &g_y[q];
        DWORD en = angles ? w[q].units == 2 ? 0x180600u : 0x180400u : v[q].en;
        DWORD func = angles ? 3u : v[q].func, mask = angles ? ~0u : v[q].mask;
        int strip = angles ? w[q].strip : v[q].strip;

        if (angles)
            wsprintfA(t->name, "kat %d, skala %d/10, jedn. %d, siatka %d, pas %d", w[q].deg, w[q].scale10,
                      w[q].units, w[q].cell, strip);
        else
            lstrcpynA(t->name, v[q].n, sizeof t->name);
        zscene_flat(angles ? (float)w[q].deg : 45.f, angles ? (float)w[q].scale10 / 10.f : 1.f, w[q].cell);
        for (r = 0; r < reps; r++) {
            unsigned long long cy;
            DWORD k, *p;
            float off;

            for (k = 0; k < WD * HT / 2; k++)
                d[k] = 0xffffffffu;
            p = state(g_buf, &base);
            SET(0x2c04, 0x028401c0u | en);
            SET(0x2c28, WD * 2 | 0x2000u | func << 29);
            SET(0x2c94, mask);
            *p++ = ZFMT;
            for (i = 0; i < g_npoly; i++) {
                const struct zvert *a = g_poly[i].v;
                p = ztri(p, &a[0], &a[1], &a[2], 0xffffffffu, strip);
                p = ztri(p, &a[0], &a[2], &a[3], 0xffffffffu, strip);
            }
            if (!(cy = run_list((DWORD)(p - g_buf))))
                return;
            t->us = (DWORD)(cy / g_cyc_us);
            grab(g_zcopy, d);
            /* Stałe przesunięcie próbkowania z pięciu punktów (mediana przez odrzucenie skrajnych). */
            {
                float e[5], sum = 0.f, lo = 1e9f, hi = -1e9f;
                for (i = 0; i < 5; i++) {
                    x = 101 + 200 * i; y = 77 + 130 * i;
                    e[i] = (float)g_zcopy[y * WD + x] - 65535.f * (.15f + .0005f * x + .0003f * y);
                    sum += e[i];
                    lo = e[i] < lo ? e[i] : lo; hi = e[i] > hi ? e[i] : hi;
                }
                off = (sum - lo - hi) / 3.f;
            }
            for (y = 0; y < (int)HT; y++)
                for (x = 0; x < (int)WD; x++) {
                    float e = (float)g_zcopy[y * WD + x] - 65535.f * (.15f + .0005f * x + .0003f * y) - off;
                    if (e < -8.f || e > 8.f) {
                        t->bad[r]++;
                        t->col[x & 63]++;
                        t->minus += e < 0;
                        if (r < 2 && t->n < 12 && (r || t->n < 6)) {
                            t->rec[t->n][0] = (DWORD)x; t->rec[t->n][1] = (DWORD)y;
                            t->dz[t->n++] = (int)e;
                        }
                    }
                }
        }
        g_ny++;
    }
}

static void yreport(void)
{
    int q, i;

    out("Z = plaszczyzna, 32,8 na piksel w x, 19,7 w y; blad = odchylka ponad 8. Cztery powtorki.\r\n");
    for (q = 0; q < g_ny; q++) {
        const struct yres *t = &g_y[q];
        out("%s;%lu us;bledy %lu %lu %lu %lu, w tym ujemne %lu\r\n", t->name, t->us, t->bad[0], t->bad[1],
            t->bad[2], t->bad[3], t->minus);
        out("   x mod 64:");
        for (i = 0; i < 64; i++)
            if (t->col[i])
                out(" %d:%lu", i, t->col[i]);
        out("\r\n   punkty:");
        for (i = 0; i < (int)t->n; i++)
            out(" (%lu,%lu) %d", t->rec[i][0], t->rec[i][1], t->dz[i]);
        out("\r\n");
    }
}

/* ---- g: czas zależnie od kąta, skali, pasa, liczby tekstur i szerokości (docs/41, etap 1) ---- */
struct grun { WORD deg10, wid; BYTE scale10, scale100, strip, units, side, blend; DWORD us; };
static struct grun g_run[760];
static int g_nrun, g_mag;                   /* g_mag: skala następnych wpisów w setnych */

static void gadd(int deg10, int scale10, int strip, int units, int wid, int side, int blend)
{
    struct grun *r = &g_run[g_nrun];

    if (g_nrun >= (int)(sizeof g_run / sizeof *g_run))
        return;
    r->deg10 = (WORD)deg10; r->scale10 = (BYTE)scale10; r->scale100 = (BYTE)g_mag; r->strip = (BYTE)strip; r->units = (BYTE)units;
    r->wid = (WORD)wid; r->side = (BYTE)side; r->blend = (BYTE)blend;
    g_nrun++;
}

static void grule(int more)
{
    static const BYTE mag[] = { 12, 18, 25, 35 };
    static const BYTE st[] = { 0, 32, 48, 64, 96 }, sc[] = { 10, 7, 5 }, an[] = { 0, 15, 45, 75, 90 };
    static const WORD wi[] = { 96, 128, 192, 256, 384, 512 };
    static const float flat[3] = { 0.f, 0.f, 1.f };
    struct job base;
    int u, i, k, d, q;

    if (more == 2) {                        /* i: tekstury powiększone, bok 128 i 256 */
        for (i = 0; i < 4; i++)
            for (d = 0; d <= 900; d += 150)
                for (u = 0; u < 8; u++) {
                    g_mag = mag[i];
                    gadd(d, 0, u & 1 ? 64 : 0, 1 + (u >> 1 & 1), 1024, 7 + (u >> 2), 0);
                }
    }
    if (more == 1) {                        /* h: 1,4 teksela na piksel i kąty rozwarte */
        static const BYTE s2[] = { 0, 16, 24, 32, 48, 64 };
        for (u = 1; u <= 2; u++) {
            for (d = 0; d <= 900; d += 75)
                for (k = 0; k < 6; k++)
                    gadd(d, 14, s2[k], u, 1024, 8, 0);
            for (d = 1050; d <= 1800; d += 150)
                for (k = 0; k < 6; k += k ? 2 : 3)
                    gadd(d, 10, s2[k], u, 1024, 8, 0);
        }
    }
    g_mag = 0;
    for (u = 1; u <= 2 && !more; u++) {
        for (d = 0; d <= 900; d += 75)
            for (i = 0; i < 3; i++)
                for (k = 0; k < 5; k++)
                    gadd(d, sc[i], st[k], u, 1024, 8, 0);
        for (d = 0; d < 5; d++)
            for (i = 0; i < 6; i++)
                for (k = 0; k < 4; k++)     /* pasy 0, 32, 48, 64 */
                    gadd(an[d] * 10, 10, st[k], u, wi[i], 8, 0);
        for (d = 1; d < 5; d++)
            for (i = 6; i < 8; i++)
                for (k = 0; k < 4; k += 3)
                    gadd(an[d] * 10, 10, st[k], u, 1024, i, 0);
    }
    for (d = 1; d < 5 && !more; d++)
        for (k = 0; k < 4; k += 3)
            gadd(an[d] * 10, 10, st[k], 1, 1024, 8, 1);
    for (k = 0; k < 4 && more < 2; k++)     /* powtórki do oceny rozrzutu */
        gadd(450, 10, st[k], 2, 1024, 8, 0);
    noise(1);
    for (q = 0; q < g_nrun; q++) {
        struct grun *r = &g_run[q];
        unsigned long long cy;
        DWORD *p;
        int x;

        ZeroMemory(&base, sizeof base);
        g_zunits = r->units;
        g_side = (float)(1 << r->side);
        base.units = r->units; base.real = 1;
        base.t[0] = T(0, r->side, r->side);
        base.t[1] = T(0x20000, 7, 7);
        g_npoly = 0;
        for (x = 0; x + r->wid <= (int)WD; x += r->wid) {
            float xy[8] = { (float)x, 0.f, (float)(x + r->wid), 0.f, (float)(x + r->wid), (float)HT, (float)x, (float)HT };
            zpoly_add(xy, 4, flat, .5f, (float)r->deg10 / 10.f,
                      r->scale100 ? (float)r->scale100 / 100.f : (float)r->scale10 / 10.f);
        }
        p = state(g_buf, &base);
        if (r->blend) {
            SET(0x2c04, 0x028401c0u | 0x100000u | 0x400u | 2u);
            SET(0x2c3c, 0x08204920u);
        }
        *p++ = ZFMT;
        for (x = 0; x < g_npoly; x++) {
            const struct zvert *a = g_poly[x].v;
            p = ztri(p, &a[0], &a[1], &a[2], 0xffffffffu, r->strip);
            p = ztri(p, &a[0], &a[2], &a[3], 0xffffffffu, r->strip);
        }
        if (!(cy = run_list((DWORD)(p - g_buf))))
            return;
        r->us = (DWORD)(cy / g_cyc_us);
    }
}

static void greport(void)
{
    int q;

    out("kat*10;skala*10;pas;jedn;szer;bok;miesz;us;px\r\n");
    for (q = 0; q < g_nrun; q++) {
        const struct grun *r = &g_run[q];
        out("%d;%d%s;%d;%d;%d;%d;%d;%lu;%lu\r\n", r->deg10, r->scale100 ? r->scale100 : r->scale10,
            r->scale100 ? "/100" : "", r->strip, r->units, r->wid, 1 << r->side,
            r->blend, r->us, (DWORD)(WD / r->wid * r->wid) * HT);
    }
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

static void execute(const char *tests)
{
    volatile DWORD *c = (volatile DWORD *)((BYTE *)target.lpSurface + TEX0);
    DWORD i;
    int n;

    g_poll_gap_us = 3;
    for (i = 0; i < (SURF - TEX0) / 4; i++)
        c[i] = 0xffffffffu;
    if (tests[0] >= 'g' && tests[0] <= 'i') {
        for (i = 0; i < WD * HT / 2; i++)
            ((volatile DWORD *)target.lpSurface)[WD * HT / 2 + i] = 0xffffffffu;
        grule(tests[0] - 'g');
        restore();
        return;
    }
    if (tests[0] >= 'u' && tests[0] <= 'z' && tests[0] != 'w') {
        if (tests[0] == 'u')
            g_zunits = 1;
        if (tests[0] == 'z' || tests[0] == 'u')
            zstrips();
        else
            ystudy(tests[0] == 'v' ? 2 : tests[0] == 'x');
        restore();
        return;
    }
    plan(tests);
    for (n = 0; n < g_n && !g_stuck; n++)
        one(&J[n]);
    restore();
    if (tests[0] == 'a') {
        /* FB + 16 MB: czy jest tam pamięć (drugi port). Wzorzec w naszym obszarze, odczyt pod
         * tym samym przesunięciem 16 MB wyżej; potem zapis tam i odczyt obu miejsc. */
        BYTE *lo = (BYTE *)target.lpSurface, *hi = lo + (16u << 20);

        if (!IsBadReadPtr(hi, 64)) {
            volatile DWORD *l = (volatile DWORD *)lo, *h = (volatile DWORD *)hi;
            g_hi_state = 1;
            for (i = 0; i < 8; i++)
                l[i] = 0x11223300u + i;
            for (i = 0; i < 8; i++)
                g_hi[0][i] = h[i];
            if (!IsBadWritePtr(hi, 64)) {
                g_hi_state = 2;
                for (i = 0; i < 8; i++)
                    h[i] = 0xa5c30000u + i;
                for (i = 0; i < 8; i++) {
                    g_hi[1][i] = h[i];
                    g_hi[2][i] = l[i];
                }
                for (i = 0; i < 8; i++)
                    h[i] = g_hi[0][i];
            }
        }
    }
}

static void report(void)
{
    int n;

    if (g_nrun) {
        greport();
        return;
    }
    if (g_ny) {
        yreport();
        return;
    }
    if (g_z_done || g_z_big) {
        zreport();
        return;
    }
    out("cel %08lx, 1 warstwa 1024x768\r\nnazwa;us;Mpix/s;bledy\r\n", target_off);
    for (n = 0; n < g_n; n++) {
        DWORD mp10 = J[n].us ? WD * HT * 10 / J[n].us : 0;
        out("%s;%lu;%lu.%lu;%lu", J[n].name, J[n].us, mp10 / 10, mp10 % 10, J[n].bad);
        if (J[n].bad)
            out(" (pierwszy x %lu y %lu: %04lx)", J[n].first % WD, J[n].first / WD, J[n].val);
        if (J[n].noise)
            out(";suma %08lx", J[n].sum);
        if (J[n].cmp > 0)
            out(";rozne %lu z %lu, najwiecej o %lu/31", J[n].ndiff, WD * HT / 5, J[n].maxdiff);
        out("\r\n");
    }
    if (g_hi_state)
        for (n = 0; n < 3; n++)
            out("%s: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\r\n",
                n == 0 ? "FB+16 MB przed" : n == 1 ? "FB+16 MB po zapisie a5c3" : "FB+0 po zapisie wyzej",
                g_hi[n][0], g_hi[n][1], g_hi[n][2], g_hi[n][3], g_hi[n][4], g_hi[n][5], g_hi[n][6], g_hi[n][7]);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path = next_arg(&p), *tests = next_arg(&p);
    int code;

    if (bench_open(path ? path : "C:\\TRIDTEST\\TEXCACHE.TXT") < 0)
        ExitProcess(255);
    out("TEXCACHE\r\n");
    code = run(tests ? tests : "skpfrq");
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
