/*
 * BLTLAG.EXE: o ile spóźnia się obraz w grze, która pokazuje klatki przez Blt na ekran (opcja maxq HAL-a, docs/46 etap 5).
 *
 *   BLTLAG [plik_wyników] [klatki] [opcje] [ziarno] [przypadek 1-9, 0 = wszystkie]
 *
 * Wyniki domyślnie w C:\TRIDTEST\BLTLAG.TXT. 640x480x16, pełny ekran, tylny bufor poza łańcuchem Flip. Klatka to kilka scen: warstwy
 * z mieszaniem na cały ekran (praca układu) przeplatane pustą pętlą (praca procesora), na końcu znacznik w rogu w kolorze zależnym od numeru
 * klatki i Blt na ekran. Przez cały czas program odczytuje ten róg wprost z pamięci ekranu, bez Lock, i notuje, kiedy pojawił się
 * znacznik każdej klatki. Opóźnienie liczy się od początku klatki (wtedy gra czyta mysz) do znacznika na ekranie. Opcje:
 *   j   praca procesora losowa, od zera do dwa razy tyle (czy krótsza kolejka kosztuje płynność);
 *   c   Blt przez Clipper, jak w starszych grach.
 * Kod wyjścia: 0 albo numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define W 640
#define H 480
#define SCENES 12
#define MAXF 400
#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)
#define RS(id, v) IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_##id, v)

typedef struct TLV { float x, y, z, rhw; DWORD color, spec; float u, v; } TLV;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_step, g_jitter, g_clip;
static HRESULT g_hr;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back;
static volatile WORD *g_screen;             /* piksel znacznika w pamięci ekranu */
static DWORD g_rnd;
static LONGLONG g_t0[MAXF], g_t1[MAXF], g_seen[MAXF];   /* początek klatki, powrót z Blt, znacznik na ekranie */
static int g_frame, g_shown;                /* bieżąca klatka i ostatnia zauważona */

static DWORD rnd(DWORD n)
{
    g_rnd = g_rnd * 1103515245u + 12345u;
    return (g_rnd >> 12) % n;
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

static DWORD color(int f)
{
    f = f % 7 + 1;                          /* bez czarnego */
    return (f & 1 ? 0xFF0000u : 0) | (f & 2 ? 0xFF00u : 0) | (f & 4 ? 0xFFu : 0);
}

/* Który znacznik jest na ekranie? Kolory powtarzają się co 7 klatek, a w kolejce mieści się mniej. */
static void look(void)
{
    WORD p = *g_screen;
    int f, k = (p & 0x8000 ? 1 : 0) | (p & 0x0400 ? 2 : 0) | (p & 0x0010 ? 4 : 0);

    if (p != ((k & 1 ? 0xF800 : 0) | (k & 2 ? 0x07E0 : 0) | (k & 4 ? 0x001F : 0)))
        return;                             /* resztki poprzedniego obrazu */
    for (f = g_shown + 1; f <= g_frame && f <= g_shown + 6; f++)
        if (f % 7 + 1 == k) {
            LONGLONG t = now();
            while (g_shown < f)
                g_seen[++g_shown] = t;
            return;
        }
}

static void work(DWORD usec)
{
    LONGLONG t = now();
    do
        look();
    while (us(now() - t) < usec);
}

static int quad(float w, float h, DWORD c)
{
    TLV v[4];
    int i;

    for (i = 0; i < 4; i++) {
        v[i].x = i & 1 ? w : 0;
        v[i].y = i & 2 ? h : 0;
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = c;
        v[i].spec = 0;
        v[i].u = v[i].v = 0;
    }
    CHECK(40, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF, v, 4, 0));
    return 0;
}

static int frame(int f, int layers, DWORD cpu)
{
    int s, l = 0;

    g_frame = f;
    g_t0[f] = now();
    if (g_jitter)
        cpu = rnd(2 * cpu + 1);
    for (s = 0; s < SCENES; s++) {
        CHECK(50, IDirect3DDevice7_BeginScene(g_dev));
        RS(ALPHABLENDENABLE, TRUE);
        for (; l < layers * (s + 1) / SCENES; l++)
            if (quad(W, H, 0x40000000u | rnd(1 << 24)) < 0)
                return -1;
        RS(ALPHABLENDENABLE, FALSE);
        if (quad(s == SCENES - 1 ? 32.0f : 4.0f, 32, 0xFF000000u | color(f)) < 0)
            return -1;
        CHECK(51, IDirect3DDevice7_EndScene(g_dev));
        work(cpu / SCENES);
    }
    CHECK(52, IDirectDrawSurface7_Blt(g_primary, NULL, g_back, NULL, DDBLT_WAIT, NULL));
    g_t1[f] = now();
    look();
    return 0;
}

