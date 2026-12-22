/*
 * W2DTEST.EXE wynik [klatki]
 *
 * Test DirectDraw przy kontekście Direct3D w oknie, wzorzec jak w Tibii 7.6 (docs/11):
 * powierzchnia „gry” 480x352 w pamięci karty jest celem urządzenia D3D (kontekst w oknie,
 * bo cel jest mniejszy od ekranu). W każdej klatce:
 *   1. wypełnienie powierzchni gry kolorem,
 *   2. 1400 kopii 32x32 z arkusza 256x256, przed każdą SetColorKey (dwa klucze na zmianę),
 *      co szesnasta bez klucza; co 200 kopii scena D3D z jednolitym czworokątem 24x24
 *      (oryginał ma wtedy polecenia w listach, a następna kopia idzie jego ścieżką),
 *   3. scena D3D po kopiach: czworokąt na całą powierzchnię z mieszaniem ONE+ONE w kolorze
 *      czarnym (wynik równy celowi, ale układ czyta piksele kopii: kolejność 2D -> 3D) i jeden
 *      jednolity czworokąt,
 *   4. skalowanie 480x352 -> 788x578 bez klucza (ścieżka skalowania HAL-a),
 *   5. Blt powierzchni gry do okna na ekranie (z clipperem). Okno przykrywa w środku małe
 *      okno „zasłony” na wierzchu, więc lista przycinania ma kilka prostokątów.
 * Czas klatki do końca pracy układu (Lock wyniku skalowania). Po pomiarze Lock powierzchni
 * gry i wyniku skalowania i porównanie z obrazem liczonym na CPU (krawędzie czworokątów D3D
 * pomijamy, bo pokrycie brzegu zależy od rasteryzacji). Okno na ekranie: widoczne piksele (lista
 * przycinania clippera) jak powierzchnia gry, piksele zasłony bez zmian. Kod wyjścia: 0 brak różnic, 1 różnice,
 * 2 błąd argumentów, 3 pulpit nie 16 bpp RGB565, inaczej 100 + krok z błędem DirectDraw.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define GW 480
#define GH 352
#define BW 788
#define BH 578
#define SW 256
#define NSPR 1400
#define K1 0xF81Fu
#define K2 0x07E0u

typedef struct TLV {
    float x, y, z, rhw;
    DWORD color;
} TLV;
#define FVF_TLV (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)

static HWND g_hwnd, g_cover;
static RECT g_cover_rc;                 /* zasłona, współrzędne ekranu */
static WORD g_cover_px[50][80];
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_game, g_spr, g_big;
static LPDIRECTDRAWCLIPPER g_clip;
static WORD g_ref[GH][GW], g_sheet[SW][SW];
static BYTE g_care[GH][GW];
static DWORD g_seed;
static int g_step;
static HRESULT g_hr;

#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)

static DWORD rnd(DWORD n)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return (g_seed >> 8) % n;
}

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

/* Arkusz: oba klucze w różnych miejscach (zmiana klucza zmienia wynik), reszta zależna od
 * położenia i różna od kluczy. */
static WORD sheet_px(DWORD x, DWORD y)
{
    WORD v;
    if (((x ^ y) & 7) == 0)
        return K1;
    if (((x + 3 * y) % 11) == 5)
        return K2;
    v = (WORD)(x * 37 + y * 101 + 0x1234);
    return v == K1 || v == K2 ? (WORD)(v ^ 1) : v;
}

static int init(void)
{
    WNDCLASSA wc;
    RECT r = { 0, 0, GW, GH };
    DDSURFACEDESC2 d;
    D3DVIEWPORT7 vp;
    DWORD x, y;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "W2DTEST";
    RegisterClassA(&wc);
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION, FALSE);
    g_hwnd = CreateWindowExA(0, "W2DTEST", "W2DTEST", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE,
                             0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(GRAY_BRUSH);
    wc.lpszClassName = "W2DCOVER";
    RegisterClassA(&wc);
    {
        POINT o = { 200, 150 };
        ClientToScreen(g_hwnd, &o);
        SetRect(&g_cover_rc, o.x, o.y, o.x + 80, o.y + 50);
        g_cover = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "W2DCOVER", "", WS_POPUP | WS_VISIBLE,
                                  o.x, o.y, 80, 50, NULL, NULL, wc.hInstance, NULL);
    }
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
    CHECK(5, IDirectDraw7_CreateClipper(g_dd, 0, &g_clip, NULL));
    CHECK(6, IDirectDrawClipper_SetHWnd(g_clip, 0, g_hwnd));
    CHECK(7, IDirectDrawSurface7_SetClipper(g_primary, g_clip));
    CHECK(8, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, GW, GH, &g_game));
    CHECK(9, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, SW, SW, &g_spr));
    CHECK(10, surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, BW, BH, &g_big));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(11, IDirectDrawSurface7_Lock(g_spr, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL));
    for (y = 0; y < SW; y++)
        for (x = 0; x < SW; x++) {
            g_sheet[y][x] = sheet_px(x, y);
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = g_sheet[y][x];
        }
    IDirectDrawSurface7_Unlock(g_spr, NULL);
    CHECK(12, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(13, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_game, &g_dev));
    vp.dwX = vp.dwY = 0;
    vp.dwWidth = GW;
    vp.dwHeight = GH;
    vp.dvMinZ = 0.0f;
    vp.dvMaxZ = 1.0f;
    CHECK(14, IDirect3DDevice7_SetViewport(g_dev, &vp));
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZWRITEENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_DITHERENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_LIGHTING, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_FOGENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_SPECULARENABLE, FALSE);
    IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    return 0;
}

