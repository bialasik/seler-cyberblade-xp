/*
 * glide2x.dll: start, okno, stan. Układ funkcji i wartości domyślne za RetroGPU (MIT,
 * LICENSE.RetroGPU), tożsamość karty jak w sterowniku Voodoo 3 (docs-pl/43, sekcja 1).
 */
#include "g2.h"
#include "cb.h"

struct g2_ctx g2;
struct g2_cfg g2_cfg;

static void config(void)
{
    static int done;

    if (done++)
        return;
    /* Win98 trzyma ostatni plik INI w pamięci i nie widzi świeżej zmiany; to wywołanie ją opróżnia. */
    WritePrivateProfileStringA(NULL, NULL, NULL, G2_INI);
    g2_cfg.log = GetPrivateProfileIntA("glide", "log", 0, G2_INI);
    g2_cfg.dither = GetPrivateProfileIntA("glide", "dither", 0, G2_INI);
    g2_cfg.vsync = GetPrivateProfileIntA("glide", "vsync", 1, G2_INI);
    g2_cfg.gamma = GetPrivateProfileIntA("glide", "gamma", 0, G2_INI);     /* 0: jak w sterowniku 3dfx */
    g2_cfg.shot = GetPrivateProfileIntA("glide", "shot", 0, G2_INI);
    g2_cfg.trace = GetPrivateProfileIntA("glide", "trace", 0, G2_INI);
    g2_cfg.replay = GetPrivateProfileIntA("glide", "replay", 0, G2_INI);
    g2_cfg.rmode = GetPrivateProfileIntA("glide", "rmode", 0, G2_INI);
    g2_cfg.stop = GetPrivateProfileIntA("glide", "stop", 0, G2_INI);
    g2_cfg.from = GetPrivateProfileIntA("glide", "from", 100, G2_INI);
    g2_cfg.bufs = GetPrivateProfileIntA("glide", "bufs", 3, G2_INI);
    g2_cfg.scale = GetPrivateProfileIntA("glide", "scale", 0, G2_INI);
    g2_cfg.tmus = GetPrivateProfileIntA("glide", "tmus", 2, G2_INI) == 1 ? 1 : 2;
    tgl_cfg.log = g2_cfg.log;
    tgl_cfg.hw = tgl_cfg.vram = tgl_cfg.tri = tgl_cfg.lclear = tgl_cfg.lpresent = tgl_cfg.flip = 1;
    tgl_cfg.lazy = 1;
    tgl_cfg.flipbufs = 3;
    tgl_cfg.listkb = 1;
    g2_cfg.listmax = GetPrivateProfileIntA("glide", "listmax", 16, G2_INI);
    tgl_cfg.lazyfinish = GetPrivateProfileIntA("glide", "lazyfinish", 1, G2_INI);
    g2_log_open();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD why, LPVOID res)
{
    if (why == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
#ifdef GLIDE3X
        g2.v3 = 1;
#endif
        config();
        if (!g2_visible(res != NULL)) {
            g2_log_close();
            return FALSE;
        }
        tgl_hw_init();
    } else if (why == DLL_PROCESS_DETACH) {
        g2_win_detach();
        g2_log_close();
    }
    return TRUE;
}

/* --------------------------------------------------------------- kolory */

DWORD g2_argb(GrColor_t c)
{
    switch (g2.cfmt) {
    case GR_COLORFORMAT_ABGR: return (c & 0xFF00FF00u) | (c >> 16 & 0xFF) | (c & 0xFF) << 16;
    case GR_COLORFORMAT_RGBA: return c >> 8 | c << 24;
    case GR_COLORFORMAT_BGRA: return c << 24 | c >> 24 | (c >> 8 & 0xFF00) | (c << 8 & 0xFF0000);
    default: return c;
    }
}

GrColor_t g2_from_argb(DWORD c)
{
    return g2.cfmt == GR_COLORFORMAT_RGBA ? c << 8 | c >> 24 : g2_argb(c);
}

/* ---------------------------------------------------------------- start */

