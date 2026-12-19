/*
 * MARKTICK.EXE: uruchamia program i co N sekund ustawia kolejny znacznik testu
 * (TRIDEV_T_MARK, pole last_mark), żeby zapis list HAL-a ([hal] capture=KB, tridcap.h)
 * rozłożył budżet na cały przebieg programu, który sam znaczników nie ustawia (3DMark).
 *
 *   MARKTICK plik_wyników sekundy PROGRAM [argumenty]
 *
 * W pliku: czas ustawienia każdego znacznika. Kod wyjścia: kod programu. Kod własny.
 */
#include "bench.h"

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path, *a, *cmd;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD sec, ec = 255, t0, next, k = 1;

    path = next_arg(&p);
    a = next_arg(&p);
    if (!path || !a || bench_open(path) < 0)
        ExitProcess(255);
    sec = 0;
    while (*a >= '0' && *a <= '9')
        sec = sec * 10 + (DWORD)(*a++ - '0');
    if (!sec)
        sec = 10;
    while (*p == ' ')
        p++;
    cmd = p;
    out("MARKTICK co %lu s: %s\r\n", sec, cmd);
    if (!bench_ring())
        out("brak pamieci zdarzen HAL-a, znaczniki nie dzialaja\r\n");
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        out("CreateProcess nieudany, blad %lu\r\n", GetLastError());
        bench_close();
        ExitProcess(254);
    }
    t0 = GetTickCount();
    mark(k);
    out("%6lu s: znacznik %lu\r\n", 0ul, k);
    next = t0 + sec * 1000;
    while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT)
        if ((LONG)(GetTickCount() - next) >= 0) {
            mark(++k);
            out("%6lu s: znacznik %lu\r\n", (GetTickCount() - t0) / 1000, k);
            next += sec * 1000;
        }
    GetExitCodeProcess(pi.hProcess, &ec);
    out("program zakonczony po %lu s, kod %lu\r\n", (GetTickCount() - t0) / 1000, ec);
    bench_close();
    ExitProcess(ec);
}
