/*
 * EDGETST.EXE: który piksel zaczyna trójkąt (docs/47). Rysuje prostokąty i trójkąty XYZRHW z krawędzią przesuwaną co 1/64 piksela
 * i zapisuje, od jakiego ułamka układ gubi pierwszy piksel. Direct3D: środek piksela w liczbie całkowitej, lewa i górna krawędź
 * należą do trójkąta, prawa i dolna nie, więc piksel n powinien zniknąć dopiero dla krawędzi większej od n.
 *
 *   EDGETST [plik_wyników]
 *
 * Wyniki domyślnie w C:\TRIDTEST\EDGETST.TXT: dla lewej, górnej, prawej i dolnej krawędzi w kilku miejscach ekranu pierwszy ułamek
 * (w 1/64 piksela od -64 do 64), przy którym zmienia się narysowany piksel. Potem pełny ekran od 0 z małym odchyleniem, jak w grach
 * nieprzesuwających współrzędnych o pół piksela. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define W 640
#define H 480
#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)
#define RS(id, v) IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_##id, v)

typedef struct TLV { float x, y, z, rhw; DWORD color, spec; float u, v; } TLV;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_step;
static HRESULT g_hr;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back;
static DDSURFACEDESC2 g_lock;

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

static int quad(float x0, float y0, float x1, float y1, DWORD c)
{
    TLV v[4];
    int i;

    for (i = 0; i < 4; i++) {
        v[i].x = i & 1 ? x1 : x0;
        v[i].y = i & 2 ? y1 : y0;
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = c;
        v[i].spec = 0xFF000000u;
        v[i].u = v[i].v = 0;
    }
    CHECK(30, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF, v, 4, 0));
    return 0;
}

static int begin(void)
{
    DDBLTFX fx;
    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    CHECK(31, IDirectDrawSurface7_Blt(g_back, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
    CHECK(32, IDirect3DDevice7_BeginScene(g_dev));
    return 0;
}

static int end(void)
{
    CHECK(33, IDirect3DDevice7_EndScene(g_dev));
    ZeroMemory(&g_lock, sizeof g_lock);
    g_lock.dwSize = sizeof g_lock;
    CHECK(34, IDirectDrawSurface7_Lock(g_back, NULL, &g_lock, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    return 0;
}

static int px(int x, int y)
{
    return ((const WORD *)((const BYTE *)g_lock.lpSurface + y * g_lock.lPitch))[x] != 0;
}

/* Krawędź side (0 lewa, 1 górna, 2 prawa, 3 dolna) w miejscu at + k/64 dla k od -64 do 64, po jednym prostokącie 8 px w poprzek
 * na krok: 129 kroków w dwóch rzędach. */
static int edge(int side, int at)
{
    int k, i, col, last[3] = { 999, 999, 999 }, vert = side & 1;

    if (begin() < 0)
        return -1;
    for (k = -64; k <= 64; k++) {
        float e = (float)at + (float)k / 64.0f, a = (float)(2 + (k + 64) * 3) - 0.5f, b = a + 2.0f;
        float lo = side < 2 ? e : (float)at - 6.5f, hi = side < 2 ? (float)at + 6.5f : e;
        if (vert ? quad(a, lo, b, hi, 0xFFFFFFFF) : quad(lo, a, hi, b, 0xFFFFFFFF))
            return -1;
    }
    if (end() < 0)
        return -1;
    /* dla lewej i górnej: ostatnie k, przy którym piksel at-1, at, at+1 jest jeszcze zakryty; dla prawej i dolnej: pierwsze */
    for (i = 0; i < 3; i++)
        for (k = -64; k <= 64; k++) {
            int p = at - 1 + i, on;
            col = 2 + (k + 64) * 3;
            if (p < 0 || p >= (vert ? H : W))
                continue;
            on = vert ? px(col, p) : px(p, col);
            if (side < 2 ? on : on && last[i] == 999)
                last[i] = k;
        }
    IDirectDrawSurface7_Unlock(g_back, NULL);
    out("%s krawedz przy %3d: piksel %d, %d, %d %s k/64 = ", side == 0 ? "lewa " : side == 1 ? "gorna" : side == 2 ? "prawa" : "dolna",
        at, at - 1, at, at + 1, side < 2 ? "zakryty do" : "zakryty od");
    for (i = 0; i < 3; i++)
        if (last[i] == 999)
            out("%s-", i ? ", " : "");
        else
            out("%s%d", i ? ", " : "", last[i]);
    out("\r\n");
    return 0;
}

