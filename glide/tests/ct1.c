/*
 * CONFORM.EXE --v1: te same sceny przez glide.dll (Glide 2.1.1). Prawie wszystkie funkcje mają te same nazwy
 * i znaczenie co w 2.x; niżej są te, których tam nie było, złożone z ówczesnych tak, jak robiły to gry.
 * Dalej własne testy 2.1.1 (t60…). Obraz parzysty: sprawdzana droga, następny: wzorzec.
 */
#include "ct.h"
#include <string.h>

#define V1FUNCS \
    X(FxBool, grSstOpen, 24, (GrScreenResolution_t, GrScreenRefresh_t, GrColorFormat_t, GrOriginLocation_t, FxI32, int)) \
    X(void, grSstPassthruMode, 4, (FxI32)) \
    X(void, grLfbBegin, 0, (void)) \
    X(void, grLfbEnd, 0, (void)) \
    X(void *, grLfbGetWritePtr, 4, (GrBuffer_t)) \
    X(const FxU32 *, grLfbGetReadPtr, 4, (GrBuffer_t)) \
    X(void, grLfbBypassMode, 4, (FxI32)) \
    X(void, grLfbWriteMode, 4, (GrLfbWriteMode_t)) \
    X(void, grLfbOrigin, 4, (GrOriginLocation_t)) \
    X(void, grSplash, 0, (void))

static struct {
#define X(ret, name, bytes, args) ret (WINAPI *name) args;
    V1FUNCS
#undef X
} g1;
static int on;

static int wide(GrLfbWriteMode_t m) { return m == GR_LFBWRITEMODE_888 || m == GR_LFBWRITEMODE_8888 || (m >= 12 && m <= 14); }

static FxBool WINAPI o_open(FxU32 hwnd, FxU32 res, FxU32 ref, GrColorFormat_t cf, GrOriginLocation_t o, int nc, int na)
{
    (void)hwnd;
    (void)na;
    return g1.grSstOpen(res, ref, cf, o, 1, nc);
}

static void WINAPI o_close(void) {}                     /* w 2.1.1 ekran zamyka grGlideShutdown */

static FxBool WINAPI o_lock(GrLock_t type, GrBuffer_t b, GrLfbWriteMode_t m, GrOriginLocation_t o, FxBool pipe, GrLfbInfo_t *i)
{
    int wr = (type & 1) == GR_LFB_WRITE_ONLY;

    if (m == GR_LFBWRITEMODE_ANY)
        m = GR_LFBWRITEMODE_565;
    if (o == GR_ORIGIN_ANY)
        o = GR_ORIGIN_UPPER_LEFT;
    g1.grLfbBypassMode(!pipe);
    g1.grLfbOrigin(o);
    g1.grLfbBegin();
    if (wr)
        g1.grLfbWriteMode(m);
    i->lfbPtr = wr ? g1.grLfbGetWritePtr(b) : (void *)g1.grLfbGetReadPtr(b);
    i->strideInBytes = wr && wide(m) ? 4096 : 2048;
    i->writeMode = m;
    i->origin = o;
    return i->lfbPtr != NULL;
}

static FxBool WINAPI o_unlock(GrLock_t type, GrBuffer_t b)
{
    (void)type;
    (void)b;
    g1.grLfbEnd();
    return FXTRUE;
}

static FxBool WINAPI o_write(GrBuffer_t b, FxU32 x, FxU32 y, GrLfbSrcFmt_t f, FxU32 w, FxU32 h, FxI32 stride, void *d)
{
    g1.grLfbBypassMode(1);
    g1.grLfbOrigin(GR_ORIGIN_UPPER_LEFT);
    g1.grLfbBegin();
    g1.grLfbWriteMode(f);
    g1.grLfbGetWritePtr(b);
    gl.guFbWriteRegion((int)x, (int)y, (int)w, (int)h, d, stride);
    g1.grLfbEnd();
    return FXTRUE;
}

static FxBool WINAPI o_read(GrBuffer_t b, FxU32 x, FxU32 y, FxU32 w, FxU32 h, FxU32 stride, void *d)
{
    g1.grLfbOrigin(GR_ORIGIN_UPPER_LEFT);
    g1.grLfbBegin();
    g1.grLfbGetReadPtr(b);
    gl.guFbReadRegion((int)x, (int)y, (int)w, (int)h, d, (int)stride);
    g1.grLfbEnd();
    return FXTRUE;
}

