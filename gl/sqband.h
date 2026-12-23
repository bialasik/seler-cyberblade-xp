/* Pasy nożyczek dla trójkąta światła (sqclip) przy buforze Z 24 bit (docs/42).
 * Nowe wierzchołki z obcinania zmieniają Z o najmniejszy krok, a test GL_EQUAL gubi wtedy piksele
 * własnej powierzchni. Dlatego układ dostaje niezmieniony trójkąt, a nożyczki zostawiają z niego
 * poziome pasy wokół obciętego wielokąta. Pasy są rozłączne: każdy piksel rysuje się raz.
 * Lewa, prawa i dolna krawędź nożyczek nie zmieniają Z, górna tak (GLBENCH E). Gdy góra musi
 * zostać, wychodzi jeden prostokąt sięgający do góry nożyczek stanu. */
#ifndef TGL_SQBAND_H
#define TGL_SQBAND_H

#include "alphaclip.h"
#include "zband.h"

#define SB_MAX  16
#define SB_COST 86.0f       /* dodatkowy pas w pikselach światła: 1200 ns (texstrip.h) / 14 ns */

static inline int px_floor(float x)
{
    return x >= 0 ? (int)x : -(int)(-x) - ((float)(int)x != x);
}

/* Bok kwadratu tekstury: tex_clip_plane wpisuje nowym punktom dokładne 0 albo r. Pozostałe krawędzie
 * to krawędzie trójkąta i układ obcina je sam, więc pasy muszą przybliżać tylko te nowe. */
static inline int sb_new_edge(const float *a, const float *c)
{
    return (a[4] == 0 && c[4] == 0) || (a[4] == a[3] && c[4] == c[3])
        || (a[5] == 0 && c[5] == 0) || (a[5] == a[3] && c[5] == c[3]);
}

/* Zakres x wypukłego wielokąta w wierszach y0…y1; 0 = nie ma go tam. */
static inline int sb_span(const float P[][SQ_N], int n, float y0, float y1, float *lo, float *hi)
{
    int i, any = 0;

    for (i = 0; i < n; i++) {
        const float *a = P[i], *c = P[i + 1 == n ? 0 : i + 1];
        float xa = a[0], xc = c[0], dy = c[1] - a[1];
        if ((a[1] < y0 && c[1] < y0) || (a[1] > y1 && c[1] > y1))
            continue;
        if (dy != 0) {
            float k = (c[0] - a[0]) / dy;
            if (a[1] < y0)
                xa += (y0 - a[1]) * k;
            else if (a[1] > y1)
                xa += (y1 - a[1]) * k;
            if (c[1] < y0)
                xc += (y0 - c[1]) * k;
            else if (c[1] > y1)
                xc += (y1 - c[1]) * k;
        }
        if (!any)
            *lo = *hi = xa;
        any = 1;
        *lo = xa < *lo ? xa : *lo;
        *lo = xc < *lo ? xc : *lo;
        *hi = xa > *hi ? xa : *hi;
        *hi = xc > *hi ? xc : *hi;
    }
    return any;
}

/* Pasy dla wielokąta P w nożyczkach s; all: wszystkie krawędzie traktować jak nowe, open: góra ma
 * zostać z s. Zwraca liczbę pasów, 0 = nic do rysowania, -1 = współrzędne poza zakresem.
 * Pas wysokości d zostawia obok nowej krawędzi trójkąt d·|dx/dy|/2 na wiersz, razem d/2·suma|dx|,
 * a pasów jest H/d. Suma kosztów jest najmniejsza przy d² = 2·SB_COST·H / suma|dx|. */
static inline int sb_plan(const float P[][SQ_N], int n, int all, int open, struct zb_rect s,
                          struct zb_rect *o)
{
    float lx = P[0][0], hx = lx, ly = P[0][1], hy = ly, dx = 0;
    int i, t, b, e, step, m = 0;

    for (i = 0; i < n; i++) {
        const float *a = P[i], *c = P[i + 1 == n ? 0 : i + 1];
        lx = a[0] < lx ? a[0] : lx;
        hx = a[0] > hx ? a[0] : hx;
        ly = a[1] < ly ? a[1] : ly;
        hy = a[1] > hy ? a[1] : hy;
        if (all || sb_new_edge(a, c))
            dx += alpha_abs(c[0] - a[0]);
    }
    if (!(lx > -4096.0f && hx < 4096.0f && ly > -4096.0f && hy < 4096.0f))
        return -1;
    /* Środki pikseli w liczbach całkowitych; zapas 1 px z każdej strony. */
    t = px_floor(ly) - 1;
    b = px_floor(hy) + 2;
    t = t > s.t ? t : s.t;
    b = b < s.b ? b : s.b;
    for (step = 8; step < b - t && !open; step += step >> 2)
        if (step * SB_MAX >= b - t && (float)(step * step) * dx >= 2 * SB_COST * (float)(b - t))
            break;
    for (; t < b; t = e) {
        float lo, hi;
        e = open || b - t < step + step / 2 ? b : t + step;
        if (!sb_span(P, n, (float)(t - 1), (float)e, &lo, &hi))
            continue;
        o[m].l = px_floor(lo) - 1;
        o[m].r = px_floor(hi) + 2;
        o[m].l = o[m].l > s.l ? o[m].l : s.l;
        o[m].r = o[m].r < s.r ? o[m].r : s.r;
        o[m].t = open ? s.t : t;
        o[m].b = e;
        m += o[m].l < o[m].r;
    }
    return m;
}
#endif
