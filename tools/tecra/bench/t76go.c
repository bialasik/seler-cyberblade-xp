/*
 * T76GO.EXE wynik krok [krok ...]
 *
 * Automatyzacja Tibii 7.6 z pulpitu Tecry (docs/11, docs/39): serwer YurOTS, klient, adres
 * serwera logowania, logowanie, zrzut okna, pomiar FPS w grze z licznikami HAL-a. Kroki
 * wykonuje po kolei i każdy opisuje w pliku wynik; pierwszy nieudany kończy program.
 *
 *   server           uruchamia YurOTS.exe (gdy nie działa) i czeka, aż port 7171 na adresie
 *                    z kroku ip (domyślnie 192.168.1.82) przyjmie połączenie (do 180 s)
 *   client           uruchamia Tibia.exe (gdy nie ma okna TibiaClient), czeka na okno i listę
 *                    serwerów logowania w pamięci klienta
 *   ip ADRES         wpisuje ADRES do czterech wpisów listy serwerów logowania w pamięci
 *                    klienta (port 7171), jak IP changer; kolejne kroki server używają ADRESU
 *   login KONTO HASŁO  Enter Game, konto, Tab, hasło, Enter, po 4 s Enter (pierwsza postać
 *                    na liście), potem czeka do 30 s, aż klient zacznie rysować grę
 *   click X Y        kliknięcie lewym przyciskiem w obszarze klienta okna
 *   mouse X Y        kursor myszy w punkt X Y ekranu (SetCursorPos; click kursora nie rusza)
 *   type TEKST       litery i cyfry jako klawisze (bez spacji)
 *   key NAZWA        enter, tab, esc, space, up, down, left, right, f1..f12 (bez Ctrl i Shift:
 *                    PostMessage nie zmienia stanu klawiszy w kliencie)
 *   wait MS          czeka
 *   shot PLIK        zrzut obszaru klienta okna do BMP 24-bit
 *   fps S PLIK       S sekund: co sekundę FPS klienta (to samo, co „Current framerate”
 *                    w opcjach), do PLIK liczniki HAL-a przed i po (t76stats.py)
 *   close            WM_CLOSE do klienta, w grze Exit w oknie Warning; czeka na koniec
 *   stopserver       kończy YurOTS.exe
 *
 * Adresy w pamięci klienta dotyczą wyłącznie Tibia.exe 7.6 (671 744 B); przed użyciem
 * sprawdzamy bajty kodu, który czyta FPS. Lista serwerów: 4 wpisy po 0x70 B od 0x5EFBC0,
 * nazwa hosta na +0 (do 100 B), port na +0x64. FPS: double pod 0x5F6DE8, liczony przez klienta
 * z liczby klatek w oknie co najmniej 1 s (licznik 0x5F7028). Kod wyjścia: 0 wszystkie kroki
 * udane, 1 krok nieudany, 2 błąd argumentów.
 */
#include "bench.h"
#include "tridev.h"
#include <tlhelp32.h>
#include <winsock.h>

#define TIBIA_DIR "C:\\WINDOWS\\Pulpit\\TIBIA\\Tibia76\\tibia76"
#define OTS_DIR   "C:\\WINDOWS\\Pulpit\\TIBIA\\YurOTS By Krysiek\\ots"
#define OTS_EXE   "YUROTS.EXE"

#define SERVERS    0x5EFBC0u
#define SERVER_LEN 0x70u
#define SERVER_PORT_OFS 0x64u
#define FPS_VAR    0x5F6DE8u
#define FRAMES_VAR 0x5F7028u
#define FPS_CODE   0x456960u
#define LOGIN_PORT 7171

static const BYTE fps_code[7] = { 0xDD, 0x05, 0xE8, 0x6D, 0x5F, 0x00, 0xC3 };   /* fld [FPS_VAR]; ret */
static char g_ip[32] = "192.168.1.82";
static HWND g_win;
static DWORD g_pid;
static HANDLE g_proc;

static unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static DWORD num(const char *s)
{
    DWORD v = 0;
    while (s && *s >= '0' && *s <= '9')
        v = v * 10 + (DWORD)(*s++ - '0');
    return v;
}

