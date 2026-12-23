/*
 * glide3x.dll: interfejs Glide 3.x na tym samym rdzeniu co glide2x.dll (docs-pl/43, etap V6).
 *
 * W 3.x układ pól wierzchołka ustala gra (grVertexLayout), są tablice wierzchołków, współrzędne
 * przycinania (dzielenie przez w robi biblioteka), zapytania grGet i rozszerzenia. Wierzchołek gry
 * przepisujemy tu do GrVertex, dalej idzie jak w 2.x. Funkcje, które w obu wersjach znaczą to samo,
 * glide3x.def bierze wprost z plików 2.x. Według podręcznika Glide 3.0 i zachowania sterownika Voodoo 3.
 */
#include "g2.h"
#include "glide3.h"
#include <math.h>

/* ---------------------------------------------------------- wierzchołki */

enum { XY, Z, W, Q, FOG, A, RGB, PARGB, ST0, ST1, Q0, Q1, NPAR };
static const BYTE par_code[NPAR] = {
    G3_PARAM_XY, G3_PARAM_Z, G3_PARAM_W, G3_PARAM_Q, G3_PARAM_FOG_EXT, G3_PARAM_A, G3_PARAM_RGB, G3_PARAM_PARGB,
    G3_PARAM_ST0, G3_PARAM_ST1, G3_PARAM_Q0, G3_PARAM_Q1
};

struct layout {
    int at[NPAR];                       /* przesunięcie w bajtach od wskaźnika wierzchołka */
    BYTE on[NPAR], packed;              /* packed: kolor z PARGB (liczy się ostatnio włączony) */
};

struct view {
    int clip;                           /* współrzędne przycinania */
    int x, y, w, h;                     /* grViewport */
    float znear, zfar;                  /* grDepthRange */
    WORD fog;                           /* grFogMode w kodach 3.x */
    WORD modes;                         /* grEnable, bit na tryb */
};

static struct layout lay;
static struct view view;
static struct { DWORD points, lines; } stat;

/* Wyliczone z układu i widoku przed rysowaniem (prep). */
static int stale = 1;
static struct {
    float kx, ox, ky, oy, kz, oz;       /* okno = współrzędna / w · k + o */
    float ks[G2_TMUS], kt[G2_TMUS];     /* powtórzenie tekstury w jednostkach Voodoo */
} m;

static void prep(void)
{
    int hint = 0, fog = view.fog & 0xFF, i;

    stale = 0;
    /* Co gra podaje osobno dla TMU, to różni się od wspólnych wartości. Przy współrzędnych
     * przycinania osobne Q dotyczy mgły i bufora W, a tekstury dzielą się przez W. */
    if (lay.on[ST1])
        hint |= GR_STWHINT_ST_DIFF_TMU1;
    if (lay.on[Q0] || (view.clip && lay.on[Q]))
        hint |= GR_STWHINT_W_DIFF_TMU0 | GR_STWHINT_W_DIFF_TMU1;
    if (lay.on[Q1])
        hint |= GR_STWHINT_W_DIFF_TMU1;
    /* Z włączoną współrzędną mgły karta bierze ją zamiast 1/w w obu trybach tablicy. */
    if (fog == G3_FOG_WITH_TABLE_ON_FOGCOORD || fog == G3_FOG_WITH_TABLE_ON_Q)
        fog = lay.on[FOG] ? G2_FOG_COORD : GR_FOG_WITH_TABLE;
    else if (fog == G3_FOG_WITH_ITERATED_ALPHA)
        fog = GR_FOG_WITH_ITERATED_ALPHA;
    fog |= view.fog & 0xFF00;
    if (g2.s.stwhint != hint || g2.s.fogmode != fog) {
        g2.s.stwhint = (BYTE)hint;
        g2.s.fogmode = (WORD)fog;
        G2_DIRTY();
    }
    m.kx = (float)view.w * 0.5f;
    m.ox = (float)view.x + m.kx;
    m.ky = (float)view.h * 0.5f;
    m.oy = (float)view.y + m.ky;
    m.kz = (view.zfar - view.znear) * (65535.f * 0.5f);
    m.oz = (view.zfar + view.znear) * (65535.f * 0.5f);
    for (i = 0; i < G2_TMUS; i++) {     /* dłuższy bok to 256, krótszy 256 przez proporcje */
        int a = g2.t[i].aspect;

        m.ks[i] = a > GR_ASPECT_1x1 ? (float)(256 >> (a - GR_ASPECT_1x1)) : 256.f;
        m.kt[i] = a < GR_ASPECT_1x1 ? (float)(256 >> (GR_ASPECT_1x1 - a)) : 256.f;
    }
}

