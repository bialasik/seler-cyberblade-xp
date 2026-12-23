/* Pasy nożyczek świateł (gl/sqband.h): losowe trójkąty z perspektywą i światłem.
 * Sprawdza, że pasy są rozłączne, leżą w nożyczkach i obejmują każdy piksel trójkąta z s i t w [0, 1],
 * oraz porównuje koszt (piksele i pasy) z obcięciem geometrycznym i z jednym prostokątem.
 *   cc -O2 -Wall -o sqband sqband.c -lm && ./sqband */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../gl/sqband.h"

#define W 640
#define H 480

static float rf(float a, float b) { return a + (b - a) * (float)rand() / (float)RAND_MAX; }

static unsigned char hit[H][W];

static int run(int open)
{
    double exact = 0, whole = 0, one = 0, bands = 0, parts = 0;
    int it, tested = 0, multi = 0, bad = 0;

    srand(7);
    for (it = 0; it < 30000; it++) {
        float v[3][7], P[2][SQ_MAXV][SQ_N];
        const float *orig[2][SQ_MAXV];
        struct zb_rect s = { 0, 0, W, H }, box[SB_MAX], b1;
        float cs = rf(-40, 40), ct = rf(5, 120), r = rf(4, 40), cc;
        int i, k, n = 3, cur = 0, m, x, y, t, out[3];

        if (it % 3 == 0) {
            s.l = rand() % 300, s.t = rand() % 200, s.r = s.l + 40 + rand() % 300, s.b = s.t + 40 + rand() % 240;
        }
        for (i = 0; i < 3; i++) {           /* podłoga albo ściana w perspektywie */
            float X = rf(-120, 120), Z = rf(6, 200), Y = it & 1 ? -12 : rf(-60, 60), w;
            if (!(it & 1))
                X = it & 2 ? 30 + Z * 0.3f : X;
            w = 1 / Z;
            v[i][0] = 320 + X * 320 * w;
            v[i][1] = 240 - Y * 320 * w;
            v[i][2] = 1 - 4 * w;
            v[i][3] = w;
            v[i][4] = 0;
            v[i][5] = 0.5f + ((it & 3) == 0 ? Y : X - cs) / (2 * r);
            v[i][6] = 0.5f + (Z - ct) / (2 * r);
        }
        cc = (v[0][0] - v[2][0]) * (v[1][1] - v[2][1]) - (v[0][1] - v[2][1]) * (v[1][0] - v[2][0]);
        if (fabsf(cc) < 64)
            continue;
        for (i = 0; i < 3; i++) {
            out[i] = (v[i][5] < 0) | (v[i][5] > 1) << 1 | (v[i][6] < 0) << 2 | (v[i][6] > 1) << 3;
            memset(P[0][i], 0, sizeof P[0][i]);
            memcpy(P[0][i], v[i], 4 * sizeof(float));
            P[0][i][4] = v[i][5] * v[i][3];
            P[0][i][5] = v[i][6] * v[i][3];
            orig[0][i] = v[i];
        }
        if (!(out[0] | out[1] | out[2]) || (out[0] & out[1] & out[2]))
            continue;
        for (k = 0; k < 4 && n >= 3; k++)
            if ((out[0] | out[1] | out[2]) & 1 << k) {
                n = tex_clip_plane(k, NULL, n, (const float (*)[SQ_N])P[cur], orig[cur], P[!cur], orig[!cur]);
                cur = !cur;
            }
        m = n < 3 ? 0 : sb_plan((const float (*)[SQ_N])P[cur], n, 0, open, s, box);
        if (m < 0)
            continue;
        tested++;
        multi += m > 1;
        memset(hit, 0, sizeof hit);
        b1.l = W, b1.t = H, b1.r = b1.b = 0;
        for (i = 0; i < m; i++) {
            if (box[i].l < s.l || box[i].r > s.r || box[i].t < s.t || (open && box[i].t != s.t) || box[i].b > s.b || box[i].l >= box[i].r
                || box[i].t >= box[i].b)
                bad++;
            for (y = box[i].t; y < box[i].b; y++)
                for (x = box[i].l; x < box[i].r; x++)
                    if (hit[y][x]++)
                        bad++;
            b1.l = box[i].l < b1.l ? box[i].l : b1.l;
            b1.r = box[i].r > b1.r ? box[i].r : b1.r;
            b1.t = box[i].t < b1.t ? box[i].t : b1.t;
            b1.b = box[i].b > b1.b ? box[i].b : b1.b;
        }
        parts += m;
        for (y = s.t; y < s.b; y++)
            for (x = s.l; x < s.r; x++) {
                double e[3], w, S, T;
                int in = 1;
                for (i = 0; i < 3; i++) {
                    const float *a = v[(i + 1) % 3], *b = v[(i + 2) % 3];
                    e[i] = (((double)a[0] - x) * ((double)b[1] - y) - ((double)a[1] - y) * ((double)b[0] - x)) / cc;
                    in &= e[i] >= 0;
                }
                if (!in)
                    continue;
                w = e[0] * v[0][3] + e[1] * v[1][3] + e[2] * v[2][3];
                S = (e[0] * v[0][5] * v[0][3] + e[1] * v[1][5] * v[1][3] + e[2] * v[2][5] * v[2][3]) / w;
                T = (e[0] * v[0][6] * v[0][3] + e[1] * v[1][6] * v[1][3] + e[2] * v[2][6] * v[2][3]) / w;
                t = S >= 0 && S <= 1 && T >= 0 && T <= 1;
                whole++;
                exact += t;
                one += y >= b1.t && y < b1.b && x >= b1.l && x < b1.r;
                bands += hit[y][x];
                if (t && !hit[y][x]) {
                    if (bad++ < 5)
                        printf("trojkat %d: brak piksela %d,%d (s %f t %f)\n", it, x, y, S, T);
                }
            }
    }
    printf("%s: trojkatow %d (w wielu pasach %d, srednio %.2f pasa), bledow %d\n", open ? "gora otwarta" : "pasy", tested, multi, parts / tested, bad);
    printf("piksele na trojkat: caly %.0f, swiatlo %.0f, jeden prostokat %.0f, pasy %.0f\n", whole / tested,
           exact / tested, one / tested, bands / tested);
    printf("koszt w pikselach z pasem = %.0f: prostokat %.0f, pasy %.0f\n", SB_COST, one / tested + SB_COST,
           (bands + parts * SB_COST) / tested);
    return bad != 0;
}

int main(void)
{
    return run(0) | run(1);
}