/* „12.34” z wartości razy 100 (wvsprintf nie zna liczb zmiennoprzecinkowych). */
static void out_fixed(const char *label, LONG v100)
{
    out("%s%ld.%02ld", label, v100 / 100, (v100 < 0 ? -v100 : v100) % 100);
}

/* ---------- procesy ---------- */

/* PID procesu o nazwie pliku name (bez ścieżki, wielkość liter bez znaczenia), 0: brak. */
static DWORD find_process(const char *name)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 pe;
    DWORD pid = 0;

    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    pe.dwSize = sizeof pe;
    for (BOOL ok = Process32First(snap, &pe); ok && !pid; ok = Process32Next(snap, &pe)) {
        const char *b = pe.szExeFile, *p;
        for (p = b; *p; p++)
            if (*p == '\\')
                b = p + 1;
        if (!lstrcmpiA(b, name))
            pid = pe.th32ProcessID;
    }
    CloseHandle(snap);
    return pid;
}

static int start(const char *dir, const char *exe, DWORD flags)
{
    char path[MAX_PATH];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    wsprintfA(path, "%s\\%s", dir, exe);
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(path, NULL, NULL, NULL, FALSE, flags, NULL, dir, &si, &pi)) {
        out("  CreateProcess %s: błąd %lu\r\n", path, GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    out("  uruchomiony %s (PID %08lX)\r\n", path, pi.dwProcessId);
    return 1;
}

/* ---------- serwer ---------- */

static int port_open(const char *ip, int port)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    int ok;

    if (s == INVALID_SOCKET)
        return 0;
    ZeroMemory(&a, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = inet_addr(ip);
    ok = connect(s, (struct sockaddr *)&a, sizeof a) == 0;
    closesocket(s);
    return ok;
}

static int step_server(void)
{
    WSADATA wsa;
    DWORD t0 = GetTickCount();

    if (WSAStartup(MAKEWORD(1, 1), &wsa)) {
        out("  WSAStartup nieudany\r\n");
        return 0;
    }
    if (find_process(OTS_EXE))
        out("  YurOTS już działa\r\n");
    else if (!start(OTS_DIR, OTS_EXE, CREATE_NEW_CONSOLE))
        return 0;
    while (!port_open(g_ip, LOGIN_PORT)) {
        if (GetTickCount() - t0 > 180000) {
            out("  port %s:%d nie odpowiada po 180 s\r\n", g_ip, LOGIN_PORT);
            return 0;
        }
        Sleep(1000);
    }
    out("  port %s:%d przyjmuje połączenia po %lu ms\r\n", g_ip, LOGIN_PORT, GetTickCount() - t0);
    return 1;
}

static int step_stopserver(void)
{
    DWORD pid = find_process(OTS_EXE);
    HANDLE h;

    if (!pid) {
        out("  YurOTS nie działa\r\n");
        return 1;
    }
    h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!h || !TerminateProcess(h, 0)) {
        out("  nie udało się zakończyć YurOTS\r\n");
        return 0;
    }
    CloseHandle(h);
    out("  YurOTS zakończony\r\n");
    return 1;
}

/* ---------- klient ---------- */

static int attach(void)
{
    HWND w = FindWindowA("TibiaClient", NULL);
    DWORD pid = 0;

    if (!w)
        return 0;
    GetWindowThreadProcessId(w, &pid);
    if (w == g_win && pid == g_pid && g_proc)
        return 1;
    if (g_proc)
        CloseHandle(g_proc);
    g_win = w;
    g_pid = pid;
    g_proc = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    return g_proc != NULL;
}

static int peek(DWORD addr, void *buf, DWORD n)
{
    DWORD got = 0;
    return g_proc && ReadProcessMemory(g_proc, (LPCVOID)addr, buf, n, &got) && got == n;
}

static int poke(DWORD addr, const void *buf, DWORD n)
{
    DWORD put = 0;
    return g_proc && WriteProcessMemory(g_proc, (LPVOID)addr, (LPVOID)buf, n, &put) && put == n;
}

/* 1: w oknie działa znany Tibia.exe 7.6. */
static int known_client(void)
{
    BYTE b[sizeof fps_code];
    if (!attach() || !peek(FPS_CODE, b, sizeof b) || memcmp(b, fps_code, sizeof b)) {
        out("  brak okna TibiaClient albo inna wersja Tibia.exe niż 7.6\r\n");
        return 0;
    }
    return 1;
}