#define AT(p) (*(const float *)(v + lay.at[p]))
#define AT2(p) (*(const float *)(v + lay.at[p] + 4))
#define AT3(p) (*(const float *)(v + lay.at[p] + 8))

static void vert(GrVertex *o, const void *src)
{
    const BYTE *v = src;
    float w, k = 1.f;

    if (!view.clip) {
        w = lay.on[Q] ? AT(Q) : lay.on[W] ? AT(W) : 1.f;    /* W tak jak w przykładzie 2.2 z podręcznika */
        o->x = AT(XY);
        o->y = AT2(XY);
        o->ooz = lay.on[Z] ? AT(Z) : 0;
        o->oow = w;
        o->z = lay.on[FOG] ? AT(FOG) : 0;
        if (lay.on[ST0]) {
            o->tmuvtx[0].sow = AT(ST0);
            o->tmuvtx[0].tow = AT2(ST0);
        }
        if (lay.on[ST1]) {
            o->tmuvtx[1].sow = AT(ST1);
            o->tmuvtx[1].tow = AT2(ST1);
        }
        o->tmuvtx[0].oow = lay.on[Q0] ? AT(Q0) : w;
        o->tmuvtx[1].oow = lay.on[Q1] ? AT(Q1) : o->tmuvtx[0].oow;
    } else {
        w = lay.on[W] ? AT(W) : 1.f;
        w = w != 0 ? 1.f / w : 1.f;
        o->x = AT(XY) * w * m.kx + m.ox;
        o->y = AT2(XY) * w * m.ky + m.oy;
        o->ooz = lay.on[Z] ? AT(Z) * w * m.kz + m.oz : 0;
        o->oow = lay.on[Q] ? AT(Q) * w : w;
        o->z = lay.on[FOG] ? AT(FOG) * w : 0;
        if (lay.on[ST0]) {
            o->tmuvtx[0].sow = AT(ST0) * w * m.ks[0];
            o->tmuvtx[0].tow = AT2(ST0) * w * m.kt[0];
        }
        if (lay.on[ST1]) {
            o->tmuvtx[1].sow = AT(ST1) * w * m.ks[1];
            o->tmuvtx[1].tow = AT2(ST1) * w * m.kt[1];
        }
        o->tmuvtx[0].oow = lay.on[Q0] ? AT(Q0) * w : w;
        o->tmuvtx[1].oow = lay.on[Q1] ? AT(Q1) * w : o->tmuvtx[0].oow;
        k = 255.f;
    }
    if (!lay.on[ST0]) {                 /* tylko TMU 1 ma współrzędne albo nie ma ich wcale */
        o->tmuvtx[0].sow = lay.on[ST1] ? o->tmuvtx[1].sow : 0;
        o->tmuvtx[0].tow = lay.on[ST1] ? o->tmuvtx[1].tow : 0;
    }
    if (!lay.on[ST1]) {
        o->tmuvtx[1].sow = o->tmuvtx[0].sow;
        o->tmuvtx[1].tow = o->tmuvtx[0].tow;
    }
    if (lay.packed) {
        DWORD c = *(const DWORD *)(v + lay.at[PARGB]);

        o->a = (float)(int)(c >> 24);
        o->r = (float)(int)(c >> 16 & 0xFF);
        o->g = (float)(int)(c >> 8 & 0xFF);
        o->b = (float)(int)(c & 0xFF);
        return;
    }
    o->a = lay.on[A] ? AT(A) * k : 255.f;
    if (lay.on[RGB]) {
        o->r = AT(RGB) * k;
        o->g = AT2(RGB) * k;
        o->b = AT3(RGB) * k;
    } else
        o->r = o->g = o->b = 255.f;
}