void g2_state_defaults(void)
{
    struct g2_state *s = &g2.s;
    int i;

    ZeroMemory(s, sizeof *s);
    s->cc.func = s->ac.func = GR_COMBINE_FUNCTION_SCALE_OTHER;
    s->cc.factor = s->ac.factor = GR_COMBINE_FACTOR_ONE;
    s->cc.local = s->ac.local = GR_COMBINE_LOCAL_ITERATED;
    s->cc.other = s->ac.other = GR_COMBINE_OTHER_ITERATED;
    s->konst = ~0u;
    s->bsrc = GR_BLEND_ONE;
    s->bdst = GR_BLEND_ZERO;
    s->atest = GR_CMP_ALWAYS;
    s->zfunc = GR_CMP_LESS;
    s->dither = GR_DITHER_2x2;
    s->rgbmask = s->amask = 1;
    s->cx1 = (short)(g2.open ? g2.w : 640);
    s->cy1 = (short)(g2.open ? g2.h : 480);
    ZeroMemory(g2.t, sizeof g2.t);
    for (i = 0; i <= G2_TMUS; i++) {
        g2.t[i].rf = g2.t[i].af = GR_COMBINE_FUNCTION_LOCAL;
        g2.t[i].cs = g2.t[i].ct = GR_TEXTURECLAMP_CLAMP;
        g2.t[i].aspect = GR_ASPECT_1x1;
    }
    G2_DIRTY();
}

/* Nasz HAL w trybie new zostawia blok TridHalIcd od pierwszego obiektu DirectDraw w systemie. */
static int probe(void)
{
    static int found;
    HMODULE lib;
    HRESULT (WINAPI *create)(GUID *, void **, IUnknown *);
    IUnknown *dd = NULL;
    HANDLE m;

    if (found)
        return 1;
    m = OpenFileMappingA(FILE_MAP_READ, FALSE, "TridHalIcd");
    if (!m && (lib = LoadLibraryA("DDRAW.DLL")) != NULL) {
        *(FARPROC *)&create = GetProcAddress(lib, "DirectDrawCreate");
        if (create && create(NULL, (void **)&dd, NULL) == 0 && dd) {
            m = OpenFileMappingA(FILE_MAP_READ, FALSE, "TridHalIcd");
            dd->lpVtbl->Release(dd);
        }
        FreeLibrary(lib);
    }
    if (!m) {
        g2_once(10, "api: brak bloku TridHalIcd, karta niedostępna");
        return 0;
    }
    CloseHandle(m);
    return found = 1;
}

FX_ENTRY(void) grGlideInit(void)
{
    if (g2.inited)
        return;
    tgl_log("grGlideInit");
    g2.gamma = 0;
    g2.inited = 1;
    g2_state_defaults();
}

FX_ENTRY(void) grGlideShutdown(void)
{
    tgl_log("grGlideShutdown");
    grSstWinClose();
    g2.inited = 0;
}

FX_ENTRY(void) grGlideGetVersion(char version[80])
{
    lstrcpyA(version, "Glide Version 2.61");
}

FX_ENTRY(void) grErrorSetCallback(GrErrorCallbackFnc_t fnc) { g2.errcb = fnc; }

/* Voodoo 3 w Glide 2.x: typ Voodoo, 16 MB obrazu, dwie TMU po 2 MB. */
FX_ENTRY(FxBool) grSstQueryHardware(GrHwConfiguration *hw)
{
    GrVoodooConfig_t *v = &hw->SSTs[0].sstBoard.VoodooConfig;
    int i;

    ZeroMemory(hw, sizeof *hw);
    if (!probe())
        return FXFALSE;
    g2_once(14, "grSstQueryHardware: jedna karta, TMU %d", g2_cfg.tmus);
    hw->num_sst = 1;
    hw->SSTs[0].type = GR_SSTTYPE_VOODOO;
    v->fbRam = 16;
    v->fbiRev = 2;
    v->nTexelfx = g2_cfg.tmus;
    for (i = 0; i < g2_cfg.tmus; i++) {
        v->tmuConfig[i].tmuRev = 4;
        v->tmuConfig[i].tmuRam = G2_TMU_BYTES >> 20;
    }
    return FXTRUE;
}

FX_ENTRY(FxBool) grSstQueryBoards(GrHwConfiguration *hw)
{
    ZeroMemory(hw, sizeof *hw);
    if (!probe())
        return FXFALSE;
    hw->num_sst = 1;
    return FXTRUE;
}

FX_ENTRY(void) grSstSelect(int which)
{
    g2_once(15, "grSstSelect(%d)", which);
}

