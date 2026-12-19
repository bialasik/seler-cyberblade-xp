/* Otoczka niezerowych bitów alfy lub RGB tekstury 16-bitowej. Cztery brzegi
 * i cztery przekątne. Współrzędne w [0,1]², tekstura kwadratowa. */
#ifndef TGL_ALPHACLIP_H
#define TGL_ALPHACLIP_H
#include <string.h>

struct alpha_bounds {
    float cut[8];
    int side, border;
};

/* Odległość od brzegu lub narożnika, razy 1/w. */
static inline float alpha_edge(int k, float u, float v, float r)
{
    if (k < 4) {
        float c = k < 2 ? u : v;
        return k & 1 ? r-c : c;
    }
    return (k & 1 ? r-u : u) + (k & 2 ? r-v : v);
}

static inline void tex_bounds_scan(struct alpha_bounds *m, int n, int stride,
                                   const unsigned short *src, unsigned bits)
{
    int x, y, i, d[8], any = 0;
    m->side = 0;
    m->border = 0;
    for (i = 0; i < 8; i++) d[i] = 2*n;
    for (y = 0; y < n; y++) {
        for (x = 0; x < n; x++) {
            if (!(src[y*stride+x] & bits)) continue;
            any = 1;
            if (!x || !y || x == n-1 || y == n-1) m->border = 1;
            for (i = 0; i < 8; i++) {
                int k = (int)alpha_edge(i, x, y, n-1);
                if (k < d[i]) d[i] = k;
            }
        }
    }
    if (!any) return;
    /* Margines na filtr dwuliniowy i zaokrąglenia w układzie. */
    for (i = 0; i < 8; i++) {
        int pad = i < 4 ? 1 : 2;
        m->cut[i] = d[i] > pad ? (float)(d[i]-pad) / n : 0;
        if (d[i] > pad) m->side = n;
    }
}

static inline void alpha_scan(struct alpha_bounds *m, int n, int stride, const unsigned short *src)
{
    tex_bounds_scan(m, n, stride, src, 0xf000);
}

static inline float alpha_abs(float x) { return x < 0 ? -x : x; }

/* U = u*r, r = 1/w. Pochodna u to (dU - u*dr)/r. Dla każdej osi
 * liczymy ograniczenie z końców przedziału u i najmniejszego r. */
static inline int alpha_base(const float *a, const float *b, const float *c, float cc, int side)
{
    float r = a[3] < b[3] ? a[3] : b[3];
    float dx0 = b[1]-c[1], dx1 = c[1]-a[1], dy0 = c[0]-b[0], dy1 = a[0]-c[0];
    float drx = (a[3]-c[3])*dx0 + (b[3]-c[3])*dx1;
    float dry = (a[3]-c[3])*dy0 + (b[3]-c[3])*dy1;
    float limit;
    int k;
    if (c[3] < r) r = c[3];
    if (!(r > 0)) return 0;
    limit = 0.5f * alpha_abs(cc) * r / side;
    for (k = 5; k <= 6; k++) {
        float ac = (a[k]-c[k])*a[3], bc = (b[k]-c[k])*b[3];
        float x = ac*dx0 + bc*dx1, y = ac*dy0 + bc*dy1;
        float da = a[k]-c[k], db = b[k]-c[k];
        if (!(alpha_abs(x) + alpha_abs(y) <= limit &&
              alpha_abs(x-da*drx) + alpha_abs(y-da*dry) <= limit &&
              alpha_abs(x-db*drx) + alpha_abs(y-db*dry) <= limit)) return 0;
    }
    return 1;
}

static inline int bounds_out(const struct alpha_bounds *m, const float *v)
{
    int k, mask = 0;
    for (k = 0; k < 8; k++)
        if (alpha_edge(k, v[5], v[6], 1) < m->cut[k]) mask |= 1 << k;
    return mask;
}

static inline int alpha_out(const struct alpha_bounds *m, const float *v)
{
    if (!(v[3] > 0 && v[5] >= 0 && v[5] <= 1 && v[6] >= 0 && v[6] <= 1))
        return -1;
    return bounds_out(m, v);
}
/* x, y, z, rhw, s·rhw, t·rhw, B, G, R, A */
#define SQ_MAXV 12
#define SQ_N 10

/* Jeden przebieg Sutherlanda-Hodgmana. Liczymy odległość raz na wierzchołek.
 * Przecięcie wyznaczamy zawsze od wewnątrz, aby obie orientacje wspólnej
 * krawędzi dały ten sam punkt. Przy przepełnieniu wracamy do oryginału. */
static inline int tex_clip_plane(int k, const struct alpha_bounds *mask, int n,
    const float src[][SQ_N], const float **orig, float dst[][SQ_N], const float **out)
{
    float d[SQ_MAXV+1];
    int i, j, m = 0;
    for (i = 0; i < n; i++) {
        const float *v = src[i];
        d[i] = alpha_edge(k, v[4], v[5], v[3]) - (mask ? mask->cut[k]*v[3] : 0);
    }
    d[n] = d[0];
    for (i = 0; i < n; i++) {
        if (d[i] >= 0) {
            if (m == SQ_MAXV) return -1;
            memcpy(dst[m], src[i], sizeof dst[0]);
            out[m++] = orig[i];
        }
        if ((d[i] > 0 && d[i+1] < 0) || (d[i] < 0 && d[i+1] > 0)) {
            int next = i+1 == n ? 0 : i+1;
            int a = d[i] > 0 ? i : next, b = d[i] > 0 ? next : i;
            float t = d[a] / (d[a] - d[b]);
            if (m == SQ_MAXV) return -1;
            for (j = 0; j < SQ_N; j++)
                dst[m][j] = src[a][j] + t * (src[b][j] - src[a][j]);
            if (!mask) dst[m][4+k/2] = k & 1 ? dst[m][3] : 0;
            out[m++] = NULL;
        }
    }
    return m;
}
#endif
