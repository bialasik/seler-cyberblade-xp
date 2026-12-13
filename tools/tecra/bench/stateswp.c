/*
 * STATESWP.EXE: przemiatanie stanów Direct3D 7 dla opisu silnika 3D (docs/07, etap G1).
 *
 *   STATESWP [plik_wyników]
 *
 * Wymaga pośrednika HAL-a z zapisem list ([hal] capture=KB, tecractl.py hal-new --capture 4).
 * Każdy eksperyment ma własny znacznik TRIDEV_T_MARK (1000 + numer) i rysuje dwa trójkąty:
 * pierwszy po ustawieniu jednego stanu na badaną wartość, drugi po przywróceniu wartości
 * wyjściowej. Zapisy rejestrów przed pierwszym trójkątem to kodowanie badanej wartości,
 * przed drugim powrót do wartości wyjściowej (tools/tecra/g1map.py zestawia jedno z drugim).
 * Po każdym eksperymencie Lock celu rysowania, żeby runtime oddał bufor DrawPrimitives2
 * w obrębie znacznika.
 *
 * Grupy: stany renderowania (Z, alfa, mieszanie, mgła, szablon, cieniowanie, ...), stany
 * jednostki 0 i 1 (operacje i argumenty kombinera, adresowanie, filtry, mipmapy),
 * formaty tekstur (każdy format zgłoszony przez HAL), rozmiary tekstur.
 * Wyniki: lista eksperymentów (znacznik, nazwa, HRESULT ustawienia) i formaty Z i tekstur
 * zgłaszane przez HAL; domyślnie C:\TRIDTEST\STATESWP.TXT.
 *
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

#define W 256
#define H 256
#define MAXTEX 24

typedef struct V {
    float x, y, z, rhw;
    DWORD color, spec;
    float u0, v0, u1, v1;
} V;
#define FVF_V (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX2)

static HWND g_hwnd;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_z, g_zs, g_mip, g_tex1;
static LPDIRECTDRAWCLIPPER g_clip;
static DDPIXELFORMAT g_zpf, g_zspf, g_texpf[MAXTEX];
static int g_ntexpf, g_have_z, g_have_zs, g_rgb565 = -1;
static LPDIRECTDRAWSURFACE7 g_texf[MAXTEX];
static int g_step;
static HRESULT g_hr;
static DWORD g_exp = 1000;
static V g_tri[3];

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
    return DefWindowProcA(h, msg, wp, lp);
}

static void out_pf(const char *label, const DDPIXELFORMAT *pf)
{
    char cc[5];
    int i;

    for (i = 0; i < 4; i++)
        cc[i] = (char)((pf->dwFourCC >> (8 * i)) & 0xFF);
    cc[4] = 0;
    out("%s flagi %08lx bity %lu R %08lx G %08lx B %08lx A %08lx fourcc %s\r\n", label,
        pf->dwFlags, pf->dwRGBBitCount, pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask,
        pf->dwRGBAlphaBitMask, (pf->dwFlags & DDPF_FOURCC) ? cc : "-");
}

static HRESULT CALLBACK zbuf_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    out_pf("format Z:", pf);
    out("  Z %lu bit, szablon %lu bit\r\n", pf->dwZBufferBitDepth, pf->dwStencilBitDepth);
    if (!g_have_z && (pf->dwFlags & DDPF_ZBUFFER) && pf->dwZBufferBitDepth == 16 &&
        !(pf->dwFlags & DDPF_STENCILBUFFER)) {
        g_zpf = *pf;
        g_have_z = 1;
    }
    if (!g_have_zs && (pf->dwFlags & DDPF_STENCILBUFFER)) {
        g_zspf = *pf;
        g_have_zs = 1;
    }
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK tex_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if (g_ntexpf < MAXTEX) {
        char label[32];
        wsprintfA(label, "format tekstury %d:", g_ntexpf);
        out_pf(label, pf);
        if ((pf->dwFlags & DDPF_RGB) && pf->dwRGBBitCount == 16 && pf->dwGBitMask == 0x07E0)
            g_rgb565 = g_ntexpf;
        g_texpf[g_ntexpf++] = *pf;
    }
    return D3DENUMRET_OK;
}

static HRESULT create_surface(DDSURFACEDESC2 *d, LPDIRECTDRAWSURFACE7 *s)
{
    return IDirectDraw7_CreateSurface(g_dd, d, s, NULL);
}

/* Wzór w każdym formacie: bajty zależne od położenia (dla DXT dowolne bloki). */
static void fill(LPDIRECTDRAWSURFACE7 t)
{
    DDSURFACEDESC2 d;
    DWORD y, x, rows, bytes;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (FAILED(IDirectDrawSurface7_Lock(t, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL)))
        return;
    if (d.ddpfPixelFormat.dwFlags & DDPF_FOURCC) {
        rows = (d.dwHeight + 3) / 4;
        bytes = d.dwLinearSize ? d.dwLinearSize / (rows ? rows : 1) : d.dwWidth * 2;
        if (!(d.dwFlags & DDSD_LINEARSIZE) && d.lPitch > 0)
            bytes = d.lPitch;
    } else {
        rows = d.dwHeight;
        bytes = d.dwWidth * ((d.ddpfPixelFormat.dwRGBBitCount + 7) / 8);
    }
    for (y = 0; y < rows; y++) {
        BYTE *row = (BYTE *)d.lpSurface + y * (d.lPitch > 0 && !(d.dwFlags & DDSD_LINEARSIZE) ? (DWORD)d.lPitch : bytes);
        for (x = 0; x < bytes; x++)
            row[x] = (BYTE)(x * 7 + y * 13);
    }
    IDirectDrawSurface7_Unlock(t, NULL);
}

