/* Test gl/texstrip.h (docs/41): pasy rozłączne i bez luk, brak zysku tam, gdzie go nie ma,
 * wybór poziomu mipmap, a z plikami TEXCACHE g i h także czas reguły wobec pomiarów.
 *   cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/texstrip.c -lm -o /tmp/ts && /tmp/ts [TEXG.TXT TEXH.TXT TEXI.TXT] */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../gl/texstrip.h"

static unsigned seed = 7;
static float rnd(float lo, float hi)
{
    seed = seed * 1103515245u + 12345u;
    return lo + (hi - lo) * (float)((seed >> 8) & 0xFFFF) / 65535.0f;
}

/* Prostokąt [0, w) x [0, 768) z teksturą obróconą o kąt, jak w TEXCACHE. */
static void quad(float v[4][9], float w, float deg, float scale, float side)
{
    static const int cx[4] = { 0, 1, 1, 0 }, cy[4] = { 0, 0, 1, 1 };
    float c = cosf(deg * 0.017453293f), s = sinf(deg * 0.017453293f);
    int i;
    for (i = 0; i < 4; i++) {
        float x = (float)cx[i] * w, y = (float)cy[i] * 768;
        v[i][0] = x; v[i][1] = y; v[i][2] = .5f; v[i][3] = 1; v[i][4] = 0;
        v[i][5] = (x * c - y * s) * scale / side; v[i][6] = (x * s + y * c) * scale / side;
        v[i][7] = x * scale * .1f / 128; v[i][8] = y * scale * .1f / 128;
    }
}

static float cross(const float *a, const float *b, const float *c)
{
    return (a[0] - c[0]) * (b[1] - c[1]) - (a[1] - c[1]) * (b[0] - c[0]);
}

static int plan(float v[4][9], int units, float side, struct ts_plan *o)
{
    struct ts_unit u[2] = { { side, side, 0, 1, 1 }, { 128, 128, 0, 1, 1 } };
    return ts_eval(u, units, v[0], v[1], v[2], 5, cross(v[0], v[1], v[2]), 0, 0, 1024, 768, o);
}

static int quickq(float v[4][9], int units, float side)
{
    struct ts_unit u[2] = { { side, side, 0, 1, 1 }, { 128, 128, 0, 1, 1 } };
    return ts_quick(u, units, v[0], v[1], v[2], 5, cross(v[0], v[1], v[2]), 0, 1024);
}

static struct row { int d, sc, s, u, w, b, m; float ns; } R[1600];
static int nr;

