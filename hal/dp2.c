/* Poprawki strumienia poleceń DrawPrimitives2, zanim dostanie go oryginał (dp2.h): bez zbędnego mieszania
 * (dp2_blend, docs/44, krok 3 i docs/46, etap 3) i z trójkątami w zakresie współrzędnych układu (dp2_guard i dp2_edge, na końcu
 * pliku, docs/45).
 *
 * dp2_blend, DP2_OPAQUE:
 * Mieszanie SRCALPHA/INVSRCALPHA przy alfie 255 daje samą barwę źródła, ale układ i tak czyta cel.
 * Gdy stopień 0 nie ma tekstury (albo jest wyłączony), oryginał wyłącza całe teksturowanie, więc
 * alfa piksela to interpolowana alfa wierzchołków: 255, gdy mają ją wszystkie. Takie trójkąty
 * rysujemy z ALPHABLENDENABLE=0. Oryginał gasi dithering tylko przy włączonym mieszaniu, więc razem
 * z mieszaniem gasimy DITHERENABLE; inaczej wróciłby i zmienił obraz.
 *
 * dp2_blend, DP2_TEX:
 * To samo z teksturą, w której każdy teksel ma pełną alfę. Alfa piksela to wtedy tekstura, wierzchołki albo ich iloczyn, więc
 * też 255. Nie dotyczy to ramki (BORDER ma własną alfę), dopełnień, TEXTUREFACTOR ani drugiej tekstury.
 *
 * dp2_blend, DP2_ZERO:
 * Przy mieszaniu SRCALPHA z INVSRCALPHA albo ONE piksel z alfą 0 zostawia cel bez zmian, ale układ i tak go czyta i
 * zapisuje. Test alfa > 0 takie piksele odrzuca. Wolno go dołożyć tylko, gdy gra sama testu nie używa, a odrzucony piksel
 * nie zmieniłby też Z ani szablonu. Sam ZENABLE=0 nie wystarcza: układ zapisuje Z także wtedy (ALPHA0.EXE). Dithering jest przy mieszaniu wyłączony (jak wyżej), więc naprawdę nic nie znika.
 *
 * dp2_blend, DP2_SCREEN (docs/47):
 * ONE z INVSRCCOLOR to s + d(1 - s). Układ liczy d(1 - s) z ułamkiem, który dla s = 0 daje 255/256 zamiast 1, więc czarne tło
 * tekstury zabiera ciemnemu obrazowi jeden stopień w każdym kanale i widać jej prostokąt. INVDESTCOLOR z ONE to s(1 - d) + d,
 * czyli to samo, a ONE układ liczy dokładnie. Odwrotnych par (samo INVSRCCOLOR przy celu) nie da się tak zamienić. */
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
    RS_ZWRITEENABLE = 14, RS_ALPHATESTENABLE = 15, RS_ALPHAREF = 24, RS_ALPHAFUNC = 25, RS_STENCILENABLE = 52,
    RS_TEXTUREADDRESS = 3, RS_TEXTUREADDRESSU = 44, RS_TEXTUREADDRESSV = 45, ADDRESS_CLAMP = 3,
    TSS_ALPHAOP = 4, TSS_ALPHAARG1 = 5, TSS_ALPHAARG2 = 6, TSS_ADDRESS = 12, TSS_ADDRESSU = 13, TSS_ADDRESSV = 14,
    TOP_SELECTARG1 = 2, TOP_SELECTARG2 = 3, TOP_MODULATE = 4, TOP_MODULATE2X = 5, TOP_MODULATE4X = 6,
    TOP_LEGACY = 0x100,                     /* nasze: alfa według TEXTUREMAPBLEND */
    ARG_TEXTURE = 2, ARG_REPLICATE = 0x20,
    TSS_TEXTUREMAP = 0, TSS_COLOROP = 1, TOP_DISABLE = 1, BLEND_ONE = 2, BLEND_INVSRCCOLOR = 4, BLEND_SRCALPHA = 5, BLEND_INVSRCALPHA = 6,
    BLEND_INVDESTCOLOR = 10,
    CMP_GREATER = 5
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