static HRESULT make_tex(const DDPIXELFORMAT *pf, DWORD w, DWORD h, DWORD mips,
                        LPDIRECTDRAWSURFACE7 *out)
{
    DDSURFACEDESC2 d;
    HRESULT hr;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = w;
    d.dwHeight = h;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    d.ddpfPixelFormat = *pf;
    if (mips > 1) {
        d.dwFlags |= DDSD_MIPMAPCOUNT;
        d.dwMipMapCount = mips;
        d.ddsCaps.dwCaps |= DDSCAPS_MIPMAP | DDSCAPS_COMPLEX;
    }
    hr = create_surface(&d, out);
    if (SUCCEEDED(hr)) {
        LPDIRECTDRAWSURFACE7 lvl = *out, next;
        DDSCAPS2 mc;
        IDirectDrawSurface7_AddRef(lvl);
        for (;;) {
            fill(lvl);
            ZeroMemory(&mc, sizeof mc);
            mc.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
            next = NULL;
            if (mips <= 1 || FAILED(IDirectDrawSurface7_GetAttachedSurface(lvl, &mc, &next)) || !next)
                break;
            IDirectDrawSurface7_Release(lvl);
            lvl = next;
        }
        IDirectDrawSurface7_Release(lvl);
    }
    return hr;
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    D3DVIEWPORT7 vp;
    RECT r = { 0, 0, W, H };
    int i;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "STATESWP";
    RegisterClassA(&wc);
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION, FALSE);
    g_hwnd = CreateWindowExA(0, "STATESWP", "STATESWP", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE,
                             0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    pump();

    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL | DDSCL_FPUSETUP));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    CHECK(3, create_surface(&d, &g_primary));
    CHECK(4, IDirectDraw7_CreateClipper(g_dd, 0, &g_clip, NULL));
    CHECK(5, IDirectDrawClipper_SetHWnd(g_clip, 0, g_hwnd));
    CHECK(6, IDirectDrawSurface7_SetClipper(g_primary, g_clip));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
    CHECK(7, create_surface(&d, &g_back));

    CHECK(8, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(9, IDirect3D7_EnumZBufferFormats(g_d3d, &IID_IDirect3DHALDevice, zbuf_cb, NULL));
    if (!g_have_z) {
        g_step = 9;
        g_hr = E_FAIL;
        return -1;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    d.ddpfPixelFormat = g_zpf;
    CHECK(10, create_surface(&d, &g_z));
    if (g_have_zs) {
        d.ddpfPixelFormat = g_zspf;
        if (FAILED(create_surface(&d, &g_zs)))
            g_zs = NULL;
    }
    CHECK(11, IDirectDrawSurface7_AddAttachedSurface(g_back, g_z));
    CHECK(12, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    vp.dwX = vp.dwY = 0;
    vp.dwWidth = W;
    vp.dwHeight = H;
    vp.dvMinZ = 0.0f;
    vp.dvMaxZ = 1.0f;
    CHECK(13, IDirect3DDevice7_SetViewport(g_dev, &vp));

    CHECK(14, IDirect3DDevice7_EnumTextureFormats(g_dev, tex_cb, NULL));
    if (g_rgb565 < 0) {
        g_step = 14;
        g_hr = E_FAIL;
        return -1;
    }
    for (i = 0; i < g_ntexpf; i++) {
        HRESULT hr = make_tex(&g_texpf[i], 64, 64, 1, &g_texf[i]);
        if (FAILED(hr)) {
            out("tekstura w formacie %d: blad %08lx\r\n", i, (DWORD)hr);
            g_texf[i] = NULL;
        }
    }
    CHECK(15, make_tex(&g_texpf[g_rgb565], 256, 256, 9, &g_mip));
    CHECK(16, make_tex(&g_texpf[g_rgb565], 128, 128, 1, &g_tex1));

    for (i = 0; i < 3; i++) {
        g_tri[i].z = 0.5f;
        g_tri[i].rhw = 1.0f;
        g_tri[i].color = 0xFF8040C0;
        g_tri[i].spec = 0xFF102030;
    }
    g_tri[0].x = 10;  g_tri[0].y = 10;  g_tri[0].u0 = 0; g_tri[0].v0 = 0;
    g_tri[1].x = 200; g_tri[1].y = 20;  g_tri[1].u0 = 2; g_tri[1].v0 = 0;
    g_tri[2].x = 30;  g_tri[2].y = 220; g_tri[2].u0 = 0; g_tri[2].v0 = 2;
    for (i = 0; i < 3; i++) {
        g_tri[i].u1 = g_tri[i].u0 * 0.5f;
        g_tri[i].v1 = g_tri[i].v0 * 0.5f;
    }
    return 0;
}

static void cleanup(void)
{
    int i;

    for (i = 0; i < g_ntexpf; i++)
        if (g_texf[i])
            IDirectDrawSurface7_Release(g_texf[i]);
    if (g_tex1)
        IDirectDrawSurface7_Release(g_tex1);
    if (g_mip)
        IDirectDrawSurface7_Release(g_mip);
    if (g_dev)
        IDirect3DDevice7_Release(g_dev);
    if (g_zs)
        IDirectDrawSurface7_Release(g_zs);
    if (g_z)
        IDirectDrawSurface7_Release(g_z);
    if (g_d3d)
        IDirect3D7_Release(g_d3d);
    if (g_back)
        IDirectDrawSurface7_Release(g_back);
    if (g_clip)
        IDirectDrawClipper_Release(g_clip);
    if (g_primary)
        IDirectDrawSurface7_Release(g_primary);
    if (g_dd)
        IDirectDraw7_Release(g_dd);
    if (g_hwnd)
        DestroyWindow(g_hwnd);
}

/* ---------- eksperymenty ---------- */

static HRESULT draw(void)
{
    return IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLELIST, FVF_V, g_tri, 3, 0);
}

/* Lock celu: runtime oddaje bufor DrawPrimitives2, oryginał kończy listę. */
static void flush(void)
{
    DDSURFACEDESC2 d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL)))
        IDirectDrawSurface7_Unlock(g_back, NULL);
}