const struct g2_mode g2_modes[G2_MODES] = {
    { GR_RESOLUTION_320x200, 320, 200 }, { GR_RESOLUTION_320x240, 320, 240 }, { GR_RESOLUTION_400x256, 400, 256 },
    { GR_RESOLUTION_512x384, 512, 384 }, { GR_RESOLUTION_640x200, 640, 200 }, { GR_RESOLUTION_640x350, 640, 350 },
    { GR_RESOLUTION_640x400, 640, 400 }, { GR_RESOLUTION_640x480, 640, 480 }, { GR_RESOLUTION_800x600, 800, 600 },
    { GR_RESOLUTION_960x720, 960, 720 }, { GR_RESOLUTION_856x480, 856, 480 }, { GR_RESOLUTION_512x256, 512, 256 },
    { GR_RESOLUTION_1024x768, 1024, 768 }, { GR_RESOLUTION_1280x1024, 1280, 1024 },
    { GR_RESOLUTION_1600x1200, 1600, 1200 }, { GR_RESOLUTION_400x300, 400, 300 },
};

FX_ENTRY(FxBool) grSstWinOpen(FxU32 hwnd, GrScreenResolution_t res, GrScreenRefresh_t refresh,
                              GrColorFormat_t cfmt, GrOriginLocation_t origin, int ncol, int naux)
{
    int w = 0, h = 0, i;

    tgl_log("grSstWinOpen: okno %lx, rozdzielczość %lu, odświeżanie %lu, kolor %ld, początek %ld, bufory %d+%d",
            (DWORD)hwnd, (DWORD)res, (DWORD)refresh, (long)cfmt, (long)origin, ncol, naux);
    if (!g2.inited)
        grGlideInit();
    if (g2.open)
        grSstWinClose();
    for (i = 0; i < G2_MODES; i++)
        if (g2_modes[i].res == res) {
            w = g2_modes[i].w;
            h = g2_modes[i].h;
        }
    if (!w || !probe() || !g2_win_open((HWND)hwnd, w, h, ncol, naux))
        return FXFALSE;
    g2.open = 1;
    g2.cfmt = cfmt;
    g2.target_front = 0;
    g2.target = g2.back;
    g2.frame = g2.tris = g2.tris_in = 0;
    g2_state_defaults();
    g2.s.origin = (BYTE)(origin == GR_ORIGIN_LOWER_LEFT ? GR_ORIGIN_LOWER_LEFT : GR_ORIGIN_UPPER_LEFT);
    g2_cb_reset();
    for (i = 0; i < g2.nbuf; i++) {
        g2.target = i;
        g2_cb_clear(0, 0, w, h, 1, 0, i == 0, 0);
    }
    g2.target = g2.back;
    g2_win_show();
    return FXTRUE;
}

FX_ENTRY(void) grSstWinClose(void)
{
    if (!g2.open)
        return;
    {
        DWORD ms = GetTickCount() - g2.t0;

        tgl_log("grSstWinClose: klatek %lu w %lu ms (%lu.%lu fps), trójkątów %lu z %lu", g2.frame, ms,
                ms ? g2.frame * 1000 / ms : 0, ms ? g2.frame % 100000 * 10000 / ms % 10 : 0, g2.tris, g2.tris_in);
    }
    g2_trace_end();
    g2_tex_log();
    g2_cb_log();
    tgl_prof_log();
    g2.open = 0;
    g2_lfb_close();
    g2_win_close();
}

FX_ENTRY(FxU32) grSstScreenWidth(void) { return (FxU32)(g2.open ? g2.w : 640); }
FX_ENTRY(FxU32) grSstScreenHeight(void) { return (FxU32)(g2.open ? g2.h : 480); }
FX_ENTRY(void) grSstIdle(void) { g2_sync(); }

FX_ENTRY(FxBool) grSstIsBusy(void)
{
    if (!g2.open)
        return FXFALSE;
    tgl_list_kick_idle();
    return tgl_hw_rd(0x2370) >> 8 & 1 ? FXTRUE : FXFALSE;
}

/* Voodoo: bity 0-5 miejsce w kolejce, 6 powrót pionowy, 7-9 układy pracują, 12-27 miejsce w FIFO. */
FX_ENTRY(FxU32) grSstStatus(void)
{
    return 0x0FFFF03Fu | (g2_win_vblank() ? 0x40u : 0) | (grSstIsBusy() ? 0x380u : 0);
}