const DP2OP __attribute__((aligned(4))) k_dp2op[DP2_NOPS] = {
    [OP_POINTS]               = { 4, 4, DP2_DRAW, 1 },
    [OP_INDEXEDLINELIST]      = { 4, 4, DP2_DRAW, 2 },
    [OP_INDEXEDTRIANGLELIST]  = { 4, 8, DP2_DRAW | DP2_TRI, 3 },
    [OP_RENDERSTATE]          = { 4, 8, DP2_STATE, 0 },
    [OP_LINELIST]             = { 6, 0, DP2_DRAW, 2 },
    [OP_LINESTRIP]            = { 6, 0, DP2_DRAW, 1 },
    [OP_INDEXEDLINESTRIP]     = { 8, 2, DP2_DRAW, 1 },
    [OP_TRIANGLELIST]         = { 6, 0, DP2_DRAW | DP2_TRI, 3 },
    [OP_TRIANGLESTRIP]        = { 6, 0, DP2_DRAW | DP2_TRI, 1 },
    [OP_INDEXEDTRIANGLESTRIP] = { 10, 2, DP2_DRAW | DP2_TRI, 1 },
    [OP_TRIANGLEFAN]          = { 6, 0, DP2_DRAW | DP2_TRI, 1 },
    [OP_INDEXEDTRIANGLEFAN]   = { 10, 2, DP2_DRAW | DP2_TRI, 1 },
    [OP_TRIANGLEFAN_IMM]      = { 0, 0, DP2_DRAW | DP2_TRI | DP2_ODD, 0 },
    [OP_LINELIST_IMM]         = { 0, 0, DP2_DRAW | DP2_ODD, 0 },
    [OP_TEXTURESTAGESTATE]    = { 4, 8, DP2_STATE, 0 },
    [OP_INDEXEDTRIANGLELIST2] = { 6, 6, DP2_DRAW | DP2_TRI, 3 },
    [OP_INDEXEDLINELIST2]     = { 6, 4, DP2_DRAW, 2 },
    [OP_VIEWPORTINFO]         = { 20, 0, 0, 0 },
    [OP_WINFO]                = { 12, 0, 0, 0 },
    [OP_SETPALETTE]           = { 4, 12, DP2_STATE, 0 },
    [OP_UPDATEPALETTE]        = { 0, 0, DP2_ODD, 0 },
    [OP_ZRANGE]               = { 4, 8, 0, 0 },
    [OP_TEXBLT]               = { 4, 36, DP2_STATE | DP2_COPY, 0 },
    [OP_STATESET]             = { 4, 12, DP2_STATE, 0 },
    [OP_SETPRIORITY]          = { 4, 8, 0, 0 },
    [OP_SETRENDERTARGET]      = { 4, 8, DP2_STATE | DP2_COPY, 0 },
    [OP_CLEAR]                = { 20, 16, DP2_STATE, 0 },
    [OP_SETTEXLOD]            = { 4, 8, 0, 0 },
};

/* Długości, które nie są stałą i liczbą elementów. _IMM bez znanego formatu wierzchołka (stride 0): nieznane. */
uint32_t dp2_op_odd(const uint8_t *p, uint32_t left, uint32_t stride)
{
    uint32_t n = rd16(p + 2);

    if (!stride && p[0] != OP_UPDATEPALETTE)
        return 0;
    switch (p[0]) {
    case OP_TRIANGLEFAN_IMM:        return up4(p, up4(p, 8) + (n + 2) * stride);
    case OP_LINELIST_IMM:           return up4(p, up4(p, 4) + n * 2 * stride);
    case OP_UPDATEPALETTE:          return left < 12 ? 0 : 12 + rd16(p + 10) * 4;
    }
    return 0;
}

_Static_assert(DP2_DRAW == 1 && DP2_STATE == 4 && sizeof(DP2OP) == 4, "dp2_walk");

typedef uint32_t __attribute__((may_alias)) u32a;   /* memcpy bez CRT to wywołanie funkcji */

/* Najgorętsza pętla (kilka tysięcy poleceń na klatkę), więc wpis tablicy w jednym słowie i same działania 32-bitowe: na PIII
 * odczyt całego rejestru po zapisie jego bajtu wstrzymuje potok. */
