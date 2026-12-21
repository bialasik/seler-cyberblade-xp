/*
 * DDTEST.EXE: prosty test DirectDraw dla stanowiska na Tecrze (docs/05-testing-on-the-tecra.md).
 *
 * Daje ruch w HAL-u, żeby tryb measure pośrednika miał co mierzyć, i mierzy czasy po
 * stronie aplikacji. Pracuje w oknie (DDSCL_NORMAL), nie zmienia trybu ekranu i nie
 * rysuje po pulpicie: tylko powierzchnie poza ekranem w pamięci karty.
 *
 *   DDTEST [plik_wyników] [mnożnik]
 *
 * Wyniki domyślnie w C:\TRIDTEST\DDTEST.TXT. Mnożnik (1-100) zwiększa liczbę powtórzeń.
 * Przed każdym testem znacznik TRIDEV_T_MARK w pierścieniu (a = numer testu), więc
 * zdarzenia pośrednika da się przypisać do testów. Kod wyjścia: 0 = OK, inaczej numer
 * kroku, na którym DirectDraw zwrócił błąd. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>

#define SURF_W 256
#define SURF_H 256

/* Czeka, aż układ skończy pracę na powierzchni (Lock z DDLOCK_WAIT). */
static HRESULT sync(LPDIRECTDRAWSURFACE s)
{
    DDSURFACEDESC d;
    HRESULT hr;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    hr = IDirectDrawSurface_Lock(s, NULL, &d, DDLOCK_WAIT, NULL);
    if (hr == DD_OK)
        IDirectDrawSurface_Unlock(s, NULL);
    return hr;
}

/* Praca CPU przez podany czas (aktywne czekanie na QPC), jak liczenie gry między blitami. */
static void cpu_work(DWORD usec)
{
    LONGLONG t0 = now();
    while (us(now() - t0) < usec)
        ;
}

/* Wzór do testów klucza koloru: co ósmy piksel po przekątnej ma wartość klucza, reszta
 * różna od klucza i zależna od położenia, więc przesunięcie prostokąta też wyjdzie. */
#define KEY 0xF81F

static WORD pat(DWORD x, DWORD y, DWORD seed)
{
    WORD v;

    if ((((x + seed) ^ y) & 7) == 0)
        return KEY;
    v = (WORD)(x * 37 + y * 101 + seed * 13);
    return v == KEY ? v ^ 1 : v;
}

static HRESULT put_pattern(LPDIRECTDRAWSURFACE s, DWORD seed)
{
    DDSURFACEDESC d;
    HRESULT hr;
    DWORD x, y;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    hr = IDirectDrawSurface_Lock(s, NULL, &d, DDLOCK_WAIT, NULL);
    if (hr != DD_OK)
        return hr;
    for (y = 0; y < SURF_H; y++)
        for (x = 0; x < SURF_W; x++)
            ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] = pat(x, y, seed);
    return IDirectDrawSurface_Unlock(s, NULL);
}

/* Blt z prostokąta S w a do prostokąta D w b (ten sam rozmiar) z kluczem źródła albo celu. */
static const RECT k_src = { 10, 20, 210, 170 }, k_dst = { 30, 5, 230, 155 };

static HRESULT key_blt(LPDIRECTDRAWSURFACE b, LPDIRECTDRAWSURFACE a, int dest_key)
{
    DDBLTFX fx;
    RECT s = k_src, d = k_dst;

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    if (dest_key) {
        fx.ddckDestColorkey.dwColorSpaceLowValue = KEY;
        fx.ddckDestColorkey.dwColorSpaceHighValue = KEY;
        return IDirectDrawSurface_Blt(b, &d, a, &s, DDBLT_KEYDESTOVERRIDE | DDBLT_WAIT, &fx);
    }
    fx.ddckSrcColorkey.dwColorSpaceLowValue = KEY;
    fx.ddckSrcColorkey.dwColorSpaceHighValue = KEY;
    return IDirectDrawSurface_Blt(b, &d, a, &s, DDBLT_KEYSRCOVERRIDE | DDBLT_WAIT, &fx);
}

