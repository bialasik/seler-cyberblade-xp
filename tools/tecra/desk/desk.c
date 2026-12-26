/*
 * DESK.EXE: oczy i ręce na Tecrze (docs-pl/05). Mówi, jakie okna są otwarte i co w nich napisano, robi zrzut
 * widocznego obrazu, klika i pisze. Uruchamia go na chwilę tools/tecra/desk.py. Program, który uruchomił
 * albo ogląda, działa dalej; zamykają go tylko kroki close i kill.
 *
 * Kroki z C:\TRIDTEST\DESK.CMD, po jednym w wierszu, opis w C:\TRIDTEST\DESK.LOG:
 *   start=KATALOG|PROGRAM arg ...  uruchamia program i na niego nie czeka
 *   wait=S          najwyżej S sekund, aż okna albo tryb ekranu będą inne niż przy ostatnim „look” (także
 *                   z poprzedniego wywołania) i przestaną się zmieniać
 *   still=S,N       najwyżej S sekund, aż obraz nie zmieni się przez N sekund (tylko tryb new HAL-a)
 *   look            okna i ich treść
 *   shot            obraz do C:\TRIDTEST\DESK.IMG
 *   only=PROGRAM.EXE               dalej mysz i klawiatura tylko, gdy na wierzchu jest okno tego programu
 *                   (czeka na to 4 s), inaczej krok się nie udaje i nic nie trafia do obcego okna
 *   click=NAPIS     przycisk o tym napisie (bez &), najpierw w oknie na wierzchu
 *   at=X,Y  dbl=X,Y  right=X,Y     kliknięcie w punkt ekranu
 *   move=X,Y  rel=DX,DY            kursor w punkt, ruch względny
 *   type=TEKST      pisze na klawiaturze
 *   key=VK,MS       klawisz o kodzie wirtualnym VK, przytrzymany MS milisekund (domyślnie 80)
 *   down=VK  up=VK
 *   mods=PROGRAM.EXE               biblioteki wczytane przez program
 *   close=PROGRAM.EXE  kill=PROGRAM.EXE     prośba o zamknięcie, koniec procesu
 *   ps              lista procesów
 *   pause=MS
 * Kod wyjścia: 0, albo numer pierwszego kroku, który się nie udał (dalsze poza look i shot są pomijane).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include "../../../hal/tridicd.h"

#define DIR "C:\\TRIDTEST\\"
#define SEEN DIR "DESK.ST"

static HANDLE lg;
static DWORD t0;

static void say(const char *f, ...)
{
    char b[1100];
    va_list a;
    DWORD n;

    va_start(a, f);
    n = (DWORD)wvsprintfA(b, f, a);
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

/* ------------------------------------------------------------- procesy */

static struct { DWORD pid; char name[40]; } proc[96];
static int nproc;

static void procs(void)
{
    PROCESSENTRY32 e;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    BOOL ok;

    e.dwSize = sizeof e;
    for (nproc = 0, ok = Process32First(h, &e); ok && nproc < 96; ok = Process32Next(h, &e)) {
        const char *n = e.szExeFile, *p;
        for (p = n; *p; p++)
            if (*p == '\\')
                n = p + 1;
        proc[nproc].pid = e.th32ProcessID;
        lstrcpynA(proc[nproc++].name, n, 40);
    }
    CloseHandle(h);
}

static const char *owner(HWND w)
{
    DWORD pid = 0;
    int i;

    GetWindowThreadProcessId(w, &pid);
    for (i = 0; i < nproc; i++)
        if (proc[i].pid == pid)
            return proc[i].name;
    return "?";
}

/* --------------------------------------------------------------- okna */

static DWORD hash;                      /* stan okien: tytuły, treść, przyciski, tryb ekranu */
static int print, lines;

static void mix(const void *p, int n)
{
    const BYTE *b = p;

    while (n-- > 0)
        hash = (hash ^ *b++) * 16777619u;
}

static int text(HWND w, char *t, int n)
{
    DWORD got = 0;
    char *p;

    *t = 0;
    if (!SendMessageTimeoutA(w, WM_GETTEXT, (WPARAM)n, (LPARAM)t, SMTO_ABORTIFHUNG, 300, &got))
        return -1;
    t[n - 1] = 0;
    for (p = t; *p; p++)
        if ((BYTE)*p < ' ')
            *p = ' ';
    return (int)(p - t);
}