enum { K_RS, K_TSS, K_TEX };

/* Jeden eksperyment: stan = value, trójkąt, stan = poprzednia wartość, trójkąt. */
static void exp1(int kind, DWORD stage, DWORD state, DWORD value, const char *name)
{
    DWORD old = 0, m = g_exp++;
    LPDIRECTDRAWSURFACE7 oldtex = NULL, tex = (LPDIRECTDRAWSURFACE7)value;
    HRESULT hr1, hr2, d1, d2;

    if (kind == K_RS)
        IDirect3DDevice7_GetRenderState(g_dev, (D3DRENDERSTATETYPE)state, &old);
    else if (kind == K_TSS)
        IDirect3DDevice7_GetTextureStageState(g_dev, stage, (D3DTEXTURESTAGESTATETYPE)state, &old);
    else
        IDirect3DDevice7_GetTexture(g_dev, stage, &oldtex);
    mark(m);
    IDirect3DDevice7_BeginScene(g_dev);
    if (kind == K_RS)
        hr1 = IDirect3DDevice7_SetRenderState(g_dev, (D3DRENDERSTATETYPE)state, value);
    else if (kind == K_TSS)
        hr1 = IDirect3DDevice7_SetTextureStageState(g_dev, stage, (D3DTEXTURESTAGESTATETYPE)state, value);
    else
        hr1 = IDirect3DDevice7_SetTexture(g_dev, stage, tex);
    d1 = draw();
    if (kind == K_RS)
        hr2 = IDirect3DDevice7_SetRenderState(g_dev, (D3DRENDERSTATETYPE)state, old);
    else if (kind == K_TSS)
        hr2 = IDirect3DDevice7_SetTextureStageState(g_dev, stage, (D3DTEXTURESTAGESTATETYPE)state, old);
    else
        hr2 = IDirect3DDevice7_SetTexture(g_dev, stage, oldtex);
    d2 = draw();
    IDirect3DDevice7_EndScene(g_dev);
    flush();
    if (oldtex)
        IDirectDrawSurface7_Release(oldtex);
    out("%lu %s %s%lu %lu %08lx -> %08lx hr %08lx %08lx draw %08lx %08lx\r\n", m,
        kind == K_RS ? "RS" : kind == K_TSS ? "TSS" : "TEX", kind == K_RS ? "" : "s",
        kind == K_RS ? 0 : stage, state, kind == K_TEX ? 0 : value, kind == K_TEX ? 0 : old,
        (DWORD)hr1, (DWORD)hr2, (DWORD)d1, (DWORD)d2);
    out("  %lu nazwa %s\r\n", m, name);
    pump();
}

