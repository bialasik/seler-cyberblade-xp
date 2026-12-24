/*
 * glide2x.dll: tryb ekranu i bufory.
 *
 * Tak jak na Voodoo 3, gra dostaje ekran na wyłączność przez DirectDraw. Bufory koloru, Z i pamięć
 * tekstur to powierzchnie w pamięci karty. Zamiana buforów to zmiana początku obrazu (0x216C)
 * po narysowaniu klatki, przez gl/hw.c, jak Flip w ICD (docs/09).
 */
#include "g2.h"
#include <ddraw.h>
#include <ddrawi.h>
#include <d3d.h>
#include <math.h>

typedef HRESULT (WINAPI *PFN_DDCREATEEX)(GUID *, void **, REFIID, IUnknown *);

static struct {
    LPDIRECTDRAW7 dd;
    LPDIRECTDRAWSURFACE7 primary;
    DDPIXELFORMAT zpf;
    int have_z;
    DWORD p_off;                /* bufor ekranu Windows */
    HWND own;                   /* nasze okno, gdy gra nie podała swojego */
    int hw;                     /* tgl_hw_open udane */
    int novsync;                /* -1: nieznane */
    DWORD serial;               /* lista, w której skończyła się ostatnia klatka */
    unsigned long long last;    /* RDTSC ostatniej zamiany */
    DWORD hz;
    int sw, sh;                 /* tryb ekranu */
    int scaled;                 /* gra rysuje w innej rozdzielczości: klatka rozciągana do pres[] */
    struct g2_surf pres[2];
    int pback;                  /* pres[], do którego trafi następna klatka */
    int vga;                    /* na ekranie jest pulpit (g2_win_passthru) */
} w;

static HMODULE ddlib;
static int shots;                  /* zapisane klatki (shot=N) w całym procesie */
static WORD old_ramp[3][256];       /* rampa sprzed grSstWinOpen */
static WORD cur_ramp[3][256];
static int have_ramp;

static HRESULT WINAPI zbuf_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if (!w.have_z && (pf->dwFlags & DDPF_ZBUFFER) && pf->dwZBufferBitDepth == 16
        && !(pf->dwFlags & DDPF_STENCILBUFFER)) {
        w.zpf = *pf;
        w.have_z = 1;
    }
    return D3DENUMRET_OK;
}

/* Położenie powierzchni w pamięci karty: fpVidMem z opisu DirectDraw minus początek pamięci,
 * sprawdzone jednym słowem zapisanym przez adres z Lock (jak vid_offset w gl/surf.c). */
static int locate(struct g2_surf *s, const char *what)
{
    DDSURFACEDESC2 d;
    LPDIRECTDRAWSURFACE7 dds = s->dd;
    DWORD fb, size, vm, save, magic;
    volatile DWORD *a, *b;
    HRESULT r;
    int same;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    r = IDirectDrawSurface7_Lock(dds, NULL, &d, DDLOCK_WAIT | DDLOCK_NOSYSLOCK, NULL);
    if (r != DD_OK) {
        tgl_log("win: %s: Lock = %08lx", what, (DWORD)r);
        return 0;
    }
    s->mem = d.lpSurface;
    s->pitch = (DWORD)d.lPitch;
    IDirectDrawSurface7_Unlock(dds, NULL);
    if (!s->mem || !tgl_hw_fb(&fb, &size))
        return 0;
    vm = (DWORD)((LPDDRAWI_DDRAWSURFACE_INT)dds)->lpLcl->lpGbl->fpVidMem;
    if (vm < fb || vm - fb >= size || ((vm - fb) & 15) || IsBadReadPtr((void *)vm, 4)) {
        tgl_log("win: %s: %08lx poza pamięcią karty %08lx+%lx", what, vm, fb, size);
        return 0;
    }
    a = (volatile DWORD *)s->mem;
    b = (volatile DWORD *)vm;
    magic = 0x3DF51A7Eu ^ vm;
    save = *a;
    *a = magic;
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    same = *b == magic;
    *a = save;
    if (!same) {
        tgl_log("win: %s: %08lx nie pokrywa się z %08lx", what, vm, (DWORD)s->mem);
        return 0;
    }
    s->off = vm - fb;
    tgl_log("win: %s: w karcie %06lx, pitch %lu", what, s->off, s->pitch);
    return 1;
}

