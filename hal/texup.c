/* Dogrywanie tekstur bez zamykania listy, opis w texup.h i docs/45 p. 4. */
#include "dp2.h"
#include "texup.h"

#define OP_RENDERSTATE       8
#define OP_LINELIST_IMM      24
#define OP_TRIANGLEFAN_IMM   23
#define OP_TEXTURESTAGESTATE 25
#define OP_SETPALETTE        30
#define OP_TEXBLT            38
#define OP_STATESET          39
#define OP_SETRENDERTARGET   41
#define OP_CLEAR             42

#define RS_TEXTUREHANDLE 1u
#define TSS_TEXTUREMAP   0u

typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
#define D(p, i) (((u32u *)(p))[i])

static inline uint32_t w16(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

void tu_reset(TEXUP *t, uint32_t mode)
{
    uint32_t i;

    t->mode = mode;
    t->list = 2;
    t->running = 1;
    t->floor = 2;                   /* nic nie wiadomo o tym, co było wcześniej */
    t->active = t->drawn = t->bound = t->bgen = t->gen = t->npatch = t->bytes = t->target[0] = t->target[1] = t->head = t->done = 0;
    for (i = 0; i < 16; i++)
        t->mixed[i] = t->first[i] = 0;
    for (i = 0; i < TU_SEEN; i++)
        t->seen[i].id = 0;
    for (i = 0; i < TU_PAGES; i++)
        t->page[i] = 0;
    for (i = 0; i < TU_NCOUNT; i++)
        t->n[i] = 0;
}

/* Bieżąca lista może używać wszystkiego, więc dziennika do tego miejsca nie trzeba już rozliczać. Ustawione tekstury trzeba
 * zapisać od nowa: gdy oryginał zmieni listę w środku strumienia, przejdą na następną (tu_done). */
static void tu_any(TEXUP *t)
{
    t->floor = t->list;
    t->done = t->head;
    t->bound = t->list - 1;
}

/* Do bieżącej listy trafia operacja 2D. */
void tu_2d(TEXUP *t)
{
    if (t->drawn == t->list)
        t->mixed[t->list & 15] = t->list;
}

/* Po tu_any uruchomiona lista jest dla kopii w trakcie rysowania zawsze za stara, więc mixed starszych list nie ma znaczenia. */
void tu_lists(TEXUP *t, uint32_t list, int lost)
{
    uint32_t n = list - t->list, i;

    for (i = 0; i < n && i < 16; i++)
        t->first[(list - i) & 15] = t->head;
    t->list = list;
    if (lost)
        tu_any(t);
}

/* Pamięć n poziomów jako najwyżej TU_RANGES zakresów; przerwy do TU_GAP i nadmiar idą do środka, czyli za dużo, nigdy za mało. */
uint32_t tu_ranges(const TUSURF *s, uint32_t n, uintptr_t *lo, uintptr_t *hi)
{
    uint32_t l, i, nr = 0;

    for (l = 0; l < n; l++) {
        uintptr_t a = (uintptr_t)s->bits[l], b = a + s->pitch[l] * s->h[l];
        if (a == b)
            continue;
        for (i = 0; i < nr && (a > hi[i] + TU_GAP || b + TU_GAP < lo[i]); i++)
            ;
        if (i == nr && nr < TU_RANGES) {
            lo[nr] = a;
            hi[nr++] = b;
            continue;
        }
        if (i == nr)
            i = nr - 1;
        if (a < lo[i])
            lo[i] = a;
        if (b > hi[i])
            hi[i] = b;
    }
    return nr;
}

/* Bieżąca lista używa tekstury (celu rysowania, kopii w karcie). */
static inline void use(TEXUP *t, uint32_t handle)
{
    t->log[t->head++ & (TU_LOG - 1)] = handle;
}

void tu_range(TEXUP *t, const uint8_t *a, uint32_t size, uint32_t list)
{
    uint32_t p, n;

    if (!size)
        return;
    p = (uint32_t)((uintptr_t)a >> 10);
    n = (uint32_t)(((uintptr_t)a + size - 1) >> 10) - p + 1;
    for (n = n < TU_PAGES ? n : TU_PAGES; n; n--, p++)
        if (t->page[p % TU_PAGES] < list)
            t->page[p % TU_PAGES] = list;
}

static inline TUREC *slot(TEXUP *t, uintptr_t e)
{
    return &t->seen[((uint32_t)(e >> 3) * 2654435761u) >> 16 & (TU_SEEN - 1)];
}

/* Wpis ustępuje miejsca: jego pamięć zostaje oznaczona na stronach. Starsze listy są skończone. */
static void push(TEXUP *t, const TUREC *q)
{
    uint32_t i;

    if (q->id && q->list >= t->running)
        for (i = 0; i < q->nr; i++)
            tu_range(t, (const uint8_t *)q->lo[i], (uint32_t)(q->hi[i] - q->lo[i]), q->list);
}

/* Lista list używa tekstury z wpisu e. */
static void mark(TEXUP *t, const TUOPS *ops, void *u, uintptr_t e, uint32_t list)
{
    TUREC *q = slot(t, e), c;
    uint32_t i, n;
    TUSURF s;

    if (!e)
        return;
    if (q->id == e && q->gen == t->gen) {
        q->list = list;
        return;
    }
    if (!ops->describe(u, e, &s)) {
        tu_any(t);
        return;
    }
    c.nr = s.video ? tu_ranges(&s, s.levels, c.lo, c.hi) : 0;
    n = q->id == e && q->nr == c.nr;
    for (i = 0; n && i < c.nr; i++)
        n = q->lo[i] == c.lo[i] && q->hi[i] == c.hi[i];
    if (!n)
        push(t, q);
    q->id = e;
    q->gen = t->gen;
    q->list = list;
    q->nr = c.nr;
    for (i = 0; i < c.nr; i++) {
        q->lo[i] = c.lo[i];
        q->hi[i] = c.hi[i];
    }
}

void tu_settle(TEXUP *t, const TUOPS *ops, void *u)
{
    uint32_t list = t->running, head = t->head, i;

    if (t->list - list > 15)
        list = t->list - 15;
    if ((int32_t)(t->first[list & 15] - t->done) > 0)
        t->done = t->first[list & 15];              /* wcześniejsze listy są skończone */
    if (head - t->done > TU_LOG)
        tu_any(t);                                  /* najstarsze użycia już nadpisane */
    for (i = t->done; i != head; i++) {
        while (list != t->list && (int32_t)(t->first[(list + 1) & 15] - i) <= 0)
            list++;
        mark(t, ops, u, ops->entry(u, t->log[i & (TU_LOG - 1)]), list);
    }
    t->done = head;
}

/* Ostatnia lista, która używa pamięci n poziomów celu. */
static uint32_t last_use(const TEXUP *t, const TUSURF *d, uint32_t n)
{
    uintptr_t lo[TU_RANGES], hi[TU_RANGES];
    uint32_t nr = tu_ranges(d, n, lo, hi), used = t->floor, i, j, k, p;

    for (i = 0; i < nr; i++) {
        p = (uint32_t)(lo[i] >> 10);
        k = (uint32_t)((hi[i] - 1) >> 10) - p + 1;
        for (k = k < TU_PAGES ? k : TU_PAGES; k; k--, p++)
            if (t->page[p % TU_PAGES] > used)
                used = t->page[p % TU_PAGES];
    }
    for (k = 0; k < TU_SEEN; k++) {
        const TUREC *q = &t->seen[k];
        if (!q->id || q->list <= used)
            continue;
        for (i = 0; i < q->nr; i++)
            for (j = 0; j < nr; j++)
                if (q->lo[i] < hi[j] && lo[j] < q->hi[i])
                    used = q->list;
    }
    return used;
}

void tu_start(TEXUP *t)
{
    if (t->active)
        return;
    t->active = 1;
    tu_any(t);
}

uint32_t tu_last(const TEXUP *t, const uint8_t *p, uint32_t size)
{
    TUSURF s;

    s.bits[0] = (uint8_t *)p;
    s.pitch[0] = size;
    s.h[0] = 1;
    return last_use(t, &s, 1);
}

/* Na liście z operacją 2D za trójkątem układ potrafi stanąć, gdy procesor pisze do pamięci karty (docs/07, przyczyna B).
 * Do floor włącznie nie wiadomo, co jest w listach, a used nie musi pochodzić z tu_last (texblt.c). */
int tu_ready(const TEXUP *t, uint32_t used)
{
    return t->mode >= 2 && used < t->running && t->floor < t->running && t->mixed[t->running & 15] != t->running;
}

void tu_moved(TEXUP *t, uintptr_t e)
{
    TUREC *q = slot(t, e);

    if (q->id == e) {
        push(t, q);
        q->id = 0;
    }
    t->bound = 0;                   /* ustawiona tekstura: bieżąca lista użyje jej pod nowym adresem */
}

typedef struct RECT4 { int32_t l, t, r, b; } RECT4;

/* Jedno TEXBLT rozłożone na poziomy celu. */
typedef struct TUMAP {
    TUSURF d, s;
    RECT4 q[TU_LEVELS];             /* prostokąt w źródle */
    int32_t x[TU_LEVELS], y[TU_LEVELS];
    uint32_t n, skip;               /* ile poziomów i od którego w źródle */
} TUMAP;

/* 0: rodzaj tekstury albo prostokąt, którego sami nie kopiujemy. */
static int tu_map(const TUOPS *ops, void *u, uintptr_t de, uintptr_t se, const uint8_t *c, TUMAP *m)
{
    RECT4 r = { (int32_t)D(c, 4), (int32_t)D(c, 5), (int32_t)D(c, 6), (int32_t)D(c, 7) };
    int32_t x = (int32_t)D(c, 2), y = (int32_t)D(c, 3);
    TUSURF *d = &m->d, *s = &m->s;
    uint32_t skip = 0, l;

    if (!ops->describe(u, de, d) || !ops->describe(u, se, s) || !d->plain || !s->plain || !d->video || s->video
        || d->bpp != s->bpp || !d->levels || !s->levels || x < 0 || y < 0 || r.l < 0 || r.t < 0 || r.l >= r.r || r.t >= r.b)
        return 0;
    /* Cel mniejszy od źródła (gra zmniejszyła szczegółowość): pierwszy poziom źródła o tym rozmiarze. */
    while (skip < s->levels && (s->w[skip] != d->w[0] || s->h[skip] != d->h[0])) {
        skip++;
        r.l >>= 1;
        r.t >>= 1;
        r.r >>= 1;
        r.b >>= 1;
    }
    if (skip == s->levels)
        return 0;
    m->skip = skip;
    m->n = s->levels - skip < d->levels ? s->levels - skip : d->levels;
    for (l = 0; l < m->n; l++) {
        if (r.l >= r.r || r.t >= r.b || (uint32_t)r.r > s->w[l + skip] || (uint32_t)r.b > s->h[l + skip]
            || (uint32_t)(x + r.r - r.l) > d->w[l] || (uint32_t)(y + r.b - r.t) > d->h[l]
            || s->w[l + skip] * s->bpp / 8 > s->pitch[l + skip] || d->w[l] * d->bpp / 8 > d->pitch[l])
            return 0;
        m->q[l] = r;
        m->x[l] = x;
        m->y[l] = y;
        r.l >>= 1;
        r.t >>= 1;
        r.r = ((r.r - 1) >> 1) + 1;
        r.b = ((r.b - 1) >> 1) + 1;
        x >>= 1;
        y >>= 1;
    }
    return 1;
}

static const uint8_t *map_src(const TUMAP *m, uint32_t l)
{
    return m->s.bits[l + m->skip] + (uint32_t)m->q[l].t * m->s.pitch[l + m->skip] + (uint32_t)m->q[l].l * (m->s.bpp / 8);
}

static void wrote(const TUOPS *ops, void *u, uintptr_t de, uintptr_t se, const TUMAP *m)
{
    uint32_t l;

    if (!ops->wrote)
        return;
    if (!m) {
        ops->wrote(u, de, 0, 0, 0, 0, 0, 0, 0);
        return;
    }
    for (l = 0; l < m->n; l++) {
        uint32_t w = (uint32_t)(m->q[l].r - m->q[l].l), h = (uint32_t)(m->q[l].b - m->q[l].t);
        ops->wrote(u, de, se, l, map_src(m, l), m->s.pitch[l + m->skip], w * (m->s.bpp / 8), h,
                   w == m->d.w[l] && h == m->d.h[l]);
    }
}

/* Jedna kopia. Zwraca TU_COPIED albo powód, dla którego zostaje oryginałowi. */
static int upload(TEXUP *t, const TUOPS *ops, void *u, uintptr_t de, uintptr_t se, const TUMAP *m)
{
    uint32_t l, used, at = m->d.bpp / 8;

    tu_settle(t, ops, u);
    used = last_use(t, &m->d, m->n);
    if (used > t->running)          /* bieżąca albo czekająca lista */
        return TU_BUSY;
    if (!ops->idle(u)) {
        if (tu_ready(t, used)) {    /* zapis w trakcie rysowania */
            t->n[TU_DIRECT]++;
        } else {
            if (!ops->wait(u))
                return TU_TIMEOUT;
            t->n[TU_WAITED]++;
        }
    }
    for (l = 0; l < m->n; l++) {
        uint32_t bytes = (uint32_t)(m->q[l].r - m->q[l].l) * at, rows = (uint32_t)(m->q[l].b - m->q[l].t);
        ops->copy(u, m->d.bits[l] + (uint32_t)m->y[l] * m->d.pitch[l] + (uint32_t)m->x[l] * at, m->d.pitch[l],
                  map_src(m, l), m->s.pitch[l + m->skip], bytes, rows);
        t->bytes += bytes * rows;
    }
    ops->link(u, de, se);
    return TU_COPIED;
}

static int palette_set(const uint32_t *pal, uint32_t n, uint32_t handle)
{
    if (n > TU_PALS)
        return 1;
    while (n--)
        if (pal[n] == handle)
            return 1;
    return 0;
}

int tu_stream(TEXUP *t, const TUOPS *ops, void *u, uint8_t *cmd, uint32_t len, uint32_t stride, DP2WALK *w)
{
    uint32_t at = 0, i, j, n, pal[TU_PALS], npal = 0;
    int texblt = 0;
    TUMAP m;

    t->npatch = 0;
    if (w->flags == ~0u) {
        tu_any(t);
        return -1;
    }
    /* Zostają ustawione także w następnych listach, a ustawiony uchwyt może dostać nową teksturę. */
    if (t->active && (t->bound != t->list || t->bgen != t->gen)) {
        for (i = 0; i < 3; i++)
            use(t, ops->bound(u, i));
        for (i = 0; i < 2; i++)
            use(t, t->target[i]);
        t->bound = t->list;
        t->bgen = t->gen;
    }
    for (j = 0; ; j++) {
        uint8_t *p;
        if (j == DP2_MAXSTATE && w->nstate > j) {   /* rzadko: dalszy ciąg trzeba przejrzeć osobno */
            at += (w->state[j - 1] & ~DP2_DREW) + dp2_op_size(p = cmd + at + (w->state[j - 1] & ~DP2_DREW), ~0u, stride);
            t->drawn = t->list;
            dp2_walk(cmd + at, len - at, stride, w);
            j = 0;
        }
        if (j >= w->nstate)
            break;
        p = cmd + at + (w->state[j] & ~DP2_DREW);
        n = w16(p + 2);
        if (p[0] == OP_TEXTURESTAGESTATE) {         /* dwa najczęstsze bez skoku przez tablicę */
            for (i = 0; t->active && i < n; i++)
                if (w16(p + 6 + i * 8) == TSS_TEXTUREMAP)
                    use(t, D(p + 4, i * 2 + 1));
            continue;
        }
        if (p[0] == OP_RENDERSTATE) {
            for (i = 0; t->active && i < n; i++)
                if (D(p + 4, i * 2) == RS_TEXTUREHANDLE)
                    use(t, D(p + 4, i * 2 + 1));
            continue;
        }
        if (w->state[j] & DP2_DREW)
            t->drawn = t->list;
        if (p[0] == OP_TEXBLT)
            tu_start(t);            /* gdy to pierwszy raz, kopie z tego strumienia zostają oryginałowi */
        switch (p[0]) {
        case OP_SETRENDERTARGET:
            for (i = 0; i < n * 2; i++) {
                if (D(p + 4, i))    /* 0: zostaje poprzedni */
                    t->target[i & 1] = D(p + 4, i);
                use(t, D(p + 4, i));
            }
            break;
        case OP_STATESET:           /* zapamiętany blok stanów może ustawić dowolną teksturę */
            tu_any(t);
            break;
        case OP_CLEAR:
            tu_2d(t);
            break;
        case OP_TEXBLT:
            for (i = 0; i < n; i++) {
                uint8_t *c = p + 4 + i * 36;
                uintptr_t de = ops->entry(u, D(c, 0)), se = ops->entry(u, D(c, 1));
                int r;
                texblt++;
                if (!de || !se)
                    continue;       /* oryginał też nic z tym nie robi */
                if (ops->touch)
                    ops->touch(u, de);
                r = tu_map(ops, u, de, se, c, &m);
                wrote(ops, u, de, se, r ? &m : 0);
                if (t->npatch == TU_PATCH)
                    r = TU_MANY;
                else if (palette_set(pal, npal, D(c, 0)) || palette_set(pal, npal, D(c, 1)))
                    r = TU_PALETTE;
                else
                    r = r ? upload(t, ops, u, de, se, &m) : TU_FORMAT;
                t->n[r]++;
                if (r == TU_COPIED) {
                    t->patch[t->npatch].p = c + 4;
                    t->patch[t->npatch++].src = D(c, 1);
                    D(c, 1) = 0;
                    continue;
                }
                /* Zostaje oryginałowi. Oznaczenia pilnują kolejności z następnymi kopiami do tych samych miejsc. */
                tu_2d(t);           /* kopia w pamięci karty idzie do listy */
                use(t, D(c, 0));
                use(t, D(c, 1));
            }
            break;
        case OP_SETPALETTE:         /* {paleta, flagi, powierzchnia}; oryginał wykona to dopiero po naszych kopiach */
            for (i = 0; i < n; i++, npal++)
                if (npal < TU_PALS)
                    pal[npal] = D(p + 4, i * 3 + 2);
            break;
        }
    }
    if (w->flags & DP2_DRAW)
        t->drawn = t->list;
    return texblt;
}

/* Oryginał zmienił listę w środku strumienia, na przykład przed kopią, którą mu oddaliśmy. Nie wiadomo, w którym miejscu,
 * ale nowe listy mogą używać tylko tego, co poprzednia miała od swojego początku: tekstur ustawionych wcześniej i tych
 * z tego strumienia. Wszystko to przechodzi na najnowszą. Uznanie, że używa ona wszystkiego, oddawałoby oryginałowi także
 * następną kopię, ta znów zmieniałaby listę i tak w każdej klatce. */
static void split(TEXUP *t, uint32_t list)
{
    uint32_t from = t->first[t->list & 15], n = list - t->list, i;

    if (t->bound != t->list) {      /* w tym strumieniu było tu_any: zapis nie jest pełny */
        tu_lists(t, list, 1);
        return;
    }
    tu_lists(t, list, 0);
    for (i = 0; i < 16; i++)
        if ((int32_t)(t->first[i] - from) > 0)
            t->first[i] = from;
    if ((int32_t)(t->done - from) > 0)
        t->done = from;             /* rozliczone na poprzednią liczą się jeszcze raz */
    for (i = 0; i < n && i < 16; i++)
        t->mixed[(list - i) & 15] = list - i;       /* kolejności operacji 2D i trójkątów też nie znamy */
}

void tu_done(TEXUP *t, uint32_t list)
{
    while (t->npatch) {
        t->npatch--;
        D(t->patch[t->npatch].p, 0) = t->patch[t->npatch].src;
    }
    if (list != t->list)
        split(t, list);
}