FX_ENTRY(FxBool) grSstVRetraceOn(void) { return g2_win_vblank() ? FXTRUE : FXFALSE; }
FX_ENTRY(FxU32) grSstVideoLine(void) { return g2_win_line(); }

FX_ENTRY(void) grSstOrigin(GrOriginLocation_t origin)
{
    g2.s.origin = (BYTE)(origin == GR_ORIGIN_LOWER_LEFT ? GR_ORIGIN_LOWER_LEFT : GR_ORIGIN_UPPER_LEFT);
    G2_DIRTY();
}

/* --------------------------------------------------------------- bufory */

FX_ENTRY(void) grRenderBuffer(GrBuffer_t buffer)
{
    g2.target_front = buffer == GR_BUFFER_FRONTBUFFER;
    g2.target = g2.target_front ? g2.front : g2.back;
    G2_DIRTY();
}

/* Czyści tylko to, na co pozwalają maski koloru i głębi, w oknie obcinania. */
FX_ENTRY(void) grBufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth)
{
    const struct g2_state *s = &g2.s;
    int y0 = s->cy0, y1 = s->cy1;

    (void)alpha;
    if (!g2.open)
        return;
    if (s->origin == GR_ORIGIN_LOWER_LEFT) {
        y0 = g2.h - s->cy1;
        y1 = g2.h - s->cy0;
    }
    g2_cb_clear(s->cx0, y0, s->cx1, y1, s->rgbmask, g2_565(g2_argb(color)), s->zmask, depth);
    if (g2.held == 2)
        g2_sync();                              /* gra pisze zaraz po czyszczeniu wprost do pamięci karty */
}

FX_ENTRY(void) grBufferSwap(int interval)
{
    int t = g2.front, back = g2.back, two, held;

    if (!g2.open)
        return;
    if (!g2_cfg.vsync)
        interval = 0;
    two = g2.nbuf < 3 || (g2.spare && interval <= 0);   /* dołożony bufor pomaga tylko przy czekaniu */
    if (g2_cfg.replay && !g2.frame) {
        g2_replay(g2_cfg.replay, g2_cfg.rmode);
        g2_cfg.replay = 0;
    }
    held = g2_lfb_swap(0);
    g2_cb_carry();
    if (held) {                                 /* na ekran idzie kopia, a gra zostaje przy swoim adresie */
        two = g2.nbuf < 3;
        g2.back = two ? t : 3 - t - back;
        g2_cb_copy(TGL_SURF2D(g2.cb[g2.back].off, g2.cb[g2.back].pitch), 0, 0,
                   TGL_SURF2D(g2.cb[back].off, g2.cb[back].pitch), 0, 0, g2.w, g2.h);
        g2_sync();
    }
    g2_win_swap(interval, two ? 2 : 3);
    g2.front = g2.back;
    g2.back = held ? back : two ? t : 3 - g2.front - t;
    g2.carry = g2.spare && !two && !held ? t + 1 : 0;
    g2_lfb_swap(1);
    g2.target = g2.target_front ? g2.front : g2.back;
    g2.frame++;
    if (g2_cfg.trace)
        g2_trace_frame();
    G2_DIRTY();
    if (g2_cfg.stop > g2_cfg.from) {            /* pomiar bez wczytywania gry */
        static DWORD t, tr;

        if (g2.frame == (DWORD)g2_cfg.from) {
            t = GetTickCount();
            tr = g2.tris;
        } else if (g2.frame == (DWORD)g2_cfg.stop) {
            DWORD n = g2.frame - (DWORD)g2_cfg.from, ms = GetTickCount() - t;

            tgl_log("pomiar: %lu klatek w %lu ms: %lu.%lu fps, %lu trójkątów na klatkę", n, ms, n * 1000 / ms,
                    n * 10000 / ms % 10, (g2.tris - tr) / n);
            grGlideShutdown();
            ExitProcess(0);
        }
    }
}

FX_ENTRY(int) grBufferNumPending(void) { return 0; }

/* ----------------------------------------------------------------- stan */

FX_ENTRY(void) grColorCombine(GrCombineFunction_t f, GrCombineFactor_t fac, GrCombineLocal_t l,
                              GrCombineOther_t o, FxBool inv)
{
    struct g2_comb c = { f, fac, l, o, inv != 0 };

    g2.s.cc = c;
    g2.s.delta0 = 0;                    /* guColorCombineFunction ustawia je potem ponownie */
    G2_DIRTY();
}

