/*
 * D3DBENCH.EXE: test Direct3D 7 dla stanowiska na Tecrze (docs/05-testy-na-tecrze.md).
 *
 *   D3DBENCH [plik_wyników] [opcje]
 *
 * Wyniki domyślnie w C:\TRIDTEST\D3DBENCH.TXT. Opcje to jedno słowo z liter:
 *   w   w oknie 640x480 na pulpicie (domyślnie pełny ekran 640x480x16 z Flip);
 *   s   zrzut ostatniej klatki każdego testu do C:\TRIDTEST\D3Dn.BMP; w oknie dodatkowo po
 *       teście porównanie okna na ekranie z buforem rysowania (czy Blt na ekran wyszedł cały);
 *   v   Flip z synchronizacją pionową (domyślnie DDFLIP_NOVSYNC);
 *   1-9 mnożnik liczby klatek.
 * Gdy pełny ekran się nie uda (np. brak trybu albo okna na pierwszym planie), program
 * przechodzi w tryb okna i zapisuje to w wynikach.
 *
 * Testy (po 100 klatek razy mnożnik; każda klatka: Clear koloru i Z, scena, Flip albo Blt
 * na ekran; czas z QueryPerformanceCounter do końca pracy układu; przed testem znacznik
 * TRIDEV_T_MARK z numerem testu):
 *   1 clear    pusta klatka
 *   2 fill     8 prostokątów na cały ekran, bez tekstury i bez Z
 *   3 filltex  to samo z teksturą 256x256 w 16 bpp, filtr dwuliniowy
 *   4 tris     2000 trójkątów ok. 10x10 px z pamięci aplikacji, 20 x DrawPrimitive po 100
 *   5 itris    to samo indeksowane (DrawIndexedPrimitive, 50 czworokątów na wywołanie)
 *   6 vb       to samo z bufora wierzchołków (DrawPrimitiveVB), wypełnianego co klatkę z DISCARD
 *   7 texlock  prostokąt z teksturą, w środku sceny Lock tej tekstury i zmiana wiersza, potem
 *              trójkąty z nią (strata 1 z tabeli w docs/03)
 *   8 state    500 partii po 2 trójkąty, między partiami zmiana tekstury
 *
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem (test * 100 + krok). Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define NTRI   2000
#define BATCH  100                          /* trójkątów w jednym wywołaniu */
#define TEXSZ  256

typedef struct TLV {
    float x, y, z, rhw;
    DWORD color, spec;
    float u, v;
} TLV;
#define FVF_TLV (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_windowed, g_shots, g_vsync;
static DWORD g_w = 640, g_h = 480;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_z, g_tex[2];
static LPDIRECTDRAWCLIPPER g_clip;
static LPDIRECT3DVERTEXBUFFER7 g_vb;
static DDPIXELFORMAT g_zpf, g_texpf;
static int g_have_z, g_have_tex;

static TLV g_quad[6];                       /* cały ekran, u,v do 2,5 */
static TLV g_tris[NTRI * 3];                /* trójkąty bez indeksów */
static TLV g_qv[NTRI * 2];                  /* czworokąty: 4 wierzchołki na 2 trójkąty */
static WORD g_qi[BATCH * 3];                /* indeksy jednej partii (50 czworokątów) */

static int g_step;
static HRESULT g_hr;

#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)

static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SETCURSOR && !g_windowed) {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

/* ---------- formaty ---------- */

static HRESULT CALLBACK zbuf_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if ((pf->dwFlags & DDPF_ZBUFFER) && pf->dwZBufferBitDepth == 16) {
        g_zpf = *pf;
        g_have_z = 1;
        return D3DENUMRET_CANCEL;
    }
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK tex_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if ((pf->dwFlags & DDPF_RGB) && !(pf->dwFlags & DDPF_ALPHAPIXELS) && pf->dwRGBBitCount == 16) {
        if (!g_have_tex || pf->dwGBitMask == 0x07E0) {
            g_texpf = *pf;
            g_have_tex = 1;
        }
        if (pf->dwGBitMask == 0x07E0)
            return D3DENUMRET_CANCEL;   /* R5G6B5 */
    }
    return D3DENUMRET_OK;
}

