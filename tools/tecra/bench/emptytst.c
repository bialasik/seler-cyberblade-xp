/*
 * EMPTYTST.EXE: czy trójkąty, które opuszcza opcja dropempty (hal/empty.c, docs/48), naprawdę niczego nie rysują, i czy obraz z
 * opcją jest ten sam.
 *
 *   EMPTYTST plik_wyników [opcje] [ziarno] [klatki]
 *
 * Opcje to jedno słowo z liter:
 *   u   układ (domyślnie): losowe trójkąty, które filtr uznał za puste, idą do układu (dropempty=0) na czarny ekran i czysty bufor
 *       Z. Po nich każdy piksel koloru i Z ma być nietknięty. Obok próba kontrolna: te same rodzaje trójkątów, których filtr nie
 *       uznał za puste, mają coś narysować;
 *   k   klatki: losowe listy indeksowane w losowych stanach, każda klatka cztery razy: bez opcji, z nią, bez niej i znowu z nią.
 *       Układ nie rysuje dwóch identycznych klatek nawet bez żadnej zmiany (docs/08, docs/48), więc liczy się to, czy z opcją różni
 *       się więcej pikseli niż przy powtórce bez niej;
 *   3   to samo w 32 bpp.
 * Opcję przełącza wpisem w HAL.INI, czytanym przy pierwszym kontekście D3D; na czas próby gate=0. Na końcu wpisy znikają, a plik
 * przywraca i tak skrypt z Maca. Kod wyjścia: 0 = dobrze, 1 = różnice, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>
#include "../../../hal/empty.h"

#define W 640
#define H 480
#define NTRI 1000
#define INI "C:\\TRIDTEST\\HAL.INI"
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
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_z, g_tex;
static DDPIXELFORMAT g_zpf;
static DWORD g_rnd = 1;
static TLV g_v[NTRI * 3];
static WORD g_empty[NTRI * 3], g_kept[NTRI * 3];

static DWORD rnd(DWORD n)
{
    g_rnd = g_rnd * 1103515245u + 12345u;
    return (g_rnd >> 12) % n;
}

static float frnd(float a, float b)
{
    return a + (b - a) * (float)(LONG)rnd(1 << 20) / 1048576.0f;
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

static void ini(const char *key, const char *v)
{
    WritePrivateProfileStringA("new", key, v, INI);
    WritePrivateProfileStringA(NULL, NULL, NULL, INI);
}

static HRESULT CALLBACK z_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if ((DWORD)g_bpp == pf->dwZBufferBitDepth || !g_zpf.dwSize)
        g_zpf = *pf;
    return D3DENUMRET_OK;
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
    wc.lpszClassName = "EMPTYTST";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "EMPTYTST", "EMPTYTST", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(g_hwnd);
    pump();
    CHECK(10, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(11, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN));
    CHECK(12, IDirectDraw7_SetDisplayMode(g_dd, W, H, (DWORD)g_bpp, 0, 0));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
    d.dwBackBufferCount = 1;
    CHECK(13, IDirectDraw7_CreateSurface(g_dd, &d, &g_primary, NULL));
    ZeroMemory(&caps, sizeof caps);
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    CHECK(14, IDirectDrawSurface7_GetAttachedSurface(g_primary, &caps, &g_back));
    CHECK(15, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(16, IDirect3D7_EnumZBufferFormats(g_d3d, &IID_IDirect3DHALDevice, z_cb, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    d.ddpfPixelFormat = g_zpf;
    CHECK(17, IDirectDraw7_CreateSurface(g_dd, &d, &g_z, NULL));
    CHECK(18, IDirectDrawSurface7_AddAttachedSurface(g_back, g_z));
    return 0;
}

static int device(const char *drop)
{
    D3DVIEWPORT7 vp = { 0, 0, W, H, 0.0f, 1.0f };

    ini("dropempty", drop);
    CHECK(20, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    CHECK(21, IDirect3DDevice7_SetViewport(g_dev, &vp));
    RS(LIGHTING, FALSE);
    RS(CLIPPING, FALSE);
    RS(CULLMODE, D3DCULL_NONE);
    RS(DITHERENABLE, FALSE);
    return 0;
}

static void drop_device(void)
{
    if (!g_dev)
        return;
    IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
    IDirect3DDevice7_Release(g_dev);
    g_dev = NULL;
}

static int texture(void)
{
    DDSURFACEDESC2 d;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = 64;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    d.ddpfPixelFormat.dwSize = sizeof d.ddpfPixelFormat;
    d.ddpfPixelFormat.dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
    d.ddpfPixelFormat.dwRGBBitCount = 16;
    d.ddpfPixelFormat.dwRBitMask = 0xF00;
    d.ddpfPixelFormat.dwGBitMask = 0xF0;
    d.ddpfPixelFormat.dwBBitMask = 0xF;
    d.ddpfPixelFormat.dwRGBAlphaBitMask = 0xF000;
    CHECK(30, IDirectDraw7_CreateSurface(g_dd, &d, &g_tex, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(31, IDirectDrawSurface7_Lock(g_tex, NULL, &d, DDLOCK_WAIT, NULL));
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++)
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = (WORD)(0xF111 | rnd(65536));
    IDirectDrawSurface7_Unlock(g_tex, NULL);
    return 0;
}

/* Współrzędna w przedziale między pikselami n i n+1 albo za krawędzią ekranu, często tuż przy granicy marginesu 1/128. */
static float inside(int n, DWORD end)
{
    if (n < 0)
        return rnd(3) ? frnd(-2047, -0.0079f) : frnd(-1.2f, -0.0078126f);
    if ((DWORD)n >= end)
        return rnd(3) ? frnd((float)end, 2046) : (float)end + (rnd(2) ? 0 : frnd(0, 1));
    switch (rnd(4)) {
    case 0:  return (float)n + frnd(0.0078126f, 0.0082f);
    case 1:  return (float)(n + 1) - frnd(0.0078126f, 0.0082f);
    default: return (float)n + frnd(0.008f, 0.992f);
    }
}

