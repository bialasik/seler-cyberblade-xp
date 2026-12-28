/* Wcześniejszy start układu przy Direct3D, opis w kick.h i docs/46. */
#include "kick.h"

void kick_reset(KICK *k, uint32_t on, uint32_t min, uint32_t gap, uint32_t poll, uint32_t worth)
{
    k->on = on;
    k->min = min;
    k->gap = gap;
    k->poll = poll;
    k->worth = worth;
    k->t = k->wait = k->started = k->busy = k->awake = k->frames = k->syncs = k->drawn = k->sync = k->show = k->from = 0;
    k->parts[0] = k->parts[1] = k->parts[2] = k->parts[3] = 1;
}

void kick_note(KICK *k, const KICKRING *r, int kind, int had, uint32_t cycles)
{
    if (!kick_empty(r)) {
        k->drawn = 1;
        return;
    }
    /* Po naszym starcie pierścień jest pusty, a DrawPrimitives2 z samymi stanami nic do niego nie dodaje: to nie synchronizacja. */
    if (kind == KICK_DRAW ? !had : !k->drawn)
        return;
    k->drawn = 0;
    if (k->awake || cycles >= k->worth)     /* obudzona opcja skraca czekanie, więc jego długość nie może jej uśpić */
        k->sync = 1;
}

void kick_frame(KICK *k)
{
    k->syncs += k->sync;
    k->sync = 0;
    if (++k->frames < KICK_WINDOW)
        return;
    k->awake = k->syncs * 2 >= KICK_WINDOW;
    k->frames = k->syncs = 0;
}

uint32_t kick_try(KICK *k, const KICKOPS *ops, int closed, uint32_t now)
{
    KICKRING r;
    uint32_t bytes = 1;

    if (!k->on)
        return 0;
    ops->ring(&r);
    if (r.first == r.cur) {
        if (!(k->awake || k->show) || r.at < r.begin || r.at > r.end || (bytes = r.at - r.begin) < k->min || !bytes)
            return 0;
    } else if (!closed) {
        return 0;
    }
    if (now - k->t < k->wait || !ops->allowed())
        return 0;
    k->t = now;
    if (!ops->ready()) {
        k->wait = k->poll;
        k->busy++;
        return 0;
    }
    if (r.first == r.cur) {
        ops->close();
        ops->ring(&r);              /* przy dwóch buforach zamknięcie samo uruchamia listę */
        k->show = 0;
    }
    if (r.first != r.cur)
        ops->start();
    k->wait = k->gap;
    k->started++;
    return bytes;
}

void kick_end(KICK *k, const KICKOPS *ops)
{
    KICKRING r;
    uint32_t n = k->from ? ops->lists(k->from) : 1;     /* po pełnym obrocie pierścienia wyjdzie mniej: tylko krótsza kolejka */

    ops->ring(&r);
    k->from = r.cur;
    k->parts[3] = k->parts[2];
    k->parts[2] = k->parts[1];
    k->parts[1] = k->parts[0];
    k->parts[0] = n == ~0u ? 1 : n;
}

int kick_behind(const KICK *k, const KICKOPS *ops)
{
    KICKRING r;
    uint32_t mine = k->from ? ops->lists(k->from) : ~0u, waiting;

    if (mine == ~0u)
        return 0;
    ops->ring(&r);
    waiting = ops->lists(r.first);
    return waiting != ~0u && waiting >= mine;
}

void kick_trim(KICK *k, const KICKOPS *ops, uint32_t maxq)
{
    KICKRING r;
    uint32_t n, i, left = 0;

    ops->ring(&r);
    if (!maxq || (n = ops->lists(r.first)) == ~0u)
        return;
    for (i = 0; i < maxq && i < 4; i++)
        left += k->parts[i];
    for (; n && n >= left; n--)     /* z dozwolonych klatek rusza tylko pierwsza lista najstarszej */
        ops->start();
}

void kick_present(KICK *k, const KICKOPS *ops, uint32_t maxq)
{
    kick_end(k, ops);
    k->show = maxq && ops->allowed();
    if (k->show)
        kick_trim(k, ops, maxq);
}