static DWORD pack_one(DWORD mask, DWORD v)
{
    int shift = 0, bits = 0;
    if (!mask)
        return 0;
    while (!(mask & 1)) {
        mask >>= 1;
        shift++;
    }
    while (mask & 1) {
        mask >>= 1;
        bits++;
    }
    return (v >> (8 - bits)) << shift;
}

static WORD pack(const DDPIXELFORMAT *pf, DWORD r, DWORD g, DWORD b)
{
    return (WORD)(pack_one(pf->dwRBitMask, r) | pack_one(pf->dwGBitMask, g) | pack_one(pf->dwBBitMask, b));
}

/* ---------- inicjalizacja ---------- */

static HRESULT create_surface(DDSURFACEDESC2 *d, LPDIRECTDRAWSURFACE7 *s)
{
    return IDirectDraw7_CreateSurface(g_dd, d, s, NULL);
}

static int setup_fullscreen(void)
{
    DDSURFACEDESC2 d;
    DDSCAPS2 caps;

    CHECK(10, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd,
              DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_FPUSETUP));
    CHECK(11, IDirectDraw7_SetDisplayMode(g_dd, g_w, g_h, 16, 0, 0));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
    d.dwBackBufferCount = 1;
    CHECK(12, create_surface(&d, &g_primary));
    ZeroMemory(&caps, sizeof caps);
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    CHECK(13, IDirectDrawSurface7_GetAttachedSurface(g_primary, &caps, &g_back));
    return 0;
}

static int setup_windowed(void)
{
    DDSURFACEDESC2 d;

    CHECK(20, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL | DDSCL_FPUSETUP));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    CHECK(21, create_surface(&d, &g_primary));
    CHECK(22, IDirectDraw7_CreateClipper(g_dd, 0, &g_clip, NULL));
    CHECK(23, IDirectDrawClipper_SetHWnd(g_clip, 0, g_hwnd));
    CHECK(24, IDirectDrawSurface7_SetClipper(g_primary, g_clip));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = g_w;
    d.dwHeight = g_h;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
    CHECK(25, create_surface(&d, &g_back));
    return 0;
}

