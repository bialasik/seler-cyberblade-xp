/*
 * GDISTRES.EXE: GDI pracujące równolegle z programem testowym DirectDraw/Direct3D
 * (docs/05-testing-on-the-tecra.md, kryterium „30 minut bez zawieszenia” z docs/06).
 *
 *   GDISTRES plik_wyników limit_s program [argumenty programu]
 *
 * Uruchamia program jako proces potomny i dopóki on działa, rysuje przez GDI we własnym
 * oknie 340x240 w prawym dolnym rogu pulpitu 1024x768, nad paskiem zadań (poza oknami DDTEST, D3DBENCH i Quake 3):
 * wypełnienia PatBlt, kopie BitBlt w obrębie okna, tekst, pojedyncze piksele SetPixel.
 * Po każdej kopii sprawdza odczytem GetPixel narożniki i środek celu. Okno nie bierze
 * pierwszego planu, żeby program potomny mógł przejść w pełny ekran. Okno jest na wierzchu
 * (WS_EX_TOPMOST), a próbka liczy się tylko wtedy, gdy WindowFromPoint wskazuje to okno:
 * GetPixel w Win98 zwraca w zasłoniętym miejscu piksel okna, które zasłania, a nie
 * CLR_INVALID (sprawdzone na Tecrze). Pozostałe próbki są pomijane.
 *
 * Po limicie czasu program potomny jest kończony (kod 0xDEAD). Kod wyjścia: kod programu
 * potomnego, gdy różny od 0; inaczej 200, gdy były złe piksele GDI; inaczej 0. Bez CRT.
 * Kod własny.
 */
#include "bench.h"

#define WIN_X   672
#define WIN_Y   480
#define WIN_W   340
#define WIN_H   240

static DWORD g_seed = 12345;

static DWORD rnd(DWORD n)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return (g_seed >> 8) % n;
}

static COLORREF pick_color(void)
{
    static const COLORREF c[] = {
        RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0),
        RGB(255, 0, 255), RGB(0, 255, 255), RGB(255, 255, 255), RGB(0, 0, 0),
    };
    return c[rnd(8)];
}

/* Porównanie z tolerancją: w 16 bpp składowe są obcięte do 5 albo 6 bitów, a GetPixel
 * może je rozwinąć różnie (0xF8 albo 0xFF). */
static int same(COLORREF a, COLORREF b)
{
    int i;

    for (i = 0; i < 24; i += 8) {
        int x = (int)((a >> i) & 0xFF), y = (int)((b >> i) & 0xFF);
        if (x - y > 8 || y - x > 8)
            return 0;
    }
    return 1;
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcA(h, m, w, l);
}

static DWORD g_iter, g_checked, g_skipped, g_bad;

static HWND g_wnd;

static void check(HDC dc, int x, int y, COLORREF want)
{
    POINT pt = { WIN_X + x, WIN_Y + y };
    COLORREF got;

    if (WindowFromPoint(pt) != g_wnd) {
        g_skipped++;
        return;
    }
    got = GetPixel(dc, x, y);
    if (got == CLR_INVALID) {
        g_skipped++;
        return;
    }
    g_checked++;
    if (!same(got, want)) {
        if (g_bad < 10)
            out("  zly piksel GDI (%d,%d): %06lx zamiast %06lx\r\n", x, y,
                (DWORD)got, (DWORD)want);
        g_bad++;
    }
}

/* Jedna iteracja: wypełnienie, kopia w inne miejsce, sprawdzenie, tekst, piksele. */
static void gdi_step(HWND wnd)
{
    HDC dc = GetDC(wnd);
    COLORREF c = pick_color();
    HBRUSH br = CreateSolidBrush(c), old;
    int w = 8 + (int)rnd(120), h = 8 + (int)rnd(80);
    int sx = (int)rnd(WIN_W - w), sy = (int)rnd(WIN_H - h);
    int dx = (int)rnd(WIN_W - w), dy = (int)rnd(WIN_H - h);
    int i;

    if (!dc) {
        DeleteObject(br);
        return;
    }
    old = SelectObject(dc, br);
    PatBlt(dc, sx, sy, w, h, PATCOPY);
    SelectObject(dc, old);
    DeleteObject(br);
    BitBlt(dc, dx, dy, w, h, dc, sx, sy, SRCCOPY);
    check(dc, dx, dy, c);
    check(dc, dx + w - 1, dy, c);
    check(dc, dx, dy + h - 1, c);
    check(dc, dx + w - 1, dy + h - 1, c);
    check(dc, dx + w / 2, dy + h / 2, c);
    if ((g_iter & 7) == 0) {
        SetBkColor(dc, pick_color());
        SetTextColor(dc, pick_color());
        TextOutA(dc, (int)rnd(WIN_W - 120), (int)rnd(WIN_H - 16), "GDISTRES 0123", 13);
    }
    for (i = 0; i < 4; i++) {
        int x = (int)rnd(WIN_W), y = (int)rnd(WIN_H);
        COLORREF p = pick_color();
        SetPixel(dc, x, y, p);
        check(dc, x, y, p);
    }
    ReleaseDC(wnd, dc);
    g_iter++;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path, *lim, *child;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    WNDCLASSA wc;
    HWND wnd;
    MSG msg;
    DWORD limit, code = 0, start, t;
    int timed_out = 0;

    path = next_arg(&p);
    lim = next_arg(&p);
    while (*p == ' ')
        p++;
    child = p;
    if (!path || !lim || !*child)
        ExitProcess(254);
    for (limit = 0; *lim >= '0' && *lim <= '9'; lim++)
        limit = limit * 10 + (DWORD)(*lim - '0');
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("GDISTRES, limit %lu s, program: %s\r\n", limit, child);

    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(GRAY_BRUSH);
    wc.lpszClassName = "GdiStres";
    RegisterClassA(&wc);
    g_wnd = wnd = CreateWindowExA(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "GdiStres", "GDISTRES", WS_POPUP,
                          WIN_X, WIN_Y, WIN_W, WIN_H, NULL, NULL, wc.hInstance, NULL);
    if (!wnd) {
        out("BLAD: CreateWindowEx %lu\r\nkoniec, kod 253\r\n", GetLastError());
        bench_close();
        ExitProcess(253);
    }
    ShowWindow(wnd, SW_SHOWNOACTIVATE);
    UpdateWindow(wnd);

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, child, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        out("BLAD: CreateProcess %lu\r\nkoniec, kod 252\r\n", GetLastError());
        bench_close();
        ExitProcess(252);
    }
    CloseHandle(pi.hThread);
    start = GetTickCount();
    for (;;) {
        int i;

        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT)
            break;
        t = GetTickCount() - start;
        if (limit && t > limit * 1000) {
            TerminateProcess(pi.hProcess, 0xDEAD);
            WaitForSingleObject(pi.hProcess, 5000);
            timed_out = 1;
            break;
        }
        for (i = 0; i < 16; i++)
            gdi_step(wnd);
        Sleep(0);
    }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    t = GetTickCount() - start;
    DestroyWindow(wnd);
    out("program: kod %lu%s, %lu ms\r\n", code, timed_out ? " (limit czasu)" : "", t);
    out("GDI: %lu iteracji, sprawdzone piksele %lu, pominiete %lu, zle piksele %lu\r\n",
        g_iter, g_checked, g_skipped, g_bad);
    if (!code && g_bad)
        code = 200;
    out("koniec, kod %lu\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
