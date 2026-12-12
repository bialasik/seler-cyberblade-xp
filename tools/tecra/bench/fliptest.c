/*
 * FLIPTEST.EXE: pełnoekranowy test DirectDraw 2D z Flip (docs/06, etap N1b).
 *
 *   FLIPTEST [plik_wyników] [mnożnik] [testy]
 *
 * testy: cyfry testów do wykonania, np. 25 (domyślnie wszystkie). Pojedynczy test przydaje się
 * przy zdarzeniach CALL, których testy 1, 3 i 6 dają miliony (ponawiany Flip).
 * Wyniki domyślnie w C:\TRIDTEST\FLIPTEST.TXT. Pełny ekran 640x480x16, ekran i jeden tylny
 * bufor w pamięci karty, sprite 32x32 poza ekranem. Przed każdym testem znacznik
 * TRIDEV_T_MARK. Testy:
 *   1 Flip z vsync (sam Flip, DDFLIP_WAIT)
 *   2 Flip bez vsync (DDFLIP_NOVSYNC)
 *   3 klatka 2D z vsync: wypełnienie tylnego bufora, 50 kopii sprite'a, Flip
 *   4 to samo bez vsync
 *   5 Flip bez vsync i zaraz Lock tylnego bufora
 *   6 Flip z vsync i odpytywanie GetFlipStatus(DDGFS_ISFLIPDONE) do skutku
 *   7 poprawność: wzór w tylnym buforze, Flip, odczyt ekranu przez Lock
 *   8 klatka 2D bez vsync jak w 4, sprite'y z kluczem źródła (przezroczysta ramka)
 *   9 klatka 2D bez vsync jak w 4 i 1 ms pracy CPU przed Flipem (jak logika gry)
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem DirectDraw (100 = zły obraz). Kod własny.
 */
#include "bench.h"
#include <ddraw.h>

#define W 640
#define H 480

static HWND g_hwnd;
static LPDIRECTDRAW g_dd;
static LPDIRECTDRAWSURFACE g_front, g_back, g_sprite;

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SETCURSOR) {
        SetCursor(NULL);
        return TRUE;
    }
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

static void report(const char *name, DWORD n, LONGLONG dt, const char *unit)
{
    DWORD t = us(dt);
    out("%-28s %5lu x  %8lu us  %6lu.%01lu us/%s  %4lu.%01lu na s\r\n", name, n, t, t / n,
        (t * 10 / n) % 10, unit, t ? (DWORD)((LONGLONG)n * 1000000 / t) : 0,
        t ? (DWORD)((LONGLONG)n * 10000000 / t % 10) : 0);
}

