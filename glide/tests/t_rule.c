/*
 * Czy biblioteka Glide pokaże się grze (docs-pl/43, sekcja 3). Dwa programy z jednego pliku: GLRULE.EXE ładuje
 * bibliotekę w trakcie pracy (glide2x.dll albo nazwa z wiersza poleceń), GLRULES.EXE (-DON_IMPORT) importuje
 * glide2x.dll na stałe. Kod wyjścia: 1 widoczna, 0 ukryta (błąd 1114), 98 to nie nasza biblioteka, 99 inny błąd.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef ON_IMPORT             /* eksport ma w nazwie podkreślnik, linker dodaje swój */
void __stdcall grGlideGetVersion(char v[80]) __asm__("__grGlideGetVersion@4");
#endif

#ifndef ON_IMPORT
/* Czy wczytany moduł to nasza biblioteka: ma w danych nazwę swojego pliku ustawień. */
static int ours(HMODULE m)
{
    static const char mark[] = "TRIDTEST\\GLIDE.INI";
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)((const char *)m + ((const IMAGE_DOS_HEADER *)m)->e_lfanew);
    const char *p = (const char *)m + nt->OptionalHeader.SizeOfHeaders;
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    unsigned i, j, k;

    for (k = 0; k < nt->FileHeader.NumberOfSections; k++, s++) {
        if (s->Characteristics & IMAGE_SCN_CNT_UNINITIALIZED_DATA)
            continue;
        p = (const char *)m + s->VirtualAddress;
        for (i = 0; i + sizeof mark <= s->Misc.VirtualSize; i++) {
            for (j = 0; j < sizeof mark - 1 && p[i + j] == mark[j]; j++)
                ;
            if (j == sizeof mark - 1)
                return 1;
        }
    }
    return 0;
}
#endif

void WinMainCRTStartup(void)
{
    char v[80];
#ifdef ON_IMPORT
    grGlideGetVersion(v);
    ExitProcess(v[0] ? 1 : 99);
#else
    void (WINAPI *ver)(char *) = NULL;
    const char *a = GetCommandLineA();
    HMODULE m;

    while (*a && *a != ' ')                             /* katalogi testu nie mają spacji */
        a++;
    while (*a == ' ')
        a++;
    m = LoadLibraryA(*a ? a : "GLIDE2X.DLL");
    if (!m)
        ExitProcess(GetLastError() == ERROR_DLL_INIT_FAILED ? 0 : 99);
    if (!ours(m))
        ExitProcess(98);
    if ((*(FARPROC *)&ver = GetProcAddress(m, "_grGlideGetVersion@4")) != NULL) {
        v[0] = 0;
        ver(v);
    } else {                                            /* 3.x: napis z grGetString */
        const char *(WINAPI *str)(DWORD);

        *(FARPROC *)&str = GetProcAddress(m, "_grGetString@4");
        v[0] = str && str(0xA4) ? 1 : 0;                /* GR_VERSION */
    }
    FreeLibrary(m);
    ExitProcess(v[0] ? 1 : 99);
#endif
}