/* Sprawdza b po key_blt: tło b to stała bg (klucz źródła) albo wzór seed 2 (klucz celu). */
static DWORD key_check(LPDIRECTDRAWSURFACE b, int dest_key, WORD bg, HRESULT *hr)
{
    DDSURFACEDESC d;
    DWORD x, y, bad = 0;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    *hr = IDirectDrawSurface_Lock(b, NULL, &d, DDLOCK_WAIT, NULL);
    if (*hr != DD_OK)
        return 0;
    for (y = 0; y < SURF_H; y++)
        for (x = 0; x < SURF_W; x++) {
            WORD old = dest_key ? pat(x, y, 2) : bg, want = old;
            if (x >= (DWORD)k_dst.left && x < (DWORD)k_dst.right && y >= (DWORD)k_dst.top
                && y < (DWORD)k_dst.bottom) {
                WORD sv = pat(x - k_dst.left + k_src.left, y - k_dst.top + k_src.top, 1);
                if (dest_key ? old == KEY : sv != KEY)
                    want = sv;
            }
            bad += ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] != want;
        }
    IDirectDrawSurface_Unlock(b, NULL);
    return bad;
}

static void report(const char *name, DWORD n, LONGLONG dt)
{
    DWORD t = us(dt);
    out("%-24s %6lu x  %8lu us  %6lu.%01lu us/op\r\n", name, n, t, t / n, (t * 10 / n) % 10);
}

