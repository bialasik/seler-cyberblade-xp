/*
 * Własne testy zgodności: dwie jednostki tekstur. Wzorce RetroGPU pochodzą z karty z jedną, więc
 * wzorzec liczymy tutaj ze wzoru z podręcznika Glide: out = f·(other − local) + local itd.
 *
 * t30: 16 kombinerów TMU 0 (kolumny po dwa rzędy) w trzech widokach: sama tekstura, tekstura razy
 *      kolor wierzchołka, biel mieszana według alfy tekstury. Obraz parzysty: układ, następny: wzorzec.
 *      Klatka 0: osobne współrzędne TMU 1 (GR_STWHINT_ST_DIFF_TMU1), klatka 2: wspólne.
 * t31: podłoga z poziomami parzystymi i nieparzystymi w dwóch TMU (filtr trójliniowy), obok ten sam
 *      łańcuch w jednej TMU z najbliższym poziomem. Bez wzorca, do obejrzenia.
 */
#include "ct.h"
#include <string.h>
#include <stddef.h>

#define F(x) GR_COMBINE_FUNCTION_##x
#define A(x) GR_COMBINE_FACTOR_##x

static const struct { BYTE rf, rfac, af, afac, inv; } comb[16] = {
    { F(SCALE_OTHER), A(LOCAL), F(SCALE_OTHER), A(LOCAL_ALPHA), 0 },                    /* MULTIPLY */
    { F(SCALE_OTHER_ADD_LOCAL), A(ONE), F(SCALE_OTHER_ADD_LOCAL), A(ONE), 0 },          /* ADD */
    { F(SCALE_OTHER_MINUS_LOCAL), A(ONE), F(SCALE_OTHER_MINUS_LOCAL), A(ONE), 0 },      /* SUBTRACT */
    { F(SCALE_OTHER), A(ONE), F(SCALE_OTHER), A(ONE), 0 },                              /* OTHER */
    { F(LOCAL), A(NONE), F(LOCAL), A(NONE), 0 },                                        /* DECAL */
    { F(ZERO), A(NONE), F(ZERO), A(NONE), 1 },                                          /* ONE */
    { F(SCALE_OTHER), A(ONE_MINUS_LOCAL), F(SCALE_OTHER), A(ONE_MINUS_LOCAL), 0 },
    { F(SCALE_OTHER), A(LOCAL_ALPHA), F(SCALE_OTHER), A(LOCAL_ALPHA), 0 },
    { F(SCALE_OTHER), A(ONE_MINUS_LOCAL_ALPHA), F(SCALE_OTHER), A(ONE_MINUS_LOCAL_ALPHA), 0 },
    { F(SCALE_OTHER), A(OTHER_ALPHA), F(SCALE_OTHER), A(ONE), 0 },
    { F(BLEND), A(LOCAL_ALPHA), F(LOCAL), A(NONE), 0 },
    { F(BLEND), A(ONE_MINUS_LOCAL_ALPHA), F(SCALE_OTHER), A(ONE), 0 },
    { F(BLEND), A(OTHER_ALPHA), F(SCALE_OTHER), A(ONE), 0 },
    { F(SCALE_OTHER_ADD_LOCAL), A(ONE_MINUS_LOCAL), F(SCALE_OTHER_ADD_LOCAL), A(ONE), 0 },
    { F(SCALE_OTHER), A(LOCAL), F(LOCAL), A(NONE), 0 },
    { F(ZERO), A(NONE), F(ZERO), A(NONE), 0 },                                          /* ZERO */
};

/* Teksele: składowe 0..15, kolejność a r g b. */
static void texel(int tmu, int x, int y, int *c)
{
    if (tmu == 0) { c[0] = 2 * x + 1; c[1] = 15 - 2 * x; c[2] = 2 * y; c[3] = (x ^ y) & 1 ? 12 : 4; }
    else          { c[0] = 15 - 2 * y; c[1] = 2 * y + 1; c[2] = (x + y) & 1 ? 15 : 6; c[3] = 14 - 2 * x; }
}

static int one(int func, int fac, int inv, int l, int la, int o, int oa)
{
    int f = 0, r;

    switch (fac & 7) {
    case A(LOCAL): f = l; break;
    case A(OTHER_ALPHA): f = oa; break;
    case A(LOCAL_ALPHA): f = la; break;
    default: break;
    }
    if (fac & 8) f = 255 - f;
    switch (func) {
    case F(LOCAL): r = l; break;
    case F(SCALE_OTHER): r = f * o / 255; break;
    case F(SCALE_OTHER_ADD_LOCAL): r = f * o / 255 + l; break;
    case F(SCALE_OTHER_MINUS_LOCAL): r = f * (o - l) / 255; break;
    case F(BLEND): r = f * (o - l) / 255 + l; break;
    default: r = 0; break;
    }
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    return inv ? 255 - r : r;
}

