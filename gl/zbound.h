/* zskip (W2.3, docs/27): dolne granice głębokości na kafelkach 16×16 w RAM.
 *
 * lo[kafelek] <= najmniejsza wartość Z w buforze w tym kafelku, w jednostkach
 * 1/65535 (Z24 w tej samej skali, zaokrąglone w dół). Każdy zapis Z może tylko
 * obniżyć granicę, Clear ustawia ją dokładnie, nieznany stan to 0. Trójkąt bez
 * zapisu, którego największe Z w każdym kafelku jest pod granicą, przechodzi test
 * LEQUAL i LESS w każdym pikselu, więc układ może pominąć odczyt Z.
 *
 * Założenia (GLBENCH q na Tecrze, 25,5 mln pikseli): układ interpoluje Z liniowo
 * w ekranie, w środkach pikseli, pokrycie jak środek w trójkącie. Błąd rośnie z gradientem
 * G = |dz/dx| + |dz/dy| (jednostki Z16 na piksel): do 2 przy G < 4096, 23 przy G < 65536,
 * 70 przy G < 262144, powyżej nawet połowa zakresu (cienkie trójkąty, także poza zakresem
 * Z wierzchołków). Zapas trójkąta ZB_MARGIN + G/256; zapis z G >= ZB_GWRITE zeruje granice
 * w obrysie, dowód tylko przy G <= ZB_GMAX. Współrzędne jak
 * w t_vertex: środki pikseli w liczbach całkowitych, wiersz 0 u góry. Nożyczki
 * jak w rejestrach 0x2C80/0x2C84: lewa i górna granica włącznie, prawa i dolna
 * wyłącznie. Kod własny. */
#ifndef TGL_ZBOUND_H
#define TGL_ZBOUND_H

#define ZB_SHIFT  4
#define ZB_TILE   (1 << ZB_SHIFT)
#define ZB_SIDE   128                       /* do 2048 px */
#ifndef ZB_MARGIN
#define ZB_MARGIN 8                             /* zapas w jednostkach 1/65535 */
#endif
#define ZB_GMAX   65535.0f                      /* dowód tylko przy gradiencie do 1 na px */
#define ZB_GWRITE 262144.0f                     /* powyżej: zapis o nieznanej wartości */

struct zbound {
    unsigned short lo[ZB_SIDE][ZB_SIDE];
    unsigned w, h;                          /* bufor w pikselach */
    const void *zrb;
    unsigned gen;
};

struct zb_rect { int l, t, r, b; };          /* r, b wyłącznie */

static inline void zb_reset(struct zbound *zb, const void *zrb, unsigned w, unsigned h, unsigned gen)
{
    unsigned i, j;
    zb->zrb = zrb;
    zb->w = w > ZB_SIDE * ZB_TILE ? ZB_SIDE * ZB_TILE : w;
    zb->h = h > ZB_SIDE * ZB_TILE ? ZB_SIDE * ZB_TILE : h;
    zb->gen = gen;
    for (j = 0; j < ZB_SIDE; j++)
        for (i = 0; i < ZB_SIDE; i++)
            zb->lo[j][i] = 0;
}

/* Zgodność z buforem: inny bufor, rozmiar albo utrata powierzchni => nic nie wiemy. */
static inline void zb_sync(struct zbound *zb, const void *zrb, unsigned w, unsigned h, unsigned gen)
{
    if (zb->zrb != zrb || zb->gen != gen || zb->w != (w > ZB_SIDE * ZB_TILE ? ZB_SIDE * ZB_TILE : w)
        || zb->h != (h > ZB_SIDE * ZB_TILE ? ZB_SIDE * ZB_TILE : h))
        zb_reset(zb, zrb, w, h, gen);
}

static inline void zb_forget(struct zbound *zb)
{
    zb->zrb = 0;
}