static float bitf(DWORD v)
{
    union { DWORD u; float f; } c;
    c.u = v;
    return c.f;
}

static int full(const char *name, float o, float e)
{
    int i, n[4] = { 0, 0, 0, 0 };

    if (begin() < 0 || quad(o, o, (float)W + e, (float)H + e, 0xFFFFFFFF) || end() < 0)
        return -1;
    for (i = 0; i < W; i++) {
        n[0] += px(i, 0);
        n[1] += px(i, H - 1);
    }
    for (i = 0; i < H; i++) {
        n[2] += px(0, i);
        n[3] += px(W - 1, i);
    }
    IDirectDrawSurface7_Unlock(g_back, NULL);
    out("%-26s wiersz 0: %d/%d, ostatni: %d, kolumna 0: %d/%d, ostatnia: %d\r\n", name, n[0], W, n[1], n[2], H, n[3]);
    return 0;
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    DDSCAPS2 caps;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "EDGETST";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "EDGETST", "EDGETST", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(g_hwnd);
    pump();
    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_FPUSETUP));
    CHECK(3, IDirectDraw7_SetDisplayMode(g_dd, W, H, 16, 0, 0));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
    d.dwBackBufferCount = 1;
    CHECK(4, IDirectDraw7_CreateSurface(g_dd, &d, &g_primary, NULL));
    ZeroMemory(&caps, sizeof caps);
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    CHECK(5, IDirectDrawSurface7_GetAttachedSurface(g_primary, &caps, &g_back));
    CHECK(6, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(7, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    RS(ZENABLE, FALSE);
    RS(ZWRITEENABLE, FALSE);
    RS(CULLMODE, D3DCULL_NONE);
    RS(LIGHTING, FALSE);
    RS(DITHERENABLE, FALSE);
    return 0;
}

void WinMainCRTStartup(void)
{
    static const int at[4][5] = { { 0, 1, 100, 300, 600 }, { 0, 1, 100, 300, 440 }, { 100, 300, 600, 639, 640 }, { 100, 300, 440, 479, 480 } };
    static const struct { const char *name; DWORD o; } k_off[] = {
        { "od -0.5", 0xBF000000 }, { "od -1/64", 0xBC800000 }, { "od 0", 0 }, { "od -0 (ujemne zero)", 0x80000000 },
        { "od 1e-6", 0x358637BD }, { "od 5e-5", 0x3851B717 }, { "od 1/256", 0x3B800000 }, { "od 1/64", 0x3C800000 },
        { "od 1/32", 0x3D000000 }, { "od 1/16", 0x3D800000 }, { "od 1/8", 0x3E000000 }, { "od 1/4", 0x3E800000 },
        { "od 7/16", 0x3EE00000 }, { "od 0.5", 0x3F000000 },
    };
    char *p = bench_args(), *a = next_arg(&p);
    int r, s, i;

    if (bench_open(a ? a : "C:\\TRIDTEST\\EDGETST.TXT"))
        ExitProcess(99);
    out("EDGETST\r\n");
    r = init();
    for (s = 0; !r && s < 4; s++)
        for (i = 0; !r && i < 5; i++)
            r = edge(s, at[s][i]);
    for (i = 0; !r && i < (int)(sizeof k_off / sizeof *k_off); i++)
        r = full(k_off[i].name, bitf(k_off[i].o), bitf(k_off[i].o));
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    if (g_dev)
        IDirect3DDevice7_Release(g_dev);
    if (g_dd) {
        IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    out("koniec\r\n");
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : 0);
}