static BOOL CALLBACK child(HWND w, LPARAM l)
{
    char t[700], c[40] = "", *kind = "";
    DWORD chk = 0, on = IsWindowEnabled(w);
    int n, list = 0;

    (void)l;
    if (!IsWindowVisible(w))
        return TRUE;
    GetClassNameA(w, c, sizeof c);
    n = text(w, t, sizeof t);
    if (!lstrcmpiA(c, "Button")) {
        LONG s = GetWindowLongA(w, GWL_STYLE) & 15;
        kind = s == BS_GROUPBOX ? "grupa" : s < 2 || s == BS_OWNERDRAW ? "przycisk" : "pole";
        if (s >= 2 && s != BS_GROUPBOX && s != BS_OWNERDRAW)
            SendMessageTimeoutA(w, BM_GETCHECK, 0, 0, SMTO_ABORTIFHUNG, 300, &chk);
    } else if (!lstrcmpiA(c, "ListBox") || !lstrcmpiA(c, "ComboBox")) {
        int lb = !lstrcmpiA(c, "ListBox");
        DWORD cur = (DWORD)-1, cnt = 0, len = 0;
        SendMessageTimeoutA(w, lb ? LB_GETCURSEL : CB_GETCURSEL, 0, 0, SMTO_ABORTIFHUNG, 300, &cur);
        SendMessageTimeoutA(w, lb ? LB_GETCOUNT : CB_GETCOUNT, 0, 0, SMTO_ABORTIFHUNG, 300, &cnt);
        if ((LONG)cur >= 0 && SendMessageTimeoutA(w, lb ? LB_GETTEXTLEN : CB_GETLBTEXTLEN, cur, 0,
                                                  SMTO_ABORTIFHUNG, 300, &len) && len < sizeof t)
            SendMessageTimeoutA(w, lb ? LB_GETTEXT : CB_GETLBTEXT, cur, (LPARAM)t, SMTO_ABORTIFHUNG, 300, &len);
        kind = "lista";
        n = lstrlenA(t);
        list = (int)cnt;
        mix(&cur, 4);
    }
    mix(t, n);
    mix(&on, 4);
    mix(&chk, 4);
    if (print && n > 0 && lines++ < 60) {
        RECT r;
        GetWindowRect(w, &r);
        say("      %s%s\"%s\"%s%s  [%ld,%ld]", *kind ? kind : "", *kind ? " " : "", t, on ? "" : " (nieczynny)",
            chk == 1 ? " (zaznaczone)" : "", (r.left + r.right) / 2, (r.top + r.bottom) / 2);
        if (list)
            say("        pozycji: %d", list);
    }
    return TRUE;
}

static BOOL CALLBACK top(HWND w, LPARAM l)
{
    char t[260], c[60] = "";
    const char *o;
    RECT r;
    int n, icon = IsIconic(w);

    (void)l;
    if (!IsWindowVisible(w) || !GetWindowRect(w, &r) || r.right <= r.left || r.bottom <= r.top)
        return TRUE;
    GetClassNameA(w, c, sizeof c);
    if (!lstrcmpiA(c, "Progman") || !lstrcmpiA(c, "Shell_TrayWnd") || !lstrcmpiA(c, "tooltips_class32"))
        return TRUE;
    o = owner(w);
    if (!lstrcmpiA(o, "TAGENT.EXE"))
        return TRUE;
    n = text(w, t, sizeof t);
    mix(&w, 4);
    mix(t, n);
    mix(&icon, 4);
    if (print)
        say("  %s \"%s\" (%s, %s) %ld,%ld %ldx%ld%s%s", w == GetForegroundWindow() ? "*" : "-", t, o, c, r.left, r.top,
            r.right - r.left, r.bottom - r.top, icon ? ", zwinięte" : "", n < 0 ? ", NIE ODPOWIADA" : "");
    lines = 0;
    if (n >= 0 && !icon)
        EnumChildWindows(w, child, 0);
    return TRUE;
}

static int depth(void)
{
    HDC d = GetDC(NULL);
    int b = GetDeviceCaps(d, BITSPIXEL) * GetDeviceCaps(d, PLANES);

    ReleaseDC(NULL, d);
    return b;
}

