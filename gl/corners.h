/* G5, docs/09. Geometria próby CPU dla kwadratowych tekstur ARGB4444.
 * Bez odczytów VRAM. Profil nie zmienia współrzędnych ani listy komend. */
#ifndef TGL_CORNERS_H
#define TGL_CORNERS_H

struct corners {
    int side, border;
    float cut[4];  /* odległości od narożników w UV, kolejno 00, 10, 01, 11 */
};

static inline void corners_scan(struct corners *m, int n, int stride, const unsigned short *src)
{
    int x, y, i, d[4] = {n, n, n, n};
    m->side = n;
    m->border = 0;
    for (y = 0; y < n; y++) {
        for (x = 0; x < n; x++) {
            if (!(src[y * stride + x] & 0xf000))
                continue;
            if (x == 0 || y == 0 || x == n-1 || y == n-1)
                m->border = 1;
            for (i = 0; i < 4; i++) {
                int s = (i & 1 ? n-1-x : x) + (i & 2 ? n-1-y : y);
                if (s < d[i])
                    d[i] = s;
            }
        }
    }
    /* Dwa teksele zapasu na filtrację i zaokrąglenia. Przy limicie 1/2
     * trójkąty wycięte z sąsiednich narożników nie nachodzą na siebie. */
    for (i = 0; i < 4; i++)
        m->cut[i] = d[i] <= 2 ? 0 : d[i]-2 >= n/2 ? 0.5f : (float)(d[i]-2) / n;
}

/* Ułamek pola po stronie dodatniej liniowej funkcji o wartościach a,b,c
 * w wierzchołkach. Podobieństwo trójkątów po przecięciu dwóch krawędzi. */
static inline float corners_fraction(float a, float b, float c)
{
    float t;
    if (a > b) { t = a; a = b; b = t; }
    if (b > c) { t = b; b = c; c = t; }
    if (a > b) { t = a; a = b; b = t; }
    if (c <= 0) return 0;
    if (a >= 0) return 1;
    if (b <= 0) return (c / (c-a)) * (c / (c-b));
    return 1 - (a / (a-b)) * (a / (a-c));
}

static inline float corners_distance(const float *v, int i, float cut)
{
    return cut - (i & 1 ? 1 - v[5] : v[5]) - (i & 2 ? 1 - v[6] : v[6]);
}

/* Wejście to wierzchołki TNL. Równe 1/w daje afiniczne UV. W obu osiach
 * wymagamy najwyżej 1/2 teksela na piksel w normie L1. To kryterium
 * oszacowania, nie gwarancja wyboru poziomu przez układ. */
static inline float corners_estimate(const struct corners *m, const float *a,
                                     const float *b, const float *c, float cc)
{
    float sum = 0;
    int i;
    if (!(a[3] > 0 && a[3] == b[3] && a[3] == c[3]))
        return -1;
    for (i = 5; i <= 6; i++) {
        float du = a[i] - c[i], dv = b[i] - c[i];
        float dx = du * (b[1] - c[1]) - dv * (a[1] - c[1]);
        float dy = dv * (a[0] - c[0]) - du * (b[0] - c[0]);
        if (!(a[i] >= 0 && a[i] <= 1 && b[i] >= 0 && b[i] <= 1 &&
              c[i] >= 0 && c[i] <= 1 && (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)
              <= (cc < 0 ? -cc : cc) * 0.5f / m->side))
            return -1;
    }
    for (i = 0; i < 4; i++) {
        float k = m->cut[i];
        if (k > 0)
            sum += corners_fraction(corners_distance(a, i, k), corners_distance(b, i, k),
                                    corners_distance(c, i, k));
    }
    return sum;
}
#endif
