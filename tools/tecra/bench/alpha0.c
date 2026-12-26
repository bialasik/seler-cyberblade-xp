/*
 * ALPHA0.EXE: czy dołożony test alfa > 0 (opcja alphazero HAL-a, docs/46 etap 3) zostawia ten sam obraz i ten sam bufor Z.
 *
 *   ALPHA0 [plik_wyników] [klatki] [opcje] [ziarno]
 *
 * Wyniki domyślnie w C:\TRIDTEST\ALPHA0.TXT. Opcje to jedno słowo z liter:
 *   c   losowe klatki (domyślnie): w obszarze 320x256 prostokąty z losowym mieszaniem, testem alfa, Z, teksturami, mgłą i
 *       drugą teksturą. Każda klatka jest rysowana trzy razy: bez opcji, z opcją i jeszcze raz bez niej. Trzeci raz mówi, ile
 *       pikseli różni się bez powodu;
 *   s   to samo z buforem Z24S8 i szablonem (z16=0 w HAL.INI na czas próby);
 *   t   czas klatki 640x480x16 bez opcji i z opcją dla tekstur przezroczystych w całości, w połowie i wcale.
 *
 * Opcję przełącza wpisem alphazero w HAL.INI: HAL czyta go przy pierwszym kontekście D3D, więc wystarcza utworzyć urządzenie od
 * nowa. Na czas próby wpisuje też gate=0 (bez usypiania). Na końcu wpisy znikają; plik przywraca i tak skrypt z Maca.
 * Kod wyjścia: 0 = bez różnic, 1 = różnice, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define W 640
#define H 480
#define AW 320
#define AH 256
#define NT 12
#define INI "C:\\TRIDTEST\\HAL.INI"
#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)
#define RS(id, v) IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_##id, v)
#define TS(n, id, v) IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_##id, v)

typedef struct TLV { float x, y, z, rhw; DWORD color, spec; float u, v; } TLV;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_stencil, g_step;
static HRESULT g_hr;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_z, g_tex[NT];
static DDPIXELFORMAT g_pf[3], g_zpf;        /* 565, 1555, 4444 */
static int g_have;
static DWORD g_rnd, g_seed = 1;
static WORD *g_keep;                        /* klatki pierwszego rysowania: kolor i Z */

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

static void ini(const char *key, const char *v)
{
    WritePrivateProfileStringA("new", key, v, INI);
    WritePrivateProfileStringA(NULL, NULL, NULL, INI);
}

static HRESULT CALLBACK tex_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    int i = -1;

    (void)ctx;
    if ((pf->dwFlags & DDPF_RGB) && pf->dwRGBBitCount == 16) {
        if (!(pf->dwFlags & DDPF_ALPHAPIXELS))
            i = pf->dwGBitMask == 0x7E0 ? 0 : -1;
        else
            i = pf->dwRGBAlphaBitMask == 0x8000 ? 1 : pf->dwRGBAlphaBitMask == 0xF000 ? 2 : -1;
    }
    if (i >= 0) {
        g_pf[i] = *pf;
        g_have |= 1 << i;
    }
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK z_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if (g_stencil ? (pf->dwFlags & DDPF_STENCILBUFFER) != 0 : pf->dwZBufferBitDepth == 16 && !(pf->dwFlags & DDPF_STENCILBUFFER))
        g_zpf = *pf;
    return D3DENUMRET_OK;
}

/* Tekstura z bloków 8x8: alfa 0, pełna albo pośrednia. zero: 0..8 ósmych bloków przezroczystych, -1 losowo. */
static int texture(int t, int fmt, DWORD size, int zero)
{
    DDSURFACEDESC2 d;
    DWORD x, y;
    WORD c[1024];

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = size;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    d.ddpfPixelFormat = g_pf[fmt];
    CHECK(20, IDirectDraw7_CreateSurface(g_dd, &d, &g_tex[t], NULL));
    for (x = 0; x < 1024; x++) {
        DWORD a = zero < 0 ? rnd(3) : (int)(x & 7) < zero ? 0 : 2;
        c[x] = (WORD)rnd(65536);
        if (fmt == 1)
            c[x] = (WORD)((c[x] & 0x7FFF) | (a ? 0x8000 : 0));
        if (fmt == 2)
            c[x] = (WORD)((c[x] & 0x0FFF) | (a == 2 ? 0xF000 : a ? rnd(16) << 12 : 0));
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(21, IDirectDrawSurface7_Lock(g_tex[t], NULL, &d, DDLOCK_WAIT, NULL));
    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++)
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = c[(y / 8 * 8 + x / 8) & 1023];
    IDirectDrawSurface7_Unlock(g_tex[t], NULL);
    return 0;
}