int dp2_walk(const uint8_t *cmd, uint32_t len, uint32_t stride, DP2WALK *w)
{
    const uint8_t *p = cmd, *end = cmd + len, *last = len < 4 ? cmd : end - 3;
    uint32_t e, n, size, f = 0, refs = 0, ns = 0;

    w->flags = ~0u;
    while (p < last) {
        n = rd32(p);
        if ((n & 0xFF) >= DP2_NOPS)
            return 0;
        e = *(const u32a *)&k_dp2op[n & 0xFF];      /* base | mul << 8 | flags << 16 | verts << 24 */
        n >>= 16;
        size = (e & 0xFF) + (e >> 8 & 0xFF) * n;
        if (__builtin_expect(e & DP2_ODD << 16, 0))
            size = dp2_op_odd(p, (uint32_t)(end - p), stride);
        if (!size)
            return 0;
        w->state[ns < DP2_MAXSTATE ? ns : DP2_MAXSTATE] = (uint32_t)(p - cmd) | (f << 15 & DP2_DREW);
        ns += e >> 18 & 1;
        f |= e;
        refs += (e >> 24) * n;
        p += size;
    }
    if (p != end)                   /* także ostatnie polecenie dłuższe niż strumień */
        return 0;
    w->flags = f >> 16 & 0xFF;
    w->refs = refs;
    w->nstate = ns;
    return 1;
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

/* Współrzędna ekranu jako liczba 0-2047, bez FPU (gra mogła zostawić go w dowolnym stanie). */
static int32_t coord(const uint8_t *p)
{
    uint32_t u = rd32(p), e = u >> 23;

    if (e < 127)
        return 0;                   /* poniżej 1 */
    if (e > 137)
        return u >> 31 ? 0 : 2047;
    return (int32_t)(((u & 0x7FFFFFu) | 0x800000u) >> (150 - e));
}

static uint32_t vindex(const uint8_t *p, uint32_t i);

/* Pole trójkątów polecenia w przybliżeniu; 0 dla linii i punktów. Współrzędne są ucięte do 0-2047, więc części poza ekranem
 * prawie się nie liczą. Bramce wystarcza rząd wielkości, a trójkąt kosztuje ok. 0,2 µs, więc z długiego polecenia bierzemy
 * najwyżej DP2_PXTRIS trójkątów, równo rozłożonych. */
static uint32_t prim_px(const DP2IN *in, const uint8_t *p)
{
    uint32_t tris = k_dp2op[p[0]].flags & DP2_TRI ? rd16(p + 2) : 0;
    int list = p[0] == OP_TRIANGLELIST || p[0] == OP_INDEXEDTRIANGLELIST || p[0] == OP_INDEXEDTRIANGLELIST2;
    int strip = p[0] == OP_TRIANGLESTRIP || p[0] == OP_INDEXEDTRIANGLESTRIP;
    const uint8_t *imm = p[0] == OP_TRIANGLEFAN_IMM ? p + up4(p, 8) : NULL;
    uint32_t t, k, sum = 0, step = (tris + DP2_PXTRIS - 1) / DP2_PXTRIS, n = 0;

    for (t = 0; t < tris; t += step, n++) {
        int32_t x[3], y[3], a;
        for (k = 0; k < 3; k++) {
            uint32_t i = list ? t * 3 + k : strip || k ? t + k : 0;     /* wachlarz: wierzchołek 0 wspólny */
            const uint8_t *v = imm;
            if (!imm) {
                if ((i = vindex(p, i)) >= in->nvtx)     /* oryginał też tego nie sprawdza, ale my nie czytamy */
                    break;
                v = in->vtx;
            }
            v += i * in->stride;
            x[k] = coord(v);
            y[k] = coord(v + 4);
        }
        if (k < 3)
            continue;
        a = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        sum += (uint32_t)(a < 0 ? -a : a) / 2;
    }
    if (step <= 1)
        return sum;                 /* najwyżej 8 razy 2 mln */
    sum /= n;
    return sum > DP2_PXMAX / tris ? DP2_PXMAX : sum * tris;
}

static uint32_t add_px(uint32_t a, uint32_t b)
{
    return a + b < a ? ~0u : a + b;
}

static void gate_next(DP2GATE *g, uint32_t asleep)
{
    g->calls = g->flips = g->busy = g->px = 0;
    g->naps += asleep;
    g->asleep = asleep;
}

/* Koniec okna: okno bez wywołań (menu, film) o niczym nie mówi. Gdy układ czeka na procesor (GTA III), oszczędzanie jego
 * pracy nic nie da, a kosztuje procesor. */
static void gate_judge(DP2GATE *g)
{
    gate_next(g, g->calls && (g->px / DP2_GATE_PX < g->calls || g->busy * 2 < g->flips));
}

int dp2_gate_call(DP2GATE *g)
{
    if (g->asleep) {
        if (g->calls++ < DP2_GATE_CALLS * (DP2_GATE_OFF / DP2_GATE_ON))
            return 0;
        gate_next(g, 0);
    } else if (g->calls >= DP2_GATE_CALLS) {
        gate_judge(g);
        if (g->asleep) {
            g->calls++;
            return 0;
        }
    }
    g->calls++;
    return 1;
}

void dp2_gate_px(DP2GATE *g, uint32_t px, uint32_t zpx)
{
    g->px = add_px(g->px, add_px(px, zpx / DP2_GATE_ZERO));
}

void dp2_gate_flip(DP2GATE *g, int busy)
{
    g->busy += busy != 0;
    if (++g->flips < (g->asleep ? DP2_GATE_OFF : DP2_GATE_ON))
        return;
    if (g->asleep)
        gate_next(g, 0);
    else
        gate_judge(g);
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
            s->handle = v;
            s->known = 0;
            if (v)
                s->tss_tex = v;
        }
        break;
    case RS_TEXTUREMAPBLEND:
        if (s->mapblend != v) {
            s->mapblend = v;
            s->colorop = TOP_DISABLE + 1;       /* ustawia działanie stopnia 0, nigdy DISABLE */
            /* Alfa: tekstura, wierzchołki albo iloczyn, zależnie od trybu. Dla nas znaczą to samo. */
            s->alphaop = v - 1 < 8 ? TOP_LEGACY : 0;
        }
        break;
    case RS_SRCBLEND:         s->src = v; break;
    case RS_DESTBLEND:        s->dst = v; break;
    case RS_DITHERENABLE:     s->dither = v; break;
    case RS_ALPHABLENDENABLE: s->blend = v; break;
    case RS_EDGEANTIALIAS:    s->edge = v; break;
    case RS_ZWRITEENABLE:     s->zwrite = v; break;
    case RS_ALPHATESTENABLE:  s->atest = v; break;
    case RS_ALPHAREF:         s->aref = v; break;
    case RS_ALPHAFUNC:        s->afunc = v; break;
    case RS_STENCILENABLE:    s->stencil = v; break;
    /* Ramkę tylko zapamiętujemy, nie odwołujemy: adresowanie ma trzy takie pamięci, a zdarza się rzadko. */
    case RS_TEXTUREADDRESS:
    case RS_TEXTUREADDRESSU:
    case RS_TEXTUREADDRESSV:  s->border |= v > ADDRESS_CLAMP; break;
    }
}

