/*
 * BLTTEX.EXE: tekstury wgrywane przez DirectDraw Blt z pamięci systemowej w trakcie klatki (opcja texblt HAL-a, docs/46).
 *
 *   BLTTEX [plik_wyników] [sekundy] [opcje] [ziarno]
 *
 * Wyniki domyślnie w C:\TRIDTEST\BLTTEX.TXT. Opcje to jedno słowo z liter:
 *   c   losowa gra z kontrolą obrazu (domyślnie): ekran to 20x15 pól, każde pokazuje jedną z 28 tekstur, a program wie, jaki
 *       kolor ma mieć każdy z 64 bloków pola. Między polami losowo: wgranie całej tekstury albo prostokąta, Lock z kontrolą
 *       treści, kopia tekstury w pamięci karty, zniszczenie i utworzenie od nowa, tekstura na drugim stopniu, Clear;
 *   t   czas klatki w układzie jak w Half-Life: 3 tekstury 128x128 wgrywane w środku klatki i używane w każdej klatce;
 *       obok to samo bez wgrywania i z wgrywaniem przed klatką;
 *   k   tekstury z obiektem przycinania: lista z jednym prostokątem na całą teksturę (tak podaje Blt Half-Life) albo z dwoma;
 *   w   w oknie na pulpicie zamiast pełnego ekranu 640x480x16;
 *   l   po utracie powierzchni (pełnoekranowy DOS, tools/tecra/dosswitch.py) czeka, odtwarza je i gra dalej, jak robią to
 *       gry; zapisuje, kiedy ekran miał DOS, a układ stał. Bez l utrata kończy program z błędem.
 *
 * Kod wyjścia: 0 = bez pomyłek, 1 = złe piksele, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include <ddrawi.h>
#include <d3d.h>
#include "gpureset.h"

#define W 640
#define H 480
#define CELL 32
#define NT 28
#define CHECK(n, x) do { g_step = (n); g_hr = (x); if (FAILED(g_hr)) return -1; } while (0)

typedef struct TLV { float x, y, z, rhw; DWORD color; float u, v; } TLV;
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

static HWND g_hwnd;
static int g_windowed, g_clipped, g_step, g_again;
static HRESULT g_hr;
static LPDIRECTDRAW7 g_dd;
static LPDIRECT3D7 g_d3d;
static LPDIRECT3DDEVICE7 g_dev;
static LPDIRECTDRAWSURFACE7 g_primary, g_back, g_heavy, g_copy;
static LPDIRECTDRAWCLIPPER g_clip, g_texclip[2];    /* g_texclip: 256x256 w jednym i w dwóch prostokątach */
static DDPIXELFORMAT g_pf;
static int g_have;
static struct { LPDIRECTDRAWSURFACE7 s; DWORD size; WORD c[64]; } g_t[NT];
static LPDIRECTDRAWSURFACE7 g_sys[4];       /* 32, 64, 128, 256 */
static WORD g_want[W / CELL * (H / CELL)][64];
static BYTE g_drawn[W / CELL * (H / CELL)];
static volatile LONG g_beat;                /* rośnie z każdą klatką */
static volatile int g_dos;                  /* opcja l: w tej klatce DOS miał pamięć VGA (dos()) */
static DWORD g_rnd, g_skipped, g_black, g_lost, g_bad, g_locks, g_lockbad, g_full, g_part, g_new, g_copies;

/* Gdy G+0x56 ma bit 10 (pamięć VGA u DOS-a) albo 0, DrawPrimitives2 i Blt zwracają sukces, ale nic nie robią, także
 * w oryginale. Klatka, w której to się zdarzyło, nie ma się zgadzać; nie jest błędem. */
static int dos(void)
{
    if (g_again && gpu && gpu_lost())
        g_dos = 1;
    return g_dos;
}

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

static HRESULT CALLBACK tex_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    if ((pf->dwFlags & DDPF_RGB) && !(pf->dwFlags & DDPF_ALPHAPIXELS) && pf->dwRGBBitCount == 16 && pf->dwGBitMask == 0x7E0) {
        g_pf = *pf;
        g_have = 1;
        return D3DENUMRET_CANCEL;
    }
    return D3DENUMRET_OK;
}