FX_ENTRY(void) grAlphaCombine(GrCombineFunction_t f, GrCombineFactor_t fac, GrCombineLocal_t l,
                              GrCombineOther_t o, FxBool inv)
{
    struct g2_comb c = { f, fac, l, o, inv != 0 };

    g2.s.ac = c;
    G2_DIRTY();
}

FX_ENTRY(void) grConstantColorValue(GrColor_t v) { g2.s.konst = v; G2_DIRTY(); }

static DWORD chan(float v) { return v <= 0 ? 0 : v >= 255.f ? 255 : (DWORD)(int)(v + .5f); }

FX_ENTRY(void) grConstantColorValue4(float a, float r, float g, float b)
{
    g2.s.delta0_argb = chan(a) << 24 | chan(r) << 16 | chan(g) << 8 | chan(b);
    G2_DIRTY();
}

FX_ENTRY(void) grAlphaBlendFunction(GrAlphaBlendFnc_t sf, GrAlphaBlendFnc_t df, GrAlphaBlendFnc_t asf,
                                    GrAlphaBlendFnc_t adf)
{
    (void)asf; (void)adf;               /* bufor 565 nie ma alfy */
    g2.s.bsrc = (BYTE)sf;
    g2.s.bdst = (BYTE)df;
    G2_DIRTY();
}

FX_ENTRY(void) grAlphaTestFunction(GrCmpFnc_t f) { g2.s.atest = (BYTE)f; G2_DIRTY(); }
FX_ENTRY(void) grAlphaTestReferenceValue(GrAlpha_t v) { g2.s.aref = v; G2_DIRTY(); }
FX_ENTRY(void) grDepthBufferMode(GrDepthBufferMode_t m) { g2.s.zmode = (BYTE)m; G2_DIRTY(); }
FX_ENTRY(void) grDepthBufferFunction(GrCmpFnc_t f) { g2.s.zfunc = (BYTE)f; G2_DIRTY(); }
FX_ENTRY(void) grDepthMask(FxBool m) { g2.s.zmask = m != 0; G2_DIRTY(); }
FX_ENTRY(void) grDepthBiasLevel(FxI16 l) { g2.s.zbias = l; G2_DIRTY(); }
FX_ENTRY(void) grCullMode(GrCullMode_t m) { g2.s.cull = (BYTE)m; G2_DIRTY(); }
FX_ENTRY(void) grDitherMode(GrDitherMode_t m) { g2.s.dither = (BYTE)m; G2_DIRTY(); }

FX_ENTRY(void) grColorMask(FxBool rgb, FxBool a)
{
    g2.s.rgbmask = rgb != 0;
    g2.s.amask = a != 0;
    G2_DIRTY();
}

static short clipv(FxU32 v, int max) { return (short)(v > (FxU32)max ? max : (int)v); }

FX_ENTRY(void) grClipWindow(FxU32 x0, FxU32 y0, FxU32 x1, FxU32 y1)
{
    int w = g2.open ? g2.w : 2047, h = g2.open ? g2.h : 2047;

    g2.s.cx0 = clipv(x0, w);
    g2.s.cy0 = clipv(y0, h);
    g2.s.cx1 = clipv(x1, w);
    g2.s.cy1 = clipv(y1, h);
    G2_DIRTY();
}

FX_ENTRY(void) grFogMode(GrFogMode_t m) { g2.s.fogmode = (WORD)m; G2_DIRTY(); }
FX_ENTRY(void) grFogColorValue(GrColor_t c) { g2.s.fogcolor = c; G2_DIRTY(); }

FX_ENTRY(void) grFogTable(const GrFog_t ft[])
{
    CopyMemory(g2.s.fog, ft, GR_FOG_TABLE_SIZE);
    G2_DIRTY();
}

FX_ENTRY(void) grChromakeyMode(GrChromakeyMode_t m) { g2.s.chroma = m == GR_CHROMAKEY_ENABLE; G2_DIRTY(); }
FX_ENTRY(void) grChromakeyValue(GrColor_t v) { g2.s.chromaval = v; G2_DIRTY(); }

