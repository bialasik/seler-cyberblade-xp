/* Strumień poleceń DrawPrimitives2 bez zbędnego mieszania (dp2.h, docs/44, krok 3).
 *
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
    OP_TEXBLT = 38, OP_SETPRIORITY = 40, OP_SETRENDERTARGET = 41, OP_CLEAR = 42, OP_SETTEXLOD = 43
};
enum {
    RS_TEXTUREHANDLE = 1, RS_SRCBLEND = 19, RS_DESTBLEND = 20, RS_TEXTUREMAPBLEND = 21,
    RS_DITHERENABLE = 26, RS_ALPHABLENDENABLE = 27, RS_EDGEANTIALIAS = 40,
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
    case OP_SETPALETTE:             return 4 + n * 12;
    case OP_UPDATEPALETTE:          return left < 12 ? 0 : 12 + rd16(p + 10) * 4;
    case OP_TEXBLT:                 return 4 + n * 36;
    case OP_CLEAR:                  return 20 + n * 16;
    }
    return 0;                       /* także STATESET: blok stanów zmienia stan poza strumieniem */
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
        if (!size || size > left)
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
