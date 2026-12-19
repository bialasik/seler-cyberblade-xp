/*
 * AGP128.EXE: tryb 0x2126 bit 1 („szyna wewnętrzna 128-bit”) z resetem jednostki AGP.
 * Diagnoza na życzenie użytkownika (docs/33). Kod własny.
 *
 *   AGP128 [plik_wyników] [n]
 *
 * Mini-VDD i .drv po ustawieniu 0x2126 pulsują CR3A bit 2 (w karcie katalogowej CyberBlade i1:
 * „AGP Software Reset”). BUS128 tego nie robił i po jego próbie listy komend (całe 3D) przestały
 * działać do wyłączenia zasilania. Tu, pod blokadą ekranu i przy pustym ringu oryginału:
 *   1. lista wpisuje 0x2130 = wartość kontrolna, sprawdzenie odczytem; czas 64 K NOP-ów;
 *   2. 0x2126 |= 2, puls CR3A bit 2, to samo;
 *   3. 0x2126 jak przed testem, puls CR3A bit 2, to samo.
 * Gdy lista nie skończy się w kroku 2, przywraca 0x2126 z pulsem i sprawdza listę jeszcze raz.
 * Opcja n: bez pulsu CR3A (powtórzenie warunków BUS128).
 *
 * Wynik: C:\TRIDTEST\AGP128.TXT. Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = lista stanęła.
 */
#include "agplist.h"

static char g_log[4096];
static int g_len, g_nopulse;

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
    if (g_nopulse)
        return;
    M[0x3D4] = 0x3A;
    v = M[0x3D5];
    M[0x3D5] = (BYTE)(v | 4);
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D5] = (BYTE)(v | 4);
    M[0x3D5] = (BYTE)(v & ~4);
    M[0x3D4] = idx;
}

/* 1 = lista działa (wartość doszła), 0 = nie doszła, -1 = lista stanęła. */
static int probe(const char *what)
{
    static DWORD magic = 0x00A5C3E1u;
    unsigned long long c;
    DWORD i, got;
    int ok;

    g_stuck = 0;
    magic += 0x01010101u;
    g_buf[0] = REG(0x2130);
    g_buf[1] = magic & 0x00FFFFFFu;
    c = run_list(2);
    if (!c) {
        logf("%-24s lista stanela: 0x2370 %08lx, 0x2800 %08lx\r\n", what, R(R_LSTAT), R(R_ENGINE));
        return -1;
    }
    got = R(0x2130) & 0x00FFFFFFu;
    ok = got == (magic & 0x00FFFFFFu);
    g_buf[0] = REG(0x2130);
    g_buf[1] = 0;
    run_list(2);
    for (i = 0; i < 65536; i++)
        g_buf[i] = NOP;
    c = run_list(65536);
    logf("%-24s zapis przez liste: %s (0x2130 = %06lx, oczekiwane %06lx); 64 K NOP: %lu us (%lu ns/slowo)\r\n",
         what, ok ? "tak" : "NIE", got, magic & 0x00FFFFFFu, (DWORD)(c / g_cyc_us),
         c ? (DWORD)(c * 1000 / g_cyc_us / 65536) : 0);
    return c ? ok : -1;
}

static void execute(const char *tests)
{
    BYTE v = M[0x2126];
    int r;

    g_nopulse = tests && *tests == 'n';
    logf("0x2126 przed: %02x, puls CR3A: %s\r\n", v, g_nopulse ? "nie" : "tak");
    if (probe("64-bit") != 1) {
        logf("lista nie dziala juz w trybie biezacym, przerywam bez zmian\r\n");
        return;
    }
    M[0x2126] = (BYTE)(v | 2);
    cr3a_pulse();
    r = probe("128-bit");
    M[0x2126] = v;
    cr3a_pulse();
    if (r < 0)
        logf("po powrocie do %02x z pulsem CR3A:\r\n", v);
    probe("64-bit po powrocie");
    logf("0x2126 po: %02x\r\n", M[0x2126]);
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
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\AGP128.TXT", *tests = "";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        tests = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("AGP128\r\n");
    code = run(tests);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
