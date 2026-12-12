/*
 * CAPDUMP.EXE: zapis list komend oryginału z pamięci współdzielonej do pliku
 * (diagnoza D1, tools/tecra/tridcap.h).
 *
 *   CAPDUMP plik      zapisuje nagłówek i rekordy do pliku
 *   CAPDUMP plik r    to samo, potem zeruje zapis
 *   CAPDUMP - r       tylko zeruje
 *
 * Kod wyjścia: 0 = OK, 1 = brak zapisu (HAL bez [hal] capture=), 2 = błąd pliku. Bez CRT.
 * Kod własny.
 */
#include "bench.h"
#include "../tridcap.h"

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path, *opt;
    HANDLE m, f;
    TRIDCAP_HDR *h;
    DWORD w, n;
    int code = 0;

    path = next_arg(&p);
    opt = next_arg(&p);
    m = OpenFileMappingA(FILE_MAP_WRITE, FALSE, TRIDCAP_NAME);
    if (!m)
        ExitProcess(1);
    h = (TRIDCAP_HDR *)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    if (!h || h->magic != TRIDCAP_MAGIC)
        ExitProcess(1);
    if (path && !(path[0] == '-' && !path[1])) {
        n = sizeof *h + h->used;
        if (n > h->size)
            n = h->size;
        f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE || !WriteFile(f, h, n, &w, NULL) || w != n)
            code = 2;
        if (f != INVALID_HANDLE_VALUE)
            CloseHandle(f);
    }
    if (opt && opt[0] == 'r') {
        h->used = 0;
        h->dropped = 0;
        h->records = 0;
        h->mark = 0xFFFFFFFFu;
        h->mark_used = 0;
    }
    UnmapViewOfFile(h);
    CloseHandle(m);
    ExitProcess((UINT)code);
}