#undef AT
#undef AT2
#undef AT3

FX_ENTRY(void) g3_VertexLayout(FxU32 param, FxI32 offset, FxU32 mode)
{
    int i;

    for (i = 0; i < NPAR && par_code[i] != param; i++) ;
    if (i == NPAR) {
        g2_once(50, "glide3: grVertexLayout(%lx) pominięte", (DWORD)param);
        return;
    }
    stale = 1;
    lay.on[i] = mode != GR_PARAM_DISABLE;
    if (lay.on[i]) {
        lay.at[i] = offset;
        if (i == PARGB || i == RGB || i == A)
            lay.packed = i == PARGB;
    } else if (i == PARGB)
        lay.packed = 0;
}

FX_ENTRY(void) g3_CoordinateSpace(FxU32 mode) { view.clip = mode == G3_CLIP_COORDS; stale = 1; }

FX_ENTRY(void) g3_Viewport(FxI32 x, FxI32 y, FxI32 w, FxI32 h)
{
    view.x = x;
    view.y = y;
    view.w = w;
    view.h = h;
    stale = 1;
}

FX_ENTRY(void) g3_DepthRange(float n, float f)
{
    view.znear = n;
    view.zfar = f;
    stale = 1;
}

FX_ENTRY(void) g3_FogMode(GrFogMode_t mode) { view.fog = (WORD)mode; stale = 1; }

FX_ENTRY(void) g3_DrawPoint(const void *p)
{
    GrVertex a;

    if (stale)
        prep();
    vert(&a, p);
    grDrawPoint(&a);
    stat.points++;
}

FX_ENTRY(void) g3_DrawLine(const void *p, const void *q)
{
    GrVertex a, b;

    if (stale)
        prep();
    vert(&a, p);
    vert(&b, q);
    grDrawLine(&a, &b);
    stat.lines++;
}

FX_ENTRY(void) g3_DrawTriangle(const void *p, const void *q, const void *r)
{
    GrVertex a, b, c;

    if (stale)
        prep();
    vert(&a, p);
    vert(&b, q);
    vert(&c, r);
    g2_cb_tri(&a, &b, &c);
}

FX_ENTRY(void) g3_AADrawTriangle(const void *p, const void *q, const void *r, FxBool ab, FxBool bc, FxBool ca)
{
    (void)ab; (void)bc; (void)ca;
    g3_DrawTriangle(p, q, r);
}

/* Wierzchołki spod wskaźników (ptr) albo co stride bajtów od base. Pas i wachlarz można ciągnąć następnym
 * wywołaniem (…_CONTINUE), więc ostatnie wierzchołki zostają. W pasie co drugi trójkąt ma odwróconą
 * kolejność, żeby strona trójkąta (grCullMode) była w całym pasie ta sama. */
static void array(FxU32 mode, FxU32 count, void *const *ptr, const BYTE *base, FxU32 stride)
{
    static GrVertex k[3];
    static DWORD got;
    const GrVertex *a, *b;
    FxU32 i;
    int n;

#define V(i) (ptr ? ptr[i] : (const void *)(base + (i) * stride))
    if (stale)
        prep();
    switch (mode) {
    case G3_POINTS:
        for (i = 0; i < count; i++)
            g3_DrawPoint(V(i));
        break;
    case G3_LINES:
        for (i = 0; i + 1 < count; i += 2)
            g3_DrawLine(V(i), V(i + 1));
        break;
    case G3_LINE_STRIP:
        for (i = 0; i + 1 < count; i++)
            g3_DrawLine(V(i), V(i + 1));
        break;
    case G3_TRIANGLES:
        for (i = 0; i + 2 < count; i += 3)
            g3_DrawTriangle(V(i), V(i + 1), V(i + 2));
        break;
    case G3_TRIANGLE_STRIP:
        got = 0;
        /* dalej */
    case G3_TRIANGLE_STRIP_CONTINUE:
        for (i = 0; i < count; i++) {
            n = (int)(got % 3);
            vert(&k[n], V(i));
            if (++got < 3)
                continue;
            a = &k[(n + 1) % 3];
            b = &k[(n + 2) % 3];
            if (got & 1)
                g2_cb_tri(a, b, &k[n]);
            else
                g2_cb_tri(b, a, &k[n]);
        }
        break;
    case G3_POLYGON:
    case G3_TRIANGLE_FAN:
        got = 0;
        /* dalej */
    case G3_TRIANGLE_FAN_CONTINUE:
        for (i = 0; i < count; i++) {
            n = !got ? 0 : got & 1 ? 1 : 2;
            vert(&k[n], V(i));
            if (++got >= 3)
                g2_cb_tri(&k[0], &k[3 - n], &k[n]);
        }
        break;
    default:
        g2_once(51, "glide3: grDrawVertexArray(%lu) pominięte", (DWORD)mode);
    }
#undef V
}