static int device(void)
{
    D3DVIEWPORT7 vp = { 0, 0, W, H, 0.0f, 1.0f };
    int i;

    CHECK(30, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    CHECK(31, IDirect3DDevice7_SetViewport(g_dev, &vp));
    RS(CULLMODE, D3DCULL_NONE);
    RS(LIGHTING, FALSE);
    for (i = 0; i < 2; i++) {
        TS(i, COLORARG1, D3DTA_TEXTURE);
        TS(i, COLORARG2, i ? D3DTA_CURRENT : D3DTA_DIFFUSE);
        TS(i, ALPHAARG1, D3DTA_TEXTURE);
        TS(i, ALPHAARG2, i ? D3DTA_CURRENT : D3DTA_DIFFUSE);
        TS(i, TEXCOORDINDEX, 0);
    }
    TS(0, COLOROP, D3DTOP_MODULATE);
    TS(0, ALPHAOP, D3DTOP_MODULATE);
    TS(1, COLOROP, D3DTOP_DISABLE);
    TS(1, ALPHAOP, D3DTOP_DISABLE);
    return 0;
}

static void drop_device(void)
{
    if (!g_dev)
        return;
    IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
    IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
    IDirect3DDevice7_Release(g_dev);
    g_dev = NULL;
}

static int quad(float x, float y, float w, float h, float uv, const float *z, const DWORD *color, DWORD spec)
{
    TLV v[4];
    int i;

    for (i = 0; i < 4; i++) {
        v[i].x = x + (i & 1 ? w : 0);
        v[i].y = y + (i & 2 ? h : 0);
        v[i].z = z[i];
        v[i].rhw = 1.0f;
        v[i].color = color[i];
        v[i].spec = spec;
        v[i].u = i & 1 ? uv : 0;
        v[i].v = i & 2 ? uv : 0;
    }
    CHECK(40, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF, v, 4, 0));
    return 0;
}

/* Jedna zmiana stanu. Najczęściej takie, przy których opcja dokłada test. */
static void change(void)
{
    static const DWORD src[] = { D3DBLEND_SRCALPHA, D3DBLEND_SRCALPHA, D3DBLEND_SRCALPHA, D3DBLEND_ONE, D3DBLEND_DESTCOLOR };
    static const DWORD dst[] = { D3DBLEND_INVSRCALPHA, D3DBLEND_INVSRCALPHA, D3DBLEND_ONE, D3DBLEND_ONE, D3DBLEND_SRCCOLOR, D3DBLEND_ZERO };
    DWORD i = rnd(2);

    switch (rnd(18)) {
    case 0:  RS(ALPHABLENDENABLE, rnd(5) != 0); break;
    case 1:  RS(SRCBLEND, src[rnd(5)]); break;
    case 2:  RS(DESTBLEND, dst[rnd(6)]); break;
    case 3:  RS(ZWRITEENABLE, !rnd(3)); break;
    case 4:  RS(ZENABLE, rnd(3) != 0); break;
    case 5:  RS(ZFUNC, rnd(3) ? D3DCMP_LESSEQUAL : 1 + rnd(8)); break;
    case 6:  RS(ALPHATESTENABLE, !rnd(3)); break;
    case 7:  RS(ALPHAREF, rnd(3) ? rnd(256) : 0); break;
    case 8:  RS(ALPHAFUNC, 1 + rnd(8)); break;
    case 9:  RS(DITHERENABLE, rnd(2)); break;
    case 10: RS(FOGENABLE, !rnd(4)); RS(FOGCOLOR, rnd(1 << 20) * 16); break;
    case 11: RS(SPECULARENABLE, !rnd(3)); break;
    case 12: TS(0, MINFILTER, rnd(2) ? D3DTFN_LINEAR : D3DTFN_POINT); break;
    case 13: TS(0, MAGFILTER, rnd(2) ? D3DTFG_LINEAR : D3DTFG_POINT); break;
    case 14: TS(1, COLOROP, rnd(3) ? D3DTOP_DISABLE : rnd(2) ? D3DTOP_MODULATE : D3DTOP_ADD);
             TS(1, ALPHAOP, rnd(2) ? D3DTOP_SELECTARG2 : D3DTOP_MODULATE); break;
    case 15: TS(0, ALPHAOP, rnd(2) ? D3DTOP_MODULATE : rnd(2) ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2); break;
    case 16: IDirect3DDevice7_SetTexture(g_dev, i, i || rnd(6) ? g_tex[rnd(NT)] : NULL); break;
    case 17:
        if (g_stencil) {
            RS(STENCILENABLE, rnd(3) != 0);
            RS(STENCILFUNC, 1 + rnd(8));
            RS(STENCILREF, rnd(4));
            RS(STENCILPASS, 1 + rnd(8));
            RS(STENCILFAIL, 1 + rnd(8));
            RS(STENCILZFAIL, 1 + rnd(8));
        }
        break;
    }
}

