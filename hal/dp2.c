/* Poprawki strumienia poleceń DrawPrimitives2, zanim dostanie go oryginał (dp2.h): bez zbędnego mieszania
 * (dp2_opaque, docs/44, krok 3) i z trójkątami w zakresie współrzędnych układu (dp2_guard, na końcu pliku, docs/45).
 *
 * dp2_opaque:
 * Mieszanie SRCALPHA/INVSRCALPHA przy alfie 255 daje samą barwę źródła, ale układ i tak czyta cel.
 * Gdy stopień 0 nie ma tekstury (albo jest wyłączony), oryginał wyłącza całe teksturowanie, więc
 * alfa piksela to interpolowana alfa wierzchołków: 255, gdy mają ją wszystkie. Takie trójkąty
 * rysujemy z ALPHABLENDENABLE=0. Oryginał gasi dithering tylko przy włączonym mieszaniu, więc razem
 * z mieszaniem gasimy DITHERENABLE; inaczej wróciłby i zmienił obraz. */
#include <string.h>
#include "dp2.h"

/* Numery poleceń, stanów i wartości z DDK DirectX 7 (d3dhal.h, d3dtypes.h). */
enum {
    OP_POINTS = 1, OP_INDEXEDLINELIST = 2, OP_INDEXEDTRIANGLELIST = 3, OP_RENDERSTATE = 8,
    OP_LINELIST = 15, OP_LINESTRIP = 16, OP_INDEXEDLINESTRIP = 17, OP_TRIANGLELIST = 18,
    OP_TRIANGLESTRIP = 19, OP_INDEXEDTRIANGLESTRIP = 20, OP_TRIANGLEFAN = 21,
    OP_INDEXEDTRIANGLEFAN = 22, OP_TRIANGLEFAN_IMM = 23, OP_LINELIST_IMM = 24,
    OP_TEXTURESTAGESTATE = 25, OP_INDEXEDTRIANGLELIST2 = 26, OP_INDEXEDLINELIST2 = 27,
    OP_VIEWPORTINFO = 28, OP_WINFO = 29, OP_SETPALETTE = 30, OP_UPDATEPALETTE = 31, OP_ZRANGE = 32,
    OP_TEXBLT = 38, OP_STATESET = 39, OP_SETPRIORITY = 40, OP_SETRENDERTARGET = 41, OP_CLEAR = 42, OP_SETTEXLOD = 43
};
enum {
    RS_TEXTUREHANDLE = 1, RS_SRCBLEND = 19, RS_DESTBLEND = 20, RS_TEXTUREMAPBLEND = 21,
    RS_SHADEMODE = 9, RS_DITHERENABLE = 26, RS_ALPHABLENDENABLE = 27, RS_EDGEANTIALIAS = 40,
    TSS_TEXTUREMAP = 0, TSS_COLOROP = 1, TOP_DISABLE = 1, BLEND_SRCALPHA = 5, BLEND_INVSRCALPHA = 6
};