int ct1_load(HMODULE m)
{
    int missing = 0;

#define F(name, bytes) *(FARPROC *)&gl.name = GetProcAddress(m, "_" #name "@" #bytes);
#include "glapi.inc"
#undef F
#define X(ret, name, bytes, args) *(FARPROC *)&g1.name = GetProcAddress(m, "_" #name "@" #bytes); \
    if (!g1.name) { hx_log("HX-MISSING " #name); missing++; }
    V1FUNCS
#undef X
    *(FARPROC *)&gl.grSstWinOpen = (FARPROC)o_open;
    *(FARPROC *)&gl.grSstWinClose = (FARPROC)o_close;
    *(FARPROC *)&gl.grLfbLock = (FARPROC)o_lock;
    *(FARPROC *)&gl.grLfbUnlock = (FARPROC)o_unlock;
    *(FARPROC *)&gl.grLfbWriteRegion = (FARPROC)o_write;
    *(FARPROC *)&gl.grLfbReadRegion = (FARPROC)o_read;
#define F(name, bytes) if (!gl.name) { hx_log("HX-MISSING " #name); missing++; }
    F(guFbWriteRegion, 24) F(guFbReadRegion, 24) F(grDrawTriangle, 12) F(grBufferSwap, 4) F(grTexSource, 16)
#undef F
    on = 1;
    return missing;
}

/* ---------------------------------------------------- własne testy 2.1.1 */

static int v1_open(void)
{
    if (!on) {
        hx_log("SKIP %s: tylko z --v1", ct_name);
        return -1;
    }
    return ct_open(2, 0);
}

static WORD c565(int x, int y) { return (WORD)((x * 31 / 200) << 11 | (y * 63 / 150) << 5 | ((x ^ y) & 31)); }
static DWORD c888(int x, int y) { return (DWORD)(x * 255 / 200) << 16 | (DWORD)(y * 255 / 150) << 8 | ((x ^ y) & 255); }

/* Obraz wzorcowy: 200x150 w punkcie (x0, y0), wiersz pierwszy na górze albo na dole. */
static void ref565(GrBuffer_t b, int x0, int y0, int flip)
{
    static WORD px[150][200];
    int x, y;

    for (y = 0; y < 150; y++)
        for (x = 0; x < 200; x++)
            px[y][x] = c565(x, flip ? 149 - y : y);
    o_write(b, (FxU32)x0, (FxU32)y0, GR_LFBWRITEMODE_565, 200, 150, 400, px);
}

/* t60: wskaźnik wzięty raz, przed grLfbBegin, używany przez kilka klatek (jak w Pandemonium). */
static void t60(void)
{
    WORD *p;
    int k, x, y;

    if (v1_open() < 0) return;
    g1.grLfbBypassMode(1);
    g1.grLfbWriteMode(GR_LFBWRITEMODE_565);
    p = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
    hx_test("ptr", p != NULL, "%p", p);
    for (k = 0; k < 3; k++) {
        gl.grBufferClear(0xFF203040, 0, 0);
        g1.grLfbBegin();
        for (y = 0; y < 150; y++)
            for (x = 0; x < 200; x++)
                p[(y + 40) * 1024 + 30 + 100 * k + x] = c565(x, y);
        g1.grLfbEnd();
        if (k < 2)
            gl.grBufferSwap(1);
    }
    hx_test("same", g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER) == p, "");
    ct_capture(GR_BUFFER_BACKBUFFER);
    gl.grBufferClear(0xFF203040, 0, 0);
    ref565(GR_BUFFER_BACKBUFFER, 230, 40, 0);
    ct_capture(GR_BUFFER_BACKBUFFER);
    ct_close();
}

/* t61: format wybrany po wzięciu wskaźnika (wiersz 1024 pikseli, więc 4096 B), dwa formaty w jednym Begin. */
static void t61(void)
{
    static WORD px[150][200];
    int x, y;

    if (v1_open() < 0) return;
    gl.grDitherMode(GR_DITHER_DISABLE);
    gl.grBufferClear(0, 0, 0);
    g1.grLfbBypassMode(1);
    g1.grLfbBegin();
    {
        DWORD *q = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
        WORD *p;

        g1.grLfbWriteMode(GR_LFBWRITEMODE_888);
        q = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
        for (y = 0; y < 150; y++)
            for (x = 0; x < 200; x++)
                q[(y + 10) * 1024 + 20 + x] = c888(x, y);
        g1.grLfbWriteMode(GR_LFBWRITEMODE_565);
        p = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
        for (y = 0; y < 150; y++)
            for (x = 0; x < 200; x++)
                p[(y + 200) * 1024 + 300 + x] = c565(x, y);
    }
    g1.grLfbEnd();
    ct_capture(GR_BUFFER_BACKBUFFER);
    gl.grBufferClear(0, 0, 0);
    for (y = 0; y < 150; y++)
        for (x = 0; x < 200; x++) {
            DWORD c = c888(x, y);

            px[y][x] = (WORD)((c >> 8 & 0xF800) | (c >> 5 & 0x7E0) | (c >> 3 & 0x1F));
        }
    o_write(GR_BUFFER_BACKBUFFER, 20, 10, GR_LFBWRITEMODE_565, 200, 150, 400, px);
    ref565(GR_BUFFER_BACKBUFFER, 300, 200, 0);
    ct_capture(GR_BUFFER_BACKBUFFER);
    ct_close();
}

/* t62: początek na dole i odczyt przez wskaźnik wzięty raz (stronami: każdy Begin pokazuje nowy obraz). */
static void t62(void)
{
    const WORD *r;
    WORD *p;
    int x, y, bad = 0;

    if (v1_open() < 0) return;
    gl.grBufferClear(0xFF404040, 0, 0);
    g1.grLfbBypassMode(1);
    g1.grLfbOrigin(GR_ORIGIN_LOWER_LEFT);
    r = (const WORD *)g1.grLfbGetReadPtr(GR_BUFFER_BACKBUFFER);
    g1.grLfbBegin();
    g1.grLfbWriteMode(GR_LFBWRITEMODE_565);
    p = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
    for (y = 0; y < 150; y++)
        for (x = 0; x < 200; x++)
            p[(y + 60) * 1024 + 70 + x] = c565(x, y);
    g1.grLfbEnd();
    g1.grLfbBegin();
    for (y = 0; y < 150; y++)
        for (x = 0; x < 200; x++)
            bad += r[(y + 60) * 1024 + 70 + x] != c565(x, y);
    g1.grLfbEnd();
    hx_test("read", bad <= 4, "różnych %d", bad);       /* zapis równy wzorkowi z lfb.c ginie: 1 na 65536 */
    ct_capture(GR_BUFFER_BACKBUFFER);
    gl.grBufferClear(0xFF404040, 0, 0);
    ref565(GR_BUFFER_BACKBUFFER, 70, 480 - 60 - 150, 1);
    ct_capture(GR_BUFFER_BACKBUFFER);
    ct_close();
}

/* t63: bez obejścia potoku działa okno obcinania i test głębi, a grLfbBypassMode je wyłącza. */
static void t63(void)
{
    int pass, x, y;
    WORD *p;

    if (v1_open() < 0) return;
    for (pass = 0; pass < 2; pass++) {
        gl.grClipWindow(0, 0, 640, 480);
        gl.grBufferClear(0xFF000080, 0, 0);
        if (!pass) {
            gl.grClipWindow(100, 50, 260, 170);
            g1.grLfbOrigin(GR_ORIGIN_UPPER_LEFT);
            g1.grLfbBypassMode(0);
            g1.grLfbBegin();
            g1.grLfbWriteMode(GR_LFBWRITEMODE_565);
            p = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
            for (y = 0; y < 150; y++)
                for (x = 0; x < 200; x++)
                    p[(y + 40) * 1024 + 80 + x] = 0x07E0;
            g1.grLfbEnd();
            g1.grLfbBypassMode(1);
            g1.grLfbBegin();
            p = g1.grLfbGetWritePtr(GR_BUFFER_BACKBUFFER);
            for (y = 0; y < 150; y++)
                for (x = 0; x < 200; x++)
                    p[(y + 240) * 1024 + 380 + x] = 0xF800;
            g1.grLfbEnd();
            gl.grClipWindow(0, 0, 640, 480);
        } else {
            static WORD g[120][160], r[150][200];

            for (y = 0; y < 120; y++)
                for (x = 0; x < 160; x++)
                    g[y][x] = 0x07E0;
            for (y = 0; y < 150; y++)
                for (x = 0; x < 200; x++)
                    r[y][x] = 0xF800;
            o_write(GR_BUFFER_BACKBUFFER, 100, 50, GR_LFBWRITEMODE_565, 160, 120, 320, g);
            o_write(GR_BUFFER_BACKBUFFER, 380, 240, GR_LFBWRITEMODE_565, 200, 150, 400, r);
        }
        ct_capture(GR_BUFFER_BACKBUFFER);
    }
    ct_close();
}

/* t64: przełączenie na obraz karty graficznej i z powrotem w środku gry: bufory i kolejność zmian zostają. */
static void t64(void)
{
    int k;

    if (v1_open() < 0) return;
    gl.grBufferClear(0xFF800000, 0, 0);
    ref565(GR_BUFFER_BACKBUFFER, 10, 10, 0);
    gl.grBufferSwap(1);
    gl.grBufferClear(0xFF008000, 0, 0);
    g1.grSstPassthruMode(0);
    Sleep(300);
    for (k = 0; k < 3; k++) {
        ref565(GR_BUFFER_BACKBUFFER, 100 * k, 200, 0);
        gl.grBufferSwap(1);
        gl.grBufferClear(0xFF000060u + (DWORD)k * 0x40, 0, 0);
    }
    g1.grSstPassthruMode(1);
    ct_capture(GR_BUFFER_FRONTBUFFER);
    gl.grBufferClear(0xFF0000A0u, 0, 0);
    ref565(GR_BUFFER_BACKBUFFER, 200, 200, 0);
    ct_capture(GR_BUFFER_BACKBUFFER);
    ct_close();
}

const ct_test ct_v1_tests[] = {
    { "t60", t60, "2.1.1 write pointer taken once" },
    { "t61", t61, "2.1.1 write mode after the pointer" },
    { "t62", t62, "2.1.1 lower origin and read pointer" },
    { "t63", t63, "2.1.1 bypass and clip window" },
    { "t64", t64, "2.1.1 passthrough and swaps" },
    { NULL, NULL, NULL }
};