static void stage_state(DP2STATE *s, uint32_t stage, uint32_t id, uint32_t v)
{
    if (stage) {
        if (stage == 1 && id == TSS_COLOROP)
            s->next = v;
        return;
    }
    switch (id) {
    case TSS_TEXTUREMAP:
        if (s->tss_tex != v) {
            s->tss_tex = v;
            s->tex = v != 0;
            s->handle = v;
            s->known = 0;
        }
        break;
    case TSS_COLOROP:   s->colorop = v; break;
    case TSS_ALPHAOP:
    case TSS_ALPHAARG1:
    case TSS_ALPHAARG2:
        if (s->alphaop == TOP_LEGACY)
            s->mixed = 1;           /* tryb TEXTUREMAPBLEND ustawił tylko część z nich, nie wiemy, które */
        *(id == TSS_ALPHAOP ? &s->alphaop : id == TSS_ALPHAARG1 ? &s->aarg1 : &s->aarg2) = v;
        break;
    case TSS_ADDRESS:
    case TSS_ADDRESSU:
    case TSS_ADDRESSV:  s->border |= v > ADDRESS_CLAMP; break;
    }
}

/* Diffuse, wynik poprzedniego stopnia (na stopniu 0 też diffuse) albo tekstura, bez dopełnienia. */
static int plain_arg(uint32_t a)
{
    return (a & ~(uint32_t)ARG_REPLICATE) <= ARG_TEXTURE;
}

/* Alfa piksela jest pełna, gdy pełną mają tekstura i wierzchołki. */
static int alpha_kept(const DP2STATE *s)
{
    if (s->next != TOP_DISABLE || s->border || s->mixed)
        return 0;
    switch (s->alphaop) {
    case TOP_LEGACY:     return 1;
    case TOP_SELECTARG1: return plain_arg(s->aarg1);
    case TOP_SELECTARG2: return plain_arg(s->aarg2);
    case TOP_MODULATE:
    case TOP_MODULATE2X:
    case TOP_MODULATE4X: return plain_arg(s->aarg1) && plain_arg(s->aarg2);
    }
    return 0;
}