static int fill_texture(LPDIRECTDRAWSURFACE7 t, int variant)
{
    DDSURFACEDESC2 d;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(40, IDirectDrawSurface7_Lock(t, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL));
    for (y = 0; y < TEXSZ; y++) {
        WORD *row = (WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (x = 0; x < TEXSZ; x++) {
            int check = ((x >> 5) ^ (y >> 5)) & 1;
            row[x] = variant ? pack(&g_texpf, check ? 255 : 40, x, 255 - y)
                             : pack(&g_texpf, x, y, check ? 255 : 60);
        }
    }
    IDirectDrawSurface7_Unlock(t, NULL);
    return 0;
}

static void build_geometry(void)
{
    DWORD i;
    float w = (float)g_w, h = (float)g_h;
    static const float qx[6] = { 0, 1, 0, 1, 1, 0 }, qy[6] = { 0, 0, 1, 0, 1, 1 };

    for (i = 0; i < 6; i++) {
        TLV *v = &g_quad[i];
        v->x = qx[i] * w;
        v->y = qy[i] * h;
        v->z = 0.5f;
        v->rhw = 1.0f;
        v->color = 0xFFC08040;
        v->spec = 0;
        v->u = qx[i] * 2.5f;
        v->v = qy[i] * 2.5f;
    }
    for (i = 0; i < NTRI; i++) {
        DWORD cx = (i * 53u) % (g_w - 12) + 1, cy = (i * 31u + (i / 13) * 7u) % (g_h - 12) + 1;
        DWORD col = 0xFF000000u | ((i * 2654435761u) >> 8);
        TLV *t = &g_tris[i * 3];
        float x = (float)cx, y = (float)cy, z = (float)(i % 100) / 100.0f;
        t[0].x = x;          t[0].y = y;          t[0].u = 0; t[0].v = 0;
        t[1].x = x + 10.0f;  t[1].y = y;          t[1].u = 1; t[1].v = 0;
        t[2].x = x;          t[2].y = y + 10.0f;  t[2].u = 0; t[2].v = 1;
        t[0].z = t[1].z = t[2].z = z;
        t[0].rhw = t[1].rhw = t[2].rhw = 1.0f;
        t[0].color = t[1].color = t[2].color = col;
        t[0].spec = t[1].spec = t[2].spec = 0;
    }
    for (i = 0; i < NTRI / 2; i++) {        /* czworokąty dla wersji indeksowanej */
        DWORD cx = (i * 97u) % (g_w - 12) + 1, cy = (i * 41u + (i / 7) * 5u) % (g_h - 12) + 1;
        DWORD col = 0xFF000000u | ((i * 2246822519u) >> 8);
        TLV *q = &g_qv[i * 4];
        float x = (float)cx, y = (float)cy, z = (float)(i % 100) / 100.0f;
        int k;
        for (k = 0; k < 4; k++) {
            q[k].x = x + (k & 1 ? 10.0f : 0.0f);
            q[k].y = y + (k & 2 ? 10.0f : 0.0f);
            q[k].z = z;
            q[k].rhw = 1.0f;
            q[k].color = col;
            q[k].spec = 0;
            q[k].u = (float)(k & 1);
            q[k].v = (float)(k >> 1);
        }
    }
    for (i = 0; i < BATCH / 2; i++) {
        WORD b = (WORD)(i * 4);
        g_qi[i * 6 + 0] = b;
        g_qi[i * 6 + 1] = b + 1;
        g_qi[i * 6 + 2] = b + 2;
        g_qi[i * 6 + 3] = b + 1;
        g_qi[i * 6 + 4] = b + 3;
        g_qi[i * 6 + 5] = b + 2;
    }
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    D3DVIEWPORT7 vp;
    D3DDEVICEDESC7 caps;
    D3DVERTEXBUFFERDESC vbd;
    int i;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "D3DBENCH";
    RegisterClassA(&wc);

    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    if (!g_windowed) {
        g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "D3DBENCH", "D3DBENCH", WS_POPUP | WS_VISIBLE,
                                 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                                 NULL, NULL, wc.hInstance, NULL);
        SetForegroundWindow(g_hwnd);
        pump();
        if (setup_fullscreen() < 0) {
            out("pelny ekran nie wyszedl (krok %d, hr %08lx): przechodze w tryb okna\r\n",
                g_step, (DWORD)g_hr);
            if (g_back)
                IDirectDrawSurface7_Release(g_back);
            if (g_primary)
                IDirectDrawSurface7_Release(g_primary);
            g_back = g_primary = NULL;
            IDirectDraw7_RestoreDisplayMode(g_dd);
            IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
            DestroyWindow(g_hwnd);
            g_windowed = 1;
        }
    }
    if (g_windowed) {
        RECT r = { 0, 0, (LONG)g_w, (LONG)g_h };
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION, FALSE);
        g_hwnd = CreateWindowExA(0, "D3DBENCH", "D3DBENCH", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE,
                                 0, 0, r.right - r.left, r.bottom - r.top,
                                 NULL, NULL, wc.hInstance, NULL);
        pump();
        if (setup_windowed() < 0)
            return -1;
    }

    CHECK(2, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(3, IDirect3D7_EnumZBufferFormats(g_d3d, &IID_IDirect3DHALDevice, zbuf_cb, NULL));
    if (!g_have_z) {
        g_step = 3;
        g_hr = E_FAIL;
        return -1;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = g_w;
    d.dwHeight = g_h;
    d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    d.ddpfPixelFormat = g_zpf;
    CHECK(4, create_surface(&d, &g_z));
    CHECK(5, IDirectDrawSurface7_AddAttachedSurface(g_back, g_z));
    /* Oryginalny HAL przy ContextCreate wybiera ustawienia dla programu po klasie okna
     * na pierwszym planie (docs/03), więc zapisujemy, czyje to okno. */
    SetForegroundWindow(g_hwnd);
    pump();
    {
        char cls[64];
        HWND fg = GetForegroundWindow();
        cls[0] = 0;
        if (fg)
            GetClassNameA(fg, cls, sizeof cls);
        out("pierwszy plan przy tworzeniu urzadzenia: %s (%s)\r\n", cls[0] ? cls : "-",
            fg == g_hwnd ? "nasze okno" : "inne okno");
    }
    CHECK(6, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));

    ZeroMemory(&caps, sizeof caps);
    CHECK(7, IDirect3DDevice7_GetCaps(g_dev, &caps));
    out("urzadzenie: HAL, DevCaps %08lx, tekstury do %lux%lu, rasteryzacja %08lx\r\n",
        caps.dwDevCaps, caps.dwMaxTextureWidth, caps.dwMaxTextureHeight,
        caps.dpcTriCaps.dwRasterCaps);

    vp.dwX = vp.dwY = 0;
    vp.dwWidth = g_w;
    vp.dwHeight = g_h;
    vp.dvMinZ = 0.0f;
    vp.dvMaxZ = 1.0f;
    CHECK(8, IDirect3DDevice7_SetViewport(g_dev, &vp));

    CHECK(30, IDirect3DDevice7_EnumTextureFormats(g_dev, tex_cb, NULL));
    if (!g_have_tex) {
        g_step = 30;
        g_hr = E_FAIL;
        return -1;
    }
    for (i = 0; i < 2; i++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        d.dwWidth = d.dwHeight = TEXSZ;
        d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
        d.ddpfPixelFormat = g_texpf;
        CHECK(31, create_surface(&d, &g_tex[i]));
        if (fill_texture(g_tex[i], i) < 0)
            return -1;
    }

    ZeroMemory(&vbd, sizeof vbd);
    vbd.dwSize = sizeof vbd;
    vbd.dwCaps = D3DVBCAPS_WRITEONLY;
    vbd.dwFVF = FVF_TLV;
    vbd.dwNumVertices = NTRI * 3;
    CHECK(32, IDirect3D7_CreateVertexBuffer(g_d3d, &vbd, &g_vb, 0));

    CHECK(33, IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_LIGHTING, FALSE));
    CHECK(34, IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE));
    CHECK(35, IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL));
    CHECK(36, IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_MAGFILTER, D3DTFG_LINEAR));
    CHECK(37, IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_MINFILTER, D3DTFN_LINEAR));

    build_geometry();
    out("tryb: %s %lux%lu, Z %lu bit, tekstury 16 bpp (G %04lx), Flip %s\r\n\r\n",
        g_windowed ? "okno" : "pelny ekran", g_w, g_h, g_zpf.dwZBufferBitDepth,
        g_texpf.dwGBitMask, g_vsync ? "z vsync" : "bez vsync");
    return 0;
}

