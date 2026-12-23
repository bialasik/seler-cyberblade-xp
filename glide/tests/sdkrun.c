/*
 * SDKRUN.EXE KATALOG PLIK.IMG OD DO [argumenty testu]
 *
 * Programy testowe 3dfx (testNN.exe z Glide2/Glide3 Diagnostics Kit) po kolei, każdy na kilka klatek (-n N, wtedy
 * nie pytają o klawisz; naciśnięty kończy test, więc dostają go tylko te, które stoją od 3 s). Klatki zapisuje nasza biblioteka (shot= w GLIDE.INI, GLSHOT.IMG), a ten program
 * zbiera je do jednego pliku w formacie CT.IMG jako sNN. Dziennik: C:\TRIDTEST\GLIDE\SDK.LOG. sdk.sh, sdkcmp.py.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "imgpack.h"

#define SHOT "C:\\TRIDTEST\\GLSHOT.IMG"
#define SDK_LOG "C:\\TRIDTEST\\GLIDE\\SDK.LOG"

static HANDLE lg, out;
static DWORD pid;
static int keys;

static void say(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    DWORD n;

    va_start(ap, fmt);
    n = (DWORD)wvsprintfA(b, fmt, ap);
    va_end(ap);
    b[n++] = '\r';
    b[n++] = '\n';
    WriteFile(lg, b, n, &n, NULL);
}

static BOOL CALLBACK press(HWND w, LPARAM quit)
{
    DWORD p;

    GetWindowThreadProcessId(w, &p);
    if (p == pid && IsWindowVisible(w)) {
        PostMessageA(w, quit ? WM_CLOSE : WM_CHAR, quit ? 0 : ' ', quit ? 0 : 0x00390001);
        keys++;
        return FALSE;
    }
    return TRUE;
}

/* Klatki z GLSHOT.IMG (numer, szerokość, wysokość, piksele) do pliku wynikowego; zwraca ich liczbę. */
static int collect(const char *name)
{
    static WORD px[1280 * 1024], pk[2 * 1280 * 1024];
    struct { DWORD frame; WORD w, h; } hd;
    HANDLE f = CreateFileA(SHOT, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n;
    int k = 0;

    if (f == INVALID_HANDLE_VALUE)
        return 0;
    while (ReadFile(f, &hd, sizeof hd, &n, NULL) && n == sizeof hd && (DWORD)hd.w * hd.h <= 1280 * 1024
           && ReadFile(f, px, (DWORD)hd.w * hd.h * 2, &n, NULL) && n == (DWORD)hd.w * hd.h * 2)
        img_write(out, name, k++, hd.w, hd.h, px, pk);
    CloseHandle(f);
    DeleteFileA(SHOT);
    return k;
}

static void test(const char *dir, int nn, const char *args)
{
    char cmd[600], name[8];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD t, code = 0;
    int done = 0, shots;

    wsprintfA(cmd, "%s\\TEST%02d.EXE", dir, nn);
    if (GetFileAttributesA(cmd) == 0xFFFFFFFFu)
        return;
    wsprintfA(cmd, "%s\\TEST%02d.EXE %s", dir, nn, args);
    DeleteFileA(SHOT);
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    t = GetTickCount();
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        say("s%02d: CreateProcess, błąd %lu", nn, GetLastError());
        return;
    }
    pid = pi.dwProcessId;
    keys = 0;
    while (!done && GetTickCount() - t < 9000) {
        done = WaitForSingleObject(pi.hProcess, 3000) == WAIT_OBJECT_0;
        if (!done)
            EnumWindows(press, 0);
    }
    if (!done) {
        EnumWindows(press, 1);
        if (WaitForSingleObject(pi.hProcess, 1500) != WAIT_OBJECT_0) {
            TerminateProcess(pi.hProcess, 99);
            WaitForSingleObject(pi.hProcess, 1000);
        }
    }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    wsprintfA(name, "s%02d", nn);
    shots = collect(name);
    say("s%02d: %s, kod %ld, %lu ms, klawiszy %d, klatek %d", nn, done ? "koniec" : "PRZERWANY", (LONG)code,
        GetTickCount() - t, keys, shots);
}

static char *word(char **p)
{
    char *s = *p;

    while (*s == ' ') s++;
    *p = s;
    while (**p && **p != ' ') ++*p;
    if (**p) *(*p)++ = 0;
    return s;
}

static int num(const char *s)
{
    int v = 0;

    while (*s >= '0' && *s <= '9')
        v = v * 10 + *s++ - '0';
    return v;
}

void WINAPI WinMainCRTStartup(void)
{
    static char line[600];
    char *p = line, *dir, *dst;
    int from, to;
    DEVMODEA dm;

    lstrcpynA(line, GetCommandLineA(), sizeof line);
    word(&p);
    dir = word(&p);
    dst = word(&p);
    from = num(word(&p));
    to = num(word(&p));
    lg = CreateFileA(SDK_LOG, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    out = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (lg == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    ZeroMemory(&dm, sizeof dm);         /* jeden tryb na cały przebieg, jak w CONFORM.EXE */
    dm.dmSize = sizeof dm;
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    dm.dmPelsWidth = 640;
    dm.dmPelsHeight = 480;
    dm.dmBitsPerPel = 16;
    ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN);
    for (; from <= to; from++)
        test(dir, from, p);
    ChangeDisplaySettingsA(NULL, 0);
    ExitProcess(0);
}