FX_ENTRY(void) g3_DrawVertexArray(FxU32 mode, FxU32 count, void *pointers[])
{
    array(mode, count, pointers, NULL, 0);
}

FX_ENTRY(void) g3_DrawVertexArrayContiguous(FxU32 mode, FxU32 count, void *vertex, FxU32 stride)
{
    array(mode, count, NULL, vertex, stride);
}

/* ----------------------------------------------------- start, okno, stan */

static void view_defaults(void)
{
    view.clip = 0;
    view.x = view.y = 0;
    view.w = g2.open ? g2.w : 640;
    view.h = g2.open ? g2.h : 480;
    view.znear = 0;
    view.zfar = 1.f;
    view.fog = 0;
    view.modes = 0;
    stale = 1;
}

FX_ENTRY(void) g3_GlideInit(void)
{
    if (!g2.inited) {
        ZeroMemory(&lay, sizeof lay);
        ZeroMemory(&stat, sizeof stat);
    }
    grGlideInit();
    view_defaults();
}

FX_ENTRY(GrContext_t) g3_SstWinOpen(FxU32 hwnd, GrScreenResolution_t res, GrScreenRefresh_t refresh,
                                    GrColorFormat_t cfmt, GrOriginLocation_t origin, int ncol, int naux)
{
    if (!g2.inited)
        g3_GlideInit();
    if (!grSstWinOpen(hwnd, res, refresh, cfmt, origin, ncol, naux))
        return 0;
    view_defaults();
    return 1;
}

FX_ENTRY(FxBool) g3_SstWinClose(GrContext_t ctx)
{
    if (!g2.open || !ctx)
        return FXFALSE;
    grSstWinClose();
    return FXTRUE;
}

/* Jedno okno naraz, a jego zasobów nikt nie odbiera. */
FX_ENTRY(FxBool) g3_SelectContext(GrContext_t ctx) { return ctx && g2.open ? FXTRUE : FXFALSE; }

FX_ENTRY(void) g3_Flush(void)
{
    if (g2.open)
        tgl_list_kick_idle();
}

FX_ENTRY(void) g3_Finish(void) { g2_sync(); }

struct saved3 {
    GrState s;
    struct view view;
    struct layout lay;
};

FX_ENTRY(void) g3_GlideGetState(void *state)
{
    struct saved3 *v = state;

    grGlideGetState(&v->s);
    v->view = view;
    v->lay = lay;
}

FX_ENTRY(void) g3_GlideSetState(const void *state)
{
    const struct saved3 *v = state;

    grGlideSetState(&v->s);
    view = v->view;
    lay = v->lay;
    stale = 1;
}

FX_ENTRY(void) g3_GlideGetVertexLayout(void *layout) { *(struct layout *)layout = lay; }

FX_ENTRY(void) g3_GlideSetVertexLayout(const void *layout)
{
    lay = *(const struct layout *)layout;
    stale = 1;
}

static void enable(FxU32 mode, int on)
{
    if (mode > 15)
        return;
    view.modes = (WORD)((view.modes & ~(1u << mode)) | (on ? 1u << mode : 0));
    if (on && mode == G3_AA_ORDERED)
        g2_once(20, "draw: wygładzanie krawędzi pominięte");
}

