/* Z16 bez zapisu. Pasy rozłączne, w kolejności od góry, bez zmiany wierzchołków.
 * Zwracamy 0, gdy należy wyemitować zwykły trójkąt z testem Z. */
#ifndef TGL_ZBAND_H
#define TGL_ZBAND_H
#include "zbound.h"

struct zb_band { int end, skip; };

/* Jeden dolny kres z wierzchołków dla małych obrysów. Dla dużych dokładamy
 * płaszczyznę w jednostkach Z16 z 8 bitami ułamkowymi. Minimum liczymy na
 * całym kafelku. Kroki zaokrąglamy w dół, żeby nie zawyżyć dolnej granicy.
 * Przy |x|,|y| < 4096, G < 512 i boku bufora <= 2048 nawet ekstrapolacja
 * o 6144 px mieści się w int32. Poza zakresem pozostaje minimum wierzchołków. */
static inline void zb_band_write(struct zbound *z, const float *a, const float *b,
                                 const float *c, const struct zb_rect *s)
{
    int x0, y0, x1, y1, x, y, base = 0, dx = 0, dy = 0;
    float A, B, g, low = a[2];
    unsigned floor = 0;
    if (!zb_box(z, a, b, c, s, &x0, &y0, &x1, &y1)) return;
    x0 >>= ZB_SHIFT; y0 >>= ZB_SHIFT;
    x1 = (x1-1) >> ZB_SHIFT; y1 = (y1-1) >> ZB_SHIFT;
    if (zb_plane(a, b, c, &A, &B, &g) && g < ZB_GWRITE) {
        int slack = zb_slack(g);
        if (b[2] < low) low = b[2];
        if (c[2] < low) low = c[2];
        floor = zb_floor16(low, slack);
        if (g < 512 && (x1-x0 >= 4 || y1-y0 >= 4) && c[2] >= 0 && c[2] <= 1) {
            int px = x0 * ZB_TILE + (A < 0 ? ZB_TILE-1 : 0);
            int py = y0 * ZB_TILE + (B < 0 ? ZB_TILE-1 : 0);
            double m = c[2] + A * (px - (double)c[0]) + B * (py - (double)c[1]);
            base = (int)((m * 65535 - slack - 2) * 256);
            dx = (int)(A * (65535.0 * ZB_TILE * 256)) - 1;
            dy = (int)(B * (65535.0 * ZB_TILE * 256)) - 1;
        }
    }
    for (y = y0; y <= y1; y++, base += dy) {
        int m = base;
        for (x = x0; x <= x1; x++, m += dx) {
            unsigned v = m > 0 && (unsigned)(m >> 8) > floor ? (unsigned)(m >> 8) : floor;
            if (v < z->lo[y][x]) z->lo[y][x] = (unsigned short)v;
        }
    }
}

/* Rzut części trójkąta w pasie na X. Do każdej krawędzi wchodzącej w pas
 * wystarczą końce po przycięciu do Y. Zapas 2 px dla obu osi. */
static inline int zb_bands(const struct zbound *z, const float *a, const float *b,
                           const float *c, struct zb_rect s, int strict, struct zb_band *out)
{
    const float *v[4] = { a, b, c, a };
    struct edge { const float *p, *q; float slope; } e[3];
    float A, B, g, high = a[2];
    unsigned need;
    int i, x0, y0, x1, y1, y, n = 0, any = 0;
    if (s.l < 0 || s.t < 0 || s.r > (int)z->w || s.b > (int)z->h ||
        !zb_plane(a, b, c, &A, &B, &g) || g > ZB_GMAX ||
        !zb_box(z, a, b, c, &s, &x0, &y0, &x1, &y1))
        return 0;
    for (i = 0; i < 3; i++) {
        const float *p = v[i], *q = v[i+1];
        if (!(p[2] >= 0 && p[2] <= 1)) return 0;
        if (p[2] > high) high = p[2];
        if (p[1] > q[1]) { p = v[i+1]; q = v[i]; }
        e[i].p = p;
        e[i].q = q;
        e[i].slope = q[1] - p[1] > 1 ? (q[0] - p[0]) / (q[1] - p[1]) : 0;
    }
    need = zb_ceil16(high, zb_slack(g)) + strict;
    if (need > 65535) return 0;
    for (y = y0; y < y1;) {
        int row = y >> ZB_SHIFT, end = (row+1) << ZB_SHIFT;
        int left, right, x, pass = 1;
        float lo = 4096, hi = -4096;
        if (end > y1) end = y1;
        for (i = 0; i < 3; i++) {
            const float *p = e[i].p, *q = e[i].q;
            float l = p[0], r = q[0];
            if (q[1] < y-2 || p[1] > end+1) continue;
            if (q[1] - p[1] > 1) {
                if (p[1] < y-2) l = p[0] + (y-2 - p[1])*e[i].slope;
                if (q[1] > end+1) r = q[0] + (end+1 - q[1])*e[i].slope;
            }
            if (l < lo) lo = l;
            if (r < lo) lo = r;
            if (l > hi) hi = l;
            if (r > hi) hi = r;
        }
        left = (int)lo - 2;
        right = (int)hi + 3;
        if (left < x0) left = x0;
        if (right > x1) right = x1;
        if (left >= right) return 0;
        for (x = left >> ZB_SHIFT; x <= (right-1) >> ZB_SHIFT; x++)
            if (need > z->lo[row][x]) { pass = 0; break; }
        any |= pass;
        if (!n || out[n-1].skip != pass) out[n++].skip = pass;
        out[n-1].end = end;
        y = end;
    }
    /* Pierwszy i ostatni pas sięgają oryginalnych nożyczek. */
    if (!any) return 0;
    out[n-1].end = s.b;
    return n;
}
#endif
