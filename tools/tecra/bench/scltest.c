/*
 * SCLTEST.EXE wynik [d]
 *
 * Koszt skalowania DirectDraw w pamięci karty w częściach (docs/11, Tibia 7.6: 480x352 ->
 * 788x577 w oknie zmaksymalizowanym). Każda próba to seria Blt zakończona Lock celu (czas do
 * końca pracy układu), wynik w mikrosekundach na serię i na operację:
 *   scale  480x352 -> 788x577 (ścieżka skalowania HAL-a)
 *   x      480x352 -> 788x352 (same kolumny)
 *   y      788x352 -> 788x577 (same wiersze)
 *   col1/2/3/8  309 kopii kolumn 1, 2, 3 i 8 x 352 bez skalowania
 *   blk    309 kopii 64x11 (tyle pikseli co kolumna 2x352, mniej wierszy)
 *   row2   226 kopii 788x2
 *   copy   jedna kopia 788x577
 *   one    1000 kopii 1x1
 * Bez argumentu d: bez Direct3D. Z d: najpierw urządzenie D3D na powierzchni 480x352 (kontekst
 * w oknie, w HAL-u ścieżka win2d z powtórzeniami 1x1), potem te same próby.
 * Kod wyjścia: 0 OK, 2 błąd argumentów, 3 pulpit nie RGB565, 100 + krok z błędem DirectDraw.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define GW 480
#define GH 352
#define BW 788
#define BH 577

static HWND g_hwnd;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_game, g_x, g_big, g_big2;
static int g_step;
static HRESULT g_hr;

#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    return DefWindowProcA(h, msg, wp, lp);
}

static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

static HRESULT surface(DWORD caps, DWORD w, DWORD h, LPDIRECTDRAWSURFACE7 *s)
{
    DDSURFACEDESC2 d;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | (w ? DDSD_WIDTH | DDSD_HEIGHT : 0);
    d.dwWidth = w;
    d.dwHeight = h;
    d.ddsCaps.dwCaps = caps;
    return IDirectDraw7_CreateSurface(g_dd, &d, s, NULL);
}

static int pattern(LPDIRECTDRAWSURFACE7 s, DWORD w, DWORD h, DWORD seed)
{
    DDSURFACEDESC2 d;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(20, IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL));
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = (WORD)(x * 37 + y * 101 + seed);
    IDirectDrawSurface7_Unlock(s, NULL);
    out("  powierzchnia %lux%lu: pitch %ld\r\n", w, h, d.lPitch);
    return 0;
}

static int init(void)
{
    WNDCLASSA wc;
    RECT r = { 0, 0, 200, 100 };
    DDSURFACEDESC2 d;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "SCLTEST";
    RegisterClassA(&wc);
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION, FALSE);
    g_hwnd = CreateWindowExA(0, "SCLTEST", "SCLTEST", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE,
                             0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    pump();
    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL | DDSCL_FPUSETUP));
    CHECK(3, surface(DDSCAPS_PRIMARYSURFACE, 0, 0, &g_primary));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(4, IDirectDrawSurface7_GetSurfaceDesc(g_primary, &d));
    if (d.ddpfPixelFormat.dwRGBBitCount != 16 || d.ddpfPixelFormat.dwGBitMask != 0x07E0) {
        out("pulpit nie jest RGB565\r\n");
        return -3;
    }
    CHECK(5, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, GW, GH, &g_game));
    CHECK(6, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, BW, GH, &g_x));
    CHECK(7, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, BW, BH, &g_big));
    CHECK(8, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, BW, BH, &g_big2));
    if (pattern(g_game, GW, GH, 1) || pattern(g_x, BW, GH, 2) || pattern(g_big, BW, BH, 3)
        || pattern(g_big2, BW, BH, 4))
        return -1;
    return 0;
}

static int d3d_on(void)
{
    D3DVIEWPORT7 vp;

    CHECK(30, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(31, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_game, &g_dev));
    vp.dwX = vp.dwY = 0;
    vp.dwWidth = GW;
    vp.dwHeight = GH;
    vp.dvMinZ = 0.0f;
    vp.dvMaxZ = 1.0f;
    CHECK(32, IDirect3DDevice7_SetViewport(g_dev, &vp));
    CHECK(33, IDirect3DDevice7_BeginScene(g_dev));
    CHECK(34, IDirect3DDevice7_EndScene(g_dev));
    return 0;
}

static HRESULT blt(LPDIRECTDRAWSURFACE7 d, LONG dx, LONG dy, LONG dw, LONG dh,
                   LPDIRECTDRAWSURFACE7 s, LONG sx, LONG sy, LONG sw, LONG sh)
{
    RECT rd, rs;
    SetRect(&rd, dx, dy, dx + dw, dy + dh);
    SetRect(&rs, sx, sy, sx + sw, sy + sh);
    return IDirectDrawSurface7_Blt(d, &rd, s, &rs, DDBLT_WAIT, NULL);
}

static void finish(LPDIRECTDRAWSURFACE7 s)
{
    DDSURFACEDESC2 d;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL)))
        IDirectDrawSurface7_Unlock(s, NULL);
}

/* Jedna próba: reps serii po ops operacji; wynik µs na serię i na operację (0,1 µs). */
static int run(const char *name, int kind, DWORD reps)
{
    DWORD rep, i, ops = 0, t;
    LPDIRECTDRAWSURFACE7 dst = g_big;
    LONGLONG t0;

    finish(g_big);
    finish(g_x);
    finish(g_big2);
    t0 = now();
    for (rep = 0; rep < reps; rep++) {
        ops = 1;
        switch (kind) {
        case 0: CHECK(40, blt(g_big, 0, 0, BW, BH, g_game, 0, 0, GW, GH)); break;
        case 1: dst = g_x; CHECK(41, blt(g_x, 0, 0, BW, GH, g_game, 0, 0, GW, GH)); break;
        case 2: CHECK(42, blt(g_big, 0, 0, BW, BH, g_x, 0, 0, BW, GH)); break;
        case 3: case 4: case 5: case 6: {
            static const LONG wid[4] = { 1, 2, 3, 8 };
            LONG w = wid[kind - 3];
            dst = g_x;
            for (i = 0; i < 309; i++)
                CHECK(43, blt(g_x, 2 * (LONG)i, 0, w, GH, g_game, (LONG)i, 0, w, GH));
            ops = 309;
            break;
        }
        case 7:
            dst = g_x;
            for (i = 0; i < 309; i++)
                CHECK(44, blt(g_x, 64 * (LONG)(i % 12), 11 * (LONG)(i / 12), 64, 11,
                              g_game, 64 * (LONG)(i % 7), 11 * (LONG)(i / 7 % 32), 64, 11));
            ops = 309;
            break;
        case 8:
            for (i = 0; i < 226; i++)
                CHECK(45, blt(g_big, 0, 2 * (LONG)i, BW, 2, g_x, 0, (LONG)i, BW, 2));
            ops = 226;
            break;
        case 9: dst = g_big2; CHECK(46, blt(g_big2, 0, 0, BW, BH, g_big, 0, 0, BW, BH)); break;
        case 10:
            for (i = 0; i < 1000; i++)
                CHECK(47, blt(g_big, (LONG)(i % 700), (LONG)(i / 700), 1, 1, g_x, (LONG)(i % 500), 7, 1, 1));
            ops = 1000;
            break;
        }
    }
    finish(dst);
    t = us(now() - t0);
    out("  %-6s %8lu us na serię, %6lu.%lu us na operację (%lu serii po %lu)\r\n", name,
        t / reps, t * 10 / (reps * ops) / 10, t * 10 / (reps * ops) % 10, reps, ops);
    pump();
    return 0;
}