FX_ENTRY(void) g3_Enable(GrEnableMode_t mode) { enable(mode, 1); }
FX_ENTRY(void) g3_Disable(GrEnableMode_t mode) { enable(mode, 0); }
FX_ENTRY(void) g3_SetNumPendingBuffers(FxI32 n) { (void)n; }
/* Wzoru kropkowanego Voodoo 3 też nie rysuje. */
FX_ENTRY(void) g3_StippleMode(FxI32 mode) { (void)mode; }
FX_ENTRY(void) g3_StipplePattern(FxU32 pattern) { (void)pattern; }

/* -------------------------------------------------------------- zapytania */

/* Największy tryb 16-bitowy, jaki przyjmie sterownik ekranu. */
static void largest(int *w, int *h)
{
    static int bw, bh;
    DEVMODEA d;
    DWORD i;

    if (!bw) {
        ZeroMemory(&d, sizeof d);
        d.dmSize = sizeof d;
        for (i = 0; EnumDisplaySettingsA(NULL, i, &d); i++)
            if (d.dmBitsPerPel == 16 && (int)d.dmPelsWidth * (int)d.dmPelsHeight > bw * bh) {
                bw = (int)d.dmPelsWidth;
                bh = (int)d.dmPelsHeight;
            }
        if (!bw) {
            bw = 1024;
            bh = 768;
        }
    }
    *w = bw;
    *h = bh;
}

/* Pamięć karty dla okna Glide z 16 MB (zmierzone); poza buforami gry leży w niej też ekran Windows. */
#define ROOM (15700u << 10)

/* Odświeżania biblioteka nie zmienia, więc na pytanie o dowolne podaje 60 Hz, a o konkretne: to samo. */
FX_ENTRY(FxI32) g3_QueryResolutions(const G3Resolution *t, G3Resolution *out)
{
    FxU32 ref = t->refresh == G3_QUERY_ANY || t->refresh == GR_REFRESH_NONE ? GR_REFRESH_60Hz : t->refresh;
    int bw, bh, i, c, a, n = 0;

    largest(&bw, &bh);
    if (ref > GR_REFRESH_120Hz)
        return 0;
    for (i = 0; i < G2_MODES; i++) {
        const struct g2_mode *d = &g2_modes[i];

        if ((t->resolution != G3_QUERY_ANY && t->resolution != d->res) || d->w > bw || d->h > bh)
            continue;
        for (c = 2; c <= 3; c++)
            for (a = 0; a <= 1; a++) {
                if (((FxU32)t->numColorBuffers != G3_QUERY_ANY && t->numColorBuffers != c)
                    || ((FxU32)t->numAuxBuffers != G3_QUERY_ANY && t->numAuxBuffers != a)
                    || (DWORD)(d->w * d->h * 2 * (c + a + 1)) + G2_TMUS * G2_TMU_BYTES > ROOM)
                    continue;
                if (out) {
                    out[n].resolution = d->res;
                    out[n].refresh = ref;
                    out[n].numColorBuffers = c;
                    out[n].numAuxBuffers = a;
                }
                n++;
            }
    }
    return n * (FxI32)sizeof *out;
}