static uint32_t rd16(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

static uint32_t rd32(const uint8_t *p)
{
    return rd16(p) | rd16(p + 2) << 16;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* Wierzchołki poleceń _IMM leżą w strumieniu od adresu podzielnego przez 4. */
static uint32_t up4(const uint8_t *p, uint32_t n)
{
    return n + (uint32_t)(-(uintptr_t)(p + n) & 3);
}

/* Długość polecenia, tak jak przesuwa się po strumieniu oryginał; 0: nieznane. left >= 4. */
static uint32_t op_size(const uint8_t *p, uint32_t left, uint32_t stride)
{
    uint32_t n = rd16(p + 2);

    switch (p[0]) {
    case OP_POINTS:
    case OP_INDEXEDLINELIST:        return 4 + n * 4;
    case OP_INDEXEDTRIANGLELIST:
    case OP_RENDERSTATE:
    case OP_TEXTURESTAGESTATE:
    case OP_ZRANGE:
    case OP_SETPRIORITY:
    case OP_SETRENDERTARGET:
    case OP_SETTEXLOD:              return 4 + n * 8;
    case OP_LINELIST:
    case OP_LINESTRIP:
    case OP_TRIANGLELIST:
    case OP_TRIANGLESTRIP:
    case OP_TRIANGLEFAN:            return 6;
    case OP_INDEXEDLINESTRIP:       return 8 + n * 2;
    case OP_INDEXEDTRIANGLESTRIP:
    case OP_INDEXEDTRIANGLEFAN:     return 10 + n * 2;
    case OP_TRIANGLEFAN_IMM:        return up4(p, up4(p, 8) + (n + 2) * stride);
    case OP_LINELIST_IMM:           return up4(p, up4(p, 4) + n * 2 * stride);
    case OP_INDEXEDTRIANGLELIST2:   return 6 + n * 6;
    case OP_INDEXEDLINELIST2:       return 6 + n * 4;
    case OP_VIEWPORTINFO:           return 20;
    case OP_WINFO:                  return 12;
    case OP_SETPALETTE:
    case OP_STATESET:               return 4 + n * 12;
    case OP_UPDATEPALETTE:          return left < 12 ? 0 : 12 + rd16(p + 10) * 4;
    case OP_TEXBLT:                 return 4 + n * 36;
    case OP_CLEAR:                  return 20 + n * 16;
    }
    return 0;
}

static int alpha255(const DP2IN *in, uint32_t i)
{
    return i < in->nvtx && in->vtx[i * in->stride + 0x13] == 0xFF;
}

static int range255(const DP2IN *in, uint32_t first, uint32_t n)
{
    if (first > in->nvtx || n > in->nvtx - first)
        return 0;
    while (n--)
        if (!alpha255(in, first++))
            return 0;
    return 1;
}

/* Czy wszystkie wierzchołki polecenia mają alfę 255; *tris: liczba trójkątów. 0 także dla linii
 * i punktów, których nie ruszamy. */
static int prim_opaque(const DP2IN *in, const uint8_t *p, uint32_t *tris)
{
    uint32_t n = rd16(p + 2), base, i, k;
    const uint8_t *v;

    *tris = n;
    switch (p[0]) {
    case OP_INDEXEDTRIANGLELIST:
        for (v = p + 4, i = 0; i < n; i++, v += 8)
            for (k = 0; k < 6; k += 2)
                if (!alpha255(in, rd16(v + k)))
                    return 0;
        return 1;
    case OP_TRIANGLELIST:
        return range255(in, rd16(p + 4), n * 3);
    case OP_TRIANGLESTRIP:
    case OP_TRIANGLEFAN:
        return range255(in, rd16(p + 4), n + 2);
    case OP_INDEXEDTRIANGLESTRIP:
    case OP_INDEXEDTRIANGLEFAN:
    case OP_INDEXEDTRIANGLELIST2:
        base = rd16(p + 4);
        k = p[0] == OP_INDEXEDTRIANGLELIST2 ? n * 3 : n + 2;
        for (v = p + 6, i = 0; i < k; i++, v += 2)
            if (!alpha255(in, base + rd16(v)))
                return 0;
        return 1;
    case OP_TRIANGLEFAN_IMM:
        for (v = p + up4(p, 8), i = 0; i < n + 2; i++, v += in->stride)
            if (v[0x13] != 0xFF)
                return 0;
        return 1;
    }
    return 0;
}

static int is_draw(uint8_t op)
{
    return op == OP_POINTS || op == OP_INDEXEDLINELIST || op == OP_INDEXEDTRIANGLELIST
        || (op >= OP_LINELIST && op <= OP_LINELIST_IMM)
        || op == OP_INDEXEDTRIANGLELIST2 || op == OP_INDEXEDLINELIST2;
}

/* Zmiana stanu tak, jak przyjmie ją oryginał: wartość równą zapamiętanej pomija, a uchwyt
 * tekstury ma dwie takie pamięci (RENDERSTATE i TEXTURESTAGESTATE). Przy wątpliwości stan
 * wychodzi „z teksturą”, czyli bez zmian w strumieniu. */
static void render_state(DP2STATE *s, uint32_t id, uint32_t v)
{
    switch (id) {
    case RS_TEXTUREHANDLE:
        if (s->rs_tex != v) {
            s->rs_tex = v;
            s->tex = v != 0;
            if (v)
                s->tss_tex = v;
        }
        break;
    case RS_TEXTUREMAPBLEND:
        if (s->mapblend != v) {
            s->mapblend = v;
            s->colorop = TOP_DISABLE + 1;       /* ustawia działanie stopnia 0, nigdy DISABLE */
        }
        break;
    case RS_SRCBLEND:         s->src = v; break;
    case RS_DESTBLEND:        s->dst = v; break;
    case RS_DITHERENABLE:     s->dither = v; break;
    case RS_ALPHABLENDENABLE: s->blend = v; break;
    case RS_EDGEANTIALIAS:    s->edge = v; break;
    }
}

static void stage_state(DP2STATE *s, uint32_t stage, uint32_t id, uint32_t v)
{
    if (stage)
        return;
    if (id == TSS_TEXTUREMAP && s->tss_tex != v) {
        s->tss_tex = v;
        s->tex = v != 0;
    } else if (id == TSS_COLOROP) {
        s->colorop = v;
    }
}

static int blend_useless(const DP2STATE *s)
{
    return s->blend && s->src == BLEND_SRCALPHA && s->dst == BLEND_INVSRCALPHA && !s->edge
        && (!s->tex || s->colorop == TOP_DISABLE);
}

typedef struct WALK {
    const uint8_t *done;            /* dotąd przepisane */
    uint8_t *o, *end;               /* miejsce zapisu i koniec bufora */
    DP2OUT *out;
} WALK;

/* Przepisuje strumień do p i dokłada ALPHABLENDENABLE i DITHERENABLE. */
static int insert(WALK *w, const uint8_t *p, uint32_t blend, uint32_t dither)
{
    uint32_t n = (uint32_t)(p - w->done);

    if (w->out->nins >= DP2_MAXINS || n + DP2_INSLEN > (uint32_t)(w->end - w->o))
        return 0;
    memcpy(w->o, w->done, n);
    w->o += n;
    w->done = p;
    w->out->ins[w->out->nins++] = (uint32_t)(w->o - w->out->cmd);
    wr32(w->o, OP_RENDERSTATE | 2u << 16);
    wr32(w->o + 4, RS_ALPHABLENDENABLE);
    wr32(w->o + 8, blend);
    wr32(w->o + 12, RS_DITHERENABLE);
    wr32(w->o + 16, dither);
    w->o += DP2_INSLEN;
    return 1;
}

int dp2_opaque(const DP2IN *in, const DP2STATE *start, uint8_t *buf, uint32_t cap, DP2OUT *out)
{
    const uint8_t *p = in->cmd, *end = p + in->len;
    DP2STATE s = *start;
    uint32_t i, n, size, tris, rest;
    WALK w;
    int off = 0;                    /* oryginał ma teraz wyłączone mieszanie, a gra włączone */

    out->nins = out->prims = out->tris = out->len = 0;
    if (cap < 4)
        return DP2_FULL;
    /* Wstawki mają długość podzielną przez 4, więc wyrównanie poleceń _IMM zostaje. */
    out->cmd = buf + ((uintptr_t)(p - buf) & 3);
    w.done = p;
    w.o = out->cmd;
    w.end = buf + cap;
    w.out = out;
    while (p < end) {
        uint32_t left = (uint32_t)(end - p);
        int restore = 0, want = 0;

        size = left < 4 ? 0 : op_size(p, left, in->stride);
        if (!size || size > left || p[0] == OP_STATESET)    /* blok stanów zmienia stan poza strumieniem */
            return DP2_UNKNOWN;
        n = rd16(p + 2);
        if (p[0] == OP_RENDERSTATE) {
            for (i = 0; off && i < n; i++) {
                uint32_t id = rd32(p + 4 + i * 8);
                restore |= id == RS_ALPHABLENDENABLE || id == RS_DITHERENABLE;
            }
        } else if (is_draw(p[0])) {
            if (n) {
                want = blend_useless(&s) && prim_opaque(in, p, &tris);
                restore = !want;
                if (want) {
                    out->prims++;
                    out->tris += tris;
                }
            }
        } else if (p[0] != OP_TEXTURESTAGESTATE) {
            restore = 1;            /* Clear, kopia tekstury, zmiana celu: ze stanem gry */
        }
        if (want && !off) {
            if (!insert(&w, p, 0, 0))
                return DP2_FULL;
            off = 1;
        } else if (restore && off) {
            if (!insert(&w, p, s.blend, s.dither))
                return DP2_FULL;
            off = 0;
        }
        if (p[0] == OP_RENDERSTATE)
            for (i = 0; i < n; i++)
                render_state(&s, rd32(p + 4 + i * 8), rd32(p + 8 + i * 8));
        else if (p[0] == OP_TEXTURESTAGESTATE)
            for (i = 0; i < n; i++)
                stage_state(&s, rd16(p + 4 + i * 8), rd16(p + 6 + i * 8), rd32(p + 8 + i * 8));
        p += size;
    }
    if (!out->nins)
        return DP2_SAME;
    if (off && !insert(&w, end, s.blend, s.dither))
        return DP2_FULL;
    rest = (uint32_t)(end - w.done);
    if (rest > (uint32_t)(w.end - w.o))
        return DP2_FULL;
    memcpy(w.o, w.done, rest);
    out->len = (uint32_t)(w.o + rest - out->cmd);
    return DP2_CHANGED;
}

uint32_t dp2_src_offset(const DP2OUT *out, uint32_t off)
{
    uint32_t i, sub = 0;

    for (i = 0; i < out->nins && out->ins[i] < off; i++)
        sub += off - out->ins[i] < DP2_INSLEN ? off - out->ins[i] : DP2_INSLEN;
    return off - sub;
}

/* ---- Pas ochronny (dp2_guard, docs/45) ----
 *
 * Układ staje na trójkącie, którego wierzchołek leży dalej niż ok. 2050 pikseli od początku ekranu (2049 jeszcze
 * rysuje, 2056 już nie). HAL zgłasza zakres -2048..2047 i runtime do niego przycina to, co sam przekształca, ale
 * wierzchołków gotowych (XYZRHW) z gry nie rusza. Takie trójkąty przycinamy tutaj. */

#define GUARD_MIN  (-2048.0f)
#define GUARD_MAX  2047.0f
#define GUARD_BITS 0x45000000u          /* 2048.0f: do tej wartości bez zmian, bo runtime sam daje -2048 */
#define MAXSTRIDE  128u

typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
typedef float __attribute__((aligned(1), may_alias)) f32u;

#define LD(p)  (*(const u32u *)(p))
#define F(v, i) (((f32u *)(v))[i])

/* Bit 31, gdy x albo y wychodzi poza zakres (także nieskończoność i NaN). Bez skoków i bez FPU. */
static inline uint32_t off_bits(const uint8_t *v)
{
    return (GUARD_BITS - (LD(v) & 0x7FFFFFFFu)) | (GUARD_BITS - (LD(v + 4) & 0x7FFFFFFFu));
}

static int any_off(const uint8_t *v, uint32_t n, uint32_t stride)
{
    uint32_t bad = 0;

    while (n--) {
        bad |= off_bits(v);
        v += stride;
    }
    return (int)(bad >> 31);
}

static int is_imm(uint8_t op)
{
    return op == OP_TRIANGLEFAN_IMM || op == OP_LINELIST_IMM;
}

/* Ile wierzchołków w poleceniu i i-ty z nich (numer w tablicy; w _IMM numer w samym poleceniu). */
static uint32_t vcount(const uint8_t *p)
{
    uint32_t n = rd16(p + 2);

    if (!n)
        return 0;
    switch (p[0]) {
    case OP_TRIANGLELIST:
    case OP_INDEXEDTRIANGLELIST:
    case OP_INDEXEDTRIANGLELIST2:   return n * 3;
    case OP_TRIANGLESTRIP:
    case OP_TRIANGLEFAN:
    case OP_INDEXEDTRIANGLESTRIP:
    case OP_INDEXEDTRIANGLEFAN:
    case OP_TRIANGLEFAN_IMM:        return n + 2;
    case OP_LINELIST:
    case OP_INDEXEDLINELIST:
    case OP_INDEXEDLINELIST2:
    case OP_LINELIST_IMM:           return n * 2;
    case OP_LINESTRIP:
    case OP_INDEXEDLINESTRIP:       return n + 1;
    }
    return 0;
}

static uint32_t vindex(const uint8_t *p, uint32_t i)
{
    switch (p[0]) {
    case OP_TRIANGLELIST:
    case OP_TRIANGLESTRIP:
    case OP_TRIANGLEFAN:
    case OP_LINELIST:
    case OP_LINESTRIP:              return rd16(p + 4) + i;
    case OP_INDEXEDTRIANGLELIST:    return rd16(p + 4 + i / 3 * 8 + i % 3 * 2);
    case OP_INDEXEDLINELIST:        return rd16(p + 4 + i * 2);
    case OP_INDEXEDTRIANGLESTRIP:
    case OP_INDEXEDTRIANGLEFAN:
    case OP_INDEXEDTRIANGLELIST2:
    case OP_INDEXEDLINESTRIP:
    case OP_INDEXEDLINELIST2:       return rd16(p + 4) + rd16(p + 6 + i * 2);
    }
    return i;
}

static const uint8_t *imm_vtx(const uint8_t *p)
{
    return p + up4(p, p[0] == OP_TRIANGLEFAN_IMM ? 8 : 4);
}

/* Czy polecenie rysuje coś poza zakresem. Numerów spoza tablicy nie oceniamy: oryginał też ich nie sprawdza. */
static int op_off(const DP2IN *in, const uint8_t *p)
{
    uint32_t i, k, n = vcount(p), bad = 0;

    if (is_imm(p[0]))
        return any_off(imm_vtx(p), n, in->stride);
    if (p[0] == OP_POINTS) {
        for (i = 0, n = rd16(p + 2); i < n; i++) {
            uint32_t cnt = rd16(p + 4 + i * 4), first = rd16(p + 6 + i * 4);
            if (first < in->nvtx)
                bad |= (uint32_t)any_off(in->vtx + first * in->stride,
                                         cnt < in->nvtx - first ? cnt : in->nvtx - first, in->stride);
        }
        return bad != 0;
    }
    for (i = 0; i < n; i++) {
        k = vindex(p, i);
        if (k < in->nvtx)
            bad |= off_bits(in->vtx + k * in->stride);
    }
    return (int)(bad >> 31);
}

/* 1: w strumieniu jest coś do przycięcia. Zawsze sprawdza długości wszystkich poleceń, więc dalej można im ufać. Koszt najwyżej proporcjonalny do rysowanych wierzchołków: całą tablicę
 * przegląda tylko wtedy, gdy polecenia używają co najmniej tylu wierzchołków, ile ich w niej jest. */
static int guard_need(const DP2IN *in)
{
    const uint8_t *p, *end = in->cmd + in->len;
    uint32_t refs = 0, size;
    int bad = 0;

    for (p = in->cmd; p < end; p += size) {
        size = end - p < 4 ? 0 : op_size(p, (uint32_t)(end - p), in->stride);
        if (!size || size > (uint32_t)(end - p))
            return DP2_UNKNOWN;
        if (is_imm(p[0])) {
            bad |= op_off(in, p);
        } else {
            refs += p[0] == OP_POINTS ? rd16(p + 2) : vcount(p);
        }
    }
    if (bad || !refs)
        return bad;
    if (refs >= in->nvtx)
        return any_off(in->vtx, in->nvtx, in->stride);
    for (p = in->cmd; p < end; p += op_size(p, (uint32_t)(end - p), in->stride))
        if (is_draw(p[0]) && !is_imm(p[0]) && op_off(in, p))
            return 1;
    return 0;
}

typedef struct GUARD {
    const DP2IN *in;
    WALK w;
    uint8_t *run;                   /* otwarte INDEXEDTRIANGLELIST z trójkątami bez zmian albo NULL */
    uint32_t cols, texf;            /* słowa koloru za rhw i liczba współrzędnych na teksturę */
    int flat;
} GUARD;

/* Punkt na odcinku od a (w zakresie) do b, w miejscu t. Kolory liniowo na ekranie, tekstury z perspektywą. */
static void lerp(const GUARD *g, uint8_t *o, const uint8_t *a, const uint8_t *b, float t)
{
    uint32_t i, k, stride = g->in->stride;
    float wa = F(a, 3), wb = F(b, 3), w = wa + (wb - wa) * t;
    int persp = wa > 0 && wb > 0 && w > 0;

    for (i = 0; i < 4; i++)
        F(o, i) = F(a, i) + (F(b, i) - F(a, i)) * t;
    for (i = 0; i < g->cols * 4; i++) {
        k = 16 + i;
        o[k] = (uint8_t)(int)((float)a[k] + ((float)b[k] - (float)a[k]) * t + 0.5f);
    }
    for (i = 4 + g->cols; i < stride / 4; i++) {
        float ua = F(a, i), ub = F(b, i);
        F(o, i) = persp ? (ua * wa + (ub * wb - ua * wa) * t) / w : ua + (ub - ua) * t;
    }
}

/* Przycina wielokąt (n wierzchołków w poly[0]) do zakresu; zwraca liczbę wierzchołków w poly[*at].
 * line: odcinek, bez krawędzi zamykającej. */
static uint32_t clip(const GUARD *g, uint8_t poly[2][10][MAXSTRIDE], uint32_t n, int line, int *at)
{
    uint32_t stride = g->in->stride, i, m;
    int side, cur = 0;

    for (side = 0; side < 4 && n; side++) {
        int c = side >> 1, hi = side & 1;
        float lim = hi ? GUARD_MAX : GUARD_MIN;
        uint8_t (*s)[MAXSTRIDE] = poly[cur], (*d)[MAXSTRIDE] = poly[!cur];

        for (i = m = 0; i < n; i++) {
            uint32_t j = i + 1 < n ? i + 1 : 0;
            float a = F(s[i], c), b = F(s[j], c);
            int ina = hi ? a <= lim : a >= lim, inb = hi ? b <= lim : b >= lim;

            if (ina)
                memcpy(d[m++], s[i], stride);
            if (ina != inb && !(line && !j)) {      /* zawsze od punktu w zakresie: wspólna krawędź bez szpar */
                if (ina)
                    lerp(g, d[m], s[i], s[j], (lim - a) / (b - a));
                else
                    lerp(g, d[m], s[j], s[i], (lim - b) / (a - b));
                F(d[m++], c) = lim;
            }
        }
        n = m;
        cur = !cur;
    }
    *at = cur;
    return n;
}

static int room(GUARD *g, uint32_t n)
{
    return n <= (uint32_t)(g->w.end - g->w.o);
}

/* Trójkąty albo odcinek jako polecenie z wierzchołkami w strumieniu. */
static int emit_imm(GUARD *g, uint8_t op, const uint8_t *v, uint32_t nv, uint32_t step)
{
    uint8_t *o = g->w.o, *q;
    uint32_t i, stride = g->in->stride, at = up4(o, op == OP_TRIANGLEFAN_IMM ? 8 : 4);

    g->run = NULL;
    if (!room(g, at + nv * stride))
        return 0;
    memset(o, 0, at);
    if (op == OP_TRIANGLEFAN_IMM)
        wr32(o + 4, 0xFFFFFFFFu);   /* wszystkie krawędzie widoczne (siatka) */
    o[0] = op;
    i = op == OP_TRIANGLEFAN_IMM ? nv - 2 : nv / 2;
    o[2] = (uint8_t)i;
    o[3] = (uint8_t)(i >> 8);
    for (i = 0, q = o + at; i < nv; i++, q += stride, v += step)
        memcpy(q, v, stride);
    g->w.o = q;
    return 1;
}

static int emit_tri(GUARD *g, const uint32_t *k)
{
    uint8_t *o;
    uint32_t n, i;

    if (k[0] > 0xFFFF || k[1] > 0xFFFF || k[2] > 0xFFFF)
        return 0;
    if (!g->run) {
        if (!room(g, 4))
            return 0;
        g->run = g->w.o;
        wr32(g->run, OP_INDEXEDTRIANGLELIST);
        g->w.o += 4;
    }
    if (!room(g, 8))
        return 0;
    o = g->w.o;
    for (i = 0; i < 3; i++) {
        o[i * 2] = (uint8_t)k[i];
        o[i * 2 + 1] = (uint8_t)(k[i] >> 8);
    }
    o[6] = 0;
    o[7] = 7;                       /* wszystkie krawędzie widoczne (siatka) */
    g->w.o += 8;
    n = rd16(g->run + 2) + 1;
    g->run[2] = (uint8_t)n;
    g->run[3] = (uint8_t)(n >> 8);
    return 1;
}

/* Nieskończoność, NaN i wartości od 2^64: przycinanie nie dałoby z nich sensownego punktu. */
static int sane2(const uint8_t *v)
{
    return (LD(v) & 0x7FFFFFFFu) < 0x5F800000u && (LD(v + 4) & 0x7FFFFFFFu) < 0x5F800000u;
}

/* Jedno polecenie rysowania z czymś poza zakresem, trójkąt po trójkącie w tej samej kolejności. */
static int expand(GUARD *g, const uint8_t *p)
{
    const DP2IN *in = g->in;
    const uint8_t *base = is_imm(p[0]) ? imm_vtx(p) : in->vtx;
    uint32_t n = rd16(p + 2), i, j, c, nv = p[0] == OP_POINTS ? 0 : 3, stride = in->stride;
    uint32_t limit = is_imm(p[0]) ? vcount(p) : in->nvtx;
    uint8_t poly[2][10][MAXSTRIDE];
    int at;

    g->run = NULL;
    switch (p[0]) {
    case OP_LINELIST: case OP_INDEXEDLINELIST: case OP_INDEXEDLINELIST2: case OP_LINELIST_IMM:
    case OP_LINESTRIP: case OP_INDEXEDLINESTRIP:
        nv = 2;
    }
    if (!nv) {                      /* punkty: zostają te w zakresie, kolejnymi grupami */
        for (i = 0; i < n; i++) {
            uint32_t cnt = rd16(p + 4 + i * 4), first = rd16(p + 6 + i * 4);
            for (j = 0; j < cnt; j++) {
                uint32_t k = first + j, len = 0;
                while (j + len < cnt && !(k + len < in->nvtx && off_bits(in->vtx + (k + len) * stride) >> 31))
                    len++;
                if (!len)
                    continue;
                if (!room(g, 8))
                    return 0;
                wr32(g->w.o, OP_POINTS | 1u << 16);
                wr32(g->w.o + 4, len | (k & 0xFFFF) << 16);
                g->w.o += 8;
                j += len;
            }
        }
        return 1;
    }
    for (i = 0; i < n; i++) {
        uint32_t k[3] = { i * nv, i * nv + 1, i * nv + 2 };     /* listy */
        uint32_t bad = 0;

        switch (p[0]) {
        case OP_LINESTRIP: case OP_INDEXEDLINESTRIP:
            k[0] = i;
            k[1] = i + 1;
            break;
        case OP_TRIANGLESTRIP: case OP_INDEXEDTRIANGLESTRIP:
            k[0] = i;
            k[1] = i + 1 + (i & 1);
            k[2] = i + 2 - (i & 1);
            break;
        case OP_TRIANGLEFAN: case OP_INDEXEDTRIANGLEFAN: case OP_TRIANGLEFAN_IMM:
            k[0] = i + 1;
            k[1] = i + 2;
            k[2] = 0;
            break;
        }
        for (j = c = 0; j < nv; j++) {
            k[j] = vindex(p, k[j]);
            if (k[j] < limit)
                bad |= off_bits(base + k[j] * stride);
            else
                c = 1;
        }
        if (c) {                    /* numer spoza tablicy: jak w oryginale, bez oceny */
            if (nv == 3 && !emit_tri(g, k))
                return 0;
            continue;
        }
        if (!(bad >> 31) && nv == 3 && !is_imm(p[0])) {
            if (!emit_tri(g, k))
                return 0;
            continue;
        }
        for (j = c = 0; j < nv; j++) {
            const uint8_t *v = base + k[j] * stride;
            uint8_t *d = poly[0][nv == 3 ? (j + 1) % 3 : j];    /* wachlarz: trójkąt i = (i+1, i+2, 0) */
            c |= !sane2(v);
            memcpy(d, v, stride);
            if (g->flat)            /* barwa całego trójkąta z pierwszego wierzchołka */
                memcpy(d + 16, base + k[0] * stride + 16, g->cols * 4);
        }
        if (c)
            continue;               /* bez sensownych współrzędnych nie ma czego rysować */
        j = nv;
        at = 0;
        if (bad >> 31) {
            j = clip(g, poly, nv, nv == 2, &at);
            g->w.out->tris++;
        }
        if (j >= nv && !emit_imm(g, nv == 3 ? OP_TRIANGLEFAN_IMM : OP_LINELIST_IMM, poly[at][0], j, MAXSTRIDE))
            return 0;
    }
    g->run = NULL;
    return 1;
}

static int guard_flush(GUARD *g, const uint8_t *p)
{
    uint32_t n = (uint32_t)(p - g->w.done);

    if (!room(g, n))
        return 0;
    memcpy(g->w.o, g->w.done, n);
    g->w.o += n;
    g->w.done = p;
    return 1;
}

int dp2_guard(const DP2IN *in, uint32_t cols, int flat, uint8_t *buf, uint32_t cap, DP2OUT *out)
{
    const uint8_t *p = in->cmd, *end = p + in->len;
    uint32_t size, i;
    GUARD g;
    int r = guard_need(in);

    out->nins = out->prims = out->tris = out->len = 0;
    if (r <= 0)
        return r ? DP2_UNKNOWN : DP2_SAME;
    if (in->stride > MAXSTRIDE || (in->stride & 3))
        return DP2_UNKNOWN;
    out->cmd = buf + (-(uintptr_t)buf & 3);
    if (cap < 8)
        return DP2_FULL;
    g.in = in;
    g.cols = cols;
    g.flat = flat;
    g.run = NULL;
    g.w.done = p;
    g.w.o = out->cmd;
    g.w.end = buf + cap;
    g.w.out = out;
    for (; p < end; p += size) {
        size = op_size(p, (uint32_t)(end - p), in->stride);
        if (p[0] == OP_RENDERSTATE)
            for (i = 0; i < rd16(p + 2); i++)
                if (rd32(p + 4 + i * 8) == RS_SHADEMODE)
                    g.flat = rd32(p + 8 + i * 8) == 1;
        if (!is_draw(p[0]))
            continue;
        if (op_off(in, p)) {
            if (!guard_flush(&g, p) || !expand(&g, p))
                return DP2_FULL;
        } else if (is_imm(p[0])) {  /* wierzchołki w strumieniu wyrównane do nowego miejsca; puste polecenie znika */
            if (!guard_flush(&g, p)
                || (vcount(p) && !emit_imm(&g, p[0], imm_vtx(p), vcount(p), in->stride)))
                return DP2_FULL;
        } else {
            continue;
        }
        g.w.done = p + size;
    }
    if (!guard_flush(&g, end))
        return DP2_FULL;
    out->len = (uint32_t)(g.w.o - out->cmd);
    return DP2_CHANGED;
}
