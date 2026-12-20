/*
 * AGPCTL.EXE: pola 0x236C (AGP po stronie układu) a szybkość pobierania listy komend.
 * Diagnoza do docs/33, punkt D0.0. Kod własny.
 *
 *   AGPCTL [plik_wyników] [p]
 *
 * Tryb p: bez zmian rejestrów, tylko przerwa między odczytami stanu listy (0x2370, 0x2800)
 * w czasie jej trwania: 0, 1, 5, 20, 100 us. Sprawdza, czy odpytywanie karty przez procesor
 * (odczyty MMIO idą tą samą magistralą AGP) spowalnia pobieranie listy.
 *
 * Znaczenie pól według karty katalogowej CyberBlade i1 (VIA VT8601A), rejestr 0x236C:
 * bit 23 High Priority Command Enable, bit 22 Long Read Command Enable, bity 21-19 priorytet
 * kanałów po stronie systemu, 17-16 po stronie pamięci karty. Na Tecrze 0x236C = 0x10000000.
 *
 * Pod blokadą ekranu i przy pustym ringu oryginału, dla każdego wariantu:
 *   0x236C = oryginał | bity wariantu; lista wpisuje 0x2130 = wartość kontrolna (sprawdzenie
 *   odczytem); 3 x 256 K NOP-ów, najkrótszy czas. Po każdym wariancie 0x236C wraca do oryginału.
 * Gdy lista stanie: przywrócenie 0x236C, puls CR3A bit 2 (reset AGP), ponowne sprawdzenie, koniec.
 *
 * Wynik: C:\TRIDTEST\AGPCTL.TXT. Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = lista stanęła.
 */
#include "agplist.h"

#define NWORDS (MAX_BYTES / 4)

static char g_log[4096];
static int g_len;

static void logf(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    if (g_len < (int)sizeof g_log - 256)
        g_len += wvsprintfA(g_log + g_len, f, a);
    va_end(a);
}

static void cr3a_pulse(void)
{
    BYTE idx = M[0x3D4], v;
    M[0x3D4] = 0x3A;
    v = M[0x3D5];
    M[0x3D5] = (BYTE)(v | 4);
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D5] = (BYTE)(v | 4);
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D4] = idx;
}

/* 1 = działa, 0 = zapis nie doszedł, -1 = lista stanęła. */
static int probe(const char *what)
{
    static DWORD magic = 0x003C5A11u;
    unsigned long long c, best = 0;
    DWORD i, got;
    int ok, k;

    g_stuck = 0;
    magic += 0x01010101u;
    g_buf[0] = REG(0x2130);
    g_buf[1] = magic & 0x00FFFFFFu;
    if (!run_list(2)) {
        logf("%-22s lista stanela: 0x2370 %08lx, 0x2800 %08lx\r\n", what, R(R_LSTAT), R(R_ENGINE));
        return -1;
    }
    got = R(0x2130) & 0x00FFFFFFu;
    ok = got == (magic & 0x00FFFFFFu);
    for (k = 0; k < 3; k++) {
        for (i = 0; i < NWORDS; i++)
            g_buf[i] = NOP;
        c = run_list(NWORDS);
        if (!c) {
            logf("%-22s lista stanela przy NOP-ach: 0x2370 %08lx\r\n", what, R(R_LSTAT));
            return -1;
        }
        if (!best || c < best)
            best = c;
    }
    logf("%-22s 0x236C %08lx  zapis: %s  256 K NOP: %6lu us  %3lu.%lu ns/slowo  %4lu MB/s\r\n",
         what, R(0x236C), ok ? "tak" : "NIE", (DWORD)(best / g_cyc_us),
         (DWORD)(best * 1000 / g_cyc_us / NWORDS),
         (DWORD)(best * 10000 / g_cyc_us / NWORDS % 10),
         (DWORD)((unsigned long long)NWORDS * 4 * g_cyc_us / best));
    return ok;
}

static const struct { const char *name; DWORD bits; } variants[] = {
    { "oryginal",            0 },
    { "bit 22 (long read)",  1u << 22 },
    { "bit 23 (high prio)",  1u << 23 },
    { "bity 22+23",          3u << 22 },
    { "bit 20 (sys ch1)",    1u << 20 },
    { "bity 16+17 (fb)",     3u << 16 },
    { "bity 16-23",          0x00FB0000u },
    { "oryginal (kontrola)", 0 },
};

static void execute(const char *tests)
{
    DWORD orig = R(0x236C), o2364 = R(0x2364), o2368 = R(0x2368);
    unsigned i;
    int r = 0;

    logf("przed: 0x2364 %08lx  0x2368 %08lx  0x236C %08lx\r\n", o2364, o2368, orig);
    if (tests && *tests == 'p') {
        static const DWORD gaps[] = { 0, 1, 5, 20, 100, 0 };
        char name[32];
        for (i = 0; i < sizeof gaps / sizeof gaps[0]; i++) {
            g_poll_gap_us = gaps[i];
            wsprintfA(name, "przerwa %lu us", gaps[i]);
            if (probe(name) < 0) {
                g_poll_gap_us = 0;
                cr3a_pulse();
                logf("puls CR3A\r\n");
                break;
            }
        }
        g_poll_gap_us = 0;
        return;
    }
    for (i = 0; i < sizeof variants / sizeof variants[0]; i++) {
        W(0x236C, orig | variants[i].bits);
        r = probe(variants[i].name);
        W(0x236C, orig);
        if (r < 0) {
            cr3a_pulse();
            logf("przywrocone 0x236C %08lx, puls CR3A\r\n", orig);
            probe("po przywroceniu");
            break;
        }
    }
    /* Drugi tryb uruchamiania z oryginału (0x2368 = 0xA0000, bez bitu 0; HAL wybiera go
     * według flagi P+0x543 bit 1): czy czas na słowo zależy od sposobu pobierania. */
    if (r >= 0 && !(tests && *tests == 'a')) {
        DWORD mode = g_start_mode;
        g_start_mode = 0xA0000u;
        r = probe("start 0xA0000");
        g_start_mode = mode;
        if (r < 0) {
            cr3a_pulse();
            logf("puls CR3A\r\n");
        }
        probe("start jak HAL (kontrola)");
    }
    logf("po: 0x2364 %08lx  0x2368 %08lx  0x236C %08lx\r\n", R(0x2364), R(0x2368), R(0x236C));
}

/* Po wierszu: bufor out() ma 512 B. */
static void report(void)
{
    char *p = g_log, *e;
    while (*p) {
        for (e = p; *e && *e != '\n'; e++)
            ;
        if (*e)
            e++;
        {
            char line[256];
            int n = (int)(e - p) < 255 ? (int)(e - p) : 255;   /* wsprintf nie zna %.*s */
            CopyMemory(line, p, n);
            line[n] = 0;
            out("%s", line);
        }
        p = e;
    }
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\AGPCTL.TXT";
    int code;

    char *mode = "";

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        mode = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("AGPCTL\r\n");
    code = run(mode);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