/* Klatka zależy tylko od ziarna: przed nią wszystkie zmieniane stany dostają znane wartości. */
static int frame(DWORD seed)
{
    float z[4];
    DWORD c[4];
    int i, k, n;

    g_rnd = seed * 2654435761u;
    RS(ALPHABLENDENABLE, TRUE); RS(SRCBLEND, D3DBLEND_SRCALPHA); RS(DESTBLEND, D3DBLEND_INVSRCALPHA);
    RS(ZENABLE, TRUE); RS(ZWRITEENABLE, FALSE); RS(ZFUNC, D3DCMP_LESSEQUAL);
    RS(ALPHATESTENABLE, FALSE); RS(ALPHAREF, 0); RS(ALPHAFUNC, D3DCMP_ALWAYS);
    RS(DITHERENABLE, FALSE); RS(FOGENABLE, FALSE); RS(FOGCOLOR, 0); RS(SPECULARENABLE, FALSE); RS(STENCILENABLE, FALSE);
    TS(0, MINFILTER, D3DTFN_LINEAR); TS(0, MAGFILTER, D3DTFG_LINEAR); TS(0, ALPHAOP, D3DTOP_MODULATE);
    TS(1, COLOROP, D3DTOP_DISABLE); TS(1, ALPHAOP, D3DTOP_DISABLE);
    IDirect3DDevice7_SetTexture(g_dev, 0, g_tex[rnd(NT)]);
    IDirect3DDevice7_SetTexture(g_dev, 1, g_tex[rnd(NT)]);
    CHECK(50, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (g_stencil ? D3DCLEAR_STENCIL : 0),
                                     rnd(1 << 20) * 16, 1.0f, 1));
    CHECK(51, IDirect3DDevice7_BeginScene(g_dev));
    for (i = 0; i < 48; i++) {
        for (n = (int)rnd(4); n--; )
            change();
        for (k = 0; k < 4; k++) {
            z[k] = (float)rnd(1000) / 1000.0f;
            c[k] = rnd(65536) << 8 | rnd(256) | (rnd(3) ? 255 : rnd(256)) << 24;
        }
        if (!rnd(6))                        /* cały prostokąt przezroczysty */
            for (k = 0; k < 4; k++)
                c[k] &= 0xFFFFFF;
        n = (int)rnd(AW - 64);
        k = (int)rnd(AH - 64);
        if (quad((float)n, (float)k, (float)(32 + rnd((DWORD)(AW - n - 32))), (float)(32 + rnd((DWORD)(AH - k - 32))),
                 (float)(1 + rnd(12)) / 4.0f, z, c, rnd(65536) << 16 | rnd(65536)) < 0)
            return -1;
        /* Odstęp poza porównywanym obszarem: układ miesza czasem z kolorem sprzed poprzedniego trójkąta (docs/08), więc bez niego
         * nawet dwa takie same rysowania różnią się w kilku pikselach. */
        for (k = 0; k < 4; k++)
            if (quad((float)(400 + k * 48), 300, 48, 48, 1.0f, z, c, 0) < 0)
                return -1;
    }
    CHECK(52, IDirect3DDevice7_EndScene(g_dev));
    return 0;
}

