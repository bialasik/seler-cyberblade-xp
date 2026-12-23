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

const ct_test ct_tmu_tests[] = {
    { "t34", t34, "unused vertex fields" },
    { "t33", t33, "clear under cockpit" },
    { "t32", t32, "scaled resolutions" },
    { "t30", t30, "two TMU combine" },
    { "t31", t31, "trilinear on two TMUs" },
    { NULL, NULL, NULL }
};
