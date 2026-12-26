/* Wgrywanie tekstur przez Blt bez zatrzymywania układu, opis w texblt.h i docs/46. */
#include "texblt.h"

#define NOPAGE ~0u

void tb_reset(TEXBLT *b, uint8_t *pool, uint8_t *ram, uint32_t npages, uint32_t list)
{
    uint32_t i;

    b->pool = pool;
    b->ram = ram;
    b->npages = !pool || !ram ? 0 : npages < TB_PAGES ? npages : TB_PAGES;
    b->nres = b->forced = b->moved = 0;
    for (i = 0; i < TB_RES; i++)
        b->res[i].entry = 0;
    for (i = 0; i < TB_PAGES; i++) {
        b->owned[i] = 0;
        b->used[i] = list;
    }
    for (i = 0; i < TB_NCOUNT; i++)
        b->n[i] = 0;
}

/* Miejsce, którego ostatnio używa lista used, wolno teraz zapisywać procesorem. */
static int ready(TEXUP *t, const TUOPS *tu, void *u, uint32_t used)
{
    return tu_ready(t, used) || (used <= t->running && tu->idle(u));
}

/* Doprowadza do tego czekaniem; bieżącej listy nie zamyka. */
static int reach(TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, uint32_t used)
{
    uint32_t n;

    if (used >= t->list)
        return 0;
    for (n = 0; used > t->running; n++)
        if (n > 15 || !ops->next(u))
            return 0;
    return tu_ready(t, used) || tu->wait(u);
}

static uint8_t *res_mem(const TEXBLT *b, const TBRES *r) { return b->pool + r->page * TB_PAGE; }
static uint8_t *res_ram(const TEXBLT *b, const TBRES *r) { return b->ram + r->page * TB_PAGE; }

static uint32_t res_used(TEXBLT *b, TEXUP *t, const TBRES *r)
{
    return tu_last(t, res_mem(b, r), r->pitch * r->rows);
}

/* Tekstura wyprowadza się z puli; used: ostatnia lista, która czyta ją stamtąd. */
static void res_free(TEXBLT *b, TBRES *r, uint32_t used)
{
    uint32_t i;

    for (i = r->page; i < r->page + r->npages; i++) {
        b->owned[i] = 0;
        b->used[i] = used;
    }
    r->entry = 0;
    b->nres--;
}

static void go_home(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, TBRES *r, uint32_t used)
{
    tu->copy(u, r->home, r->pitch, r->copy ? res_ram(b, r) : res_mem(b, r), r->pitch, r->bytes, r->rows);
    ops->move(u, r->entry, r->home);
    tu_moved(t, r->entry);
    res_free(b, r, used);
}

/* n kolejnych stron bez mieszkańca, używanych najdawniej. */
static uint32_t find_pages(const TEXBLT *b, uint32_t n, uint32_t *used)
{
    uint32_t p, i, best = NOPAGE;

    for (p = 0; p + n <= b->npages; p++) {
        uint32_t max = 0;
        for (i = 0; i < n && !b->owned[p + i]; i++)
            if (b->used[p + i] > max)
                max = b->used[p + i];
        if (i < n) {
            p += i;
            continue;
        }
        if (best == NOPAGE || max < *used) {
            best = p;
            *used = max;
        }
    }
    return best;
}

/* Odsyła do domu teksturę najdawniej wgrywaną, jeśli jej dom jest wolny. */
static int evict(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, const TBRES *keep, uint32_t age)
{
    TBRES *r = 0;
    uint32_t i;

    for (i = 0; i < TB_RES; i++) {
        TBRES *q = &b->res[i];
        if (q->entry && q != keep && q->copy && t->list - q->stamp >= age && (!r || q->stamp < r->stamp)
            && ready(t, tu, u, q->home_used))
            r = q;
    }
    if (!r || !ops->alive(u, r->entry, r->key, r->home))
        return 0;
    go_home(b, t, tu, ops, u, r, res_used(b, t, r));
    b->n[TB_EVICTED]++;
    return 1;
}

static void put(TEXBLT *b, const TUOPS *tu, void *u, const TBUP *q, uint8_t *mem, TBRES *r)
{
    tu->copy(u, mem + q->at, q->pitch, q->src, q->sp, q->bytes, q->rows);
    if (r)
        tu->copy(u, res_ram(b, r) + q->at, q->pitch, q->src, q->sp, q->bytes, q->rows);
}