static int read(LPDIRECTDRAWSURFACE7 s, DWORD bpp, WORD *to)
{
    DDSURFACEDESC2 d;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(60, IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    for (y = 0; y < AH; y++) {
        const DWORD *p = (const DWORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (x = 0; x < AW * bpp / 32; x++)
            *((DWORD *)to + y * AW * bpp / 32 + x) = p[x];
    }
    IDirectDrawSurface7_Unlock(s, NULL);
    return 0;
}

static int differ(const WORD *a, const WORD *b, DWORD words, DWORD *px)
{
    DWORD i, n = 0;

    for (i = 0; i < words; i++)
        n += a[i] != b[i];
    *px += n;
    return n != 0;
}

/* Razem z buforem Z klatka to 160 albo 320 KB na kolor i Z16 albo Z24S8. */
static int images(DWORD frames)
{
    static const char *const names[3] = { "bez opcji", "z opcja", "bez opcji, powtorka" };
    DWORD zbpp = g_stencil ? 32 : 16, words = AW * AH * (1 + zbpp / 16), f, px[2], n[2];
    WORD *now_ = VirtualAlloc(NULL, words * 2, MEM_COMMIT, PAGE_READWRITE);
    int pass, bad = 0;

    g_keep = VirtualAlloc(NULL, words * 2 * frames, MEM_COMMIT, PAGE_READWRITE);
    if (!g_keep || !now_) {
        g_step = 61;
        return -1;
    }
    for (pass = 0; pass < 3; pass++) {
        ini("alphazero", pass == 1 ? "1" : "0");
        if (device() < 0)
            return -1;
        px[0] = px[1] = n[0] = n[1] = 0;
        mark((DWORD)pass + 1);
        for (f = 0; f < frames; f++) {
            WORD *to = pass ? now_ : g_keep + f * words, *was = g_keep + f * words;
            if (frame(g_seed * 1000 + f) < 0 || read(g_back, 16, to) < 0 || read(g_z, zbpp, to + AW * AH) < 0)
                return -1;
            if (pass) {
                int a = differ(was, to, AW * AH, &px[0]), b = differ(was + AW * AH, to + AW * AH, words - AW * AH, &px[1]);
                n[0] += (DWORD)a;
                n[1] += (DWORD)b;
                if (pass == 1 && (a || b))
                    out("  klatka %lu: rozny %s%s\r\n", f, a ? "obraz " : "", b ? "Z" : "");
            }
            CHECK(62, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
            pump();
        }
        drop_device();
        if (pass) {
            out("%s: klatek %lu, z innym obrazem %lu (%lu pikseli), z innym Z %lu (%lu slow)\r\n", names[pass], frames, n[0], px[0], n[1], px[1]);
            if (pass == 1)
                bad = n[0] || n[1];
        }
    }
    return bad;
}

/* Czy układ zapisuje Z przy ZENABLE=0 i ZWRITEENABLE=1 (Direct3D: nie). Opcja musi to wiedzieć. */
static int zprobe(void)
{
    static const float z[4] = { 0.25f, 0.25f, 0.25f, 0.25f };
    static const DWORD c[4] = { ~0u, ~0u, ~0u, ~0u };
    DDSURFACEDESC2 d;
    int on;

    if (device() < 0)
        return -1;
    CHECK(70, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1.0f, 0));
    CHECK(71, IDirect3DDevice7_BeginScene(g_dev));
    RS(ZWRITEENABLE, TRUE);
    RS(ZFUNC, D3DCMP_ALWAYS);
    for (on = 0; on < 2; on++) {
        RS(ZENABLE, on);
        if (quad((float)(on * 64), 0, 64, 64, 1, z, c, 0) < 0)
            return -1;
    }
    CHECK(72, IDirect3DDevice7_EndScene(g_dev));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(73, IDirectDrawSurface7_Lock(g_z, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    {
        const WORD *p = (const WORD *)((BYTE *)d.lpSurface + 32 * d.lPitch);
        out("Z po ZENABLE=0, ZWRITEENABLE=1: %04x (czysty %04x, z testem %04x)\r\n", p[32], p[200], p[96]);
    }
    IDirectDrawSurface7_Unlock(g_z, NULL);
    drop_device();
    return 0;
}

/* what 0-2: 8 warstw na cały ekran z teksturą przezroczystą w całości, w połowie i wcale; 3: 400 małych prostokątów na zmianę z
 * mieszaniem i bez, czyli sam koszt przełączania stanu. */
static int fill(int what)
{
    static const float z[4] = { 0.5f, 0.5f, 0.5f, 0.5f };
    static const DWORD c[4] = { 0xFFFFFFFF, 0xFFC0C0C0, 0xFF808080, 0xFFFFFFFF };
    int i;

    CHECK(80, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0x406080, 1.0f, 0));
    CHECK(81, IDirect3DDevice7_BeginScene(g_dev));
    IDirect3DDevice7_SetTexture(g_dev, 0, g_tex[what > 2 ? 1 : what]);
    for (i = 0; i < (what > 2 ? 400 : 8); i++) {
        if (what > 2)
            RS(ALPHABLENDENABLE, i & 1);
        if (what > 2 ? quad((float)(i % 40 * 8), (float)(i / 40 * 8), 4, 4, 0.1f, z, c, 0) < 0
                     : quad(0, 0, W, H, 5.0f, z, c, 0) < 0)
            return -1;
    }
    CHECK(82, IDirect3DDevice7_EndScene(g_dev));
    CHECK(83, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
    pump();
    return 0;
}

static int timing(DWORD frames)
{
    static const char *const names[4] = { "przezroczysta w calosci", "przezroczysta w polowie", "nieprzezroczysta", "400 zmian stanu" };
    DWORD t[2][4], f;
    int on, what;

    for (on = 0; on < 2; on++) {
        ini("alphazero", on ? "1" : "0");
        if (device() < 0)
            return -1;
        RS(ZWRITEENABLE, FALSE);
        RS(SRCBLEND, D3DBLEND_SRCALPHA);
        RS(DESTBLEND, D3DBLEND_INVSRCALPHA);
        RS(ALPHABLENDENABLE, TRUE);
        TS(0, MINFILTER, D3DTFN_LINEAR);
        TS(0, MAGFILTER, D3DTFG_LINEAR);
        for (what = 0; what < 4; what++) {
            LONGLONG t0 = 0;
            for (f = 0; f < frames + 8; f++) {
                if (f == 8)
                    t0 = now();
                if (fill(what) < 0)
                    return -1;
            }
            t[on][what] = us(now() - t0) / frames;
        }
        drop_device();
    }
    for (what = 0; what < 4; what++)
        out("%-26s bez opcji %6lu us, z opcja %6lu us na klatke\r\n", names[what], t[0][what], t[1][what]);
    return 0;
}

static int init(int timed)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    DDSCAPS2 caps;
    int i;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "ALPHA0";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "ALPHA0", "ALPHA0", WS_POPUP | WS_VISIBLE, 0, 0,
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
    CHECK(10, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(11, IDirect3D7_EnumZBufferFormats(g_d3d, &IID_IDirect3DHALDevice, z_cb, NULL));
    if (!g_zpf.dwSize) {
        g_step = 12;
        return -1;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    d.ddpfPixelFormat = g_zpf;
    CHECK(13, IDirectDraw7_CreateSurface(g_dd, &d, &g_z, NULL));
    CHECK(14, IDirectDrawSurface7_AddAttachedSurface(g_back, g_z));
    if (device() < 0)
        return -1;
    CHECK(15, IDirect3DDevice7_EnumTextureFormats(g_dev, tex_cb, NULL));
    drop_device();
    if (g_have != 7) {
        g_step = 16;
        return -1;
    }
    for (i = 0; i < NT; i++)
        if (texture(i, timed ? 1 : i == 0 ? 0 : i % 2 + 1, timed || i & 1 ? 128 : 64, timed ? (i == 0 ? 8 : i == 1 ? 4 : 0) : -1) < 0)
            return -1;
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a;
    const char *path = "C:\\TRIDTEST\\ALPHA0.TXT";
    DWORD frames = 60;
    int n, timed = 0, r;

    for (n = 0; (a = next_arg(&p)) != NULL; n++) {
        if (n == 0) {
            path = a;
        } else if (n == 1 || n == 3) {
            DWORD v = 0;
            while (*a >= '0' && *a <= '9')
                v = v * 10 + (DWORD)(*a++ - '0');
            if (n == 1)
                frames = v;
            else
                g_seed = v;
        } else {
            for (; *a; a++) {
                timed |= *a == 't';
                g_stencil |= *a == 's';
            }
        }
    }
    if (bench_open(path))
        ExitProcess(99);
    out("ALPHA0: %s, klatek %lu, ziarno %lu\r\n", timed ? "czas" : g_stencil ? "obraz i Z24S8" : "obraz i Z16", frames, g_seed);
    g_rnd = g_seed * 2654435761u;
    ini("gate", "0");
    ini("alphazero", "0");
    r = init(timed);
    if (!r && !timed && !g_stencil)
        r = zprobe();
    if (!r)
        r = timed ? timing(frames) : images(frames);
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    drop_device();
    ini("gate", NULL);
    ini("alphazero", NULL);
    if (g_dd) {
        IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    out("koniec\r\n");
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : (UINT)r);
}
