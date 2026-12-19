/*
 * LOGWAIT.EXE [-click napis ...] [-dump plik] [-close] limit_s plik_logu tekst program [argumenty...]
 *
 * plik_logu „-win”: tekst szukany w napisach okien programu (okna główne i potomne, wielkość liter
 * bez znaczenia, podciąg), dla programów bez logu (3DMark2000: „successfully” w oknie wyniku).
 * -dump: po znalezieniu tekstu zapisuje napisy wszystkich widocznych okien programu do pliku
 * (wynik i szczegóły z okien dialogowych). -close: kończy program komunikatem WM_CLOSE do jego
 * okien zamiast wpisywać quit.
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
 * zabijany i tryb ekranu wraca z rejestru. Po limicie czasu też najpierw wpisuje quit (także po
 * otwarciu konsoli klawiszem `, np. przy nagrywaniu dema: zapis kończy się dopiero przy wyjściu). Kod wyjścia: 0 tekst znaleziony i program
 * wyszedł sam, 1 limit czasu albo koniec bez tekstu, 2 błąd argumentów, 3 błąd uruchomienia,
 * 4 tekst znaleziony, ale program trzeba było zabić.
 */
#include "bench.h"

static char g_buf[65536];
static DWORD g_pid;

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

/* lParam != 0: najpierw ` (otwiera konsolę w grach Quake/Half-Life, gdy jest zamknięta). */
static BOOL CALLBACK type_quit(HWND w, LPARAM tilde)
{
    static const BYTE sc[6] = { 0x29, 0x10, 0x16, 0x17, 0x14, 0x1C };   /* ` q u i t Enter */
    static const BYTE vk[6] = { 0xC0, 'Q', 'U', 'I', 'T', VK_RETURN };
    DWORD pid = 0;
    int i;

    GetWindowThreadProcessId(w, &pid);
    if (pid != g_pid || !IsWindowVisible(w))
        return TRUE;
    for (i = tilde ? 0 : 1; i < 6; i++) {
        PostMessageA(w, WM_KEYDOWN, vk[i], 1 | (LPARAM)sc[i] << 16);
        PostMessageA(w, WM_KEYUP, vk[i], 1 | (LPARAM)sc[i] << 16 | 0xC0000000);
    }
    return TRUE;
}

static int g_win, g_close;
static const char *g_dump;

/* 1: a zawiera b (wielkość liter ASCII bez znaczenia). */
static int has_sub(const char *a, const char *b)
{
    int i, j;

    for (i = 0; a[i]; i++) {
        for (j = 0; b[j] && a[i + j] && (a[i + j] | 0x20) == (b[j] | 0x20); j++)
            ;
        if (!b[j])
            return 1;
    }
    return 0;
}

static const char *g_want;
static int g_hit;
static HANDLE g_out;

static BOOL CALLBACK win_text(HWND w, LPARAM depth)
{
    char text[512], cls[64], line[700];
    DWORD n;

    if (!IsWindowVisible(w))
        return TRUE;
    text[0] = 0;
    GetWindowTextA(w, text, sizeof text);
    if (g_want && text[0] && has_sub(text, g_want))
        g_hit = 1;
    if (g_out != INVALID_HANDLE_VALUE && g_out && text[0]) {
        GetClassNameA(w, cls, sizeof cls);
        wsprintfA(line, "%s%s: %s\r\n", depth ? "  " : "== ", cls, text);
        WriteFile(g_out, line, (DWORD)lstrlenA(line), &n, NULL);
    }
    return TRUE;
}

static BOOL CALLBACK win_top(HWND w, LPARAM unused)
{
    DWORD pid = 0;

    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid != g_pid || !IsWindowVisible(w))
        return TRUE;
    win_text(w, 0);
    EnumChildWindows(w, win_text, 1);
    return TRUE;
}

static int found(const char *log, const char *text)
{
    if (!g_win)
        return log_has(log, text);
    g_want = text;
    g_hit = 0;
    g_out = NULL;
    EnumWindows(win_top, 0);
    return g_hit;
}

static void dump_windows(void)
{
    if (!g_dump)
        return;
    g_want = NULL;
    g_out = CreateFileA(g_dump, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (g_out == INVALID_HANDLE_VALUE)
        return;
    EnumWindows(win_top, 0);
    CloseHandle(g_out);
    g_out = NULL;
}

static BOOL CALLBACK close_top(HWND w, LPARAM unused)
{
    DWORD pid = 0;

    (void)unused;
    GetWindowThreadProcessId(w, &pid);
    if (pid == g_pid && IsWindowVisible(w))
        PostMessageA(w, WM_CLOSE, 0, 0);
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
    char text[128], cls[16];
    LONG style;
    int i;

    (void)unused;
    if (!IsWindowVisible(w) || !IsWindowEnabled(w) || !GetWindowTextA(w, text, sizeof text))
        return TRUE;
    /* Tylko przyciski do naciśnięcia (nie ramki grup, pola wyboru ani napisy). */
    GetClassNameA(w, cls, sizeof cls);
    style = GetWindowLongA(w, GWL_STYLE) & 0xF;
    if (lstrcmpiA(cls, "Button") != 0
        || (style != BS_PUSHBUTTON && style != BS_DEFPUSHBUTTON && style != BS_OWNERDRAW))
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

/* Trzy próby wpisania quit po 5 s (bez `, z `, bez `): konsola mogła być otwarta albo nie.
 * 1: program wyszedł sam. */
static int ask_quit(PROCESS_INFORMATION *pi)
{
    int k;

    for (k = 0; k < 3; k++) {
        if (g_close)
            EnumWindows(close_top, 0);
        else
            EnumWindows(type_quit, k == 1);
        if (WaitForSingleObject(pi->hProcess, 5000) != WAIT_TIMEOUT)
            return 1;
    }
    return 0;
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
    while (lim && lim[0] == '-' && !(lim[1] >= '0' && lim[1] <= '9')) {
        if (lstrcmpA(lim, "-click") == 0) {
            char *t = next_arg(&p);
            if (!t || g_nclick == MAX_CLICK)
                ExitProcess(2);
            g_click[g_nclick++] = t;
        } else if (lstrcmpA(lim, "-dump") == 0) {
            if (!(g_dump = next_arg(&p)))
                ExitProcess(2);
        } else if (lstrcmpA(lim, "-close") == 0) {
            g_close = 1;
        } else
            ExitProcess(2);
        lim = next_arg(&p);
    }
    log = next_arg(&p);
    text = next_arg(&p);
    while (*p == ' ')
        p++;
    if (!lim || !log || !text || !*p)
        ExitProcess(2);
    g_win = lstrcmpA(log, "-win") == 0;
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
            code = !g_win && log_has(log, text) ? 0 : 1;
            break;
        }
        if (found(log, text)) {
            Sleep(1000);
            dump_windows();
            code = ask_quit(&pi) ? 0 : 4;
            if (code)
                kill_it(&pi);
            break;
        }
        if (g_nclick)
            EnumWindows(click_top, 0);
        if (limit && GetTickCount() - start > limit * 1000) {
            if (!ask_quit(&pi))
                kill_it(&pi);
            break;
        }
    }
    CloseHandle(pi.hProcess);
    ExitProcess(code);
}
