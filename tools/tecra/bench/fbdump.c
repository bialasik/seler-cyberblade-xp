/*
 * FBDUMP.EXE wynik [MB]
 *
 * Kopia pamięci karty (domyślnie 16 MB od początku framebuffera) do pliku, w trakcie działania innego
 * programu; tylko odczyt. Razem z zapisem list komend (CAPDUMP) pokazuje treść tekstur, z których układ
 * właśnie rysuje (docs/44, tools/tecra/nfs3/texalpha.py). Adres framebuffera z pamięci współdzielonej
 * pośrednika HAL-a. Najpierw kopia do pamięci, potem zapis na dysk, żeby obraz pochodził z jednej chwili.
 * Kod wyjścia: 0 gotowe, 1 brak adresu, 2 błąd argumentów, 3 brak pamięci, 4 błąd zapisu.
 */
#include "bench.h"
#include "tridev.h"

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *a = next_arg(&p);
    TRIDEV_RING *ring;
    const volatile DWORD *fb;
    DWORD mb = 16, i, n, w, *buf;
    HANDLE f;

    if (!res)
        ExitProcess(2);
    if (a) {
        mb = 0;
        while (*a >= '0' && *a <= '9')
            mb = mb * 10 + (DWORD)(*a++ - '0');
        if (!mb || mb > 16)
            ExitProcess(2);
    }
    bench_open("NUL");                          /* tylko po to, żeby otworzyć pamięć współdzieloną */
    ring = bench_ring_ptr();
    if (!ring || !ring->fb)
        ExitProcess(1);
    fb = (const volatile DWORD *)ring->fb;
    n = mb << 20;
    buf = (DWORD *)VirtualAlloc(NULL, n, MEM_COMMIT, PAGE_READWRITE);
    if (!buf)
        ExitProcess(3);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);     /* przy grze odczyt trwałby 40 s zamiast 3 s */
    for (i = 0; i < n / 4; i += 1024) {
        if (IsBadReadPtr((const void *)(fb + i), 4096))
            ExitProcess(1);
        for (w = 0; w < 1024; w++)
            buf[i + w] = fb[i + w];
    }
    SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
    f = CreateFileA(res, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        ExitProcess(4);
    if (!WriteFile(f, buf, n, &w, NULL) || w != n)
        ExitProcess(4);
    CloseHandle(f);
    ExitProcess(0);
}