static HRESULT surface(LPDIRECTDRAWSURFACE7 *s, DWORD size, DWORD caps)
{
    DDSURFACEDESC2 d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = size;
    d.ddsCaps.dwCaps = caps;
    d.ddpfPixelFormat = g_pf;
    return IDirectDraw7_CreateSurface(g_dd, &d, s, NULL);
}

static int sys_of(DWORD size)
{
    return size == 32 ? 0 : size == 64 ? 1 : size == 128 ? 2 : 3;
}

/* Bloki bx0..bx1, by0..by1 (z 8x8) dostają nowe kolory i trafiają do karty przez Blt. */
static int update(int t, DWORD bx0, DWORD by0, DWORD bx1, DWORD by1)
{
    DWORD size = g_t[t].size, b = size / 8, x, y;
    LPDIRECTDRAWSURFACE7 s = g_sys[sys_of(size)];
    DDSURFACEDESC2 d;
    RECT r = { (LONG)(bx0 * b), (LONG)(by0 * b), (LONG)(bx1 * b), (LONG)(by1 * b) };

    for (y = by0; y < by1; y++)
        for (x = bx0; x < bx1; x++)
            g_t[t].c[y * 8 + x] = (WORD)rnd(65536);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(50, IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_WAIT, NULL));
    for (y = by0 * b; y < by1 * b; y++) {
        WORD *row = (WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (x = bx0 * b; x < bx1 * b; x++)
            row[x] = g_t[t].c[y / b * 8 + x / b];
    }
    IDirectDrawSurface7_Unlock(s, NULL);
    dos();
    CHECK(51, IDirectDrawSurface7_Blt(g_t[t].s, &r, s, &r, DDBLT_WAIT, NULL));
    dos();
    return 0;
}

static int clippers(void)
{
    struct { RGNDATAHEADER h; RECT r[2]; } g;
    int i;

    for (i = 0; i < 2; i++) {
        ZeroMemory(&g, sizeof g);
        g.h.dwSize = sizeof g.h;
        g.h.iType = RDH_RECTANGLES;
        g.h.nCount = (DWORD)i + 1;
        g.h.nRgnSize = g.h.nCount * sizeof(RECT);
        SetRect(&g.h.rcBound, 0, 0, 256, 256);
        SetRect(&g.r[0], 0, 0, i ? 16 : 256, 256);
        SetRect(&g.r[1], 16, 0, 256, 256);
        CHECK(18, IDirectDraw7_CreateClipper(g_dd, 0, &g_texclip[i], NULL));
        CHECK(19, IDirectDrawClipper_SetClipList(g_texclip[i], (LPRGNDATA)&g, 0));
    }
    return 0;
}

static int create(int t)
{
    g_t[t].size = 32u << (rnd(8) ? rnd(3) : 3);
    CHECK(52, surface(&g_t[t].s, g_t[t].size, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM));
    if (g_clipped)
        CHECK(56, IDirectDrawSurface7_SetClipper(g_t[t].s, g_texclip[!rnd(4)]));
    return update(t, 0, 0, 8, 8);
}

static int quad(float x, float y, float w, float h, float uv, DWORD color)
{
    TLV v[4];
    int i;

    for (i = 0; i < 4; i++) {
        v[i].x = x + (i & 1 ? w : 0);
        v[i].y = y + (i & 2 ? h : 0);
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = color;
        v[i].u = i & 1 ? uv : 0;
        v[i].v = i & 2 ? uv : 0;
    }
    CHECK(60, IDirect3DDevice7_DrawPrimitive(g_dev, D3DPT_TRIANGLESTRIP, FVF, v, 4, 0));
    return 0;
}

static void stage(int n, int op, int filter)
{
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_COLOROP, op);
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_COLORARG2, n ? D3DTA_CURRENT : D3DTA_DIFFUSE);
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_TEXCOORDINDEX, 0);
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_MINFILTER, filter ? D3DTFN_LINEAR : D3DTFN_POINT);
    IDirect3DDevice7_SetTextureStageState(g_dev, n, D3DTSS_MAGFILTER, filter ? D3DTFG_LINEAR : D3DTFG_POINT);
}