static WORD rgb565(DWORD c)
{
    return (WORD)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

/* Czworokąt D3D na [x0,x1) x [y0,y1); blend: ONE+ONE czarnym (obraz bez zmian). */
static int quad(DWORD x0, DWORD y0, DWORD x1, DWORD y1, DWORD color, int blend)
{
    TLV v[4];
    DWORD i, x, y;

    for (i = 0; i < 4; i++) {
        v[i].x = (float)(i & 1 ? x1 : x0);
        v[i].y = (float)(i & 2 ? y1 : y0);
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = blend ? 0xFF000000u : color;
    }
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ALPHABLENDENABLE, blend);
    if (blend) {
        IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
        IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE);
    }
    CHECK(30, IDirect3DDevice7_BeginScene(g_dev));
    CHECK(31, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF_TLV, v, 4, 0));
    CHECK(32, IDirect3DDevice7_EndScene(g_dev));
    if (!blend)
        for (y = y0; y < y1; y++)
            for (x = x0; x < x1; x++) {
                g_ref[y][x] = rgb565(color);
                g_care[y][x] = x > x0 && y > y0 && x + 1 < x1 && y + 1 < y1;
            }
    return 0;
}

static int frame(DWORD f)
{
    DDBLTFX fx;
    DDCOLORKEY ck;
    RECT s, d;
    DWORD i, x, y;
    WORD fill = (WORD)(0x18E3u * (f + 1));

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    fx.dwFillColor = fill;
    CHECK(20, IDirectDrawSurface7_Blt(g_game, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
    for (y = 0; y < GH; y++)
        for (x = 0; x < GW; x++) {
            g_ref[y][x] = fill;
            g_care[y][x] = 1;
        }
    for (i = 0; i < NSPR; i++) {
        DWORD sx = rnd(SW - 32), sy = rnd(SW - 32), dx = rnd(GW - 32), dy = rnd(GH - 32);
        WORD key = i & 1 ? K1 : K2;
        int keyed = (i & 15) != 15;
        ck.dwColorSpaceLowValue = ck.dwColorSpaceHighValue = key;
        CHECK(21, IDirectDrawSurface7_SetColorKey(g_spr, DDCKEY_SRCBLT, &ck));
        SetRect(&s, sx, sy, sx + 32, sy + 32);
        SetRect(&d, dx, dy, dx + 32, dy + 32);
        CHECK(22, IDirectDrawSurface7_Blt(g_game, &d, g_spr, &s,
                                          DDBLT_WAIT | (keyed ? DDBLT_KEYSRC : 0), NULL));
        for (y = 0; y < 32; y++)
            for (x = 0; x < 32; x++) {
                WORD p = g_sheet[sy + y][sx + x];
                if (!keyed || p != key) {
                    g_ref[dy + y][dx + x] = p;
                    g_care[dy + y][dx + x] = 1;
                }
            }
        if (i % 200 == 199) {
            x = rnd(GW - 24);
            y = rnd(GH - 24);
            if (quad(x, y, x + 24, y + 24, 0x00FF0000u | i, 0) < 0)
                return -1;
        }
    }
    if (quad(0, 0, GW, GH, 0, 1) < 0 || quad(100, 100, 180, 160, 0x0000FFFFu, 0) < 0)
        return -1;
    SetRect(&s, 0, 0, GW, GH);
    SetRect(&d, 0, 0, BW, BH);
    CHECK(23, IDirectDrawSurface7_Blt(g_big, &d, g_game, &s, DDBLT_WAIT, NULL));
    {
        POINT p = { 0, 0 };
        ClientToScreen(g_hwnd, &p);
        SetRect(&d, p.x, p.y, p.x + GW, p.y + GH);
        CHECK(24, IDirectDrawSurface7_Blt(g_primary, &d, g_game, &s, DDBLT_WAIT, NULL));
    }
    return 0;
}

/* Próbka skalowania jak w HEL (hal/newhal.c, scale_axis). */
static DWORD sample(DWORD pos, DWORD src, DWORD dst, int vertical)
{
    DWORD bias = src > dst ? src / (2 * dst) * dst + dst / 2 : (src - !vertical) / 2;
    return (pos * src + bias) / dst;
}

/* Piksele zasłony przed pierwszą klatką (save = 1) albo porównanie z nimi; do tego okno. */
static DWORD verify_window(int save)
{
    static BYTE vis[GH][GW];
    static BYTE buf[4096];
    RGNDATA *rgn = (RGNDATA *)buf;
    DWORD size = sizeof buf, x, y, i, bad = 0, checked = 0, cover_bad = 0;
    DDSURFACEDESC2 d;
    POINT o = { 0, 0 };

    ClientToScreen(g_hwnd, &o);
    ZeroMemory(vis, sizeof vis);
    if (FAILED(IDirectDrawClipper_GetClipList(g_clip, NULL, rgn, &size))) {
        out("  okno: GetClipList nieudany\r\n");
        return 1;
    }
    for (i = 0; i < rgn->rdh.nCount; i++) {
        const RECT *r = (const RECT *)rgn->Buffer + i;
        for (y = (DWORD)(r->top > o.y ? r->top - o.y : 0); (LONG)y < r->bottom - o.y && y < GH; y++)
            for (x = (DWORD)(r->left > o.x ? r->left - o.x : 0); (LONG)x < r->right - o.x && x < GW; x++)
                vis[y][x] = 1;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(g_primary, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) {
        out("  okno: Lock nieudany\r\n");
        return 1;
    }
    for (y = 0; y < 50; y++) {
        const WORD *row = (const WORD *)((BYTE *)d.lpSurface + (g_cover_rc.top + y) * d.lPitch) + g_cover_rc.left;
        for (x = 0; x < 80; x++) {
            if (save)
                g_cover_px[y][x] = row[x];
            else if (row[x] != g_cover_px[y][x])
                cover_bad++;
        }
    }
    if (!save)
        for (y = 0; y < GH; y++) {
            const WORD *row = (const WORD *)((BYTE *)d.lpSurface + (o.y + y) * d.lPitch) + o.x;
            for (x = 0; x < GW; x++) {
                if (!vis[y][x] || !g_care[y][x])
                    continue;
                checked++;
                if (row[x] != g_ref[y][x]) {
                    if (bad < 8)
                        out("  okno (%lu,%lu): %04x zamiast %04x\r\n", x, y, row[x], g_ref[y][x]);
                    bad++;
                }
            }
        }
    IDirectDrawSurface7_Unlock(g_primary, NULL);
    if (!save)
        out("  okno: %lu różnych z %lu sprawdzonych (prostokąty przycinania %lu), zasłona: %lu zmienionych\r\n",
            bad, checked, rgn->rdh.nCount, cover_bad);
    return bad + cover_bad;
}

static DWORD verify(LPDIRECTDRAWSURFACE7 surf, DWORD w, DWORD h, const char *name)
{
    DDSURFACEDESC2 d;
    DWORD x, y, bad = 0, checked = 0;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(surf, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) {
        out("  %s: Lock nieudany\r\n", name);
        return 1;
    }
    for (y = 0; y < h; y++) {
        const WORD *row = (const WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (x = 0; x < w; x++) {
            DWORD gx = w == GW ? x : sample(x, GW, BW, 0), gy = h == GH ? y : sample(y, GH, BH, 1);
            if (!g_care[gy][gx])
                continue;
            checked++;
            if (row[x] != g_ref[gy][gx]) {
                if (bad < 8)
                    out("  %s (%lu,%lu): %04x zamiast %04x\r\n", name, x, y, row[x], g_ref[gy][gx]);
                bad++;
            }
        }
    }
    IDirectDrawSurface7_Unlock(surf, NULL);
    out("  %s: %lu różnych z %lu sprawdzonych\r\n", name, bad, checked);
    return bad;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *a = next_arg(&p);
    DWORD frames = 8, f, bad = 0, n = 0;
    int r;

    while (a && *a >= '0' && *a <= '9')
        n = n * 10 + (DWORD)(*a++ - '0');
    if (n)
        frames = n;
    if (!res || bench_open(res))
        ExitProcess(2);
    r = init();
    if (r < 0) {
        if (r == -3)
            ExitProcess(3);
        out("init: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
        ExitProcess(100 + g_step);
    }
    g_seed = 1;
    pump();
    verify_window(1);
    for (f = 0; f < frames; f++) {
        DDSURFACEDESC2 d;
        LONGLONG t0 = now();
        mark(f + 1);
        if (frame(f) < 0) {
            out("klatka %lu: krok %d, hr %08lx\r\n", f, g_step, (DWORD)g_hr);
            ExitProcess(100 + g_step);
        }
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        if (SUCCEEDED(IDirectDrawSurface7_Lock(g_big, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL)))
            IDirectDrawSurface7_Unlock(g_big, NULL);
        out("klatka %lu: %lu us\r\n", f, us(now() - t0));
        bad += verify(g_game, GW, GH, "gra");
        bad += verify(g_big, BW, BH, "skalowanie");
        bad += verify_window(0);
        pump();
    }
    out("razem różnych: %lu\r\n", bad);
    IDirect3DDevice7_Release(g_dev);
    IDirect3D7_Release(g_d3d);
    IDirectDrawSurface7_Release(g_big);
    IDirectDrawSurface7_Release(g_spr);
    IDirectDrawSurface7_Release(g_game);
    IDirectDrawSurface7_Release(g_primary);
    IDirectDrawClipper_Release(g_clip);
    IDirectDraw7_Release(g_dd);
    DestroyWindow(g_cover);
    bench_close();
    ExitProcess(bad ? 1 : 0);
}
