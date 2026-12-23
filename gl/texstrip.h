/* Pasy pionowe dla tekstur biegnących w poprzek wierszy ekranu (docs/41).
 *
 * Pamięć podręczna tekstur układu mieści ok. 128 linii po 32 B (przy dwóch jednostkach wspólnie).
 * Gdy odcinek trójkąta przecina więcej wierszy tekstury, każdy następny wiersz ekranu pobiera
 * wszystko od nowa. Ten sam trójkąt rysowany pasami nożyczek mieści się w pamięci podręcznej.
 * Tu jest sama reguła: czy warto, jaki pas i ile to da. Stałe z pomiaru TEXCACHE g, h i i
 * (310 przypadków: średnio 14,3 ns na piksel z regułą, 28,0 bez pasów, 14,1 przy najlepszym wyborze).
 * Bez zależności od Mesy: test w tools/tecra/tests/texstrip.c. Kod własny. */
#ifndef TGL_TEXSTRIP_H
#define TGL_TEXSTRIP_H

#define TS_MINCC  8192.0f                   /* 2 * najmniejsze pole trójkąta w pikselach */
#define TS_MINW   96.0f                     /* węższych nie dzielimy */
#define TS_COST   1200.0f                   /* ns na dodatkowy pas: ok. 30 słów listy i trójkąt */

struct ts_unit {
    float w, h;                             /* wymiary poziomu 0 w tekselach */
    int mip, nlev;                          /* filtr mipmap (0, 1 najbliższy, 2 liniowy), poziomy */
    float k4;                               /* 4^przesunięcie LOD */
};

struct ts_plan {
    int strip;                              /* szerokość pasa, 0 = bez pasów */
    int l, r;                               /* zakres kolumn do podzielenia */
    float area, ns;                         /* pole w nożyczkach, przewidywany zysk */
};

static inline float ts_abs(float x) { return x < 0 ? -x : x; }

/* Próg |cc| jako bity liczby: jedno porównanie całkowite na trójkąt, TS_NEVER = nie dzielić.
 * Jedna tekstura zyskuje tylko w ogromnych trójkątach (obrócone tła), a małych jest dużo (modele). */
#define TS_LARGE1 0x47800000u               /* 65536.0f: jedna tekstura, 32768 px */
#define TS_LARGE2 0x46000000u               /* TS_MINCC: dwie tekstury, 4096 px */
#define TS_NEVER  0x7FFFFFFFu

static inline int ts_large(float cc, unsigned lim)
{
    union { float f; unsigned u; } k;
    k.f = cc;
    return (k.u & 0x7FFFFFFFu) >= lim;
}

/* Tekstury (log2 wymiarów) mieszczące się w pamięci podręcznej w całości: ts_rule zawsze odmawia. */
static inline int ts_fits(int lw, int lh, int units) { return lw + lh <= (units == 2 ? 10 : 11); }

/* 4^b dla b z [-16, 16), dokładność ok. 0,5%. */
static inline float ts_pow4(float b)
{
    union { float f; unsigned u; } e;
    float x = 2.0f * b, f;
    int i = (int)(x + 64.0f) - 64;
    f = x - (float)i;
    e.u = (unsigned)(127 + i) << 23;
    return e.f * (1.0f + f * (0.6565f + f * 0.3435f));
}

/* Jaka część odcinków traci pamięć podręczną przy tylu wierszach tekstury na odcinek. */
static inline float ts_miss(float rows, int two)
{
    static const float t[2][6][2] = {
        { { 110, 0 }, { 150, .20f }, { 192, .42f }, { 256, .70f }, { 384, .85f }, { 768, 1 } },
        { { 50, 0 }, { 96, .45f }, { 128, .67f }, { 192, .88f }, { 384, .97f }, { 768, 1 } } };
    const float (*p)[2] = t[two];
    int i;
    if (rows <= p[0][0])
        return 0;
    for (i = 1; i < 6; i++)
        if (rows < p[i][0])
            return p[i-1][1] + (p[i][1] - p[i-1][1]) * (rows - p[i-1][0]) / (p[i][0] - p[i-1][0]);
    return 1;
}