/* Praca dla układu: n prostokątów na cały ekran z teksturą i mieszaniem. */
static int heavy(int n)
{
    IDirect3DDevice7_SetTexture(g_dev, 0, g_heavy);
    IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
    stage(0, D3DTOP_MODULATE, 1);
    IDirect3DDevice7_SetTextureStageState(g_dev, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    while (n--)
        if (quad(0, 0, W, H, 3.0f, 0x80808080u) < 0)
            return -1;
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    return 0;
}

static int lock_check(int t, int change)
{
    DWORD b = g_t[t].size / 8, i;
    DDSURFACEDESC2 d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(53, IDirectDrawSurface7_Lock(g_t[t].s, NULL, &d, DDLOCK_WAIT, NULL));
    for (i = 0; i < 64; i++) {
        WORD *p = (WORD *)((BYTE *)d.lpSurface + (i / 8 * b + b / 2) * d.lPitch) + i % 8 * b + b / 2;
        if (*p != g_t[t].c[i])
            g_lockbad++;
    }
    if (change) {                           /* jeden blok zapisany wprost */
        DWORD x, y;
        i = rnd(64);
        g_t[t].c[i] = (WORD)rnd(65536);
        for (y = 0; y < b; y++)
            for (x = 0; x < b; x++)
                ((WORD *)((BYTE *)d.lpSurface + (i / 8 * b + y) * d.lPitch))[i % 8 * b + x] = g_t[t].c[i];
    }
    IDirectDrawSurface7_Unlock(g_t[t].s, NULL);
    g_locks++;
    return 0;
}

/* Tekstura przez Blt w pamięci karty do zwykłej powierzchni i kontrola kopii. */
static int copy_check(int t)
{
    DWORD b = g_t[t].size / 8, i;
    RECT r = { 0, 0, (LONG)g_t[t].size, (LONG)g_t[t].size };
    DDSURFACEDESC2 d;

    CHECK(54, IDirectDrawSurface7_Blt(g_copy, &r, g_t[t].s, &r, DDBLT_WAIT, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(55, IDirectDrawSurface7_Lock(g_copy, NULL, &d, DDLOCK_WAIT, NULL));
    for (i = 0; i < 64; i++)
        if (((WORD *)((BYTE *)d.lpSurface + (i / 8 * b + b / 2) * d.lPitch))[i % 8 * b + b / 2] != g_t[t].c[i])
            g_lockbad++;
    IDirectDrawSurface7_Unlock(g_copy, NULL);
    g_copies++;
    return 0;
}

static int cell(int j, int t, int second)
{
    int other = (int)rnd(NT);

    IDirect3DDevice7_SetTexture(g_dev, 0, g_t[second ? other : t].s);
    stage(0, D3DTOP_SELECTARG1, 0);
    if (second) {
        IDirect3DDevice7_SetTexture(g_dev, 1, g_t[t].s);
        stage(1, D3DTOP_SELECTARG1, 0);
    } else {
        IDirect3DDevice7_SetTextureStageState(g_dev, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    }
    CopyMemory(g_want[j], g_t[t].c, sizeof g_want[j]);
    g_drawn[j] = 1;
    dos();
    return quad((float)(j % (W / CELL) * CELL), (float)(j / (W / CELL) * CELL), CELL, CELL, 1.0f, 0xFFFFFFFFu);
}

static int near565(WORD a, WORD b)
{
    int r = (a >> 11) - (b >> 11), g = (a >> 5 & 63) - (b >> 5 & 63), l = (a & 31) - (b & 31);
    return r >= -1 && r <= 1 && g >= -2 && g <= 2 && l >= -1 && l <= 1;
}

static DWORD g_start;                       /* opcja l: początek gry */

/* Początek klatki: po oddaniu pamięci VGA tekstury od nowa, bo ich wgrania też mogły przepaść. */
static int dos_over(void)
{
    int i;

    while (dos()) {
        if (*(volatile DWORD *)(gpu->g_flat + TRIDICD_G_FLAGS56) & 1)
            return 0;                       /* DOS ma cały ekran: następne wywołanie zgłosi utratę */
        if (gpu_lost()) {
            Sleep(5);
            continue;
        }
        g_dos = 0;
        for (i = 0; i < NT; i++)
            if (update(i, 0, 0, 8, 8) < 0)
                return -1;
    }
    return 0;
}

static int verify(DWORD frame)
{
    DDSURFACEDESC2 d;
    int j, i, bad, fields = 0, again = 0, skip = dos();

retry:
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(61, IDirectDrawSurface7_Lock(g_back, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    for (j = 0; j < W / CELL * (H / CELL); j++) {
        if (!g_drawn[j])
            continue;
        for (i = bad = 0; i < 64; i++) {
            DWORD x = (DWORD)(j % (W / CELL) * CELL + i % 8 * 4 + 2), y = (DWORD)(j / (W / CELL) * CELL + i / 8 * 4 + 2);
            WORD p = ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x];
            if (!near565(p, g_want[j][i])) {
                if (!bad++ && !skip && (frame || !g_lost) && g_bad < 20 && !again && (!g_again || !fields))
                    out("klatka %lu pole %d blok %d: jest %04x, ma byc %04x\r\n", frame, j, i, p, g_want[j][i]);
            }
        }
        fields += bad != 0;
    }
    IDirectDrawSurface7_Unlock(g_back, NULL);
    if (skip) {
        g_skipped++;
        out("%6lu ms: klatka %lu, pamiec VGA u DOS-a, niedorysowanych pol %d\r\n", GetTickCount() - g_start, frame, fields);
        return 0;
    }
    if (fields && !frame && g_lost && !g_windowed) {
        g_black++;                          /* w pełnym ekranie pierwsza klatka po powrocie jest czarna, także w oryginale */
        return 0;
    }
    if (!again)
        g_bad += (DWORD)fields;
    if (g_again && (fields || again)) {     /* zgubione czy spóźnione? */
        out("%6lu ms: klatka %lu, zlych pol %d%s\r\n", GetTickCount() - g_start, frame, fields, again ? " po 200 ms" : "");
        if (!again++) {
            fields = 0;
            Sleep(200);
            goto retry;
        }
    }
    return 0;
}

static int present(void)
{
    if (g_windowed) {
        POINT p = { 0, 0 };
        RECT r;
        ClientToScreen(g_hwnd, &p);
        SetRect(&r, p.x, p.y, p.x + W, p.y + H);
        CHECK(62, IDirectDrawSurface7_Blt(g_primary, &r, g_back, NULL, DDBLT_WAIT, NULL));
    } else {
        CHECK(63, IDirectDrawSurface7_Flip(g_primary, NULL, DDFLIP_WAIT | DDFLIP_NOVSYNC));
    }
    pump();
    return 0;
}

static int game(DWORD secs)
{
    LONGLONG t0 = now();
    DWORD frames = 0, checked = 0, cells = 0;
    int j, k, t;

    while (us(now() - t0) / 1000 < secs * 1000) {
        int per = 1 + (int)rnd(12), check = rnd(6) == 0, work = (int)rnd(8);
        check |= g_again && frames < 4;     /* pierwsze klatki po powrocie zawsze */
        if (dos_over() < 0)
            return -1;
        ZeroMemory(g_drawn, sizeof g_drawn);
        CHECK(64, IDirect3DDevice7_BeginScene(g_dev));
        if (heavy(work) < 0)
            return -1;
        for (j = 0; j < W / CELL * (H / CELL); j++) {
            if (!rnd(per + 3)) {
                t = (int)(rnd(3) ? rnd(6) : rnd(NT));       /* kilka tekstur często, reszta rzadko */
                if (rnd(4)) {
                    if (update(t, 0, 0, 8, 8) < 0)
                        return -1;
                    g_full++;
                } else {
                    DWORD x = rnd(8), y = rnd(8);
                    if (update(t, x, y, x + 1 + rnd(8 - x), y + 1 + rnd(8 - y)) < 0)
                        return -1;
                    g_part++;
                }
            }
            if (!rnd(6))
                continue;                   /* pole zostaje puste */
            if (cell(j, (int)(rnd(2) ? rnd(6) : rnd(NT)), !rnd(4)) < 0)
                return -1;
            cells++;
        }
        if (!rnd(12)) {
            D3DRECT r = { { 0 }, { 0 }, { W }, { 8 } };
            for (k = 0; k < W / CELL; k++)
                g_drawn[k] = 0;
            CHECK(65, IDirect3DDevice7_Clear(g_dev, 1, &r, D3DCLEAR_TARGET, 0, 1.0f, 0));
            if (update((int)rnd(NT), 0, 0, 8, 8) < 0)
                return -1;
        }
        CHECK(66, IDirect3DDevice7_EndScene(g_dev));
        if (check) {
            if (verify(frames) < 0)
                return -1;
            checked++;
        }
        if (present() < 0)
            return -1;
        g_beat++;
        frames++;
        if (dos())
            continue;
        if (!rnd(40) && lock_check((int)rnd(NT), (int)rnd(2)) < 0)
            return -1;
        if (!rnd(60) && copy_check((int)rnd(NT)) < 0)
            return -1;
        if (!rnd(25)) {
            t = (int)rnd(NT);
            IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
            IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
            IDirectDrawSurface7_Release(g_t[t].s);
            if (create(t) < 0)
                return -1;
            g_new++;
        }
    }
    if (dos_over() < 0)
        return -1;
    for (t = 0; t < NT; t++)
        if (lock_check(t, 0) < 0)
            return -1;
    out("klatek %lu, sprawdzonych %lu, pol %lu; wgran calych %lu, czesci %lu, nowych tekstur %lu, Lock %lu, kopii %lu\r\n",
        frames, checked, cells, g_full, g_part, g_new, g_locks, g_copies);
    out("zlych pol %lu, zlych blokow przy Lock i kopii %lu\r\n", g_bad, g_lockbad);
    return 0;
}

/* Jedna klatka jak w Half-Life: ok. 160 wywołań; when: 0 bez wgrywania, 1 w środku klatki, 2 przed klatką. */
static int hl_frame(int when)
{
    int i, k;

    if (when == 2)
        for (i = 0; i < 3; i++)
            if (update(i, 0, 0, 8, 8) < 0)
                return -1;
    CHECK(70, IDirect3DDevice7_BeginScene(g_dev));
    if (heavy(3) < 0)
        return -1;
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 40; k++)
            if (cell((int)((i * 40 + k) % 300), k % 3, 0) < 0)
                return -1;
        if (when == 1 && update(i, 0, 0, 8, 8) < 0)
            return -1;
        if (heavy(2) < 0)
            return -1;
    }
    for (k = 0; k < 30; k++)
        if (cell(150 + k, k % 3, 0) < 0)
            return -1;
    CHECK(71, IDirect3DDevice7_EndScene(g_dev));
    return present();
}

static int timing(DWORD secs)
{
    static const char *const names[3] = { "bez wgrywania", "wgrywanie w srodku klatki", "wgrywanie przed klatka" };
    int when, i;

    for (i = 0; i < 3; i++) {
        IDirectDrawSurface7_Release(g_t[i].s);
        g_t[i].size = 128;
        CHECK(72, surface(&g_t[i].s, 128, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM));
        if (g_clipped)
            CHECK(73, IDirectDrawSurface7_SetClipper(g_t[i].s, g_texclip[0]));
        if (update(i, 0, 0, 8, 8) < 0)
            return -1;
    }
    for (when = 0; when < 3; when++) {
        LONGLONG t0 = now();
        DWORD n = 0, total;
        do {
            if (hl_frame(when) < 0)
                return -1;
            n++;
        } while ((total = us(now() - t0)) / 1000 < secs * 1000 / 3);
        out("%s: %lu.%02lu ms na klatke (%lu klatek)\r\n", names[when], total / n / 1000, total / n % 1000 / 10, n);
    }
    return 0;
}

/* ---------- opcja l ---------- */

static DWORD g_present;

/* Co 20 ms: kiedy ekran ma DOS (G+0x56) i czy program w tym czasie rysuje; tylko odczyt. */
static DWORD WINAPI watch(LPVOID p)
{
    DWORD was = 0, t0 = 0, stall = GetTickCount();
    LONG beat = g_beat, at = 0;

    (void)p;
    (void)gpu_reset;                        /* tylko patrzymy */
    for (;; Sleep(20)) {
        DWORD f, t = GetTickCount();
        if (!gpu && !gpu_open())
            continue;
        f = *(volatile DWORD *)(gpu->g_flat + TRIDICD_G_FLAGS56) & TRIDICD_F56_LOST;
        if (f != was) {
            if (!was)
                t0 = t, at = g_beat;
            out("%6lu ms: flagi ekranu %03lx -> %03lx", t - g_start, was, f);
            if (!f)
                out(", DOS mial ekran %lu ms, klatek w tym czasie %ld", t - t0, g_beat - at);
            out("\r\n");
            was = f;
            stall = t;                      /* pod DOS-em stał też ten wątek */
        }
        if (beat != g_beat || f)
            beat = g_beat, stall = t;
        else if (t - stall > 3000 && !gpu_lost()) {
            out("%6lu ms: brak klatek od 3 s, 2120 %08lx 2370 %08lx 2800 %08lx, uklad stoi: %d\r\n", t - g_start,
                gpu_rd(TRIDICD_R_STATUS), gpu_rd(TRIDICD_R_LIST), gpu_rd(TRIDICD_R_ENGINE), gpu_stuck());
            stall = t;
        }
    }
    return 0;
}

/* Powierzchnie przepadły: poczekać, aż DirectDraw je odda, odtworzyć i wgrać tekstury od nowa. Urządzenie zostaje. */
static DWORD vram(LPDIRECTDRAWSURFACE7 s)
{
    LPDDRAWI_DDRAWSURFACE_INT i = (LPDDRAWI_DDRAWSURFACE_INT)s;
    return i && i->lpLcl ? (DWORD)i->lpLcl->lpGbl->fpVidMem : 0;
}

static int recover(void)
{
    DWORD t0 = GetTickCount();
    HRESULT why = g_hr, hr;
    int i;

    IDirect3DDevice7_EndScene(g_dev);
    out("%6lu ms: ekran %08lx, bufor %08lx\r\n", t0 - g_start, vram(g_primary), vram(g_back));
    out("%6lu ms: krok %d, hr %08lx\r\n", t0 - g_start, g_step, (DWORD)why);
    while (FAILED(hr = IDirectDraw7_TestCooperativeLevel(g_dd)) || FAILED(hr = IDirectDraw7_RestoreAllSurfaces(g_dd))) {
        if (GetTickCount() - t0 > 60000) {
            out("nie wraca: %08lx\r\n", (DWORD)hr);
            return -1;
        }
        if (!g_windowed && hr == DDERR_NOEXCLUSIVEMODE && gpu && !gpu_lost()) {     /* jak kliknięcie gry na pasku zadań */
            ShowWindow(g_hwnd, SW_RESTORE);
            SetForegroundWindow(g_hwnd);
        }
        pump();
        Sleep(50);
    }
    g_lost++;
    IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
    IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
    for (i = 0; i < NT; i++)
        if (update(i, 0, 0, 8, 8) < 0)
            return -1;
    out("%6lu ms: powierzchnie wrocily po %lu ms, ekran %08lx, bufor %08lx\r\n", GetTickCount() - g_start, GetTickCount() - t0,
        vram(g_primary), vram(g_back));
    return 0;
}

static int game_again(DWORD secs)
{
    int r;

    g_start = GetTickCount();
    CreateThread(NULL, 0, watch, NULL, 0, &g_present);
    for (;;) {                              /* po powrocie zawsze jeszcze 3 s gry, także gdy czas minął pod DOS-em */
        DWORD used = (GetTickCount() - g_start) / 1000;
        r = game(used + 3 < secs ? secs - used : 3);
        if (r >= 0 || g_lost >= 100)
            break;
        while (recover() < 0)
            if ((g_hr != DDERR_SURFACELOST && g_hr != DDERR_SURFACEBUSY) || GetTickCount() - g_start > secs * 1000 + 60000)
                return -1;
    }
    out("utraconych powierzchni %lu razy, klatek z pamiecia VGA u DOS-a %lu, pustych pierwszych klatek %lu\r\n",
        g_lost, g_skipped, g_black);
    return r;
}

static int init(void)
{
    WNDCLASSA wc;
    DDSURFACEDESC2 d;
    DDSCAPS2 caps;
    D3DVIEWPORT7 vp = { 0, 0, W, H, 0.0f, 1.0f };
    int i;

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "BLTTEX";
    RegisterClassA(&wc);
    if (g_windowed) {
        RECT r = { 0, 0, W, H };
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION, FALSE);
        g_hwnd = CreateWindowExA(0, "BLTTEX", "BLTTEX", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE, 0, 0,
                                 r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    } else {
        g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "BLTTEX", "BLTTEX", WS_POPUP | WS_VISIBLE, 0, 0,
                                 GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    }
    SetForegroundWindow(g_hwnd);
    pump();
    CHECK(1, DirectDrawCreateEx(NULL, (void **)&g_dd, &IID_IDirectDraw7, NULL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (g_windowed) {
        CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL | DDSCL_FPUSETUP));
        d.dwFlags = DDSD_CAPS;
        d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
        CHECK(3, IDirectDraw7_CreateSurface(g_dd, &d, &g_primary, NULL));
        CHECK(4, IDirectDraw7_CreateClipper(g_dd, 0, &g_clip, NULL));
        CHECK(5, IDirectDrawClipper_SetHWnd(g_clip, 0, g_hwnd));
        CHECK(6, IDirectDrawSurface7_SetClipper(g_primary, g_clip));
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        d.dwWidth = W;
        d.dwHeight = H;
        d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
        CHECK(7, IDirectDraw7_CreateSurface(g_dd, &d, &g_back, NULL));
    } else {
        CHECK(2, IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN | DDSCL_FPUSETUP));
        CHECK(3, IDirectDraw7_SetDisplayMode(g_dd, W, H, 16, 0, 0));
        d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
        d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
        d.dwBackBufferCount = 1;
        CHECK(4, IDirectDraw7_CreateSurface(g_dd, &d, &g_primary, NULL));
        ZeroMemory(&caps, sizeof caps);
        caps.dwCaps = DDSCAPS_BACKBUFFER;
        CHECK(5, IDirectDrawSurface7_GetAttachedSurface(g_primary, &caps, &g_back));
    }
    CHECK(10, IDirectDraw7_QueryInterface(g_dd, &IID_IDirect3D7, (void **)&g_d3d));
    CHECK(11, IDirect3D7_CreateDevice(g_d3d, &IID_IDirect3DHALDevice, g_back, &g_dev));
    CHECK(12, IDirect3DDevice7_SetViewport(g_dev, &vp));
    CHECK(13, IDirect3DDevice7_EnumTextureFormats(g_dev, tex_cb, NULL));
    if (!g_have) {
        g_step = 14;
        return -1;
    }
    for (i = 0; i < 4; i++)
        CHECK(15, surface(&g_sys[i], 32u << i, DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY));
    CHECK(16, surface(&g_copy, 256, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY));
    CHECK(17, surface(&g_heavy, 256, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY));
    if (g_clipped && clippers() < 0)
        return -1;
    for (i = 0; i < NT; i++)
        if (create(i) < 0)
            return -1;
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_LIGHTING, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_DITHERENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice7_SetRenderState(g_dev, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a;
    const char *path = "C:\\TRIDTEST\\BLTTEX.TXT";
    DWORD secs = 20, seed = 1;
    int n, timed = 0, r;

    for (n = 0; (a = next_arg(&p)) != NULL; n++) {
        if (n == 0) {
            path = a;
        } else if (n == 1 || n == 3) {
            DWORD v = 0;
            while (*a >= '0' && *a <= '9')
                v = v * 10 + (DWORD)(*a++ - '0');
            if (n == 1)
                secs = v;
            else
                seed = v;
        } else {
            for (; *a; a++) {
                timed |= *a == 't';
                g_windowed |= *a == 'w';
                g_clipped |= *a == 'k';
                g_again |= *a == 'l';
            }
        }
    }
    if (bench_open(path))
        ExitProcess(99);
    g_rnd = seed * 2654435761u;
    out("BLTTEX: %s, %s, %lu s, ziarno %lu\r\n", timed ? "czas" : "kontrola obrazu", g_windowed ? "okno" : "pelny ekran", secs, seed);
    r = init();
    if (!r)
        r = timed ? timing(secs) : g_again ? game_again(secs) : game(secs);
    if (r < 0)
        out("BLAD: krok %d, hr %08lx\r\n", g_step, (DWORD)g_hr);
    if (g_dev) {
        IDirect3DDevice7_SetTexture(g_dev, 0, NULL);
        IDirect3DDevice7_SetTexture(g_dev, 1, NULL);
        IDirect3DDevice7_Release(g_dev);
    }
    if (g_dd) {
        if (!g_windowed)
            IDirectDraw7_RestoreDisplayMode(g_dd);
        IDirectDraw7_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
    }
    out("koniec\r\n");
    bench_close();
    ExitProcess(r < 0 ? (UINT)g_step : g_bad || g_lockbad ? 1 : 0);
}