/* Prostokąt pikseli [x0, x1) × [y0, y1) przycięty do bufora. 0: pusty. */
static inline int zb_clip(const struct zbound *zb, int *x0, int *y0, int *x1, int *y1)
{
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    if (*x1 > (int)zb->w) *x1 = (int)zb->w;
    if (*y1 > (int)zb->h) *y1 = (int)zb->h;
    return *x0 < *x1 && *y0 < *y1;
}

/* Clear Z prostokąta (x, y od góry) wartością z16. Bufor większy niż siatka: brak wiedzy. */
static inline void zb_clear(struct zbound *zb, int x, int y, int w, int h, unsigned z16)
{
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h, tx, ty;
    if (!zb_clip(zb, &x0, &y0, &x1, &y1))
        return;
    for (ty = y0 >> ZB_SHIFT; ty <= (y1 - 1) >> ZB_SHIFT; ty++)
        for (tx = x0 >> ZB_SHIFT; tx <= (x1 - 1) >> ZB_SHIFT; tx++) {
            int ax = tx << ZB_SHIFT, ay = ty << ZB_SHIFT;
            int bx = ax + ZB_TILE, by = ay + ZB_TILE;
            if (bx > (int)zb->w) bx = (int)zb->w;
            if (by > (int)zb->h) by = (int)zb->h;
            if (x0 <= ax && y0 <= ay && x1 >= bx && y1 >= by)
                zb->lo[ty][tx] = (unsigned short)z16;
            else if (zb->lo[ty][tx] > z16)
                zb->lo[ty][tx] = (unsigned short)z16;
        }
}

/* Piksele, których środki mogą leżeć w trójkącie (z zapasem), przycięte do nożyczek
 * i bufora: [x0, x1) × [y0, y1). 0: pusty. */
static inline int zb_box(const struct zbound *zb, const float *a, const float *b, const float *c,
                         const struct zb_rect *s, int *x0, int *y0, int *x1, int *y1)
{
    float lx = a[0], hx = a[0], ly = a[1], hy = a[1];
    if (b[0] < lx) lx = b[0];
    if (b[0] > hx) hx = b[0];
    if (c[0] < lx) lx = c[0];
    if (c[0] > hx) hx = c[0];
    if (b[1] < ly) ly = b[1];
    if (b[1] > hy) hy = b[1];
    if (c[1] < ly) ly = c[1];
    if (c[1] > hy) hy = c[1];
    if (!(lx > -4096.0f && hx < 4096.0f && ly > -4096.0f && hy < 4096.0f))
        return 0;                           /* także NaN; TNL obcina do okna z zapasem */
    *x0 = (int)(lx + 4096.0f) - 4096 - 1;
    *y0 = (int)(ly + 4096.0f) - 4096 - 1;
    *x1 = (int)(hx + 4096.0f) - 4096 + 2;
    *y1 = (int)(hy + 4096.0f) - 4096 + 2;
    if (*x0 < s->l) *x0 = s->l;
    if (*y0 < s->t) *y0 = s->t;
    if (*x1 > s->r) *x1 = s->r;
    if (*y1 > s->b) *y1 = s->b;
    return zb_clip(zb, x0, y0, x1, y1);
}

/* Płaszczyzna z = z0 + A (x - x0) + B (y - y0) przez trzy wierzchołki i gradient
 * (|A| + |B|) w jednostkach Z16 na piksel. 0: zdegenerowany (pole poniżej 0,5 px). */
static inline int zb_plane(const float *a, const float *b, const float *c, float *A, float *B,
                           float *g16)
{
    float ex = a[0] - c[0], ey = a[1] - c[1], ez = a[2] - c[2];
    float fx = b[0] - c[0], fy = b[1] - c[1], fz = b[2] - c[2];
    float cc = ex * fy - ey * fx;
    if (!(cc >= 1.0f || cc <= -1.0f))
        return 0;
    *A = (ez * fy - ey * fz) / cc;
    *B = (ex * fz - ez * fx) / cc;
    *g16 = ((*A < 0 ? -*A : *A) + (*B < 0 ? -*B : *B)) * 65535.0f;
    return *g16 < 1e9f;                     /* także NaN */
}