/* Krok tekstury na piksel w wierszu ekranu (su, sv w tekselach poziomu lw x lh), szerokość
 * odcinka, liczba jednostek. Zwraca zysk w ns na piksel (ujemny = strata) i szerokość pasa. */
static inline float ts_rule(float su, float sv, float lw, float lh, float width, int units, int *strip)
{
    static const unsigned char wid[] = { 64, 48, 32, 24, 16 };
    float sc, lim, f, cost, small = 0;
    int two = units == 2, axis, i;

    su = ts_abs(su);
    sv = ts_abs(sv);
    axis = su < 0.05f * sv;
    *strip = 64;
    /* Poziom mieści się w pamięci podręcznej cały albo wszystkimi wierszami jednej kolumny linii. */
    if (lw * lh <= (two ? 1024.0f : 2048.0f) || (axis && lh <= (two ? 64.0f : 128.0f)))
        return -1;
    sc = su > sv ? 0.96f * su + 0.4f * sv : 0.96f * sv + 0.4f * su;
    lim = (two ? axis : su < 0.45f * sv) ? 64.5f : two ? 34.5f : 36.0f;
    for (i = 0; i < 4 && (float)wid[i] * sv > lim; i++)
        ;
    *strip = wid[i];
    f = ts_miss(width * sv, two || (su < 2.2f * sv && sv < 2.2f * su));
    if (sv < 0.45f * su)
        small = 3.0f;                       /* małe kąty: pasy tańsze, niż mówi średnia */
    cost = two ? 11.8f * sc - 8.2f : 11.0f * sc - 6.4f;
    if (cost < 1.7f)
        cost = 1.7f;                        /* tekstura powiększona: pasy nadal nie są za darmo */
    return f * ((two ? 43.0f : 42.0f) * sv + small) - cost;
}

/* Tani test wstępny (bez dzielenia): 0 = pasy na pewno albo prawie na pewno nic nie dadzą.
 * Ten sam układ argumentów co ts_eval. W każdym wierzchołku ∂v/∂x = (V' - v R') / (R * cc), więc
 * pole i rhw skracają się w stosunku do większego gradientu, a z niego wynika poziom mipmapy. */
#define TS_MINROWS 50.0f                    /* od tylu wierszy ts_miss > 0 */

static int ts_quick(const struct ts_unit *tu, int units, const float *a, const float *b, const float *c,
                    int k, float cc, int sl, int sr)
{
    const float *p[3];
    float ex = a[0] - c[0], ey = a[1] - c[1], fx = b[0] - c[0], fy = b[1] - c[1];
    float ra = a[3] - c[3], rb = b[3] - c[3], rx, ry, lo, hi, width, h, acc = ts_abs(cc);
    int u, i;

    lo = hi = a[1];
    lo = b[1] < lo ? b[1] : lo; hi = b[1] > hi ? b[1] : hi;
    lo = c[1] < lo ? c[1] : lo; hi = c[1] > hi ? c[1] : hi;
    h = hi - lo;                            /* najdłuższy odcinek = acc / h */
    if (acc < TS_MINW * h)
        return 0;
    width = (float)(sr - sl);
    if (width < TS_MINW)
        return 0;
    if (acc < width * h)
        width = acc / h;
    rx = ra * fy - rb * ey;
    ry = rb * ex - ra * fx;
    p[0] = a; p[1] = b; p[2] = c;
    for (u = 0; u < units; u++) {
        const struct ts_unit *t = &tu[u];
        int j = k + 2 * u;
        float cu = c[j] * c[3], cv = c[j+1] * c[3];
        float ua = a[j] * a[3] - cu, ub = b[j] * b[3] - cu, va = a[j+1] * a[3] - cv, vb = b[j+1] * b[3] - cv;
        float gux = ua * fy - ub * ey, guy = ub * ex - ua * fx;
        float gvx = va * fy - vb * ey, gvy = vb * ex - va * fx;
        for (i = 0; i < 3; i++) {
            float ux, vx = ts_abs((gvx - p[i][j+1] * rx) * t->h) * width, uy, vy, r2, r3;
            /* Najniższy poziom (albo brak mipmap) ogranicza zmniejszanie kroku. */
            if (vx >= TS_MINROWS * acc * p[i][3] * (t->mip ? (float)(1 << (t->nlev - 1)) : 1.0f))
                return 1;
            if (!t->mip)
                continue;
            ux = (gux - p[i][j] * rx) * t->w;
            uy = (guy - p[i][j] * ry) * t->w;
            vy = (gvy - p[i][j+1] * ry) * t->h;
            r2 = uy * uy + vy * vy;
            r3 = ux * ux * width * width + vx * vx;
            r2 *= width * width;
            if (r3 > r2)
                r2 = r3;
            /* Krok na poziomie z mipmapy: najwyżej vx * sqrt(2) / |gradient| (dwa poziomy: * 2). */
            if ((t->mip == 2 ? 4.0f : 2.0f) * vx * vx * width * width >= TS_MINROWS * TS_MINROWS * r2 * t->k4)
                return 1;
        }
    }
    return 0;
}