static void cleanup(void)
{
    if (g_vb)
        IDirect3DVertexBuffer7_Release(g_vb);
    if (g_tex[1])
        IDirectDrawSurface7_Release(g_tex[1]);
    if (g_tex[0])
        IDirectDrawSurface7_Release(g_tex[0]);
    if (g_dev)
        IDirect3DDevice7_Release(g_dev);
    if (g_z)
        IDirectDrawSurface7_Release(g_z);
    if (g_d3d)
        IDirect3D7_Release(g_d3d);
    if (g_back)
        IDirectDrawSurface7_Release(g_back);    /* w pełnym ekranie: referencja z GetAttachedSurface */
    if (g_clip)
        IDirectDrawClipper_Release(g_clip);
    if (g_primary)
        IDirectDrawSurface7_Release(g_primary);
    if (g_dd) {
        if (!g_windowed) {
            IDirectDraw7_RestoreDisplayMode(g_dd);
            IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
        }
        IDirectDraw7_Release(g_dd);
    }
    if (g_hwnd)
        DestroyWindow(g_hwnd);
}

/* ---------- klatki ---------- */

static HRESULT present(void)
{
    if (g_windowed) {
        RECT r;
        POINT p = { 0, 0 };
        ClientToScreen(g_hwnd, &p);
        SetRect(&r, p.x, p.y, p.x + (int)g_w, p.y + (int)g_h);
        return IDirectDrawSurface7_Blt(g_primary, &r, g_back, NULL, DDBLT_WAIT, NULL);
    }
    return IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | (g_vsync ? 0 : DDFLIP_NOVSYNC));
}

