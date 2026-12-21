/* DDACCEL [wynik] — pełny ekran 640x480, lokalne powierzchnie poza ekranem.
 * Sprawdza obraz łącznie z marginesami. Czas obejmuje Lock po ostatnim Blt. */
#include "bench.h"
#include "tridev.h"
#include <ddraw.h>

#define W 160
#define H 120

static DWORD pattern(DWORD x, DWORD y, DWORD mask, int dst)
{
    if ((x + y * 3 + dst) % 7 == 0)
        return 0x005627a1 & mask;
    return ((x * 0x12357 + y * 0x74431 + dst * 0x67831) & mask) | 2;
}

static HRESULT pixels(LPDIRECTDRAWSURFACE s, DWORD bytes, int dst, int test, DWORD *bad,
                      DWORD *elapsed, LONGLONG start)
{
    DDSURFACEDESC d;
    DWORD mask = 0xffffffffu >> (32 - bytes * 8);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    HRESULT hr = IDirectDrawSurface_Lock(s, NULL, &d, DDLOCK_WAIT, NULL);
    if (hr != DD_OK)
        return hr;
    if (test >= 0)
        *elapsed = us(now() - start);
    for (DWORD y = 0; y < H; y++)
        for (DWORD x = 0; x < W; x++) {
            BYTE *p = (BYTE *)d.lpSurface + y * d.lPitch + x * bytes;
            DWORD v = pattern(x, y, mask, dst);
            if (test < 0) {
                for (DWORD k = 0; k < bytes; k++)
                    p[k] = (BYTE)(v >> (8 * k));
                continue;
            }
            int scaled = test >= 6 && test <= 8;
            if (x >= 4 && y >= 5 && x < (scaled ? 124u : 132u) && y < (scaled ? 95u : 101u)) {
                DWORD sx = x - 4, sy = y - 5;
                if (test == 15) {
                    sx /= 4;
                    sy /= 4;
                } else if (scaled) {
                    sx += (sx + 7) / 15;
                    sy += (sy + 7) / 15;
                }
                DWORD src = pattern(sx + 3, sy + 2, mask, 0), key = 0x005627a1 & mask;
                switch (test) {
                case 0: v = 0x005923d4 & mask; break;
                case 2: v ^= src; break;
                case 3: v &= src; break;
                case 4: v |= src; break;
                case 5: v = ~src & mask; break;
                case 14:
                    if (src != (sx < 64 ? key : pattern(68, 2, mask, 0))) v = src;
                    break;
                case 15:
                case 9:
                case 7: if (src != key) v = src; break;
                case 10:
                case 8: if (v == key) v = src; break;
                case 11: v = (~src | v) & mask; break;
                case 12: v = src & ~v; break;
                case 13: v = ~(src | v) & mask; break;
                default: v = src;
                }
            }
            DWORD got = bytes == 4 ? *(DWORD *)p : bytes == 2 ? *(WORD *)p : *p;
            if (got != v) {
                if (!*bad)
                    out(" (%lu,%lu) %08lx != %08lx ", x, y, got, v);
                (*bad)++;
            }
        }
    return IDirectDrawSurface_Unlock(s, NULL);
}

