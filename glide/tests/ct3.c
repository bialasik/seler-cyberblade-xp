/*
 * CONFORM.EXE --v3 albo --v3clip: te same sceny przez glide3x.dll. Tablica gl zostaje taka jak w Glide 2.x,
 * a funkcje niżej przekładają ją na 3.x tak, jak zrobiłaby to gra przeniesiona ze starszego Glide.
 *   --v3      współrzędne okna, układ wierzchołka jak GrVertex, trójkąty przez grDrawTriangle
 *   --v3clip  współrzędne przycinania z przesuniętym widokiem i zakresem głębi, trójkąty z tablicy
 * Dalej własne testy 3.x (t50…). Obraz parzysty: sprawdzana droga, następny: wzorzec.
 */
#include "ct.h"
#include "../g2.h"
#include "../glide3.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

struct g2_ctx g2;                       /* gutex.c zapisuje do niego stan, który w 3.x nie istnieje */

#define V3FUNCS \
    X(void, grGlideInit, 0, (void)) \
    X(FxU32, grGet, 12, (FxU32, FxU32, FxI32 *)) \
    X(const char *, grGetString, 4, (FxU32)) \
    X(GrProc, grGetProcAddress, 4, (const char *)) \
    X(FxI32, grQueryResolutions, 8, (const G3Resolution *, G3Resolution *)) \
    X(GrContext_t, grSstWinOpen, 28, (FxU32, FxU32, FxU32, GrColorFormat_t, GrOriginLocation_t, int, int)) \
    X(FxBool, grSstWinClose, 4, (GrContext_t)) \
    X(FxBool, grSelectContext, 4, (GrContext_t)) \
    X(void, grFinish, 0, (void)) \
    X(void, grFlush, 0, (void)) \
    X(void, grGlideGetState, 4, (void *)) \
    X(void, grGlideSetState, 4, (const void *)) \
    X(void, grGlideGetVertexLayout, 4, (void *)) \
    X(void, grGlideSetVertexLayout, 4, (const void *)) \
    X(void, grVertexLayout, 12, (FxU32, FxI32, FxU32)) \
    X(void, grCoordinateSpace, 4, (FxU32)) \
    X(void, grViewport, 16, (FxI32, FxI32, FxI32, FxI32)) \
    X(void, grDepthRange, 8, (float, float)) \
    X(void, grEnable, 4, (FxU32)) \
    X(void, grDisable, 4, (FxU32)) \
    X(FxBool, grReset, 4, (FxU32)) \
    X(void, grDrawPoint, 4, (const void *)) \
    X(void, grDrawLine, 8, (const void *, const void *)) \
    X(void, grDrawTriangle, 12, (const void *, const void *, const void *)) \
    X(void, grAADrawTriangle, 24, (const void *, const void *, const void *, FxBool, FxBool, FxBool)) \
    X(void, grDrawVertexArray, 12, (FxU32, FxU32, void *)) \
    X(void, grDrawVertexArrayContiguous, 16, (FxU32, FxU32, void *, FxU32)) \
    X(void, grFogMode, 4, (GrFogMode_t)) \
    X(FxU32, grTexCalcMemRequired, 16, (GrLOD_t, GrLOD_t, GrAspectRatio_t, GrTextureFormat_t)) \
    X(FxU32, grTexTextureMemRequired, 8, (FxU32, const G3TexInfo *)) \
    X(void, grTexSource, 16, (GrChipID_t, FxU32, FxU32, const G3TexInfo *)) \
    X(void, grTexMultibaseAddress, 20, (GrChipID_t, GrTexBaseRange_t, FxU32, FxU32, const G3TexInfo *)) \
    X(void, grTexDownloadMipMap, 16, (GrChipID_t, FxU32, FxU32, const G3TexInfo *)) \
    X(void, grTexDownloadMipMapLevel, 32, (GrChipID_t, FxU32, GrLOD_t, GrLOD_t, GrAspectRatio_t, GrTextureFormat_t, FxU32, void *)) \
    X(FxBool, grTexDownloadMipMapLevelPartial, 40, (GrChipID_t, FxU32, GrLOD_t, GrLOD_t, GrAspectRatio_t, GrTextureFormat_t, FxU32, void *, int, int)) \
    X(void, grTexDownloadTable, 8, (GrTexTable_t, void *)) \
    X(void, grTexDownloadTablePartial, 16, (GrTexTable_t, void *, int, int)) \
    X(void, grTexNCCTable, 4, (GrNCCTable_t)) \
    X(FxBool, grLfbWriteRegion, 36, (GrBuffer_t, FxU32, FxU32, GrLfbSrcFmt_t, FxU32, FxU32, FxBool, FxI32, void *)) \
    X(void, grLoadGammaTable, 16, (FxU32, FxU32 *, FxU32 *, FxU32 *)) \
    X(void, guGammaCorrectionRGB, 12, (float, float, float))

static struct {
#define X(ret, name, bytes, args) ret (WINAPI *name) args;
    V3FUNCS
#undef X
} g3;

static int mode, hint, asp[2] = { GR_ASPECT_1x1, GR_ASPECT_1x1 };
static GrContext_t ctx;

/* ------------------------------------------------------------ wierzchołki */

struct cv { float s1, t1, q1, x, y, z, w, q0, fog, a, r, g, b, s0, t0; };

enum { VX = 64, VY = -16, VS = 512 };   /* widok, który nie pokrywa się z oknem */
#define ZN 0.25f
#define ZF 0.75f

static void clip(struct cv *c, const GrVertex *v)
{
    float w = v->oow != 0 ? 1.f / v->oow : 1.f;
    int i = hint & GR_STWHINT_ST_DIFF_TMU1 ? 1 : 0;
#define KS(t) (asp[t] > GR_ASPECT_1x1 ? (float)(256 >> (asp[t] - GR_ASPECT_1x1)) : 256.f)
#define KT(t) (asp[t] < GR_ASPECT_1x1 ? (float)(256 >> (GR_ASPECT_1x1 - asp[t])) : 256.f)

    c->x = (v->x - VX - VS / 2) / (VS / 2) * w;
    c->y = (v->y - VY - VS / 2) / (VS / 2) * w;
    c->z = (v->ooz / 65535.f - (ZF + ZN) / 2) / ((ZF - ZN) / 2) * w;
    c->w = w;
    c->fog = v->z * w;
    c->a = v->a / 255.f;
    c->r = v->r / 255.f;
    c->g = v->g / 255.f;
    c->b = v->b / 255.f;
    c->s0 = v->tmuvtx[0].sow * w / KS(0);
    c->t0 = v->tmuvtx[0].tow * w / KT(0);
    c->s1 = v->tmuvtx[i].sow * w / KS(1);
    c->t1 = v->tmuvtx[i].tow * w / KT(1);
    c->q0 = v->tmuvtx[0].oow * w;
    c->q1 = v->tmuvtx[1].oow * w;
}