/* Trójkąt pusty w jednej osi, a w drugiej dowolny: piksel, kilka albo cały ekran i dalej. Co ósmy jest zepsuty jednym wierzchołkiem
 * przesuniętym o najwyżej 0,03 piksela, więc filtr powinien go zwykle zostawić. */
static void triangle(TLV *v)
{
    int axis = (int)rnd(2), i;
    DWORD end = axis ? H : W, other = axis ? W : H, k = rnd(8);
    int n = k == 0 ? -1 : k == 1 ? (int)end : k == 2 ? (int)rnd(3) : k == 3 ? (int)end - 1 - (int)rnd(3) : (int)rnd(end);
    float lo = 0, hi = (float)other;

    switch (rnd(4)) {
    case 0: lo = frnd(0, (float)other), hi = lo + 2; break;
    case 1: lo = frnd(-50, (float)other), hi = lo + 60; break;
    case 2: lo = -2000, hi = 2040; break;
    }
    for (i = 0; i < 3; i++) {
        float a = inside(n, end), b = frnd(lo, hi);
        if (!rnd(6))
            b = (float)(LONG)b;             /* dokładnie na środku piksela w drugiej osi */
        v[i].x = axis ? b : a;
        v[i].y = axis ? a : b;
        v[i].z = frnd(0.05f, 0.9f);
        v[i].rhw = frnd(0.1f, 1);
        v[i].color = 0xFF808080u | rnd(1 << 24);
        v[i].spec = 0xFF000000u | rnd(1 << 24);
        v[i].u = frnd(-3, 3);
        v[i].v = frnd(-3, 3);
    }
    if (!rnd(8)) {
        float *f = rnd(2) ? &v[0].x : &v[0].y;
        *f += frnd(-0.03f, 0.03f);
    }
}

