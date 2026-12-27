/* Pomijanie trójkątów, które nie zakrywają żadnego piksela (empty.h, docs/48).
 *
 * Osobno w poziomie i w pionie: numer przedziału między środkami pikseli dostaje każdy z trzech wierzchołków. Wszystko przed pierwszym
 * pikselem to jeden przedział i wszystko za ostatnim też jeden. Wierzchołek na środku piksela albo tuż obok ma bit EDGE. Trójkąt
 * jest pusty, gdy wszystkie trzy mają ten sam numer bez EDGE. To kosztuje, więc najpierw idzie sito na samych bitach: może
 * przepuścić trójkąt niepotrzebnie albo pominąć pusty, ale decyduje zawsze dokładny rachunek.
 * Współrzędne czytamy jako liczby całkowite: FPU gra mogła zostawić w dowolnym stanie, a SSE w HAL-u nie używamy. */
#include <string.h>
#include "empty.h"

enum { OP_INDEXEDTRIANGLELIST = 3, OP_RENDERSTATE = 8, OP_TRIANGLEFAN_IMM = 23, OP_LINELIST_IMM = 24, OP_INDEXEDTRIANGLELIST2 = 26, OP_STATESET = 39, OP_SETRENDERTARGET = 41,
       RS_ANTIALIAS = 2, RS_FILLMODE = 8, RS_EDGEANTIALIAS = 40, FILL_SOLID = 3 };

#define EDGE   0x8000u
#define NEAR_BITS (0x3B800000u + (EMPTY_MARGIN == 1 ? 0 : EMPTY_MARGIN == 2 ? 0x800000u : 0x1000000u))    /* EMPTY_MARGIN/256 jako float */

_Static_assert(EMPTY_MARGIN == 1 || EMPTY_MARGIN == 2 || EMPTY_MARGIN == 4, "NEAR_BITS");

typedef uint16_t __attribute__((aligned(1), may_alias)) u16u;
typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
#define LD16(p) (*(const u16u *)(p))
#define LD32(p) (*(const u32u *)(p))

/* Dodatnia liczba całkowita do 2047 jako bity float. */
static uint32_t float_bits(uint32_t n)
{
    uint32_t e = 31 - (uint32_t)__builtin_clz(n);

    return (127 + e) << 23 | (n << (23 - e) & 0x7FFFFF);
}

/* Numer przedziału. u: bity współrzędnej, |x| <= 2048; end: bity szerokości albo wysokości celu. */
static uint32_t gap(uint32_t u, uint32_t end)
{
    uint32_t t;

    if (u >= 0x80000000u + NEAR_BITS)
        return 0;                   /* przed pierwszym pikselem */
    if (u >= 0x80000000u || u < NEAR_BITS)
        return EDGE;                /* przy środku piksela 0 */
    if (u >= end)
        return 0x4000;              /* cały piksel za ostatnim */
    t = ((u & 0x7FFFFF) | 0x800000) >> (142 - (u >> 23));       /* 1/256 piksela, w dół; tu x >= 1/256, więc przesunięcie 5-23 */
    return (t >> 8) + 1 + (((((t + EMPTY_MARGIN) & 0xFF) - 2 * EMPTY_MARGIN) >> 16) & EDGE);
}

static __attribute__((noinline)) int same_gap(uint32_t a, uint32_t b, uint32_t c, uint32_t end)
{
    uint32_t g = gap(a, end);

    return !(g & EDGE) && gap(b, end) == g && gap(c, end) == g;
}

/* Jedna oś trzech wierzchołków. Sito: wszystkie znaki ujemne, wszystkie od end w górę albo ta sama część całkowita (bity różnic
 * powyżej ułamka, którego długość zależy od wykładnika; poniżej 1 to nie działa, więc pusty między pikselem 0 i 1 zostaje). */
static inline __attribute__((always_inline)) int axis_empty(const uint8_t *pa, const uint8_t *pb, const uint8_t *pc, uint32_t end)
{
    uint32_t a = LD32(pa), b = LD32(pb), c = LD32(pc);
    uint32_t whole = ((a ^ b) | (a ^ c)) >> ((150 - (a >> 23)) & 31);
    uint32_t out = (a & b & c) | ~(a | b | c | (a - end) | (b - end) | (c - end));

    if (__builtin_expect((int32_t)out >= 0 && whole, 1))
        return 0;
    return same_gap(a, b, c, end);
}

/* Przepisuje n trójkątów po step bajtów z p do o, bez pustych. vtx: wierzchołek o indeksie 0; indeksy od limit leżą poza tablicą i
 * takich trójkątów nie oceniamy. Zwraca, ile zostało. */
static inline __attribute__((always_inline)) uint32_t run(const uint8_t *vtx, uint32_t stride, uint32_t limit, uint32_t w, uint32_t h,
                                                          const uint8_t *p, uint8_t *o, uint32_t n, uint32_t step)
{
    uint8_t *o0 = o;

    for (; n; n--, p += step) {
        uint32_t ab = LD32(p), c = LD16(p + 4), a = ab & 0xFFFF, b = ab >> 16;

        *(u32u *)o = ab;
        if (step == 8)
            *(u32u *)(o + 4) = LD32(p + 4);
        else
            *(u16u *)(o + 4) = (uint16_t)c;
        o += step;
        if (a < limit && b < limit && c < limit) {
            const uint8_t *pa = vtx + a * stride, *pb = vtx + b * stride, *pc = vtx + c * stride;
            if (axis_empty(pa, pb, pc, w) || axis_empty(pa + 4, pb + 4, pc + 4, h))
                o -= step;
        }
    }
    return (uint32_t)(o - o0) / step;
}