static void layout(void)
{
#define L(p, m, on) g3.grVertexLayout(G3_PARAM_##p, mode == 2 ? (int)offsetof(struct cv, m) : -1, on)
#define LW(p, m, on) g3.grVertexLayout(G3_PARAM_##p, (int)offsetof(GrVertex, m), on)
    int st1 = (hint & GR_STWHINT_ST_DIFF_TMU1) != 0, q0 = (hint & GR_STWHINT_W_DIFF_TMU0) != 0;
    int q1 = (hint & GR_STWHINT_W_DIFF_TMU1) != 0;

    if (mode == 2) {
        L(XY, x, 1); L(Z, z, 1); L(W, w, 1); L(Q, w, 0); L(FOG_EXT, fog, 0); L(A, a, 1); L(RGB, r, 1);
        L(ST0, s0, 1); L(ST1, s1, 1); L(Q0, q0, q0); L(Q1, q1, q1);
    } else {
        LW(XY, x, 1); LW(Z, ooz, 1); LW(W, oow, 0); LW(Q, oow, 1); LW(FOG_EXT, z, 0); LW(A, a, 1); LW(RGB, r, 1);
        LW(ST0, tmuvtx[0].sow, 1); LW(ST1, tmuvtx[1].sow, st1); LW(Q0, tmuvtx[0].oow, q0); LW(Q1, tmuvtx[1].oow, q1);
    }
}

static void WINAPI v_hints(GrHint_t type, FxU32 mask)
{
    if (type == GR_HINT_STWHINT) {
        hint = (int)mask;
        layout();
    }
}

static void WINAPI v_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    struct cv v[3];

    if (mode == 1) {
        g3.grDrawTriangle(a, b, c);
        return;
    }
    clip(&v[0], a);
    clip(&v[1], b);
    clip(&v[2], c);
    g3.grDrawVertexArrayContiguous(G3_TRIANGLES, 3, v, sizeof v[0]);
}

static void WINAPI v_aatri(const GrVertex *a, const GrVertex *b, const GrVertex *c, FxBool ab, FxBool bc, FxBool ca)
{
    struct cv v[3];

    clip(&v[0], a);
    clip(&v[1], b);
    clip(&v[2], c);
    if (mode == 1)
        g3.grAADrawTriangle(a, b, c, ab, bc, ca);
    else
        g3.grAADrawTriangle(&v[0], &v[1], &v[2], ab, bc, ca);
}

static void WINAPI v_line(const GrVertex *a, const GrVertex *b)
{
    struct cv v[2];

    clip(&v[0], a);
    clip(&v[1], b);
    if (mode == 1)
        g3.grDrawLine(a, b);
    else
        g3.grDrawVertexArrayContiguous(G3_LINES, 2, v, sizeof v[0]);
}

static void WINAPI v_aaline(const GrVertex *a, const GrVertex *b)
{
    g3.grEnable(G3_AA_ORDERED);
    v_line(a, b);
    g3.grDisable(G3_AA_ORDERED);
}

static void WINAPI v_point(const GrVertex *a)
{
    struct cv v;

    clip(&v, a);
    g3.grDrawPoint(mode == 1 ? (const void *)a : &v);
}

static void WINAPI v_poly(int n, const int *il, const GrVertex *vl)
{
    struct cv v[16];
    void *p[16];
    int i;

    for (i = 0; i < n && i < 16; i++) {
        clip(&v[i], &vl[il[i]]);
        p[i] = mode == 1 ? (void *)&vl[il[i]] : (void *)&v[i];
    }
    g3.grDrawVertexArray(G3_POLYGON, (FxU32)i, p);
}

static void WINAPI v_polylist(int n, const GrVertex *vl)
{
    struct cv v[16];
    int i;

    for (i = 0; i < n && i < 16; i++)
        clip(&v[i], &vl[i]);
    g3.grDrawVertexArrayContiguous(G3_POLYGON, (FxU32)i, mode == 1 ? (void *)vl : v, mode == 1 ? sizeof *vl : sizeof v[0]);
}

/* ------------------------------------------------------------ okno i stan */

static FxI32 get(FxU32 what)
{
    FxI32 v[8] = { -1 };

    g3.grGet(what, 4, v);
    return v[0];
}

static void WINAPI v_version(char s[80]) { lstrcpynA(s, g3.grGetString(G3_VERSION), 80); }

static FxBool WINAPI v_query(GrHwConfiguration *hw)
{
    ZeroMemory(hw, sizeof *hw);
    hw->num_sst = get(G3_NUM_BOARDS);
    hw->SSTs[0].type = GR_SSTTYPE_VOODOO;
    hw->SSTs[0].sstBoard.VoodooConfig.nTexelfx = get(G3_NUM_TMU);
    return hw->num_sst > 0;
}

static FxBool WINAPI v_open(FxU32 hwnd, FxU32 res, FxU32 ref, GrColorFormat_t cf, GrOriginLocation_t o, int nc, int na)
{
    ctx = g3.grSstWinOpen(hwnd, res, ref, cf, o, nc, na);
    if (!ctx)
        return FXFALSE;
    hint = 0;
    asp[0] = asp[1] = GR_ASPECT_1x1;
    layout();
    if (mode == 2) {
        g3.grCoordinateSpace(G3_CLIP_COORDS);
        g3.grViewport(VX, VY, VS, VS);
        g3.grDepthRange(ZN, ZF);
    }
    return FXTRUE;
}

static void WINAPI v_close(void) { g3.grSstWinClose(ctx); ctx = 0; }
static void WINAPI v_idle(void) { g3.grFinish(); }

static FxU32 view(int i)
{
    FxI32 v[4] = { 0 };

    g3.grGet(G3_VIEWPORT, sizeof v, v);
    return (FxU32)v[i];
}
static FxU32 WINAPI v_width(void) { return mode == 2 && ctx ? 640 : view(2); }
static FxU32 WINAPI v_height(void) { return mode == 2 && ctx ? 480 : view(3); }

/* Powrót pionowy: 3.x podaje tylko numer linii. */
static FxBool WINAPI v_vretrace(void)
{
    static int t;

    Sleep(9);
    return t ^= 1;
}

