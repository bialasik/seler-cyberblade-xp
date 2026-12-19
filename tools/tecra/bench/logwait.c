/*
 * LOGWAIT.EXE [-click napis ...] limit_s plik_logu tekst program [argumenty...]
 *
 * -click: dopóki tekstu nie ma w logu, co 250 ms szuka w oknach programu przycisku o tym napisie
 * (bez '&', wielkość liter bez znaczenia) i naciska go raz (BM_CLICK). Dla programów startowych
 * z oknem menu przed silnikiem (Opposing Force Demo: przycisk „Console”). Można podać kilka.
 *
 * Uruchamia program (z bieżącym katalogiem agenta) i co 250 ms czyta plik logu. Gdy
 * w logu pojawi się tekst (bez spacji), czeka 1 s i wpisuje do okien programu „quit” i Enter
 * jako komunikaty klawiszy (kody skanowania jak z klawiatury: Quake 2 czyta je z lParam).
 * Dla gier, które po timedemo zostają w konsoli (Quake 2: komendy po map są odkładane do
 * wejścia klienta do gry, którego przy odtwarzaniu dema nie ma). Gra wychodzi sama, więc ICD
 * oddaje układ normalnie. Dopiero gdy po 15 s nadal działa (albo minie limit), proces jest
 * zabijany i tryb ekranu wraca z rejestru. Kod wyjścia: 0 tekst znaleziony i program
 * wyszedł sam, 1 limit czasu albo koniec bez tekstu, 2 błąd argumentów, 3 błąd uruchomienia,
 * 4 tekst znaleziony, ale program trzeba było zabić.
 */
#include "bench.h"

static char g_buf[65536];

/* 1: plik zawiera tekst. Czyta ostatnie 64 KB (wynik timedemo jest na końcu). */
static int log_has(const char *path, const char *text)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0, n, i, j;

    if (f == INVALID_HANDLE_VALUE)
        return 0;
    size = GetFileSize(f, NULL);
    if (size != 0xFFFFFFFFu && size > sizeof g_buf - 1)
        SetFilePointer(f, (LONG)(size - (sizeof g_buf - 1)), NULL, FILE_BEGIN);
    if (!ReadFile(f, g_buf, sizeof g_buf - 1, &got, NULL))
        got = 0;
    CloseHandle(f);
    n = (DWORD)lstrlenA(text);
    for (i = 0; n && i + n <= got; i++) {
        for (j = 0; j < n && g_buf[i + j] == text[j]; j++)
            ;
        if (j == n)
            return 1;
    }
    return 0;
}

static DWORD g_pid;

static BOOL CALLBACK type_quit(HWND w, LPARAM unused)
{
    static const BYTE sc[5] = { 0x10, 0x16, 0x17, 0x14, 0x1C };   /* q u i t Enter */
    static const BYTE vk[5] = { 'Q', 'U', 'I', 'T', VK_RETURN };
    DWORD pid = 0;
    int i;

    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid != g_pid || !IsWindowVisible(w))
        return TRUE;
    for (i = 0; i < 5; i++) {
        PostMessageA(w, WM_KEYDOWN, vk[i], 1 | (LPARAM)sc[i] << 16);
        PostMessageA(w, WM_KEYUP, vk[i], 1 | (LPARAM)sc[i] << 16 | 0xC0000000);
    }
    return TRUE;
}

#define MAX_CLICK 4
static char *g_click[MAX_CLICK];
static int g_clicked[MAX_CLICK], g_nclick;

/* 1: napis okna równy wzorcowi po pominięciu '&' i bez względu na wielkość liter. */
static int label_eq(const char *w, const char *pat)
{
    for (;;) {
        while (*w == '&')
            w++;
        if (!*w || !*pat)
            return !*w && !*pat;
        if ((*w | 0x20) != (*pat | 0x20))
            return 0;
        w++, pat++;
    }
}

static BOOL CALLBACK click_child(HWND w, LPARAM unused)
{
    char text[128];
    int i;

    (void)unused;
    if (!IsWindowVisible(w) || !IsWindowEnabled(w) || !GetWindowTextA(w, text, sizeof text))
        return TRUE;
    for (i = 0; i < g_nclick; i++)
        if (!g_clicked[i] && label_eq(text, g_click[i])) {
            g_clicked[i] = 1;
            PostMessageA(w, BM_CLICK, 0, 0);
        }
    return TRUE;
}

static BOOL CALLBACK click_top(HWND w, LPARAM unused)
{
    DWORD pid = 0;

    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid == g_pid && IsWindowVisible(w))
        EnumChildWindows(w, click_child, 0);
    return TRUE;
}

static void kill_it(PROCESS_INFORMATION *pi)
{
    TerminateProcess(pi->hProcess, 0);
    WaitForSingleObject(pi->hProcess, 5000);
    ChangeDisplaySettingsA(NULL, 0);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *lim, *log, *text;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD limit = 0, start, code = 1;

    lim = next_arg(&p);
    while (lim && lstrcmpA(lim, "-click") == 0) {
        char *t = next_arg(&p);
        if (!t || g_nclick == MAX_CLICK)
            ExitProcess(2);
        g_click[g_nclick++] = t;
        lim = next_arg(&p);
    }
    log = next_arg(&p);
    text = next_arg(&p);
    while (*p == ' ')
        p++;
    if (!lim || !log || !text || !*p)
        ExitProcess(2);
    while (*lim >= '0' && *lim <= '9')
        limit = limit * 10 + (DWORD)(*lim++ - '0');
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, p, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        ExitProcess(3);
    CloseHandle(pi.hThread);
    g_pid = pi.dwProcessId;
    start = GetTickCount();
    for (;;) {
        if (WaitForSingleObject(pi.hProcess, 250) != WAIT_TIMEOUT) {
            code = log_has(log, text) ? 0 : 1;
            break;
        }
        if (log_has(log, text)) {
            int k;
            Sleep(1000);
            code = 4;
            for (k = 0; k < 3 && code == 4; k++) {
                EnumWindows(type_quit, 0);
                if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_TIMEOUT)
                    code = 0;
            }
            if (code)
                kill_it(&pi);
            break;
        }
        if (g_nclick)
            EnumWindows(click_top, 0);
        if (limit && GetTickCount() - start > limit * 1000) {
            kill_it(&pi);
            break;
        }
    }
    CloseHandle(pi.hProcess);
    ExitProcess(code);
}