/* Mieszanie nic nie zmieni, jeśli tylko wierzchołki mają alfę 255. */
static int blend_useless(const DP2IN *in, DP2STATE *s, uint32_t what)
{
    if (!s->blend || s->src != BLEND_SRCALPHA || s->dst != BLEND_INVSRCALPHA || s->edge)
        return 0;
    if (!s->tex || s->colorop == TOP_DISABLE)
        return (what & DP2_OPAQUE) != 0;
    if (!(what & DP2_TEX) || !alpha_kept(s))
        return 0;
    if (!s->known)
        s->known = in->full(in->u, s->handle) ? 2 : 1;
    return s->known == 2;
}

/* Piksele z alfą 0 niczego nie zmieniają. Wartości testu gry spoza zakresu oryginał miesza z sąsiednimi polami rejestru, więc
 * po powrocie nie musiałby wyjść ten sam stan: takich nie ruszamy. */
static int zero_useless(const DP2STATE *s)
{
    return s->blend && s->src == BLEND_SRCALPHA && (s->dst == BLEND_INVSRCALPHA || s->dst == BLEND_ONE) && !s->edge
        && s->tex && s->colorop != TOP_DISABLE && !s->atest && !s->zwrite && !s->stencil
        && s->aref <= 0xFF && s->afunc - 1u < 8u;
}

/* Rysowanie z tą parą dostaje jej równoważnik. Przy wyłączonym mieszaniu współczynniki są obojętne. */
static int screen_pair(const DP2STATE *s)
{
    return s->blend && s->src == BLEND_ONE && s->dst == BLEND_INVSRCCOLOR && !s->edge;
}

int dp2_screen(const uint8_t *cmd, const DP2WALK *w, uint32_t src, uint32_t dst)
{
    uint32_t i, n, one = src == BLEND_ONE, inv = dst == BLEND_INVSRCCOLOR;

    if (!(w->flags & DP2_STATE))
        return one && inv;
    if (w->nstate > DP2_MAXSTATE)
        return 1;                   /* nie wszystkie zapamiętane */
    for (i = 0; !(one && inv) && i < w->nstate; i++) {
        const uint8_t *p = cmd + (w->state[i] & ~DP2_DREW);
        if (p[0] != OP_RENDERSTATE)
            continue;               /* blok stanów (STATESET) dp2_blend i tak traktuje jako nieznany */
        for (n = rd16(p + 2), p += 4; n--; p += 8) {
            uint32_t id = rd32(p);
            one |= id == RS_SRCBLEND && rd32(p + 4) == BLEND_ONE;
            inv |= id == RS_DESTBLEND && rd32(p + 4) == BLEND_INVSRCCOLOR;
        }
    }
    return one && inv;
}

typedef struct WALK {
    const uint8_t *done;            /* dotąd przepisane */
    uint8_t *o, *end;               /* miejsce zapisu i koniec bufora */
    DP2OUT *out;
    uint32_t saves;                 /* wstawki, które mają oszczędzać (DP2_MAXSAVE) */
} WALK;

enum { M_GAME, M_OPAQUE, M_ZERO, M_SCREEN };    /* czym stan oryginału różni się teraz od stanu gry */

static uint32_t put(uint8_t *o, uint32_t n, uint32_t id, uint32_t v)
{
    wr32(o + 4 + n * 8, id);
    wr32(o + 8 + n * 8, v);
    return n + 1;
}

/* Przepisuje strumień do p i dokłada zmianę stanu z from na to. ALPHATESTENABLE idzie na końcu: oryginał wysyła próg i
 * funkcję tylko przy włączonym teście. */