/* Trójkąt a, b, c (x, y, z, rhw, …, u0 pod indeksem k), cc = podwójne pole ze znakiem, nożyczki
 * [l, r) x [t, b). 1: warto dzielić, plan w *o. Pole i zysk są zapisane także przy odmowie. */
static int ts_eval(const struct ts_unit *tu, int units, const float *a, const float *b, const float *c,
                   int k, float cc, int sl, int st, int sr, int sb, struct ts_plan *o)
{
    float P[2][8][2], lox, hix, loy, hiy, width, area = 0, best = 0, sum = 0, ic = 1.0f / cc;
    float ex = a[0] - c[0], ey = a[1] - c[1], fx = b[0] - c[0], fy = b[1] - c[1];
    float rx, ry, g[2][4];
    int n = 3, cur = 0, i, e, u;

    o->strip = 0;
    o->area = o->ns = 0;
    /* Obcięcie wielokąta do nożyczek (tylko x, y). */
    P[0][0][0] = a[0]; P[0][0][1] = a[1];
    P[0][1][0] = b[0]; P[0][1][1] = b[1];
    P[0][2][0] = c[0]; P[0][2][1] = c[1];
    for (e = 0; e < 4 && n >= 3; e++) {
        int ax = e >> 1, m = 0;
        float lim = (float)(e == 0 ? sl : e == 1 ? sr : e == 2 ? st : sb), sg = e & 1 ? -1.0f : 1.0f;
        for (i = 0; i < n; i++) {
            const float *p = P[cur][i], *q = P[cur][i + 1 < n ? i + 1 : 0];
            float dp = (p[ax] - lim) * sg, dq = (q[ax] - lim) * sg;
            if (dp >= 0) {
                P[!cur][m][0] = p[0]; P[!cur][m++][1] = p[1];
            }
            if ((dp >= 0) != (dq >= 0) && m < 8) {
                float t = dp / (dp - dq);
                P[!cur][m][0] = p[0] + t * (q[0] - p[0]);
                P[!cur][m++][1] = p[1] + t * (q[1] - p[1]);
            }
        }
        n = m;
        cur = !cur;
    }
    if (n < 3)
        return 0;
    lox = hix = P[cur][0][0];
    loy = hiy = P[cur][0][1];
    for (i = 1; i < n; i++) {
        const float *p = P[cur][i];
        lox = p[0] < lox ? p[0] : lox; hix = p[0] > hix ? p[0] : hix;
        loy = p[1] < loy ? p[1] : loy; hiy = p[1] > hiy ? p[1] : hiy;
        if (i + 1 < n)
            area += (p[0] - P[cur][0][0]) * (P[cur][i+1][1] - P[cur][0][1])
                  - (p[1] - P[cur][0][1]) * (P[cur][i+1][0] - P[cur][0][0]);
    }
    area = ts_abs(area) * 0.5f;
    o->area = area;
    if (hix - lox < TS_MINW || hiy - loy < 1.0f || 2.0f * area < TS_MINCC)
        return 0;
    /* Najdłuższy odcinek: w trójkącie 2 * pole / wysokość, w prostokącie cała szerokość. */
    width = 2.0f * area / (hiy - loy);
    if (width > hix - lox)
        width = hix - lox;
    if (width < TS_MINW)
        return 0;
    /* u*rhw, v*rhw i rhw są liniowe na ekranie: pochodne po x i y. */
    rx = ((a[3] - c[3]) * fy - (b[3] - c[3]) * ey) * ic;
    ry = ((b[3] - c[3]) * ex - (a[3] - c[3]) * fx) * ic;
    for (u = 0; u < units; u++)
        for (e = 0; e < 2; e++) {
            int j = k + 2 * u + e;
            float d0 = a[j] * a[3] - c[j] * c[3], d1 = b[j] * b[3] - c[j] * c[3];
            g[u][e] = (d0 * fy - d1 * ey) * ic;
            g[u][2 + e] = (d1 * ex - d0 * fx) * ic;
        }
    for (i = 1; i + 1 < n; i++) {
        const float *p = P[cur][0], *q = P[cur][i], *s = P[cur][i+1];
        float x = (p[0] + q[0] + s[0]) / 3 - c[0], y = (p[1] + q[1] + s[1]) / 3 - c[1];
        float w = ts_abs((q[0] - p[0]) * (s[1] - p[1]) - (q[1] - p[1]) * (s[0] - p[0])) * 0.5f;
        float r = c[3] + rx * x + ry * y, ir, gain = -1e9f;
        int strip = 64;
        if (r <= 0)
            continue;
        ir = 1.0f / r;
        for (u = 0; u < units; u++) {
            const struct ts_unit *t = &tu[u];
            float tu0 = (c[k+2*u] * c[3] + g[u][0] * x + g[u][2] * y) * ir;
            float tv0 = (c[k+2*u+1] * c[3] + g[u][1] * x + g[u][3] * y) * ir;
            float ux = (g[u][0] - tu0 * rx) * ir * t->w, vx = (g[u][1] - tv0 * rx) * ir * t->h;
            float uy = (g[u][2] - tu0 * ry) * ir * t->w, vy = (g[u][3] - tv0 * ry) * ir * t->h;
            float r2 = ux * ux + vx * vx, r3 = uy * uy + vy * vy, m = 1, thr, z;
            int l, ss;
            if (r3 > r2)
                r2 = r3;
            /* Najbliższy poziom: granica 2^(l + 1/2); przy mieszaniu dwóch liczy się dokładniejszy. */
            r2 *= t->k4;
            thr = t->mip == 2 ? 4.0f : 2.0f;
            for (l = 0; t->mip && l + 1 < t->nlev && r2 >= thr; l++) {
                thr *= 4.0f;
                m *= 0.5f;
            }
            z = ts_rule(ux * m, vx * m, t->w * m, t->h * m, width, units, &ss);
            if (z > gain)
                gain = z;
            if (ss < strip)
                strip = ss;
        }
        sum += gain * w;
        if (gain * w > best) {
            best = gain * w;
            o->strip = strip;
        }
    }
    if (!o->strip)
        return 0;
    o->l = lox < (float)sl + 1 ? sl : (int)lox - 1;
    o->r = hix + 2 > (float)sr ? sr : (int)hix + 2;
    e = (o->r - 1) / o->strip - o->l / o->strip;    /* dodatkowe pasy na wspólnej siatce ekranu */
    o->ns = sum - TS_COST * (float)e;
    if (o->ns < TS_COST) {
        o->strip = 0;
        return 0;
    }
    return 1;
}

/* Prawa granica pasa zaczynającego się w x (wyłącznie). */
static inline int ts_next(const struct ts_plan *o, int x)
{
    int e = x - x % o->strip + o->strip;
    return e > o->r ? o->r : e;
}

#endif