static DWORD scan(int show)
{
    int m[3];

    m[0] = GetSystemMetrics(SM_CXSCREEN);
    m[1] = GetSystemMetrics(SM_CYSCREEN);
    m[2] = depth();
    procs();
    print = show;
    hash = 2166136261u;
    mix(m, sizeof m);
    if (show) {
        POINT p;
        GetCursorPos(&p);
        say("ekran %dx%dx%d, kursor %ld,%ld", m[0], m[1], m[2], p.x, p.y);
    }
    EnumWindows(top, 0);
    return hash;
}

static DWORD seen(DWORD v, int put)
{
    HANDLE f = CreateFileA(SEEN, put ? GENERIC_WRITE : GENERIC_READ, 0, NULL, put ? CREATE_ALWAYS : OPEN_EXISTING, 0, NULL);
    DWORD n;

    if (f != INVALID_HANDLE_VALUE) {
        if (put)
            WriteFile(f, &v, 4, &n, NULL);
        else
            ReadFile(f, &v, 4, &n, NULL);
        CloseHandle(f);
    }
    return v;
}

static void wait_change(DWORD ms)
{
    DWORD first = seen(0, 0), last = scan(0), s = GetTickCount(), since = s, h;

    while (GetTickCount() - s < ms) {
        if (last != first && GetTickCount() - since >= 1200) {
            say("zmiana po %lu.%lu s", (since - s) / 1000, (since - s) / 100 % 10);
            return;
        }
        Sleep(250);
        if ((h = scan(0)) != last) {
            last = h;
            since = GetTickCount();
        }
    }
    say(last != first ? "okna nadal się zmieniają" : "okna bez zmian przez %lu s", ms / 1000);
}

/* --------------------------------------------------------------- obraz */

static struct { const TRIDICD *h; int w, y, bpp; } scr;

/* Glide i DirectDraw pokazują bufor od adresu z 0x216C, a GDI zawsze czyta pulpit od adresu 0. */
static DWORD visible(void)
{
    if (!scr.h) {
        HANDLE m = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME);
        scr.h = m ? MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0) : NULL;
    }
    scr.w = GetSystemMetrics(SM_CXSCREEN);
    scr.y = GetSystemMetrics(SM_CYSCREEN);
    scr.bpp = depth();
    if (!scr.h || scr.h->magic != TRIDICD_MAGIC || !scr.h->mmio || !scr.h->fb)
        return 0;
    return *(volatile DWORD *)(scr.h->mmio + 0x216C) & 0x01FFFFFCu;
}

/* Siatka 32x24 punktów prosto z pamięci karty. */
static DWORD grid(void)
{
    DWORD at = visible(), pitch = (DWORD)(scr.w * (scr.bpp + 7) / 8), i, k;

    if (!scr.h || !scr.h->fb)
        return 0;
    hash = 2166136261u;
    for (k = 0; k < 24; k++)
        for (i = 0; i < 32; i++) {
            DWORD o = at + ((k * 2 + 1) * (DWORD)scr.y / 48) * pitch + ((i * 2 + 1) * pitch / 64 & ~3u), v;
            if (o + 4 > scr.h->fb_size)
                continue;
            v = *(volatile DWORD *)(scr.h->fb + o);
            mix(&v, 4);
        }
    return hash;
}

static void still(DWORD ms, DWORD quiet)
{
    DWORD s = GetTickCount(), since = s, last = grid(), h;

    if (!scr.h || !scr.h->fb) {
        say("bez podglądu obrazu: still działa tylko w trybie new HAL-a");
        return;
    }
    while (GetTickCount() - s < ms) {
        if (GetTickCount() - since >= quiet) {
            say("obraz stoi od %lu.%lu s", (since - s) / 1000, (since - s) / 100 % 10);
            return;
        }
        Sleep(200);
        if ((h = grid()) != last) {
            last = h;
            since = GetTickCount();
        }
    }
    say("obraz nadal się zmienia");
}

/* DESK.IMG: "DSK1", szerokość, wysokość (WORD), piksele RGB565 jako grupy: WORD n, przy bicie 15
 * jeden piksel powtórzony n razy, inaczej n pikseli. */