/* Zapas trójkąta w jednostkach Z16. */
static inline int zb_slack(float g16)
{
    return ZB_MARGIN + (int)(g16 * (1.0f / 256)) + 1;
}

static inline unsigned zb_floor16(float z, int slack)
{
    float v = z * 65535.0f;
    int i;
    if (!(v > 0.0f)) return 0;
    if (v >= 65535.0f) v = 65535.0f;
    i = (int)v - slack;
    return i > 0 ? (unsigned)i : 0;
}

static inline unsigned zb_ceil16(float z, int slack)
{
    float v = z * 65535.0f;
    if (!(v < 65535.0f)) return 65536 + (unsigned)slack;
    if (v < 0.0f) v = 0.0f;
    return (unsigned)v + 1 + (unsigned)slack;
}

/* Zapis Z trójkątem (dowolna funkcja testu): granica = najmniejsza wartość, jaką trójkąt
 * może zapisać w kafelku. plane_ok = 0: tylko najmniejsze Z wierzchołków. */
static inline void zb_write_tri(struct zbound *zb, const float *a, const float *b, const float *c,
                                const struct zb_rect *s, int plane_ok)
{
    float zmin = a[2], A = 0, B = 0, g16 = 0;
    int x0, y0, x1, y1, tx, ty, plane, slack;
    if (b[2] < zmin) zmin = b[2];
    if (c[2] < zmin) zmin = c[2];
    if (!zb_box(zb, a, b, c, s, &x0, &y0, &x1, &y1))
        return;
    plane = zb_plane(a, b, c, &A, &B, &g16);
    if (!plane && !plane_ok)
        g16 = 0;                            /* prostokąt (linie, punkty): Z stałe */
    else if (!plane || g16 >= ZB_GWRITE) {
        plane = 0;
        g16 = 0;
        zmin = 0.0f;                        /* cienki: układ może zapisać cokolwiek */
    }
    slack = zb_slack(g16);
    plane = plane && plane_ok;
    for (ty = y0 >> ZB_SHIFT; ty <= (y1 - 1) >> ZB_SHIFT; ty++) {
        int py0 = ty << ZB_SHIFT, py1 = py0 + ZB_TILE - 1;
        if (py0 < y0) py0 = y0;
        if (py1 > y1 - 1) py1 = y1 - 1;
        for (tx = x0 >> ZB_SHIFT; tx <= (x1 - 1) >> ZB_SHIFT; tx++) {
            float z = zmin;
            unsigned v;
            if (plane) {
                int px0 = tx << ZB_SHIFT, px1 = px0 + ZB_TILE - 1;
                float m;
                if (px0 < x0) px0 = x0;
                if (px1 > x1 - 1) px1 = x1 - 1;
                m = c[2] + A * ((float)(A > 0 ? px0 : px1) - c[0])
                         + B * ((float)(B > 0 ? py0 : py1) - c[1]);
                if (m > z) z = m;
            }
            v = zb_floor16(z, slack);
            if (zb->lo[ty][tx] > v)
                zb->lo[ty][tx] = (unsigned short)v;
        }
    }
}

/* Zapis Z w prostokącie obejmującym wierzchołki (linie i punkty jako czworokąty). */
static inline void zb_write_box(struct zbound *zb, float lx, float ly, float hx, float hy,
                                float zmin, const struct zb_rect *s)
{
    float a[3], b[3], c[3];
    a[0] = lx; a[1] = ly; a[2] = zmin;
    b[0] = hx; b[1] = hy; b[2] = zmin;
    c[0] = lx; c[1] = hy; c[2] = zmin;
    zb_write_tri(zb, a, b, c, s, 0);
}

/* Diagnostyka (zskip=1): kafelki w obrysie trójkąta, w których dowód przechodzi, kafelki
 * w wierszach obrysu przechodzących w całości (podział na pasy poziome) i wszystkie. */