/* Rozdziela trójkąty g_v według filtra HAL-a: g_empty i g_kept. Zwraca liczbę pustych. */
static DWORD split(void)
{
    static BYTE cmd[6 + NTRI * 6 + 8], to[6 + NTRI * 6 + 8];
    static DP2WALK w;
    DP2IN in = { cmd, 6 + NTRI * 6, (BYTE *)g_v, NTRI * 3, sizeof(TLV), NULL, NULL };
    EMPTYIN e = { W, H, 1 };
    EMPTYOUT o;
    DWORD i, j = 0, left, ne = 0, nk = 0, k;
    const WORD *idx;

    *(DWORD *)cmd = 26 | NTRI << 16;        /* INDEXEDTRIANGLELIST2 */
    *(WORD *)(cmd + 4) = 0;
    for (i = 0; i < NTRI * 3; i++)
        ((WORD *)(cmd + 6))[i] = (WORD)i;
    dp2_walk(cmd, in.len, in.stride, &w);
    if (empty_drop(&in, &e, &w, to, sizeof to, &o) != DP2_CHANGED)
        o.cmd = cmd, o.len = in.len;
    idx = (const WORD *)(o.cmd + 6);
    left = o.len ? (o.len - 6) / 6 : 0;
    for (i = 0; i < NTRI; i++) {
        int kept = j < left && idx[j * 3] == i * 3;
        WORD *q = kept ? g_kept + nk : g_empty + ne;
        for (k = 0; k < 3; k++)
            q[k] = (WORD)(i * 3 + k);
        j += (DWORD)kept;
        *(kept ? &nk : &ne) += 3;
    }
    return ne / 3;
}

static int clear(DWORD color)
{
    CHECK(40, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, color, 1.0f, 0));
    CHECK(41, IDirect3DDevice7_BeginScene(g_dev));
    return 0;
}

static int list(const WORD *idx, DWORD tris)
{
    if (tris)
        CHECK(42, IDirect3DDevice7_DrawIndexedPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF, g_v, NTRI * 3, (WORD *)idx, tris * 3, 0));
    return 0;
}