static void load(const char *fn)
{
    char l[256];
    FILE *f = fopen(fn, "r");
    struct row r;
    float us, px;
    assert(f);
    while (fgets(l, sizeof l, f)) {
        char *q = strstr(l, "/100");        /* TEXCACHE i: skala w setnych, tu jako ujemna */
        if (q) {
            memmove(q, q + 4, strlen(q + 4) + 1);
            for (q = l; *q != ';'; q++)
                ;
            memmove(q + 2, q + 1, strlen(q + 1) + 1);
            q[1] = '-';
        }
        if (sscanf(l, "%d;%d;%d;%d;%d;%d;%d;%f;%f", &r.d, &r.sc, &r.s, &r.u, &r.w, &r.b, &r.m, &us, &px) == 9) {
            r.ns = us * 1000 / px;
            assert(nr < 1600);
            R[nr++] = r;
        }
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    struct ts_plan o;
    float v[4][9];
    int i, j, n = 0, hits = 0, quick = 0, lost = 0;
    double all_ns = 0, lost_ns = 0;

    for (i = 0; i < 200000; i++) {
        struct ts_unit u[2];
        float t[3][9], cc;
        int k, x, l = (int)rnd(0, 300), r = l + 1 + (int)rnd(0, 1300), top = (int)rnd(0, 300), b = top + 1 + (int)rnd(0, 900);
        for (k = 0; k < 3; k++) {
            for (j = 0; j < 9; j++)
                t[k][j] = rnd(-8, 8);
            t[k][0] = rnd(-2048, 2047); t[k][1] = rnd(-2048, 2047); t[k][3] = rnd(.001f, 2);
        }
        for (k = 0; k < 2; k++) {
            u[k].w = (float)(1 << (int)rnd(0, 10.9f)); u[k].h = (float)(1 << (int)rnd(0, 10.9f));
            u[k].mip = (int)rnd(0, 2.9f); u[k].nlev = 1 + (int)rnd(0, 9.9f); u[k].k4 = ts_pow4(rnd(-3, 3));
        }
        cc = cross(t[0], t[1], t[2]);
        if (cc == 0)
            continue;
        k = ts_eval(u, 1 + (i & 1), t[0], t[1], t[2], 5, cc, l, top, r, b, &o);
        assert(o.area >= 0 && o.area <= (float)(r - l) * (float)(b - top) * 1.001f + 1);
        assert(o.area <= fabsf(cc) * .5f * 1.001f + 1);
        j = ts_quick(u, 1 + (i & 1), t[0], t[1], t[2], 5, cc, l, r);
        quick += !j;
        if (k) {
            all_ns += o.ns;
            if (!j) {
                lost++;
                lost_ns += o.ns;
            }
        }
        if (!k) {
            assert(!o.strip);
            continue;
        }
        hits++;
        assert(o.strip >= 16 && o.strip <= 64 && o.l >= l && o.r <= r && o.l < o.r);
        /* Zakres obejmuje całą widoczną część trójkąta (wierzchołki w nożyczkach). */
        for (j = 0; j < 3; j++)
            if (t[j][0] >= (float)l && t[j][0] < (float)r && t[j][1] >= (float)top && t[j][1] < (float)b)
                assert(t[j][0] >= (float)o.l && t[j][0] <= (float)o.r);
        for (x = o.l, n = 0; x < o.r; x = ts_next(&o, x), n++)
            assert(ts_next(&o, x) > x && ts_next(&o, x) - x <= o.strip);
        assert(x == o.r && n <= 1 + (o.r - o.l) / o.strip + 1);
    }
    assert(ts_large(TS_MINCC, TS_LARGE2) && ts_large(-TS_MINCC, TS_LARGE2) && !ts_large(8191.99f, TS_LARGE2) && !ts_large(0, TS_LARGE2));
    assert(ts_large(65536, TS_LARGE1) && !ts_large(-65535.9f, TS_LARGE1) && !ts_large(1e30f, TS_NEVER));
    for (i = 0; i < 4000; i++) {            /* ts_fits nie może odrzucić nic, co przyjęłaby reguła */
        int a = i % 12, b = i / 12 % 12, m = i / 144 % 3, st;
        float w = (float)(1 << a), h = (float)(1 << b);
        if (ts_fits(a, b, 1 + (i & 1)))
            assert(ts_rule(.3f * m, 1, w, h, 1024, 1 + (i & 1), &st) < 0);
    }
    for (i = -40; i < 40; i++)
        assert(fabsf(ts_pow4((float)i * .11f) / powf(4, (float)i * .11f) - 1) < .006f);
    quad(v, 1024, 0, 1, 256);   assert(!plan(v, 1, 256, &o) && !plan(v, 2, 256, &o));
    quad(v, 1024, 90, 1, 256);  assert(plan(v, 1, 256, &o) && o.strip == 64 && plan(v, 2, 256, &o) && o.strip == 64);
    quad(v, 1024, 45, 1, 256);  assert(plan(v, 2, 256, &o) && o.strip == 48);
    quad(v, 1024, 90, 1, 32);   assert(!plan(v, 1, 32, &o));
    quad(v, 1024, 90, 1, 128);  assert(!plan(v, 1, 128, &o) && plan(v, 2, 128, &o));
    quad(v, 80, 90, 1, 256);    assert(!plan(v, 1, 256, &o));
    printf("losowe: %d podzielonych z 200000, pasy bez luk; test wstepny odrzuca %d, w tym %d z zyskiem (%.2f%% zysku)\n",
           hits, quick, lost, 100 * lost_ns / all_ns);
    assert(lost_ns < .02 * all_ns);

    for (i = 1; i < argc; i++)
        load(argv[i]);
    if (nr) {
        double t0 = 0, t1 = 0, tb = 0, rel = 0;
        int cases = 0, worse = 0;
        for (i = 0; i < nr; i++) {
            const struct row *z = &R[i], *use = z;
            float best = z->ns;
            if (z->s)
                continue;
            quad(v, (float)z->w, (float)z->d / 10, z->sc < 0 ? (float)-z->sc / 100 : z->sc == 14 ? 1.4f : (float)z->sc / 10, (float)z->b);
            if (plan(v, z->u, (float)z->b, &o))
                assert(quickq(v, z->u, (float)z->b));
            for (j = 0; j < nr; j++) {
                const struct row *y = &R[j];
                if (y->d != z->d || y->sc != z->sc || y->u != z->u || y->w != z->w || y->b != z->b || y->m != z->m)
                    continue;
                best = y->ns < best ? y->ns : best;
                if (o.strip && y->s && (use == z || abs(y->s - o.strip) < abs(use->s - o.strip)))
                    use = y;
            }
            cases++;
            t0 += z->ns; t1 += use->ns; tb += best;
            if (use != z)
                rel += o.ns / o.area - (z->ns - use->ns);
            if (use->ns > z->ns + .5f) {
                worse++;
                printf("gorzej: kat %.1f skala %d jedn %d szer %d bok %d: %.1f -> %.1f\n", z->d / 10., z->sc, z->u, z->w, z->b, z->ns, use->ns);
            }
        }
        printf("%d przypadkow, ns/px: bez pasow %.2f, regula %.2f, najlepiej %.2f; przewidywanie - pomiar srednio %.2f; gorzej %d\n",
               cases, t0 / cases, t1 / cases, tb / cases, rel / cases, worse);
        assert(worse <= 1);
    }
    puts("OK");
    return 0;
}