static int all(void)
{
    static const struct { const char *name; int kind; DWORD reps; } t[] = {
        { "scale", 0, 10 }, { "x", 1, 10 }, { "y", 2, 10 }, { "col1", 3, 5 }, { "col2", 4, 5 },
        { "col3", 5, 5 }, { "col8", 6, 5 }, { "blk", 7, 5 }, { "row2", 8, 5 }, { "copy", 9, 10 },
        { "one", 10, 3 },
    };
    DWORD i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        mark(100 + i);
        if (run(t[i].name, t[i].kind, t[i].reps) < 0)
            return -1;
    }
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *a = next_arg(&p);
    int r;

    if (!res || bench_open(res))
        ExitProcess(2);
    r = init();
    if (r < 0) {
        if (r == -3)
            ExitProcess(3);
        out("init: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
        ExitProcess(100 + g_step);
    }
    out("bez Direct3D:\r\n");
    if (all() < 0)
        goto fail;
    if (a && *a == 'd') {
        if (d3d_on() < 0)
            goto fail;
        out("z kontekstem Direct3D w oknie:\r\n");
        if (all() < 0)
            goto fail;
        IDirect3DDevice7_Release(g_dev);
        IDirect3D7_Release(g_d3d);
    }
    IDirectDrawSurface7_Release(g_big2);
    IDirectDrawSurface7_Release(g_big);
    IDirectDrawSurface7_Release(g_x);
    IDirectDrawSurface7_Release(g_game);
    IDirectDrawSurface7_Release(g_primary);
    IDirectDraw7_Release(g_dd);
    bench_close();
    ExitProcess(0);
fail:
    out("krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    bench_close();
    ExitProcess(100 + g_step);
}