static void t30(void)
{
    static WORD tx[64];
    static uint8_t rgb[640 * 480 * 3];
    GrTexInfo ti;
    int t, x, y, k, i, view, pass, c[4];

    if (ct_open(2, 0) < 0) return;
    ti.smallLod = ti.largeLod = GR_LOD_8;
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_ARGB_4444;
    ti.data = tx;
    for (t = 0; t < 2; t++) {
        for (i = 0; i < 64; i++) {
            texel(t, i & 7, i >> 3, c);
            tx[i] = (WORD)(c[0] << 12 | c[1] << 8 | c[2] << 4 | c[3]);
        }
        gl.grTexDownloadMipMap(t, 0x4000 * (t + 1), GR_MIPMAPLEVELMASK_BOTH, &ti);
        gl.grTexSource(t, 0x4000 * (t + 1), GR_MIPMAPLEVELMASK_BOTH, &ti);
        gl.grTexClampMode(t, GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_WRAP);
    }
    gl.grTexCombineFunction(GR_TMU1, GR_TEXTURECOMBINE_DECAL);
    gl.grConstantColorValue(0xFFFFFFFFu);
    for (pass = 0; pass < 2; pass++) {
        gl.grHints(GR_HINT_STWHINT, pass ? 0 : GR_STWHINT_ST_DIFF_TMU1);
        gl.grBufferClear(0, 0, 0);
        memset(rgb, 0, sizeof rgb);
        for (view = 0; view < 3; view++) {
            gl.grAlphaBlendFunction(view == 2 ? GR_BLEND_SRC_ALPHA : GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
            gl.grAlphaCombine(F(SCALE_OTHER), A(ONE), GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
            if (view == 2)
                gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_NONE, FXFALSE);
            else
                gl.grColorCombine(F(SCALE_OTHER), view ? A(LOCAL) : A(ONE), GR_COMBINE_LOCAL_ITERATED,
                                  GR_COMBINE_OTHER_TEXTURE, FXFALSE);
            for (k = 0; k < 16; k++) {
                GrVertex v[4];
                int x0 = 8 + k % 8 * 80, y0 = 8 + (view * 2 + k / 8) * 80;

                gl.grTexCombine(GR_TMU0, comb[k].rf, comb[k].rfac, comb[k].af, comb[k].afac, comb[k].inv, comb[k].inv);
                for (i = 0; i < 4; i++) {
                    int r = i == 1 || i == 2, d = i >= 2;

                    ct_vtx(&v[i], (float)(x0 + 64 * r), (float)(y0 + 64 * d), r ? 255 : 0, d ? 255 : 64, 255, 255);
                    v[i].tmuvtx[0].sow = 256.f * r;
                    v[i].tmuvtx[0].tow = 256.f * d;
                    v[i].tmuvtx[1].sow = 256.f * r + 96.f;      /* o 3 teksele dalej */
                    v[i].tmuvtx[1].tow = 256.f * d + 160.f;     /* o 5 */
                    v[i].tmuvtx[1].oow = 1.f;
                }
                gl.grDrawTriangle(&v[0], &v[1], &v[2]);
                gl.grDrawTriangle(&v[0], &v[2], &v[3]);
                for (y = 0; y < 64; y++)
                    for (x = 0; x < 64; x++) {
                        uint8_t *p = &rgb[3 * ((y0 + y) * 640 + x0 + x)];
                        int l[4], o[4], q, e[4], it[3];

                        texel(0, x >> 3, y >> 3, l);
                        texel(1, ((x >> 3) + (pass ? 0 : 3)) & 7, ((y >> 3) + (pass ? 0 : 5)) & 7, o);
                        for (q = 0; q < 4; q++) { l[q] *= 17; o[q] *= 17; }
                        e[0] = one(comb[k].af, comb[k].afac, comb[k].inv, l[0], l[0], o[0], o[0]);
                        for (q = 1; q < 4; q++)
                            e[q] = one(comb[k].rf, comb[k].rfac, comb[k].inv, l[q], l[0], o[q], o[0]);
                        it[0] = (2 * x + 1) * 255 / 128;
                        it[1] = 64 + (2 * y + 1) * 191 / 128;
                        it[2] = 255;
                        for (q = 0; q < 3; q++)
                            p[q] = (uint8_t)(view == 2 ? e[0] : view == 1 ? e[q + 1] * it[q] / 255 : e[q + 1]);
                    }
            }
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
        hx_save_ppm("wzorzec", 640, 480, rgb);
    }
    gl.grHints(GR_HINT_STWHINT, 0);
    gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
    ct_close();
}

static void t31(void)
{
    static WORD tx[128 * 128 * 2];
    static const WORD col[8] = { 0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF, 0x8410 };
    GrTexInfo ti;
    WORD *p = tx;
    int l, i, k;

    if (ct_open(2, 0) < 0) return;
    for (l = 0; l < 8; l++)
        for (i = 0; i < (128 >> l) * (128 >> l); i++)
            *p++ = col[l];
    ti.smallLod = GR_LOD_1;
    ti.largeLod = GR_LOD_128;
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_RGB_565;
    ti.data = tx;
    gl.grTexDownloadMipMap(GR_TMU0, 0, GR_MIPMAPLEVELMASK_EVEN, &ti);
    gl.grTexDownloadMipMap(GR_TMU1, 0, GR_MIPMAPLEVELMASK_ODD, &ti);
    gl.grTexDownloadMipMap(GR_TMU0, 0x40000, GR_MIPMAPLEVELMASK_BOTH, &ti);
    gl.grColorCombine(F(SCALE_OTHER), A(ONE), GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    gl.grBufferClear(0, 0, 0);
    for (i = 0; i < 2; i++) {
        gl.grTexClampMode(i, GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_WRAP);
        gl.grTexFilterMode(i, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
    }
    for (k = 0; k < 2; k++) {
        GrVertex v[4];

        if (k == 0) {
            gl.grTexSource(GR_TMU0, 0, GR_MIPMAPLEVELMASK_EVEN, &ti);
            gl.grTexSource(GR_TMU1, 0, GR_MIPMAPLEVELMASK_ODD, &ti);
            gl.grTexMipMapMode(GR_TMU0, GR_MIPMAP_NEAREST, FXTRUE);
            gl.grTexMipMapMode(GR_TMU1, GR_MIPMAP_NEAREST, FXTRUE);
            gl.grTexCombineFunction(GR_TMU1, GR_TEXTURECOMBINE_DECAL);
            gl.grTexCombineFunction(GR_TMU0, GR_TEXTURECOMBINE_TRILINEAR_EVEN);
        } else {
            gl.grTexSource(GR_TMU0, 0x40000, GR_MIPMAPLEVELMASK_BOTH, &ti);
            gl.grTexMipMapMode(GR_TMU0, GR_MIPMAP_NEAREST, FXFALSE);
            gl.grTexCombineFunction(GR_TMU0, GR_TEXTURECOMBINE_DECAL);
        }
        for (i = 0; i < 4; i++) {
            int r = i == 1 || i == 2, d = i >= 2;
            float w = d ? 1.f : 1.f / 60.f;

            ct_vtx(&v[i], k * 320.f + 310.f * r, d ? 480.f : 20.f, 255, 255, 255, 255);
            v[i].oow = v[i].tmuvtx[0].oow = v[i].tmuvtx[1].oow = w;
            v[i].tmuvtx[0].sow = v[i].tmuvtx[1].sow = 512.f * r * w;
            v[i].tmuvtx[0].tow = v[i].tmuvtx[1].tow = d ? 0 : 60000.f * w;
        }
        gl.grDrawTriangle(&v[0], &v[1], &v[2]);
        gl.grDrawTriangle(&v[0], &v[2], &v[3]);
    }
    ct_capture(GR_BUFFER_BACKBUFFER);
    ct_close();
}

/* t32: rozdzielczości spoza listy .drv: ramka na brzegu, szachownica i przekątne. Klatki z ekranu
 * zapisuje biblioteka (GLIDE.INI: shot=1), tu tylko rysowanie. */
static void t32(void)
{
    static const struct { int res, w, h; } m[] = {
        { GR_RESOLUTION_512x384, 512, 384 }, { GR_RESOLUTION_320x240, 320, 240 }, { GR_RESOLUTION_640x400, 640, 400 },
    };
    unsigned k;
    int x, y, f;

    for (k = 0; k < sizeof m / sizeof m[0]; k++) {
        float w = (float)m[k].w, h = (float)m[k].h;

        gl.grGlideInit();
        gl.grSstSelect(0);
        if (!gl.grSstWinOpen(0, m[k].res, GR_REFRESH_60Hz, GR_COLORFORMAT_ARGB, GR_ORIGIN_UPPER_LEFT, 2, 1)) {
            hx_test("open", 0, "%dx%d", m[k].w, m[k].h);
            continue;
        }
        hx_test("size", gl.grSstScreenWidth() == (FxU32)m[k].w && gl.grSstScreenHeight() == (FxU32)m[k].h, "%dx%d", m[k].w, m[k].h);
        for (f = 0; f < 2; f++) {
            gl.grBufferClear(0x00FFFFFF, 0, 0);
            ct_tri(1, 1, w - 1, 1, 1, h - 1, 0x202020);
            ct_tri(w - 1, 1, w - 1, h - 1, 1, h - 1, 0x202020);
            for (y = 0; y < 6; y++)
                for (x = y & 1; x < 8; x += 2) {
                    float a = w * (float)x / 8, b = h * (float)y / 6;
                    ct_tri(a + 4, b + 4, a + w / 8 - 4, b + 4, a + 4, b + h / 6 - 4, 0xFF0000u >> (8 * (y % 3)));
                }
            gl.grBufferSwap(1);
        }
        gl.grSstIdle();
        ct_close();
    }
}

/* t33: czyszczenie pod kokpitem (podręcznik 2.4, rozdział 7): tło w trybie COMPARE_TO_BIAS porównuje stałą,
 * a zapisuje własną głębię, potem świat z GR_CMP_LESS. Wzorzec: tło i świat zwykłą drogą, kokpit na końcu.
 * Klatki 0, 1: bufor W, porównanie NOTEQUAL; 2, 3: bufor Z, porównanie LESS; 4, 5: jak 0, ale tło ma
 * oow = 65536, które w Voodoo zawija się do najdalszej głębi (tak czyści Uprising). */
static void cockpit(int wbuf)
{
    static const float s[4][6] = { { 0, 380, 640, 380, 640, 480 }, { 0, 380, 640, 480, 0, 480 },
                                   { 0, 0, 200, 0, 0, 160 }, { 300, 60, 420, 100, 330, 170 } };
    GrVertex v[3];
    int i, k;

    gl.grDepthBufferMode(wbuf ? GR_DEPTHBUFFER_WBUFFER : GR_DEPTHBUFFER_ZBUFFER);
    gl.grDepthBufferFunction(GR_CMP_ALWAYS);
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            ct_vtx(&v[k], s[i][2 * k], s[i][2 * k + 1], 255, 60.f * i, 0, 255);
            v[k].oow = 1.f;
            v[k].ooz = 0;
        }
        gl.grDrawTriangle(&v[0], &v[1], &v[2]);
    }
}

static void t33(void)
{
    int f, ref, i, k;

    if (ct_open(2, 1) < 0) return;
    gl.grColorCombine(GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE, GR_COMBINE_LOCAL_ITERATED,
                      GR_COMBINE_OTHER_NONE, FXFALSE);
    gl.grDepthMask(FXTRUE);
    for (f = 0; f < 6; f++) {
        int wbuf = f < 2 || f > 3, bg;
        ref = f & 1;
        gl.grBufferClear(0, 0, 0xFFFF);
        if (!ref)
            cockpit(wbuf);
        for (bg = 0; bg < 2; bg++) {            /* dwie klatki gry: druga czyści po pierwszej */
            GrVertex v[4];

            if (ref)
                gl.grDepthBufferFunction(GR_CMP_ALWAYS);
            else {
                gl.grDepthBufferMode(wbuf ? GR_DEPTHBUFFER_WBUFFER_COMPARE_TO_BIAS : GR_DEPTHBUFFER_ZBUFFER_COMPARE_TO_BIAS);
                gl.grDepthBiasLevel(0);
                gl.grDepthBufferFunction(wbuf ? GR_CMP_NOTEQUAL : GR_CMP_LESS);
            }
            if (ref)
                gl.grDepthBufferMode(wbuf ? GR_DEPTHBUFFER_WBUFFER : GR_DEPTHBUFFER_ZBUFFER);
            for (i = 0; i < 4; i++) {
                int r = i == 1 || i == 2, d = i >= 2;
                ct_vtx(&v[i], 640.f * r, 480.f * d, 0, d ? 120 : 0, bg ? 255 : 100, 255);
                v[i].oow = r ? 1.f / 9000.f : 1.f / 5.f;
                v[i].ooz = r ? 64000.f : 9000.f;
                if (f > 3)
                    v[i].oow = ref ? 1.f / 70000.f : 65536.f;
            }
            gl.grDrawTriangle(&v[0], &v[1], &v[2]);
            gl.grDrawTriangle(&v[0], &v[2], &v[3]);
            gl.grDepthBufferMode(wbuf ? GR_DEPTHBUFFER_WBUFFER : GR_DEPTHBUFFER_ZBUFFER);
            gl.grDepthBufferFunction(GR_CMP_LESS);
            for (k = 0; k < 6; k++) {
                for (i = 0; i < 3; i++) {
                    ct_vtx(&v[i], i == 1 ? 630.f : 10.f + 20 * k, 30.f + 70 * k + (i == 2 ? 90 : 0) + 25 * bg, 40.f * k, 255, 40.f * k, 255);
                    v[i].oow = 1.f / (8.f + 40.f * k * k);
                    v[i].ooz = 15000.f + 8000.f * k;
                }
                gl.grDrawTriangle(&v[0], &v[1], &v[2]);
            }
        }
        if (ref)
            cockpit(wbuf);
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t35: kombinery TMU z trzecim stopniem (docs-pl/43): wypukłości T1 − T0 + alfa, także razy kolor i plus
 * stała, mieszanie razy kolor na tym, co leży w buforze (2·dst·src), alfa local jako kolor, a w ostatnim
 * polu dalsza warstwa zasłonięta bliższą. Obraz 0: układ, 1: wzorzec ze wzoru. */
static void t35(void)
{
    enum { TEX, ITER, KONST, PLUS };
    static const struct { BYTE rf, rfac, cc, depth, back, varied; } m[8] = {
        { F(SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA), A(ONE), TEX, 0, 0, 0 },
        { F(SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA), A(ONE), ITER, 0, 0, 0 },
        { F(SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA), A(ONE), KONST, 1, 0, 0 },
        { F(SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA), A(ONE), PLUS, 1, 0, 0 },
        { F(BLEND), A(OTHER_ALPHA), ITER, 1, 1, 1 },
        { F(SCALE_OTHER_ADD_LOCAL_ALPHA), A(ONE), TEX, 0, 0, 1 },
        { F(LOCAL_ALPHA), A(NONE), TEX, 0, 0, 1 },
        { F(BLEND), A(OTHER_ALPHA), ITER, 1, 0, 1 },
    };
    static WORD tx[3][64];
    static uint8_t rgb[640 * 480 * 3];
    GrTexInfo ti;
    int t, x, y, i, k, q, layer;

#define I0(x, y) ((((x) * 5 + (y) * 3) & 7) * 24 + 40)
#define I1(x, y) ((((x) * 3 + (y) * 5) & 7) * 22 + 60)
#define A0(x, y) ((x) * 30 + 10)
#define A1(x, y) ((y) * 36)
    if (ct_open(2, 1) < 0) return;
    ti.smallLod = ti.largeLod = GR_LOD_8;
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_ALPHA_INTENSITY_88;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            tx[0][y * 8 + x] = (WORD)(128 << 8 | I0(x, y));
            tx[1][y * 8 + x] = (WORD)(A0(x, y) << 8 | I0(x, y));
            tx[2][y * 8 + x] = (WORD)(A1(x, y) << 8 | I1(x, y));
        }
    for (t = 0; t < 3; t++) {
        ti.data = tx[t];
        gl.grTexDownloadMipMap(t == 2, 0x4000 * (t + 1), GR_MIPMAPLEVELMASK_BOTH, &ti);
    }
    gl.grTexSource(GR_TMU1, 0xC000, GR_MIPMAPLEVELMASK_BOTH, &ti);
    gl.grTexCombine(GR_TMU1, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    gl.grHints(GR_HINT_STWHINT, 0);
    gl.grAlphaCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_NONE, FXFALSE);
    gl.grConstantColorValue(0x40C08040u);
    gl.grDepthBufferFunction(GR_CMP_LEQUAL);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
    gl.grDepthMask(FXTRUE);
    gl.grBufferClear(0, 0, GR_WDEPTHVALUE_FARTHEST);
    memset(rgb, 0, sizeof rgb);
    for (k = 0; k < 8; k++)
        for (layer = m[k].back ? 0 : 1; layer < (k == 7 ? 3 : 2); layer++) {
            GrVertex v[4];
            int x0 = 8 + k % 4 * 158, y0 = 8 + k / 4 * 232, pass;

            /* warstwa 0: szare tło, 1: właściwa, 2: dalsza, której nie widać */
            gl.grDepthBufferMode(m[k].depth ? GR_DEPTHBUFFER_WBUFFER : GR_DEPTHBUFFER_DISABLE);
            gl.grDepthMask(m[k].depth ? FXTRUE : FXFALSE);
            gl.grTexSource(GR_TMU0, m[k].varied ? 0x8000 : 0x4000, GR_MIPMAPLEVELMASK_BOTH, &ti);
            gl.grTexCombine(GR_TMU0, m[k].rf, m[k].rfac, F(LOCAL), A(NONE), FXFALSE, FXFALSE);
            pass = layer && m[k].back;
            gl.grAlphaBlendFunction(pass ? GR_BLEND_DST_COLOR : GR_BLEND_ONE, pass ? GR_BLEND_SRC_COLOR : GR_BLEND_ZERO,
                                    GR_BLEND_ONE, GR_BLEND_ZERO);
            if (!layer)
                gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
            else if (m[k].cc == PLUS)
                gl.grColorCombine(F(SCALE_OTHER_ADD_LOCAL_ALPHA), A(ONE), GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
            else
                gl.grColorCombine(F(SCALE_OTHER), m[k].cc == TEX ? A(ONE) : A(LOCAL),
                                  m[k].cc == KONST ? GR_COMBINE_LOCAL_CONSTANT : GR_COMBINE_LOCAL_ITERATED,
                                  GR_COMBINE_OTHER_TEXTURE, FXFALSE);
            for (i = 0; i < 4; i++) {
                int r = i == 1 || i == 2, d = i >= 2;
                float w = layer == 2 ? 1.f / 32.f : 1.f / 8.f;

                ct_vtx(&v[i], (float)(x0 + 128 * r), (float)(y0 + 128 * d), layer ? r ? 255 : 64 : 160,
                       layer ? d ? 255 : 128 : 160, layer ? 200 : 160, 255);
                v[i].oow = v[i].tmuvtx[0].oow = v[i].tmuvtx[1].oow = w;
                v[i].tmuvtx[0].sow = v[i].tmuvtx[1].sow = 256.f * r * w;
                v[i].tmuvtx[0].tow = v[i].tmuvtx[1].tow = 256.f * d * w;
            }
            gl.grDrawTriangle(&v[0], &v[1], &v[2]);
            gl.grDrawTriangle(&v[0], &v[2], &v[3]);
            for (y = 0; layer == 1 && y < 128; y++)
                for (x = 0; x < 128; x++) {
                    int tx0 = x >> 4, ty = y >> 4, it[3], c, b;
                    int l = I0(tx0, ty), la = m[k].varied ? A0(tx0, ty) : 128, o = I1(tx0, ty), oa = A1(tx0, ty);
                    static const int kc[3] = { 0xC0, 0x80, 0x40 };

                    it[0] = 64 + (2 * x + 1) * 191 / 256;
                    it[1] = 128 + (2 * y + 1) * 127 / 256;
                    it[2] = 200;
                    if (m[k].rf == F(BLEND))
                        c = (oa * o + (255 - oa) * l) / 255;
                    else
                        c = m[k].rf == F(LOCAL_ALPHA) ? la : m[k].rf == F(SCALE_OTHER_ADD_LOCAL_ALPHA) ? o + la : o - l + la;
                    c = c < 0 ? 0 : c > 255 ? 255 : c;
                    for (q = 0; q < 3; q++) {
                        b = m[k].cc == ITER ? c * it[q] / 255 : m[k].cc == KONST ? c * kc[q] / 255 : m[k].cc == PLUS ? c + 0x40 : c;
                        if (m[k].back)
                            b = 2 * b * 160 / 255;
                        rgb[3 * ((y0 + y) * 640 + x0 + x) + q] = (uint8_t)(b > 255 ? 255 : b);
                    }
                }
        }
    ct_capture(GR_BUFFER_BACKBUFFER);
    hx_save_ppm("wzorzec", 640, 480, rgb);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
    gl.grDepthMask(FXFALSE);
    gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
    ct_close();
}

/* t36: test alfa z teksturą o stałej alfie, filtr dwuliniowy (5 wierszy formatów) i najbliższy (kolejne 5).
 * Kolumny: funkcja, wartość odniesienia, alfa. Wartość 128 mają dokładnie tylko formaty z 8 bitami alfy. */
static void t36(void)
{
    static const BYTE m[22][3] = {
        { GR_CMP_EQUAL, 255, 255 }, { GR_CMP_NOTEQUAL, 255, 255 }, { GR_CMP_GEQUAL, 255, 255 }, { GR_CMP_LESS, 255, 255 },
        { GR_CMP_GREATER, 254, 255 }, { GR_CMP_LEQUAL, 254, 255 }, { GR_CMP_EQUAL, 0, 0 }, { GR_CMP_NOTEQUAL, 0, 0 },
        { GR_CMP_GREATER, 0, 0 }, { GR_CMP_GEQUAL, 1, 0 }, { GR_CMP_LEQUAL, 0, 0 }, { GR_CMP_LESS, 1, 0 },
        { GR_CMP_GREATER, 128, 255 }, { GR_CMP_GEQUAL, 128, 0 }, { GR_CMP_GREATER, 0, 255 }, { GR_CMP_LEQUAL, 255, 255 },
        { GR_CMP_GEQUAL, 128, 128 }, { GR_CMP_GREATER, 128, 128 }, { GR_CMP_LEQUAL, 128, 128 }, { GR_CMP_LESS, 128, 128 },
        { GR_CMP_EQUAL, 128, 128 }, { GR_CMP_NOTEQUAL, 128, 128 },
    };
    static const BYTE fmts[5] = { GR_TEXFMT_AP_88, GR_TEXFMT_ALPHA_INTENSITY_88, GR_TEXFMT_ALPHA_8, GR_TEXFMT_ARGB_4444, GR_TEXFMT_ARGB_1555 };
    static uint8_t rgb[640 * 480 * 3];
    static WORD tx[3][64];
    GuTexPalette pal;
    GrTexInfo ti;
    int f, k, i, x, y;

    if (ct_open(2, 1) < 0) return;
    for (i = 0; i < 256; i++) pal.data[i] = 0xFFFFFF;
    gl.grTexDownloadTable(GR_TMU0, GR_TEXTABLE_PALETTE, &pal);
    ti.smallLod = ti.largeLod = GR_LOD_8;
    ti.aspectRatio = GR_ASPECT_1x1;
    gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_NONE, FXFALSE);
    gl.grConstantColorValue(0xFFFFFFFFu);
    gl.grAlphaCombine(F(SCALE_OTHER), A(ONE), GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    gl.grTexCombine(GR_TMU0, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    memset(rgb, 0, sizeof rgb);
    for (f = 0; f < 10; f++)
        for (k = 0; k < (f % 5 < 2 ? 22 : 16); k++) {
            int fmt = fmts[f % 5], a = m[k][2], x0 = 2 + 29 * k, y0 = 3 + 47 * f, r = m[k][1], ok, n = f * 22 + k;
            GrTextureFilterMode_t fl = f < 5 ? GR_TEXTUREFILTER_BILINEAR : GR_TEXTUREFILTER_POINT_SAMPLED;
            GrVertex q[4];

            for (i = 0; i < 64; i++)
                if (fmt == GR_TEXFMT_ALPHA_8) ((BYTE *)tx[0])[i] = (BYTE)a;
                else tx[0][i] = (WORD)(fmt == GR_TEXFMT_ARGB_4444 ? a >> 4 << 12 : fmt == GR_TEXFMT_ARGB_1555 ? a >> 7 << 15 : a << 8);
            ti.format = fmt;
            ti.data = tx[0];
            gl.grTexDownloadMipMap(GR_TMU0, 0x4000 + 0x100 * n, GR_MIPMAPLEVELMASK_BOTH, &ti);
            gl.grTexSource(GR_TMU0, 0x4000 + 0x100 * n, GR_MIPMAPLEVELMASK_BOTH, &ti);
            gl.grTexFilterMode(GR_TMU0, fl, fl);
            gl.grAlphaTestFunction(m[k][0]);
            gl.grAlphaTestReferenceValue((GrAlpha_t)r);
            for (i = 0; i < 4; i++) {
                int right = i == 1 || i == 2, d = i >= 2;
                float w = d ? 1.f / 9.f : 1.f / 7.f;

                ct_vtx(&q[i], (float)(x0 + 26 * right), (float)(y0 + 44 * d), 255, 255, 255, 255);
                q[i].oow = q[i].tmuvtx[0].oow = w;
                q[i].tmuvtx[0].sow = (13.f + 187.f * right) * w;
                q[i].tmuvtx[0].tow = (7.f + 171.f * d) * w;
            }
            gl.grDrawTriangle(&q[0], &q[1], &q[2]);
            gl.grDrawTriangle(&q[0], &q[2], &q[3]);
            ok = m[k][0] == GR_CMP_EQUAL ? a == r : m[k][0] == GR_CMP_NOTEQUAL ? a != r : m[k][0] == GR_CMP_LESS ? a < r
               : m[k][0] == GR_CMP_LEQUAL ? a <= r : m[k][0] == GR_CMP_GREATER ? a > r : a >= r;
            for (y = 0; ok && y < 44; y++)
                for (x = 0; x < 26 * 3; x++)
                    rgb[3 * ((y0 + y) * 640 + x0) + x] = 255;
        }
    ct_capture(GR_BUFFER_BACKBUFFER);
    hx_save_ppm("wzorzec", 640, 480, rgb);
    gl.grAlphaTestFunction(GR_CMP_ALWAYS);
    ct_close();
}

/* t34: pola wierzchołka, których stan nie używa, mogą zawierać śmieci (Uprising w trybie W nie wypełnia
 * ooz). Obraz 0 ze śmieciami, 1 z zerami: mają być takie same, a układ nie może stanąć. Stan jak w grze:
 * bufor W, klucz koloru, mieszanie, wąskie trójkąty, tekstury ładowane w trakcie rysowania. */
static DWORD rnd_s;
static DWORD rnd(void) { return rnd_s = rnd_s * 1664525u + 1013904223u, rnd_s >> 8; }

static void t34(void)
{
    static const DWORD junk[8] = { 0x00000044, 0x0000004C, 0x000009C0, 0x0000008C, 0x43B504F3, 0x80000021, 0x00400000, 0 };
    static WORD tx[32 * 32];
    GrTexInfo ti;
    int f, n, i, k;

    if (ct_open(2, 1) < 0) return;
    ti.smallLod = ti.largeLod = GR_LOD_32;
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_RGB_565;
    ti.data = tx;
    gl.grTexClampMode(GR_TMU0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
    gl.grTexFilterMode(GR_TMU0, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
    gl.grTexCombineFunction(GR_TMU0, GR_TEXTURECOMBINE_DECAL);
    gl.grColorCombine(F(SCALE_OTHER), A(LOCAL), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    gl.grChromakeyMode(GR_CHROMAKEY_ENABLE);
    gl.grChromakeyValue(0xFF00FF);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
    gl.grDepthBufferFunction(GR_CMP_LESS);
    gl.grDepthMask(FXTRUE);
    for (f = 0; f < 2; f++) {
        rnd_s = 1;
        for (n = 0; n < 60; n++) {
            gl.grBufferClear(0x203040, 0, 0xFFFF);
            for (k = 0; k < 900; k++) {
                GrVertex v[3];
                float x = (float)(rnd() % 640), y = (float)(rnd() % 480);

                if (k % 30 == 0) {
                    for (i = 0; i < 32 * 32; i++)
                        tx[i] = (WORD)((i ^ k ^ i >> 5) & 4 ? 0xF81F : 0x1234 * (k / 30 + 1));
                    gl.grTexDownloadMipMap(GR_TMU0, 0x400u * 2 * (FxU32)(k / 30), GR_MIPMAPLEVELMASK_BOTH, &ti);
                    gl.grTexSource(GR_TMU0, 0x400u * 2 * (FxU32)(k / 30), GR_MIPMAPLEVELMASK_BOTH, &ti);
                    gl.grAlphaBlendFunction(k & 32 ? GR_BLEND_SRC_ALPHA : GR_BLEND_ONE,
                                            k & 32 ? GR_BLEND_ONE_MINUS_SRC_ALPHA : GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
                }
                for (i = 0; i < 3; i++) {
                    DWORD z = junk[rnd() & 7], r = rnd() & 255;
                    float w = 1.f / (float)(400 + rnd() % 24000);

                    ct_vtx(&v[i], i ? x + (float)(rnd() % 160) - 80.f : x, i ? y + (float)(rnd() % 24) - 12.f : y, (float)r, (float)r, (float)r, 255);
                    v[i].x = v[i].x < 0 ? 0 : v[i].x > 640 ? 640 : v[i].x;
                    v[i].y = v[i].y < 0 ? 0 : v[i].y > 480 ? 480 : v[i].y;
                    v[i].oow = v[i].tmuvtx[0].oow = w;
                    v[i].tmuvtx[0].sow = (float)(rnd() & 255) * w;
                    v[i].tmuvtx[0].tow = (float)(rnd() & 255) * w;
                    *(DWORD *)&v[i].ooz = f ? 0 : z;
                }
                gl.grDrawTriangle(&v[0], &v[1], &v[2]);
            }
            if (n < 59)
                gl.grBufferSwap(0);
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t37: gra z dwoma buforami widzi po zamianie w tylnym swoją poprzednią klatkę, także gdy biblioteka
 * dołożyła trzeci (bufs=3). Losowe klatki: prostokąty, czyszczenie całości i części, sama głębia, LFB,
 * rysowanie do przedniego, klatki puste, zamiany z czekaniem i bez. Obrazy 0 i 2: bufor tylny i przedni,
 * 1 i 3: to samo z modelu. */
static void t37(void)
{
    static uint8_t m[2][640 * 480 * 3];
    static WORD px[128 * 96];
    int f, n, i, x, y, b = 1;

    if (ct_open(2, 1) < 0) return;
    gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_CONSTANT, GR_COMBINE_OTHER_NONE, FXFALSE);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
    gl.grDepthBufferFunction(GR_CMP_ALWAYS);
    memset(m, 0, sizeof m);
    rnd_s = 7;
    for (f = 0; f < 90; f++) {
        for (n = (int)(rnd() % 4); n > 0; n--) {
            DWORD r = rnd() & 31, g = rnd() & 63, l = rnd() & 31;
            DWORD c = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (l << 3 | l >> 2);
            int x0 = (int)(rnd() % 500), y0 = (int)(rnd() % 380), op = (int)(rnd() % 8), t = b;
            int x1 = x0 + 1 + (int)(rnd() % (DWORD)(640 - x0)), y1 = y0 + 1 + (int)(rnd() % (DWORD)(480 - y0));

            if (op == 0) {
                x0 = y0 = 0, x1 = 640, y1 = 480;
                gl.grBufferClear(c, 0, 0xFFFF);
            } else if (op == 1) {
                gl.grClipWindow((FxU32)x0, (FxU32)y0, (FxU32)x1, (FxU32)y1);
                gl.grBufferClear(c, 0, 0xFFFF);
                gl.grClipWindow(0, 0, 640, 480);
            } else if (op == 2) {
                x1 = x0 + 128, y1 = y0 + 96;
                for (i = 0; i < 128 * 96; i++) px[i] = (WORD)(r << 11 | g << 5 | l);
                gl.grLfbWriteRegion(GR_BUFFER_BACKBUFFER, (FxU32)x0, (FxU32)y0, GR_LFB_SRC_FMT_565, 128, 96, 256, px);
            } else if (op == 3) {
                gl.grColorMask(FXFALSE, FXFALSE);
                gl.grBufferClear(c, 0, 0xFFFF);
                gl.grColorMask(FXTRUE, FXFALSE);
                x1 = x0;
            } else {
                GrVertex v[4];

                if (op == 4) {
                    gl.grRenderBuffer(GR_BUFFER_FRONTBUFFER);
                    t = !b;
                }
                gl.grConstantColorValue(c);
                for (i = 0; i < 4; i++)
                    ct_vtx(&v[i], (float)(i == 1 || i == 2 ? x1 : x0), (float)(i >= 2 ? y1 : y0), 0, 0, 0, 255);
                gl.grDrawTriangle(&v[0], &v[1], &v[2]);
                gl.grDrawTriangle(&v[0], &v[2], &v[3]);
                gl.grRenderBuffer(GR_BUFFER_BACKBUFFER);
            }
            for (y = y0; y < y1; y++)
                for (x = x0; x < x1; x++) {
                    uint8_t *d = &m[t][3 * (y * 640 + x)];
                    d[0] = (uint8_t)(c >> 16), d[1] = (uint8_t)(c >> 8), d[2] = (uint8_t)c;
                }
        }
        gl.grBufferSwap(rnd() % 3 ? 1 : 0);
        b = !b;
    }
    ct_capture(GR_BUFFER_BACKBUFFER);
    hx_save_ppm("tylny", 640, 480, m[b]);
    ct_capture(GR_BUFFER_FRONTBUFFER);
    hx_save_ppm("przedni", 640, 480, m[!b]);
    ct_close();
}

/* t38: tekstura podmieniana pod tym samym adresem tuż przed trójkątem, który jej używa, przy zajętym
 * układzie. Kolumny: rozmiar 256, 128, 64 i 32. Pole z innym kolorem niż we wzorcu to teksele wzięte, zanim
 * nowa treść dotarła do pamięci TMU. Trzy obrazy z różnych chwil. */
static void t38(void)
{
    static const BYTE lod[4] = { GR_LOD_256, GR_LOD_128, GR_LOD_64, GR_LOD_32 };
    static uint8_t rgb[640 * 480 * 3];
    static WORD tx[256 * 256];
    GrTexInfo ti;
    int f, k, i, x, y;

    if (ct_open(2, 0) < 0) return;
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_RGB_565;
    ti.data = tx;
    gl.grTexCombineFunction(GR_TMU0, GR_TEXTURECOMBINE_DECAL);
    gl.grColorCombine(F(SCALE_OTHER), A(ONE), GR_COMBINE_LOCAL_NONE, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    for (f = 0; f < 60; f++) {
        gl.grBufferClear(0, 0, 0);
        for (k = 0; k < 16; k++) {
            int s = k % 4, n = 256 >> s, x0 = 160 * s, y0 = 120 * (k / 4);
            WORD c = (WORD)((f * 16 + k) * 0x2B51 ^ 0x5A5A);
            GrVertex v[4];

            for (i = 0; i < n * n; i++) tx[i] = c;
            ti.smallLod = ti.largeLod = lod[s];
            gl.grTexDownloadMipMap(GR_TMU0, 0x40000u * (FxU32)s, GR_MIPMAPLEVELMASK_BOTH, &ti);
            gl.grTexSource(GR_TMU0, 0x40000u * (FxU32)s, GR_MIPMAPLEVELMASK_BOTH, &ti);
            for (i = 0; i < 4; i++) {
                int r = i == 1 || i == 2, d = i >= 2;

                ct_vtx(&v[i], (float)(x0 + 160 * r), (float)(y0 + 120 * d), 255, 255, 255, 255);
                v[i].tmuvtx[0].sow = (float)(256 * r);
                v[i].tmuvtx[0].tow = (float)(256 * d);
            }
            gl.grDrawTriangle(&v[0], &v[1], &v[2]);
            gl.grDrawTriangle(&v[0], &v[2], &v[3]);
            for (y = y0; y < y0 + 120; y++)
                for (x = x0; x < x0 + 160; x++) {
                    uint8_t *d = &rgb[3 * (y * 640 + x)];
                    d[0] = (uint8_t)((c >> 8 & 0xF8) | c >> 13), d[1] = (uint8_t)((c >> 3 & 0xFC) | (c >> 9 & 3));
                    d[2] = (uint8_t)(c << 3 | (c >> 2 & 7));
                }
        }
        if (f % 20 == 19) {
            ct_capture(GR_BUFFER_BACKBUFFER);
            hx_save_ppm("wzorzec", 640, 480, rgb);
        }
        gl.grBufferSwap(0);
    }
    ct_close();
}

/* t39: wierzchołki z NaN, nieskończonością i wartościami skrajnymi w jednym polu, w jednym albo we wszystkich
 * trzech wierzchołkach, w trzech stanach (dwie tekstury i bufor W, jedna tekstura i bufor Z, tablica mgły). Układ
 * ma to przeżyć: bez „hang:” w GLIDE.LOG. Obraz 0: zwykła scena po tych próbach, 1: ta sama przed nimi. */
static void t39_scene(void)
{
    int i, k;

    gl.grBufferClear(0x204060, 0, GR_WDEPTHVALUE_FARTHEST);
    for (k = 0; k < 12; k++) {
        GrVertex v[3];

        for (i = 0; i < 3; i++) {
            ct_vtx(&v[i], (float)(20 + 150 * (k % 4) + (i == 1 ? 140 : 0)), (float)(20 + 150 * (k / 4) + (i == 2 ? 140 : 0)),
                   (float)(255 - 60 * i), (float)(80 * i + 40), 128, 255);
            v[i].oow = 1.f / (float)(1 + i + k);
            v[i].ooz = 60000.f / (float)(1 + i + k);
            v[i].tmuvtx[0].oow = v[i].tmuvtx[1].oow = v[i].oow;
            v[i].tmuvtx[0].sow = v[i].tmuvtx[1].sow = (i == 1 ? 200.f : 0) * v[i].oow;
            v[i].tmuvtx[0].tow = v[i].tmuvtx[1].tow = (i == 2 ? 200.f : 0) * v[i].oow;
        }
        gl.grDrawTriangle(&v[0], &v[1], &v[2]);
    }
}

static void t39_state(int st)
{
    GrFog_t fog[GR_FOG_TABLE_SIZE];

    gl.grHints(GR_HINT_STWHINT, st == 1 ? GR_STWHINT_W_DIFF_TMU0 : GR_STWHINT_ST_DIFF_TMU1);
    gl.grDepthBufferMode(st == 1 ? GR_DEPTHBUFFER_ZBUFFER : GR_DEPTHBUFFER_WBUFFER);
    gl.grDepthBufferFunction(st == 1 ? GR_CMP_GEQUAL : GR_CMP_LEQUAL);
    gl.grDepthMask(FXTRUE);
    gl.grTexCombine(GR_TMU1, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    if (st)
        gl.grTexCombine(GR_TMU0, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    else
        gl.grTexCombine(GR_TMU0, F(SCALE_OTHER), A(LOCAL), F(SCALE_OTHER), A(LOCAL), FXFALSE, FXFALSE);
    gl.guFogGenerateExp(fog, 0.05f);
    gl.grFogTable(fog);
    gl.grFogColorValue(0x808080);
    gl.grFogMode(st == 2 ? GR_FOG_WITH_TABLE : GR_FOG_DISABLE);
}

static void t39(void)
{
    static const struct { const char *n; int at; } fld[] = {
#define FL(m) { #m, (int)offsetof(GrVertex, m) }
        FL(x), FL(y), FL(ooz), FL(oow), FL(r), FL(a), FL(tmuvtx[0].sow), FL(tmuvtx[0].tow), FL(tmuvtx[0].oow), FL(tmuvtx[1].sow),
        FL(tmuvtx[1].tow)
#undef FL
    };
    static const DWORD val[] = {
        0x7FC00000u, 0x7F800000u, 0xFF800000u, 0, 0x80000000u, 0xBF800000u,     /* NaN, +-nieskończoność, +-0, -1 */
        0x7149F2CAu, 0xF149F2CAu, 0x0DA24260u, 0x000AE398u, 0x47800000u, 0x4F000000u    /* +-1e30, 1e-30, 1e-39, 2^16, 2^31 */
    };
    static WORD tx[64 * 64];
    GrTexInfo ti;
    int st, f, c, all, i, n = 0, stood = 0;

    if (ct_open(2, 1) < 0) return;
    for (i = 0; i < 64 * 64; i++) tx[i] = (WORD)((i ^ i >> 6) & 8 ? 0xFFFF : 0x7BEF);
    ti.aspectRatio = GR_ASPECT_1x1;
    ti.format = GR_TEXFMT_RGB_565;
    ti.smallLod = ti.largeLod = GR_LOD_64;
    ti.data = tx;
    for (i = 0; i < 2; i++) {
        gl.grTexDownloadMipMap(i, 0, GR_MIPMAPLEVELMASK_BOTH, &ti);
        gl.grTexSource(i, 0, GR_MIPMAPLEVELMASK_BOTH, &ti);
        gl.grTexFilterMode(i, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
    }
    gl.grColorCombine(F(SCALE_OTHER), A(LOCAL), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
    for (st = 0; st < 3; st++) {
        static uint8_t rgb[640 * 480 * 3];
        static WORD px[640 * 480];

        t39_state(st);
        t39_scene();
        gl.grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 640, 480, 1280, px);
        for (i = 0; i < 640 * 480; i++) {
            rgb[3 * i] = (uint8_t)(px[i] >> 11 << 3), rgb[3 * i + 1] = (uint8_t)(px[i] >> 5 << 2), rgb[3 * i + 2] = (uint8_t)(px[i] << 3);
        }
        for (f = 0; f < (int)(sizeof fld / sizeof fld[0]) && stood < 12; f++)
            for (c = 0; c < (int)(sizeof val / sizeof val[0]); c++)
                for (all = 0; all < 2; all++, n++) {
                    DWORD t = GetTickCount();
                    int k;

                    for (k = 0; k < 24; k++) {
                        GrVertex v[3];

                        for (i = 0; i < 3; i++) {
                            ct_vtx(&v[i], (float)(100 + 20 * k + (i == 1 ? 300 : 0)), (float)(10 * k + (i == 2 ? 300 : 0)), 255, 128, 64, 255);
                            v[i].oow = 0.1f * (float)(i + 1);
                            v[i].ooz = 10000.f * (float)(i + 1);
                            v[i].tmuvtx[0].oow = v[i].tmuvtx[1].oow = v[i].oow;
                            v[i].tmuvtx[0].sow = v[i].tmuvtx[1].sow = (float)(20 * i);
                            v[i].tmuvtx[0].tow = v[i].tmuvtx[1].tow = (float)(40 - 20 * i);
                            if (all || i == k % 3)
                                *(DWORD *)((char *)&v[i] + fld[f].at) = val[c];
                        }
                        gl.grDrawTriangle(&v[0], &v[1], &v[2]);
                    }
                    gl.grSstIdle();
                    t = GetTickCount() - t;
                    if (t > 500) {
                        hx_log("stan %d pole %s wartość %08lx %s: %lu ms", st, fld[f].n, val[c], all ? "wszędzie" : "raz", t);
                        stood++;
                    }
                }
        t39_state(st);
        t39_scene();
        ct_capture(GR_BUFFER_BACKBUFFER);
        hx_save_ppm("przedtem", 640, 480, rgb);
        gl.grBufferSwap(0);
    }
    hx_test("t39_stand", !stood, "%d prób, %d razy układ stał", n, stood);
    ct_close();
}

/* t40: podmiany tekstur jak w grze, której nie mieści się komplet (Opposing Force: ponad 100 na klatkę), wciśnięte
 * między trójkąty w losowych stanach, przez --frames=N sekund (domyślnie 60). Układ ma to przeżyć: bez „hang:” w
 * GLIDE.LOG. Obraz 0: zwykła scena (jak w t39) po tej próbie, 1: przed nią.
 * --mix: 1 bez zamiany buforów, 2 zamiana zawsze od razu, 4 zawsze z czekaniem na odświeżenie, 8 najwyżej dwa małe
 * trójkąty na podmianę, 16 bez zapisu obrazu przez LFB, 32 bez zmian palety, 64 bez czyszczenia. */
static void t40_state(void)
{
    DWORD r = rnd();
    GrFog_t fog[GR_FOG_TABLE_SIZE];
    static int w;
    int two = r & 1;

    if (!(r >> 21 & 15))                        /* rzadko: przepisanie bufora głębi trwa 2 ms */
        w = r >> 1 & 1;
    gl.grHints(GR_HINT_STWHINT, r & 4 ? GR_STWHINT_ST_DIFF_TMU1 : 0);
    gl.grDepthBufferMode(w ? GR_DEPTHBUFFER_WBUFFER : GR_DEPTHBUFFER_ZBUFFER);
    gl.grDepthBufferFunction(r >> 3 & 7 ? w ? GR_CMP_LEQUAL : GR_CMP_GEQUAL : GR_CMP_ALWAYS);
    gl.grDepthMask(r >> 6 & 3 ? FXTRUE : FXFALSE);
    gl.grTexCombine(GR_TMU1, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    if (two)
        gl.grTexCombine(GR_TMU0, F(SCALE_OTHER), A(LOCAL), F(SCALE_OTHER), A(LOCAL), FXFALSE, FXFALSE);
    else
        gl.grTexCombine(GR_TMU0, F(LOCAL), A(NONE), F(LOCAL), A(NONE), FXFALSE, FXFALSE);
    if (r & 0x100)
        gl.grAlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
    else if (r & 0x200)
        gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ONE, GR_BLEND_ONE, GR_BLEND_ZERO);
    else
        gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
    gl.grAlphaTestFunction(r >> 10 & 3 ? GR_CMP_ALWAYS : GR_CMP_GREATER);
    gl.grAlphaTestReferenceValue(64);
    gl.grChromakeyMode(r >> 12 & 7 ? GR_CHROMAKEY_DISABLE : GR_CHROMAKEY_ENABLE);
    if (!(r >> 15 & 7)) {
        gl.guFogGenerateExp(fog, 0.05f);
        gl.grFogTable(fog);
        gl.grFogMode(GR_FOG_WITH_TABLE);
    } else
        gl.grFogMode(GR_FOG_DISABLE);
    gl.grColorCombine(F(SCALE_OTHER), r & 0x40000 ? A(LOCAL) : A(ONE), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
}

static void t40(void)
{
    static const BYTE fmt[4] = { GR_TEXFMT_P_8, GR_TEXFMT_RGB_565, GR_TEXFMT_ARGB_4444, GR_TEXFMT_ALPHA_INTENSITY_88 };
    static WORD tx[256 * 256], px[640 * 480];
    static uint8_t rgb[640 * 480 * 3];
    static FxU32 pal[256];
    GrTexInfo cur[2], plain;
    FxU32 at[2] = { 0, 0 };
    DWORD t0, t, last, up = 0, tri = 0, frames = 0, kb = 0;
    int i, k, n, stood = 0, sec = hx_args.frames, mix = hx_args.mix;

    if (ct_open(2, 1) < 0) return;
    rnd_s = 40;
    for (i = 0; i < 256 * 256; i++) tx[i] = (WORD)rnd();
    plain.smallLod = plain.largeLod = GR_LOD_64;
    plain.aspectRatio = GR_ASPECT_1x1;
    plain.format = GR_TEXFMT_RGB_565;
    plain.data = tx;
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 2; i++) {
            gl.grTexDownloadMipMap(i, 0, GR_MIPMAPLEVELMASK_BOTH, &plain);
            gl.grTexSource(i, 0, GR_MIPMAPLEVELMASK_BOTH, &plain);
            gl.grTexFilterMode(i, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
        }
        gl.grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ONE, GR_BLEND_ZERO);
        gl.grAlphaTestFunction(GR_CMP_ALWAYS);
        gl.grChromakeyMode(GR_CHROMAKEY_DISABLE);
        gl.grColorCombine(F(SCALE_OTHER), A(LOCAL), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_TEXTURE, FXFALSE);
        t39_state(0);
        t39_scene();
        if (k)
            break;
        gl.grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 640, 480, 1280, px);
        for (i = 0; i < 640 * 480; i++)
            rgb[3 * i] = (uint8_t)(px[i] >> 11 << 3), rgb[3 * i + 1] = (uint8_t)(px[i] >> 5 << 2), rgb[3 * i + 2] = (uint8_t)(px[i] << 3);
        cur[0] = cur[1] = plain;
        gl.grTexMipMapMode(GR_TMU0, GR_MIPMAP_NEAREST, FXFALSE);
        gl.grTexMipMapMode(GR_TMU1, GR_MIPMAP_NEAREST, FXFALSE);
        for (t0 = last = GetTickCount(); (t = GetTickCount()) - t0 < (DWORD)sec * 1000 && stood < 12; last = t) {
            if (t - last > 700 && frames) {
                hx_log("klatka %lu: %lu ms", frames, t - last);
                stood++;
            }
            gl.grColorMask(FXTRUE, FXFALSE);
            gl.grDepthMask(FXTRUE);
            if (!(mix & 64))
                gl.grBufferClear(rnd(), 0, GR_WDEPTHVALUE_FARTHEST);
            for (n = 0; n < 160; n++) {
                int m = (int)(rnd() & 1), tris = 1 + (int)(rnd() % (mix & 8 ? 2 : 24));

                if (rnd() % 8 < 6) {            /* nowa treść pod adresem sprzed chwili albo losowym */
                    GrTexInfo *c = &cur[m];

                    c->largeLod = (GrLOD_t)(rnd() % 5);
                    c->smallLod = rnd() & 1 ? GR_LOD_1 : c->largeLod;
                    c->aspectRatio = (GrAspectRatio_t)(rnd() % 7);
                    c->format = fmt[rnd() & 3];
                    c->data = tx + (rnd() & 255);
                    i = (int)gl.grTexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, c);
                    if (rnd() & 3)
                        at[m] = (rnd() % (gl.grTexMaxAddress(m) + 8 - (FxU32)i)) & ~7u;
                    else if (at[m] + (FxU32)i > gl.grTexMaxAddress(m))
                        at[m] = 0;
                    gl.grTexDownloadMipMap(m, at[m], GR_MIPMAPLEVELMASK_BOTH, c);
                    up++;
                    kb += (DWORD)i >> 8;
                }
                if (!(rnd() & 7) && !(mix & 32)) {
                    for (i = 0; i < 256; i++) pal[i] = rnd() * 0x10001u;
                    gl.grTexDownloadTable(m, GR_TEXTABLE_PALETTE, pal);
                }
                gl.grTexSource(m, at[m], GR_MIPMAPLEVELMASK_BOTH, &cur[m]);
                t40_state();
                if (!(rnd() & 127) && !(mix & 16))
                    gl.grLfbWriteRegion(GR_BUFFER_BACKBUFFER, rnd() % 500, rnd() % 380, GR_LFB_SRC_FMT_565, 64, 32, 128, tx);
                for (tri += (DWORD)tris; tris > 0; tris--) {
                    float x = (float)(rnd() % 640), y = (float)(rnd() % 480), sz = mix & 8 ? 20.f : tris & 7 ? 60.f : 400.f;
                    GrVertex v[3];

                    for (i = 0; i < 3; i++) {
                        ct_vtx(&v[i], x + (float)(rnd() % 256) * sz / 256.f, y + (float)(rnd() % 256) * sz / 256.f,
                               (float)(rnd() & 255), (float)(rnd() & 255), (float)(rnd() & 255), (float)(rnd() & 255));
                        v[i].oow = 1.f / (float)(1 + (rnd() & 1023));
                        v[i].ooz = 65535.f * v[i].oow;
                        v[i].tmuvtx[0].oow = v[i].tmuvtx[1].oow = v[i].oow;
                        v[i].tmuvtx[0].sow = v[i].tmuvtx[1].sow = (float)(rnd() & 1023) * v[i].oow;
                        v[i].tmuvtx[0].tow = v[i].tmuvtx[1].tow = (float)(rnd() & 1023) * v[i].oow;
                    }
                    gl.grDrawTriangle(&v[0], &v[1], &v[2]);
                }
            }
            if (!(mix & 1))
                gl.grBufferSwap(mix & 2 ? 0 : mix & 4 ? 1 : rnd() & 1);
            frames++;
        }
    }
    ct_capture(GR_BUFFER_BACKBUFFER);
    hx_save_ppm("przedtem", 640, 480, rgb);
    hx_stat("t40 klatek=%lu podmian=%lu kb=%lu trojkatow=%lu staly=%d", frames, up, kb >> 2, tri, stood);
    hx_test("t40_stand", !stood, "%lu klatek, %d razy układ stał", frames, stood);
    ct_close();
}

/* t41: blokada bufora głębi do odczytu daje kopię zrobioną przez układ (lfb.c). Po każdej zmianie głębi, także bez
 * zmiany stanu, ma się zgadzać z grLfbReadRegion co do jedności; pośrodku rysowanie bez zapisu głębi. */
static void zrect(int x0, int y0, int x1, int y1, float w0, float w1)
{
    GrVertex v[4];
    int i;

    for (i = 0; i < 4; i++) {
        float w = i == 0 || i == 3 ? w0 : w1;

        ct_vtx(&v[i], (float)(i == 0 || i == 3 ? x0 : x1), (float)(i < 2 ? y0 : y1), 255, (float)(y0 & 255), 64, 255);
        v[i].oow = v[i].tmuvtx[0].oow = 1.f / w;
        v[i].ooz = 65535.f / w;
    }
    gl.grDrawTriangle(&v[0], &v[1], &v[2]);
    gl.grDrawTriangle(&v[0], &v[2], &v[3]);
}

static int zdiff(int low)
{
    static WORD got[640 * 480], ref[640 * 480];
    GrLfbInfo_t in;
    int x, y, d, bad = 0;

    in.size = sizeof in;
    if (!gl.grLfbLock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER, GR_LFBWRITEMODE_ANY,
                      low ? GR_ORIGIN_LOWER_LEFT : GR_ORIGIN_UPPER_LEFT, FXFALSE, &in))
        return -1;
    for (y = 0; y < 480; y++)
        memcpy(got + 640 * (low ? 479 - y : y), (BYTE *)in.lfbPtr + (DWORD)y * in.strideInBytes, 1280);
    gl.grLfbUnlock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER);
    if (!gl.grLfbReadRegion(GR_BUFFER_AUXBUFFER, 0, 0, 640, 480, 1280, ref))
        return -2;
    for (x = 0; x < 640 * 480; x++) {
        d = got[x] - ref[x];
        bad += d < -1 || d > 1;
    }
    return bad;
}

static void t41(void)
{
    GrLfbInfo_t in;
    int m, r[9], i, bad;

    if (ct_open(2, 1) < 0) return;
    gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
    for (m = 0; m < 2; m++) {
        gl.grDepthBufferMode(m ? GR_DEPTHBUFFER_ZBUFFER : GR_DEPTHBUFFER_WBUFFER);
        gl.grDepthBufferFunction(m ? GR_CMP_GEQUAL : GR_CMP_LEQUAL);
        gl.grDepthMask(FXTRUE);
        gl.grBufferClear(0x203040, 0, m ? 0 : 0xFFFF);
        r[0] = zdiff(0);
        zrect(20, 20, 400, 300, 2.f, 900.f);
        r[1] = zdiff(0);
        zrect(100, 200, 620, 460, 300.f, 40.f);          /* ten sam stan */
        r[2] = zdiff(0);
        gl.grDepthMask(FXFALSE);
        zrect(0, 0, 640, 480, 1.5f, 1.5f);               /* bliżej wszystkiego, ale bez zapisu głębi */
        r[3] = zdiff(0);
        r[4] = zdiff(1);
        gl.grDepthMask(FXTRUE);
        zrect(300, 10, 500, 470, 5.f, 60000.f);
        r[5] = zdiff(1);
        gl.grClipWindow(200, 100, 333, 222);
        gl.grBufferClear(0x808080, 0, 0x4321);
        gl.grClipWindow(0, 0, 640, 480);
        r[6] = zdiff(0);
        in.size = sizeof in;
        if (gl.grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER, GR_LFBWRITEMODE_ZA16, GR_ORIGIN_UPPER_LEFT, FXFALSE, &in)) {
            for (i = 0; i < 640; i++)
                ((WORD *)((BYTE *)in.lfbPtr + 99u * in.strideInBytes))[i] = (WORD)(i * 100);
            gl.grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER);
        }
        r[7] = zdiff(0);
        gl.grBufferSwap(1);
        r[8] = zdiff(0);
        for (i = bad = 0; i < 9; i++)
            bad |= r[i];
        hx_test(m ? "t41_z" : "t41_w", !bad, "różnych %d %d %d %d %d %d %d %d %d", r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8]);
    }
    ct_close();
}

/* t42: gra bierze wskaźnik do tylnego bufora raz i pisze przez niego w następnych klatkach bez odblokowania (Extreme
 * Assault) albo już po nim. Po zamianie bufor przedni ma mieć to, co gra wpisała, w kolejności z trójkątami. */
struct hrect { int x0, y0, x1, y1; WORD c; };

static void hput(const GrLfbInfo_t *in, const struct hrect *r)
{
    int x, y;

    for (y = r->y0; y < r->y1; y++)
        for (x = r->x0; x < r->x1; x++)
            ((WORD *)((BYTE *)in->lfbPtr + (DWORD)y * in->strideInBytes))[x] = r->c;
}

static void hquad(const struct hrect *r)
{
    GrVertex v[4];
    int i;

    for (i = 0; i < 4; i++) {
        ct_vtx(&v[i], (float)(i == 0 || i == 3 ? r->x0 : r->x1), (float)(i < 2 ? r->y0 : r->y1), 255, 255, 255, 255);
        v[i].oow = v[i].tmuvtx[0].oow = 1.f;
    }
    gl.grDrawTriangle(&v[0], &v[1], &v[2]);
    gl.grDrawTriangle(&v[0], &v[2], &v[3]);
}

static int hswap(const struct hrect *r, int n, WORD bg)
{
    static WORD got[640 * 480];
    int x, y, i, bad = 0;

    gl.grBufferSwap(1);
    if (!gl.grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 640, 480, 1280, got))
        return -1;
    for (y = 0; y < 480; y++)
        for (x = 0; x < 640; x++) {
            WORD c = bg;

            for (i = 0; i < n; i++)
                if (x >= r[i].x0 && x < r[i].x1 && y >= r[i].y0 && y < r[i].y1)
                    c = r[i].c;
            bad += got[y * 640 + x] != c;
        }
    return bad;
}

static void t42(void)
{
    static const char *const name[] = { "t42_potok", "t42_wprost", "t42_po" };
    static const struct hrect a[] = { { 10, 20, 300, 200, 0xFFE0 } }, b[] = { { 333, 7, 640, 480, 0x07E0 } },
        c[] = { { 0, 0, 640, 100, 0xF800 } },
        d[] = { { 50, 50, 600, 400, 0x7BEF }, { 100, 100, 300, 300, 0xFFFF }, { 150, 150, 200, 170, 0x001F } },
        f[] = { { 5, 300, 505, 350, 0x07FF }, { 400, 320, 464, 352, 0xFD20 } };
    static WORD px[64 * 32];
    GrLfbInfo_t in, z;
    int k, i, r[7], bad;
    WORD bg;

    for (i = 0; i < 64 * 32; i++)
        px[i] = f[1].c;
    for (k = 0; k < 3; k++) {
        if (ct_open(2, 1) < 0) return;
        gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
        gl.grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
        in.size = z.size = sizeof in;
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        gl.grBufferSwap(1);
        gl.grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 1, 1, 2, &bg);
        for (i = 0; i < (k == 1 ? 4 : 1); i++) {        /* po trzech blokadach zdjętych od razu adres może być w karcie */
            if (!gl.grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_565, GR_ORIGIN_UPPER_LEFT,
                              k == 1 ? FXFALSE : FXTRUE, &in))
                break;
            if (k == 2 || (k == 1 && i < 3))
                gl.grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER);
        }
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hput(&in, a);
        r[0] = hswap(a, 1, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hput(&in, b);
        r[1] = hswap(b, 1, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        gl.grLfbLock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER, GR_LFBWRITEMODE_ANY, GR_ORIGIN_UPPER_LEFT, FXFALSE, &z);
        gl.grLfbUnlock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER);
        hput(&in, c);
        r[2] = hswap(c, 1, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hput(&in, &d[0]);
        if (k == 1)                             /* wprost do karty: kolejność z trójkątami nie jest zachowana */
            hput(&in, &d[1]);
        else
            hquad(&d[1]);
        hput(&in, &d[2]);
        r[3] = hswap(d, 3, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hput(&in, &f[0]);
        gl.grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 400, 320, GR_LFB_SRC_FMT_565, 64, 32, 128, px);
        r[4] = hswap(f, 2, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hput(&in, a);
        gl.grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER);
        r[5] = hswap(a, 1, bg);
        gl.grBufferClear(0x203040, 0, 0xFFFF);
        hquad(&d[1]);
        r[6] = hswap(&d[1], 1, bg);
        for (i = bad = 0; i < 7; i++)
            bad |= r[i];
        hx_test(name[k], !bad, "różnych %d %d %d %d %d %d %d", r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
        ct_close();
    }
}

/* t43: zmiana trybu głębi na zapełnionym buforze. Voodoo porównuje same kody: 1/16 w trybie W to 0x4000. */
static void zflat(int x0, int y0, int x1, int y1, float w, float ooz, float r, float g, float b)
{
    GrVertex v[4];
    int i;

    for (i = 0; i < 4; i++) {
        ct_vtx(&v[i], (float)(i == 0 || i == 3 ? x0 : x1), (float)(i < 2 ? y0 : y1), r, g, b, 255);
        v[i].oow = v[i].tmuvtx[0].oow = 1.f / w;
        v[i].ooz = ooz;
    }
    gl.grDrawTriangle(&v[0], &v[1], &v[2]);
    gl.grDrawTriangle(&v[0], &v[2], &v[3]);
}

static int zcodes(void)
{
    static const struct { int x, y, z; } at[] = { { 60, 60, 0x4000 }, { 200, 150, 0x3000 }, { 400, 150, 0x4000 }, { 620, 470, 0xFFFF } };
    WORD v;
    int i, d, bad = 0;

    for (i = 0; i < 4; i++) {
        gl.grLfbReadRegion(GR_BUFFER_AUXBUFFER, (FxU32)at[i].x, (FxU32)at[i].y, 1, 1, 2, &v);
        d = v - at[i].z;
        bad += d < -1 || d > 1;
    }
    return bad;
}

static void t43(void)
{
    static const struct { int x, y; WORD c; } at[] = { { 60, 60, 0xF800 }, { 200, 150, 0x07E0 }, { 400, 150, 0xF800 },
        { 90, 220, 0xFFFF }, { 200, 220, 0x07E0 }, { 400, 220, 0xFFFF }, { 10, 220, 0x2188 } };
    int i, r[3], bad = 0;
    WORD c[7];

    if (ct_open(2, 1) < 0) return;
    gl.grColorCombine(F(LOCAL), A(NONE), GR_COMBINE_LOCAL_ITERATED, GR_COMBINE_OTHER_NONE, FXFALSE);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
    gl.grDepthBufferFunction(GR_CMP_LESS);
    gl.grDepthMask(FXTRUE);
    gl.grBufferClear(0x203040, 0, 0xFFFF);
    zflat(50, 50, 590, 430, 16.f, 0, 255, 0, 0);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
    zflat(100, 100, 300, 400, 1.f, (float)0x3000, 0, 255, 0);
    r[0] = zcodes();
    zflat(320, 100, 520, 400, 1.f, (float)0x5000, 0, 0, 255);
    gl.grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
    r[1] = zcodes();                            /* tryb już zmieniony, ale nic jeszcze nie narysowane */
    zflat(620, 0, 640, 10, 2.f, 0, 1, 1, 1);
    r[2] = zcodes();
    zflat(80, 200, 560, 250, 12.f, 0, 255, 255, 255);
    for (i = 0; i < 7; i++) {
        gl.grLfbReadRegion(GR_BUFFER_BACKBUFFER, (FxU32)at[i].x, (FxU32)at[i].y, 1, 1, 2, &c[i]);
        bad += c[i] != at[i].c;
    }
    hx_test("t43_kody", !r[0] && !r[1] && !r[2], "różnych %d %d %d", r[0], r[1], r[2]);
    hx_test("t43_obraz", !bad, "%04x %04x %04x %04x %04x %04x %04x", c[0], c[1], c[2], c[3], c[4], c[5], c[6]);
    ct_close();
}

const ct_test ct_tmu_tests[] = {
    { "t43", t43, "depth mode switched with contents" },
    { "t42", t42, "write lock held across swaps" },
    { "t41", t41, "depth read lock" },
    { "t40", t40, "texture replacement stress" },
    { "t39", t39, "extreme vertex values" },
    { "t38", t38, "texture replaced right before use" },
    { "t37", t37, "double buffer contract with a third buffer" },
    { "t34", t34, "unused vertex fields" },
    { "t35", t35, "TMU combine with a third stage" },
    { "t36", t36, "alpha test on filtered texture alpha" },
    { "t33", t33, "clear under cockpit" },
    { "t32", t32, "scaled resolutions" },
    { "t30", t30, "two TMU combine" },
    { "t31", t31, "trilinear on two TMUs" },
    { NULL, NULL, NULL }
};