static int client_size(LONG *w, LONG *h)
{
    RECT r;
    if (!attach() || !GetClientRect(g_win, &r))
        return 0;
    *w = r.right;
    *h = r.bottom;
    return 1;
}

static int step_client(void)
{
    DWORD t0 = GetTickCount();
    char host[16];
    LONG w, h;

    if (attach())
        out("  klient już działa\r\n");
    else if (!start(TIBIA_DIR, "Tibia.exe", 0))
        return 0;
    while (!attach() || !IsWindowVisible(g_win) || !client_size(&w, &h) || w < 500 || h < 370) {
        if (GetTickCount() - t0 > 70000) {
            out("  brak okna klienta po 70 s\r\n");
            return 0;
        }
        Sleep(250);
    }
    if (!known_client())
        return 0;
    while (!peek(SERVERS, host, sizeof host) || !host[0]) {
        if (GetTickCount() - t0 > 90000) {
            out("  lista serwerów pusta po 90 s\r\n");
            return 0;
        }
        Sleep(250);
    }
    host[sizeof host - 1] = 0;
    out("  okno %ldx%ld po %lu ms, pierwszy serwer: %s\r\n", w, h, GetTickCount() - t0, host);
    return 1;
}

static int step_ip(const char *ip)
{
    char host[100];
    DWORD port = LOGIN_PORT, i, n = (DWORD)lstrlenA(ip) + 1;

    if (n > sizeof g_ip || n > sizeof host) {
        out("  za długi adres\r\n");
        return 0;
    }
    lstrcpyA(g_ip, ip);
    if (!known_client())
        return 1;                           /* sam adres dla kroku server */
    for (i = 0; i < 4; i++) {
        DWORD a = SERVERS + i * SERVER_LEN;
        if (!poke(a, ip, n) || !poke(a + SERVER_PORT_OFS, &port, 4)
            || !peek(a, host, n) || lstrcmpA(host, ip)) {
            out("  zapis wpisu %lu nieudany\r\n", i);
            return 0;
        }
    }
    out("  4 serwery logowania: %s:%d\r\n", ip, LOGIN_PORT);
    return 1;
}

/* ---------- wejście ---------- */

static void click(LONG x, LONG y)
{
    LPARAM pt = MAKELPARAM(x, y);
    PostMessageA(g_win, WM_MOUSEMOVE, 0, pt);
    Sleep(120);
    PostMessageA(g_win, WM_LBUTTONDOWN, MK_LBUTTON, pt);
    Sleep(150);
    PostMessageA(g_win, WM_LBUTTONUP, 0, pt);
    Sleep(300);
}

/* Klawisz jako komunikaty jak z klawiatury; WM_CHAR robi TranslateMessage w pętli klienta. */
static void press(BYTE vk)
{
    LPARAM sc = (LPARAM)MapVirtualKeyA(vk, 0) << 16;

    PostMessageA(g_win, WM_KEYDOWN, vk, 1 | sc);
    Sleep(30);
    PostMessageA(g_win, WM_KEYUP, vk, 1 | sc | 0xC0000000);
    Sleep(60);
}

static int type_text(const char *s)
{
    for (; *s; s++) {
        char c = *s;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return 0;
        press((BYTE)c);
    }
    return 1;
}

static int key_by_name(const char *n)
{
    static const struct { const char *name; BYTE vk; } keys[] = {
        { "enter", VK_RETURN }, { "tab", VK_TAB }, { "esc", VK_ESCAPE }, { "up", VK_UP },
        { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT }, { "space", VK_SPACE },
    };
    unsigned i;

    if (!attach())
        return 0;
    if ((n[0] | 32) == 'f' && n[1] >= '1' && n[1] <= '9') {
        DWORD f = num(n + 1);
        if (f >= 1 && f <= 12) {
            press((BYTE)(VK_F1 + f - 1));
            return 1;
        }
    }
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (!lstrcmpiA(n, keys[i].name)) {
            press(keys[i].vk);
            return 1;
        }
    return 0;
}

