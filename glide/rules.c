/*
 * Komu pokazać Glide (docs-pl/43, sekcja 3). Gra, która ma też Direct3D albo OpenGL, ma ich używać,
 * więc biblioteka odmawia ładowania, jak na komputerze bez karty 3dfx.
 *
 * GLIDE.INI:
 *   [glide] rules=0      Glide widoczne dla wszystkich programów
 *   [games] gra.exe=1    1 widoczne, 0 ukryte; kluczem jest nazwa programu albo pełna ścieżka
 *   Program z „3dfx”, „glide” albo „voodoo” w nazwie widzi Glide zawsze.
 *   [auto]  ścieżka=0 …  wynik przeszukania plików gry, zapisany raz; usunięcie wiersza powtarza je
 */
#include "g2.h"
#include "apiscan.h"

#define SCAN_FILE_MAX (32u << 20)
#define SCAN_ALL_MAX  (96u << 20)
#define SCAN_BLOCK    65536u

static struct {
    BYTE *buf;
    DWORD total;
    int api;
    char where[MAX_PATH];
} sc;

static void scan_file(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD keep = 0, done = 0, n;

    if (f == INVALID_HANDLE_VALUE)
        return;
    while (done < SCAN_FILE_MAX && sc.total < SCAN_ALL_MAX
           && ReadFile(f, sc.buf + keep, SCAN_BLOCK, &n, NULL) && n) {
        done += n;
        sc.total += n;
        n += keep;
        if ((sc.api = api_scan(sc.buf, n)) != API_NONE) {
            lstrcpynA(sc.where, path, sizeof sc.where);
            break;
        }
        keep = n < SCAN_OVERLAP ? n : SCAN_OVERLAP;
        MoveMemory(sc.buf, sc.buf + n - keep, keep);
    }
    CloseHandle(f);
}

/* Programy i biblioteki w katalogu gry oraz w jego podkatalogach (renderery bywają o poziom niżej). */
static void scan_dir(const char *dir, int depth)
{
    WIN32_FIND_DATAA fd;
    char p[MAX_PATH * 2], low[MAX_PATH];
    HANDLE h;
    int n, sub;

    for (sub = 0; sub <= (depth > 0) && !sc.api; sub++) {       /* najpierw pliki, potem podkatalogi */
        if (lstrlenA(dir) + 4 > MAX_PATH)
            return;
        wsprintfA(p, "%s\\*.*", dir);
        if ((h = FindFirstFileA(p, &fd)) == INVALID_HANDLE_VALUE)
            return;
        do {
            int isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            lstrcpynA(low, fd.cFileName, sizeof low);
            CharLowerA(low);
            n = lstrlenA(low);
            if (isdir != sub || low[0] == '.' || api_scan_skip(low) || lstrlenA(dir) + n + 2 > MAX_PATH)
                continue;
            wsprintfA(p, "%s\\%s", dir, fd.cFileName);
            if (isdir)
                scan_dir(p, depth - 1);
            else if (n > 4 && (!lstrcmpA(low + n - 4, ".exe") || !lstrcmpA(low + n - 4, ".dll")))
                scan_file(p);
        } while (!sc.api && FindNextFileA(h, &fd));
        FindClose(h);
    }
}

/* Osobny program dla kart 3dfx (Carma2_3Dfx.exe obok Carma2_D3D.exe): silnik wybrano, uruchamiając go,
 * a innego w środku nie ma. */
static int named_for_glide(const char *name)
{
    static const char *const w[] = { "3dfx", "glide", "voodoo" };
    char low[MAX_PATH];
    int i, k, n;

    lstrcpynA(low, name, sizeof low);
    CharLowerA(low);
    for (i = 0; i < 3; i++)
        for (n = lstrlenA(w[i]), k = 0; k + n <= lstrlenA(low); k++)
            if (!memcmp(low + k, w[i], n))
                return 1;
    return 0;
}

/* fixed: gra importuje bibliotekę na stałe, więc bez niej w ogóle się nie uruchomi. */
int g2_visible(int fixed)
{
    char exe[MAX_PATH], dir[MAX_PATH], v[MAX_PATH + 16];
    char *name;
    DWORD t;
    int r;

    if (!GetPrivateProfileIntA("glide", "rules", 1, G2_INI))
        return 1;
    if (!GetModuleFileNameA(NULL, exe, sizeof exe))
        return 1;
    lstrcpyA(dir, exe);
    for (name = dir + lstrlenA(dir); name > dir && name[-1] != '\\'; name--)
        ;
    r = GetPrivateProfileIntA("games", exe, -1, G2_INI);
    if (r < 0)
        r = GetPrivateProfileIntA("games", name, -1, G2_INI);
    if (r >= 0) {
        tgl_log("rules: %s: %s według [games]", exe, r ? "widoczne" : "ukryte");
        return r != 0;
    }
    if (fixed) {
        tgl_log("rules: %s: widoczne, import na stałe", exe);
        return 1;
    }
    if (named_for_glide(name)) {
        tgl_log("rules: %s: widoczne, osobny program dla 3dfx", exe);
        return 1;
    }
    r = GetPrivateProfileIntA("auto", exe, -1, G2_INI);
    if (r >= 0) {
        tgl_log("rules: %s: %s według [auto]", exe, r ? "widoczne" : "ukryte");
        return r != 0;
    }
    sc.buf = VirtualAlloc(NULL, SCAN_BLOCK + SCAN_OVERLAP, MEM_COMMIT, PAGE_READWRITE);
    if (!sc.buf || name == dir)
        return 1;
    name[-1] = 0;
    t = GetTickCount();
    scan_dir(dir, 1);
    VirtualFree(sc.buf, 0, MEM_RELEASE);
    r = sc.api == API_NONE;
    if (r)
        lstrcpyA(v, "1 tylko Glide");
    else
        wsprintfA(v, "0 %s: %s", sc.api == API_D3D ? "Direct3D" : "OpenGL", sc.where);
    WritePrivateProfileStringA("auto", exe, v, G2_INI);
    tgl_log("rules: %s: %s, przeszukane %lu KB w %lu ms", exe, v, sc.total >> 10, GetTickCount() - t);
    return r;
}
