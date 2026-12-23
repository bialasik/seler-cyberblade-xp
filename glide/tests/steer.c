/*
 * STEER.EXE KATALOG PROGRAM[?arg?arg] krok [krok ...]
 *
 * Uruchamia grę i steruje nią jak człowiek przy Tecrze (docs-pl/43, etap V4): mysz i klawisze przez
 * mouse_event i keybd_event, zrzuty przez GDI. Opis przebiegu w C:\TRIDTEST\GLIDE\STEER.LOG.
 *   wMS      czeka MS milisekund
 *   mX,Y     kursor w punkt X,Y ekranu
 *   cX,Y     to samo i kliknięcie lewym przyciskiem
 *   rDX,DY   ruch względny myszy
 *   kVK      naciśnięcie klawisza o kodzie wirtualnym VK (dziesiętnie, 13 Enter, 27 Esc)
 *   hVK,MS   klawisz przytrzymany MS milisekund
 *   eN       N próbek co 20 ms: gdzie jest główny wątek gry (adres i adresy powrotu ze stosu)
 *   sN       zrzut ekranu do C:\TRIDTEST\GLIDE\SN.BMP
 * Kończy się, gdy gra się zamknie. Po ostatnim kroku zamyka jej okna, a po 5 s kończy proces.
 * Kod wyjścia: 0 gra zamknęła się sama albo po prośbie, 1 trzeba było zakończyć proces, 2 błąd.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DIR "C:\\TRIDTEST\\GLIDE\\"

static HANDLE lg;
static DWORD t0;
static PROCESS_INFORMATION pi;

static void say(const char *f, ...)
{
    char b[1040];
    va_list a;
    DWORD n;

    n = (DWORD)wsprintfA(b, "%6lu ms  ", GetTickCount() - t0);
    va_start(a, f);
    n += (DWORD)wvsprintfA(b + n, f, a);
    va_end(a);
    lstrcpyA(b + n, "\r\n");
    WriteFile(lg, b, n + 2, &n, NULL);
}

static LONG num(char **p)
{
    LONG v = 0, s = 1;

    if (**p == '-')
        s = -1, (*p)++;
    while (**p >= '0' && **p <= '9')
        v = v * 10 + *(*p)++ - '0';
    if (**p == ',')
        (*p)++;
    return v * s;
}

static void where(void)
{
    char t[80] = "", c[80] = "";
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    POINT p;

    GetCursorPos(&p);
    if (w) {
        GetWindowTextA(w, t, sizeof t);
        GetClassNameA(w, c, sizeof c);
        GetWindowThreadProcessId(w, &pid);
    }
    say("  ekran %dx%d, kursor %ld,%ld, okno \"%s\" (%s)%s", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
        p.x, p.y, t, c, pid == pi.dwProcessId ? ", gra" : "");
}

static void shot(LONG k)
{
    int x = GetSystemMetrics(SM_CXSCREEN), y = GetSystemMetrics(SM_CYSCREEN);
    HDC src = GetDC(NULL), dst = CreateCompatibleDC(src);
    BITMAPINFO b;
    BITMAPFILEHEADER f;
    char path[64];
    void *bits;
    HBITMAP bmp;
    DWORD n;
    HANDLE o;

    ZeroMemory(&b, sizeof b);
    ZeroMemory(&f, sizeof f);
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = x;
    b.bmiHeader.biHeight = y;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 24;
    if ((bmp = CreateDIBSection(src, &b, DIB_RGB_COLORS, &bits, NULL, 0)) != NULL) {
        HGDIOBJ old = SelectObject(dst, bmp);
        BitBlt(dst, 0, 0, x, y, src, 0, 0, SRCCOPY);
        GdiFlush();
        wsprintfA(path, DIR "S%ld.BMP", k);
        o = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        f.bfType = 0x4D42;
        f.bfOffBits = 54;
        f.bfSize = 54 + (DWORD)((x * 3 + 3) & ~3) * (DWORD)y;
        if (o != INVALID_HANDLE_VALUE) {
            WriteFile(o, &f, 14, &n, NULL);
            WriteFile(o, &b, 40, &n, NULL);
            WriteFile(o, bits, f.bfSize - 54, &n, NULL);
            CloseHandle(o);
        }
        SelectObject(dst, old);
        DeleteObject(bmp);
    }
    DeleteDC(dst);
    ReleaseDC(NULL, src);
}

static void key(BYTE vk, DWORD ms)
{
    BYTE sc = (BYTE)MapVirtualKeyA(vk, 0);

    keybd_event(vk, sc, 0, 0);
    Sleep(ms);
    keybd_event(vk, sc, KEYEVENTF_KEYUP, 0);
}

/* Adres z kodu gry albo glide2x.dll (0x65000000); reszta stosu to dane. */
static int code_addr(DWORD a)
{
    BYTE b[6];
    DWORD n;

    return ((a > 0x401000 && a < 0x900000) || (a > 0x65001000 && a < 0x65100000))
        && ReadProcessMemory(pi.hProcess, (void *)(a - 6), b, 6, &n)
        && (b[1] == 0xE8 || (b[0] == 0xFF && b[1] == 0x15) || b[4] == 0xFF || b[3] == 0xFF);
}