static DWORD frames_now(void)
{
    DWORD f = 0;
    peek(FRAMES_VAR, &f, 4);
    return f;
}

static LONG fps_now(void)
{
    double d = 0;
    if (!peek(FPS_VAR, &d, sizeof d))
        return -1;
    return (LONG)(d * 100.0 + 0.5);
}

static int step_login(const char *acc, const char *pass)
{
    LONG w, h;

    if (!known_client() || !client_size(&w, &h))
        return 0;
    SetForegroundWindow(g_win);
    click(118, h - 216);                    /* Enter Game: menu przy lewym dolnym rogu */
    Sleep(1200);
    if (!type_text(acc))
        return 0;
    press(VK_TAB);
    if (!type_text(pass))
        return 0;
    press(VK_RETURN);
    out("  wysłane konto i hasło\r\n");
    Sleep(4000);
    press(VK_RETURN);                    /* lista postaci: pierwsza zaznaczona */
    out("  wybrana postać\r\n");
    Sleep(5000);
    out_fixed("  FPS po wejściu: ", fps_now());
    out("\r\n");
    return 1;
}

/* ---------- zrzut ---------- */

static int step_shot(const char *path)
{
    LONG x, y;
    HDC src, dst;
    BITMAPINFO b;
    BITMAPFILEHEADER f;
    void *bits;
    HBITMAP bmp;
    int ok = 0;

    if (!client_size(&x, &y))
        return 0;
    src = GetDC(g_win);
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
        if (BitBlt(dst, 0, 0, x, y, src, 0, 0, SRCCOPY)) {
            HANDLE o = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            DWORD n;
            f.bfType = 0x4D42;
            f.bfOffBits = 54;
            f.bfSize = 54 + (DWORD)((x * 3 + 3) & ~3) * (DWORD)y;
            if (o != INVALID_HANDLE_VALUE) {
                ok = WriteFile(o, &f, 14, &n, NULL) && WriteFile(o, &b, 40, &n, NULL)
                     && WriteFile(o, bits, f.bfSize - 54, &n, NULL);
                CloseHandle(o);
            }
        }
        SelectObject(dst, old);
        DeleteObject(bmp);
    }
    DeleteDC(dst);
    ReleaseDC(g_win, src);
    out("  %s %ldx%ld%s\r\n", path, x, y, ok ? "" : " (błąd)");
    return ok;
}

/* ---------- pomiar ---------- */

/* Plik: "T76S", wersja, częstotliwość QPC, sekundy, potem dwa razy {QPC lo/hi, TSC lo/hi,
 * licznik klatek klienta, nagłówek i liczniki HAL-a (TRIDEV_STATS_BYTES)}. */
static int step_fps(DWORD seconds, const char *path)
{
    static BYTE snap[2][TRIDEV_STATS_BYTES];
    DWORD frames[2], hdr[4] = { 0x53363754u, 1, 0, 0 }, i, n;
    LONGLONG q[2];
    unsigned long long t[2];
    LONG sum = 0, lo = 0x7FFFFFFF, hi = 0;
    TRIDEV_RING *ring = bench_ring_ptr();
    HANDLE o;

    POINT cur;

    if (!known_client())
        return 0;
    if (GetCursorPos(&cur))
        out("  kursor myszy: %ld,%ld\r\n", cur.x, cur.y);
    out("  FPS co 1 s:");
    q[0] = now();
    t[0] = rdtsc();
    frames[0] = frames_now();
    if (ring)
        memcpy(snap[0], ring, TRIDEV_STATS_BYTES);
    for (i = 0; i < seconds; i++) {
        LONG v;
        Sleep(1000);
        v = fps_now();
        out_fixed(" ", v);
        sum += v;
        if (v < lo)
            lo = v;
        if (v > hi)
            hi = v;
    }
    if (ring)
        memcpy(snap[1], ring, TRIDEV_STATS_BYTES);
    q[1] = now();
    t[1] = rdtsc();
    frames[1] = frames_now();
    out("\r\n");
    if (seconds) {
        out_fixed("  średnio ", sum / (LONG)seconds);
        out_fixed(", min ", lo);
        out_fixed(", maks ", hi);
        out(" (licznik klienta, okno >= 1 s)\r\n");
    }
    hdr[2] = bench_qpf();
    hdr[3] = seconds;
    o = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (o == INVALID_HANDLE_VALUE)
        return 0;
    WriteFile(o, hdr, sizeof hdr, &n, NULL);
    for (i = 0; i < 2; i++) {
        WriteFile(o, &q[i], 8, &n, NULL);
        WriteFile(o, &t[i], 8, &n, NULL);
        WriteFile(o, &frames[i], 4, &n, NULL);
        WriteFile(o, snap[i], TRIDEV_STATS_BYTES, &n, NULL);
    }
    CloseHandle(o);
    out("  liczniki HAL-a: %s%s\r\n", path, ring ? "" : " (brak pierścienia)");
    return 1;
}