/* Czeka na koniec pracy układu: Lock bufora rysowania. */
static HRESULT sync(void)
{
    DDSURFACEDESC2 d;
    HRESULT hr;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    hr = IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    if (SUCCEEDED(hr))
        IDirectDrawSurface7_Unlock(g_back, NULL);
    return hr;
}

/* W oknie: po ostatnim Blt na ekran i sync() obszar okna na ekranie musi być równy buforowi
 * rysowania. Zwraca liczbę różnych pikseli albo -1, gdy Lock się nie udał. */
static long screen_check(void)
{
    DDSURFACEDESC2 ds, db;
    RECT r;
    POINT p = { 0, 0 };
    DWORD x, y;
    long bad = 0;

    ClientToScreen(g_hwnd, &p);
    SetRect(&r, p.x, p.y, p.x + (int)g_w, p.y + (int)g_h);
    ZeroMemory(&ds, sizeof ds);
    ds.dwSize = sizeof ds;
    ZeroMemory(&db, sizeof db);
    db.dwSize = sizeof db;
    if (FAILED(IDirectDrawSurface7_Lock(g_back, NULL, &db, DDLOCK_WAIT | DDLOCK_READONLY, NULL)))
        return -1;
    if (FAILED(IDirectDrawSurface7_Lock(g_primary, &r, &ds, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) {
        IDirectDrawSurface7_Unlock(g_back, NULL);
        return -1;
    }
    for (y = 0; y < g_h; y++) {
        const WORD *a = (const WORD *)((BYTE *)ds.lpSurface + y * ds.lPitch);
        const WORD *b = (const WORD *)((BYTE *)db.lpSurface + y * db.lPitch);
        for (x = 0; x < g_w; x++)
            bad += a[x] != b[x];
    }
    IDirectDrawSurface7_Unlock(g_primary, &r);
    IDirectDrawSurface7_Unlock(g_back, NULL);
    return bad;
}

/* Zrzut bufora rysowania do BMP 16 bpp z maskami (BI_BITFIELDS). */
static void shot(int test)
{
    char path[64];
    DDSURFACEDESC2 d;
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    DWORD masks[3], y, w, stride = g_w * 2;
    HANDLE f;

    wsprintfA(path, "C:\\TRIDTEST\\D3D%d.BMP", test);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL)))
        return;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        ZeroMemory(&fh, sizeof fh);
        ZeroMemory(&ih, sizeof ih);
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof fh + sizeof ih + sizeof masks;
        fh.bfSize = fh.bfOffBits + stride * g_h;
        ih.biSize = sizeof ih;
        ih.biWidth = (LONG)g_w;
        ih.biHeight = (LONG)g_h;
        ih.biPlanes = 1;
        ih.biBitCount = 16;
        ih.biCompression = BI_BITFIELDS;
        ih.biSizeImage = stride * g_h;
        masks[0] = d.ddpfPixelFormat.dwRBitMask;
        masks[1] = d.ddpfPixelFormat.dwGBitMask;
        masks[2] = d.ddpfPixelFormat.dwBBitMask;
        WriteFile(f, &fh, sizeof fh, &w, NULL);
        WriteFile(f, &ih, sizeof ih, &w, NULL);
        WriteFile(f, masks, sizeof masks, &w, NULL);
        for (y = g_h; y-- > 0;)
            WriteFile(f, (BYTE *)d.lpSurface + y * d.lPitch, stride, &w, NULL);
        CloseHandle(f);
    }
    IDirectDrawSurface7_Unlock(g_back, NULL);
}

