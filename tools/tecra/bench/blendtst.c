/*
 * BLENDTST.EXE: dokładność mieszania w układzie (docs/47). Rysuje każdą jasność źródła (0-255, wiersz na jasność) na każdej jasności
 * tła (kolumna na stopień kanału) i porównuje wynik z rachunkiem na liczbach rzeczywistych.
 *
 *   BLENDTST [plik_wyników] [opcje]      opcje: jedno słowo z liter, "-" żadna
 *   3   cel 32 bpp zamiast 16
 *   t   do tego czas ośmiu warstw na cały ekran dla każdej pary współczynników
 *
 * Wyniki domyślnie w C:\TRIDTEST\BLENDTST.TXT. Dla każdej pary: ile stopni tła zmienia czarne źródło (powinno żadnego) i rozkład
 * różnicy wyniku od zaokrąglonego rachunku, w stopniach kanału. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define W 640
#define H 480
#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)
#define RS(id, v) IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_##id, v)
#define TS(n, id, v) IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_##id, v)

typedef struct TLV { float x, y, z, rhw; DWORD color, spec; float u, v; } TLV;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_step, g_bpp = 16;
static HRESULT g_hr;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_white;

enum { M_SCREEN, M_SCREEN2, M_ADD, M_ALPHA, M_MOD2X, M_MUL, M_MUL2, M_ZEROONE, NM };
static const struct { const char *name; DWORD src, dst; } k_mode[NM] = {
    { "ONE/INVSRCCOLOR", D3DBLEND_ONE, D3DBLEND_INVSRCCOLOR },
    { "INVDESTCOLOR/ONE", D3DBLEND_INVDESTCOLOR, D3DBLEND_ONE },
    { "ONE/ONE", D3DBLEND_ONE, D3DBLEND_ONE },
    { "SRCALPHA/INVSRCALPHA", D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA },
    { "DESTCOLOR/SRCCOLOR", D3DBLEND_DESTCOLOR, D3DBLEND_SRCCOLOR },
    { "DESTCOLOR/ZERO", D3DBLEND_DESTCOLOR, D3DBLEND_ZERO },
    { "ZERO/SRCCOLOR", D3DBLEND_ZERO, D3DBLEND_SRCCOLOR },
    { "ZERO/ONE", D3DBLEND_ZERO, D3DBLEND_ONE },
};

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

static int quad(float x, float y, float w, float h, DWORD c)
{
    TLV v[4];
    int i;

    for (i = 0; i < 4; i++) {
        v[i].x = x + (i & 1 ? w : 0) - 0.5f;
        v[i].y = y + (i & 2 ? h : 0) - 0.5f;
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = c;
        v[i].spec = 0xFF000000u;
        v[i].u = i & 1 ? 1.0f : 0;
        v[i].v = i & 2 ? 1.0f : 0;
    }
    CHECK(30, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF, v, 4, 0));
    return 0;
}

/* Tło: kolumna x ma jasność x & 63 w zielonym i połowę tego w pozostałych; przy 32 bpp x & 255 we wszystkich. */
static DWORD bg(DWORD x)
{
    DWORD g = x & 63;
    if (g_bpp == 32) {
        x &= 255;
        return x << 16 | x << 8 | x;
    }
    return (g >> 1) << 11 | g << 5 | g >> 1;
}