/* Odpowiedzi karty Voodoo 3 z 16 MB. Zwraca liczbę zapisanych bajtów, 0 gdy bufor jest za krótki. */
FX_ENTRY(FxU32) g3_Get(FxU32 what, FxU32 len, FxI32 *p)
{
    FxU32 in, drawn;
    GrHwConfiguration hw;
    int n = 1, i;
    FxI32 v[8] = { 0 };

    if (!p)
        return 0;
    switch (what) {
    case G3_BITS_DEPTH:               v[0] = 16; break;
    case G3_BITS_RGBA:                v[0] = 5; v[1] = 6; v[2] = 5; v[3] = 0; n = 4; break;
    case G3_BITS_GAMMA:               v[0] = 8; break;
    case G3_FIFO_FULLNESS:            n = 2; break;
    case G3_FOG_TABLE_ENTRIES:        v[0] = GR_FOG_TABLE_SIZE; break;
    case G3_GAMMA_TABLE_ENTRIES:      v[0] = 256; break;
    case G3_GLIDE_STATE_SIZE:         v[0] = sizeof(struct saved3); break;
    case G3_GLIDE_VERTEXLAYOUT_SIZE:  v[0] = sizeof(struct layout); break;
    case G3_IS_BUSY:                  v[0] = grSstIsBusy(); break;
    case G3_LFB_PIXEL_PIPE:           v[0] = FXTRUE; break;
    case G3_MAX_TEXTURE_SIZE:         v[0] = 256; break;
    case G3_MAX_TEXTURE_ASPECT_RATIO: v[0] = 3; break;
    case G3_MEMORY_FB:                v[0] = (16 << 20) - (int)(G2_TMUS * G2_TMU_BYTES); break;
    case G3_MEMORY_TMU:               v[0] = G2_TMU_BYTES; break;
    case G3_MEMORY_UMA:               v[0] = 16 << 20; break;
    case G3_NUM_BOARDS:               v[0] = grSstQueryBoards(&hw) ? hw.num_sst : 0; break;
    case G3_NON_POWER_OF_TWO_TEXTURES: v[0] = FXFALSE; break;
    case G3_NUM_FB:                   v[0] = 1; break;
    case G3_NUM_SWAP_HISTORY_BUFFER:  v[0] = 8; break;
    case G3_NUM_TMU:                  v[0] = g2_cfg.tmus; break;
    case G3_PENDING_BUFFERSWAPS:      v[0] = 0; break;
    case G3_REVISION_FB:
    case G3_REVISION_TMU:             v[0] = 0x11100; break;
    case G3_STATS_LINES:              v[0] = (FxI32)stat.lines; break;
    case G3_STATS_POINTS:             v[0] = (FxI32)stat.points; break;
    case G3_STATS_PIXELS_AFUNC_FAIL:
    case G3_STATS_PIXELS_CHROMA_FAIL:
    case G3_STATS_PIXELS_DEPTHFUNC_FAIL:
    case G3_STATS_PIXELS_IN:
    case G3_STATS_PIXELS_OUT:         break;
    case G3_STATS_TRIANGLES_IN:
    case G3_STATS_TRIANGLES_OUT:
        grTriStats(&in, &drawn);
        v[0] = (FxI32)(what == G3_STATS_TRIANGLES_IN ? in : drawn);
        break;
    case G3_SWAP_HISTORY:             for (n = 0; n < 8; n++) v[n] = 1; break;
    case G3_SUPPORTS_PASSTHRU:        v[0] = FXFALSE; break;
    case G3_TEXTURE_ALIGN:            v[0] = 16; break;
    case G3_VIDEO_POSITION:           v[0] = g2.open ? (FxI32)g2_win_line() : 0; n = 2; break;
    case G3_VIEWPORT:                 v[0] = view.x; v[1] = view.y; v[2] = view.w; v[3] = view.h; n = 4; break;
    case G3_WDEPTH_MIN_MAX:           v[0] = GR_WDEPTHVALUE_NEAREST; v[1] = GR_WDEPTHVALUE_FARTHEST; n = 2; break;
    case G3_ZDEPTH_MIN_MAX:           v[0] = GR_ZDEPTHVALUE_NEAREST; v[1] = GR_ZDEPTHVALUE_FARTHEST; n = 2; break;
    default:
        g2_once(52, "glide3: grGet(%lx) nieznane", (DWORD)what);
        return 0;
    }
    if (len < (FxU32)n * 4)
        return 0;
    for (i = 0; i < n; i++)
        p[i] = v[i];
    return (FxU32)n * 4;
}

/* Lista rozszerzeń ze spacjami na końcach, tak jak w sterowniku Voodoo 3. */
FX_ENTRY(const char *) g3_GetString(FxU32 what)
{
    switch (what) {
    case G3_EXTENSION: return " CHROMARANGE TEXCHROMA TEXMIRROR PALETTE6666 FOGCOORD ";
    case G3_HARDWARE:  return "Voodoo3 (tm)";
    case G3_RENDERER:  return "Glide";
    case G3_VENDOR:    return "3Dfx Interactive";
    case G3_VERSION:   return "3.10.00.0658";
    default:           return NULL;
    }
}

