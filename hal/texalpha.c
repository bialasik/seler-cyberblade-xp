/* Nieprzezroczyste tekstury, opis w texalpha.h i docs/46. */
#include "texalpha.h"

typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
typedef uint16_t __attribute__((aligned(1), may_alias)) u16u;

void ta_reset(TEXALPHA *t)
{
    uint32_t i, k;

    for (i = 0; i < TA_SETS; i++)
        for (k = 0; k < TA_WAYS; k++)
            t->rec[i][k].at = 0;
}

static TAREC *set_of(TEXALPHA *t, uintptr_t at)
{
    return t->rec[((uint32_t)(at >> 4) * 2654435761u) >> 16 & (TA_SETS - 1)];
}

static TAREC *find(TEXALPHA *t, uintptr_t at)
{
    TAREC *s = set_of(t, at);
    uint32_t k;

    for (k = 0; k < TA_WAYS; k++)
        if (s[k].at == at)
            return &s[k];
    return 0;
}

/* Miejsce na nowy wpis: wolne, potem takie, które i tak nic nie daje. */
static TAREC *claim(TEXALPHA *t, uintptr_t at, uint32_t stream)
{
    TAREC *s = set_of(t, at), *r = 0;
    uint32_t k;

    for (k = 0; k < TA_WAYS && s[k].at; k++)
        if (!r && !s[k].full)
            r = &s[k];
    if (k < TA_WAYS)
        r = &s[k];
    if (!r)
        r = &s[stream % TA_WAYS];
    r->at = at;
    r->full = r->asked = r->puts = 0;
    return r;
}

void ta_lose(TEXALPHA *t, uintptr_t at)
{
    TAREC *r = at ? find(t, at) : 0;

    if (r && r->full) {
        r->full = 0;
        t->n[TA_LOST]++;
    }
}

void ta_free(TEXALPHA *t, uintptr_t at)
{
    TAREC *r = at ? find(t, at) : 0;

    if (r)
        r->at = 0;
}

/* Czy wszystkie teksele mają pełną alfę. Zwykle o przezroczystości rozstrzyga pierwszy wiersz, który ją ma. */
static int scan(TEXALPHA *t, uint32_t mask, const uint8_t *s, uint32_t sp, uint32_t bytes, uint32_t rows)
{
    uint32_t y, x, a = mask;

    for (y = 0; y < rows && (a & mask) == mask; y++, s += sp) {
        for (x = 0; x + 16 <= bytes; x += 16)
            a &= *(const u32u *)(s + x) & *(const u32u *)(s + x + 4) & *(const u32u *)(s + x + 8) & *(const u32u *)(s + x + 12);
        for (; x + 4 <= bytes; x += 4)
            a &= *(const u32u *)(s + x);
        if (x < bytes)                              /* ostatni teksel 16-bitowy */
            a &= *(const u16u *)(s + x) | 0xFFFF0000u;
    }
    t->credit -= (int32_t)(bytes * y);
    t->n[TA_BYTES] += bytes * y;
    return (a & mask) == mask;
}

void ta_put(TEXALPHA *t, uintptr_t at, uint32_t mask, const uint8_t *src, uint32_t sp, uint32_t bytes, uint32_t rows,
            int whole, uint32_t stream)
{
    TAREC *r = at ? find(t, at) : 0;

    if (!at)
        return;
    if (!mask || (!whole && (!r || !r->full))) {    /* kawałek niczego nie mówi o reszcie, której nie znamy */
        if (r)
            r->full = 0;
        return;
    }
    if (!r)
        r = claim(t, at, stream);
    if (r->puts < 255)
        r->puts++;
    r->full = 0;
    r->stream = stream;
    if (t->credit <= 0 || (r->puts > TA_ONCE && !r->asked)) {
        t->n[TA_SKIPPED]++;
        return;
    }
    r->full = (uint8_t)scan(t, mask, src, sp, bytes, rows);
    t->n[r->full ? TA_FULL : TA_ALPHA]++;
}

int ta_opaque(TEXALPHA *t, uintptr_t at, uint32_t stream)
{
    TAREC *r = at ? find(t, at) : 0;

    if (!r)
        return 0;
    r->asked = 1;
    return r->full && r->stream != stream;
}