static int insert(WALK *w, const uint8_t *p, int from, int to, const DP2STATE *s)
{
    uint32_t n = (uint32_t)(p - w->done), k = 0;
    uint8_t *o = w->o;

    if (w->out->nins >= DP2_MAXINS || n + DP2_INSMAX > (uint32_t)(w->end - o))
        return 0;
    if ((from | to) != M_SCREEN && w->saves++ >= DP2_MAXSAVE)
        return 0;
    memcpy(o, w->done, n);
    o += n;
    w->done = p;
    if (from == M_OPAQUE || to == M_OPAQUE) {
        k = put(o, k, RS_ALPHABLENDENABLE, to == M_OPAQUE ? 0 : s->blend);
        k = put(o, k, RS_DITHERENABLE, to == M_OPAQUE ? 0 : s->dither);
    }
    if (from == M_ZERO || to == M_ZERO) {
        k = put(o, k, RS_ALPHAREF, to == M_ZERO ? 0 : s->aref);
        k = put(o, k, RS_ALPHAFUNC, to == M_ZERO ? CMP_GREATER : s->afunc);
        k = put(o, k, RS_ALPHATESTENABLE, to == M_ZERO ? 1 : s->atest);
    }
    if (from == M_SCREEN || to == M_SCREEN) {
        k = put(o, k, RS_SRCBLEND, to == M_SCREEN ? BLEND_INVDESTCOLOR : s->src);
        k = put(o, k, RS_DESTBLEND, to == M_SCREEN ? BLEND_ONE : s->dst);
    }
    wr32(o, OP_RENDERSTATE | k << 16);
    w->out->ins[w->out->nins] = (uint32_t)(o - w->out->cmd);
    w->out->ilen[w->out->nins++] = 4 + k * 8;
    w->o = o + 4 + k * 8;
    return 1;
}

int dp2_blend(const DP2IN *in, const DP2STATE *start, uint32_t what, uint8_t *buf, uint32_t cap, DP2OUT *out)
{
    const uint8_t *p = in->cmd, *end = p + in->len;
    DP2STATE s = *start;
    uint32_t i, n, size, tris, rest;
    WALK w;
    int mode = M_GAME;

    out->nins = out->prims = out->tprims = out->tris = out->px = out->zprims = out->zpx = out->sprims = out->len = 0;
    if (cap < 4)
        return DP2_FULL;
    /* Wstawki mają długość podzielną przez 4, więc wyrównanie poleceń _IMM zostaje. */
    out->cmd = buf + ((uintptr_t)(p - buf) & 3);
    w.done = p;
    w.o = out->cmd;
    w.end = buf + cap;
    w.out = out;
    w.saves = 0;
    while (p < end) {
        uint32_t left = (uint32_t)(end - p);
        int want = mode;            /* zostaje, dopóki następne polecenie nie zależy od zmienionego stanu */

        size = left < 4 ? 0 : dp2_op_size(p, left, in->stride);
        if (!size || size > left || (p[0] == OP_STATESET && !(what & DP2_SCREEN)))  /* blok stanów zmienia stan poza strumieniem */
            return DP2_UNKNOWN;
        n = rd16(p + 2);
        if (p[0] == OP_RENDERSTATE) {
            uint32_t both = 0;
            for (i = 0; mode && i < n; i++) {
                uint32_t id = rd32(p + 4 + i * 8);
                if (mode == M_SCREEN) {
                    if (id - RS_SRCBLEND < 2) {
                        both |= id - RS_SRCBLEND + 1;
                        want = M_GAME;
                    }
                    continue;
                }
                if (mode == M_OPAQUE ? id == RS_ALPHABLENDENABLE || id == RS_DITHERENABLE
                                     : id == RS_ALPHATESTENABLE || id == RS_ALPHAREF || id == RS_ALPHAFUNC)
                    want = M_GAME;
            }
            if (both == 3)
                mode = M_GAME;      /* gra sama ustawia oba współczynniki: nie ma czego przywracać */
        } else if (dp2_flags(p[0]) & DP2_DRAW) {
            if (n) {
                want = mode == M_SCREEN && !s.blend ? M_SCREEN : M_GAME;
                if (blend_useless(in, &s, what) && prim_opaque(in, p, &tris)) {
                    want = M_OPAQUE;
                    out->prims++;
                    out->tprims += s.tex && s.colorop != TOP_DISABLE;
                    out->tris += tris;
                    out->px = add_px(out->px, prim_px(in, p));
                } else if ((what & DP2_ZERO) && zero_useless(&s)) {
                    want = M_ZERO;
                    out->zprims++;
                    out->zpx = add_px(out->zpx, prim_px(in, p));
                } else if ((what & DP2_SCREEN) && screen_pair(&s)) {
                    want = M_SCREEN;
                    out->sprims++;
                }
            }
        } else if (p[0] != OP_TEXTURESTAGESTATE) {
            want = M_GAME;          /* Clear, kopia tekstury, zmiana celu: ze stanem gry */
        }
        if (want != mode) {
            if (!insert(&w, p, mode, want, &s))
                return DP2_FULL;
            mode = want;
        }
        if (p[0] == OP_RENDERSTATE)
            for (i = 0; i < n; i++)
                render_state(&s, rd32(p + 4 + i * 8), rd32(p + 8 + i * 8));
        else if (p[0] == OP_TEXTURESTAGESTATE)
            for (i = 0; i < n; i++)
                stage_state(&s, rd16(p + 4 + i * 8), rd16(p + 6 + i * 8), rd32(p + 8 + i * 8));
        else if (p[0] == OP_STATESET) {
            /* Dalej znamy tylko to, co gra ustawi sama: parę dopiero po ustawieniu obu współczynników, reszty wcale.
             * Mieszanie uznajemy za włączone, bo przy wyłączonym para jest obojętna. */
            what = DP2_SCREEN;
            s.src = s.dst = s.edge = 0;
            s.blend = 1;
        }
        p += size;
    }
    if (!out->nins)
        return DP2_SAME;
    if (mode && !insert(&w, end, mode, M_GAME, &s))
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
        sub += off - out->ins[i] < out->ilen[i] ? off - out->ins[i] : out->ilen[i];
    return off - sub;
}

