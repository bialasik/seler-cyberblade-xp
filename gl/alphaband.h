/* Duże sprite'y RGBA4444, stałe 1/w. Zwykły trójkąt w rozłącznych
 * nożyczkach. Poza nimi wszystkie próbki alfy muszą być zerowe. */
#ifndef TGL_ALPHABAND_H
#define TGL_ALPHABAND_H
#include "alphaclip.h"
#include "zbound.h"

#define AB_MAX 16
struct ab_mask { unsigned short sum[65][65]; };

/* Suma prefiksowa niezerowych alf w rzeczywistym formacie karty. */
static inline void ab_scan(struct ab_mask *m, const unsigned short *src, int stride)
{
    int x, y;
    memset(m->sum[0], 0, sizeof m->sum[0]);
    for (y = 0; y < 64; y++) {
        unsigned row = 0;
        m->sum[y+1][0] = 0;
        for (x = 0; x < 64; x++) {
            row += (src[y*stride+x] >> 12) != 0;
            m->sum[y+1][x+1] = m->sum[y][x+1] + row;
        }
    }
}

/* Środek prostokąta w tekselach i maksymalny zasięg od środka.
 * Zapas jednego teksela uwzględnia filtr dwuliniowy i zaokrąglenia.
 * Dla REPEAT dopuszczamy wyłącznie tekstury z zerowym brzegiem. */
static inline int ab_empty(const struct ab_mask *m, float u, float v, float du, float dv)
{
    int l = u-du <= 0 ? 0 : (int)(u-du);
    int t = v-dv <= 0 ? 0 : (int)(v-dv);
    int r = u+du >= 64 ? 64 : (int)(u+du)+1;
    int b = v+dv >= 64 ? 64 : (int)(v+dv)+1;
    if (r <= l || b <= t) return 0;
    return m->sum[b][r] + m->sum[t][l] == m->sum[t][r] + m->sum[b][l];
}

/* Zwraca -1 dla zwykłej ścieżki, 0 dla pustego trójkąta albo liczbę pasów.
 * Współrzędne ekranowe w środkach pikseli. Obrys trójkąta w każdym pasie
 * obejmuje końce wszystkich krawędzi po ograniczeniu ich do pasa. */
static inline int ab_bands(const struct ab_mask *m, const float *a, const float *b,
                           const float *c, float cc, struct zb_rect s,
                           struct zb_rect out[AB_MAX], unsigned *saved)
{
    const float *v[4] = {a,b,c,a};
    struct ab_edge { const float *p, *q; float slope; } edges[3];
    float dx[2], dy[2], y0 = a[1], y1 = y0;
    int i, step, y, n = 0;
    unsigned cut = 0;
    if (!m || !(alpha_abs(cc) >= 65536) || a[3] != b[3] || a[3] != c[3] ||
        s.l < 0 || s.t < 0 || s.r > 2048 || s.b > 2048) return -1;
    for (i = 0; i < 3; i++) {
        const float *p = v[i], *q = v[i+1];
        if (!(alpha_abs(p[0]) < 4096 && alpha_abs(p[1]) < 4096 && p[3] > 0 &&
              p[5] >= 0 && p[5] <= 1 && p[6] >= 0 && p[6] <= 1)) return -1;
        if (p[1] < y0) y0 = p[1];
        if (p[1] > y1) y1 = p[1];
        if (p[1] > q[1]) { p = v[i+1]; q = v[i]; }
        edges[i].p = p; edges[i].q = q;
        edges[i].slope = q[1]-p[1] > 1 ? (q[0]-p[0])/(q[1]-p[1]) : 0;
    }
    for (i = 0; i < 2; i++) {
        float ac = a[5+i]-c[5+i], bc = b[5+i]-c[5+i];
        dx[i] = 64*(ac*(b[1]-c[1])-bc*(a[1]-c[1]))/cc;
        dy[i] = 64*(bc*(a[0]-c[0])-ac*(b[0]-c[0]))/cc;
        if (!(alpha_abs(dx[i])+alpha_abs(dy[i]) <= 0.5f)) return -1;
    }
    if (s.t < (int)y0-2) s.t = (int)y0-2;
    if (s.b > (int)y1+3) s.b = (int)y1+3;
    if (s.b-s.t < 96 || s.r-s.l < 96) return -1;
    step = (s.b-s.t+AB_MAX-1)/AB_MAX;
    for (y = s.t; y < s.b; y += step) {
        float left = 4096, right = -4096, u, w, du, dw, cy;
        int l, r, x, end = y+step < s.b ? y+step : s.b;
        for (i = 0; i < 3; i++) {
            const float *p = edges[i].p, *q = edges[i].q;
            float x0 = p[0], x1 = q[0];
            if (q[1] < y-2 || p[1] > end+1) continue;
            if (q[1]-p[1] > 1) {
                if (p[1] < y-2) x0 += (y-2-p[1])*edges[i].slope;
                if (q[1] > end+1) x1 += (end+1-q[1])*edges[i].slope;
            }
            if (x0 < left) left = x0;
            if (x1 < left) left = x1;
            if (x0 > right) right = x0;
            if (x1 > right) right = x1;
        }
        l = (int)left-2; r = (int)right+3;
        if (l < s.l) l = s.l;
        if (r > s.r) r = s.r;
        if (l >= r) continue;
        cy = (y+end-1)*0.5f - c[1];
        u = 64*c[5]+dy[0]*cy;
        w = 64*c[6]+dy[1]*cy;
        du = 1+alpha_abs(dx[0])*4+alpha_abs(dy[0])*(end-y)*0.5f;
        dw = 1+alpha_abs(dx[1])*4+alpha_abs(dy[1])*(end-y)*0.5f;
        x = r-l;
        while (l < r && ab_empty(m,u+dx[0]*(l+3.5f-c[0]),w+dx[1]*(l+3.5f-c[0]),du,dw))
            l += 8;
        while (l < r && ab_empty(m,u+dx[0]*(r-4.5f-c[0]),w+dx[1]*(r-4.5f-c[0]),du,dw))
            r -= 8;
        cut += (x - (r > l ? r-l : 0)) * (end-y);
        if (l >= r) continue;
        if (n && out[n-1].b == y && out[n-1].l == l && out[n-1].r == r)
            out[n-1].b = end;
        else
            out[n++] = (struct zb_rect){l,y,r,end};
    }
    if (cut < 2048u + 350u*n) return -1;
    *saved = cut;
    return n;
}
#endif
