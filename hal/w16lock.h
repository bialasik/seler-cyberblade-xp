/*
 * Win16Mutex (blokada Win16) w Windows 9x, dla HAL-a, ICD i programów testowych.
 *
 * Kod 16-bitowy, w tym ministerownik `trid9910.drv` (GDI), działa pod tą blokadą, a DirectDraw
 * bierze ją sam (importuje kernel32 nr 97 i 98). Funkcje blokady kernel32 eksportuje tylko
 * numerem: 93 GetpWin16Lock, 96 _ConfirmWin16Lock, 97 _EnterSysLevel, 98 _LeaveSysLevel
 * (numery i sygnatury za tabelą eksportów Windows 95 i opisem w Wine). GetProcAddress kernel32
 * nie przyjmuje numerów, więc adresy czytamy z tablicy eksportów.
 * Sprawdzone W16TEST.EXE w Windows 98 SE (13.12.2026): _ConfirmWin16Lock zwraca, ile razy bieżący
 * wątek trzyma blokadę (0, 1, 2), para Enter/Leave kosztuje ok. 107 ns. Nr 95 (_ConfirmSysLevel)
 * to w wersji detalicznej pusta funkcja (`ret 4`), więc jej nie używamy.
 */
#ifndef W16LOCK_H
#define W16LOCK_H

#include <windows.h>

typedef struct W16LOCK {
    void *lock;                                 /* sekcja krytyczna Win16Mutex */
    void (WINAPI *get)(void **out);             /* 93 GetpWin16Lock */
    DWORD (WINAPI *confirm_w16)(void);          /* 96 _ConfirmWin16Lock: ile razy trzymamy */
    void (WINAPI *enter)(void *cs);             /* 97 _EnterSysLevel */
    void (WINAPI *leave)(void *cs);             /* 98 _LeaveSysLevel */
} W16LOCK;

/* Adres eksportu kernel32 o numerze ord albo NULL (poza tablicą, przekierowanie, poza obrazem). */
static void *w16_ordinal(HMODULE k, DWORD ord)
{
    BYTE *b = (BYTE *)k;
    IMAGE_NT_HEADERS *nt;
    IMAGE_DATA_DIRECTORY *dd;
    IMAGE_EXPORT_DIRECTORY *e;
    DWORD i, rva;

    if (!b || ((IMAGE_DOS_HEADER *)b)->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;
    nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return NULL;
    dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dd->VirtualAddress)
        return NULL;
    e = (IMAGE_EXPORT_DIRECTORY *)(b + dd->VirtualAddress);
    i = ord - e->Base;
    if (ord < e->Base || i >= e->NumberOfFunctions)
        return NULL;
    rva = ((DWORD *)(b + e->AddressOfFunctions))[i];
    if (!rva || rva >= nt->OptionalHeader.SizeOfImage ||
        (rva >= dd->VirtualAddress && rva < dd->VirtualAddress + dd->Size))
        return NULL;
    return b + rva;
}

/* 0 = wszystkie funkcje znalezione i wskaźnik blokady pobrany; -1 = nie (np. Windows NT). */
static int w16_init(W16LOCK *w)
{
    HMODULE k = GetModuleHandleA("KERNEL32.DLL");

    w->lock = NULL;
    w->get = (void (WINAPI *)(void **))w16_ordinal(k, 93);
    w->confirm_w16 = (DWORD (WINAPI *)(void))w16_ordinal(k, 96);
    w->enter = (void (WINAPI *)(void *))w16_ordinal(k, 97);
    w->leave = (void (WINAPI *)(void *))w16_ordinal(k, 98);
    if (!w->get || !w->confirm_w16 || !w->enter || !w->leave)
        return -1;
    w->get(&w->lock);
    return w->lock ? 0 : -1;
}

#endif
