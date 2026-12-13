/*
 * W16TEST.EXE: czy funkcje Win16Mutex z kernel32 (hal/w16lock.h) działają w Windows 98.
 *
 *   W16TEST [plik_wyników]
 *
 * 1. Adresy funkcji 93, 96-98 i pierwsze bajty ich kodu.
 * 2. _ConfirmWin16Lock bez blokady, po _EnterSysLevel, po drugim _EnterSysLevel (rekurencja)
 *    i po zwolnieniu.
 * Wynik w Windows 98 SE (13.12.2026): 0, 1, 2, 1, 0; Lock powierzchni głównej 1 (także
 * z NOSYSLOCK, który przy powierzchni głównej nie działa); para Enter/Leave ok. 107 ns.
 * 3. Kontrola znanym przypadkiem: Lock powierzchni głównej DirectDraw bierze blokadę Win16,
 *    a z DDLOCK_NOSYSLOCK nie (opis Lock w DirectX 7). Wynik _ConfirmWin16Lock w obu.
 * 4. Koszt pary _EnterSysLevel/_LeaveSysLevel.
 * Domyślnie C:\TRIDTEST\W16TEST.TXT. Kod wyjścia: 0 = OK, 1 = brak funkcji. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include "../../../hal/w16lock.h"

static void dump_fn(const char *name, void *p)
{
    BYTE *b = p;
    out("%-18s %08lx", name, (DWORD)p);
    if (b) {
        int i;
        out("  kod:");
        for (i = 0; i < 12; i++)
            out(" %02x", b[i]);
    }
    out("\r\n");
}

static void ddraw_check(W16LOCK *w)
{
    LPDIRECTDRAW7 dd = NULL;
    LPDIRECTDRAWSURFACE7 prim = NULL;
    DDSURFACEDESC2 d;
    DWORD flags[2] = { DDLOCK_WAIT | DDLOCK_READONLY, DDLOCK_WAIT | DDLOCK_READONLY | DDLOCK_NOSYSLOCK };
    int i;

    if (FAILED(DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL)) ||
        FAILED(IDirectDraw7_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL))) {
        out("DirectDraw: nie udalo sie utworzyc obiektu\r\n");
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (FAILED(IDirectDraw7_CreateSurface(dd, &d, &prim, NULL))) {
        out("DirectDraw: brak powierzchni glownej\r\n");
        goto done;
    }
    for (i = 0; i < 2; i++) {
        DWORD c1 = 0;
        HRESULT hr;
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        hr = IDirectDrawSurface7_Lock(prim, NULL, &d, flags[i], NULL);
        if (SUCCEEDED(hr)) {
            c1 = w->confirm_w16();
            IDirectDrawSurface7_Unlock(prim, NULL);
        }
        out("Lock glownej%s: hr %08lx, ConfirmWin16Lock %lu, po Unlock %lu\r\n",
            i ? " z NOSYSLOCK" : "", (DWORD)hr, c1, w->confirm_w16());
    }
done:
    if (prim)
        IDirectDrawSurface7_Release(prim);
    if (dd)
        IDirectDraw7_Release(dd);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\W16TEST.TXT";
    W16LOCK w;
    LONGLONG t0;
    DWORD i, n = 20000;
    int code = 0;

    if ((a = next_arg(&p)))
        path = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("W16TEST\r\n");
    if (w16_init(&w) < 0) {
        out("brak funkcji blokady Win16 (get %08lx confirm_w16 %08lx enter %08lx leave %08lx)\r\n",
            (DWORD)w.get, (DWORD)w.confirm_w16, (DWORD)w.enter, (DWORD)w.leave);
        code = 1;
        goto end;
    }
    dump_fn("93 GetpWin16Lock", (void *)w.get);
    dump_fn("96 _ConfirmWin16Lock", (void *)w.confirm_w16);
    dump_fn("97 _EnterSysLevel", (void *)w.enter);
    dump_fn("98 _LeaveSysLevel", (void *)w.leave);
    out("Win16Mutex %08lx\r\n", (DWORD)w.lock);

    out("bez blokady: ConfirmWin16Lock %lu\r\n", w.confirm_w16());
    w.enter(w.lock);
    out("po Enter: ConfirmWin16Lock %lu\r\n", w.confirm_w16());
    w.enter(w.lock);
    out("po drugim Enter: ConfirmWin16Lock %lu\r\n", w.confirm_w16());
    w.leave(w.lock);
    out("po Leave: ConfirmWin16Lock %lu\r\n", w.confirm_w16());
    w.leave(w.lock);
    out("po drugim Leave: ConfirmWin16Lock %lu\r\n", w.confirm_w16());

    ddraw_check(&w);

    t0 = now();
    for (i = 0; i < n; i++) {
        w.enter(w.lock);
        w.leave(w.lock);
    }
    out("Enter+Leave: %lu ns na pare (%lu par)\r\n", (DWORD)(us(now() - t0) * 1000 / n), n);
end:
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
