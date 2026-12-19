/* Sortowanie grup nieprzezroczystych trójkątów. Współrzędne po TNL
 * w pikselach i głębokość w [0,1]. Każda grupa zaczyna się pełnym stanem.
 * Porządek względem wcześniejszej grupy można odwrócić tylko przy rozłącznych
 * prostokątach lub rozłącznych zakresach Z z zapasem na zaokrąglenia. */
#ifndef TGL_FRONT_H
#define TGL_FRONT_H

#define FRONT_MAX 96
struct front_box {
    float lo[3], hi[3];
    unsigned begin, end;
};

static inline void front_extend(struct front_box *b, const float *v)
{
    int k;
    for (k = 0; k < 3; k++) {
        if (v[k] < b->lo[k]) b->lo[k] = v[k];
        if (v[k] > b->hi[k]) b->hi[k] = v[k];
    }
}

static inline int front_disjoint(const struct front_box *a, const struct front_box *b)
{
    return a->hi[0] + 2 < b->lo[0] || b->hi[0] + 2 < a->lo[0]
        || a->hi[1] + 2 < b->lo[1] || b->hi[1] + 2 < a->lo[1]
        || a->hi[2] + 3.0f/65535 < b->lo[2] || b->hi[2] + 3.0f/65535 < a->lo[2];
}

/* Przesuwamy grupę do przodu, najwyżej do pierwszej zależności. Nie używamy
 * qsort, bo relacja rozłączności nie jest przechodnia. Zwraca liczbę ruchów. */
static inline unsigned front_order(const struct front_box *boxes, unsigned n, unsigned *order)
{
    unsigned i, j, k, moved = 0;
    for (i = 0; i < n; i++) {
        const struct front_box *b = boxes+i;
        for (j = k = i; k > 0; k--) {
            const struct front_box *p = boxes + order[k-1];
            if (!front_disjoint(p, b))
                break;
            if (p->lo[2] + p->hi[2] > b->lo[2] + b->hi[2])
                j = k-1;
        }
        if (j != i) {
            moved++;
            for (k = i; k > j; k--)
                order[k] = order[k-1];
        }
        order[j] = i;
    }
    return moved;
}
#endif
