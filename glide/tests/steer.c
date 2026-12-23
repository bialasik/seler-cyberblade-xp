/*
 * STEER.EXE KATALOG PROGRAM[?arg?arg] krok [krok ...]
 *
 * Uruchamia grę i steruje nią jak człowiek przy Tecrze (docs-pl/43, etap V4): mysz przez mouse_event,
 * klawisze przez KEYINJ.VXD (keyinj.s), zrzuty z widocznego bufora. Opis przebiegu w
 * C:\TRIDTEST\GLIDE\STEER.LOG.
 *   wMS      czeka MS milisekund
 *   mX,Y     kursor w punkt X,Y ekranu
 *   cX,Y     to samo i kliknięcie lewym przyciskiem
 *   rDX,DY   ruch względny myszy
 *   kVK      naciśnięcie klawisza o kodzie wirtualnym VK (dziesiętnie, 13 Enter, 27 Esc)
 *   hVK,MS   klawisz przytrzymany MS milisekund
 *   dVK, uVK klawisz w dół, klawisz w górę
 *   eN       N próbek co 20 ms: gdzie jest główny wątek gry (adres i adresy powrotu ze stosu)
 *   pN,MS    N próbek samego adresu co MS milisekund (profil czasu procesora)
 *   sN       zrzut ekranu do C:\TRIDTEST\GLIDE\SN.BMP
 *   l        pliki wczytanych modułów gry spoza jądra systemu
 * Kończy się, gdy gra się zamknie. Po ostatnim kroku zamyka jej okna, a po 5 s kończy proces.
 * Kod wyjścia: 0 gra zamknęła się sama albo po prośbie, 1 trzeba było zakończyć proces, 2 błąd.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include "../../hal/tridicd.h"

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

static void modules(void)
{
    MODULEENTRY32 m;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pi.dwProcessId);
    BOOL ok;

    m.dwSize = sizeof m;
    for (ok = Module32First(h, &m); ok; ok = Module32Next(h, &m))
        if ((DWORD)m.modBaseAddr < 0x80000000u)
            say("  %08lx %s", (DWORD)m.modBaseAddr, m.szExePath);
    CloseHandle(h);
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

/* Glide przełącza bufory początkiem obrazu (0x216C), a GDI czyta zawsze pulpit od adresu 0. Tu widoczny
 * bufor prosto z pamięci karty; adresy z bloku HAL-a, ważne w każdym procesie. Odczyt trwa ok. sekundy,
 * więc główny wątek gry na ten czas staje: inaczej zrzut składa się z kilku klatek. W tym czasie tylko
 * odczyty pamięci, bo zatrzymany wątek może trzymać blokadę systemu. */
static void visible(BYTE *bits, int x, int y)
{
    HANDLE m = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME);
    const TRIDICD *h = m ? MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0) : NULL;
    int i, j;

    if (h && h->magic == TRIDICD_MAGIC && h->mmio && h->fb) {
        DWORD at;
        SuspendThread(pi.hThread);
        Sleep(100);                             /* zaległa zamiana buforów */
        at = *(volatile DWORD *)(h->mmio + 0x216C) & 0x01FFFFFCu;
        if (at && at + (DWORD)(x * y * 2) <= h->fb_size) {
            for (j = 0; j < y; j++) {
                const volatile DWORD *s = (const volatile DWORD *)(h->fb + at + (DWORD)(j * x * 2));
                BYTE *d = bits + (y - 1 - j) * ((x * 3 + 3) & ~3);
                DWORD two = 0;
                for (i = 0; i < x; i++, d += 3) {
                    WORD v = (WORD)(i & 1 ? two >> 16 : (two = s[i / 2]));
                    d[0] = (BYTE)(v << 3 | (v >> 2 & 7));
                    d[1] = (BYTE)((v >> 3 & 0xFC) | (v >> 9 & 3));
                    d[2] = (BYTE)((v >> 8 & 0xF8) | v >> 13);
                }
            }
        } else
            at = 0;
        ResumeThread(pi.hThread);
        if (at)
            say("  zrzut widocznego bufora %06lx", at);
    }
    if (h) UnmapViewOfFile(h);
    if (m) CloseHandle(m);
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
        if (GetDeviceCaps(src, BITSPIXEL) == 16)
            visible(bits, x, y);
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

/* Klawisz przez KEYINJ.VXD (keyinj.s), bo keybd_event nie dociera do DirectInput; bez VxD zwykła droga. */
static void press(BYTE vk, int up)
{
    static HANDLE vxd;
    BYTE sc = (BYTE)MapVirtualKeyA(vk, 0), b[2];
    int ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE;
    DWORD n;

    if (!vxd) {
        vxd = CreateFileA("\\\\.\\" DIR "KEYINJ.VXD", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (vxd == INVALID_HANDLE_VALUE)
            say("  bez KEYINJ.VXD (błąd %lu)", GetLastError());
    }
    b[0] = 0xE0;
    b[ext] = (BYTE)(sc | up << 7);
    if (vxd == INVALID_HANDLE_VALUE || !DeviceIoControl(vxd, 1, b, ext + 1u, NULL, 0, &n, NULL))
        keybd_event(vk, sc, (ext ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0), 0);
}

static void key(BYTE vk, DWORD ms)
{
    press(vk, 0);
    Sleep(ms);
    press(vk, 1);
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

/* Próbki samego EIP co ms milisekund, po kilkanaście w wierszu: gdzie wątek gry spędza czas. */
static void profile(LONG n, DWORD ms)
{
    CONTEXT c;
    char b[400];
    int l = 0;

    while (n-- > 0) {
        c.ContextFlags = CONTEXT_CONTROL;
        SuspendThread(pi.hThread);
        c.Eip = 0;
        GetThreadContext(pi.hThread, &c);
        ResumeThread(pi.hThread);
        l += wsprintfA(b + l, " %lx", c.Eip);
        if (l > 180 || !n) {
            say("  profil%s", b);
            l = 0;
        }
        Sleep(ms);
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
        case 'd': press((BYTE)a, 0); break;
        case 'u': press((BYTE)a, 1); break;
        case 'e': sample(a); break;
        case 'p': profile(a, b ? (DWORD)b : 5); break;
        case 's': where(); shot(a); break;
        case 'l': modules(); break;
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        EnumWindows(close_wnd, (LPARAM)pi.dwProcessId);
        if (WaitForSingleObject(pi.hProcess, 5000) == WAIT_TIMEOUT) {
            say("gra nie zamknęła się na WM_CLOSE, kończę proces");
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 3000);
            ChangeDisplaySettingsA(NULL, 0);    /* zabita gra zostawia swój tryb ekranu */
            r = 1;
        }
    }
    GetExitCodeProcess(pi.hProcess, &code);
    say("koniec, kod gry %lu", code);
    CloseHandle(lg);
    ExitProcess((UINT)r);
}