/* Stan 3.x ma inny rozmiar niż GrState: w GrState zostaje skrót, po nim znajdujemy zapis. */
static struct { DWORD id; BYTE b[1024]; } st[8];

static void WINAPI v_getstate(GrState *s)
{
    static int next;
    BYTE b[1024];
    DWORD id = 2166136261u;
    int i, n = get(G3_GLIDE_STATE_SIZE);

    ZeroMemory(b, sizeof b);
    ZeroMemory(s, sizeof *s);
    if (n <= 0 || n > (int)sizeof b) {
        hx_test("state-size", 0, "%d", n);
        return;
    }
    g3.grGlideGetState(b);
    for (i = 0; i < n; i++)
        id = (id ^ b[i]) * 16777619u;
    *(DWORD *)s = id;
    st[next & 7].id = id;
    memcpy(st[next++ & 7].b, b, sizeof b);
}

static void WINAPI v_setstate(const GrState *s)
{
    int i;

    for (i = 0; i < 8; i++)
        if (st[i].id == *(const DWORD *)s) {
            g3.grGlideSetState(st[i].b);
            return;
        }
}

static void WINAPI v_fogmode(GrFogMode_t m)
{
    static const BYTE to[4] = { G3_FOG_DISABLE, G3_FOG_WITH_ITERATED_ALPHA, G3_FOG_WITH_TABLE_ON_Q, G3_FOG_WITH_ITERATED_Z };

    g3.grFogMode(to[m & 3] | (m & ~0xFF));
}

static void WINAPI v_gamma(float g) { g3.guGammaCorrectionRGB(g, g, g); }

/* --------------------------------------------------------------- tekstury */

static const G3TexInfo *info(const GrTexInfo *i)
{
    static G3TexInfo o;

    o.smallLodLog2 = 8 - i->smallLod;
    o.largeLodLog2 = 8 - i->largeLod;
    o.aspectRatioLog2 = 3 - i->aspectRatio;
    o.format = i->format;
    o.data = i->data;
    return &o;
}

static FxU32 WINAPI v_calc(GrLOD_t a, GrLOD_t b, GrAspectRatio_t r, GrTextureFormat_t f)
{
    return g3.grTexCalcMemRequired(8 - a, 8 - b, 3 - r, f);
}
static FxU32 WINAPI v_need(FxU32 eo, GrTexInfo *i) { return g3.grTexTextureMemRequired(eo, info(i)); }
static void WINAPI v_source(GrChipID_t t, FxU32 at, FxU32 eo, GrTexInfo *i)
{
    asp[t & 1] = i->aspectRatio;
    g3.grTexSource(t, at, eo, info(i));
}
static void WINAPI v_down(GrChipID_t t, FxU32 at, FxU32 eo, GrTexInfo *i) { g3.grTexDownloadMipMap(t, at, eo, info(i)); }
static void WINAPI v_downlevel(GrChipID_t t, FxU32 at, GrLOD_t l, GrLOD_t big, GrAspectRatio_t r, GrTextureFormat_t f, FxU32 eo, void *d)
{
    g3.grTexDownloadMipMapLevel(t, at, 8 - l, 8 - big, 3 - r, f, eo, d);
}
static void WINAPI v_downpart(GrChipID_t t, FxU32 at, GrLOD_t l, GrLOD_t big, GrAspectRatio_t r, GrTextureFormat_t f, FxU32 eo, void *d, int a, int b)
{
    g3.grTexDownloadMipMapLevelPartial(t, at, 8 - l, 8 - big, 3 - r, f, eo, d, a, b);
}
static void WINAPI v_table(GrChipID_t t, GrTexTable_t k, void *d) { (void)t; g3.grTexDownloadTable(k, d); }
static void WINAPI v_tablepart(GrChipID_t t, GrTexTable_t k, void *d, int a, int b) { (void)t; g3.grTexDownloadTablePartial(k, d, a, b); }
static void WINAPI v_ncc(GrChipID_t t, GrNCCTable_t k) { (void)t; g3.grTexNCCTable(k); }
static FxBool WINAPI v_region(GrBuffer_t b, FxU32 x, FxU32 y, GrLfbSrcFmt_t f, FxU32 w, FxU32 h, FxI32 pitch, void *d)
{
    return g3.grLfbWriteRegion(b, x, y, f, w, h, FXFALSE, pitch, d);
}

/* Gotowe ustawienia kombinerów i pamięć tekstur gu…: ten sam plik co w glide2x.dll, na funkcjach z tablicy gl. */
#define grAlphaCombine gl.grAlphaCombine
#define grColorCombine gl.grColorCombine
#define grTexClampMode gl.grTexClampMode
#define grTexCombine gl.grTexCombine
#define grTexDownloadMipMap gl.grTexDownloadMipMap
#define grTexDownloadMipMapLevel gl.grTexDownloadMipMapLevel
#define grTexDownloadTable gl.grTexDownloadTable
#define grTexFilterMode gl.grTexFilterMode
#define grTexLodBiasValue gl.grTexLodBiasValue
#define grTexMipMapMode gl.grTexMipMapMode
#define grTexNCCTable gl.grTexNCCTable
#define grTexSource gl.grTexSource
#include "../gutex.c"
#undef grAlphaCombine
#undef grColorCombine
#undef grTexClampMode
#undef grTexCombine
#undef grTexDownloadMipMap
#undef grTexDownloadMipMapLevel
#undef grTexDownloadTable
#undef grTexFilterMode
#undef grTexLodBiasValue
#undef grTexMipMapMode
#undef grTexNCCTable
#undef grTexSource

