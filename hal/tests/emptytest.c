/* Test hal/empty.c na Macu (make -C hal test): losowe strumienie DrawPrimitives2 z małymi trójkątami, wąskimi paskami, trójkątami
 * poza celem i wierzchołkami tuż przy środkach pikseli. Osobny, prosty interpreter rozkłada strumień przed i po. Sprawdza, że:
 * usunięte trójkąty naprawdę niczego nie zakrywają (ich prostokąt, powiększony o 1/256 piksela, nie zawiera środka żadnego piksela
 * celu; liczone w double); wszystkie inne polecenia, trójkąty i ich kolejność są te same co do bajtu; po zmianie stanu, przy której
 * filtr ma nic nie robić, nic nie znika; oczywiście puste trójkąty znikają; przesunięcia dla dwErrorOffset wskazują te same
 * polecenia. AddressSanitizer pilnuje odczytu i zapisu poza buforami. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "empty.h"

#define DIE(...) do { printf("BŁĄD (ziarno %u): ", g_seed); printf(__VA_ARGS__); puts(""); exit(1); } while (0)
#define MAXV 20000

static unsigned g_seed;
static uint32_t g_rnd, g_stride, g_nv, g_w, g_h;
static uint8_t *g_vtx;
static unsigned long long g_total, g_gone, g_margin, g_calls[2], g_offs;

static uint32_t rnd(uint32_t n) { g_rnd = g_rnd * 1103515245u + 12345u; return (g_rnd >> 12) % n; }
static double frnd(double a, double b) { return a + (b - a) * rnd(100000) / 99999.0; }
static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v); w16(p + 2, v >> 16); }
static float at(uint32_t i, int c) { float x; memcpy(&x, g_vtx + i * g_stride + c * 4, 4); return x; }

static float nudge(double n)
{
    static const double d[] = { 0, 1e-6, -1e-6, 1 / 512., -1 / 512., 1 / 256., -1 / 256., 1 / 129., 1 / 127., -1 / 129., -1 / 127., 1 / 64., -1 / 64., 0.5, 0.3 };
    float x = (float)(n + d[rnd(sizeof d / sizeof *d)]);
    if (!rnd(12)) x = nextafterf((float)n, rnd(2) ? 1e9f : -1e9f);
    if (!rnd(20) && n == 0) x = -0.0f;
    return x;
}

/* Wierzchołki trójkami: duże, małe, wąskie, poza celem, przy środkach pikseli. */
static void vertices(void)
{
    uint32_t i, j;

    for (i = 0; i < g_nv; i += 3) {
        uint32_t k = rnd(8);
        double cx = frnd(-40, g_w + 40), cy = frnd(-40, g_h + 40), s = k == 0 ? 300 : k < 4 ? 0.7 : 4;
        double ex = k == 5 ? 0.4 : s, ey = k == 6 ? 0.4 : s;
        if (k == 7) { cx = rnd(2) ? frnd(-2000, -5) : frnd(g_w + 5, 2040); }
        for (j = i; j < i + 3 && j < g_nv; j++) {
            float x[2] = { (float)(cx + frnd(-ex, ex)), (float)(cy + frnd(-ey, ey)) };
            if (!rnd(6)) x[0] = nudge(rnd(3) ? floor(cx) : rnd(3) == 0 ? 0 : rnd(2) ? g_w : g_w - 1);
            if (!rnd(6)) x[1] = nudge(rnd(3) ? floor(cy) : rnd(3) == 0 ? 0 : rnd(2) ? g_h : g_h - 1);
            if (!rnd(200)) x[0] = rnd(2) ? 2048 : -2048;
            for (int c = 0; c < 2; c++) x[c] = x[c] > 2048 ? 2048 : x[c] < -2048 ? -2048 : x[c];
            memset(g_vtx + j * g_stride, (int)rnd(256), g_stride);
            memcpy(g_vtx + j * g_stride, x, 8);
        }
    }
}

static int covers(double lo, double hi, double m, uint32_t end)     /* czy [lo - m, hi + m] ma liczbę całkowitą z 0..end-1 */
{
    double a = ceil(lo - m), b = floor(hi + m);
    if (a < 0) a = 0;
    if (b > end - 1.0) b = end - 1.0;
    return a <= b;
}

static int maybe(const uint32_t *k, double m)
{
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 3; i++) {
        float x = at(k[i], 0), y = at(k[i], 1);
        x0 = fminf(x0, x), x1 = fmaxf(x1, x), y0 = fminf(y0, y), y1 = fmaxf(y1, y);
    }
    return covers(x0, x1, m, g_w) && covers(y0, y1, m, g_h);
}

/* Bez wątpienia pusty i do znalezienia przez sito: w jednej osi wszystko przed celem, za nim albo wyraźnie między dwoma środkami
 * pikseli od 1 w górę. */
static int surely(const uint32_t *k)
{
    for (int c = 0; c < 2; c++) {
        double end = c ? g_h : g_w, m = 1 / 64.0;
        int before = 1, after = 1, between = 1, i;
        for (i = 0; i < 3; i++) {
            double x = at(k[i], c), f = floor(x);
            before &= x < -m;
            after &= x >= end;
            between &= f >= 1 && f == floor(at(k[0], c)) && x - f > m && x - f < 1 - m && x < end;
        }
        if (before || after || between) return 1;
    }
    return 0;
}