static int run(DWORD mult)
{
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE a = NULL, b = NULL;
    DDSURFACEDESC d;
    DDBLTFX fx;
    HRESULT hr;
    LONGLONG t0;
    DWORD i, n;
    int step = 0;

#define CHECK(n, x) do { step = (n); hr = (x); if (hr != DD_OK) goto fail; } while (0)

    CHECK(1, DirectDrawCreate(NULL, &dd, NULL));
    CHECK(2, IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    CHECK(3, IDirectDraw_GetDisplayMode(dd, &d));
    out("tryb ekranu: %lux%lu, %lu bpp\r\n", d.dwWidth, d.dwHeight, d.ddpfPixelFormat.dwRGBBitCount);

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = SURF_W;
    d.dwHeight = SURF_H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    CHECK(4, IDirectDraw_CreateSurface(dd, &d, &a, NULL));
    CHECK(5, IDirectDraw_CreateSurface(dd, &d, &b, NULL));
    out("powierzchnie: 2 x %dx%d w pamieci karty\r\n\r\n", SURF_W, SURF_H);

    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;

    /* 1. Wypełnianie kolorem. */
    n = 1000 * mult;
    mark(1);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i * 0x01010101u;
        CHECK(6, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
    }
    CHECK(7, sync(a));
    report("Blt wypelnienie 256x256", n, now() - t0);

    /* 2. Kopia między powierzchniami w pamięci karty. */
    n = 1000 * mult;
    mark(2);
    t0 = now();
    for (i = 0; i < n; i++) {
        CHECK(8, IDirectDrawSurface_Blt(i & 1 ? a : b, NULL, i & 1 ? b : a, NULL, DDBLT_WAIT, NULL));
    }
    CHECK(9, sync(a));
    report("Blt kopia 256x256", n, now() - t0);

    /* 3. Lock i Unlock bez pracy układu w tle. */
    n = 500 * mult;
    mark(3);
    t0 = now();
    for (i = 0; i < n; i++) {
        CHECK(10, sync(a));
    }
    report("Lock+Unlock", n, now() - t0);

    /* 4. Wypełnienie i zaraz Lock: koszt czekania na układ przy dostępie CPU. */
    n = 500 * mult;
    mark(4);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i;
        CHECK(11, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        CHECK(12, sync(a));
    }
    report("Blt wypelnienie + Lock", n, now() - t0);

    /* 5. Status blitu bez czekania (GetBltStatus). */
    n = 1000 * mult;
    mark(5);
    t0 = now();
    for (i = 0; i < n; i++)
        IDirectDrawSurface_GetBltStatus(a, DDGBS_ISBLTDONE);
    report("GetBltStatus", n, now() - t0);

    /* 6. Wypełnienie i 150 us pracy CPU: ile pracy CPU chowa się za pracą układu. */
    n = 500 * mult;
    mark(6);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i;
        CHECK(13, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        cpu_work(150);
    }
    CHECK(14, sync(a));
    report("Blt wypelnienie + CPU 150", n, now() - t0);

    /* 7. Wypełnienie jednej powierzchni i Lock drugiej: czy Lock czeka na cudzą pracę. */
    n = 500 * mult;
    mark(7);
    t0 = now();
    for (i = 0; i < n; i++) {
        fx.dwFillColor = i;
        CHECK(15, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        CHECK(16, sync(b));
    }
    CHECK(17, sync(a));
    report("Blt do A + Lock B", n, now() - t0);

    /* 8. Poprawność: wypełnienie i kopia sprawdzone odczytem przez CPU. */
    mark(8);
    {
        DDSURFACEDESC la, lb;
        DWORD x, y, bad = 0;
        fx.dwFillColor = 0x1234;
        CHECK(18, IDirectDrawSurface_Blt(a, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        fx.dwFillColor = 0xBEEF;
        {
            RECT r = { 16, 8, 80, 40 };
            CHECK(19, IDirectDrawSurface_Blt(a, &r, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        }
        CHECK(20, IDirectDrawSurface_Blt(b, NULL, a, NULL, DDBLT_WAIT, NULL));
        ZeroMemory(&la, sizeof la);
        la.dwSize = sizeof la;
        lb = la;
        CHECK(21, IDirectDrawSurface_Lock(a, NULL, &la, DDLOCK_WAIT, NULL));
        hr = IDirectDrawSurface_Lock(b, NULL, &lb, DDLOCK_WAIT, NULL);
        if (hr == DD_OK) {
            for (y = 0; y < SURF_H; y++)
                for (x = 0; x < SURF_W; x++) {
                    WORD want = (x >= 16 && x < 80 && y >= 8 && y < 40) ? 0xBEEF : 0x1234;
                    WORD va = ((WORD *)((BYTE *)la.lpSurface + y * la.lPitch))[x];
                    WORD vb = ((WORD *)((BYTE *)lb.lpSurface + y * lb.lPitch))[x];
                    bad += (va != want) + (vb != want);
                }
            IDirectDrawSurface_Unlock(b, NULL);
        }
        IDirectDrawSurface_Unlock(a, NULL);
        CHECK(22, hr);
        out("poprawnosc wypelnienia i kopii: zle piksele %lu\r\n", bad);
        if (bad) {
            step = 23;
            goto fail;
        }
    }

    /* 9. Kopia z kluczem źródła (typowy sprite z przezroczystością). */
    CHECK(24, put_pattern(a, 1));
    n = 1000 * mult;
    mark(9);
    t0 = now();
    for (i = 0; i < n; i++)
        CHECK(25, key_blt(b, a, 0));
    CHECK(26, sync(b));
    report("Blt kopia 200x150 klucz zr", n, now() - t0);

    /* 10. Poprawność klucza źródła: tło b stałe, piksele a równe kluczowi go nie zakrywają. */
    mark(10);
    {
        DWORD bad;
        fx.dwFillColor = 0x5555;
        CHECK(27, IDirectDrawSurface_Blt(b, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx));
        CHECK(28, key_blt(b, a, 0));
        bad = key_check(b, 0, 0x5555, &hr);
        CHECK(29, hr);
        out("poprawnosc klucza zrodla: zle piksele %lu\r\n", bad);
        if (bad) {
            step = 30;
            goto fail;
        }
    }

    /* 11. Poprawność klucza celu: a trafia tylko w piksele b równe kluczowi. */
    mark(11);
    {
        DWORD bad;
        CHECK(31, put_pattern(b, 2));
        CHECK(32, key_blt(b, a, 1));
        bad = key_check(b, 1, 0, &hr);
        CHECK(33, hr);
        out("poprawnosc klucza celu: zle piksele %lu\r\n", bad);
        if (bad) {
            step = 34;
            goto fail;
        }
    }

    /* 12. Redukcja 16:15 jak w menu Tibii. Sprawdź również marginesy. */
    for (i = 0; i < 2; i++) {
        RECT src = { 7, 9, 247, 233 }, dst = { 11, 17, 236, 227 };
        DWORD x, y, bad = 0;
        /* Klucz zachowuje tło pod przezroczystymi pikselami. */
        mark(12 + i);
        fx.ddckSrcColorkey.dwColorSpaceLowValue = KEY;
        fx.ddckSrcColorkey.dwColorSpaceHighValue = KEY;
        CHECK(35, put_pattern(b, 2));
        CHECK(36, IDirectDrawSurface_Blt(b, &dst, a, &src,
                                        DDBLT_WAIT | (i ? DDBLT_KEYSRCOVERRIDE : 0), i ? &fx : NULL));
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        CHECK(37, IDirectDrawSurface_Lock(b, NULL, &d, DDLOCK_WAIT, NULL));
        for (y = 0; y < SURF_H; y++)
            for (x = 0; x < SURF_W; x++) {
                WORD want = pat(x, y, 2);
                if (x >= 11 && x < 236 && y >= 17 && y < 227) {
                    WORD sv = pat(7 + ((2 * (x - 11) + 1) * 240 - 1) / 450,
                                  9 + ((2 * (y - 17) + 1) * 224 - 1) / 420, 1);
                    if (!i || sv != KEY)
                        want = sv;
                }
                bad += ((WORD *)((BYTE *)d.lpSurface + y * d.lPitch))[x] != want;
            }
        IDirectDrawSurface_Unlock(b, NULL);
        out("skalowanie 16:15%s: zle piksele %lu\r\n", i ? " z kluczem" : "", bad);
        if (bad) {
            step = 38;
            goto fail;
        }
    }

    /* Bez DDBLT_WAIT skalowanie pozostaje w HEL. Pamięć lokalna w obu próbach. */
    {
        static const WORD sizes[][4] = {
            { 128, 123, 236, 221 }, { 239, 218, 123, 121 },
            { 199, 101, 139, 211 }, { 123, 219, 225, 133 },
            { 181, 175, 181, 175 }, { 175, 111, 175, 220 },
            { 239, 189, 113, 189 }, { 240, 224, 120, 112 },
            { 57, 8, 225, 89 }, { 137, 183, 41, 13 },
            { 1, 1, 220, 202 }, { 240, 224, 1, 1 },
            { 32, 32, 48, 48 }, { 64, 64, 128, 128 },
            { 96, 96, 192, 192 }, { 160, 160, 192, 192 },
            { 160, 160, 240, 238 }, { 200, 200, 100, 100 },
            { 32, 32, 128, 128 }
        };
        static WORD ref[SURF_H][SURF_W];
        DWORD errors = 0;
        for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
            const WORD *s = sizes[i];
            RECT src = { 7, 9, 7 + s[0], 9 + s[1] }, dst = { 11, 17, 11 + s[2], 17 + s[3] };
            DWORD pass, bad = 0;
            DWORD flags = i >= 12 ? DDBLT_KEYSRCOVERRIDE : 0;
            DWORD count = flags ? 5 : 1, elapsed[2];
            mark(14 + i);
            for (pass = 0; pass < 2; pass++) {
                CHECK(39, put_pattern(b, 2));
                t0 = now();
                for (DWORD j = 0; j < count; j++)
                    CHECK(40, IDirectDrawSurface_Blt(b, &dst, a, &src,
                                    flags | (pass ? DDBLT_WAIT : 0), flags ? &fx : NULL));
                ZeroMemory(&d, sizeof d);
                d.dwSize = sizeof d;
                CHECK(41, IDirectDrawSurface_Lock(b, NULL, &d, DDLOCK_WAIT, NULL));
                elapsed[pass] = us(now() - t0) / count;
                for (DWORD y = 0; y < SURF_H; y++) {
                    WORD *row = (WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
                    for (DWORD x = 0; x < SURF_W; x++)
                        if (pass)
                            bad += ref[y][x] != row[x];
                        else
                            ref[y][x] = row[x];
                }
                IDirectDrawSurface_Unlock(b, NULL);
            }
            out("Blt %dx%d -> %dx%d%s: zle piksele %lu, bez/z WAIT %lu/%lu us\r\n",
                s[0], s[1], s[2], s[3], flags ? " klucz" : "", bad, elapsed[0], elapsed[1]);
            errors += bad;
        }
        if (errors) {
            step = 42;
            goto fail;
        }
    }

    /* Rozłączne prostokąty w jednej powierzchni. Sprawdź również,
     * czy zapis nie naruszył źródła i otoczenia obu prostokątów. */
    {
        RECT src = { 7, 9, 87, 73 }, dst = { 101, 81, 221, 177 };
        DWORD bad = 0;
        mark(33);
        CHECK(43, put_pattern(b, 2));
        CHECK(44, IDirectDrawSurface_Blt(b, &dst, b, &src, DDBLT_WAIT, NULL));
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        CHECK(45, IDirectDrawSurface_Lock(b, NULL, &d, DDLOCK_WAIT, NULL));
        for (DWORD y = 0; y < SURF_H; y++) {
            WORD *row = (WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
            for (DWORD x = 0; x < SURF_W; x++) {
                WORD want = pat(x, y, 2);
                if (x >= 101 && x < 221 && y >= 81 && y < 177)
                    want = pat(7 + 2 * (x - 101) / 3,
                               9 + (2 * (y - 81) + 1) / 3, 2);
                bad += row[x] != want;
            }
        }
        IDirectDrawSurface_Unlock(b, NULL);
        out("Blt 80x64 -> 120x96, jedna powierzchnia: zle piksele %lu\r\n", bad);
        if (bad) {
            step = 46;
            goto fail;
        }
    }

    /* Powtarzany przydział bufora roboczego nie może zużywać sterty. */
    {
        RECT src = { 0, 0, 32, 32 }, dst = { 0, 0, 128, 128 };
        DDCAPS caps;
        ZeroMemory(&caps, sizeof caps);
        caps.dwSize = sizeof caps;
        mark(34);
        CHECK(47, IDirectDraw_GetCaps(dd, &caps, NULL));
        DWORD before = caps.dwVidMemFree;
        for (i = 0; i < 256; i++)
            CHECK(48, IDirectDrawSurface_Blt(b, &dst, a, &src,
                                              DDBLT_KEYSRCOVERRIDE | DDBLT_WAIT, &fx));
        CHECK(49, sync(b));
        CHECK(50, IDirectDraw_GetCaps(dd, &caps, NULL));
        out("VRAM przed i po 256 kopiach z kluczem: %lu / %lu B\r\n",
            before, caps.dwVidMemFree);
        if (caps.dwVidMemFree < before) {
            step = 51;
            goto fail;
        }
    }

    mark(0);
    IDirectDrawSurface_Release(b);
    IDirectDrawSurface_Release(a);
    IDirectDraw_Release(dd);
    return 0;

fail:
    out("BLAD w kroku %d: hr = %08lx\r\n", step, (DWORD)hr);
    if (b)
        IDirectDrawSurface_Release(b);
    if (a)
        IDirectDrawSurface_Release(a);
    if (dd)
        IDirectDraw_Release(dd);
    return step;
#undef CHECK
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\DDTEST.TXT";
    DWORD mult = 1;
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p))) {
        mult = 0;
        while (*a >= '0' && *a <= '9')
            mult = mult * 10 + (DWORD)(*a++ - '0');
        if (mult < 1 || mult > 100)
            mult = 1;
    }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("DDTEST, mnoznik %lu, QPF %lu, pierscien %s\r\n", mult, bench_qpf(),
        bench_ring() ? "tak" : "nie");
    code = run(mult);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
