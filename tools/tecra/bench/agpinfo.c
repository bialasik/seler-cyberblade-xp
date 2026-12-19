/*
 * AGPINFO.EXE wynik
 *
 * Tylko odczyt: przegląda konfigurację PCI (mechanizm 1, porty 0xCF8/0xCFC; Windows 98 nie
 * blokuje ich programom Win32) na szynach 0-1 i zapisuje do pliku dla każdego urządzenia
 * z kapsułą AGP (ID 2): identyfikator, wersję, rejestr stanu i rejestr komendy AGP.
 * Niczego nie zapisuje do urządzeń. Kod wyjścia: 0 zapisano, 2 błąd argumentów, 4 błąd zapisu.
 */
#include "bench.h"

static DWORD cfg_rd(DWORD bus, DWORD dev, DWORD fn, DWORD reg)
{
    DWORD v, a = 0x80000000u | bus << 16 | dev << 11 | fn << 8 | (reg & 0xFC);
    __asm__ volatile("outl %0, %w1" : : "a"(a), "Nd"(0xCF8));
    __asm__ volatile("inl %w1, %0" : "=a"(v) : "Nd"(0xCFC));
    return v;
}

static char *hex(char *o, DWORD v, int n)
{
    while (n--)
        *o++ = "0123456789ABCDEF"[(v >> (n * 4)) & 15];
    return o;
}

static char *str(char *o, const char *s)
{
    while (*s)
        *o++ = *s++;
    return o;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *dst, line[256], *o;
    DWORD bus, dev, id, sts, cap, w, guard;
    HANDLE out;

    dst = next_arg(&p);
    if (!dst)
        ExitProcess(2);
    out = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (out == INVALID_HANDLE_VALUE)
        ExitProcess(4);
    for (bus = 0; bus < 2; bus++)
        for (dev = 0; dev < 32; dev++) {
            id = cfg_rd(bus, dev, 0, 0);
            if (id == 0xFFFFFFFFu || id == 0)
                continue;
            o = line;
            o = str(o, "bus ");
            o = hex(o, bus, 2);
            o = str(o, " dev ");
            o = hex(o, dev, 2);
            o = str(o, " id ");
            o = hex(o, id, 8);
            sts = cfg_rd(bus, dev, 0, 4) >> 16;
            if (sts & 0x10) {
                cap = cfg_rd(bus, dev, 0, 0x34) & 0xFC;
                for (guard = 0; cap && guard < 48; guard++) {
                    DWORD hdr = cfg_rd(bus, dev, 0, cap);
                    if ((hdr & 0xFF) == 2) {
                        o = str(o, " AGP v");
                        o = hex(o, hdr >> 16, 2);
                        o = str(o, " status ");
                        o = hex(o, cfg_rd(bus, dev, 0, cap + 4), 8);
                        o = str(o, " command ");
                        o = hex(o, cfg_rd(bus, dev, 0, cap + 8), 8);
                    }
                    cap = (hdr >> 8) & 0xFC;
                }
            }
            *o++ = '\r';
            *o++ = '\n';
            WriteFile(out, line, (DWORD)(o - line), &w, NULL);
        }
    CloseHandle(out);
    ExitProcess(0);
}
