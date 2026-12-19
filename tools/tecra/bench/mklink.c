/*
 * MKLINK.EXE nazwa program katalog [argumenty...]
 *
 * Tworzy na pulpicie skrót nazwa.lnk do programu (IShellLink, ikona z programu). W nazwie
 * znak '_' oznacza spację (next_arg nie obsługuje cudzysłowów). Argumenty to reszta wiersza
 * poleceń, przekazana bez zmian. Kod wyjścia: 0 skrót zapisany, 2 błąd argumentów, 3 brak
 * katalogu pulpitu, 4 błąd COM, 5 błąd zapisu.
 */
#define COBJMACROS
#include "bench.h"
#include <objbase.h>
#include <shlobj.h>

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *name, *exe, *dir, *s;
    char path[MAX_PATH + 64];
    WCHAR wpath[MAX_PATH + 64];
    LPITEMIDLIST pidl = NULL;
    IShellLinkA *sl = NULL;
    IPersistFile *pf = NULL;
    DWORD code = 5;

    name = next_arg(&p);
    exe = next_arg(&p);
    dir = next_arg(&p);
    while (*p == ' ')
        p++;
    if (!name || !exe || !dir)
        ExitProcess(2);
    for (s = name; *s; s++)
        if (*s == '_')
            *s = ' ';
    if (SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOPDIRECTORY, &pidl) != S_OK ||
        !SHGetPathFromIDListA(pidl, path))
        ExitProcess(3);
    lstrcatA(path, "\\");
    lstrcatA(path, name);
    lstrcatA(path, ".lnk");
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH + 64);

    if (FAILED(CoInitialize(NULL)))
        ExitProcess(4);
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IShellLinkA, (void **)&sl))) {
        CoUninitialize();
        ExitProcess(4);
    }
    IShellLinkA_SetPath(sl, exe);
    IShellLinkA_SetWorkingDirectory(sl, dir);
    if (*p)
        IShellLinkA_SetArguments(sl, p);
    IShellLinkA_SetIconLocation(sl, exe, 0);
    if (SUCCEEDED(IShellLinkA_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        if (SUCCEEDED(IPersistFile_Save(pf, wpath, TRUE)))
            code = 0;
        IPersistFile_Release(pf);
    }
    IShellLinkA_Release(sl);
    CoUninitialize();
    ExitProcess(code);
}