static void sample(LONG n)
{
    static DWORD st[256];
    CONTEXT c;
    char b[400];
    DWORD got;
    int i, l, k;

    while (n-- > 0) {
        c.ContextFlags = CONTEXT_CONTROL;
        SuspendThread(pi.hThread);
        got = 0;
        if (GetThreadContext(pi.hThread, &c))
            ReadProcessMemory(pi.hProcess, (void *)c.Esp, st, sizeof st, &got);
        l = wsprintfA(b, "  eip %08lx, powroty", c.Eip);
        for (i = k = 0; i < (int)(got / 4) && k < 10; i++)
            if (code_addr(st[i]))
                l += wsprintfA(b + l, " %lx", st[i]), k++;
        ResumeThread(pi.hThread);
        say("%s", b);
        Sleep(20);
    }
}

static BOOL CALLBACK close_wnd(HWND w, LPARAM pid)
{
    DWORD p = 0;

    GetWindowThreadProcessId(w, &p);
    if (p == (DWORD)pid)
        PostMessageA(w, WM_CLOSE, 0, 0);
    return TRUE;
}

static char *word(char **p)
{
    char *s;

    while (**p == ' ')
        (*p)++;
    if (!**p)
        return NULL;
    s = *p;
    while (**p && **p != ' ')
        (*p)++;
    if (**p)
        *(*p)++ = 0;
    return s;
}

void WinMainCRTStartup(void)
{
    char line[2048], cmd[600], *p, *dir, *exe, *s;
    STARTUPINFOA si;
    DWORD code = 0;
    int r = 0;

    t0 = GetTickCount();
    lg = CreateFileA(DIR "STEER.LOG", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    lstrcpynA(line, GetCommandLineA(), sizeof line);
    p = line;
    word(&p);
    dir = word(&p);
    exe = word(&p);
    if (!dir || !exe)
        ExitProcess(2);
    wsprintfA(cmd, "%s\\%s", dir, exe);
    for (s = cmd; *s; s++)
        if (*s == '?')
            *s = ' ';
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        say("CreateProcess(%s): błąd %lu", cmd, GetLastError());
        ExitProcess(2);
    }
    say("start %s", cmd);
    while ((s = word(&p)) != NULL && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        char c = *s;
        LONG a, b;

        say("%s", s);
        s++;
        a = num(&s);
        b = num(&s);
        switch (c) {
        case 'w': WaitForSingleObject(pi.hProcess, (DWORD)a); break;
        case 'm': SetCursorPos(a, b); mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0); break;
        case 'r': mouse_event(MOUSEEVENTF_MOVE, (DWORD)a, (DWORD)b, 0, 0); break;
        case 'c':
            SetCursorPos(a, b);
            mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
            Sleep(200);
            mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
            Sleep(120);
            mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
            break;
        case 'k': key((BYTE)a, 80); break;
        case 'h': key((BYTE)a, (DWORD)b); break;
        case 'e': sample(a); break;
        case 's': where(); shot(a); break;
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        EnumWindows(close_wnd, (LPARAM)pi.dwProcessId);
        if (WaitForSingleObject(pi.hProcess, 5000) == WAIT_TIMEOUT) {
            say("gra nie zamknęła się na WM_CLOSE, kończę proces");
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
            r = 1;
        }
    }
    GetExitCodeProcess(pi.hProcess, &code);
    say("koniec, kod gry %lu", code);
    CloseHandle(lg);
    ExitProcess((UINT)r);
}