static int surface(struct g2_surf *s, int wd, int ht, int z, const char *what)
{
    DDSURFACEDESC2 d;
    LPDIRECTDRAWSURFACE7 dds = NULL;
    HRESULT r;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = (DWORD)wd;
    d.dwHeight = (DWORD)ht;
    if (z) {
        d.dwFlags |= DDSD_PIXELFORMAT;
        d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER;
        d.ddpfPixelFormat = w.zpf;
    } else {
        d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    }
    d.ddsCaps.dwCaps |= DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    r = IDirectDraw7_CreateSurface(w.dd, &d, &dds, NULL);
    if (r != DD_OK) {
        tgl_log("win: %s %dx%d = %08lx", what, wd, ht, (DWORD)r);
        return 0;
    }
    s->dd = dds;
    return locate(s, what);
}

int g2_win_extra(struct g2_surf *s, int wd, int ht, const char *what)
{
    return surface(s, wd, ht, 0, what) && s->pitch == 2048;
}

static void surf_free(struct g2_surf *s)
{
    if (s->dd)
        IDirectDrawSurface7_Release((LPDIRECTDRAWSURFACE7)s->dd);
    ZeroMemory(s, sizeof *s);
}

void g2_win_poke(int create)
{
    static struct g2_surf s;
    DDSURFACEDESC2 d;

    if (create) {
        surface(&s, 1024, 1024, 0, "próba");
        surf_free(&s);
        return;
    }
    if (!s.dd && !surface(&s, 1024, 64, 0, "próba"))
        return;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface7_Lock((LPDIRECTDRAWSURFACE7)s.dd, NULL, &d, DDLOCK_WAIT, NULL) == DD_OK)
        IDirectDrawSurface7_Unlock((LPDIRECTDRAWSURFACE7)s.dd, NULL);
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_SETCURSOR) {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcA(h, m, wp, lp);
}

/* Okno najwyższego poziomu tego procesu, którego wymaga tryb wyłączny. */
static HWND top_window(HWND h)
{
    DWORD pid = 0;
    WNDCLASSA c;

    if (!h || !IsWindow(h))
        h = GetActiveWindow();
    if (h)
        h = GetAncestor(h, GA_ROOT);
    if (h)
        GetWindowThreadProcessId(h, &pid);
    if (h && pid == GetCurrentProcessId())
        return h;
    ZeroMemory(&c, sizeof c);
    c.lpfnWndProc = wndproc;
    c.hInstance = GetModuleHandleA(NULL);
    c.lpszClassName = "TridGlideWnd";
    RegisterClassA(&c);
    w.own = CreateWindowExA(WS_EX_TOPMOST, c.lpszClassName, "", WS_POPUP | WS_VISIBLE, 0, 0,
                            GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL,
                            c.hInstance, NULL);
    return w.own;
}

/* .drv przyjmuje też 320x240, 512x384 i 640x400. Tryb, którego nie zna (np. 856x480), rysujemy poza
 * ekranem i rozciągamy do najbliższego większego. */
static const struct { short w, h; } scr[] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };

static HRESULT set_mode(int wd, int ht)
{
    HRESULT r = g2_cfg.scale && (wd < 640 || ht < 480)
              ? DDERR_INVALIDMODE : IDirectDraw7_SetDisplayMode(w.dd, (DWORD)wd, (DWORD)ht, 16, 0, 0);
    unsigned i;

    w.sw = wd;
    w.sh = ht;
    for (i = 0; r != DD_OK && i < sizeof scr / sizeof scr[0]; i++) {
        if (scr[i].w < wd || scr[i].h < ht || (scr[i].w == wd && scr[i].h == ht))
            continue;
        r = IDirectDraw7_SetDisplayMode(w.dd, (DWORD)scr[i].w, (DWORD)scr[i].h, 16, 0, 0);
        w.sw = scr[i].w;
        w.sh = scr[i].h;
    }
    w.scaled = r == DD_OK && (w.sw != wd || w.sh != ht);
    return r;
}

