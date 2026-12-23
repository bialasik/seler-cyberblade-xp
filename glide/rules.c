/*
 * Komu pokazać Glide (docs-pl/43, sekcja 3). Gra, która ma też Direct3D albo OpenGL, ma ich używać,
 * więc biblioteka odmawia ładowania, jak na komputerze bez karty 3dfx.
 *
 * GLIDE.INI (zakładka „Glide”, cfg/glidepg.c, zmienia to samo):
 *   [games] gra.exe=1    1 widoczne, 0 ukryte; kluczem jest pełna ścieżka albo sama nazwa programu
 *   [glide] rules=1      dla pozostałych: 1 według plików gry, 0 widoczne zawsze, 2 ukryte zawsze
 *   [auto]  ścieżka=0 …  wynik dla rules=1 i powód, zapisany raz; usunięcie wiersza powtarza szukanie
 * Według plików gry widzi Glide program, który importuje je na stałe, ma „3dfx”, „glide” albo „voodoo”
 * w nazwie albo nie ma obok siebie Direct3D ani OpenGL. Sam identyfikator Direct3D bez odwołania w kodzie
 * nie liczy się (apiscan.h).
 */
#include "g2.h"
#include "apiscan.h"

#define SCAN_FILE_MAX (32u << 20)
#define SCAN_ALL_MAX  (96u << 20)
#define SCAN_BLOCK    65536u
#define MAX_IID       16

static struct {
    BYTE *buf;
    DWORD total;
    int api;
    char where[MAX_PATH];
} sc;

/* Plik kawałkami. *ids >= 0: szukanie śladów, miejsca identyfikatorów trafiają do iid. *ids < 0: szukanie
 * odwołań do -*ids adresów z iid. */
static int scan_blocks(HANDLE f, unsigned *iid, int *ids)
{
    DWORD keep = 0, done = 0, n;
    int r = API_NONE;

    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    while (done < SCAN_FILE_MAX && sc.total < SCAN_ALL_MAX
           && ReadFile(f, sc.buf + keep, SCAN_BLOCK, &n, NULL) && n) {
        unsigned at = 0;

        done += n;
        sc.total += n;
        n += keep;
        if (*ids < 0)
            r = api_refs(sc.buf, n, iid, -*ids) ? API_D3D : API_NONE;
        else
            for (; (r = api_scan(sc.buf, n, &at)) == API_IID; at++)
                if (*ids < MAX_IID)
                    iid[(*ids)++] = done - n + at;
        if (r != API_NONE)
            break;
        keep = n < SCAN_OVERLAP ? n : SCAN_OVERLAP;
        MoveMemory(sc.buf, sc.buf + n - keep, keep);
    }
    return r;
}

static void scan_file(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    unsigned iid[MAX_IID];
    int ids = 0, k;
    DWORD n;

    if (f == INVALID_HANDLE_VALUE)
        return;
    sc.api = scan_blocks(f, iid, &ids);
    if (!sc.api && ids) {
        SetFilePointer(f, 0, NULL, FILE_BEGIN);
        n = 0;
        ReadFile(f, sc.buf, 4096, &n, NULL);
        for (k = 0; k < ids; k++)
            if (!(iid[k] = api_va(sc.buf, n, iid[k])))
                sc.api = API_D3D;               /* poza sekcjami albo nie PE: bez sprawdzania */
        ids = -ids;
        if (!sc.api)
            sc.api = scan_blocks(f, iid, &ids);
    }
    if (sc.api)
        lstrcpynA(sc.where, path, sizeof sc.where);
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

/* Wynik dla rules=1. fixed: gra importuje bibliotekę na stałe, więc bez niej się nie uruchomi. */
static int automatic(const char *exe, char *dir, const char *name, int fixed)
{
    char v[MAX_PATH + 16];
    DWORD t;
    int r = GetPrivateProfileIntA("auto", exe, -1, G2_INI);

    if (fixed || named_for_glide(name)) {
        if (r != 1)
            WritePrivateProfileStringA("auto", exe, fixed ? "1 needs Glide" : "1 3dfx version", G2_INI);
        tgl_log("rules: %s: %s", exe, fixed ? "import na stałe" : "osobny program dla 3dfx");
        return 1;
    }
    if (r >= 0) {
        tgl_log("rules: %s: wynik %d z [auto]", exe, r);
        return r != 0;
    }
    sc.buf = VirtualAlloc(NULL, SCAN_BLOCK + SCAN_OVERLAP, MEM_COMMIT, PAGE_READWRITE);
    if (!sc.buf || name == dir)
        return 1;
    dir[name - dir - 1] = 0;
    t = GetTickCount();
    scan_dir(dir, 1);
    VirtualFree(sc.buf, 0, MEM_RELEASE);
    if (sc.api == API_NONE)
        lstrcpyA(v, "1 Glide only");
    else
        wsprintfA(v, "0 %s: %s", sc.api == API_D3D ? "Direct3D" : "OpenGL", sc.where);
    WritePrivateProfileStringA("auto", exe, v, G2_INI);
    tgl_log("rules: %s: %s, przeszukane %lu KB w %lu ms", exe, v, sc.total >> 10, GetTickCount() - t);
    return sc.api == API_NONE;
}

int g2_visible(int fixed)
{
    char exe[MAX_PATH], dir[MAX_PATH];
    char *name;
    int r, mode = GetPrivateProfileIntA("glide", "rules", 1, G2_INI);

    if (!GetModuleFileNameA(NULL, exe, sizeof exe))
        return 1;
    lstrcpyA(dir, exe);
    for (name = dir + lstrlenA(dir); name > dir && name[-1] != '\\'; name--)
        ;
    r = GetPrivateProfileIntA("games", exe, -1, G2_INI);
    if (r < 0)
        r = GetPrivateProfileIntA("games", name, -1, G2_INI);
    if (r < 0) {
        r = automatic(exe, dir, name, fixed);
        if (mode != 1)
            r = mode == 0;
        tgl_log("rules: %s: %s, rules=%d", exe, r ? "widoczne" : "ukryte", mode);
    } else
        tgl_log("rules: %s: %s według [games]", exe, r ? "widoczne" : "ukryte");
    return r != 0;
}
