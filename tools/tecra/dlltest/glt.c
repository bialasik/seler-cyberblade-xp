/*
 * Próba ładowania bibliotek w Windows 98 (docs-pl/43, etap V0): odmowa w DllMain, różnica między
 * importem a LoadLibrary, klucz KnownDLLs. Jeden plik, trzy programy:
 *   -DDLL -DID=n   biblioteka z eksportem _grTst@0 (nazwy jak w glide2x.dll), zwraca n
 *   -DDYN          program z LoadLibrary (nazwa w wierszu poleceń); sprawdza też, pod jakimi nazwami
 *                  widać wczytany moduł, gdy KnownDLLs podaje inną nazwę pliku
 *   -DSTA          program z importem na stałe
 * Wszystko dopisuje wiersze do C:\TRIDTEST\GLT.LOG.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static void line(const char *f, ...)
{
    char b[700];
    va_list a;
    DWORD n, w;
    HANDLE h;

    va_start(a, f);
    n = (DWORD)wvsprintfA(b, f, a);
    va_end(a);
    h = CreateFileA("C:\\TRIDTEST\\GLT.LOG", GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, b, n, &w, NULL);
    CloseHandle(h);
}

#ifdef DLL
int WINAPI grTst(void) { return ID; }

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID res)
{
    char exe[MAX_PATH], me[MAX_PATH];
    BOOL hide;

    if (why != DLL_PROCESS_ATTACH)
        return TRUE;
    GetModuleFileNameA(NULL, exe, sizeof exe);
    GetModuleFileNameA(self, me, sizeof me);
    hide = GetFileAttributesA("C:\\TRIDTEST\\GLTHIDE") != 0xffffffffu && !res;
    line("  DllMain: id %d, plik %s, proces %s, reserved %08lx%s\r\n", ID, me, exe, (DWORD)res,
         hide ? ", odmowa" : "");
    return !hide;
}
#else
int WINAPI grTst(void);

/* Czy moduł m znajduje się pod nazwą n (GetModuleHandle) i czy ponowne ładowanie daje ten sam. */
static void known_as(HMODULE m, const char *n)
{
    char p[MAX_PATH] = "brak";
    HMODULE h = GetModuleHandleA(n), l = LoadLibraryA(n);

    if (l)
        GetModuleFileNameA(l, p, sizeof p);
    line("  %s: GetModuleHandle %s, LoadLibrary %s (%s)\r\n", n, !h ? "brak" : h == m ? "ten sam" : "INNY",
         !l ? "brak" : l == m ? "ten sam" : "INNY", p);
}

void WinMainCRTStartup(void)
{
#ifdef DYN
    char *c = GetCommandLineA(), *n = c + lstrlenA(c);
    HMODULE m;
    int (WINAPI *f)(void);

    while (n > c && n[-1] != ' ')
        n--;
    line("LoadLibrary(%s)\r\n", n);
    SetLastError(0);
    m = LoadLibraryA(n);
    if (!m) {
        line("  nie zaladowana, blad %lu\r\n", GetLastError());
        ExitProcess(1);
    }
    f = (int (WINAPI *)(void))GetProcAddress(m, "_grTst@0");
    line("  zaladowana, wynik %d\r\n", f ? f() : -1);
    known_as(m, n);
    known_as(m, "GLTST2X.DLL");
    known_as(m, "gltst2x");
    known_as(m, "GLTSTSYS.DLL");
    ExitProcess(0);
#else
    line("import na stale\r\n  wynik %d\r\n", grTst());
    known_as(GetModuleHandleA("GLTST2X.DLL"), "GLTST2X.DLL");
    known_as(GetModuleHandleA("GLTST2X.DLL"), "gltst2x");
    known_as(GetModuleHandleA("GLTST2X.DLL"), "GLTSTSYS.DLL");
    ExitProcess(0);
#endif
}
#endif