int tb_upload(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, const TBUP *q)
{
    TBRES *r = tb_find(b, q->key), *s;
    uint8_t *cur = r ? res_mem(b, r) : q->bits;
    uint32_t size = q->pitch * q->height, n = (size + TB_PAGE - 1) / TB_PAGE, used, free_used = 0, page = NOPAGE, i, best;
    int full = !q->at && q->bytes == q->width && q->rows == q->height;

    tu_settle(t, tu, u);
    used = tu_last(t, cur + q->at, q->pitch * (q->rows - 1) + q->bytes);
    if (ready(t, tu, u, used)) {
        put(b, tu, u, q, cur, r);
        b->n[TB_INPLACE]++;
        goto stamp;
    }
    /* Cała tekstura: dowolne wolne miejsce. */
    if (full && q->entry) {
        used = tu_last(t, cur, size);
        if (r && ready(t, tu, u, r->home_used))
            goto home;
        /* Gdy gra i tak ciągle każe odsyłać tekstury do domu, przeprowadzki nic nie dają. */
        if (b->npages && b->nres < TB_RES && !(b->forced > 16 && b->forced * 4 > b->moved)) {
            page = find_pages(b, n, &free_used);
            if ((page == NOPAGE || !ready(t, tu, u, free_used)) && evict(b, t, tu, ops, u, r, 1))
                page = find_pages(b, n, &free_used);
            if (page != NOPAGE && ready(t, tu, u, free_used))
                goto pool;
        }
        /* Czekanie na miejsce, które zwolni się najwcześniej. */
        best = used;
        if (r && r->home_used < best)
            best = r->home_used;
        if (page != NOPAGE && free_used < best)
            best = free_used;
        if (reach(t, tu, ops, u, best)) {
            b->n[TB_WAITED]++;
            if (best == used) {
                put(b, tu, u, q, cur, r);
                b->n[TB_INPLACE]++;
                goto stamp;
            }
            if (r && best == r->home_used)
                goto home;
            goto pool;
        }
    } else if (reach(t, tu, ops, u, used)) {
        put(b, tu, u, q, cur, r);
        b->n[TB_WAITED]++;
        b->n[TB_INPLACE]++;
        goto stamp;
    }
    if (r)
        tb_home(b, t, tu, ops, u, q->key);
    b->n[TB_LEFT]++;
    return 0;

home:
    put(b, tu, u, q, q->bits, 0);
    ops->move(u, q->entry, q->bits);
    tu_moved(t, q->entry);
    res_free(b, r, used);
    b->moved++;
    b->n[TB_MOVED]++;
    return 1;

pool:
    for (s = b->res; s->entry; s++)
        ;
    s->entry = q->entry;
    s->key = q->key;
    s->home = q->bits;
    s->home_used = r ? r->home_used : used;
    s->page = page;
    s->npages = n;
    s->bytes = q->width;
    s->pitch = q->pitch;
    s->rows = q->height;
    s->copy = 1;
    for (i = page; i < page + n; i++)
        b->owned[i] = 1;
    b->nres++;
    put(b, tu, u, q, res_mem(b, s), s);
    ops->move(u, q->entry, res_mem(b, s));
    tu_moved(t, q->entry);
    if (r)
        res_free(b, r, used);
    b->moved++;
    b->n[TB_MOVED]++;
    /* Mało miejsca na następne wgranie: tekstura dawno niezmieniana wraca do domu, a jej strony zwolnią się, zanim będą potrzebne. */
    s->stamp = t->list;
    page = find_pages(b, n, &free_used);
    if (page == NOPAGE || !tu_ready(t, free_used))
        evict(b, t, tu, ops, u, s, 4);
    return 1;

stamp:
    if (r)
        r->stamp = t->list;
    return 1;
}

void tb_home(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, void *key)
{
    uint32_t i;
    int drained = 0, ok = 0;

    for (i = 0; b->nres && i < TB_RES; i++) {
        TBRES *r = &b->res[i];
        if (!r->entry || (key && r->key != key))
            continue;
        if (!drained) {
            tu_settle(t, tu, u);
            ok = ops->drain(u);
            drained = 1;
        }
        if (ops->alive(u, r->entry, r->key, r->home))
            go_home(b, t, tu, ops, u, r, ok ? t->running : t->list);
        else
            res_free(b, r, t->list);
        if (key)
            b->forced++;
        b->n[TB_HOMED]++;
    }
}

void tb_forget(TEXBLT *b, TEXUP *t, const TBOPS *ops, void *u, void *key)
{
    uint32_t i;

    for (i = 0; b->nres && i < TB_RES; i++) {
        TBRES *r = &b->res[i];
        if (!r->entry || (key && r->key != key))
            continue;
        if (ops->alive(u, r->entry, r->key, r->home))
            ops->move(u, r->entry, r->home);
        tu_moved(t, r->entry);
        res_free(b, r, t->list);
    }
}

void tb_touch(TEXBLT *b, uintptr_t entry)
{
    uint32_t i;

    for (i = 0; b->nres && i < TB_RES; i++)
        if (b->res[i].entry == entry)
            b->res[i].copy = 0;
}