static int shot(void)
{
    DWORD at = visible(), n, i, o = 4, total = (DWORD)(scr.w * scr.y);
    WORD *px = NULL, *z = VirtualAlloc(NULL, total * 2 + total / 64 + 4096, MEM_COMMIT, PAGE_READWRITE);
    HDC src = GetDC(NULL), dst = CreateCompatibleDC(src);
    struct { BITMAPINFOHEADER h; DWORD mask[3]; } b;
    HBITMAP bmp;
    HANDLE f;

    ZeroMemory(&b, sizeof b);
    b.h.biSize = sizeof b.h;
    b.h.biWidth = scr.w;
    b.h.biHeight = -scr.y;
    b.h.biPlanes = 1;
    b.h.biBitCount = 16;
    b.h.biCompression = BI_BITFIELDS;
    b.mask[0] = 0xF800, b.mask[1] = 0x07E0, b.mask[2] = 0x001F;
    bmp = CreateDIBSection(src, (BITMAPINFO *)&b, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    if (!bmp || !z)
        return 0;
    if (scr.h && scr.h->fb) {
        LARGE_INTEGER a, c, q;

        /* Nasz wątek przed wszystkimi, więc gra nie zamieni buforów w połowie odczytu. Czekanie: aż wejdzie w życie zamiana,
         * którą gra już zleciła. Dopiero potem wiadomo, który bufor jest na ekranie; 0 to zwykły ekran, czyta go GDI. */
        SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        QueryPerformanceFrequency(&q);
        QueryPerformanceCounter(&a);
        do
            QueryPerformanceCounter(&c);
        while (c.QuadPart - a.QuadPart < q.QuadPart / 15);
        at = visible();
    }
    if (at && scr.bpp == 16 && at + total * 2 <= scr.h->fb_size) {
        const volatile DWORD *s = (const volatile DWORD *)(scr.h->fb + at);
        for (i = 0; i < total / 2; i++)
            ((DWORD *)px)[i] = s[i];
        say("zrzut bufora %06lx", at);
    } else {
        HGDIOBJ old = SelectObject(dst, bmp);
        BitBlt(dst, 0, 0, scr.w, scr.y, src, 0, 0, SRCCOPY);
        GdiFlush();
        SelectObject(dst, old);
        /* Przy kontekście D3D adres pokazywanego bufora idzie do ukrytego 0x2F10, a 0x216C ma zgaszony bit 26. */
        if (scr.h && scr.h->mmio && !(*(volatile DWORD *)(scr.h->mmio + 0x216C) & 0x04000000u))
            say("zrzut pierwszego bufora: gra Direct3D może w nim właśnie rysować");
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
    z[0] = 'D' | 'S' << 8, z[1] = 'K' | '1' << 8, z[2] = (WORD)scr.w, z[3] = (WORD)scr.y;
    for (i = 0; i < total; ) {
        for (n = 1; i + n < total && px[i + n] == px[i] && n < 0x7FFF; n++)
            ;
        if (n > 2) {
            z[o++] = (WORD)(n | 0x8000);
            z[o++] = px[i];
        } else {
            for (n = 1; i + n < total && n < 0x7FFF
                 && !(i + n + 2 < total && px[i + n] == px[i + n + 1] && px[i + n] == px[i + n + 2]); n++)
                ;
            z[o++] = (WORD)n;
            CopyMemory(z + o, px + i, n * 2);
            o += n;
        }
        i += n;
    }
    f = CreateFileA(DIR "DESK.IMG", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    i = f != INVALID_HANDLE_VALUE && WriteFile(f, z, o * 2, &n, NULL);
    CloseHandle(f);
    DeleteObject(bmp);
    DeleteDC(dst);
    ReleaseDC(NULL, src);
    VirtualFree(z, 0, MEM_RELEASE);
    return (int)i;
}

/* ------------------------------------------------------ mysz i klawisze */

/* Klawisz przez KEYINJ.VXD (glide/tests/keyinj.s), bo keybd_event nie dociera do DirectInput. */
static void press(BYTE vk, int up)
{
    static HANDLE vxd;
    BYTE sc = (BYTE)MapVirtualKeyA(vk, 0), b[2];
    int ext = (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE;
    DWORD n;

    if (!vxd)
        vxd = CreateFileA("\\\\.\\" DIR "KEYINJ.VXD", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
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
    Sleep(40);
}

static void type(const char *t)
{
    for (; *t; t++) {
        SHORT k = VkKeyScanA(*t);

        if (k == -1) {
            say("  nie umiem wpisać znaku %02x", (BYTE)*t);
            continue;
        }
        if (k & 0x100) press(VK_SHIFT, 0);
        if (k & 0x200) press(VK_CONTROL, 0);
        if (k & 0x400) press(VK_MENU, 0);
        key((BYTE)k, 40);
        if (k & 0x400) press(VK_MENU, 1);
        if (k & 0x200) press(VK_CONTROL, 1);
        if (k & 0x100) press(VK_SHIFT, 1);
    }
}

static void mouse(LONG x, LONG y, DWORD btn, int times)
{
    SetCursorPos(x, y);
    mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
    mouse_event(MOUSEEVENTF_MOVE, (DWORD)-1, 0, 0, 0);
    for (Sleep(200); times > 0; times--) {
        mouse_event(btn, 0, 0, 0, 0);
        Sleep(100);
        mouse_event(btn << 1, 0, 0, 0, 0);
        Sleep(80);
    }
}

static char only[40];                   /* program, który ma dostać mysz i klawisze */

static int mine(void)
{
    DWORD s = GetTickCount();
    const char *o;

    if (!*only)
        return 1;
    do {
        procs();
        o = GetForegroundWindow() ? owner(GetForegroundWindow()) : "nic";
        if (!lstrcmpiA(o, only))
            return 1;
        Sleep(200);
    } while (GetTickCount() - s < 4000);
    say("  na wierzchu jest %s, nie %s", o, only);
    return 0;
}

static struct { const char *want; int exact; HWND hit; } find;

static BOOL CALLBACK find_button(HWND w, LPARAM l)
{
    char t[260], *a, *b;
    int n = lstrlenA(find.want);

    (void)l;
    if (!IsWindowVisible(w) || text(w, t, sizeof t) <= 0)
        return TRUE;
    for (a = b = t; *a; a++)
        if (*a != '&')
            *b++ = *a;
    *b = 0;
    if (find.exact ? !lstrcmpiA(t, find.want) : 0)
        find.hit = w;
    for (a = t; !find.exact && !find.hit && lstrlenA(a) >= n; a++)
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, a, n, find.want, n) == 2)
            find.hit = w;
    if (find.hit) {
        GetClassNameA(w, t, 40);
        if (!find.exact && lstrcmpiA(t, "Button"))
            find.hit = NULL;                    /* fragment napisu tylko w przyciskach */
    }
    return !find.hit;
}

static BOOL CALLBACK find_top(HWND w, LPARAM l)
{
    (void)l;
    if (IsWindowVisible(w))
        EnumChildWindows(w, find_button, 0);
    return !find.hit;
}

static int click(const char *t)
{
    HWND w;
    RECT r;
    POINT p;

    find.want = t;
    for (find.hit = NULL, find.exact = 1; ; find.exact = 0) {
        if (GetForegroundWindow())
            EnumChildWindows(GetForegroundWindow(), find_button, 0);
        if (!find.hit)
            EnumWindows(find_top, 0);
        if (find.hit || !find.exact)
            break;
    }
    if ((w = find.hit) == NULL)
        return 0;
    if (!IsWindowEnabled(w)) {
        say("  przycisk jest nieczynny");
        return 0;
    }
    GetWindowRect(w, &r);
    p.x = (r.left + r.right) / 2;
    p.y = (r.top + r.bottom) / 2;
    if (WindowFromPoint(p) == w)
        mouse(p.x, p.y, MOUSEEVENTF_LEFTDOWN, 1);
    else {                                      /* zasłonięty albo poza ekranem */
        SetForegroundWindow(GetParent(w));
        PostMessageA(w, BM_CLICK, 0, 0);
    }
    say("  kliknięte w %ld,%ld", p.x, p.y);
    return 1;
}

/* ------------------------------------------------------------ programy */

static int start(char *v)
{
    char cmd[600], *exe = v, *s;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    while (*exe && *exe != '|')
        exe++;
    if (!*exe)
        return 0;
    *exe++ = 0;
    wsprintfA(cmd, "%s\\%s", v, exe);
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, v, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 1;
    }
    for (s = exe; *s && *s != ' '; s++)         /* .BAT, .LNK i dokumenty */
        ;
    if (*s)
        *s++ = 0;
    return (DWORD)ShellExecuteA(NULL, NULL, exe, s, v, SW_SHOWNORMAL) > 32;
}

static BOOL CALLBACK close_wnd(HWND w, LPARAM pid)
{
    DWORD p = 0;

    GetWindowThreadProcessId(w, &p);
    if (p == (DWORD)pid && IsWindowVisible(w))
        PostMessageA(w, WM_CLOSE, 0, 0);
    return TRUE;
}

static int modules(DWORD pid)
{
    MODULEENTRY32 m;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    BOOL ok;

    m.dwSize = sizeof m;
    for (ok = Module32First(h, &m); ok; ok = Module32Next(h, &m))
        if ((DWORD)m.modBaseAddr < 0x80000000u)
            say("  %08lx %s", (DWORD)m.modBaseAddr, m.szExePath);
    CloseHandle(h);
    return 1;
}

/* what: 0 zamknij okna, 1 zakończ proces, 2 biblioteki */
static int each(const char *name, int what)
{
    int i, hit = 0;

    procs();
    for (i = 0; i < nproc; i++)
        if (!lstrcmpiA(proc[i].name, name)) {
            hit++;
            if (what == 2)
                modules(proc[i].pid);
            else if (!what)
                EnumWindows(close_wnd, (LPARAM)proc[i].pid);
            else {
                HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, proc[i].pid);
                if (!h || !TerminateProcess(h, 1))
                    hit--;
                CloseHandle(h);
            }
        }
    return hit;
}

static int step(char *k, char *v)
{
    char *p = v;
    LONG a = 0, b = 0;
    int i;

    if ((*v >= '0' && *v <= '9') || *v == '-')
        a = num(&p), b = num(&p);
#define IS(s) (!lstrcmpiA(k, s))
    if (IS("start")) return start(v);
    if (IS("wait"))  return wait_change((DWORD)a * 1000), 1;
    if (IS("still")) return still((DWORD)a * 1000, b ? (DWORD)b * 1000 : 3000), 1;
    if (IS("look"))  return seen(scan(1), 1), 1;
    if (IS("shot"))  return shot();
    if (IS("only"))  return lstrcpynA(only, v, sizeof only), mine();
    if ((IS("at") || IS("dbl") || IS("right") || IS("rel") || IS("type") || IS("key") || IS("down")) && !mine())
        return 0;
    if (IS("click")) return click(v);
    if (IS("at"))    return mouse(a, b, MOUSEEVENTF_LEFTDOWN, 1), 1;
    if (IS("dbl"))   return mouse(a, b, MOUSEEVENTF_LEFTDOWN, 2), 1;
    if (IS("right")) return mouse(a, b, MOUSEEVENTF_RIGHTDOWN, 1), 1;
    if (IS("move"))  return mouse(a, b, 0, 0), 1;
    if (IS("rel"))   return mouse_event(MOUSEEVENTF_MOVE, (DWORD)a, (DWORD)b, 0, 0), 1;
    if (IS("type"))  return type(v), 1;
    if (IS("key"))   return key((BYTE)a, b ? (DWORD)b : 80), 1;
    if (IS("down"))  return press((BYTE)a, 0), 1;
    if (IS("up"))    return press((BYTE)a, 1), 1;
    if (IS("mods"))  return each(v, 2);
    if (IS("close")) return each(v, 0);
    if (IS("kill"))  return each(v, 1);
    if (IS("pause")) return Sleep((DWORD)a), 1;
    if (IS("ps")) {
        for (procs(), i = 0; i < nproc; i++)
            say("  %s", proc[i].name);
        return 1;
    }
    return 0;
}

void WinMainCRTStartup(void)
{
    static char cmd[8192];
    HANDLE f = CreateFileA(DIR "DESK.CMD", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    char *p = cmd, *k, *v;
    DWORD n = 0;
    int i = 0, bad = 0;

    t0 = GetTickCount();
    lg = CreateFileA(DIR "DESK.LOG", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    ReadFile(f, cmd, sizeof cmd - 1, &n, NULL);
    CloseHandle(f);
    for (cmd[n] = 0; *p; ) {
        for (k = p; *p && *p != '\r' && *p != '\n'; p++)
            ;
        while (*p == '\r' || *p == '\n')
            *p++ = 0;
        for (v = k; *v && *v != '='; v++)
            ;
        if (*v)
            *v++ = 0;
        i++;
        if (bad && lstrcmpiA(k, "look") && lstrcmpiA(k, "shot"))
            continue;
        if (lstrcmpiA(k, "look") && lstrcmpiA(k, "shot"))
            say("> %s%s%s", k, *v ? "=" : "", v);
        if (!step(k, v)) {
            say("  NIE UDAŁO SIĘ (błąd %lu)", GetLastError());
            if (!bad)
                bad = i;
        }
    }
    CloseHandle(lg);
    ExitProcess((UINT)bad);
}