static int backdrop(void)
{
    DDSURFACEDESC2 d;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(31, IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT, NULL));
    for (y = 0; y < 256; y++)
        for (x = 0; x < W; x++)
            if (g_bpp == 32)
                ((DWORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = bg(x);
            else
                ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = (WORD)bg(x);
    IDirectDrawSurface7_Unlock(g_back, NULL);
    return 0;
}

/* Rachunek w 0..255, zaokrąglony do stopnia kanału o bits bitach. */
static int ideal(int m, int s, int dl, int bits)
{
    int max = (1 << bits) - 1, d1 = dl * 255, r;     /* d = dl * 255 / max; liczymy w jednostkach 1 / (255 * max) */

    if (m == M_SCREEN || m == M_SCREEN2)
        r = s * 255 * max + d1 * (255 - s);
    else if (m == M_ADD)
        r = s * 255 * max + d1 * 255;
    else if (m == M_ALPHA)
        r = s * s * max + d1 * (255 - s);
    else if (m == M_MOD2X)
        r = 2 * s * d1;
    else if (m == M_ZEROONE)
        r = d1 * 255;
    else
        r = s * d1;
    r = (r + 255 * 255 / 2) / (255 * 255);
    return r > max ? max : r;
}

static int one(int m, int tex)
{
    DWORD hist[7], white = 0, grey[2] = { 0, 0 }, black[3] = { 0, 0, 0 }, first[3] = { 999, 999, 999 }, last[3] = { 0, 0, 0 }, n = 0, w = g_bpp == 32 ? 256 : 64;
    DDSURFACEDESC2 d;
    DWORD x, y;
    int k;

    if (backdrop() < 0)
        return -1;
    CHECK(32, IDirect3DDevice7_BeginScene(g_dev));
    CHECK(33, IDirect3DDevice7_SetTexture(g_dev, 0, tex ? g_white : NULL));
    RS(ALPHABLENDENABLE, TRUE);
    RS(SRCBLEND, k_mode[m].src);
    RS(DESTBLEND, k_mode[m].dst);
    for (y = 0; y < 256; y++)
        if (quad(0, (float)y, (float)w, 1, y << 24 | y << 16 | y << 8 | y) < 0)
            return -1;
    CHECK(34, IDirect3DDevice7_EndScene(g_dev));
    ZeroMemory(hist, sizeof hist);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(35, IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    for (y = 0; y < 256; y++)
        for (x = 0; x < w; x++) {
            const BYTE *row = (const BYTE *)d.lpSurface + y * d.lPitch;
            DWORD p = g_bpp == 32 ? ((const DWORD *)row)[x] : ((const WORD *)row)[x], b = bg(x);
            for (k = 0; k < 3; k++) {               /* niebieski, zielony, czerwony */
                int bits = g_bpp == 32 ? 8 : k == 1 ? 6 : 5, sh = g_bpp == 32 ? k * 8 : k == 0 ? 0 : k == 1 ? 5 : 11;
                int v = (int)(p >> sh & ((1u << bits) - 1)), o = (int)(b >> sh & ((1u << bits) - 1));
                int e = v - ideal(m, (int)y, o, bits);
                hist[e < -2 ? 0 : e > 2 ? 6 : e + 3]++;
                n++;
                white += y == 255 && v != ideal(m, 255, o, bits);
                if (y == 127 || y == 128)
                    grey[y - 127] += v != o;
                if (!y && v != o) {
                    black[k]++;
                    if ((DWORD)o < first[k])
                        first[k] = (DWORD)o;
                    if ((DWORD)o > last[k])
                        last[k] = (DWORD)o;
                }
            }
        }
    IDirectDrawSurface7_Unlock(g_back, NULL);
    out("%-20s %s  czarne zmienia R %lu G %lu B %lu kolumn", k_mode[m].name, tex ? "tekstura" : "kolor   ", black[2], black[1], black[0]);
    for (k = 2; k >= 0; k--)
        if (black[k])
            out(" (%s %lu-%lu)", k == 2 ? "R" : k == 1 ? "G" : "B", first[k], last[k]);
    if (m == M_MOD2X)
        out(", szare 127 %lu, 128 %lu", grey[0], grey[1]);
    else
        out(", biale zle w %lu", white);
    out("\r\n   roznica od rachunku, promile: <-2 %lu, -2 %lu, -1 %lu, 0 %lu, +1 %lu, +2 %lu, >2 %lu\r\n", hist[0] * 1000 / n,
        hist[1] * 1000 / n, hist[2] * 1000 / n, hist[3] * 1000 / n, hist[4] * 1000 / n, hist[5] * 1000 / n, hist[6] * 1000 / n);
    return 0;
}

static int fill_time(int m, int tex, DWORD color)
{
    LONGLONG t0 = 0;
    int f, i;

    IDirect3DDevice7_SetTexture(g_dev, 0, tex ? g_white : NULL);
    RS(SRCBLEND, k_mode[m].src);
    RS(DESTBLEND, k_mode[m].dst);
    for (f = 0; f < 38; f++) {
        if (f == 8)
            t0 = now();
        CHECK(40, IDirect3DDevice7_BeginScene(g_dev));
        for (i = 0; i < 8; i++)
            if (quad(0, 0, W, H, color) < 0)
                return -1;
        CHECK(41, IDirect3DDevice7_EndScene(g_dev));
        CHECK(42, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
        pump();
    }
    out("%-20s %s  %6lu us na klatke\r\n", k_mode[m].name, tex ? "tekstura" : "kolor   ", us(now() - t0) / 30);
    return 0;
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    DDSCAPS2 caps;
    DWORD x, y;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "BLENDTST";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "BLENDTST", "BLENDTST", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(g_hwnd);
    pump();
    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_FPUSETUP));
    CHECK(3, IDirectDraw7_SetDisplayMode(g_dd, W, H, (DWORD)g_bpp, 0, 0));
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
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = 64;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    d.ddpfPixelFormat.dwSize = sizeof d.ddpfPixelFormat;
    d.ddpfPixelFormat.dwFlags = DDPF_RGB;
    d.ddpfPixelFormat.dwRGBBitCount = 16;
    d.ddpfPixelFormat.dwRBitMask = 0xF800;
    d.ddpfPixelFormat.dwGBitMask = 0x07E0;
    d.ddpfPixelFormat.dwBBitMask = 0x001F;
    CHECK(8, IDirectDraw7_CreateSurface(g_dd, &d, &g_white, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(9, IDirectDrawSurface7_Lock(g_white, NULL, &d, DDLOCK_WAIT, NULL));
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++)
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = 0xFFFF;
    IDirectDrawSurface7_Unlock(g_white, NULL);
    RS(ZENABLE, FALSE);
    RS(ZWRITEENABLE, FALSE);
    RS(CULLMODE, D3DCULL_NONE);
    RS(LIGHTING, FALSE);
    RS(DITHERENABLE, FALSE);
    TS(0, COLOROP, D3DTOP_MODULATE);
    TS(0, COLORARG1, D3DTA_TEXTURE);
    TS(0, COLORARG2, D3DTA_DIFFUSE);
    TS(0, ALPHAOP, D3DTOP_MODULATE);
    TS(0, ALPHAARG1, D3DTA_TEXTURE);
    TS(0, ALPHAARG2, D3DTA_DIFFUSE);
    TS(0, MINFILTER, D3DTFN_LINEAR);
    TS(0, MAGFILTER, D3DTFG_LINEAR);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a;
    const char *path = "C:\\TRIDTEST\\BLENDTST.TXT";
    int n, timed = 0, r, m;

    for (n = 0; (a = next_arg(&p)) != NULL; n++) {
        if (!n)
            path = a;
        else
            for (; *a; a++) {
                timed |= *a == 't';
                g_bpp = *a == '3' ? 32 : g_bpp;
            }
    }
    if (bench_open(path))
        ExitProcess(99);
    out("BLENDTST: %d bpp\r\n", g_bpp);
    r = init();
    for (m = 0; !r && m < NM; m++)
        for (n = 0; !r && n < 2; n++)
            r = one(m, n);
    for (m = 0; !r && timed && m < 2; m++)
        for (n = 0; !r && n < 4; n++)
            r = fill_time(m, n & 1, n & 2 ? 0xFF204060 : 0xFF000000);
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    if (g_white)
        IDirectDrawSurface7_Release(g_white);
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