static inline void zb_count(const struct zbound *zb, const float *a, const float *b, const float *c,
                            const struct zb_rect *s, int strict, unsigned *pass, unsigned *rows,
                            unsigned *total)
{
    float zmax = a[2], A = 0, B = 0, g16 = 0;
    int x0, y0, x1, y1, tx, ty, slack;
    *pass = *rows = *total = 0;
    if (b[2] > zmax) zmax = b[2];
    if (c[2] > zmax) zmax = c[2];
    if (!zb_plane(a, b, c, &A, &B, &g16) || g16 > ZB_GMAX
        || !zb_box(zb, a, b, c, s, &x0, &y0, &x1, &y1))
        return;
    slack = zb_slack(g16);
    for (ty = y0 >> ZB_SHIFT; ty <= (y1 - 1) >> ZB_SHIFT; ty++) {
        int py0 = ty << ZB_SHIFT, py1 = py0 + ZB_TILE - 1;
        if (py0 < y0) py0 = y0;
        if (py1 > y1 - 1) py1 = y1 - 1;
        unsigned rp = 0, rt = 0;
        for (tx = x0 >> ZB_SHIFT; tx <= (x1 - 1) >> ZB_SHIFT; tx++) {
            float z = zmax;
            unsigned v;
            {
                int px0 = tx << ZB_SHIFT, px1 = px0 + ZB_TILE - 1;
                float m;
                if (px0 < x0) px0 = x0;
                if (px1 > x1 - 1) px1 = x1 - 1;
                m = c[2] + A * ((float)(A > 0 ? px1 : px0) - c[0])
                         + B * ((float)(B > 0 ? py1 : py0) - c[1]);
                if (m < z) z = m;
            }
            v = zb_ceil16(z, slack);
            rt++;
            if (strict ? v < zb->lo[ty][tx] : v <= zb->lo[ty][tx])
                rp++;
        }
        *pass += rp;
        *total += rt;
        if (rp == rt)
            *rows += rt;
    }
}

/* 1: w każdym pikselu trójkąta Z fragmentu jest mniejsze (strict) albo nie większe od
 * wartości w buforze. plane_ok = 0: tylko największe Z wierzchołków. */
static inline int zb_proves(const struct zbound *zb, const float *a, const float *b, const float *c,
                            const struct zb_rect *s, int strict, int plane_ok)
{
    float zmax = a[2], A = 0, B = 0, g16 = 0;
    int x0, y0, x1, y1, tx, ty, plane, slack;
    if (b[2] > zmax) zmax = b[2];
    if (c[2] > zmax) zmax = c[2];
    if (!zb_plane(a, b, c, &A, &B, &g16) || g16 > ZB_GMAX
        || !zb_box(zb, a, b, c, s, &x0, &y0, &x1, &y1))
        return 0;
    slack = zb_slack(g16);
    plane = plane_ok;
    for (ty = y0 >> ZB_SHIFT; ty <= (y1 - 1) >> ZB_SHIFT; ty++) {
        int py0 = ty << ZB_SHIFT, py1 = py0 + ZB_TILE - 1;
        if (py0 < y0) py0 = y0;
        if (py1 > y1 - 1) py1 = y1 - 1;
        for (tx = x0 >> ZB_SHIFT; tx <= (x1 - 1) >> ZB_SHIFT; tx++) {
            float z = zmax;
            unsigned v;
            if (plane) {
                int px0 = tx << ZB_SHIFT, px1 = px0 + ZB_TILE - 1;
                float m;
                if (px0 < x0) px0 = x0;
                if (px1 > x1 - 1) px1 = x1 - 1;
                m = c[2] + A * ((float)(A > 0 ? px1 : px0) - c[0])
                         + B * ((float)(B > 0 ? py1 : py0) - c[1]);
                if (m < z) z = m;
            }
            v = zb_ceil16(z, slack);
            if (strict ? v >= zb->lo[ty][tx] : v > zb->lo[ty][tx])
                return 0;
        }
    }
    return 1;
}
#endif
