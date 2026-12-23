/*
 * UIDRIVE.EXE krok [krok ...]
 *
 * Obsługuje okna Windows 98 bez człowieka: próby zakładki (cfg/) i instalatora (setup/) na Tecrze.
 * Opis przebiegu w C:\TRIDTEST\UIDRIVE.LOG. „|” w tekście kroku to spacja.
 *   run=POLECENIE     uruchamia program i idzie dalej
 *   win=TEKST         czeka do 20 s na widoczne okno z tym tekstem w tytule; dotyczą go następne kroki
 *   click=NAPIS       naciska przycisk o tym napisie (bez &)
 *   press=ID          naciska przycisk o numerze ID (1 OK, 2 Anuluj, 6 Tak, 7 Nie)
 *   cmd=ID            wysyła do okna WM_COMMAND, jak przycisk ID (komunikaty systemu)
 *   page=TYTUŁ        wybiera stronę arkusza właściwości; następne kroki dotyczą jej pól
 *   combo=ID,N        wybiera N-tą pozycję listy rozwijanej
 *   key=ID,VK         klawisz do pola ID (36 Home, 40 w dół)
 *   edit=ID,TEKST     wpisuje tekst do pola
 *   dump=0            zapisuje do logu napisy, numery i stan pól
 *   shot=PLIK         zrzut okna do BMP
 *   wait=MS
 * Kod wyjścia: 0 wszystkie kroki się udały, n pierwszy nieudany krok.
 */
#include "../../tools/tecra/bench/bench.h"
#include <commctrl.h>
#include <prsht.h>

static HWND g_win, g_page;
static const char *g_find;
static HWND g_hit;

static int has(const char *t, const char *w)
{
    int n = lstrlenA(w);
    for (; lstrlenA(t) >= n; t++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, t, n, w, n) == 2)
            return 1;
    return 0;
}