static int set_tex(LPDIRECTDRAWSURFACE7 t)
{
    CHECK(50, IDirect3DDevice7_SetTexture(g_dev, 0, t));
    CHECK(51, IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_COLOROP,
              t ? D3DTOP_MODULATE : D3DTOP_SELECTARG2));
    return 0;
}

static int draw_tris(const TLV *v, int test)
{
    int b;
    for (b = 0; b < NTRI / BATCH; b++)
        CHECK(test * 100 + 10, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_TLV,
                  (LPVOID)(v + b * BATCH * 3), BATCH * 3, D3DDP_WAIT));
    return 0;
}

static int f_clear(DWORD f) { (void)f; return 0; }

static int f_fill(DWORD f)
{
    int k;
    (void)f;
    for (k = 0; k < 8; k++)
        CHECK(210, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_TLV, g_quad, 6, D3DDP_WAIT));
    return 0;
}

static int f_tris(DWORD f) { (void)f; return draw_tris(g_tris, 4); }

static int f_itris(DWORD f)
{
    int b;
    (void)f;
    for (b = 0; b < NTRI / BATCH; b++)
        CHECK(510, IDirect3DDevice7_DrawIndexedPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_TLV,
                  (LPVOID)(g_qv + b * (BATCH / 2) * 4), (BATCH / 2) * 4, g_qi, BATCH * 3, D3DDP_WAIT));
    return 0;
}

static int f_vb(DWORD f)
{
    void *p;
    int b;
    (void)f;
    CHECK(610, IDirect3DVertexBuffer7_Lock(g_vb, DDLOCK_WAIT | DDLOCK_WRITEONLY | DDLOCK_DISCARDCONTENTS,
              &p, NULL));
    CopyMemory(p, g_tris, sizeof g_tris);
    CHECK(611, IDirect3DVertexBuffer7_Unlock(g_vb));
    for (b = 0; b < NTRI / BATCH; b++)
        CHECK(612, IDirect3DDevice7_DrawPrimitiveVB(g_dev, D3DPT_TRIANGLELIST, g_vb, b * BATCH * 3,
                  BATCH * 3, D3DDP_WAIT));
    return 0;
}

static int f_texlock(DWORD f)
{
    DDSURFACEDESC2 d;
    WORD *row;
    DWORD x;

    CHECK(710, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_TLV, g_quad, 6, D3DDP_WAIT));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(711, IDirectDrawSurface7_Lock(g_tex[0], NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL));
    row = (WORD *)((BYTE *)d.lpSurface + (f % TEXSZ) * d.lPitch);
    for (x = 0; x < TEXSZ; x++)
        row[x] = (WORD)(f * 0x0821u);
    IDirectDrawSurface7_Unlock(g_tex[0], NULL);
    return draw_tris(g_tris, 7);
}

static int f_state(DWORD f)
{
    int b;
    (void)f;
    for (b = 0; b < 500; b++) {
        if (set_tex(g_tex[b & 1]) < 0)
            return -1;
        CHECK(810, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_TLV,
                  (LPVOID)(g_tris + b * 6), 6, D3DDP_WAIT));
    }
    return 0;
}

typedef struct TEST {
    const char *name;
    int (*frame)(DWORD f);
    int tex;                                /* -1: bez tekstury, 0/1: g_tex[n] */
    int z;
    DWORD per_frame;                        /* piksele albo trójkąty na klatkę */
    int pixels;                             /* 1: per_frame to piksele */
} TEST;