/* ---- Pas ochronny (dp2_guard, docs/45) i krawędź ekranu (dp2_edge, docs/47) ----
 *
 * Układ staje na trójkącie, którego wierzchołek leży dalej niż ok. 2050 pikseli od początku ekranu (2049 jeszcze
 * rysuje, 2056 już nie). HAL zgłasza zakres -2048..2047 i runtime do niego przycina to, co sam przekształca, ale
 * wierzchołków gotowych (XYZRHW) z gry nie rusza. Takie trójkąty przycinamy tutaj.
 *
 * Układ nie zaokrągla współrzędnych do ułamków piksela: krawędź w 0,00001 już nie zakrywa piksela 0. Gry, które same przycinają
 * trójkąty do ekranu, dają tam takie wartości i zostaje szpara. Karty z epoki zaokrąglały do 1/16-1/256 piksela, więc wszystko
 * bliżej zera niż 1/512 trafiało u nich w zero. Prawa i dolna krawędź nie mają tego kłopotu: piksel o numerze równym szerokości
 * ekranu nie istnieje. */

#define GUARD_MIN  (-2048.0f)
#define GUARD_MAX  2047.0f
#define GUARD_BITS 0x45000000u          /* 2048.0f: do tej wartości bez zmian, bo runtime sam daje -2048 */
#define EDGE_BITS  0x3B000000u          /* 1/512 */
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

/* Bit 31, gdy x albo y leży między 0 a 1/512 bez końców: x - 1/512 jest wtedy ujemne jako liczba całkowita, a -x też tylko dla
 * dodatnich i różnych od zera. */
static inline uint32_t edge_bits(const uint8_t *v)
{
    uint32_t x = LD(v), y = LD(v + 4);

    return ((x - EDGE_BITS) & (0u - x)) | ((y - EDGE_BITS) & (0u - y));
}

/* Sito dla obu naraz, tańsze od samego off_bits: bity FAR_MASK są zerami, gdy |x| i |y| leżą między 1/32 (bez końca) a 2048 (z
 * końcem). Prawie wszystkie wierzchołki się w tym mieszczą, więc dokładnie liczymy tylko wywołania, w których coś w sicie zostało. */
#define FAR_BASE 0x3D000001u
#define FAR_MASK 0xF8000000u

static inline uint32_t far_bits(const uint8_t *v)
{
    return ((LD(v) & 0x7FFFFFFFu) - FAR_BASE) | ((LD(v + 4) & 0x7FFFFFFFu) - FAR_BASE);
}

static inline int scan_bits(uint32_t bad, uint32_t edge)
{
    return (int)(bad >> 31) * DP2_OFF | (int)(edge >> 31) * DP2_EDGE;
}

