/* G5, docs/09. Profil pojedynczego strumienia rysowania, tak jak tgl_prof.
 * Próbka opisuje odstęp między dwiema zamianami buforów. Pole liczymy po
 * obcięciu geometrii przez TNL, przed testami Z i alfa, z powtórzeniami. */
#include <stdlib.h>
#include "tgl.h"
#include "overdraw.h"

struct od_grid od_grid;
struct od_stats od_current;

#define BUCKETS 512
#define TOP 2
struct layer {
    DWORD tex, blend, width, height, flags;
    DWORD tris;
    double area, zero;
};
struct sample {
    DWORD kick, finish, finishes, dropped;
    double area[4]; /* bez mieszania: 0-1 / 2 tekstury; z mieszaniem: cel ONE / reszta */
    double eligible, cut;
    DWORD candidates, affected;
    struct layer top[TOP];
    struct od_stats od;
    struct { double area, ns; DWORD tris, extra; } strips[2];     /* jedna i dwie tekstury */
};

static struct sample *samples;
static struct layer table[BUCKETS];
static struct sample current;
static DWORD count;
static unsigned long long kick0, finish0;
static DWORD finishes0;

void coverage_tri(int group, DWORD tex, DWORD blend, DWORD width, DWORD height,
                  DWORD flags, float area, int zero)
{
    DWORD i, k;
    struct layer *l;
    if (count >= FRAME_SAMPLES)
        return;
    current.area[group] += area;
    if (group < 2)
        return;
    k = (tex * 31 + blend * 17 + flags) % BUCKETS;
    for (i = 0; i < BUCKETS; i++) {
        l = &table[(k + i) % BUCKETS];
        if (!l->tris) {
            l->tex = tex;
            l->blend = blend;
            l->width = width;
            l->height = height;
            l->flags = flags;
        } else if (l->tex != tex || l->blend != blend || l->flags != flags ||
                   l->width != width || l->height != height)
            continue;
        l->tris++;
        l->area += area;
        if (zero)
            l->zero += area;
        return;
    }
    current.dropped++;
}

void coverage_corners(float area, float fraction)
{
    if (fraction < 0)
        return;
    current.candidates++;
    current.eligible += area;
    if (fraction > 0) {
        current.affected++;
        current.cut += fraction * area;
    }
}

/* coverage=4: trójkąt, który reguła z texstrip.h podzieliłaby na pasy (docs/41). */
void coverage_strips(int two, float area, float ns, int extra)
{
    if (count >= FRAME_SAMPLES)
        return;
    current.strips[two].area += area;
    current.strips[two].ns += ns;
    current.strips[two].tris++;
    current.strips[two].extra += (DWORD)extra;
}

void coverage_frame(DWORD cycles_ms)
{
    DWORD i;
    if (!samples && tgl_prof.frames == 1)
        samples = calloc(FRAME_SAMPLES, sizeof *samples);
    if (!samples || count >= FRAME_SAMPLES)
        return;
    if (tgl_prof.frames > 1 && cycles_ms) {
        current.kick = (DWORD)((tgl_prof.t[TP_KICKWAIT] - kick0) * 1000 / cycles_ms);
        current.finish = (DWORD)((tgl_prof.t[TP_FINISH] - finish0) * 1000 / cycles_ms);
        current.finishes = tgl_prof.n[TP_FINISH] - finishes0;
        for (i = 0; i < BUCKETS; i++) {
            struct layer *l = &table[i];
            if (l->area > current.top[0].area) {
                current.top[1] = current.top[0];
                current.top[0] = *l;
            } else if (l->area > current.top[1].area)
                current.top[1] = *l;
        }
        if (tgl_cfg.coverage == 3)
            current.od = od_current;
        samples[count++] = current;
    }
    if (tgl_cfg.coverage == 3) {
        od_reset(&od_grid, count);
        ZeroMemory(&od_current, sizeof od_current);
    }
    kick0 = tgl_prof.t[TP_KICKWAIT];
    finish0 = tgl_prof.t[TP_FINISH];
    finishes0 = tgl_prof.n[TP_FINISH];
    ZeroMemory(&current, sizeof current);
    ZeroMemory(table, sizeof table);
}

void coverage_log(void)
{
    DWORD i;
    for (i = 0; i < count; i++) {
        struct sample *s = &samples[i];
        struct layer *a = &s->top[0], *b = &s->top[1];
        if (tgl_cfg.coverage == 3) {
            struct od_stats *d = &s->od;
            tgl_log("overdraw %lu %u %u %u %u %u %u %u %u %u %u %u %u %u %u",
                    i, d->color, d->depth, d->again, d->clears,
                    d->world, d->rejected, d->replaced, d->ties,
                    d->blend, d->hidden, d->checked, d->empty, d->uncertain, d->outside);
        }
        if (tgl_cfg.coverage == 4)
            tgl_log("strips %lu %lu %lu %lu %lu %lu %lu %lu %lu", i,
                    s->strips[0].tris, s->strips[0].extra, (DWORD)s->strips[0].area, (DWORD)(s->strips[0].ns / 1000),
                    s->strips[1].tris, s->strips[1].extra, (DWORD)s->strips[1].area, (DWORD)(s->strips[1].ns / 1000));
        if (tgl_cfg.coverage == 2)
            tgl_log("corners %lu %lu %lu %lu %lu", i, s->candidates, s->affected,
                    (DWORD)s->eligible, (DWORD)s->cut);
        tgl_log("cover %lu %lu %lu %lu %lu %lu %lu %lu %lu"
                " %lu %08lx %lu %lu %lx %lu %lu %lu"
                " %lu %08lx %lu %lu %lx %lu %lu %lu",
                i, s->kick, s->finish, s->finishes, s->dropped,
                (DWORD)s->area[0], (DWORD)s->area[1], (DWORD)s->area[2], (DWORD)s->area[3],
                a->tex, a->blend, a->width, a->height, a->flags, a->tris, (DWORD)a->area, (DWORD)a->zero,
                b->tex, b->blend, b->width, b->height, b->flags, b->tris, (DWORD)b->area, (DWORD)b->zero);
    }
    free(samples);
    samples = NULL;
    count = 0;
}
