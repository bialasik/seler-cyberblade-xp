/*
 * ALPHA0.EXE: czy opcje HAL-a oszczędzające mieszanie (docs/46) zostawiają ten sam obraz i ten sam bufor Z: alphazero (etap 3,
 * dołożony test alfa > 0) i texopaque (etap 4, tekstury bez przezroczystych tekseli bez mieszania).
 *
 *   ALPHA0 [plik_wyników] [klatki] [opcje] [ziarno]
 *
 * Wyniki domyślnie w C:\TRIDTEST\ALPHA0.TXT. Opcje to jedno słowo z liter:
 *   c   losowe klatki (domyślnie): w obszarze 320x256 prostokąty z losowym mieszaniem, testem alfa, Z, teksturami, mgłą i
 *       drugą teksturą. Każda klatka jest rysowana trzy razy: bez opcji, z opcją i jeszcze raz bez niej. Trzeci raz mówi, ile
 *       pikseli różni się bez powodu;
 *   s   to samo z buforem Z24S8 i szablonem (z16=0 w HAL.INI na czas próby);
 *   t   czas klatki 640x480x16 bez opcji i z opcją dla tekstur przezroczystych w całości, w połowie i wcale;
 *   o   sprawdzana jest opcja texopaque (razem z c, s albo t). W trakcie klatek tekstury zmieniają treść na wszystkie sposoby:
 *       Blt, BltFast, Load, Lock, GetDC, wypełnienie, kopia z innej tekstury, zniszczenie i utworzenie od nowa. Dozwolona różnica
 *       to jeden stopień koloru, więc wynik podaje, ile pikseli różni się o 1 stopień, a ile bardziej.
 *
 * Opcję przełącza wpisem w HAL.INI: HAL czyta go przy pierwszym kontekście D3D, więc wystarcza utworzyć urządzenie od
 * nowa. Na czas próby wpisuje też gate=0 (bez usypiania). Na końcu wpisy znikają; plik przywraca i tak skrypt z Maca.
 * Kod wyjścia: 0 = bez różnic (przy o: większych niż jeden stopień), 1 = różnice, inaczej numer kroku z błędem. Bez CRT. Kod własny.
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
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_z, g_tex[NT], g_sys[NT];   /* g_sys: bliźniaki w pamięci systemowej */
static DDPIXELFORMAT g_pf[4], g_zpf;        /* 565, 1555, 4444, 8888 */
static int g_opaque;                        /* opcja o */
static const char *g_opt = "alphazero";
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
    if ((pf->dwFlags & DDPF_RGB) && (pf->dwFlags & DDPF_ALPHAPIXELS) && pf->dwRGBBitCount == 32 && pf->dwRGBAlphaBitMask == 0xFF000000u)
        i = 3;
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

/* ---------- tryb o: tekstury, których treść się zmienia ---------- */

#define FMT(t) ((t) % 3 == 2 && (g_have & 8) ? 3 : (t) % 3 == 1 ? 2 : 1)
#define SIZE(t) ((t) & 1 ? 128u : 64u)
#define LEVELS(t) ((t) % 4 == 3 ? 3 : 1)
#define KEYED 5                             /* ta tekstura ma klucz koloru */

static LPDIRECTDRAWSURFACE7 next_level(LPDIRECTDRAWSURFACE7 s)
{
    LPDIRECTDRAWSURFACE7 n = NULL;
    DDSCAPS2 c;

    ZeroMemory(&c, sizeof c);
    c.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
    if (FAILED(IDirectDrawSurface7_GetAttachedSurface(s, &c, &n)))
        return NULL;
    IDirectDrawSurface7_Release(n);         /* żyje razem z poziomem 0 */
    return n;
}