static int run_scan(const uint8_t *v, uint32_t n, uint32_t stride)
{
    uint32_t bad = 0, edge = 0, i;
    const uint8_t *q = v;

    for (i = n; i; i--) {
        bad |= far_bits(q);
        q += stride;
    }
    if (!(bad & FAR_MASK))
        return 0;
    for (bad = 0; n--;) {
        bad |= off_bits(v);
        edge |= edge_bits(v);
        v += stride;
    }
    return scan_bits(bad, edge);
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

/* DP2_OFF i DP2_EDGE jednego polecenia. Numerów spoza tablicy nie oceniamy: oryginał też ich nie sprawdza. */
static int op_scan(const DP2IN *in, const uint8_t *p)
{
    uint32_t i, k, n = vcount(p), bad = 0, edge = 0;
    int r = 0;

    if (is_imm(p[0]))
        return run_scan(imm_vtx(p), n, in->stride);
    if (p[0] == OP_POINTS) {
        for (i = 0, n = rd16(p + 2); i < n; i++) {
            uint32_t cnt = rd16(p + 4 + i * 4), first = rd16(p + 6 + i * 4);
            if (first < in->nvtx)
                r |= run_scan(in->vtx + first * in->stride, cnt < in->nvtx - first ? cnt : in->nvtx - first, in->stride);
        }
        return r;
    }
    for (i = 0; i < n; i++) {
        k = vindex(p, i);
        if (k < in->nvtx)
            bad |= far_bits(in->vtx + k * in->stride);
    }
    if (!(bad & FAR_MASK))
        return 0;
    for (i = bad = 0; i < n; i++) {
        k = vindex(p, i);
        if (k < in->nvtx) {
            bad |= off_bits(in->vtx + k * in->stride);
            edge |= edge_bits(in->vtx + k * in->stride);
        }
    }
    return scan_bits(bad, edge);
}

/* Po znalezieniu DP2_OFF (rzadkie) już nie szuka, więc DP2_EDGE zgłasza na zapas. Zawsze sprawdza długości wszystkich poleceń, więc dalej można im ufać. Koszt najwyżej proporcjonalny do rysowanych wierzchołków: całą tablicę
 * przegląda tylko wtedy, gdy polecenia używają co najmniej tylu wierzchołków, ile ich w niej jest. */
int dp2_scan(const DP2IN *in, DP2WALK *w)
{
    const uint8_t *p, *end = in->cmd + in->len;
    int r = 0;

    if (!dp2_walk(in->cmd, in->len, in->stride, w))
        return DP2_UNKNOWN;
    if (w->flags & DP2_ODD)
        for (p = in->cmd; p < end; p += dp2_op_size(p, (uint32_t)(end - p), in->stride))
            if (is_imm(p[0]) && ((r |= op_scan(in, p)) & DP2_OFF))
                return DP2_OFF | DP2_EDGE;
    if (!w->refs)
        return r;
    if (w->refs >= in->nvtx)
        return r | run_scan(in->vtx, in->nvtx, in->stride);
    for (p = in->cmd; p < end; p += dp2_op_size(p, (uint32_t)(end - p), in->stride))
        if ((dp2_flags(p[0]) & DP2_DRAW) && !is_imm(p[0]) && ((r |= op_scan(in, p)) & DP2_OFF))
            return DP2_OFF | DP2_EDGE;
    return r;
}

uint32_t dp2_edge(const DP2IN *in)
{
    const uint8_t *p, *end = in->cmd + in->len;
    uint32_t i, k, c, n, limit, count = 0;

    for (p = in->cmd; p < end; p += dp2_op_size(p, (uint32_t)(end - p), in->stride)) {
        const uint8_t *base = is_imm(p[0]) ? imm_vtx(p) : in->vtx;

        if (!(dp2_flags(p[0]) & DP2_TRI))
            continue;
        n = vcount(p);
        limit = is_imm(p[0]) ? n : in->nvtx;
        for (i = 0; i < n; i++) {
            uint8_t *v;
            uint32_t hit = 0;

            if ((k = vindex(p, i)) >= limit)
                continue;
            v = (uint8_t *)(uintptr_t)base + k * in->stride;
            for (c = 0; c < 8; c += 4)
                if (LD(v + c) - 1 < EDGE_BITS - 1) {
                    *(u32u *)(v + c) = 0;
                    hit = 1;
                }
            count += hit;
        }
    }
    return count;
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

    out->nins = out->prims = out->tprims = out->tris = out->len = 0;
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
        size = dp2_op_size(p, (uint32_t)(end - p), in->stride);
        if (p[0] == OP_RENDERSTATE)
            for (i = 0; i < rd16(p + 2); i++)
                if (rd32(p + 4 + i * 8) == RS_SHADEMODE)
                    g.flat = rd32(p + 8 + i * 8) == 1;
        if (!(dp2_flags(p[0]) & DP2_DRAW))
            continue;
        if (op_scan(in, p) & DP2_OFF) {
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