/* Całe przejście. stop: przesunięcie w nowym strumieniu, na którym się zatrzymuje, a *src to jego miejsce w starym. */
static int rewrite(const DP2IN *in, const EMPTYIN *e, const DP2WALK *w, uint8_t *buf, uint32_t cap, EMPTYOUT *out, uint32_t stop, uint32_t *src)
{
    const uint8_t *p = in->cmd, *end = p + in->len, *done = p, *vtx;
    uint32_t size, i, n, head, base, left, step, ew, eh;
    int solid = e->solid;
    uint8_t *o0 = buf + ((uintptr_t)(p - buf) & 3), *o = o0;     /* to samo wyrównanie co w grze, dla poleceń _IMM */

    out->cmd = o0;
    out->len = out->tris = out->seen = 0;
    if (!(w->flags & DP2_TRI) || e->w - 1 > 2046 || e->h - 1 > 2046)
        return DP2_SAME;
    if (cap < 4 || in->len > cap - 4)
        return DP2_FULL;
    ew = float_bits(e->w);
    eh = float_bits(e->h);
    for (; p < end; p += size) {
        size = dp2_op_size(p, (uint32_t)(end - p), in->stride);
        n = LD16(p + 2);
        if (p[0] == OP_RENDERSTATE) {
            for (i = 0; i < n; i++) {
                uint32_t id = LD32(p + 4 + i * 8), v = LD32(p + 8 + i * 8);
                if (id == RS_FILLMODE ? v != FILL_SOLID : (id == RS_EDGEANTIALIAS || id == RS_ANTIALIAS) && v)
                    solid = 0;      /* i tak już do końca wywołania */
            }
            continue;
        }
        /* Wierzchołki poleceń _IMM są wyrównane względem adresu, a skrócenie listy przesuwa go o wielokrotność 2. */
        if ((p[0] == OP_TRIANGLEFAN_IMM || p[0] == OP_LINELIST_IMM) && (((uintptr_t)(o + (p - done)) - (uintptr_t)p) & 3)) {
            out->tris = 0;
            return DP2_SAME;
        }
        if (p[0] == OP_STATESET || p[0] == OP_SETRENDERTARGET)
            solid = 0;              /* stan albo rozmiar celu dalej nieznany */
        if (!solid)
            break;
        if ((p[0] != OP_INDEXEDTRIANGLELIST && p[0] != OP_INDEXEDTRIANGLELIST2) || n < EMPTY_MINTRIS)
            continue;
        head = p[0] == OP_INDEXEDTRIANGLELIST ? 4 : 6;
        step = p[0] == OP_INDEXEDTRIANGLELIST ? 8 : 6;
        base = head == 6 ? LD16(p + 4) : 0;
        if (base >= in->nvtx)
            continue;
        vtx = in->vtx + base * in->stride;
        i = (uint32_t)(p - done);
        if (src && stop < (uint32_t)(o - o0) + i)
            break;
        memcpy(o, done, i + head);
        o += i;
        left = step == 8 ? run(vtx, in->stride, in->nvtx - base, ew, eh, p + head, o + head, n, 8)
                         : run(vtx, in->stride, in->nvtx - base, ew, eh, p + head, o + head, n, 6);
        out->seen += n;
        out->tris += n - left;
        if (left) {                 /* puste polecenie znika całe */
            *(u16u *)(o + 2) = (uint16_t)left;
            i = head + left * step;
            if (src && stop < (uint32_t)(o - o0) + i) {
                *src = (uint32_t)(p - in->cmd);
                return DP2_CHANGED;
            }
            o += i;
        }
        done = p + size;
    }
    if (src) {
        i = (uint32_t)(done - in->cmd) + (stop - (uint32_t)(o - o0));
        *src = i < in->len ? i : in->len;
        return DP2_CHANGED;
    }
    if (!out->tris || (o == o0 && done == end)) {   /* pustego strumienia oryginał nie dostaje nigdy */
        out->tris = 0;
        return DP2_SAME;
    }
    memcpy(o, done, (uint32_t)(end - done));
    out->len = (uint32_t)(o + (end - done) - o0);
    return DP2_CHANGED;
}

int empty_drop(const DP2IN *in, const EMPTYIN *e, const DP2WALK *w, uint8_t *buf, uint32_t cap, EMPTYOUT *out)
{
    return rewrite(in, e, w, buf, cap, out, 0, NULL);
}

uint32_t empty_src_offset(const DP2IN *in, const EMPTYIN *e, const DP2WALK *w, uint8_t *buf, uint32_t cap, uint32_t off)
{
    EMPTYOUT out;
    uint32_t src = off;

    rewrite(in, e, w, buf, cap, &out, off, &src);
    return src;
}
