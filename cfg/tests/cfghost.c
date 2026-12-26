/*
 * CFGHOST.EXE biblioteka
 *
 * Otwiera okno właściwości ze stronami z podanej TRIDCFG.DLL, bez instalowania jej w SYSTEM i w rejestrze.
 * Do prób nowej wersji zakładki; „Zastosuj” zapisuje do prawdziwych plików INI. Tytuł okna: CFGHOST.
 * Kod wyjścia: 0 = OK, inaczej numer kroku.
 */
#include "../../tools/tecra/bench/bench.h"
#include <objbase.h>
#include <commctrl.h>
#include <prsht.h>

static const GUID k_clsid = { 0xd5e78a86, 0x66b1, 0x4374, { 0x8e, 0x41, 0xe5, 0x18, 0x40, 0x92, 0xe0, 0x57 } };
static const GUID k_factory = { 1, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID k_sheet = { 0x000214e9, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };

typedef struct { void **v; } OBJ;
typedef HRESULT (WINAPI *GETCLASS)(REFCLSID, REFIID, void **);
typedef HRESULT (STDMETHODCALLTYPE *CREATE)(void *, IUnknown *, REFIID, void **);
typedef INT_PTR (WINAPI *SHEET)(const PROPSHEETHEADERA *);
typedef HRESULT (STDMETHODCALLTYPE *ADDPAGES)(void *, LPFNADDPROPSHEETPAGE, LPARAM);

static HPROPSHEETPAGE g_pages[8];

static BOOL CALLBACK add(HPROPSHEETPAGE p, LPARAM n)
{
    if (*(UINT *)n >= 8)
        return FALSE;
    g_pages[(*(UINT *)n)++] = p;
    return TRUE;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path = next_arg(&p);
    PROPSHEETHEADERA h;
    GETCLASS get;
    HMODULE dll;
    SHEET sheet;
    OBJ *f, *s;
    UINT n = 0;

    if (!path || !(dll = LoadLibraryA(path)))
        ExitProcess(1);
    if (!(get = (GETCLASS)(void *)GetProcAddress(dll, "DllGetClassObject")) || FAILED(get(&k_clsid, &k_factory, (void **)&f)))
        ExitProcess(2);
    if (FAILED(((CREATE)f->v[3])(f, NULL, &k_sheet, (void **)&s)) || FAILED(((ADDPAGES)s->v[3])(s, add, (LPARAM)&n)) || !n)
        ExitProcess(3);
    sheet = (SHEET)(void *)GetProcAddress(GetModuleHandleA("COMCTL32.DLL"), "PropertySheetA");      /* wczytała ją zakładka */
    if (!sheet)
        ExitProcess(4);
    ZeroMemory(&h, sizeof h);
    h.dwSize = PROPSHEETHEADERA_V1_SIZE;
    h.pszCaption = "CFGHOST";
    h.nPages = n;
    h.phpage = g_pages;
    ExitProcess(sheet(&h) < 0 ? 5 : 0);
}