/* clipped: 1 współrzędne okna, 2 przycinania. */
int ct3_load(HMODULE m, int clipped)
{
    static const struct { const char *name; FARPROC *to; FARPROC fn; } own[] = {
#define O(name, fn) { #name, (FARPROC *)&gl.name, (FARPROC)fn }
        O(grHints, v_hints), O(grDrawTriangle, v_tri), O(guDrawTriangleWithClip, v_tri), O(grAADrawTriangle, v_aatri),
        O(grDrawLine, v_line), O(grAADrawLine, v_aaline), O(grDrawPoint, v_point), O(grDrawPolygon, v_poly),
        O(grDrawPolygonVertexList, v_polylist), O(grGlideGetVersion, v_version), O(grSstQueryHardware, v_query),
        O(grSstWinOpen, v_open), O(grSstWinClose, v_close), O(grSstIdle, v_idle), O(grSstScreenWidth, v_width),
        O(grSstScreenHeight, v_height), O(grSstVRetraceOn, v_vretrace), O(grGlideGetState, v_getstate),
        O(grGlideSetState, v_setstate), O(grFogMode, v_fogmode), O(grGammaCorrectionValue, v_gamma),
        O(grTexCalcMemRequired, v_calc), O(grTexTextureMemRequired, v_need), O(grTexSource, v_source),
        O(grTexDownloadMipMap, v_down), O(grTexDownloadMipMapLevel, v_downlevel),
        O(grTexDownloadMipMapLevelPartial, v_downpart), O(grTexDownloadTable, v_table),
        O(grTexDownloadTablePartial, v_tablepart), O(grTexNCCTable, v_ncc), O(grLfbWriteRegion, v_region),
        O(grTexCombineFunction, grTexCombineFunction), O(guTexCombineFunction, guTexCombineFunction),
        O(guColorCombineFunction, guColorCombineFunction), O(guAlphaSource, guAlphaSource), O(guTexMemReset, guTexMemReset),
        O(guTexAllocateMemory, guTexAllocateMemory), O(guTexDownloadMipMap, guTexDownloadMipMap), O(guTexSource, guTexSource),
#undef O
    };
    int missing = 0;
    unsigned i;

#define F(name, bytes) *(FARPROC *)&gl.name = GetProcAddress(m, "_" #name "@" #bytes);
#include "glapi.inc"
#undef F
#define X(ret, name, bytes, args) *(FARPROC *)&g3.name = GetProcAddress(m, "_" #name "@" #bytes); \
    if (!g3.name) { hx_log("HX-MISSING " #name); missing++; }
    V3FUNCS
#undef X
    for (i = 0; i < sizeof own / sizeof own[0]; i++)
        *own[i].to = own[i].fn;
    mode = clipped;
    return missing;
}

/* ------------------------------------------------------ własne testy 3.x */

struct wv { float x, y; DWORD c; float q, s, t; };      /* jak w Diablo II: XY, PARGB, Q, ST0 */

static void lay_wv(void)
{
    static const BYTE all[] = { G3_PARAM_XY, G3_PARAM_Z, G3_PARAM_W, G3_PARAM_Q, G3_PARAM_FOG_EXT, G3_PARAM_A, G3_PARAM_RGB,
                                G3_PARAM_PARGB, G3_PARAM_ST0, G3_PARAM_ST1, G3_PARAM_Q0, G3_PARAM_Q1 };
    unsigned i;

    for (i = 0; i < sizeof all; i++)
        g3.grVertexLayout(all[i], 0, 0);
    g3.grVertexLayout(G3_PARAM_XY, 0, 1);
    g3.grVertexLayout(G3_PARAM_PARGB, 8, 1);
    g3.grVertexLayout(G3_PARAM_Q, 12, 1);
    g3.grVertexLayout(G3_PARAM_ST0, 16, 1);
}

static int v3_open(int naux)
{
    if (!mode) {
        hx_log("SKIP %s: tylko z --v3", ct_name);
        return -1;
    }
    if (ct_open(2, naux) < 0)
        return -1;
    g3.grCoordinateSpace(G3_WINDOW_COORDS);
    g3.grViewport(0, 0, 640, 480);
    g3.grDepthRange(0, 1.f);
    lay_wv();
    gl.grColorCombine(GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
    return 0;
}

static struct wv V(float x, float y, DWORD c)
{
    struct wv v = { x, y, c, 1.f, 0, 0 };
    return v;
}

static void decal(int fmt, int lod, int aspect, void *data)
{
    G3TexInfo i = { lod, lod, aspect, fmt, data };

    g3.grTexDownloadMipMap(0, 0, GR_MIPMAPLEVELMASK_BOTH, &i);
    g3.grTexSource(0, 0, GR_MIPMAPLEVELMASK_BOTH, &i);
    gl.grTexCombine(GR_TMU0, GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, FXFALSE, FXFALSE);
    gl.grColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    gl.grAlphaCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
}

static void quad(float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1)
{
    struct wv v[4];

    v[0] = V(x0, y0, ~0u); v[0].s = s0; v[0].t = t0;
    v[1] = V(x1, y0, ~0u); v[1].s = s1; v[1].t = t0;
    v[2] = V(x1, y1, ~0u); v[2].s = s1; v[2].t = t1;
    v[3] = V(x0, y1, ~0u); v[3].s = s0; v[3].t = t1;
    g3.grDrawVertexArrayContiguous(G3_TRIANGLE_FAN, 4, v, sizeof v[0]);
}

/* t50: tablice wierzchołków z odrzucaniem ścian; wzorzec z pojedynczych trójkątów bez odrzucania. */
#define NP 14
static void t50(void)
{
    static const DWORD col[4] = { 0xFFFF4020u, 0xFF20FF40u, 0xFF4040FFu, 0xFFFFFF20u };
    struct wv s[NP], f[NP], t[NP], w[4];
    void *p[NP];
    int pass, cull, i, k;

    if (v3_open(0) < 0) return;
    for (i = 0; i < NP; i++) {
        float a = (float)i * 6.2831853f / 12.f;

        s[i] = V(20.f + 22.f * (float)i, i & 1 ? 20.f : 100.f, col[i & 3]);
        f[i] = i ? V(480.f + 110.f * (float)cos(a), 120.f + 100.f * (float)sin(a), col[i & 3]) : V(480.f, 120.f, ~0u);
        t[i] = V(20.f + 40.f * (float)(i / 3) + (i % 3 == 1 ? 34.f : 0), 130.f + (i % 3 == 2 ? 40.f : 0), col[i & 3]);
    }
    for (pass = 0; pass < 2; pass++) {
        gl.grBufferClear(0, 0, 0);
        for (cull = 0; cull < 2; cull++) {      /* góra: ściany dodatnie zostają, dół: ujemne, więc pusto */
            float dy = 240.f * (float)cull;

            gl.grCullMode(pass ? GR_CULL_DISABLE : cull ? GR_CULL_POSITIVE : GR_CULL_NEGATIVE);
            for (i = 0; i < NP; i++) {
                s[i].y += dy; f[i].y += dy; t[i].y += dy;
                p[i] = &s[i];
            }
            if (!pass) {
                g3.grDrawVertexArray(G3_TRIANGLE_STRIP, 5, p);
                g3.grDrawVertexArray(G3_TRIANGLE_STRIP_CONTINUE, NP - 5, p + 5);
                g3.grDrawVertexArrayContiguous(G3_TRIANGLE_FAN, 6, f, sizeof f[0]);
                g3.grDrawVertexArrayContiguous(G3_TRIANGLE_FAN_CONTINUE, NP - 6, f + 6, sizeof f[0]);
                g3.grDrawVertexArrayContiguous(G3_TRIANGLES, NP, t, sizeof t[0]);
            } else if (!cull) {
                for (i = 2; i < NP; i++) {
                    g3.grDrawTriangle(&s[i - 2], &s[i - 1], &s[i]);
                    g3.grDrawTriangle(&f[0], &f[i - 1], &f[i]);
                }
                for (i = 0; i + 2 < NP; i += 3)
                    g3.grDrawTriangle(&t[i], &t[i + 1], &t[i + 2]);
            }
            gl.grCullMode(GR_CULL_DISABLE);
            for (i = 0; i < 4; i++)
                w[i] = V(30.f + 60.f * (float)i, 190.f + 30.f * (float)(i & 1) + dy, col[i]);
            if (!pass) {
                g3.grDrawVertexArrayContiguous(G3_LINE_STRIP, 4, w, sizeof w[0]);
                g3.grDrawVertexArrayContiguous(G3_POINTS, 4, w, sizeof w[0]);
            } else {
                for (i = 0; i < 3; i++)
                    g3.grDrawLine(&w[i], &w[i + 1]);
                for (i = 0; i < 4; i++)
                    g3.grDrawPoint(&w[i]);
            }
            for (k = 0; k < NP; k++) { s[k].y -= dy; f[k].y -= dy; t[k].y -= dy; }
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t51: współrzędna mgły zamiast 1/w; wzorzec: ta sama liczba podana jako Q. */
static void t51(void)
{
    struct { float x, y; DWORD c; float q, fog; } v[4];
    GrFog_t tab[GR_FOG_TABLE_SIZE];
    int pass, i, k;

    if (v3_open(0) < 0) return;
    g3.grVertexLayout(G3_PARAM_ST0, 0, 0);
    gl.grFogColorValue(0xFF4080C0u);
    gl.guFogGenerateExp(tab, 0.02f);
    gl.grFogTable(tab);
    for (pass = 0; pass < 2; pass++) {
        gl.grBufferClear(0, 0, 0);
        g3.grVertexLayout(G3_PARAM_FOG_EXT, 16, pass ? 0 : 1);
        for (k = 0; k < 4; k++) {
            g3.grFogMode((k & 1 ? G3_FOG_WITH_TABLE_ON_Q : pass ? G3_FOG_WITH_TABLE_ON_Q : G3_FOG_WITH_TABLE_ON_FOGCOORD)
                         | (k == 2 ? GR_FOG_ADD2 : k == 3 ? GR_FOG_MULT2 : 0));
            for (i = 0; i < 4; i++) {
                float far1 = i == 1 || i == 2 ? 1.f / 600.f : 1.f / 2.f;

                v[i].x = i == 1 || i == 2 ? 620.f : 20.f;
                v[i].y = 20.f + 115.f * (float)k + (i >= 2 ? 95.f : 0);
                v[i].c = 0xFFE0C020u;
                v[i].fog = far1;
                v[i].q = pass ? far1 : 1.f;
            }
            g3.grDrawVertexArrayContiguous(G3_POLYGON, 4, v, sizeof v[0]);
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t52: powtarzanie z odbiciem; wzorzec: każde powtórzenie osobno, z odwróconymi współrzędnymi. */
static void t52(void)
{
    static WORD tx[64 * 64];
    int pass, i, j, f;

    if (v3_open(0) < 0) return;
    for (i = 0; i < 64 * 64; i++)
        tx[i] = (WORD)((i & 63) >> 1 << 11 | (i >> 6) << 5 | ((i >> 3 ^ i >> 9) & 1 ? 0x1F : 0));
    decal(GR_TEXFMT_RGB_565, 6, 0, tx);
    for (pass = 0; pass < 2; pass++) {
        gl.grBufferClear(0, 0, 0);
        for (f = 0; f < 2; f++) {
            float y = 20.f + 230.f * (float)f;

            gl.grTexFilterMode(0, f ? GR_TEXTUREFILTER_BILINEAR : GR_TEXTUREFILTER_POINT_SAMPLED,
                               f ? GR_TEXTUREFILTER_BILINEAR : GR_TEXTUREFILTER_POINT_SAMPLED);
            if (!pass) {
                gl.grTexClampMode(0, 2, 2);
                quad(20.f, y, 620.f, y + 200.f, -384.f, -256.f, 384.f, 256.f);
                continue;
            }
            gl.grTexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
            for (j = -1; j < 1; j++)
                for (i = -2; i < 2; i++) {
                    float a = i == -2 ? -384.f : 256.f * (float)i, b = i == 1 ? 384.f : 256.f * (float)(i + 1);
                    float s0 = a - 256.f * (float)i, s1 = b - 256.f * (float)i;
                    float x0 = 320.f + a * 300.f / 384.f, x1 = 320.f + b * 300.f / 384.f, y0 = y + 100.f * (float)(j + 1);

                    if (i & 1) { s0 = 256.f - s0; s1 = 256.f - s1; }
                    quad(x0, y0, x1, y0 + 100.f, s0, j & 1 ? 256.f : 0, s1, j & 1 ? 0 : 256.f);
                }
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t53: paleta 6666 z przezroczystością; wzorzec: ta sama tekstura w ARGB4444. */
static void t53(void)
{
    static BYTE ix[64 * 64];
    static WORD tx[64 * 64];
    static FxU32 pal[256];
    int pass, i;

    if (v3_open(0) < 0) return;
    for (i = 0; i < 256; i++)
        pal[i] = (FxU32)(i >> 4) * 0x11000000u | (FxU32)(i & 15) * 0x110000u | (FxU32)(15 - (i & 15)) * 0x1100u | (FxU32)(i >> 4) * 0x11u;
    for (i = 0; i < 64 * 64; i++) {
        ix[i] = (BYTE)((i >> 8 & 15) << 4 | (i >> 2 & 15));
        tx[i] = (WORD)((ix[i] >> 4) << 12 | (ix[i] & 15) << 8 | (15 - (ix[i] & 15)) << 4 | ix[i] >> 4);
    }
    g3.grTexDownloadTable(3, pal);
    for (pass = 0; pass < 2; pass++) {
        gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
        gl.grBufferClear(0x00406080, 0, 0);
        decal(pass ? GR_TEXFMT_ARGB_4444 : GR_TEXFMT_P_8, 6, 0, pass ? (void *)tx : ix);
        gl.grTexFilterMode(0, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
        quad(20.f, 20.f, 310.f, 460.f, 0, 0, 256.f, 256.f);
        gl.grAlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
        quad(330.f, 20.f, 620.f, 460.f, 0, 0, 256.f, 256.f);
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t54: zakres koloru kluczowego z rozszerzenia CHROMARANGE; wzorzec liczony na procesorze. */
static void t54(void)
{
    static WORD tx[256 * 256];
    static uint8_t rgb[640 * 480 * 3];
    void (WINAPI *range)(GrColor_t, GrColor_t, FxU32);
    void (WINAPI *on)(GrChromakeyMode_t);
    int i, x, y;

    if (v3_open(0) < 0) return;
    *(GrProc *)&range = g3.grGetProcAddress("grChromaRangeExt");
    *(GrProc *)&on = g3.grGetProcAddress("grChromaRangeModeExt");
    hx_test("chromarange", range && on && !g3.grGetProcAddress("grNieMa"), "%p %p", range, on);
    if (range && on) {
        for (i = 0; i < 256 * 256; i++)
            tx[i] = (WORD)i;
        decal(GR_TEXFMT_RGB_565, 8, 0, tx);
        gl.grTexFilterMode(0, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
        gl.grBufferClear(0x00FF00FF, 0, 0);
        range(0x00C02040u, 0x0040A0C0u, 0);     /* czerwony podany odwrotnie */
        on(GR_CHROMAKEY_ENABLE);                /* wystarcza bez grChromakeyMode, jak w teście 9 z SDK */
        quad(20.f, 100.f, 276.f, 356.f, 0, 0, 256.f, 256.f);
        on(GR_CHROMAKEY_DISABLE);
        gl.grChromakeyMode(GR_CHROMAKEY_ENABLE);
        gl.grChromakeyValue(0x00FF0000u);       /* bez zakresu zwykły kolor kluczowy */
        quad(340.f, 100.f, 596.f, 356.f, 0, 0, 256.f, 256.f);
        gl.grChromakeyMode(GR_CHROMAKEY_DISABLE);
        ct_capture(GR_BUFFER_BACKBUFFER);
        for (i = 0; i < 640 * 480; i++)
            rgb[3 * i] = rgb[3 * i + 2] = 255, rgb[3 * i + 1] = 0;
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++) {
                int r = y >> 3, g = (y & 7) << 3 | x >> 5, b = x & 31, k;

                r = r << 3 | r >> 2; g = g << 2 | g >> 4; b = b << 3 | b >> 2;
                for (k = 0; k < 2; k++) {
                    uint8_t *p = &rgb[3 * ((100 + y) * 640 + (k ? 340 : 20) + x)];

                    if (k ? r == 255 && !g && !b : r >= 0x40 && r <= 0xC0 && g >= 0x20 && g <= 0xA0 && b >= 0x40 && b <= 0xC0)
                        continue;
                    p[0] = (uint8_t)r; p[1] = (uint8_t)g; p[2] = (uint8_t)b;
                }
            }
        hx_save_ppm("wzorzec", 640, 480, rgb);
    }
    ct_close();
}

/* t55: współrzędne przycinania z widokiem, Z i spakowanym kolorem; wzorzec: to samo we współrzędnych okna. */
static void t55(void)
{
    static WORD tx[64 * 32];
    struct { float x, y, z, w; DWORD c; float s, t; } v[4];
    struct { float x, y, z; DWORD c; float q, s, t; } u[4];
    int n, pass, k, i;

    if (v3_open(1) < 0) return;
    for (i = 0; i < 64 * 32; i++)
        tx[i] = (WORD)((i >> 3 ^ i >> 9) & 1 ? 0xFFFF : (i & 63) << 10 | (i >> 6) << 1);
    decal(GR_TEXFMT_RGB_565, 6, 1, tx);         /* 2x1: t biegnie do 128 */
    gl.grColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
    gl.grDepthBufferFunction(GR_CMP_GREATER);
    gl.grDepthMask(FXTRUE);
    for (n = 0; n < 4; n++) {                   /* kolor: 0 i wzorzec 1, głębia: 2 i wzorzec 3 */
        pass = n & 1;
        gl.grBufferClear(0x00203040, 0, 0);
        lay_wv();
        g3.grCoordinateSpace(pass ? G3_WINDOW_COORDS : G3_CLIP_COORDS);
        if (!pass) {
            g3.grViewport(100, 40, 400, 360);
            g3.grDepthRange(0.f, 1.f);
            g3.grVertexLayout(G3_PARAM_Z, 8, 1);
            g3.grVertexLayout(G3_PARAM_W, 12, 1);
            g3.grVertexLayout(G3_PARAM_Q, 0, 0);
            g3.grVertexLayout(G3_PARAM_PARGB, 16, 1);
            g3.grVertexLayout(G3_PARAM_ST0, 20, 1);
        } else {
            g3.grVertexLayout(G3_PARAM_Z, 8, 1);
            g3.grVertexLayout(G3_PARAM_PARGB, 12, 1);
            g3.grVertexLayout(G3_PARAM_Q, 16, 1);
            g3.grVertexLayout(G3_PARAM_ST0, 20, 1);
        }
        for (k = 0; k < 2; k++) {               /* dwie płaszczyzny w perspektywie, które się przecinają */
            for (i = 0; i < 4; i++) {
                float r = i == 1 || i == 2, d = i >= 2, w = 1.f + 3.f * (k ? 1.f - r : r);

                v[i].x = (r * 1.6f - 0.8f) * w;
                v[i].y = (d * 1.4f - 0.7f + 0.2f * (float)k) * w;
                v[i].z = (2.f / w - 1.f) * w;
                v[i].w = w;
                v[i].c = k ? 0xFFFF8080u : 0xFF80FF80u;
                v[i].s = 3.f * r;
                v[i].t = 2.f * d;
                u[i].x = v[i].x / w * 200.f + 300.f;
                u[i].y = v[i].y / w * 180.f + 220.f;
                u[i].z = 65535.f / w;
                u[i].c = v[i].c;
                u[i].q = 1.f / w;
                u[i].s = v[i].s * 256.f / w;
                u[i].t = v[i].t * 128.f / w;
            }
            g3.grDrawVertexArrayContiguous(G3_TRIANGLE_FAN, 4, pass ? (void *)u : v, pass ? sizeof u[0] : sizeof v[0]);
        }
        if (n < 2)
            ct_capture(GR_BUFFER_BACKBUFFER);
        else
            ct_capture_depth();
    }
    ct_close();
}

/* t56: zapytania. Oczekiwane liczby: karta Voodoo 3 z 16 MB. */
static void t56(void)
{
    static const struct { const char *n; FxU32 what; int count; FxI32 v[4]; } q[] = {
#define Q(n, c, ...) { #n, G3_##n, c, { __VA_ARGS__ } }
        Q(BITS_DEPTH, 1, 16), Q(BITS_RGBA, 4, 5, 6, 5, 0), Q(BITS_GAMMA, 1, 8), Q(FOG_TABLE_ENTRIES, 1, 64),
        Q(GAMMA_TABLE_ENTRIES, 1, 256), Q(MAX_TEXTURE_SIZE, 1, 256), Q(MAX_TEXTURE_ASPECT_RATIO, 1, 3), Q(NUM_BOARDS, 1, 1),
        Q(NUM_FB, 1, 1), Q(NUM_TMU, 1, 2), Q(TEXTURE_ALIGN, 1, 16), Q(PENDING_BUFFERSWAPS, 1, 0), Q(VIEWPORT, 4, 0, 0, 640, 480),
        Q(WDEPTH_MIN_MAX, 2, 0, 65535), Q(ZDEPTH_MIN_MAX, 2, 65535, 0), Q(SUPPORTS_PASSTHRU, 1, 0), Q(LFB_PIXEL_PIPE, 1, 1),
        Q(NON_POWER_OF_TWO_TEXTURES, 1, 0), Q(MEMORY_UMA, 1, 16 << 20)
#undef Q
    };
    G3Resolution t = { G3_QUERY_ANY, G3_QUERY_ANY, (int)G3_QUERY_ANY, (int)G3_QUERY_ANY }, r[128];
    FxI32 v[8];
    unsigned i, k;
    int n;

    if (v3_open(1) < 0) return;
    for (i = 0; i < sizeof q / sizeof q[0]; i++) {
        FxU32 got;

        memset(v, 0x55, sizeof v);
        got = g3.grGet(q[i].what, sizeof v, v);
        for (k = 0; k < (unsigned)q[i].count && v[k] == q[i].v[k]; k++) ;
        hx_test(q[i].n, got == (FxU32)q[i].count * 4 && k == (unsigned)q[i].count && !g3.grGet(q[i].what, 0, v),
                "%lu bajtów: %ld %ld %ld %ld", got, v[0], v[1], v[2], v[3]);
    }
    hx_stat("pamięć FB %ld TMU %ld, stan %ld B, układ wierzchołka %ld B", get(G3_MEMORY_FB), get(G3_MEMORY_TMU),
            get(G3_GLIDE_STATE_SIZE), get(G3_GLIDE_VERTEXLAYOUT_SIZE));
    hx_stat("%s | %s | %s | %s |%s|", g3.grGetString(G3_HARDWARE), g3.grGetString(G3_RENDERER), g3.grGetString(G3_VENDOR),
            g3.grGetString(G3_VERSION), g3.grGetString(G3_EXTENSION));
    hx_test("strings", !g3.grGetString(0x9F) && !g3.grGet(0, 4, v), "nieznane numery");
    n = g3.grQueryResolutions(&t, NULL) / (int)sizeof r[0];
    hx_test("resolutions", n > 0 && n <= 128 && g3.grQueryResolutions(&t, r) == n * (int)sizeof r[0], "%d trybów", n);
    for (i = 0; (int)i < n; i++)
        if (r[i].numColorBuffers == 2 && r[i].numAuxBuffers == 1)
            hx_stat("tryb %ld odświeżanie %ld bufory %d+%d", r[i].resolution, r[i].refresh, r[i].numColorBuffers, r[i].numAuxBuffers);
    t.resolution = GR_RESOLUTION_640x480;
    t.refresh = GR_REFRESH_75Hz;
    t.numColorBuffers = 2;
    t.numAuxBuffers = 1;
    n = g3.grQueryResolutions(&t, r);
    hx_test("resolution640", n == (int)sizeof r[0] && r[0].resolution == GR_RESOLUTION_640x480 && r[0].refresh == GR_REFRESH_75Hz, "%d", n);
    hx_test("context", g3.grSelectContext(ctx) && !g3.grSelectContext(0), "");
    g3.grReset(G3_STATS_TRIANGLES);
    quad(10, 10, 100, 100, 0, 0, 0, 0);
    hx_test("stats", get(G3_STATS_TRIANGLES_IN) == 2 && g3.grReset(G3_STATS_TRIANGLES) && !get(G3_STATS_TRIANGLES_IN), "");
    ct_close();
}

/* t57: zapis i odtworzenie stanu z widokiem i układem wierzchołka, zapis obrazu przez potok pikseli, tablica gammy
 * bez wpływu na bufor; wzorzec bez tych kroków. */
static void t57(void)
{
    static BYTE s[1024], l[256];
    static WORD px[100 * 100];
    static uint8_t rgb[640 * 480 * 3];
    struct wv v[3];
    FxU32 g[256];
    int pass, i, x, y;

    if (v3_open(0) < 0) return;
    for (i = 0; i < 100 * 100; i++)
        px[i] = 0xF800;
    for (i = 0; i < 256; i++)
        g[i] = (FxU32)(255 - i);
    v[0] = V(50, 50, 0xFFFF0000u);
    v[1] = V(300, 60, 0xFF00FF00u);
    v[2] = V(80, 300, 0xFF0000FFu);
    for (pass = 0; pass < 2; pass++) {
        gl.grBufferClear(0, 0, 0);
        if (!pass) {
            hx_test("sizes", get(G3_GLIDE_STATE_SIZE) <= (int)sizeof s && get(G3_GLIDE_VERTEXLAYOUT_SIZE) <= (int)sizeof l, "");
            g3.grGlideGetState(s);
            g3.grGlideGetVertexLayout(l);
            g3.grCoordinateSpace(G3_CLIP_COORDS);
            g3.grViewport(1, 2, 3, 4);
            gl.grColorMask(FXFALSE, FXFALSE);
            gl.grClipWindow(0, 0, 10, 10);
            g3.grFogMode(G3_FOG_WITH_ITERATED_ALPHA);
            g3.grReset(G3_VERTEX_PARAMETER);
            g3.grDrawTriangle(&v[0], &v[1], &v[2]);
            g3.grGlideSetState(s);
            g3.grReset(G3_VERTEX_PARAMETER);
            g3.grGlideSetVertexLayout(l);
            g3.grLoadGammaTable(256, g, g, g);
            g3.guGammaCorrectionRGB(1.f, 1.f, 1.f);
        }
        g3.grDrawTriangle(&v[0], &v[1], &v[2]);
        /* piksele z bufora przez mieszanie: czerwień w połowie na zieleni */
        gl.grConstantColorValue(0xFF00FF00u);
        gl.grColorCombine(GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_NONE, FXFALSE);
        quad(400, 100, 600, 300, 0, 0, 0, 0);
        gl.grColorCombine(GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
        if (!pass) {
            gl.grAlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
            gl.grLfbConstantAlpha(0x80);
            hx_test("pipe", g3.grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 450, 150, GR_LFB_SRC_FMT_565, 100, 100, FXTRUE, 200, px), "");
            gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
            ct_capture(GR_BUFFER_BACKBUFFER);
        } else {
            WORD *b = (WORD *)rgb;              /* wzorzec z drugiego przebiegu, kwadrat policzony */

            gl.grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 640, 480, 1280, b);
            for (y = 150; y < 250; y++)
                for (x = 450; x < 550; x++)
                    b[y * 640 + x] = 16 << 11 | 31 << 5;
            for (i = 640 * 480 - 1; i >= 0; i--) {
                WORD c = b[i];

                rgb[3 * i + 2] = (uint8_t)((c & 31) * 255 / 31);
                rgb[3 * i + 1] = (uint8_t)((c >> 5 & 63) * 255 / 63);
                rgb[3 * i] = (uint8_t)((c >> 11) * 255 / 31);
            }
            hx_save_ppm("wzorzec", 640, 480, rgb);
        }
    }
    ct_close();
}

/* t58: klucz koloru w TMU (TEXCHROMA): teksele z zakresu przezroczyste, także przy filtrowaniu. Wzorzec: te same
 * tekstury z wyzerowanymi tekselami, w formacie, który ma alfę. */
static void t58(void)
{
    static const BYTE fmt[2][5] = {
        { GR_TEXFMT_RGB_565, GR_TEXFMT_ARGB_1555, GR_TEXFMT_ARGB_4444, GR_TEXFMT_P_8, GR_TEXFMT_ALPHA_INTENSITY_88 },
        { GR_TEXFMT_ARGB_1555, GR_TEXFMT_ARGB_1555, GR_TEXFMT_ARGB_4444, GR_TEXFMT_P_8, GR_TEXFMT_ALPHA_INTENSITY_88 } };
    static WORD tx[32 * 32];
    static FxU32 pal[256];
    void (WINAPI *range)(GrChipID_t, GrColor_t, GrColor_t, FxU32);
    void (WINAPI *on)(GrChipID_t, GrChromakeyMode_t);
    int pass, k, i;

    if (v3_open(0) < 0) return;
    *(GrProc *)&range = g3.grGetProcAddress("grTexChromaRangeExt");
    *(GrProc *)&on = g3.grGetProcAddress("grTexChromaModeExt");
    hx_test("texchroma", range && on, "%p %p", range, on);
    for (pass = 0; range && on && pass < 2; pass++) {
        gl.grBufferClear(0x00204060, 0, 0);
        for (i = 0; i < 256; i++) {             /* paleta 6666 (po 8 bitów, liczy się górne 6) */
            int r = i >> 4 << 2, g = (i & 15) << 2;

            pal[i] = pass && r >= 16 && r <= 40 && g >= 8 && g <= 48 ? 0 : 0xFF000080u | (FxU32)(r << 18 | g << 10);
        }
        g3.grTexDownloadTable(3, pal);
        for (k = 0; k < 5; k++) {
            for (i = 0; i < 32 * 32; i++) {
                int x = i & 31, y = i >> 5, in = pass && x >= 8 && x <= 20 && y >= 4 && y <= 24;

                switch (fmt[pass][k]) {
                case GR_TEXFMT_RGB_565:      tx[i] = (WORD)(x << 11 | y << 6 | y >> 4 << 5 | 16); break;
                case GR_TEXFMT_ARGB_1555:    tx[i] = (WORD)(in ? 0 : 0x8000 | x << 10 | y << 5 | 16); break;
                case GR_TEXFMT_ARGB_4444:    tx[i] = (WORD)(pass && x / 2 >= 4 && x / 2 <= 10 && y / 2 >= 2 && y / 2 <= 12 ? 0
                                                    : 0xF008 | x / 2 << 8 | y / 2 << 4); break;
                case GR_TEXFMT_P_8:          ((BYTE *)tx)[i] = (BYTE)(x / 2 << 4 | y / 2); break;
                default:                     tx[i] = (WORD)(pass && x * 8 >= 64 && x * 8 <= 160 ? 0 : 0xC000 | x * 8);
                }
            }
            if (!pass && k)                     /* pierwsza tekstura leży w pamięci, zanim klucz zostanie włączony */
                on(0, 1);
            decal(fmt[pass][k], 5, 0, tx);
            gl.grTexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
            if (!pass) {
                static const FxU32 r[5][2] = { { 0x0042207B, 0x00A5C78C }, { 0x0042217B, 0x00A5C68C }, { 0x0044CC88, 0x00AA2288 },
                                               { 0x00402070, 0x00A8C890 }, { 0x00404040, 0x00A0A0A0 } };

                range(0, r[k][0], r[k][1], 0);
                on(0, 1);
            }
            gl.grAlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
            for (i = 0; i < 2; i++) {
                float x = 10.f + 125.f * (float)k, y = 60.f + 190.f * (float)i;

                gl.grTexFilterMode(0, i ? GR_TEXTUREFILTER_BILINEAR : GR_TEXTUREFILTER_POINT_SAMPLED,
                                   i ? GR_TEXTUREFILTER_BILINEAR : GR_TEXTUREFILTER_POINT_SAMPLED);
                quad(x, y, x + 120.f, y + 160.f, 0, 0, 256.f, 256.f);
            }
            on(0, 0);
        }
        gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

const ct_test ct_v3_tests[] = {
    { "t50", t50, "3.x vertex arrays and culling" },
    { "t51", t51, "3.x fog coordinate" },
    { "t52", t52, "3.x mirrored wrap" },
    { "t53", t53, "3.x 6666 palette" },
    { "t54", t54, "3.x chroma range" },
    { "t55", t55, "3.x clip coordinates" },
    { "t56", t56, "3.x queries" },
    { "t57", t57, "3.x state, layout, pixel pipe" },
    { "t58", t58, "3.x texture chroma key" },
    { NULL, NULL, NULL }
};