static HRESULT fill(LPDIRECTDRAWSURFACE s, RECT *r, DWORD c)
{
    DDBLTFX fx;
    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    fx.dwFillColor = c;
    return IDirectDrawSurface_Blt(s, r, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
}

/* Klatka 2D: tło i 50 sprite'ów w różnych miejscach, opcjonalnie z kluczem źródła. */
static HRESULT frame(DWORD k, int keyed)
{
    DDBLTFX fx;
    HRESULT hr = fill(g_back, NULL, k * 0x0841u);
    DWORD i;

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    fx.ddckSrcColorkey.dwColorSpaceLowValue = 0xF81F;
    fx.ddckSrcColorkey.dwColorSpaceHighValue = 0xF81F;
    for (i = 0; i < 50 && hr == DD_OK; i++) {
        RECT d;
        d.left = (LONG)((i * 37 + k * 5) % (W - 32));
        d.top = (LONG)((i * 53 + k * 3) % (H - 32));
        d.right = d.left + 32;
        d.bottom = d.top + 32;
        hr = IDirectDrawSurface_Blt(g_back, &d, g_sprite, NULL,
                                    DDBLT_WAIT | (keyed ? DDBLT_KEYSRCOVERRIDE : 0), &fx);
    }
    return hr;
}

/* Praca CPU bez dostępu do pamięci karty: pętla do zadanego czasu z zegara QPC. */
static void cpu_work(DWORD usec)
{
    LONGLONG t0 = now();
    while (us(now() - t0) < usec)
        ;
}

static HRESULT flip(DWORD flags)
{
    return IDirectDrawSurface_Flip(g_front, NULL, DDFLIP_WAIT | flags);
}

static int run(DWORD mult, DWORD mask)
{
    DDSURFACEDESC d;
    DDSCAPS caps;
    HRESULT hr;
    LONGLONG t0;
    DWORD i, n, polls;
    int step = 0;

#define CHECK(k, x) do { step = (k); hr = (x); if (hr != DD_OK) goto fail; } while (0)

    CHECK(1, DirectDrawCreate(NULL, &g_dd, NULL));
    CHECK(2, IDirectDraw_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN));
    CHECK(3, IDirectDraw_SetDisplayMode(g_dd, W, H, 16));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
    d.dwBackBufferCount = 1;
    CHECK(4, IDirectDraw_CreateSurface(g_dd, &d, &g_front, NULL));
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    CHECK(5, IDirectDrawSurface_GetAttachedSurface(g_front, &caps, &g_back));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = 32;
    d.dwHeight = 32;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    CHECK(6, IDirectDraw_CreateSurface(g_dd, &d, &g_sprite, NULL));
    CHECK(7, fill(g_sprite, NULL, 0xF81F));          /* ramka w kolorze klucza */
    {
        RECT r = { 6, 6, 26, 26 };
        CHECK(8, fill(g_sprite, &r, 0x07E0));
    }
    out("pelny ekran %dx%d, 16 bpp, jeden tylny bufor\r\n\r\n", W, H);

#define ON(k) (mask & (1u << (k)))
    /* 1. Flip z vsync. */
    if (ON(1)) {
        n = 120 * mult;
        mark(1);
        t0 = now();
        for (i = 0; i < n; i++)
            CHECK(10, flip(0));
        report("Flip z vsync", n, now() - t0, "Flip");
    }

    /* 2. Flip bez vsync. */
    if (ON(2)) {
        n = 300 * mult;
        mark(2);
        t0 = now();
        for (i = 0; i < n; i++)
            CHECK(11, flip(DDFLIP_NOVSYNC));
        report("Flip bez vsync", n, now() - t0, "Flip");
    }

    /* 3. Klatka 2D z vsync. */
    if (ON(3)) {
        n = 120 * mult;
        mark(3);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(12, frame(i, 0));
            CHECK(13, flip(0));
        }
        report("klatka 2D z vsync", n, now() - t0, "klatke");
    }

    /* 4. Klatka 2D bez vsync. */
    if (ON(4)) {
        n = 300 * mult;
        mark(4);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(14, frame(i, 0));
            CHECK(15, flip(DDFLIP_NOVSYNC));
        }
        report("klatka 2D bez vsync", n, now() - t0, "klatke");
    }

    /* 5. Flip bez vsync i Lock tylnego bufora. */
    if (ON(5)) {
        n = 300 * mult;
        mark(5);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(16, flip(DDFLIP_NOVSYNC));
            ZeroMemory(&d, sizeof d);
            d.dwSize = sizeof d;
            CHECK(17, IDirectDrawSurface_Lock(g_back, NULL, &d, DDLOCK_WAIT, NULL));
            IDirectDrawSurface_Unlock(g_back, NULL);
        }
        report("Flip bez vsync + Lock", n, now() - t0, "Flip");
    }

    /* 6. GetFlipStatus po Flipie z vsync. */
    if (ON(6)) {
        n = 60 * mult;
        polls = 0;
        mark(6);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(18, flip(0));
            while (IDirectDrawSurface_GetFlipStatus(g_front, DDGFS_ISFLIPDONE) == DDERR_WASSTILLDRAWING)
                polls++;
        }
        report("Flip z vsync + GetFlipStatus", n, now() - t0, "Flip");
        out("  odpytan GetFlipStatus na Flip: %lu\r\n", polls / n);
    }

    /* 8. Klatka 2D bez vsync, sprite'y z kluczem źródła. */
    if (ON(8)) {
        n = 300 * mult;
        mark(8);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(23, frame(i, 1));
            CHECK(24, flip(DDFLIP_NOVSYNC));
        }
        report("klatka 2D z kluczem, bez vs", n, now() - t0, "klatke");
    }

    /* 9. Klatka 2D bez vsync i 1 ms pracy CPU przed Flipem. */
    if (ON(9)) {
        n = 300 * mult;
        mark(9);
        t0 = now();
        for (i = 0; i < n; i++) {
            CHECK(25, frame(i, 0));
            cpu_work(1000);
            CHECK(26, flip(DDFLIP_NOVSYNC));
        }
        report("klatka 2D + CPU 1 ms, bez vs", n, now() - t0, "klatke");
    }

    /* 7. Poprawność: tło 0x1234, prostokąt 0xBEEF; po Flipie ekran musi to pokazywać. */
    mark(7);
    if (ON(7)) {
        RECT r = { 100, 50, 300, 150 };
        DWORD x, y, bad = 0;
        CHECK(19, fill(g_back, NULL, 0x1234));
        CHECK(20, fill(g_back, &r, 0xBEEF));
        CHECK(21, flip(0));
        while (IDirectDrawSurface_GetFlipStatus(g_front, DDGFS_ISFLIPDONE) == DDERR_WASSTILLDRAWING)
            ;
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        CHECK(22, IDirectDrawSurface_Lock(g_front, NULL, &d, DDLOCK_WAIT, NULL));
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++) {
                WORD want = (x >= 100 && x < 300 && y >= 50 && y < 150) ? 0xBEEF : 0x1234;
                bad += ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] != want;
            }
        IDirectDrawSurface_Unlock(g_front, NULL);
        out("poprawnosc obrazu po Flipie: zle piksele %lu\r\n", bad);
        if (bad) {
            step = 100;
            hr = DD_OK;
            goto fail;
        }
    }
    mark(0);
    step = 0;