static int run(HWND win, DWORD depth)
{
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE a = NULL, b = NULL;
    DDSURFACEDESC d;
    TRIDEV_RING *ring = bench_ring_ptr();
    DWORD bad, elapsed;
    int failed = 0;
    HRESULT hr;
#define TRY(expr) do { hr = (expr); if (hr != DD_OK) goto done; } while (0)
    out("%lu bpp\r\n", depth);
    TRY(DirectDrawCreate(NULL, &dd, NULL));
    TRY(IDirectDraw_SetCooperativeLevel(dd, win, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE));
    TRY(IDirectDraw_SetDisplayMode(dd, 640, 480, depth));
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = W;
    d.dwHeight = H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    TRY(IDirectDraw_CreateSurface(dd, &d, &a, NULL));
    TRY(IDirectDraw_CreateSurface(dd, &d, &b, NULL));
    TRY(pixels(a, depth / 8, 0, -1, NULL, NULL, 0));
    for (int i = 0; i <= 13; i++) {
        static const DWORD rops[] = { 0, SRCCOPY, SRCINVERT, SRCAND, SRCPAINT, NOTSRCCOPY,
                                     0, 0, 0, 0, 0, MERGEPAINT, SRCERASE, NOTSRCERASE };
        static const char *names[] = { "fill", "copy", "xor", "and", "or", "not", "scale", "src-scale", "dst-scale",
                                             "src-key", "dst-key", "mergepaint", "srcerase", "notsrcerase" };
        int scaled = i >= 6 && i <= 8;
        RECT src = { 3, 2, 131, 98 }, dst = { 4, 5, scaled ? 124 : 132, scaled ? 95 : 101 };
        DDBLTFX fx;
        DWORD flags = DDBLT_WAIT, key = depth == 8 ? 0xa1 : depth == 16 ? 0x27a1 : 0x5627a1;
        ZeroMemory(&fx, sizeof fx);
        fx.dwSize = sizeof fx;
        if (!i) {
            fx.dwFillColor = 0x5923d4 & (0xffffffffu >> (32 - depth));
            flags |= DDBLT_COLORFILL;
        } else if (rops[i]) {
            flags |= DDBLT_ROP;
            fx.dwROP = rops[i];
        } else if (i >= 7) {
            DDCOLORKEY *ck = (i & 1) ? &fx.ddckSrcColorkey : &fx.ddckDestColorkey;
            flags |= (i & 1) ? DDBLT_KEYSRCOVERRIDE : DDBLT_KEYDESTOVERRIDE;
            ck->dwColorSpaceLowValue = ck->dwColorSpaceHighValue = key;
        }
        TRY(pixels(b, depth / 8, 1, -1, NULL, NULL, 0));
        mark(depth * 10 + i);
        bad = 0;
        LONGLONG start = now();
        int n = scaled ? 11 : 101;
        for (int j = 0; j < n; j++) {
            hr = IDirectDrawSurface_Blt(b, &dst, i ? a : NULL, i ? &src : NULL, flags, &fx);
            if (hr != DD_OK)
                break;
        }
        if (hr != DD_OK) {
            if (i == 8 && hr == DDERR_NOSTRETCHHW)
                out("dst-scale SKIP DDERR_NOSTRETCHHW\r\n");
            else {
                out("%s hr %08lx\r\n", names[i], (DWORD)hr);
                failed = 1;
            }
            hr = DD_OK;
            continue;
        }
        TRY(pixels(b, depth / 8, 1, i, &bad, &elapsed, start));
        DWORD cmd = ring && ring->mmio ? *(volatile DWORD *)(ring->mmio + 0x2124) : 0;
        out("%s %lu us/op cmd %08lx bad %lu\r\n", names[i], elapsed / n, cmd, bad);
        failed |= bad != 0;
    }
    {
        RECT src = { 3, 2, 131, 98 }, dst = { 4, 5, 132, 101 };
        DWORD key = 0x005627a1 & (0xffffffffu >> (32 - depth));
        DDCOLORKEY ck = { key, key };
        LONGLONG start;
        DWORD set_us = 0;
        TRY(pixels(b, depth / 8, 1, -1, NULL, NULL, 0));
        start = now();
        for (int j = 0; j < 201; j++) {
            LONGLONG t = now();
            TRY(IDirectDrawSurface_SetColorKey(a, DDCKEY_SRCBLT, &ck));
            set_us += us(now() - t);
            TRY(IDirectDrawSurface_Blt(b, &dst, a, &src, DDBLT_WAIT | DDBLT_KEYSRC, NULL));
        }
        bad = 0;
        TRY(pixels(b, depth / 8, 1, 9, &bad, &elapsed, start));
        out("SetColorKey %lu us, z Blt %lu us, bad %lu\r\n", set_us / 201, elapsed / 201, bad);
        failed |= bad != 0;

        /* Czterokrotne powiększenie wymaga dwóch przebiegów z buforem. */
        RECT small = { 3, 2, 35, 26 };
        TRY(pixels(b, depth / 8, 1, -1, NULL, NULL, 0));
        start = now();
        for (int j = 0; j < 11; j++)
            TRY(IDirectDrawSurface_Blt(b, &dst, a, &small, DDBLT_WAIT | DDBLT_KEYSRC, NULL));
        bad = 0;
        TRY(pixels(b, depth / 8, 1, 15, &bad, &elapsed, start));
        out("src-scale 4x %lu us, bad %lu\r\n", elapsed / 11, bad);
        failed |= bad != 0;

        /* Dwa różne klucze w tej samej kolejce. Drugi nie może wpłynąć
         * na piksele pierwszej połowy obrazu. */
        TRY(pixels(b, depth / 8, 1, -1, NULL, NULL, 0));
        src.right -= 64;
        dst.right -= 64;
        TRY(IDirectDrawSurface_Blt(b, &dst, a, &src, DDBLT_WAIT | DDBLT_KEYSRC, NULL));
        ck.dwColorSpaceLowValue = ck.dwColorSpaceHighValue =
            pattern(68, 2, 0xffffffffu >> (32 - depth), 0);
        TRY(IDirectDrawSurface_SetColorKey(a, DDCKEY_SRCBLT, &ck));
        OffsetRect(&src, 64, 0);
        OffsetRect(&dst, 64, 0);
        TRY(IDirectDrawSurface_Blt(b, &dst, a, &src, DDBLT_WAIT | DDBLT_KEYSRC, NULL));
        bad = 0;
        TRY(pixels(b, depth / 8, 1, 14, &bad, &elapsed, start));
        out("key change bad %lu\r\n", bad);
        failed |= bad != 0;
    }
done:
    if (hr != DD_OK)
        out("hr %08lx\r\n", (DWORD)hr);
    if (b) IDirectDrawSurface_Release(b);
    if (a) IDirectDrawSurface_Release(a);
    if (dd) {
        IDirectDraw_RestoreDisplayMode(dd);
        IDirectDraw_SetCooperativeLevel(dd, win, DDSCL_NORMAL);
        IDirectDraw_Release(dd);
    }
    return failed || hr != DD_OK;
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args);
    if (bench_open(path ? path : "C:\\TRIDTEST\\DDACCEL.TXT") < 0)
        ExitProcess(255);
    HWND win = CreateWindowA("STATIC", "", WS_POPUP | WS_VISIBLE | SS_BLACKRECT,
                             0, 0, 640, 480, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!win)
        ExitProcess(254);
    SetForegroundWindow(win);
    int failed = 0;
    for (DWORD depth = 8; depth <= 32; depth *= 2)
        failed |= run(win, depth);
    DestroyWindow(win);
    bench_close();
    ExitProcess(failed);
}