/* Piksele, które nie są takie jak lewy górny róg czystej powierzchni (value). */
static int touched(LPDIRECTDRAWSURFACE7 s, DWORD *value, int learn, DWORD *n)
{
    DDSURFACEDESC2 d;
    DWORD x, y, p, bytes;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(43, IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    bytes = (s == g_z ? g_zpf.dwZBufferBitDepth : (DWORD)g_bpp) / 8;
    for (y = 0, *n = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            const BYTE *q = (const BYTE *)d.lpSurface + y * d.lPitch + x * bytes;
            p = bytes == 2 ? *(const WORD *)q : *(const DWORD *)q;
            if (learn && !x && !y)
                *value = p;
            *n += p != *value;
        }
    IDirectDrawSurface7_Unlock(s, NULL);
    return 0;
}

/* Stan rysowania k; w każdym układ zapisuje kolor i Z wszędzie, gdzie coś zakryje. */
static const char *const k_state[] = { "kolor", "cieniowanie", "tekstura", "mieszanie ONE ONE", "tekstura i test alfa", "test Z" };
#define NSTATE 6

static void state(int k)
{
    RS(ZENABLE, TRUE);
    RS(ZWRITEENABLE, TRUE);
    RS(ZFUNC, k == 5 ? D3DCMP_LESSEQUAL : D3DCMP_ALWAYS);
    RS(SHADEMODE, k ? D3DSHADE_GOURAUD : D3DSHADE_FLAT);
    RS(ALPHABLENDENABLE, k == 3);
    RS(SRCBLEND, D3DBLEND_ONE);
    RS(DESTBLEND, D3DBLEND_ONE);
    RS(ALPHATESTENABLE, k == 4);
    RS(ALPHAREF, 0x80);
    RS(ALPHAFUNC, D3DCMP_GREATEREQUAL);
    IDirect3DDevice7_SetTexture(g_dev, 0, k == 2 || k == 4 ? g_tex : NULL);
    TS(0, COLOROP, k == 2 || k == 4 ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2);
    TS(0, COLORARG1, D3DTA_TEXTURE);
    TS(0, COLORARG2, D3DTA_DIFFUSE);
    TS(0, ALPHAOP, k == 2 || k == 4 ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2);
    TS(0, ALPHAARG1, D3DTA_TEXTURE);
    TS(0, ALPHAARG2, D3DTA_DIFFUSE);
}

static int chip(DWORD rounds)
{
    DWORD cv = 0, zv = 0, n, i, t, bad = 0;
    int s, pass;

    if (device("0") < 0)
        return -1;
    if (clear(0) < 0)
        return -1;
    CHECK(50, IDirect3DDevice7_EndScene(g_dev));
    if (touched(g_back, &cv, 1, &n) < 0 || n || touched(g_z, &zv, 1, &t) < 0 || t) {
        out("czysty ekran nie jest jednolity: %lu %lu\r\n", n, t);
        g_step = 51;
        return -1;
    }
    for (pass = 0; pass < 2; pass++)
        for (s = 0; s < NSTATE; s++) {
            DWORD drawn = 0, c = 0, z = 0;
            state(s);
            for (t = 0; t < rounds; t++) {
                if (!pass || !t)            /* kontrola: osobny ekran z jednej serii */
                    if ((!t && clear(0) < 0))
                        return -1;
                for (i = 0; i < NTRI; i++)
                    triangle(g_v + i * 3);
                n = split();
                if (list(pass ? g_kept : g_empty, pass ? NTRI - n : n) < 0)
                    return -1;
                drawn += pass ? NTRI - n : n;
                if (pass)
                    break;
            }
            CHECK(52, IDirect3DDevice7_EndScene(g_dev));
            if (touched(g_back, &cv, 0, &c) < 0 || touched(g_z, &zv, 0, &z) < 0)
                return -1;
            out("%s, %-22s trojkatow %7lu, narysowane piksele %lu, zmienione Z %lu\r\n", pass ? "kontrola" : "puste   ", k_state[s], drawn, c, z);
            bad += !pass && (c || z);
            if (pass && !c)
                out("  kontrola nic nie narysowala: proba nic nie mowi\r\n"), bad++;
            CHECK(53, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
            pump();
        }
    drop_device();
    return bad != 0;
}

/* Klatka: siatki małych trójkątów, trójkąty puste, zwykłe i poza ekranem, wymieszane w listach. */
static int frame(DWORD seed, int blend)
{
    static WORD idx[NTRI * 3];
    DWORD part, i, k;

    g_rnd = seed * 2654435761u;
    state(1);
    if (clear(rnd(1 << 24)) < 0)
        return -1;
    for (part = 0; part < 6; part++) {
        k = rnd(NSTATE);
        state(blend || k != 3 ? (int)k : 0);
        if (blend && rnd(2)) {
            RS(ALPHABLENDENABLE, TRUE);
            RS(SRCBLEND, D3DBLEND_SRCALPHA);
            RS(DESTBLEND, D3DBLEND_INVSRCALPHA);
            RS(ZWRITEENABLE, FALSE);
        }
        RS(CULLMODE, 1 + rnd(3));
        for (i = 0; i < NTRI * 3; i++)
            idx[i] = (WORD)i;
        for (i = 0; i < NTRI; i++) {
            TLV *v = g_v + i * 3;
            triangle(v);
            if (rnd(2)) {                   /* zwykły, mały albo większy, czasem częściowo poza ekranem */
                float x = frnd(-20, W + 20), y = frnd(-20, H + 20), s = rnd(4) ? 3 : 40;
                for (k = 0; k < 3; k++)
                    v[k].x = x + frnd(-s, s), v[k].y = y + frnd(-s, s);
            }
            if (blend)
                for (k = 0; k < 3; k++)
                    v[k].color = (v[k].color & 0xFFFFFF) | rnd(256) << 24;
            if (i && !rnd(3))               /* wspólna krawędź z poprzednim */
                idx[i * 3] = idx[i * 3 - 1], idx[i * 3 + 1] = idx[i * 3 - 2];
        }
        if (list(idx, NTRI) < 0)
            return -1;
    }
    CHECK(60, IDirect3DDevice7_EndScene(g_dev));
    return 0;
}

static int keep(LPDIRECTDRAWSURFACE7 s, DWORD bytes, BYTE *to)
{
    DDSURFACEDESC2 d;
    DWORD y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(61, IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    for (y = 0; y < H; y++)
        CopyMemory(to + y * W * bytes, (BYTE *)d.lpSurface + y * d.lPitch, W * bytes);
    IDirectDrawSurface7_Unlock(s, NULL);
    return 0;
}

static DWORD differ(const BYTE *a, const BYTE *b, DWORD bytes)
{
    DWORD i, n = 0;

    for (i = 0; i < W * H; i++)
        n += bytes == 2 ? ((const WORD *)a)[i] != ((const WORD *)b)[i] : ((const DWORD *)a)[i] != ((const DWORD *)b)[i];
    return n;
}

/* Ile pikseli jest innych niż pierwszy, czyli prawie zawsze innych niż tło. */
static DWORD painted(const BYTE *a, DWORD bytes)
{
    DWORD i, n = 0;

    for (i = 1; i < W * H; i++)
        n += bytes == 2 ? ((const WORD *)a)[i] != ((const WORD *)a)[0] : ((const DWORD *)a)[i] != ((const DWORD *)a)[0];
    return n;
}

static int images(DWORD seed, DWORD frames)
{
    static const char *const names[4] = { "bez opcji", "z opcja", "bez opcji, powtorka", "z opcja, powtorka" };
    DWORD cb = (DWORD)g_bpp / 8, zb = g_zpf.dwZBufferBitDepth / 8, size = W * H * (cb + zb), f;
    BYTE *first = VirtualAlloc(NULL, size * frames, MEM_COMMIT, PAGE_READWRITE), *t = VirtualAlloc(NULL, size, MEM_COMMIT, PAGE_READWRITE);
    DWORD all[4] = { 0, 0, 0, 0 }, drawn = 0;
    int pass;

    if (!first || !t) {
        g_step = 62;
        return -1;
    }
    for (pass = 0; pass < 4; pass++) {
        DWORD px[2] = { 0, 0 }, z[2] = { 0, 0 };
        if (device(pass & 1 ? "1" : "0") < 0)
            return -1;
        mark((DWORD)pass + 1);
        for (f = 0; f < frames; f++) {
            int blend = (int)(f & 1);
            BYTE *to = pass ? t : first + f * size;
            if (frame(seed * 1000 + f, blend) < 0 || keep(g_back, cb, to) < 0 || keep(g_z, zb, to + W * H * cb) < 0)
                return -1;
            if (!pass)
                drawn += painted(to, cb) / frames;
            if (pass) {
                px[blend] += differ(first + f * size, t, cb);
                z[blend] += differ(first + f * size + W * H * cb, t + W * H * cb, zb);
            }
            CHECK(63, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
            pump();
        }
        drop_device();
        if (!pass)
            out("w klatce narysowanych jest srednio %lu z %lu pikseli\r\n", drawn, (DWORD)(W * H));
        if (pass) {
            out("%-20s wobec pierwszego: bez mieszania %lu pikseli i %lu Z, z mieszaniem %lu i %lu (klatek %lu)\r\n", names[pass],
                px[0], z[0], px[1], z[1], frames);
            all[pass] = px[0] + z[0] + px[1] + z[1];
        }
    }
    return all[1] > all[2] * 2 + 100 || all[3] > all[2] * 2 + 100;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *opt = next_arg(&p), *q = next_arg(&p), *fr = next_arg(&p);
    DWORD seed = 0, frames = 0;
    int r, u = !opt, k = 0;

    for (; opt && *opt; opt++) {
        u |= *opt == 'u';
        k |= *opt == 'k';
        if (*opt == '3')
            g_bpp = 32;
    }
    for (; q && *q >= '0' && *q <= '9'; q++)
        seed = seed * 10 + (DWORD)(*q - '0');
    for (; fr && *fr >= '0' && *fr <= '9'; fr++)
        frames = frames * 10 + (DWORD)(*fr - '0');
    if (bench_open(res ? res : "C:\\TRIDTEST\\EMPTYTST.TXT"))
        ExitProcess(99);
    seed = seed ? seed : 1;
    g_rnd = seed * 2654435761u;
    ini("gate", "0");
    r = init();
    if (!r)
        r = texture();
    out("EMPTYTST %dx%dx%d, Z %lu, ziarno %lu\r\n", W, H, g_bpp, g_zpf.dwZBufferBitDepth, seed);
    if (!r && u)
        r = chip(40);
    if (r >= 0 && k) {
        int i = images(seed, frames ? frames : 12);
        r = i < 0 ? i : r | i;
    }
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    drop_device();
    ini("dropempty", NULL);
    ini("gate", NULL);
    if (g_dd) {
        IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    out("koniec, kod %d\r\n", r < 0 ? g_step : r);
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : (UINT)r);
}
