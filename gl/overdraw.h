/* coverage=3. Przybliżenie Z16 na siatce co 16 pikseli, bez odczytów karty.
 * Środki pikseli w układzie t_vertex, scissor z prawą i dolną granicą wyłączną.
 * Model dla demo001. Pomija offset, stencil, test alfa i regułę wspólnej krawędzi. */
#ifndef TGL_OVERDRAW_H
#define TGL_OVERDRAW_H
#include <string.h>

#define OD_STEP 16
#define OD_SIDE 128

struct od_stats {
    unsigned color, depth, again, clears;
    unsigned world, rejected, replaced, ties;
    unsigned blend, hidden, checked, empty;
    unsigned uncertain, outside;
};

struct od_grid {
    unsigned short z[OD_SIDE][OD_SIDE];
    unsigned char state[OD_SIDE][OD_SIDE];
    unsigned x, y;
};

extern struct od_grid od_grid;
extern struct od_stats od_current;

enum { OD_CLEARED = 1, OD_WORLD = 2 };

static inline void od_reset(struct od_grid *g, unsigned frame)
{
    /* Zmienna faza siatki ogranicza błąd na stałych krawędziach. */
    g->x = (frame * 7) % OD_STEP;
    g->y = (frame * 11 + frame / OD_STEP) % OD_STEP;
    memset(g->state, 0, sizeof g->state);
    memset(g->z, 255, sizeof g->z);
}

static inline unsigned od_first(unsigned lo, unsigned phase)
{
    return (lo + OD_STEP - 1 - phase) / OD_STEP;
}

static inline void od_clear(struct od_grid *g, struct od_stats *s, unsigned x,
                            unsigned y, unsigned w, unsigned h, int color, int depth, unsigned z)
{
    unsigned i, j;
    s->clears++;
    if (color) s->color += w*h;
    if (!depth) return;
    s->depth += w*h;
    if (x+w > OD_SIDE*OD_STEP || y+h > OD_SIDE*OD_STEP) {
        s->outside++;
        return;
    }
    for (j = od_first(y, g->y); j*OD_STEP+g->y < y+h; j++)
        for (i = od_first(x, g->x); i*OD_STEP+g->x < x+w; i++) {
            if (g->state[j][i] == OD_CLEARED) s->again++;
            g->z[j][i] = (unsigned short)z;
            g->state[j][i] = OD_CLEARED;
        }
}

static inline int od_pass(unsigned func, unsigned z, unsigned old)
{
    /* GL_NEVER ... GL_ALWAYS, indeks względem GL_NEVER. */
    return (func & 7) & (z < old ? 1 : z == old ? 2 : 4);
}

struct od_alpha {
    const unsigned short *pixels;
    unsigned w, h, stride;
};

static inline void od_triangle(struct od_grid *g, struct od_stats *s,
    const float *a, const float *b, const float *c, float cc,
    unsigned left, unsigned top, unsigned right, unsigned bottom,
    unsigned func, int write, int world, int blend, int uncertain,
    const struct od_alpha *alpha)
{
    unsigned i, j;
    float x0 = a[0], y0 = a[1], x1 = x0, y1 = y0, inv;
    if (cc == 0) return;
    if (right > OD_SIDE*OD_STEP || bottom > OD_SIDE*OD_STEP) {
        s->outside++;
        return;
    }
    for (i = 0; i < 2; i++) {
        const float *v = i ? b : c;
        if (v[0] < x0) x0 = v[0];
        if (v[0] > x1) x1 = v[0];
        if (v[1] < y0) y0 = v[1];
        if (v[1] > y1) y1 = v[1];
    }
    if (x0 >= right || y0 >= bottom || x1 < left || y1 < top) return;
    if (x0 > left) left = (unsigned)x0;
    if (y0 > top) top = (unsigned)y0;
    inv = 1.0f / cc;
    for (j = od_first(top, g->y); j*OD_STEP+g->y < bottom; j++) {
        float y = (float)(j*OD_STEP+g->y);
        if (y > y1) break;
        for (i = od_first(left, g->x); i*OD_STEP+g->x < right; i++) {
            float x = (float)(i*OD_STEP+g->x);
            float u, v, w, zf;
            unsigned z, old;
            int pass;
            if (x > x1) break;
            u = ((x-c[0])*(b[1]-c[1]) - (y-c[1])*(b[0]-c[0])) * inv;
            v = ((y-c[1])*(a[0]-c[0]) - (x-c[0])*(a[1]-c[1])) * inv;
            w = 1-u-v;
            if (!(u >= 0 && v >= 0 && w >= 0)) continue;
            zf = (u*a[2] + v*b[2] + w*c[2])*65535 + 0.5f;
            z = zf > 0 ? (zf < 65535 ? (unsigned)zf : 65535) : 0;
            old = g->z[j][i];
            pass = od_pass(func, z, old);
            if (uncertain) s->uncertain++;
            if (world) {
                s->world++;
                if (!pass) s->rejected++;
                else if (g->state[j][i] == OD_WORLD) {
                    if (z == old) s->ties++;
                    else if (z < old) s->replaced++;
                }
            }
            if (blend) {
                s->blend++;
                if (!pass) s->hidden++;
                else if (alpha && alpha->pixels) {
                    /* Tylko wnętrze poziomu bazowego, cztery próbki filtra. */
                    float tx = (a[5]*u+b[5]*v+c[5]*w)*alpha->w - 0.5f;
                    float ty = (a[6]*u+b[6]*v+c[6]*w)*alpha->h - 0.5f;
                    if (tx >= 0 && ty >= 0 && tx < alpha->w-1 && ty < alpha->h-1) {
                        unsigned d = alpha->stride;
                        const unsigned short *p = alpha->pixels + (unsigned)ty*d + (unsigned)tx;
                        s->checked++;
                        if (!((p[0] | p[1] | p[d] | p[d+1]) & 0xf000)) s->empty++;
                    }
                }
            }
            /* Każdy pośredni odczyt Z kończy serię potencjalnie zbędnych Clear.
             * Po mieszaniu nie zaliczamy poprzedniego koloru do zastąpionych. */
            if (write && pass) g->z[j][i] = (unsigned short)z;
            if (pass) g->state[j][i] = world ? OD_WORLD : 0;
            else if (g->state[j][i] == OD_CLEARED) g->state[j][i] = 0;
        }
    }
}
#endif