static int dd_open(HWND hwnd, int wd, int ht)
{
    PFN_DDCREATEEX create;
    DDSURFACEDESC2 d;
    LPDIRECT3D7 d3d;
    HRESULT r;

    if (!ddlib)
        ddlib = LoadLibraryA("DDRAW.DLL");
    create = ddlib ? (PFN_DDCREATEEX)(void (*)(void))GetProcAddress(ddlib, "DirectDrawCreateEx") : NULL;
    if (!create || create(NULL, (void **)&w.dd, &IID_IDirectDraw7, NULL) != DD_OK) {
        tgl_log("win: brak DirectDraw 7");
        w.dd = NULL;
        return 0;
    }
    r = IDirectDraw7_SetCooperativeLevel(w.dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    if (r != DD_OK) {
        tgl_log("win: SetCooperativeLevel(%08lx) = %08lx", (DWORD)hwnd, (DWORD)r);
        return 0;
    }
    r = set_mode(wd, ht);
    if (r != DD_OK) {
        tgl_log("win: tryb %dx%dx16 = %08lx", wd, ht, (DWORD)r);
        return 0;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    r = IDirectDraw7_CreateSurface(w.dd, &d, &w.primary, NULL);
    if (r != DD_OK) {
        tgl_log("win: powierzchnia główna = %08lx", (DWORD)r);
        w.primary = NULL;
        return 0;
    }
    if (IDirectDraw7_QueryInterface(w.dd, &IID_IDirect3D7, (void **)&d3d) == DD_OK) {
        IDirect3D7_EnumZBufferFormats(d3d, &IID_IDirect3DHALDevice, zbuf_cb, NULL);
        IDirect3D7_Release(d3d);
    }
    if (IDirectDraw7_GetMonitorFrequency(w.dd, &w.hz) != DD_OK || w.hz < 40 || w.hz > 200)
        w.hz = 60;
    return w.have_z;
}

/* Czy po oddaniu n bajtów zostanie miejsce na powierzchnie tekstur tworzone na żądanie (tex.c). */
static int spare_room(DWORD n)
{
    DDSCAPS2 c;
    DWORD total = 0, avail = 0;

    ZeroMemory(&c, sizeof c);
    c.dwCaps = DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    if (IDirectDraw7_GetAvailableVidMem(w.dd, &c, &total, &avail) != DD_OK)
        avail = 0;
    tgl_log("win: wolne %lu KB pamięci karty", avail >> 10);
    return avail >= n + (5u << 19);
}

int g2_win_open(HWND hwnd, int wd, int ht, int nbuf, int naux)
{
    struct g2_surf prim;
    int i;

    ZeroMemory(&w, sizeof w);
    w.novsync = -1;
    w.serial = ~0u;
    hwnd = top_window(hwnd);
    if (!dd_open(hwnd, wd, ht))
        goto fail;
    if (!tgl_hw_open())
        goto fail;
    w.hw = 1;
    ZeroMemory(&prim, sizeof prim);
    prim.dd = w.primary;
    if (!locate(&prim, "ekran"))
        goto fail;
    w.p_off = prim.off;
    g2.spare = g2.carry = 0;
    nbuf = nbuf < 2 ? 2 : nbuf > G2_BUFS ? G2_BUFS : nbuf;
    for (i = 0; i < nbuf; i++)
        if (!surface(&g2.cb[i], wd, ht, 0, "bufor koloru")) {
            if (i < 2)
                goto fail;
            break;
        }
    g2.nbuf = i;
    for (i = 0; w.scaled && i < 2; i++)
        if (!surface(&w.pres[i], w.sw, w.sh, 0, "bufor ekranu"))
            goto fail;
    for (i = 0; i < (w.scaled ? 2 : g2.nbuf); i++) {
        const struct g2_surf *s = w.scaled ? &w.pres[i] : &g2.cb[i];

        if (s->pitch != prim.pitch) {           /* obraz ma pitch trybu ekranu */
            tgl_log("win: pitch bufora %lu, ekranu %lu", s->pitch, prim.pitch);
            goto fail;
        }
    }
    g2.has_aux = 0;
    if (naux > 0) {
        if (!surface(&g2.z, wd, ht, 1, "bufor Z"))
            goto fail;
        g2.has_aux = 1;
    }
    for (i = 0; i < g2_cfg.tmus; i++)
        if (!surface(&g2.tm[i], 1024, 1024, 0, "pamięć TMU"))
            goto fail;
        else if (g2.tm[i].pitch != 2048) {
            tgl_log("win: pamięć TMU: pitch %lu zamiast 2048", g2.tm[i].pitch);
            goto fail;
        }
    if (!tgl_list_open()) {
        tgl_log("win: brak list komend");
        goto fail;
    }
    g2_watch(1);
    /* Z dwoma buforami klatka dłuższa niż odświeżenie czeka na następne: 24 ms robi się 33 ms. Trzeci to
     * zdejmuje, a gra dalej widzi swoje dwa (g2.carry). */
    if (g2.nbuf == 2 && g2_cfg.bufs == 3 && g2_cfg.vsync && !w.scaled && spare_room((DWORD)ht * prim.pitch)
        && surface(&g2.cb[2], wd, ht, 0, "trzeci bufor koloru") && g2.cb[2].pitch == prim.pitch) {
        g2.nbuf = 3;
        g2.spare = 1;
    }
    g2.w = wd;
    g2.h = ht;
    g2.front = 0;
    g2.back = 1;
    tgl_log("win: %dx%d na ekranie %dx%d, buforów %d, Z %d, %lu Hz", wd, ht, w.sw, w.sh, g2.nbuf, g2.has_aux, w.hz);
    return 1;
fail:
    g2_win_close();
    return 0;
}

static int ramp(WORD r[3][256], int set)
{
    HDC dc = GetDC(NULL);
    int ok = dc && (set ? SetDeviceGammaRamp(dc, r) : GetDeviceGammaRamp(dc, r));

    if (dc)
        ReleaseDC(NULL, dc);
    return ok;
}

/* Rampa jak na Voodoo: (i/255)^(1/gamma). GDI zapisuje ją do DAC w czasie powrotu pionowego. */
void g2_win_gamma(float gamma)
{
    FxU32 v[256];
    int i;

    if (gamma == g2.gamma || !w.dd)
        return;
    for (i = 0; i < 256; i++)
        v[i] = (FxU32)(pow(i / 255.0, 1.0 / gamma) * 255.0 + 0.5);
    g2_win_ramp(256, v, v, v);
    g2.gamma = gamma;
}

void g2_win_ramp(DWORD n, const FxU32 *r, const FxU32 *g, const FxU32 *b)
{
    const FxU32 *c[3] = { r, g, b };
    DWORD i;
    int k;

    if (!w.dd)
        return;
    if (!have_ramp)
        have_ramp = ramp(old_ramp, 0);
    for (k = 0; k < 3; k++)
        for (i = 0; i < n && i < 256; i++)
            cur_ramp[k][i] = (WORD)((c[k][i] > 255 ? 255 : c[k][i]) * 257);
    if (!ramp(cur_ramp, 1))
        g2_once(12, "win: SetDeviceGammaRamp odmówiło");
    g2.gamma = -1.f;                            /* rampa własna gry */
}

static void gamma_restore(void)
{
    if (have_ramp && g2.gamma != 0)
        ramp(old_ramp, 1);
    have_ramp = 0;
    g2.gamma = 0;
}

/* Klatka z bufora gry do wolnego bufora ekranu. */
static void stretch(const struct g2_surf *s)
{
    g2_cb_stretch(&w.pres[w.pback], w.sw, w.sh, s, g2.w, g2.h, 1);
    w.pback = !w.pback;
}

/* Jasność ze zmiennych sterownika 3dfx: ustawia je .bat gry (Pandemonium: SST_RGAMMA=1.0). */
static float env_gamma(const char *name, float def)
{
    char b[16];
    DWORD n = GetEnvironmentVariableA(name, b, sizeof b);
    float v = n && n < sizeof b ? (float)atof(b) : 0;

    return v >= 0.1f && v <= 10.f ? v : def;
}

static void first_gamma(void)
{
    static const char *const name[3] = { "SST_RGAMMA", "SST_GGAMMA", "SST_BGAMMA" };
    float all = env_gamma("SST_GAMMA", 1.3f), c[3];
    FxU32 v[3][256];
    int k, i;

    for (k = 0; k < 3; k++)
        c[k] = env_gamma(name[k], all);
    if (g2_cfg.gamma || (c[0] == c[1] && c[1] == c[2])) {
        g2_win_gamma(!g2_cfg.gamma ? c[0] : g2_cfg.gamma < 10 ? 0.1f : (float)g2_cfg.gamma / 100.f);
        return;
    }
    for (k = 0; k < 3; k++)
        for (i = 0; i < 256; i++)
            v[k][i] = (FxU32)(pow(i / 255.0, 1.0 / c[k]) * 255.0 + 0.5);
    g2_win_ramp(256, v[0], v[1], v[2]);
}

/* Pierwszy obraz: wołane po wyczyszczeniu buforów. */
void g2_win_show(void)
{
    first_gamma();
    if (w.scaled)
        stretch(&g2.cb[g2.front]);
    g2_sync();
    tgl_hw_set_start(w.scaled ? w.pres[!w.pback].off : g2.cb[g2.front].off);
    g2.t0 = GetTickCount();
}

/* Karta Voodoo 1 przepuszcza obraz zwykłej karty, gdy gra o to poprosi: pokazuje tak okna i menu Windows.
 * Nasz odpowiednik to początek obrazu na powierzchni GDI, w tym samym trybie ekranu. */
void g2_win_passthru(int ours)
{
    if (!w.hw || w.vga == !ours)
        return;
    tgl_log("win: na ekranie %s", ours ? "obraz gry" : "pulpit");
    g2_sync();
    w.vga = !ours;
    if (w.own)
        ShowWindow(w.own, ours ? SW_SHOWNA : SW_HIDE);
    if (have_ramp)
        ramp(ours ? cur_ramp : old_ramp, 1);
    tgl_hw_set_start(w.vga ? w.p_off : w.scaled ? w.pres[!w.pback].off : g2.cb[g2.front].off);
}

static void vsync(int on)
{
    if (w.novsync != !on) {
        tgl_hw_novsync(!on);
        w.novsync = !on;
    }
}

void g2_win_close(void)
{
    int i;

    gamma_restore();
    if (w.hw) {
        if (tgl_list.ok) {
            tgl_list_sync();
            tgl_hw_set_start(w.p_off);
        }
        if (w.novsync >= 0)
            tgl_hw_novsync(0);
        g2_watch(0);
        tgl_hw_close();
        w.hw = 0;
    }
    for (i = 0; i < G2_BUFS; i++)
        surf_free(&g2.cb[i]);
    surf_free(&w.pres[0]);
    surf_free(&w.pres[1]);
    surf_free(&g2.z);
    surf_free(&g2.stage);
    surf_free(&g2.xc);
    surf_free(&g2.zcopy);
    g2.zread = 0;
    for (i = 0; i < G2_TMUS; i++)
        surf_free(&g2.tm[i]);
    if (w.primary)
        IDirectDrawSurface7_Release(w.primary);
    if (w.dd) {
        IDirectDraw7_RestoreDisplayMode(w.dd);
        IDirectDraw7_SetCooperativeLevel(w.dd, NULL, DDSCL_NORMAL);
        IDirectDraw7_Release(w.dd);
    }
    if (w.own)
        DestroyWindow(w.own);
    ZeroMemory(&w, sizeof w);
}

/* Koniec procesu bez grSstWinClose: DirectDraw może już nie istnieć, więc tylko układ. */
void g2_win_detach(void)
{
    if (!w.hw)
        return;
    if (tgl_list.ok) {
        tgl_list_sync();
        tgl_hw_set_start(w.p_off);
    }
    if (w.novsync >= 0)
        tgl_hw_novsync(0);
    g2_watch(0);
    tgl_hw_close();
    w.hw = 0;
    gamma_restore();
}

/* Klatka do pliku diagnostycznego: numer, szerokość, wysokość i piksele RGB565 (tests/shots.py). */
static void shot(void)
{
    struct { DWORD frame; WORD w, h; } hd = { g2.frame, (WORD)(w.scaled ? w.sw : g2.w), (WORD)(w.scaled ? w.sh : g2.h) };
    const struct g2_surf *s = w.scaled ? &w.pres[!w.pback] : &g2.cb[g2.back];
    HANDLE f = CreateFileA(TGL_DIR "\\GLSHOT.IMG", GENERIC_WRITE, 0, NULL, shots ? OPEN_ALWAYS : CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD n;
    int y;
    static WORD row[2048];

    if (f == INVALID_HANDLE_VALUE)
        return;
    g2_sync();
    SetFilePointer(f, 0, NULL, FILE_END);
    WriteFile(f, &hd, sizeof hd, &n, NULL);
    for (y = 0; y < hd.h; y++) {
        CopyMemory(row, s->mem + (DWORD)y * s->pitch, (size_t)hd.w * 2);
        WriteFile(f, row, (DWORD)hd.w * 2, &n, NULL);
    }
    CloseHandle(f);
    shots++;
}

/* Zamiana buforów: g2.back idzie na ekran. interval: ile odświeżeń trwa klatka (0: bez czekania).
 * Procesor wyprzedza układ najwyżej o klatkę (jak present_throttle w gl/surf.c). */
void g2_win_swap(int interval, int bufs)
{
    g2_cb_post();
    if (w.scaled)
        stretch(&g2.cb[g2.back]);
    if (g2_cfg.shot > 0 && shots < 12 && g2.frame % (DWORD)g2_cfg.shot == (DWORD)g2_cfg.shot - 1)
        shot();
    vsync(interval > 0);
    if (interval > 1 && w.last) {
        unsigned long long lim = tgl_cyc_ms() * 1000 / w.hz * (unsigned)(interval - 1);
        while (tgl_tsc() - w.last < lim)
            Sleep(1);
    }
    tgl_list_take();
    if (tgl_list.serial == w.serial && tgl_list.p != tgl_list.base)
        tgl_list_flush();
    tgl_flip_bufs = w.scaled ? 2 : bufs;
    if (!w.vga)
        tgl_list_flip_after(w.scaled ? w.pres[!w.pback].off : g2.cb[g2.back].off);
    w.serial = tgl_list.serial;
    tgl_list_kick_idle();
    if (!w.vga)
        tgl_flip_watch();
    tgl_prof_frame();
    tgl_list_handoff();
    w.last = tgl_tsc();
}

int g2_win_vblank(void)
{
    WINBOOL b = FALSE;

    return w.dd && IDirectDraw7_GetVerticalBlankStatus(w.dd, &b) == DD_OK && b;
}

DWORD g2_win_line(void)
{
    DWORD l = 0;

    return w.dd && IDirectDraw7_GetScanLine(w.dd, &l) == DD_OK ? l : 0;
}