FX_ENTRY(FxBool) g3_Reset(FxU32 what)
{
    switch (what) {
    case G3_VERTEX_PARAMETER:
        ZeroMemory(&lay, sizeof lay);
        stale = 1;
        return FXTRUE;
    case G3_STATS_POINTS:    stat.points = 0; return FXTRUE;
    case G3_STATS_LINES:     stat.lines = 0; return FXTRUE;
    case G3_STATS_TRIANGLES: grResetTriStats(); return FXTRUE;
    case G3_STATS_PIXELS:    return FXTRUE;
    default:                 return FXFALSE;
    }
}

/* ----------------------------------------------------------- rozszerzenia */

static FX_ENTRY(void) chroma_range_mode(GrChromakeyMode_t mode)
{
    g2.s.crange = mode != GR_CHROMAKEY_DISABLE;
    G2_DIRTY();
}

/* Kolory w dowolnej kolejności, osobno dla każdej składowej. */
static void range(DWORD c0, DWORD c1, DWORD *l, DWORD *h)
{
    DWORD lo = 0, hi = 0;
    int i;

    for (i = 0; i < 32; i += 8) {
        DWORD a = c0 >> i & 0xFF, b = c1 >> i & 0xFF;

        lo |= (a < b ? a : b) << i;
        hi |= (a < b ? b : a) << i;
    }
    *l = lo;
    *h = hi;
}

static FX_ENTRY(void) chroma_range(GrColor_t c0, GrColor_t c1, FxU32 mode)
{
    (void)mode;
    range(c0, c1, &g2.s.chromaval, &g2.s.chromamax);
    G2_DIRTY();
}

static FX_ENTRY(void) tex_chroma_mode(GrChipID_t t, GrChromakeyMode_t mode) { g2_tex_key(t, mode != GR_CHROMAKEY_DISABLE); }

static FX_ENTRY(void) tex_chroma_range(GrChipID_t t, GrColor_t c0, GrColor_t c1, FxU32 mode)
{
    DWORD lo, hi;

    (void)mode;
    range(g2_argb(c0), g2_argb(c1), &lo, &hi);
    g2_tex_keyrange(t, lo, hi);
}

FX_ENTRY(GrProc) g3_GetProcAddress(const char *name)
{
    if (!lstrcmpA(name, "grChromaRangeModeExt"))
        return (GrProc)chroma_range_mode;
    if (!lstrcmpA(name, "grChromaRangeExt"))
        return (GrProc)chroma_range;
    if (!lstrcmpA(name, "grTexChromaModeExt"))
        return (GrProc)tex_chroma_mode;
    if (!lstrcmpA(name, "grTexChromaRangeExt"))
        return (GrProc)tex_chroma_range;
    if (!lstrcmpA(name, "grSetNumPendingBuffers"))
        return (GrProc)g3_SetNumPendingBuffers;
    g2_once(53, "glide3: grGetProcAddress: brak \"%s\"", name);
    return NULL;
}

/* --------------------------------------------------------------- tekstury */

static GrLOD_t lod(GrLOD_t l) { return GR_LOD_1 - l; }
static GrAspectRatio_t aspect(GrAspectRatio_t a) { return GR_ASPECT_1x1 - a; }

static GrTexInfo *info2(GrTexInfo *o, const G3TexInfo *i)
{
    o->smallLod = lod(i->smallLodLog2);
    o->largeLod = lod(i->largeLodLog2);
    o->aspectRatio = aspect(i->aspectRatioLog2);
    o->format = i->format;
    o->data = i->data;
    return o;
}

FX_ENTRY(FxU32) g3_TexCalcMemRequired(GrLOD_t lmin, GrLOD_t lmax, GrAspectRatio_t a, GrTextureFormat_t fmt)
{
    return grTexCalcMemRequired(lod(lmin), lod(lmax), aspect(a), fmt);
}

FX_ENTRY(FxU32) g3_TexTextureMemRequired(FxU32 evenodd, const G3TexInfo *i)
{
    GrTexInfo t;

    return grTexTextureMemRequired(evenodd, info2(&t, i));
}

FX_ENTRY(void) g3_TexSource(GrChipID_t tmu, FxU32 addr, FxU32 evenodd, const G3TexInfo *i)
{
    GrTexInfo t;

    if (!i)
        return;
    grTexSource(tmu, addr, evenodd, info2(&t, i));
    stale = 1;                          /* skala współrzędnych zależy od proporcji */
}