static int run_test(int num, const TEST *t, DWORD frames)
{
    LONGLONG t0, t_shot = 0;
    DWORD f, tu, fps10, rate10;

    if (set_tex(t->tex < 0 ? NULL : g_tex[t->tex]) < 0)
        return -1;
    CHECK(num * 100 + 1, IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZENABLE,
              t->z ? D3DZB_TRUE : D3DZB_FALSE));
    CHECK(num * 100 + 2, IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZWRITEENABLE, t->z));
    mark((DWORD)num);
    t0 = now();
    for (f = 0; f < frames; f++) {
        CHECK(num * 100 + 3, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                  0xFF203040, 1.0f, 0));
        CHECK(num * 100 + 4, IDirect3DDevice7_BeginScene(g_dev));
        if (t->frame(f) < 0)
            return -1;
        CHECK(num * 100 + 5, IDirect3DDevice7_EndScene(g_dev));
        if (g_shots && f == frames - 1) {
            LONGLONG s0 = now();             /* zapis na dysk nie wlicza się do czasu testu */
            shot(num);
            t_shot = now() - s0;
        }
        CHECK(num * 100 + 6, present());
        pump();
    }
    CHECK(num * 100 + 7, sync());
    tu = us(now() - t0 - t_shot);
    if (!tu)
        tu = 1;
    fps10 = (DWORD)((unsigned long long)frames * 10000000 / tu);
    /* piksele: Mpix/s = piksele / µs; trójkąty: tys./s = trójkąty * 1000 / µs */
    rate10 = (DWORD)((unsigned long long)t->per_frame * frames * (t->pixels ? 10 : 10000) / tu);
    out("%d %-8s %5lu klatek %9lu us %6lu us/klatke %4lu.%01lu fps %6lu.%01lu %s\r\n",
        num, t->name, frames, tu, tu / frames, fps10 / 10, fps10 % 10, rate10 / 10, rate10 % 10,
        t->pixels ? "Mpix/s" : "tys. trojkatow/s");
    if (g_windowed && g_shots)
        out("  ekran = bufor rysowania: zle piksele %ld\r\n", screen_check());
    return 0;
}

static int run_all(DWORD mult)
{
    const DWORD px = g_w * g_h;
    const TEST tests[] = {
        { "clear", f_clear, -1, 1, px, 1 },
        { "fill", f_fill, -1, 0, 8 * px, 1 },
        { "filltex", f_fill, 0, 0, 8 * px, 1 },
        { "tris", f_tris, -1, 1, NTRI, 0 },
        { "itris", f_itris, -1, 1, NTRI, 0 },
        { "vb", f_vb, -1, 1, NTRI, 0 },
        { "texlock", f_texlock, 0, 1, NTRI + 2, 0 },
        { "state", f_state, 0, 1, 1000, 0 },
    };
    int i;

    for (i = 0; i < (int)(sizeof tests / sizeof tests[0]); i++)
        if (run_test(i + 1, &tests[i], 100 * mult) < 0)
            return -1;
    mark(0);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\D3DBENCH.TXT";
    DWORD mult = 1;
    int code = 0;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        for (; *a; a++) {
            if (*a == 'w')
                g_windowed = 1;
            else if (*a == 's')
                g_shots = 1;
            else if (*a == 'v')
                g_vsync = 1;
            else if (*a >= '1' && *a <= '9')
                mult = (DWORD)(*a - '0');
        }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("D3DBENCH, mnoznik %lu, QPF %lu, pierscien %s\r\n", mult, bench_qpf(),
        bench_ring() ? "tak" : "nie");
    if (init() < 0 || run_all(mult) < 0) {
        out("BLAD w kroku %d: hr = %08lx\r\n", g_step, (DWORD)g_hr);
        code = g_step ? g_step : 1;
    }
    cleanup();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