static void rs(D3DRENDERSTATETYPE s, DWORD v, const char *name)
{
    exp1(K_RS, 0, (DWORD)s, v, name);
}

static void tss(DWORD stage, D3DTEXTURESTAGESTATETYPE s, DWORD v, const char *name)
{
    exp1(K_TSS, stage, (DWORD)s, v, name);
}

static void set_rs(D3DRENDERSTATETYPE s, DWORD v)
{
    IDirect3DDevice7_SetRenderState(g_dev, s, v);
}

static void set_tss(DWORD st, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{
    IDirect3DDevice7_SetTextureStageState(g_dev, st, s, v);
}

/* Wartość wyjściowa całego urządzenia (stała dla wszystkich grup). */
static void baseline(void)
{
    set_rs(D3DRENDERSTATE_LIGHTING, FALSE);
    set_rs(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    set_rs(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
    set_rs(D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    set_rs(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
    set_rs(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    set_rs(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
    set_rs(D3DRENDERSTATE_DESTBLEND, D3DBLEND_ZERO);
    set_rs(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    set_rs(D3DRENDERSTATE_ALPHAFUNC, D3DCMP_ALWAYS);
    set_rs(D3DRENDERSTATE_ALPHAREF, 0);
    set_rs(D3DRENDERSTATE_FOGENABLE, FALSE);
    set_rs(D3DRENDERSTATE_SPECULARENABLE, FALSE);
    set_rs(D3DRENDERSTATE_DITHERENABLE, FALSE);
    set_rs(D3DRENDERSTATE_SHADEMODE, D3DSHADE_GOURAUD);
    set_rs(D3DRENDERSTATE_FILLMODE, D3DFILL_SOLID);
    set_rs(D3DRENDERSTATE_STENCILENABLE, FALSE);
    IDirect3DDevice7_SetTexture(g_dev, 0, g_mip);
    set_tss(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    set_tss(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    set_tss(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    set_tss(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    set_tss(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    set_tss(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    set_tss(0, D3DTSS_TEXCOORDINDEX, 0);
    set_tss(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    set_tss(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    set_tss(0, D3DTSS_MAGFILTER, D3DTFG_LINEAR);
    set_tss(0, D3DTSS_MINFILTER, D3DTFN_LINEAR);
    set_tss(0, D3DTSS_MIPFILTER, D3DTFP_POINT);
    IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
    set_tss(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    set_tss(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

/* Jednostka 1 włączona: MODULATE(TEXTURE, CURRENT) z teksturą 128x128. */
static void baseline_stage1(void)
{
    IDirect3DDevice7_SetTexture(g_dev, 1, g_tex1);
    set_tss(1, D3DTSS_COLOROP, D3DTOP_MODULATE);
    set_tss(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    set_tss(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    set_tss(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
    set_tss(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    set_tss(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    set_tss(1, D3DTSS_TEXCOORDINDEX, 1);
    set_tss(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    set_tss(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    set_tss(1, D3DTSS_MAGFILTER, D3DTFG_LINEAR);
    set_tss(1, D3DTSS_MINFILTER, D3DTFN_LINEAR);
    set_tss(1, D3DTSS_MIPFILTER, D3DTFP_NONE);
}

static const char *const g_cmp[] = { "", "NEVER", "LESS", "EQUAL", "LESSEQUAL", "GREATER",
                                     "NOTEQUAL", "GREATEREQUAL", "ALWAYS" };
static const char *const g_blend[] = { "", "ZERO", "ONE", "SRCCOLOR", "INVSRCCOLOR", "SRCALPHA",
                                       "INVSRCALPHA", "DESTALPHA", "INVDESTALPHA", "DESTCOLOR",
                                       "INVDESTCOLOR", "SRCALPHASAT", "BOTHSRCALPHA",
                                       "BOTHINVSRCALPHA" };
static const char *const g_sop[] = { "", "KEEP", "ZERO", "REPLACE", "INCRSAT", "DECRSAT",
                                     "INVERT", "INCR", "DECR" };
static const char *const g_top[] = { "", "DISABLE", "SELECTARG1", "SELECTARG2", "MODULATE",
                                     "MODULATE2X", "MODULATE4X", "ADD", "ADDSIGNED",
                                     "ADDSIGNED2X", "SUBTRACT", "ADDSMOOTH",
                                     "BLENDDIFFUSEALPHA", "BLENDTEXTUREALPHA",
                                     "BLENDFACTORALPHA", "BLENDTEXTUREALPHAPM",
                                     "BLENDCURRENTALPHA", "PREMODULATE",
                                     "MODULATEALPHA_ADDCOLOR", "MODULATECOLOR_ADDALPHA",
                                     "MODULATEINVALPHA_ADDCOLOR", "MODULATEINVCOLOR_ADDALPHA",
                                     "BUMPENVMAP", "BUMPENVMAPLUMINANCE", "DOTPRODUCT3" };
static const char *const g_ta[] = { "DIFFUSE", "CURRENT", "TEXTURE", "TFACTOR", "SPECULAR" };

static DWORD fbits(float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    return u.d;
}

static void sweep_rs(void)
{
    char n[64];
    DWORD i;

    rs(D3DRENDERSTATE_ZENABLE, D3DZB_FALSE, "ZENABLE FALSE");
    rs(D3DRENDERSTATE_ZENABLE, D3DZB_USEW, "ZENABLE USEW");
    rs(D3DRENDERSTATE_ZWRITEENABLE, FALSE, "ZWRITEENABLE FALSE");
    for (i = 1; i <= 8; i++) {
        wsprintfA(n, "ZFUNC %s", g_cmp[i]);
        rs(D3DRENDERSTATE_ZFUNC, i, n);
    }
    rs(D3DRENDERSTATE_ALPHATESTENABLE, TRUE, "ALPHATESTENABLE TRUE");
    set_rs(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    for (i = 1; i <= 8; i++) {
        wsprintfA(n, "ALPHAFUNC %s (test wl.)", g_cmp[i]);
        rs(D3DRENDERSTATE_ALPHAFUNC, i, n);
    }
    rs(D3DRENDERSTATE_ALPHAREF, 0x80, "ALPHAREF 0x80 (test wl.)");
    rs(D3DRENDERSTATE_ALPHAREF, 0xFF, "ALPHAREF 0xFF (test wl.)");
    set_rs(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    rs(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE, "ALPHABLENDENABLE TRUE");
    set_rs(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    for (i = 1; i <= 13; i++) {
        wsprintfA(n, "SRCBLEND %s (miesz. wl.)", g_blend[i]);
        rs(D3DRENDERSTATE_SRCBLEND, i, n);
    }
    for (i = 1; i <= 13; i++) {
        wsprintfA(n, "DESTBLEND %s (miesz. wl.)", g_blend[i]);
        rs(D3DRENDERSTATE_DESTBLEND, i, n);
    }
    set_rs(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    rs(D3DRENDERSTATE_CULLMODE, D3DCULL_CW, "CULLMODE CW");
    rs(D3DRENDERSTATE_CULLMODE, D3DCULL_CCW, "CULLMODE CCW");
    rs(D3DRENDERSTATE_SHADEMODE, D3DSHADE_FLAT, "SHADEMODE FLAT");
    rs(D3DRENDERSTATE_FILLMODE, D3DFILL_POINT, "FILLMODE POINT");
    rs(D3DRENDERSTATE_FILLMODE, D3DFILL_WIREFRAME, "FILLMODE WIREFRAME");
    rs(D3DRENDERSTATE_DITHERENABLE, TRUE, "DITHERENABLE TRUE");
    rs(D3DRENDERSTATE_SPECULARENABLE, TRUE, "SPECULARENABLE TRUE");
    rs(D3DRENDERSTATE_TEXTUREPERSPECTIVE, FALSE, "TEXTUREPERSPECTIVE FALSE");
    rs(D3DRENDERSTATE_COLORKEYENABLE, TRUE, "COLORKEYENABLE TRUE");
    rs(D3DRENDERSTATE_TEXTUREFACTOR, 0x12345678, "TEXTUREFACTOR 0x12345678");
    rs(D3DRENDERSTATE_ZBIAS, 1, "ZBIAS 1");
    rs(D3DRENDERSTATE_ZBIAS, 8, "ZBIAS 8");
    rs(D3DRENDERSTATE_ZBIAS, 16, "ZBIAS 16");
    rs(D3DRENDERSTATE_FOGENABLE, TRUE, "FOGENABLE TRUE");
    set_rs(D3DRENDERSTATE_FOGENABLE, TRUE);
    rs(D3DRENDERSTATE_FOGCOLOR, 0x00A0B0C0, "FOGCOLOR 0x00A0B0C0 (mgla wl.)");
    rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_LINEAR, "FOGTABLEMODE LINEAR (mgla wl.)");
    rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_EXP, "FOGTABLEMODE EXP (mgla wl.)");
    rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_EXP2, "FOGTABLEMODE EXP2 (mgla wl.)");
    set_rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_LINEAR);
    rs(D3DRENDERSTATE_FOGSTART, fbits(0.25f), "FOGSTART 0.25 (LINEAR)");
    rs(D3DRENDERSTATE_FOGEND, fbits(0.75f), "FOGEND 0.75 (LINEAR)");
    set_rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_EXP);
    rs(D3DRENDERSTATE_FOGDENSITY, fbits(0.5f), "FOGDENSITY 0.5 (EXP)");
    set_rs(D3DRENDERSTATE_FOGTABLEMODE, D3DFOG_NONE);
    rs(D3DRENDERSTATE_FOGVERTEXMODE, D3DFOG_LINEAR, "FOGVERTEXMODE LINEAR (mgla wl.)");
    set_rs(D3DRENDERSTATE_FOGENABLE, FALSE);
}

static void sweep_stencil(void)
{
    char n[64];
    DWORD i;

    if (!g_zs) {
        out("szablon: HAL nie zglasza bufora Z z szablonem albo nie dal go utworzyc\r\n");
        return;
    }
    if (FAILED(IDirectDrawSurface7_DeleteAttachedSurface(g_back, 0, g_z)) ||
        FAILED(IDirectDrawSurface7_AddAttachedSurface(g_back, g_zs)) ||
        FAILED(IDirect3DDevice7_SetRenderTarget(g_dev, g_back, 0))) {
        out("szablon: nie udalo sie podpiac bufora Z z szablonem\r\n");
        return;
    }
    out("szablon: bufor Z z szablonem podpiety\r\n");
    rs(D3DRENDERSTATE_STENCILENABLE, TRUE, "STENCILENABLE TRUE");
    set_rs(D3DRENDERSTATE_STENCILENABLE, TRUE);
    for (i = 1; i <= 8; i++) {
        wsprintfA(n, "STENCILFUNC %s", g_cmp[i]);
        rs(D3DRENDERSTATE_STENCILFUNC, i, n);
    }
    rs(D3DRENDERSTATE_STENCILREF, 0x5A, "STENCILREF 0x5A");
    rs(D3DRENDERSTATE_STENCILMASK, 0x3C, "STENCILMASK 0x3C");
    rs(D3DRENDERSTATE_STENCILWRITEMASK, 0xC3, "STENCILWRITEMASK 0xC3");
    for (i = 1; i <= 8; i++) {
        wsprintfA(n, "STENCILFAIL %s", g_sop[i]);
        rs(D3DRENDERSTATE_STENCILFAIL, i, n);
        wsprintfA(n, "STENCILZFAIL %s", g_sop[i]);
        rs(D3DRENDERSTATE_STENCILZFAIL, i, n);
        wsprintfA(n, "STENCILPASS %s", g_sop[i]);
        rs(D3DRENDERSTATE_STENCILPASS, i, n);
    }
    set_rs(D3DRENDERSTATE_STENCILENABLE, FALSE);
    IDirectDrawSurface7_DeleteAttachedSurface(g_back, 0, g_zs);
    IDirectDrawSurface7_AddAttachedSurface(g_back, g_z);
    IDirect3DDevice7_SetRenderTarget(g_dev, g_back, 0);
}

static void sweep_stage(DWORD st)
{
    char n[64];
    DWORD i, a, mods[3] = { 0, D3DTA_COMPLEMENT, D3DTA_ALPHAREPLICATE };

    for (i = 1; i <= 24; i++) {
        wsprintfA(n, "s%lu COLOROP %s", st, g_top[i]);
        tss(st, D3DTSS_COLOROP, i, n);
    }
    for (a = 0; a < 5; a++) {
        for (i = 0; i < 3; i++) {
            wsprintfA(n, "s%lu COLORARG1 %s%s", st, g_ta[a], i == 1 ? "|COMPLEMENT" : i == 2 ? "|ALPHAREPLICATE" : "");
            tss(st, D3DTSS_COLORARG1, a | mods[i], n);
            wsprintfA(n, "s%lu COLORARG2 %s%s", st, g_ta[a], i == 1 ? "|COMPLEMENT" : i == 2 ? "|ALPHAREPLICATE" : "");
            tss(st, D3DTSS_COLORARG2, a | mods[i], n);
        }
    }
    for (i = 1; i <= 24; i++) {
        wsprintfA(n, "s%lu ALPHAOP %s", st, g_top[i]);
        tss(st, D3DTSS_ALPHAOP, i, n);
    }
    for (a = 0; a < 5; a++) {
        for (i = 0; i < 2; i++) {
            wsprintfA(n, "s%lu ALPHAARG1 %s%s", st, g_ta[a], i ? "|COMPLEMENT" : "");
            tss(st, D3DTSS_ALPHAARG1, a | mods[i], n);
            wsprintfA(n, "s%lu ALPHAARG2 %s%s", st, g_ta[a], i ? "|COMPLEMENT" : "");
            tss(st, D3DTSS_ALPHAARG2, a | mods[i], n);
        }
    }
    for (i = 1; i <= 4; i++) {
        static const char *const ad[] = { "", "WRAP", "MIRROR", "CLAMP", "BORDER" };
        wsprintfA(n, "s%lu ADDRESSU %s", st, ad[i]);
        tss(st, D3DTSS_ADDRESSU, i, n);
        wsprintfA(n, "s%lu ADDRESSV %s", st, ad[i]);
        tss(st, D3DTSS_ADDRESSV, i, n);
    }
    wsprintfA(n, "s%lu BORDERCOLOR 0x11223344", st);
    tss(st, D3DTSS_BORDERCOLOR, 0x11223344, n);
    for (i = 1; i <= 5; i++) {
        wsprintfA(n, "s%lu MAGFILTER %lu", st, i);
        tss(st, D3DTSS_MAGFILTER, i, n);
    }
    for (i = 1; i <= 3; i++) {
        wsprintfA(n, "s%lu MINFILTER %lu", st, i);
        tss(st, D3DTSS_MINFILTER, i, n);
    }
    for (i = 1; i <= 3; i++) {
        wsprintfA(n, "s%lu MIPFILTER %lu", st, i);
        tss(st, D3DTSS_MIPFILTER, i, n);
    }
    wsprintfA(n, "s%lu MIPMAPLODBIAS 1.0", st);
    tss(st, D3DTSS_MIPMAPLODBIAS, fbits(1.0f), n);
    wsprintfA(n, "s%lu MIPMAPLODBIAS -1.0", st);
    tss(st, D3DTSS_MIPMAPLODBIAS, fbits(-1.0f), n);
    wsprintfA(n, "s%lu MAXMIPLEVEL 2", st);
    tss(st, D3DTSS_MAXMIPLEVEL, 2, n);
    wsprintfA(n, "s%lu MAXANISOTROPY 2", st);
    tss(st, D3DTSS_MAXANISOTROPY, 2, n);
    wsprintfA(n, "s%lu TEXCOORDINDEX %lu", st, st ^ 1);
    tss(st, D3DTSS_TEXCOORDINDEX, st ^ 1, n);
}

static void sweep_textures(void)
{
    static const DWORD sizes[][2] = { { 1, 1 }, { 8, 8 }, { 64, 32 }, { 32, 64 }, { 256, 8 },
                                      { 8, 256 }, { 512, 512 }, { 1024, 1024 }, { 2048, 1 },
                                      { 1, 2048 } };
    char n[64];
    int i;

    for (i = 0; i < g_ntexpf; i++) {
        if (!g_texf[i])
            continue;
        wsprintfA(n, "TEXTURE s0 format %d 64x64", i);
        exp1(K_TEX, 0, 0, (DWORD)g_texf[i], n);
    }
    for (i = 0; i < (int)(sizeof sizes / sizeof sizes[0]); i++) {
        LPDIRECTDRAWSURFACE7 t = NULL;
        HRESULT hr = make_tex(&g_texpf[g_rgb565], sizes[i][0], sizes[i][1], 1, &t);
        wsprintfA(n, "TEXTURE s0 565 %lux%lu", sizes[i][0], sizes[i][1]);
        if (FAILED(hr)) {
            out("%s: blad %08lx\r\n", n, (DWORD)hr);
            continue;
        }
        exp1(K_TEX, 0, 0, (DWORD)t, n);
        IDirectDrawSurface7_Release(t);
    }
    {
        LPDIRECTDRAWSURFACE7 t = NULL;
        if (SUCCEEDED(make_tex(&g_texpf[g_rgb565], 64, 64, 1, &t))) {
            exp1(K_TEX, 0, 0, 0, "TEXTURE s0 NULL");
            IDirectDrawSurface7_Release(t);
        }
    }
}

static int run(void)
{
    int i;

    baseline();
    /* rozgrzewka: pełny stan po utworzeniu urządzenia */
    for (i = 0; i < 2; i++) {
        mark(g_exp++);
        IDirect3DDevice7_BeginScene(g_dev);
        draw();
        draw();
        IDirect3DDevice7_EndScene(g_dev);
        flush();
    }
    out("%lu rozgrzewka\r\n", g_exp - 1);
    sweep_rs();
    baseline();
    sweep_stencil();
    baseline();
    sweep_stage(0);
    baseline();
    baseline_stage1();
    mark(g_exp++);
    IDirect3DDevice7_BeginScene(g_dev);
    draw();
    draw();
    IDirect3DDevice7_EndScene(g_dev);
    flush();
    out("%lu jednostka 1 wlaczona\r\n", g_exp - 1);
    sweep_stage(1);
    baseline();
    sweep_textures();
    mark(0);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\STATESWP.TXT";
    int code = 0;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("STATESWP, pierscien %s\r\n", bench_ring() ? "tak" : "nie");
    if (init() < 0 || run() < 0) {
        out("BLAD w kroku %d: hr = %08lx\r\n", g_step, (DWORD)g_hr);
        code = g_step ? g_step : 1;
    }
    out("eksperymentow: %lu\r\n", g_exp - 1000);
    cleanup();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
