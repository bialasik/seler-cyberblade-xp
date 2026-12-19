/*
 * PSLIST.EXE wynik
 *
 * Zapisuje do pliku wynik listę procesów (Toolhelp32, jest w Windows 98): PID, liczba
 * wątków, priorytet bazowy, ścieżka programu. Kod wyjścia: 0 zapisano, 2 błąd argumentów,
 * 3 brak migawki, 4 błąd zapisu.
 */
#include "bench.h"
#include <tlhelp32.h>

static char *put_hex(char *o, DWORD v)
{
    int i;
    for (i = 28; i >= 0; i -= 4)
        *o++ = "0123456789ABCDEF"[(v >> i) & 15];
    return o;
}

static char *put_dec(char *o, DWORD v)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        *o++ = t[--n];
    return o;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *dst, line[400], *o;
    const char *s;
    HANDLE snap, out;
    PROCESSENTRY32 pe;
    DWORD w;

    dst = next_arg(&p);
    if (!dst)
        ExitProcess(2);
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        ExitProcess(3);
    out = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (out == INVALID_HANDLE_VALUE)
        ExitProcess(4);
    pe.dwSize = sizeof pe;
    for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe)) {
        o = put_hex(line, pe.th32ProcessID);
        *o++ = ' ';
        o = put_dec(o, pe.cntThreads);
        *o++ = ' ';
        o = put_dec(o, (DWORD)pe.pcPriClassBase);
        *o++ = ' ';
        for (s = pe.szExeFile; *s && o < line + sizeof line - 3; s++)
            *o++ = *s;
        *o++ = '\r';
        *o++ = '\n';
        WriteFile(out, line, (DWORD)(o - line), &w, NULL);
    }
    CloseHandle(out);
    CloseHandle(snap);
    ExitProcess(0);
}