static uint32_t csize(const uint8_t *s, uint32_t o)
{
    const uint8_t *p = s + o;
    uint32_t n = r16(p + 2), a;
#define UP(x) ((uint32_t)((((uintptr_t)(s + (x)) + 3) & ~(uintptr_t)3) - (uintptr_t)s))
    switch (p[0]) {
    case 3: case 8: case 25: return 4 + 8 * n;
    case 26: return 6 + 6 * n;
    case 18: case 19: return 6;
    case 20: return 10 + 2 * n;
    case 27: return 6 + 4 * n;
    case 31: return 12 + 4 * r16(p + 10);
    case 23: a = UP(o + 8); return UP(a + (n + 2) * g_stride) - o;
    case 38: return 4 + 36 * n;
    case 39: return 4 + 12 * n;
    case 41: return 4 + 8 * n;
    }
    DIE("interpreter: polecenie %u", p[0]);
}

static uint8_t g_in[1 << 19], g_out[1 << 19];

static uint32_t build(uint8_t *s)
{
    uint32_t o = 0, cmds = 1 + rnd(24), i, n, k;

    while (cmds--) {
        uint8_t *p = s + o;
        static const uint8_t ops[] = { 26, 26, 26, 26, 26, 3, 3, 8, 8, 25, 18, 19, 20, 27, 31, 23, 38, 39, 41 };
        p[0] = ops[rnd(rnd(3) ? 11 : sizeof ops)];
        p[1] = 0;
        n = rnd(5) ? rnd(12) : rnd(200);
        if (p[0] == 39 || p[0] == 41 || p[0] == 38) n = 1;
        if (p[0] == 31 && n == 0) n = 1;
        w16(p + 2, n);
        for (i = 4; i < 16 + (n + 2) * 64; i++) p[i] = (uint8_t)rnd(256);
        switch (p[0]) {
        case 26:
            w16(p + 4, k = rnd(4) ? 0 : rnd(g_nv + 3));
            for (i = 0; i < n; i++) {
                uint32_t t = rnd(g_nv / 3 + 1) * 3;
                for (int j = 0; j < 3; j++) {
                    uint32_t v = rnd(12) ? t + (uint32_t)j : rnd(g_nv);
                    w16(p + 6 + i * 6 + j * 2, v >= k ? v - k : v);
                }
            }
            break;
        case 3:
            for (i = 0; i < n * 3; i++) w16(p + 4 + i / 3 * 8 + i % 3 * 2, rnd(12) ? (i ? r16(p + 4 + i / 3 * 8) / 3 * 3 + i % 3 : 0) : rnd(g_nv));
            for (i = 0; i < n; i++) { uint32_t t = rnd(g_nv / 3 + 1) * 3; for (int j = 0; j < 3; j++) if (rnd(12)) w16(p + 4 + i * 8 + j * 2, t + (uint32_t)j); }
            break;
        case 8:
            for (i = 0; i < n; i++) {
                static const uint8_t id[] = { 7, 14, 27, 19, 20, 9 };
                w32(p + 4 + i * 8, id[rnd(6)]);
                w32(p + 8 + i * 8, rnd(4));
                if (!rnd(60)) { static const uint8_t b[] = { 8, 40, 2 }; w32(p + 4 + i * 8, b[rnd(3)]); w32(p + 8 + i * 8, rnd(4)); }
            }
            break;
        case 31: w16(p + 10, n); break;
        }
        o += csize(s, o);
    }
    return o;
}

/* Indeksy trójkąta i z listy. 0: poza tablicą. */
static int tri(const uint8_t *p, uint32_t i, uint32_t *k)
{
    int ok = 1;
    for (int j = 0; j < 3; j++) {
        k[j] = p[0] == 3 ? r16(p + 4 + i * 8 + j * 2) : r16(p + 4) + r16(p + 6 + i * 6 + j * 2);
        ok &= k[j] < g_nv;
    }
    return ok;
}