fail:
    if (step)
        out("BLAD w kroku %d: hr = %08lx\r\n", step, (DWORD)hr);
    if (g_sprite)
        IDirectDrawSurface_Release(g_sprite);
    if (g_back)
        IDirectDrawSurface_Release(g_back);
    if (g_front)
        IDirectDrawSurface_Release(g_front);
    if (g_dd) {
        IDirectDraw_RestoreDisplayMode(g_dd);
        IDirectDraw_SetCooperativeLevel(g_dd, g_hwnd, DDSCL_NORMAL);
        IDirectDraw_Release(g_dd);
    }
    return step;
#undef ON
#undef CHECK
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\FLIPTEST.TXT";
    DWORD mult = 1, mask = 0x3FE;
    WNDCLASSA wc;
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p))) {
        mult = 0;
        while (*a >= '0' && *a <= '9')
            mult = mult * 10 + (DWORD)(*a++ - '0');
        if (mult < 1 || mult > 20)
            mult = 1;
    }
    if ((a = next_arg(&p))) {
        mask = 0;
        for (; *a >= '1' && *a <= '9'; a++)
            mask |= 1u << (*a - '0');
        if (!mask)
            mask = 0x3FE;
    }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("FLIPTEST, mnoznik %lu, testy %03lx, QPF %lu, pierscien %s\r\n", mult, mask, bench_qpf(),
        bench_ring() ? "tak" : "nie");
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "FLIPTEST";
    RegisterClassA(&wc);
    g_hwnd = CreateWindowExA(WS_EX_TOPMOST, "FLIPTEST", "FLIPTEST", WS_POPUP | WS_VISIBLE, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                             NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(g_hwnd);
    pump();
    code = run(mult, mask);
    DestroyWindow(g_hwnd);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