FX_ENTRY(void) g3_TexMultibaseAddress(GrChipID_t tmu, GrTexBaseRange_t range, FxU32 addr, FxU32 evenodd, const G3TexInfo *i)
{
    GrTexInfo t;

    grTexMultibaseAddress(tmu, range, addr, evenodd, info2(&t, i));
}

FX_ENTRY(void) g3_TexDownloadMipMap(GrChipID_t tmu, FxU32 addr, FxU32 evenodd, const G3TexInfo *i)
{
    GrTexInfo t;

    if (i)
        grTexDownloadMipMap(tmu, addr, evenodd, info2(&t, i));
}

FX_ENTRY(void) g3_TexDownloadMipMapLevel(GrChipID_t tmu, FxU32 addr, GrLOD_t l, GrLOD_t large, GrAspectRatio_t a,
                                         GrTextureFormat_t fmt, FxU32 evenodd, void *data)
{
    grTexDownloadMipMapLevel(tmu, addr, lod(l), lod(large), aspect(a), fmt, evenodd, data);
}

FX_ENTRY(FxBool) g3_TexDownloadMipMapLevelPartial(GrChipID_t tmu, FxU32 addr, GrLOD_t l, GrLOD_t large,
                                                  GrAspectRatio_t a, GrTextureFormat_t fmt, FxU32 evenodd,
                                                  void *data, int start, int end)
{
    grTexDownloadMipMapLevelPartial(tmu, addr, lod(l), lod(large), aspect(a), fmt, evenodd, data, start, end);
    return FXTRUE;
}

/* Jeden zestaw tablic dla wszystkich TMU (tex.c, TABLES). */
FX_ENTRY(void) g3_TexDownloadTable(GrTexTable_t type, void *data) { grTexDownloadTable(GR_TMU0, type, data); }

FX_ENTRY(void) g3_TexDownloadTablePartial(GrTexTable_t type, void *data, int start, int end)
{
    grTexDownloadTablePartial(GR_TMU0, type, data, start, end);
}

FX_ENTRY(void) g3_TexNCCTable(GrNCCTable_t table)
{
    grTexNCCTable(GR_TMU0, table);
    grTexNCCTable(GR_TMU1, table);
}

static FxBool info3(Gu3dfInfo *i, FxBool ok)
{
    if (ok) {
        i->header.small_lod = lod(i->header.small_lod);
        i->header.large_lod = lod(i->header.large_lod);
        i->header.aspect_ratio = aspect(i->header.aspect_ratio);
    }
    return ok;
}

FX_ENTRY(FxBool) g3_3dfGetInfo(const char *name, Gu3dfInfo *i) { return info3(i, gu3dfGetInfo(name, i)); }
FX_ENTRY(FxBool) g3_3dfLoad(const char *name, Gu3dfInfo *i) { return info3(i, gu3dfLoad(name, i)); }

/* ------------------------------------------------------------ obraz, gamma */

FX_ENTRY(FxBool) g3_LfbWriteRegion(GrBuffer_t dst, FxU32 x, FxU32 y, GrLfbSrcFmt_t fmt, FxU32 w, FxU32 h,
                                   FxBool pipe, FxI32 stride, void *data)
{
    return fmt <= GR_LFB_SRC_FMT_ZA16 && g2_lfb_region(dst, x, y, fmt, g2.s.origin, w, h, pipe, stride, data);
}

FX_ENTRY(void) g3_LoadGammaTable(FxU32 n, FxU32 *r, FxU32 *g, FxU32 *b) { g2_win_ramp(n, r, g, b); }

FX_ENTRY(void) g3_GammaCorrectionRGB(float r, float g, float b)
{
    const float gamma[3] = { r, g, b };
    FxU32 v[3][256];
    int k, i;

    for (k = 0; k < 3; k++)
        for (i = 0; i < 256; i++)
            v[k][i] = gamma[k] > 0 ? (FxU32)(pow(i / 255.0, 1.0 / gamma[k]) * 255.0 + 0.5) : (FxU32)i;
    g2_win_ramp(256, v[0], v[1], v[2]);
}