static int make(int t, int sys)
{
    LPDIRECTDRAWSURFACE7 *s = sys ? &g_sys[t] : &g_tex[t];
    DDSURFACEDESC2 d;
    DDCOLORKEY k = { 0, 0 };

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = SIZE(t);
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | (sys ? DDSCAPS_SYSTEMMEMORY : DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM);
    if (LEVELS(t) > 1) {
        d.dwFlags |= DDSD_MIPMAPCOUNT;
        d.dwMipMapCount = (DWORD)LEVELS(t);
        d.ddsCaps.dwCaps |= DDSCAPS_COMPLEX | DDSCAPS_MIPMAP;
    }
    d.ddpfPixelFormat = g_pf[FMT(t)];
    CHECK(sys ? 22 : 23, IDirectDraw7_CreateSurface(g_dd, &d, s, NULL));
    if (t == KEYED && !sys)
        CHECK(24, IDirectDrawSurface7_SetColorKey(*s, DDCKEY_SRCBLT, &k));
    return 0;
}

/* Treść prostokąta: bloki 8x8 z losowym kolorem. kind 0: pełna alfa, 1: losowa, 2: pełna poza jednym tekselem. */
static int content(LPDIRECTDRAWSURFACE7 s, int fmt, const RECT *r, int kind)
{
    DWORD x, y, w = (DWORD)(r->right - r->left), h = (DWORD)(r->bottom - r->top), ox = rnd(w), oy = rnd(h), c[64], a;
    DDSURFACEDESC2 d;

    for (x = 0; x < 64; x++) {
        a = kind == 1 ? rnd(3) : 2;
        c[x] = rnd(65536) << 16 | rnd(65536);
        c[x] = fmt == 1 ? (c[x] & 0x7FFF) | (a ? 0x8000 : 0)
             : fmt == 2 ? (c[x] & 0x0FFF) | (a == 2 ? 0xF000 : a ? rnd(16) << 12 : 0)
                        : (c[x] & 0xFFFFFF) | (a == 2 ? 0xFF000000u : a ? rnd(256) << 24 : 0);
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(25, IDirectDrawSurface7_Lock(s, (RECT *)r, &d, DDLOCK_WAIT, NULL));
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            a = c[(y / 8 * 5 + x / 8) & 63];
            if (kind == 2 && x == ox && y == oy)
                a &= fmt == 1 ? 0x7FFF : fmt == 2 ? 0x0FFF : 0xFFFFFF;
            if (fmt == 3)
                ((DWORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = a;
            else
                ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = (WORD)a;
        }
    IDirectDrawSurface7_Unlock(s, d.lpSurface ? (RECT *)r : NULL);
    return 0;
}

static int kind(void)
{
    DWORD k = rnd(8);
    return k < 5 ? 0 : k < 7 ? 1 : 2;
}

/* Cała tekstura ze wszystkimi poziomami przez Blt albo, przy load, przez Load (TEXBLT w strumieniu poleceń). */
static int upload(int t, int load)
{
    LPDIRECTDRAWSURFACE7 v = g_tex[t], s = g_sys[t];
    DWORD size = SIZE(t);
    int l, all = kind();

    for (l = 0; l < LEVELS(t); l++, size /= 2) {
        RECT r = { 0, 0, (LONG)size, (LONG)size };
        if (content(s, FMT(t), &r, all && rnd(3) ? 0 : all) < 0)
            return -1;
        if (!load)
            CHECK(26, IDirectDrawSurface7_Blt(v, NULL, s, NULL, DDBLT_WAIT, NULL));
        s = next_level(s);
        v = next_level(v);
        if (l + 1 < LEVELS(t) && (!s || !v)) {
            g_step = 27;
            return -1;
        }
    }
    if (load)
        CHECK(28, IDirect3DDevice7_Load(g_dev, g_tex[t], NULL, g_sys[t], NULL, 0));
    return 0;
}

static DWORD g_ways[10];                    /* udane zmiany treści każdego rodzaju */

/* Jedna zmiana treści losowej tekstury. */
static int alter(void)
{
    int t = (int)rnd(NT), how = (int)rnd(14), k = kind(), i, ok = 1;
    DWORD size = SIZE(t), x = rnd(size / 8) * 8, y = rnd(size / 8) * 8, color = rnd(65536) << 16 | rnd(65536);
    RECT part = { (LONG)x, (LONG)y, (LONG)(x + 8 + rnd((size - x) / 8) * 8), (LONG)(y + 8 + rnd((size - y) / 8) * 8) };
    RECT all = { 0, 0, (LONG)size, (LONG)size };
    DDBLTFX fx;
    HDC dc;

    if (how >= 9) {
        how = 0;
        if (upload(t, 0) < 0)
            return -1;
    } else if (how == 1) {
        if (upload(t, 1) < 0)
            return -1;
    } else if (how == 2) {
        if (content(g_sys[t], FMT(t), &all, k) < 0)
            return -1;
        CHECK(41, IDirectDrawSurface7_BltFast(g_tex[t], 0, 0, g_sys[t], &all, DDBLTFAST_WAIT));
    } else if (how == 3) {
        if (content(g_sys[t], FMT(t), &part, k) < 0)
            return -1;
        CHECK(42, IDirectDrawSurface7_Blt(g_tex[t], &part, g_sys[t], &part, DDBLT_WAIT, NULL));
    } else if (how == 4 || how == 0) {
        how = 4;
        if (content(g_tex[t], FMT(t), rnd(2) ? &part : &all, k) < 0)
            return -1;
    } else if (how == 5) {
        ok = SUCCEEDED(IDirectDrawSurface7_GetDC(g_tex[t], &dc));
        if (ok) {
            SetBkColor(dc, color & 0xFFFFFF);
            ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &part, "", 0, NULL);
            IDirectDrawSurface7_ReleaseDC(g_tex[t], dc);
        }
    } else if (how == 6) {
        ZeroMemory(&fx, sizeof fx);
        fx.dwSize = sizeof fx;
        fx.dwFillColor = FMT(t) == 3 ? color : color & 0xFFFF;
        CHECK(44, IDirectDrawSurface7_Blt(g_tex[t], rnd(2) ? &part : NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
    } else if (how == 7) {
        for (i = (t + 1) % NT; i != t && (FMT(i) != FMT(t) || SIZE(i) != size); )
            i = (i + 1) % NT;
        ok = i != t && SUCCEEDED(IDirectDrawSurface7_Blt(g_tex[t], &all, g_tex[i], &all, DDBLT_WAIT, NULL));
    } else {                                /* nowa tekstura zwykle dostaje miejsce po starej */
        for (i = 0; i < 2; i++)
            IDirect3DDevice7_SetTexture(g_dev, (DWORD)i, NULL);
        IDirectDrawSurface7_Release(g_tex[t]);
        g_tex[t] = NULL;
        if (make(t, 0) < 0)
            return -1;
        if (rnd(2) ? upload(t, 0) < 0 : content(g_tex[t], FMT(t), &all, k) < 0)
            return -1;
        if (LEVELS(t) > 1 && upload(t, (int)rnd(2)) < 0)
            return -1;
        for (i = 0; i < 2; i++)
            IDirect3DDevice7_SetTexture(g_dev, (DWORD)i, g_tex[rnd(NT)]);
    }
    g_ways[how] += (DWORD)ok;
    return 0;
}

/* Jednakowy początek każdego rysowania serii. */
static int start_textures(int timed)
{
    static const int kinds[3] = { 0, 1, 0 };
    int t;

    g_rnd = g_seed * 2654435761u;
    for (t = 0; t < NT; t++) {
        RECT r = { 0, 0, (LONG)SIZE(t), (LONG)SIZE(t) };
        if (!g_sys[t] && make(t, 1) < 0)
            return -1;
        if (g_tex[t])
            IDirectDrawSurface7_Release(g_tex[t]);
        g_tex[t] = NULL;
        if (make(t, 0) < 0)
            return -1;
        if (!timed || t > 2) {
            if (upload(t, 0) < 0)
                return -1;
        } else {
            if (content(g_sys[t], FMT(t), &r, kinds[t]) < 0)
                return -1;
            CHECK(29, IDirectDrawSurface7_Blt(g_tex[t], NULL, g_sys[t], NULL, DDBLT_WAIT, NULL));
        }
    }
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

    switch (rnd(g_opaque ? 22 : 18)) {
    case 18: TS(0, MIPFILTER, 1 + rnd(3)); break;
    case 19: TS(0, ADDRESS, rnd(4) ? 1 + rnd(3) : D3DTADDRESS_BORDER); TS(0, BORDERCOLOR, rnd(2) ? 0 : ~0u); break;
    case 20: RS(COLORKEYENABLE, rnd(2)); break;
    case 21: RS(ALPHABLENDENABLE, TRUE); RS(SRCBLEND, D3DBLEND_SRCALPHA); RS(DESTBLEND, D3DBLEND_INVSRCALPHA); break;
    case 0:  RS(ALPHABLENDENABLE, rnd(5) != 0); break;
    case 1:  RS(SRCBLEND, src[rnd(g_opaque ? 4 : 5)]); break;
    case 2:  RS(DESTBLEND, dst[rnd(6)]); break;             /* z o bez mnożenia razy 2, które powiększa różnice */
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
    if (g_opaque) {
        TS(0, MIPFILTER, D3DTFP_NONE); TS(0, ADDRESS, D3DTADDRESS_WRAP); TS(0, BORDERCOLOR, 0); RS(COLORKEYENABLE, FALSE);
    }
    IDirect3DDevice7_SetTexture(g_dev, 0, g_tex[rnd(NT)]);
    IDirect3DDevice7_SetTexture(g_dev, 1, g_tex[rnd(NT)]);
    CHECK(50, IDirect3DDevice7_Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (g_stencil ? D3DCLEAR_STENCIL : 0),
                                     rnd(1 << 20) * 16, 1.0f, 1));
    CHECK(51, IDirect3DDevice7_BeginScene(g_dev));
    for (i = 0; i < 48; i++) {
        for (n = (int)rnd(4); n--; )
            change();
        if (g_opaque && !rnd(6) && alter() < 0)
            return -1;
        for (k = 0; k < 4; k++) {
            z[k] = (float)rnd(1000) / 1000.0f;
            c[k] = rnd(65536) << 8 | rnd(256) | (rnd(3) ? 255 : rnd(256)) << 24;
        }
        if (g_opaque && rnd(4))             /* cały prostokąt nieprzezroczysty: o przezroczystości decyduje tekstura */
            for (k = 0; k < 4; k++)
                c[k] |= 0xFF000000u;
        else if (!rnd(6))                   /* cały prostokąt przezroczysty */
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

/* Największa różnica składowej 565 w stopniach (zielony ma 6 bitów, więc jego dwa stopnie liczą się jak jeden). */
static DWORD steps(DWORD a, DWORD b)
{
    int r = (int)(a >> 11) - (int)(b >> 11), g = (int)(a >> 5 & 63) - (int)(b >> 5 & 63), c = (int)(a & 31) - (int)(b & 31);

    r = r < 0 ? -r : r;
    g = ((g < 0 ? -g : g) + 1) / 2;
    c = c < 0 ? -c : c;
    r = r > g ? r : g;
    return (DWORD)(r > c ? r : c);
}

/* Razem z buforem Z klatka to 160 albo 320 KB na kolor i Z16 albo Z24S8. */
static int images(DWORD frames)
{
    static const char *const names[3] = { "bez opcji", "z opcja", "bez opcji, powtorka" };
    DWORD zbpp = g_stencil ? 32 : 16, words = AW * AH * (1 + zbpp / 16), f, px[2], n[2], h[4], i;
    WORD *now_ = VirtualAlloc(NULL, words * 2, MEM_COMMIT, PAGE_READWRITE);
    int pass, bad = 0;

    g_keep = VirtualAlloc(NULL, words * 2 * frames, MEM_COMMIT, PAGE_READWRITE);
    if (!g_keep || !now_) {
        g_step = 61;
        return -1;
    }
    for (pass = 0; pass < 3; pass++) {
        ini(g_opt, pass == 1 ? "1" : "0");
        if (device() < 0 || (g_opaque && start_textures(0) < 0))
            return -1;
        px[0] = px[1] = n[0] = n[1] = 0;
        ZeroMemory(h, sizeof h);
        mark((DWORD)pass + 1);
        for (f = 0; f < frames; f++) {
            WORD *to = pass ? now_ : g_keep + f * words, *was = g_keep + f * words;
            if (frame(g_seed * 1000 + f) < 0 || read(g_back, 16, to) < 0 || read(g_z, zbpp, to + AW * AH) < 0)
                return -1;
            if (pass) {
                int a = differ(was, to, AW * AH, &px[0]), b = differ(was + AW * AH, to + AW * AH, words - AW * AH, &px[1]);
                n[0] += (DWORD)a;
                n[1] += (DWORD)b;
                if (g_opaque) {
                    DWORD big = 0, st;
                    for (i = 0; i < AW * AH; i++) {
                        st = was[i] == to[i] ? 0 : steps(was[i], to[i]);
                        h[st > 3 ? 3 : st]++;
                        big += st > 1;
                    }
                    if (big)
                        out("  %s, klatka %lu: %lu pikseli rozni sie o wiecej niz stopien\r\n", names[pass], f, big);
                } else if (pass == 1 && (a || b))
                    out("  klatka %lu: rozny %s%s\r\n", f, a ? "obraz " : "", b ? "Z" : "");
            }
            CHECK(62, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
            pump();
        }
        drop_device();
        if (pass) {
            out("%s: klatek %lu, z innym obrazem %lu (%lu pikseli), z innym Z %lu (%lu slow)\r\n", names[pass], frames, n[0], px[0], n[1], px[1]);
            if (g_opaque)
                out("  roznica o 1 stopien %lu, o 2 %lu, wieksza %lu pikseli\r\n", h[1], h[2], h[3]);
            if (pass == 1)
                bad = g_opaque ? h[2] || h[3] : n[0] || n[1];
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
    IDirect3DDevice7_SetTexture(g_dev, 0, g_tex[what > 2 ? !g_opaque : what]);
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
    static const char *const zero[4] = { "przezroczysta w calosci", "przezroczysta w polowie", "nieprzezroczysta", "400 zmian stanu" };
    static const char *const full[4] = { "nieprzezroczysta 1555", "z przezroczystymi 4444", "nieprzezroczysta 8888", "400 zmian stanu" };
    const char *const *names = g_opaque ? full : zero;
    DWORD t[2][4], f;
    int on, what;

    for (on = 0; on < 2; on++) {
        ini(g_opt, on ? "1" : "0");
        if (device() < 0 || (g_opaque && start_textures(1) < 0))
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
    if ((g_have & 7) != 7) {
        g_step = 16;
        return -1;
    }
    for (i = 0; i < NT && !g_opaque; i++)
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
                g_opaque |= *a == 'o';
            }
        }
    }
    if (bench_open(path))
        ExitProcess(99);
    if (g_opaque)
        g_opt = "texopaque";
    out("ALPHA0: %s, %s, klatek %lu, ziarno %lu\r\n", g_opt, timed ? "czas" : g_stencil ? "obraz i Z24S8" : "obraz i Z16", frames, g_seed);
    g_rnd = g_seed * 2654435761u;
    ini("gate", "0");
    ini(g_opt, "0");
    r = init(timed);
    if (!r && !timed && !g_stencil && !g_opaque)
        r = zprobe();
    if (!r)
        r = timed ? timing(frames) : images(frames);
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    drop_device();
    ini("gate", NULL);
    ini(g_opt, NULL);
    if (g_dd) {
        IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    if (g_opaque && !timed)
        out("zmiany tresci: Blt %lu, Load %lu, BltFast %lu, czesc %lu, Lock %lu, GetDC %lu, wypelnienie %lu, z karty %lu, od nowa %lu\r\n",
            g_ways[0], g_ways[1], g_ways[2], g_ways[3], g_ways[4], g_ways[5], g_ways[6], g_ways[7], g_ways[8]);
    out("koniec\r\n");
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : (UINT)r);
}
