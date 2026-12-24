/*
 * glide2x.dll: trójkąty, wielokąty, punkty, linie i obcinanie do okna. Za RetroGPU (MIT,
 * LICENSE.RetroGPU: glide/src/glide/draw.c, clip.c), rysowanie w cb.c.
 */
#include "g2.h"

FX_ENTRY(void) grDrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c) { g2_cb_tri(a, b, c); }

FX_ENTRY(void) grDrawPolygonVertexList(int n, const GrVertex v[])
{
    int i;

    for (i = 2; i < n; i++)
        g2_cb_tri(&v[0], &v[i - 1], &v[i]);
}

FX_ENTRY(void) grDrawPolygon(int n, const int il[], const GrVertex v[])
{
    int i;

    for (i = 2; i < n; i++)
        g2_cb_tri(&v[il[0]], &v[il[i - 1]], &v[il[i]]);
}

FX_ENTRY(void) grDrawPlanarPolygonVertexList(int n, const GrVertex v[]) { grDrawPolygonVertexList(n, v); }
FX_ENTRY(void) grDrawPlanarPolygon(int n, const int il[], const GrVertex v[]) { grDrawPolygon(n, il, v); }

/* Punkt i linia nie podlegają odrzucaniu według znaku pola. */
static void quad(const GrVertex q[4])
{
    BYTE cull = g2.s.cull;

    if (cull) {
        g2.s.cull = GR_CULL_DISABLE;
        G2_DIRTY();
    }
    g2_cb_tri(&q[0], &q[1], &q[2]);
    g2_cb_tri(&q[0], &q[2], &q[3]);
    if (cull) {
        g2.s.cull = cull;
        G2_DIRTY();
    }
}

static float flr(float v)
{
    int i = (int)v;

    return (float)(i > v ? i - 1 : i);
}

FX_ENTRY(void) grDrawPoint(const GrVertex *pt)
{
    GrVertex q[4];
    float x = flr(pt->x), y = flr(pt->y);
    int i;

    for (i = 0; i < 4; i++) {
        q[i] = *pt;
        q[i].x = x + (i == 1 || i == 2);
        q[i].y = y + (i >= 2);
    }
    quad(q);
}

FX_ENTRY(void) grDrawLine(const GrVertex *v1, const GrVertex *v2)
{
    GrVertex q[4];
    float dx = v2->x - v1->x, dy = v2->y - v1->y;
    int i;

    q[0] = q[3] = *v1;
    q[1] = q[2] = *v2;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    for (i = 0; i < 4; i++)
        if (dx >= dy)
            q[i].y += i < 2 ? -.5f : .5f;
        else
            q[i].x += i < 2 ? -.5f : .5f;
    quad(q);
}

/* Wygładzanie krawędzi: zwykłe odpowiedniki. */
FX_ENTRY(void) grAADrawPoint(const GrVertex *pt) { grDrawPoint(pt); }
FX_ENTRY(void) grAADrawLine(const GrVertex *a, const GrVertex *b) { grDrawLine(a, b); }
FX_ENTRY(void) grAADrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c, FxBool ab, FxBool bc, FxBool ca)
{
    (void)ab; (void)bc; (void)ca;
    g2_once(20, "draw: wygładzanie krawędzi pominięte");
    g2_cb_tri(a, b, c);
}
FX_ENTRY(void) grAADrawPolygon(const int n, const int il[], const GrVertex v[]) { grDrawPolygon(n, il, v); }
FX_ENTRY(void) grAADrawPolygonVertexList(const int n, const GrVertex v[]) { grDrawPolygonVertexList(n, v); }

/* ------------------------------------------------- obcinanie w procesorze */

static void lerp(GrVertex *o, const GrVertex *a, const GrVertex *b, float t)
{
    const float *fa = (const float *)a, *fb = (const float *)b;
    float *fo = (float *)o;
    unsigned i;

    for (i = 0; i < sizeof(GrVertex) / sizeof(float); i++)
        fo[i] = fa[i] + (fb[i] - fa[i]) * t;
}

static int clip_axis(GrVertex *out, const GrVertex *in, int n, int axis, float bound, int greater)
{
    int i, m = 0;

    for (i = 0; i < n; i++) {
        const GrVertex *a = &in[i], *b = &in[(i + 1) % n];
        float va = axis ? a->y : a->x, vb = axis ? b->y : b->x;
        int ina = greater ? va >= bound : va <= bound, inb = greater ? vb >= bound : vb <= bound;

        if (ina)
            out[m++] = *a;
        if (ina != inb)
            lerp(&out[m++], a, b, (bound - va) / (vb - va));
    }
    return m;
}

FX_ENTRY(void) guDrawPolygonVertexListWithClip(int n, const GrVertex v[])
{
    G2_BIG GrVertex p[72], q[72];

    if (n < 3)
        return;
    if (n > 64) {
        grDrawPolygonVertexList(n, v);
        return;
    }
    n = clip_axis(q, v, n, 0, g2.s.cx0, 1);
    n = clip_axis(p, q, n, 0, g2.s.cx1, 0);
    n = clip_axis(q, p, n, 1, g2.s.cy0, 1);
    n = clip_axis(p, q, n, 1, g2.s.cy1, 0);
    grDrawPolygonVertexList(n, p);
}

FX_ENTRY(void) guDrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    GrVertex v[3];

    v[0] = *a;
    v[1] = *b;
    v[2] = *c;
    guDrawPolygonVertexListWithClip(3, v);
}

FX_ENTRY(void) guAADrawTriangleWithClip(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    guDrawTriangleWithClip(a, b, c);
}
