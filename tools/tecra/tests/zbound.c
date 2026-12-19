/* Test gl/zbound.h: losowe Clear, trójkąty z zapisem Z (LEQUAL) i próby dowodu wobec
 * dokładnego bufora Z16 (środki pikseli, Z liniowe w ekranie, zaokrąglenie do najbliższej).
 * Dowód nie może się mylić; licznik pokazuje, jak często coś udowodniono.
 *   cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/zbound.c -o /tmp/zbound && /tmp/zbound */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../gl/zbound.h"

#define W 200
#define H 150
static unsigned short ref[H][W];
static float gr[H][W];          /* gradient (Z16/px) trójkąta, który zapisał piksel */
static struct zbound zb;
static unsigned seed = 12345;
static float frnd(float lo, float hi)
{
    seed = seed * 1103515245u + 12345u;
    return lo + (hi - lo) * (float)((seed >> 8) & 0xFFFF) / 65535.0f;
}

static float grad16(const float *a, const float *b, const float *c)
{
    float A, B, g = 0;
    if (!zb_plane(a, b, c, &A, &B, &g)) return 1e9f;
    return g;
}

/* Wartość Z16 trójkąta w środku piksela (x, y) albo -1 poza trójkątem. */
static int zat(const float *a, const float *b, const float *c, int x, int y)
{
    double cc = (double)(a[0]-c[0])*(b[1]-c[1]) - (double)(a[1]-c[1])*(b[0]-c[0]);
    double u, v, w, z;
    if (cc == 0) return -1;
    u = ((x-c[0])*(double)(b[1]-c[1]) - (y-c[1])*(double)(b[0]-c[0])) / cc;
    v = ((y-c[1])*(double)(a[0]-c[0]) - (x-c[0])*(double)(a[1]-c[1])) / cc;
    w = 1 - u - v;
    if (u < 0 || v < 0 || w < 0) return -1;
    z = (u*a[2] + v*b[2] + w*c[2]) * 65535 + 0.5;
    return z < 0 ? 0 : z > 65535 ? 65535 : (int)z;
}

static void tri(float *a, float *b, float *c, float zlo, float zhi, float size)
{
    float cx = frnd(-20, W + 20), cy = frnd(-20, H + 20);
    float *v[3] = { a, b, c };
    int i;
    for (i = 0; i < 3; i++) {
        v[i][0] = cx + frnd(-size, size);
        v[i][1] = cy + frnd(-size, size);
        v[i][2] = frnd(zlo, zhi);
    }
    if (frnd(0, 1) < 0.3f) {
        /* cienki trójkąt: trzeci wierzchołek blisko odcinka a-b (duże gradienty Z) */
        float t = frnd(0, 1), e = frnd(-1.5f, 1.5f);
        c[0] = a[0] + (b[0] - a[0]) * t + e;
        c[1] = a[1] + (b[1] - a[1]) * t - e;
    }
}

int main(void)
{
    struct zb_rect s = { 0, 0, W, H };
    long proofs = 0, tries = 0, pproofs = 0;
    int it, x, y;

    zb_reset(&zb, &zb, W, H, 0);
    for (it = 0; it < 400000; it++) {
        float a[3], b[3], c[3];
        int r = (int)frnd(0, 100);
        if (it % 5000 == 0 || r == 0) {
            int cx = (int)frnd(-10, W), cy = (int)frnd(-10, H);
            int cw = it % 5000 == 0 ? W + 20 : (int)frnd(1, 80), ch = it % 5000 == 0 ? H + 20 : (int)frnd(1, 80);
            unsigned z = (unsigned)frnd(30000, 65535);
            if (it % 5000 == 0) cx = cy = -10;
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++)
                    if (x >= cx && x < cx + cw && y >= cy && y < cy + ch) {
                        ref[y][x] = (unsigned short)z;
                        gr[y][x] = 0;
                    }
            zb_clear(&zb, cx, cy, cw, ch, z);
        } else if (r < 60) {
            /* zapis LEQUAL */
            float g;
            tri(a, b, c, 0.3f, 1.0f, frnd(1, 60));
            g = grad16(a, b, c);
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++) {
                    int z = zat(a, b, c, x, y);
                    if (z >= 0 && z <= ref[y][x]) {
                        ref[y][x] = (unsigned short)z;
                        gr[y][x] = g > 1e6f ? 1e6f : g;
                    }
                }
            zb_write_tri(&zb, a, b, c, &s, 1);
        } else {
            int strict = r & 1, plane = (r >> 1) & 1, ok, okv;
            float gw;
            tri(a, b, c, 0.0f, 0.9f, frnd(1, 80));
            gw = grad16(a, b, c);
            tries++;
            ok = zb_proves(&zb, a, b, c, &s, strict, plane);
            okv = zb_proves(&zb, a, b, c, &s, strict, 0);
            assert(!okv || ok || !plane);   /* płaszczyzna nie gorsza od samych wierzchołków */
            if (!ok) continue;
            proofs++;
            pproofs += plane;
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++) {
                    int z = zat(a, b, c, x, y);
                    if (z < 0) continue;
                    if (strict ? z >= ref[y][x] : z > ref[y][x]) {
                        printf("błąd: it %d piksel %d,%d z %d bufor %d\n", it, x, y, z, ref[y][x]);
                        return 1;
                    }
                    /* zapas: dowód musi przetrwać błąd układu z GLBENCH q z czterokrotnym
                     * marginesem (2 + G/1024 po każdej stronie; G >= 262144: dowolny) */
                    if (!(z + 2 + (int)(gw / 1024) + (int)(gr[y][x] < 262144 ? gr[y][x] / 1024 : 65535)
                          < ref[y][x] + !strict)) {
                        printf("zapas: it %d piksel %d,%d z %d bufor %d gw %.0f gr %.0f lo %u strict %d\n", it, x, y, z,
                               ref[y][x], gw, gr[y][x], zb.lo[y >> ZB_SHIFT][x >> ZB_SHIFT], strict);
                        return 1;
                    }
                }
        }
    }
    printf("prób %ld, dowodów %ld (z płaszczyzną %ld)\n", tries, proofs, pproofs);
    assert(proofs > tries / 200);
    return 0;
}