FX_ENTRY(void) grHints(GrHint_t type, FxU32 mask)
{
    if (type == GR_HINT_STWHINT) {
        g2.s.stwhint = (BYTE)mask;
        G2_DIRTY();
    }
}

FX_ENTRY(void) grAlphaControlsITRGBLighting(FxBool on)
{
    if (on && !g2.s.alpha_itrgb)
        g2_once(11, "api: grAlphaControlsITRGBLighting pominięte");
    g2.s.alpha_itrgb = on != 0;
}

FX_ENTRY(void) grDisableAllEffects(void)
{
    g2.s.bsrc = GR_BLEND_ONE;
    g2.s.bdst = GR_BLEND_ZERO;
    g2.s.atest = GR_CMP_ALWAYS;
    g2.s.chroma = 0;
    g2.s.zmode = GR_DEPTHBUFFER_DISABLE;
    g2.s.fogmode = GR_FOG_DISABLE;
    G2_DIRTY();
}

/* GrState jest dla gry nieprzezroczysty. */
struct saved {
    struct g2_state s;
    struct g2_tmu t[G2_TMUS];
};
typedef char saved_fits[sizeof(struct saved) <= sizeof(GrState) ? 1 : -1];

FX_ENTRY(void) grGlideGetState(GrState *state)
{
    struct saved *v = (struct saved *)state;

    v->s = g2.s;
    CopyMemory(v->t, g2.t, sizeof v->t);
}

FX_ENTRY(void) grGlideSetState(const GrState *state)
{
    const struct saved *v = (const struct saved *)state;

    g2.s = v->s;
    CopyMemory(g2.t, v->t, sizeof v->t);
    G2_DIRTY();
}

/* ----------------------------------------------------------- pozostałe */

FX_ENTRY(void) grGammaCorrectionValue(float v)
{
    g2_win_gamma(v > 0 ? v : 1.f);
}

FX_ENTRY(void) grResetTriStats(void) { g2.tris = g2.tris_in = 0; }

FX_ENTRY(void) grTriStats(FxU32 *in, FxU32 *drawn)
{
    if (in)
        *in = g2.tris_in;
    if (drawn)
        *drawn = g2.tris;
}

FX_ENTRY(FxBool) grSstControl(FxU32 code) { (void)code; return FXTRUE; }
FX_ENTRY(void) grSstPerfStats(GrSstPerfStats_t *p) { if (p) ZeroMemory(p, sizeof *p); }
FX_ENTRY(void) grSstResetPerfStats(void) {}
FX_ENTRY(void) grCheckForRoom(FxI32 n) { (void)n; }
FX_ENTRY(void) grGlideShamelessPlug(const FxBool on) { (void)on; }
FX_ENTRY(void) grSplash(float x, float y, float w, float h, FxU32 f) { (void)x; (void)y; (void)w; (void)h; (void)f; }
FX_ENTRY(void) grSstConfigPipeline(GrChipID_t chip, FxU32 reg, FxU32 v)
{
    g2_once(13, "api: grSstConfigPipeline(%d, %x, %x) pominięte", chip, reg, v);
}
FX_ENTRY(void) grSstVidMode(FxU32 sst, void *t) { (void)sst; (void)t; }

FX_ENTRY(FxU16) guEndianSwapBytes(FxU16 v) { return (FxU16)(v >> 8 | v << 8); }
FX_ENTRY(FxU32) guEndianSwapWords(FxU32 v) { return v >> 16 | v << 16; }

/* Filmy i warstwa guMP nie robią nic także w późnych bibliotekach 3dfx. */
FX_ENTRY(int) guEncodeRLE16(void *d, void *s, FxU32 w, FxU32 h) { (void)d; (void)s; (void)w; (void)h; return 0; }
FX_ENTRY(void) guMovieSetName(const char *n) { (void)n; }
FX_ENTRY(void) guMovieStart(void) {}
FX_ENTRY(void) guMovieStop(void) {}
FX_ENTRY(void) guMPInit(void) {}
FX_ENTRY(void) guMPTexCombineFunction(GrMPTextureCombineFnc_t tc) { (void)tc; }
FX_ENTRY(void) guMPTexSource(GrChipID_t t, GrMipMapId_t m) { (void)t; (void)m; }
FX_ENTRY(void) guMPDrawTriangle(const GrVertex *a, const GrVertex *b, const GrVertex *c) { grDrawTriangle(a, b, c); }
