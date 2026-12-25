/*
 * frame.c (Mac): na co idzie wypełnianie w klatce D3D, z zapisu list komend (CAPDUMP.EXE, tridcap.h).
 *
 *   cc -O2 -o frame frame.c -lm && ./frame ZAPIS.cap [klatka] [-v]
 *
 * Bierze pełne klatki (od Flipa do Flipa bez pominiętych rekordów), rysuje trójkąty programowo z buforem Z
 * i liczy piksele według stanu: test Z, mieszanie, rozmiar tekstury, alfa wierzchołków. Pamięć podręczną tekstur
 * symuluje jako 128 linii po 32 B, LRU (docs-pl/40: pojemność i linia prawdopodobne), w kolejności rasteryzacji
 * wierszami, wariantowo pasami po 64 px i z mipmapami. Zawartości tekstur nie ma w zapisie, więc piksele
 * odrzucone testem alfa liczą się jak narysowane. Kod własny.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 1024
#define H 768
#define LINES 128

typedef struct { float x, y, z, w; uint32_t c; float u, v; } V;
typedef struct {
    uint32_t en, blend, zctl, tfmt, taddr, tpitch, tsize, tgt, filt;
} ST;
typedef struct {
    double tri, px, pass, fail, miss, missstrip, missmip, a255, minif;
} ACC;

static float zb[W * H];
static uint8_t over[W * H];
static uint32_t *d;
static size_t nd;

/* ---------- pamięć podręczna tekstur ---------- */
typedef struct { uint32_t tag[LINES]; uint32_t age[LINES]; uint32_t t; } CACHE;
static CACHE c_row, c_strip, c_mip;

static int touch(CACHE *c, uint32_t line)
{
    int i, o = 0;
    c->t++;
    for (i = 0; i < LINES; i++) {
        if (c->tag[i] == line) { c->age[i] = c->t; return 0; }
        if (c->age[i] < c->age[o]) o = i;
    }
    c->tag[o] = line;
    c->age[o] = c->t;
    return 1;
}
static void flush(CACHE *c) { memset(c, 0, sizeof *c); memset(c->tag, 0xFF, sizeof c->tag); }

static int bpt(uint32_t f) { return f == 0x24 || f == 0x25 ? 4 : f == 3 || f == 8 ? 1 : 2; }

/* cztery teksele próbki dwuliniowej na poziomie l */
static int sample(CACHE *c, const ST *s, double u, double v, int l)
{
    int tw = 1 << (s->tsize >> 28 & 15), th = 1 << (s->tsize >> 20 & 15), f = s->tfmt >> 10 & 63, b = bpt(f);
    uint32_t p = s->tpitch >> 16 & 0x1FFF, a = s->taddr;
    int m = 0, i, x, y;
    for (i = 0; i < l; i++) {               /* poziomy jeden za drugim, tylko do szacunku */
        a += p * th + 0x1000000;
        tw = tw > 1 ? tw / 2 : 1; th = th > 1 ? th / 2 : 1; p = p > 32 ? p / 2 : 16;
    }
    x = (int)floor(u * tw - .5); y = (int)floor(v * th - .5);
    for (i = 0; i < 4; i++) {
        int xx = (x + (i & 1)) & (tw - 1), yy = (y + (i >> 1)) & (th - 1);
        m += touch(c, (a + yy * p + xx * b) >> 5);
    }
    return m;
}