static int run(int layers, DWORD cpu, int frames)
{
    LONGLONG lag = 0, after = 0, t;
    DWORD worst = 0, n = 0, l;
    int f;

    pump();
    g_shown = -1;
    for (f = 0; f < frames; f++)
        if (frame(f, layers, cpu) < 0)
            return -1;
    for (t = now(); g_shown < frames - 1 && us(now() - t) < 300000; )
        look();                             /* ostatnie Blt może czekać na następną klatkę */
    for (f = 8; f <= g_shown && f < frames - 1; f++, n++) {
        l = us(g_seen[f] - g_t0[f]);
        lag += l;
        after += us(g_seen[f] > g_t1[f] ? g_seen[f] - g_t1[f] : 0);
        worst = l > worst ? l : worst;
    }
    t = g_t1[frames - 1] - g_t1[8];
    if (!n) {
        g_step = 60;
        return -1;
    }
    l = us(t) / (DWORD)(frames - 9);
    lag /= n;
    after /= n;
    out("warstw %2d, procesor %2lu ms: klatka %5lu us; do obrazu od poczatku klatki %6lu us (%lu.%lu klatki, najwiecej %6lu), od Blt %6lu us\r\n",
        layers, cpu / 1000, l, (DWORD)lag, (DWORD)lag / l, (DWORD)lag * 10 / l % 10, worst, (DWORD)after);
    return 0;
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    D3DVIEWPORT7 vp = { 0, 0, W, H, 0.0f, 1.0f };
    LPDIRECTDRAWCLIPPER clip;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "BLTLAG";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "BLTLAG", "BLTLAG", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(g_hwnd);
    pump();
    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_FPUSETUP));
    CHECK(3, IDirectDraw7_SetDisplayMode(g_dd, W, H, 16, 0, 0));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    CHECK(4, IDirectDraw7_CreateSurface(g_dd, &d, &g_primary, NULL));
    if (g_clip) {
        CHECK(5, IDirectDraw7_CreateClipper(g_dd, 0, &clip, NULL));
        CHECK(6, IDirectDrawClipper_SetHWnd(clip, 0, g_hwnd));
        CHECK(7, IDirectDrawSurface7_SetClipper(g_primary, clip));
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
    CHECK(8, IDirectDraw7_CreateSurface(g_dd, &d, &g_back, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(9, IDirectDrawSurface7_Lock(g_primary, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    g_screen = (volatile WORD *)((BYTE *)d.lpSurface + 16 * d.lPitch) + 24;     /* adres zostaje ważny po Unlock */
    IDirectDrawSurface7_Unlock(g_primary, NULL);
    if (d.ddpfPixelFormat.dwGBitMask != 0x7E0) {
        g_step = 10;
        return -1;
    }
    CHECK(11, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(12, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    CHECK(13, IDirect3DDevice7_SetViewport(g_dev, &vp));
    RS(CULLMODE, D3DCULL_NONE);
    RS(LIGHTING, FALSE);
    RS(ZENABLE, FALSE);
    RS(DITHERENABLE, FALSE);
    RS(SRCBLEND, D3DBLEND_SRCALPHA);
    RS(DESTBLEND, D3DBLEND_INVSRCALPHA);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
    IDirect3DDevice7_SetTextureStageState(g_dev, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
    return 0;
}

void WinMainCRTStartup(void)
{
    static const int layers[3] = { 1, 6, 14 };
    static const DWORD cpu[3] = { 3000, 12000, 25000 };
    char *p = bench_args(), *a;
    const char *path = "C:\\TRIDTEST\\BLTLAG.TXT";
    int n, frames = 60, only = 0, r, i, k;

    g_rnd = 1;
    for (n = 0; (a = next_arg(&p)) != NULL; n++) {
        if (n == 0) {
            path = a;
        } else if (n == 1 || n >= 3) {
            DWORD v = 0;
            while (*a >= '0' && *a <= '9')
                v = v * 10 + (DWORD)(*a++ - '0');
            if (n == 1)
                frames = v < 20 ? 20 : v > MAXF ? MAXF : (int)v;
            else if (n == 3)
                g_rnd = v;
            else
                only = (int)v;
        } else {
            for (; *a; a++) {
                g_jitter |= *a == 'j';
                g_clip |= *a == 'c';
            }
        }
    }
    if (bench_open(path))
        ExitProcess(99);
    out("BLTLAG: klatek %lu%s%s\r\n", (DWORD)frames, g_jitter ? ", procesor losowo" : "", g_clip ? ", Clipper" : "");
    r = init();
    for (i = 0; !r && i < 3; i++)
        for (k = 0; !r && k < 3; k++)
            r = only && only != i * 3 + k + 1 ? 0 : run(layers[i], cpu[k], frames);
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    if (g_dev)
        IDirect3DDevice7_Release(g_dev);
    if (g_dd) {
        IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    DestroyWindow(g_hwnd);
    out("koniec\r\n");
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : 0);
}