static void compare(const uint8_t *a, uint32_t la, const uint8_t *b, uint32_t lb, int solid, const DP2IN *in, const EMPTYIN *e, const DP2WALK *w)
{
    uint32_t oa = 0, ob = 0, src;
    static uint8_t tmp[1 << 19];

    while (oa < la) {
        const uint8_t *p = a + oa, *q = b + ob;
        uint32_t sa = csize(a, oa), n = r16(p + 2), head = p[0] == 3 ? 4 : 6, step = p[0] == 3 ? 8 : 6, i, j, k[3];

        if (p[0] != 3 && p[0] != 26) {
            if (ob + sa > lb || memcmp(p, q, sa)) DIE("polecenie %u przy %u zmienione", p[0], oa);
            if (p[0] == 8)
                for (i = 0; i < n; i++) {
                    uint32_t id = r32(p + 4 + i * 8), v = r32(p + 8 + i * 8);
                    if ((id == 8 && v != 3) || ((id == 40 || id == 2) && v)) solid = 0;
                }
            if (p[0] == 39 || p[0] == 41) solid = 0;
            if ((src = empty_src_offset(in, e, w, tmp + 1, sizeof tmp - 1, ob)) != oa) DIE("przesunięcie %u -> %u zamiast %u", ob, src, oa);
            if (sa > 1 && (src = empty_src_offset(in, e, w, tmp, sizeof tmp, ob + sa - 1)) != oa + sa - 1) DIE("przesunięcie końca");
            g_offs++;
            oa += sa, ob += sa;
            continue;
        }
        {
            uint32_t left = ob + head <= lb && q[0] == p[0] && !memcmp(p + 4, q + 4, head - 4) ? r16(q + 2) : 0;
            /* Zostaje podciąg trójkątów. Takie same mogą stać obok siebie, więc śledzimy wszystkie możliwe dopasowania:
             * can[j] = pierwsze i trójkątów gry mogło dać j zostawionych. */
            static uint8_t can[300];
            memset(can, 0, sizeof can);
            can[0] = 1;
            for (i = 0; i < n; i++) {
                int ok = tri(p, i, k), must = !solid || n < EMPTY_MINTRIS || !ok || maybe(k, 1 / 256.0), go = !must && surely(k), any = 0;
                for (j = i + 1; j <= i + 1; j--) {          /* do zera włącznie */
                    can[j] = (uint8_t)((!must && can[j]) || (!go && j && can[j - 1] && j <= left
                                                             && !memcmp(p + head + i * step, q + head + (j - 1) * step, step)));
                    any |= can[j];
                }
                if (!any) DIE("trójkąt %u z %u w poleceniu %u przy %u: %s", i, n, p[0], oa, must ? "zniknął" : go ? "pusty, a został" : "inny");
                g_margin += !must && !go;
            }
            if (left > n || !can[left]) {
                if (!can[0]) DIE("zostało %u trójkątów z %u, polecenie %u przy %u", left, n, p[0], oa);
                left = 0;           /* zniknęło całe polecenie, a q to już następne */
            }
            g_total += n;
            g_gone += n - left;
            if (left || !n) {
                if ((src = empty_src_offset(in, e, w, tmp, sizeof tmp, ob)) != oa) DIE("przesunięcie listy %u -> %u zamiast %u", ob, src, oa);
                ob += head + left * step;
            }
            oa += sa;
        }
    }
    if (ob != lb) DIE("nowy strumień ma %u zamiast %u bajtów", lb, ob);
}

int main(int argc, char **argv)
{
    unsigned first = argc > 1 ? (unsigned)atoi(argv[1]) : 1, count = argc > 2 ? (unsigned)atoi(argv[2]) : 20000;

    for (g_seed = first; g_seed < first + count; g_seed++) {
        DP2IN in = { 0 };
        DP2WALK w;
        EMPTYIN e;
        EMPTYOUT out;
        uint32_t len, oi;
        uint8_t *s, *copy;
        int r, solid;

        g_rnd = g_seed * 2654435761u;
        g_stride = 16 + 4 * rnd(9);
        g_nv = !rnd(200) ? MAXV : 3 + rnd(rnd(3) ? 300 : 60);
        g_w = rnd(3) ? 640 : 1 + rnd(2047);
        g_h = rnd(3) ? 480 : 1 + rnd(2047);
        g_vtx = malloc(g_nv * g_stride);
        vertices();
        s = g_in + rnd(4);
        len = build(s);
        copy = malloc(len + 4);     /* ten sam adres modulo 4, a za końcem czerwona strefa */
        copy += (uintptr_t)(s - copy) & 3;
        memcpy(copy, s, len);
        in.cmd = copy, in.len = len, in.vtx = g_vtx, in.nvtx = g_nv, in.stride = g_stride;
        e.w = g_w, e.h = g_h, e.solid = solid = rnd(10) != 0;
        if (!dp2_walk(copy, len, g_stride, &w)) DIE("dp2_walk");
        oi = rnd(4);
        r = empty_drop(&in, &e, &w, g_out + oi, rnd(30) ? sizeof g_out - 8 : rnd(len + 8), &out);
        if (memcmp(copy, s, len)) DIE("zmieniony strumień gry");
        g_calls[r == DP2_CHANGED]++;
        if (r == DP2_CHANGED) {
            if (((uintptr_t)out.cmd ^ (uintptr_t)copy) & 3) DIE("wyrównanie");
            if (out.len >= len || !out.tris) DIE("zmiana bez skrócenia");
            compare(copy, len, out.cmd, out.len, solid, &in, &e, &w);
        } else if (r != DP2_SAME && r != DP2_FULL) DIE("wynik %d", r);
        free(copy - ((uintptr_t)copy & 15));
        free(g_vtx);
    }
    printf("empty: strumieni %u, zmienionych %llu, trójkątów %llu, usuniętych %llu, na marginesie %llu, przesunięć %llu\n",
           count, g_calls[1], g_total, g_gone, g_margin, g_offs);
    return g_calls[1] && g_gone ? 0 : 1;
}