static double edge(const V *a, const V *b, double x, double y)
{
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

static void tri(const V *t, const ST *s, ACC *acc, int x0c, int x1c, int count, CACHE *cr, CACHE *cm)
{
    double area = edge(&t[0], &t[1], t[2].x, t[2].y);
    double mnx, mxx, mny, mxy, q[3], uq[3], vq[3];
    int x, y, i, zt = s->en >> 20 & 1, zw = s->en >> 19 & 1, zf = s->zctl >> 29, tex = s->en >> 10 & 1;
    int tw = 1 << (s->tsize >> 28 & 15), th = 1 << (s->tsize >> 20 & 15);

    if (count) {
        acc->tri++;
        if (t[0].c >> 24 == 255 && t[1].c >> 24 == 255 && t[2].c >> 24 == 255) acc->a255++;
    }
    if (area == 0 || !isfinite(area)) return;
    mnx = fmin(t[0].x, fmin(t[1].x, t[2].x)); mxx = fmax(t[0].x, fmax(t[1].x, t[2].x));
    mny = fmin(t[0].y, fmin(t[1].y, t[2].y)); mxy = fmax(t[0].y, fmax(t[1].y, t[2].y));
    if (mnx < x0c) mnx = x0c;
    if (mny < 0) mny = 0;
    if (mxx > x1c) mxx = x1c;
    if (mxy > H) mxy = H;
    for (i = 0; i < 3; i++) { q[i] = t[i].w; uq[i] = t[i].u * t[i].w; vq[i] = t[i].v * t[i].w; }
    for (y = (int)ceil(mny - .5); y < mxy - .5 + 1e-9 && y < H; y++)
        for (x = (int)ceil(mnx - .5); x < mxx - .5 + 1e-9 && x < x1c; x++) {
            double px = x + .5, py = y + .5;
            double w0 = edge(&t[1], &t[2], px, py) / area, w1 = edge(&t[2], &t[0], px, py) / area, w2 = 1 - w0 - w1;
            float z, *zp = &zb[y * W + x];
            int ok = 1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            z = (float)(w0 * t[0].z + w1 * t[1].z + w2 * t[2].z);
            if (count) {
                acc->px++;
                if (zt) ok = zf == 7 ? 1 : zf == 3 ? z <= *zp : zf == 1 ? z < *zp : zf == 6 ? z >= *zp : 1;
                if (!ok) { acc->fail++; continue; }
                acc->pass++;
                if (over[y * W + x] < 255) over[y * W + x]++;
            } else if (zt && zf == 3 && z > *zp) {
                continue;
            }
            if (tex) {
                double iw = 1 / (w0 * q[0] + w1 * q[1] + w2 * q[2]);
                double u = (w0 * uq[0] + w1 * uq[1] + w2 * uq[2]) * iw, v = (w0 * vq[0] + w1 * vq[1] + w2 * vq[2]) * iw;
                int m = sample(cr, s, u, v, 0);
                if (!count) { acc->missstrip += m; continue; }
                acc->miss += m;
                {   /* pochodne przez sąsiednie piksele: poziom mipmapy */
                    double g[2][2]; int k;
                    for (k = 0; k < 2; k++) {
                        double qx = px + (k == 0), qy = py + (k == 1);
                        double a0 = edge(&t[1], &t[2], qx, qy) / area, a1 = edge(&t[2], &t[0], qx, qy) / area, a2 = 1 - a0 - a1;
                        double j = 1 / (a0 * q[0] + a1 * q[1] + a2 * q[2]);
                        g[k][0] = ((a0 * uq[0] + a1 * uq[1] + a2 * uq[2]) * j - u) * tw;
                        g[k][1] = ((a0 * vq[0] + a1 * vq[1] + a2 * vq[2]) * j - v) * th;
                    }
                    double r = fmax(hypot(g[0][0], g[0][1]), hypot(g[1][0], g[1][1]));
                    int l = r > 1.41 ? (int)floor(log2(r) + .5) : 0, ml = (s->tsize >> 28 & 15);
                    if (l > ml) l = ml;
                    if (r > 1.41) acc->minif++;
                    acc->missmip += sample(cm, s, u, v, l);
                }
            }
            if (count && zw) *zp = z;
        }
}

static int vwords(uint32_t f) { return 2 + __builtin_popcount(f & 0xFF00); }

static void reg(ST *s, uint32_t r, uint32_t v)
{
    switch (r) {
    case 0x2C04: s->en = v; break;
    case 0x2C3C: s->blend = v; break;
    case 0x2C28: s->zctl = v; break;
    case 0x2C50: s->tgt = v; break;
    case 0x2D00: s->tfmt = v; break;
    case 0x2D30: s->filt = v; break;
    case 0x2D50: s->taddr = v; flush(&c_row); flush(&c_mip); break;
    case 0x2D80: s->tpitch = v; break;
    case 0x2DC8: s->tsize = v; break;
    }
}

int main(int argc, char **argv)
{
    static ACC cls[64], szs[16];
    static char *cn[64];
    int want = argc > 2 && argv[2][0] != '-' ? atoi(argv[2]) : -1, frame = -1, i, good = 0, ncls = 0, clears = 0;
    FILE *f = fopen(argv[1], "rb");
    size_t o = 16, end;
    ST s = {0};
    V slot[3] = {{0}};
    uint32_t fmt = 0;

    fseek(f, 0, SEEK_END); nd = (size_t)ftell(f) / 4; rewind(f);
    d = malloc(nd * 4); fread(d, 4, nd, f); fclose(f);
    end = 16 + d[4] / 4;
    while (o + 8 <= end && d[o] == 0x43455243) {
        uint32_t id = d[o + 1] & 0xFFFF, mark = d[o + 2], n = d[o + 3], *w = d + o + 8, k = 0;
        int draw = good && (want < 0 || frame == want);
        while (k < n) {
            uint32_t h = w[k++];
            if (h == 0xFF800000) continue;
            if ((h & 0xFF800000) == 0xFF800000) {
                uint32_t v = h & 0x7FFFFF, nv = v & 0x8000 ? 3 : v & 0x7E00 ? 1 : 0, j;
                int g[3] = {0, 1, 2};
                if (!(v & 1)) { fmt = v; continue; }
                if ((fmt & 0xFF) != 0x20) { k += nv * vwords(fmt); if (nv == 0) k += 12; continue; }
                if (nv == 1) {
                    if ((v & 0xFE00) == 0x7000) { slot[0] = slot[2]; g[0] = 2; }
                    else if ((v & 0xFE00) == 0x3800) { slot[1] = slot[2]; g[0] = 2; }
                    else if ((v & 0xFE00) == 0x4600) { slot[0] = slot[1]; g[0] = 1; }
                }
                for (j = 0; j < nv && k + vwords(fmt) <= n; j++) {
                    float *p = (float *)(w + k);
                    V *q = &slot[nv == 3 ? (int)j : g[0]];
                    q->x = p[0]; q->y = p[1]; q->z = p[2]; q->w = p[3]; q->c = w[k + 4];
                    if (fmt & 0x0C00) { q->u = p[5]; q->v = p[6]; }
                    k += vwords(fmt);
                }
                if (draw) {
                    char nm[96]; ACC *a, *b; int x, tf = s.tfmt >> 10 & 63, op;
                    op = slot[0].c >> 24 == 255 && slot[1].c >> 24 == 255 && slot[2].c >> 24 == 255;
                    snprintf(nm, sizeof nm, "%s Z:%s%s %s %s", s.en & 2 ? ((s.blend & 0xFFFF) == 0x4920 ? "alfa" : "ADD ") : "bez ",
                             s.en >> 20 & 1 ? (s.zctl >> 29 == 7 ? "zawsze" : "test  ") : "brak  ", s.en >> 19 & 1 ? "+zapis" : "      ",
                             s.en >> 10 & 1 ? tf == 0x22 ? "1555" : tf == 0x23 ? "4444" : tf == 0x25 ? "8888" : tf == 0x21 ? "565 " : "inny" : "bez tekstury",
                             op ? "wierzch. a=255" : "wierzch. a<255");
                    for (i = 0; i < ncls && strcmp(cn[i], nm); i++) ;
                    if (i == ncls) cn[ncls++] = strdup(nm);
                    a = &cls[i]; b = &szs[s.tsize >> 28 & 15];
                    {
                        ACC t = {0};
                        flush(&c_strip);
                        for (x = 0; x < W; x += 64) {   /* pasy: osobne przejście przed zapisem Z */
                            double lo = fmin(slot[0].x, fmin(slot[1].x, slot[2].x)), hi = fmax(slot[0].x, fmax(slot[1].x, slot[2].x));
                            if (hi < x || lo > x + 64) continue;
                            tri(slot, &s, &t, x, x + 64, 0, &c_strip, NULL);
                        }
                        tri(slot, &s, &t, 0, W, 1, &c_row, &c_mip);
                        double *ta = (double *)&t, *aa = (double *)a, *ba = (double *)b;
                        for (i = 0; i < (int)(sizeof t / 8); i++) { aa[i] += ta[i]; ba[i] += ta[i]; }
                    }
                }
            } else if ((h & 0xFFF00000) == 0x7FB00000) {
                uint32_t c = h >> 10 & 0x3FF, r = 0x2000 + 4 * (h & 0x3FF), j;
                for (j = 0; j < c && k < n; j++) reg(&s, r + 4 * j, w[k++]);
            } else if ((h & 0xFFFF0000) == 0x7F880000) {
                uint32_t r = 0x2000 + 4 * (h >> 4 & 0xFFF);
                if (r == 0x2140 && w[k] != 0x10001 && draw) clears++;
                reg(&s, r, w[k++]);
            } else if ((h & 0xFF800000) == 0x7F800000) {
                uint32_t c = (h >> 20 & 3) + 1, a = h >> 10 & 0x3FF, pg = a & ~31u, r[3] = {a, 0, 0}, j;
                if (c == 3) { r[1] = pg | (h >> 5 & 31); r[2] = pg | (h & 31); } else r[1] = pg | (h & 31);
                for (j = 0; j < c && k < n; j++) reg(&s, 0x2000 + 4 * r[j], w[k++]);
            }
        }
        o += 8 + n;
        if (id == 0x203) {                  /* Flip: nowa klatka; po zmianie znacznika pierwsza może mieć dziury */
            static uint32_t lm = 0xFFFFFFFF;
            frame++;
            good = mark == lm || lm == 0xFFFFFFFF ? 1 : 0;
            lm = mark;
            if (want < 0 && frame > 0) want = frame > 0 ? frame : want;
            for (i = 0; i < W * H; i++) zb[i] = 1.0f;
            if (want >= 0 && frame > want) break;
        }
    }
    printf("klatka %d, wypełnień 2D %d\n", want, clears);
    printf("%-52s %6s %9s %9s %8s %8s %8s %6s\n", "stan", "trójk", "piksele", "przeszło", "linie/px", "z pasami", "mipmapy", "zmn.%");
    ACC t = {0};
    for (i = 0; i < ncls; i++) {
        ACC *a = &cls[i]; double p = a->pass ? a->pass : 1; int j;
        printf("%-52s %6.0f %9.0f %9.0f %8.3f %8.3f %8.3f %6.0f\n", cn[i], a->tri, a->px, a->pass, a->miss / p, a->missstrip / p, a->missmip / p, 100 * a->minif / p);
        for (j = 0; j < (int)(sizeof t / 8); j++) ((double *)&t)[j] += ((double *)a)[j];
    }
    printf("%-52s %6.0f %9.0f %9.0f\n", "razem", t.tri, t.px, t.pass);
    printf("ekranów narysowanych: %.2f, odrzuconych przez Z: %.2f; linie tekstur: %.0f, z pasami %.0f, z mipmapami %.0f\n",
           t.pass / (W * H), t.fail / (W * H), t.miss, t.missstrip, t.missmip);
    for (i = 0; i < 16; i++) if (szs[i].tri)
        printf("  tekstura %4d: trójk %5.0f, piksele %8.0f, linie/px %.3f, z pasami %.3f, z mipmapami %.3f, zmniejszona %.0f%%\n", 1 << i, szs[i].tri, szs[i].pass,
               szs[i].miss / (szs[i].pass + .1), szs[i].missstrip / (szs[i].pass + .1), szs[i].missmip / (szs[i].pass + .1), 100 * szs[i].minif / (szs[i].pass + .1));
    return 0;
}
