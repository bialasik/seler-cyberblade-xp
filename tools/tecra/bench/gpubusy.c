/*
 * GPUBUSY.EXE wynik [sekundy]
 *
 * Zajętość układu w trakcie pracy innego programu (docs/11, Tibia 7.6): co ok. 1 ms (Sleep(1)
 * przy timeBeginPeriod(1), prawie bez użycia procesora) odczyt 0x2800, 0x2120, 0x2370 i 0x2F00.
 * Zajęty = silnik 2D albo 3D/listy niebezczynny (0x2800 bity 31 i 0), zapisy w kolejce lub silnik
 * 2D w pracy (0x2120 bity 5 i 7) albo transfer listy (0x2370 bit 8). Tylko odczyt rejestrów.
 * Adres MMIO z pamięci współdzielonej pośrednika HAL-a (tryb measure albo new).
 * Wynik: procent próbek zajętych, średnie i największe zapełnienie kolejki (0x2F00 * 16 B).
 * Przy oryginale 6.50.6046 także rozkład list zamkniętych, a jeszcze nieuruchomionych (pierścień
 * oryginału jak w hal/newhal.c, trim_queue; przy D3D w pełnym ekranie to klatki czekające na układ).
 */
#include "bench.h"
#include <mmsystem.h>
#include "tridev.h"

#define ORIG_BASE 0xB00B0000u               /* HAL oryginału, obszar wspólny wszystkich procesów */
#define ORIG_TIME 0x3A778660u
#define NL        8u

/* Listy między następną do uruchomienia (+0x5CA80) a tą, do której pisze procesor (+0x5C88C). */
static DWORD lists_waiting(void)
{
    DWORD cur = *(volatile DWORD *)(ORIG_BASE + 0x5C88C), e = *(volatile DWORD *)(ORIG_BASE + 0x5CA80), n = 0;

    while (e != cur && n < NL - 1 && e >= ORIG_BASE && e < ORIG_BASE + 0x69000) {
        e = *(volatile DWORD *)(e + 0x14);
        n++;
    }
    return n;
}

static int orig_present(void)
{
    const BYTE *b = (const BYTE *)ORIG_BASE;

    if (IsBadReadPtr(b, 0x1000) || *(const WORD *)b != 0x5A4D || IsBadReadPtr(b + 0x5C000, 0x2000))
        return 0;
    return *(const DWORD *)(b + *(const DWORD *)(b + 0x3C) + 8) == ORIG_TIME;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *a = next_arg(&p);
    TRIDEV_RING *ring;
    volatile BYTE *m;
    DWORD hist[NL] = { 0 }, i, orig = orig_present();
    DWORD secs = 10, n = 0, busy = 0, q_sum = 0, q_max = 0, q_nz = 0, list = 0, d3 = 0;
    LONGLONG t0, lim;

    if (!res || bench_open(res))
        ExitProcess(2);
    if (a) {
        secs = 0;
        while (*a >= '0' && *a <= '9')
            secs = secs * 10 + (DWORD)(*a++ - '0');
        if (!secs)
            secs = 10;
    }
    ring = bench_ring_ptr();
    if (!ring || !ring->mmio) {
        out("brak adresu MMIO (potrzebny pośrednik w trybie measure albo new)\r\n");
        bench_close();
        ExitProcess(1);
    }
    m = (volatile BYTE *)ring->mmio;
    timeBeginPeriod(1);
    t0 = now();
    lim = (LONGLONG)bench_qpf() * secs;
    while (now() - t0 < lim) {
        DWORD e = *(volatile DWORD *)(m + 0x2800);
        DWORD s = *(volatile DWORD *)(m + 0x2120);
        DWORD l = *(volatile DWORD *)(m + 0x2370);
        DWORD q = *(volatile DWORD *)(m + 0x2F00) & 0x7FFF;
        n++;
        if ((e & 0x80000001u) != 0x80000001u || (s & 0xA0) || (l & 0x100))
            busy++;
        if (l & 0x100)
            list++;
        if (!(e & 1))
            d3++;
        if (orig)
            hist[lists_waiting()]++;
        q_sum += q;
        if (q) {
            q_nz++;
            if (q > q_max)
                q_max = q;
        }
        Sleep(1);
    }
    timeEndPeriod(1);
    out("próbek %lu w %lu s: zajęty %lu.%lu%%, transfer listy %lu.%lu%%, 0x2800 bit 0 = 0 w %lu.%lu%%\r\n",
        n, secs, busy * 100 / n, busy * 1000 / n % 10, list * 100 / n, list * 1000 / n % 10,
        d3 * 100 / n, d3 * 1000 / n % 10);
    out("kolejka: niepusta w %lu.%lu%% próbek, średnio %lu B, najwięcej %lu B\r\n",
        q_nz * 100 / n, q_nz * 1000 / n % 10, q_sum * 16 / n, q_max * 16);
    if (orig) {
        out("listy D3D czekające na układ (buforów %lu po %lu B):", *(volatile DWORD *)(ORIG_BASE + 0x5C884),
            *(volatile DWORD *)(ORIG_BASE + 0x5C880));
        for (i = 0; i < NL; i++)
            if (hist[i])
                out("  %lu: %lu.%lu%%", i, hist[i] * 100 / n, hist[i] * 1000 / n % 10);
        out("\r\n");
    }
    bench_close();
    ExitProcess(0);
}