static BOOL CALLBACK find_top(HWND w, LPARAM l)
{
    char t[256];
    (void)l;
    if (IsWindowVisible(w) && GetWindowTextA(w, t, sizeof t) && has(t, g_find)) {
        g_hit = w;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK find_button(HWND w, LPARAM l)
{
    char t[256], *a, *b;
    (void)l;
    GetWindowTextA(w, t, sizeof t);
    for (a = b = t; *a; a++)
        if (*a != '&')
            *b++ = *a;
    *b = 0;
    if (IsWindowVisible(w) && !lstrcmpiA(t, g_find)) {
        g_hit = w;
        return FALSE;
    }
    return TRUE;
}

/* Pola stron arkusza są o poziom niżej niż przyciski okna, a EnumChildWindows schodzi do wszystkich. */
static int g_button;

static BOOL CALLBACK find_id(HWND w, LPARAM id)
{
    char c[40] = "";

    GetClassNameA(w, c, sizeof c);
    if (IsWindowVisible(w) && GetDlgCtrlID(w) == (int)id && (!g_button || !lstrcmpiA(c, "Button"))) {
        g_hit = w;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK dump_child(HWND w, LPARAM l)
{
    char t[300] = "", c[40] = "";
    (void)l;
    if (!IsWindowVisible(w))
        return TRUE;
    SendMessageA(w, WM_GETTEXT, sizeof t, (LPARAM)t);
    GetClassNameA(w, c, sizeof c);
    out("    %5d %-14s %s%s%s\r\n", GetDlgCtrlID(w), c, t, IsWindowEnabled(w) ? "" : "  [wyłączone]",
        !lstrcmpiA(c, "Button") && SendMessageA(w, BM_GETCHECK, 0, 0) == 1 ? "  [x]" : "");
    return TRUE;
}

static int shot(const char *path)
{
    RECT r;
    LONG x, y;
    HDC src, dst;
    BITMAPINFO b;
    BITMAPFILEHEADER f;
    void *bits;
    HBITMAP bmp;
    int ok = 0;

    SetForegroundWindow(g_win);
    Sleep(500);
    GetWindowRect(g_win, &r);
    x = r.right - r.left;
    y = r.bottom - r.top;
    src = GetDC(NULL);
    dst = CreateCompatibleDC(src);
    ZeroMemory(&b, sizeof b);
    ZeroMemory(&f, sizeof f);
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = x;
    b.bmiHeader.biHeight = y;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 24;
    bmp = CreateDIBSection(src, &b, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp) {
        HGDIOBJ old = SelectObject(dst, bmp);
        HANDLE o;
        DWORD n;
        BitBlt(dst, 0, 0, x, y, src, r.left, r.top, SRCCOPY);
        f.bfType = 0x4D42;
        f.bfOffBits = 54;
        f.bfSize = 54 + (DWORD)((x * 3 + 3) & ~3) * (DWORD)y;
        o = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (o != INVALID_HANDLE_VALUE) {
            ok = WriteFile(o, &f, 14, &n, NULL) && WriteFile(o, &b, 40, &n, NULL)
                 && WriteFile(o, bits, f.bfSize - 54, &n, NULL);
            CloseHandle(o);
        }
        SelectObject(dst, old);
        DeleteObject(bmp);
    }
    DeleteDC(dst);
    ReleaseDC(NULL, src);
    return ok;
}

static int step(char *k, char *v)
{
    HWND at = g_page ? g_page : g_win, w;
    char *a, t[256];
    DWORD t0;
    int i, id = 0;

    for (a = v; *a; a++)
        if (*a == '|')
            *a = ' ';
    for (a = v; *a >= '0' && *a <= '9'; a++)
        id = id * 10 + *a - '0';
    if (*a == ',')
        a++;
    if (!lstrcmpA(k, "wait")) {
        Sleep(id);
        return 1;
    }
    if (!lstrcmpA(k, "run")) {
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof si);
        si.cb = sizeof si;
        if (!CreateProcessA(NULL, v, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
            return 0;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 1;
    }
    if (!lstrcmpA(k, "win")) {
        g_find = v;
        g_page = g_hit = NULL;
        for (t0 = GetTickCount(); !g_hit && GetTickCount() - t0 < 20000; Sleep(200))
            EnumWindows(find_top, 0);
        g_win = g_hit;
        if (!g_win)
            return 0;
        GetWindowTextA(g_win, t, sizeof t);
        out("  okno: %s\r\n", t);
        Sleep(300);
        return 1;
    }
    if (!g_win)
        return 0;
    if (!lstrcmpA(k, "shot"))
        return shot(v);
    if (!lstrcmpA(k, "dump")) {
        EnumChildWindows(at, dump_child, 0);
        return 1;
    }
    if (!lstrcmpA(k, "cmd"))
        return PostMessageA(g_win, WM_COMMAND, id, 0);
    if (!lstrcmpA(k, "page")) {
        for (i = 0; i < 16; i++) {
            if (!SendMessageA(g_win, PSM_SETCURSEL, i, 0))
                continue;
            w = (HWND)SendMessageA(g_win, PSM_GETCURRENTPAGEHWND, 0, 0);
            if (w && GetWindowTextA(w, t, sizeof t) && !lstrcmpiA(t, v)) {
                g_page = w;
                Sleep(200);
                return 1;
            }
        }
        return 0;
    }
    i = !lstrcmpA(k, "click");
    g_button = !lstrcmpA(k, "press");
    g_find = v;
    g_hit = NULL;
    EnumChildWindows(at, i ? find_button : find_id, id);
    if (!g_hit && at != g_win)                  /* OK i Zastosuj są poza stroną */
        EnumChildWindows(g_win, i ? find_button : find_id, id);
    if ((w = g_hit) == NULL)
        return 0;
    if (!lstrcmpA(k, "click") || !lstrcmpA(k, "press")) {
        SetForegroundWindow(g_win);
        PostMessageA(w, BM_CLICK, 0, 0);        /* Post: przycisk może otworzyć okno i nie wrócić */
    } else if (!lstrcmpA(k, "combo")) {
        for (id = 0; *a >= '0' && *a <= '9'; a++)
            id = id * 10 + *a - '0';
        SendMessageA(w, CB_SETCURSEL, id, 0);
        SendMessageA(GetParent(w), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(w), CBN_SELCHANGE), (LPARAM)w);
    } else if (!lstrcmpA(k, "key")) {
        for (id = 0; *a >= '0' && *a <= '9'; a++)
            id = id * 10 + *a - '0';
        PostMessageA(w, WM_KEYDOWN, id, 1);
        PostMessageA(w, WM_KEYUP, id, 0xC0000001);
    } else if (!lstrcmpA(k, "edit"))
        SendMessageA(w, WM_SETTEXT, 0, (LPARAM)a);
    else
        return 0;
    Sleep(300);
    return 1;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *k, *v;
    int n = 0, bad = 0;

    if (bench_open("C:\\TRIDTEST\\UIDRIVE.LOG"))
        ExitProcess(255);
    while (!bad && (k = next_arg(&p)) != NULL) {
        n++;
        out("%s\r\n", k);
        for (v = k; *v && *v != '='; v++)
            ;
        if (*v)
            *v++ = 0;
        if (!step(k, v)) {
            out("  NIEUDANY, blad %lu\r\n", GetLastError());
            bad = n;
        }
    }
    bench_close();
    ExitProcess(bad);
}