static int step_close(void)
{
    DWORD t0 = GetTickCount();

    if (!attach()) {
        out("  klient nie działa\r\n");
        return 1;
    }
    PostMessageA(g_win, WM_CLOSE, 0, 0);
    Sleep(1500);
    if (FindWindowA("TibiaClient", NULL)) {
        /* W grze klient pyta (okno Warning na środku): Exit, Logout, Cancel. Exit zamyka
         * program bez wylogowania postaci (serwer wyloguje ją sam). */
        LONG w, h;
        if (client_size(&w, &h)) {
            click(w / 2 + 118, h / 2 + 46);
            out("  kliknięte Exit w oknie Warning\r\n");
        }
    }
    while (FindWindowA("TibiaClient", NULL)) {
        if (GetTickCount() - t0 > 15000) {
            out("  klient nadal działa po 15 s\r\n");
            return 0;
        }
        Sleep(250);
    }
    out("  klient zamknięty po %lu ms\r\n", GetTickCount() - t0);
    return 1;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *s;
    int ok = 1;

    if (!res || bench_open(res))
        ExitProcess(2);
    while (ok && (s = next_arg(&p))) {
        char *a = NULL, *b = NULL;
        out("%s", s);
        if (!lstrcmpiA(s, "ip") || !lstrcmpiA(s, "type") || !lstrcmpiA(s, "key")
            || !lstrcmpiA(s, "wait") || !lstrcmpiA(s, "shot")) {
            a = next_arg(&p);
            out(" %s", a ? a : "?");
        } else if (!lstrcmpiA(s, "login") || !lstrcmpiA(s, "click") || !lstrcmpiA(s, "fps")
                   || !lstrcmpiA(s, "mouse")) {
            a = next_arg(&p);
            b = next_arg(&p);
            out(" %s %s", a ? a : "?", !lstrcmpiA(s, "login") ? "***" : b ? b : "?");
        }
        out(" (t=%lu ms)\r\n", GetTickCount());
        if (!lstrcmpiA(s, "server"))
            ok = step_server();
        else if (!lstrcmpiA(s, "client"))
            ok = step_client();
        else if (!lstrcmpiA(s, "ip"))
            ok = a && step_ip(a);
        else if (!lstrcmpiA(s, "login"))
            ok = a && b && step_login(a, b);
        else if (!lstrcmpiA(s, "click"))
            ok = a && b && attach() && (click((LONG)num(a), (LONG)num(b)), 1);
        else if (!lstrcmpiA(s, "mouse"))
            ok = a && b && SetCursorPos((int)num(a), (int)num(b));
        else if (!lstrcmpiA(s, "type"))
            ok = a && attach() && type_text(a);
        else if (!lstrcmpiA(s, "key"))
            ok = a && key_by_name(a);
        else if (!lstrcmpiA(s, "wait"))
            ok = a && (Sleep(num(a)), 1);
        else if (!lstrcmpiA(s, "shot"))
            ok = a && step_shot(a);
        else if (!lstrcmpiA(s, "fps"))
            ok = a && b && step_fps(num(a), b);
        else if (!lstrcmpiA(s, "close"))
            ok = step_close();
        else if (!lstrcmpiA(s, "stopserver"))
            ok = step_stopserver();
        else {
            out("  nieznany krok\r\n");
            bench_close();
            ExitProcess(2);
        }
        if (!ok)
            out("  NIEUDANY\r\n");
    }
    bench_close();
    ExitProcess(ok ? 0 : 1);
}
