/*
 * Czy glide2x.dll z katalogu programu pokaże się grze (docs-pl/43, sekcja 3). Dwa programy z jednego
 * pliku: GLRULE.EXE ładuje bibliotekę w trakcie pracy, GLRULES.EXE (-DON_IMPORT) importuje ją na stałe.
 * Kod wyjścia: 1 widoczna, 0 ukryta (błąd 1114), 99 inny błąd.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef ON_IMPORT             /* eksport ma w nazwie podkreślnik, linker dodaje swój */
void __stdcall grGlideGetVersion(char v[80]) __asm__("__grGlideGetVersion@4");
#endif

void WinMainCRTStartup(void)
{
    char v[80];
#ifdef ON_IMPORT
    grGlideGetVersion(v);
    ExitProcess(v[0] ? 1 : 99);
#else
    void (WINAPI *ver)(char *) = NULL;
    HMODULE m = LoadLibraryA("GLIDE2X.DLL");

    if (!m)
        ExitProcess(GetLastError() == ERROR_DLL_INIT_FAILED ? 0 : 99);
    *(FARPROC *)&ver = GetProcAddress(m, "_grGlideGetVersion@4");
    v[0] = 0;
    if (ver)
        ver(v);
    FreeLibrary(m);
    ExitProcess(v[0] ? 1 : 99);
#endif
}
