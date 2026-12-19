/*
 * LISTFB.EXE: lista komend w pamięci karty (kanał 0, „FB Command List”) zamiast AGP.
 * Diagnoza do docs/33, punkt D0.3: czy 23 ns na słowo przy listach z AGP to granica czytnika
 * poleceń, czy opóźnienie AGP. Kod własny.
 *
 *   LISTFB [plik_wyników] [etapy]
 *
 * Według karty katalogowej CyberBlade i1 (VIA VT8601A): 0x2340 bity 18-0 = początek listy
 * w pamięci karty, 0x2344 bity 18-3 = rozmiar w słowach 8 B minus 1, 0x2368 bit 0 = włączenie
 * kanału 0, 0x2370 bit 0 = kanał 0 zajęty. Żaden sterownik Tridenta tego nie używa; w XP może
 * nie istnieć. Etapy (domyślnie „r”):
 *   r  zapis 0xFFFFFFFF do 0x2340 i 0x2344, odczyt (które bity istnieją), przywrócenie;
 *   f  lista w powierzchni w pamięci karty: zapis 0x2130 = wartość kontrolna i NOP-y;
 *      początek jako bajty, potem jako słowa 8 B; uruchomienie: zapis rozmiaru, potem
 *      0x2368 bit 0 z 0 na 1 (bez bitu 19, który uruchamia kanał 1 z AGP). Po każdej próbie
 *      0x2368 = 0x20001 (odczyt z Tecry), a przy braku końca reset AGP (CR3A bit 2).
 *
 * Wynik: C:\TRIDTEST\LISTFB.TXT. Kod wyjścia jak LISTTEST (10 = lista stanęła).
 */
#define PROBE_SIDE 256
#include "agplist.h"

#define FB_WORDS (PROBE_SIDE * PROBE_SIDE / 2)      /* 128 KB = 32 K słów */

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

static void stage_r(void)
{
    DWORD a = R(0x2340), b = R(0x2344), c = R(0x2348);

    logf("r: przed 0x2340 %08lx 0x2344 %08lx 0x2348 %08lx 0x2368 %08lx 0x2370 %08lx\r\n",
         a, b, c, R(0x2368), R(R_LSTAT));
    W(0x2340, 0xFFFFFFFFu);
    logf("r: 0x2340 <- ffffffff, odczyt %08lx, 0x2370 %08lx\r\n", R(0x2340), R(R_LSTAT));
    W(0x2340, 0);
    logf("r: 0x2340 <- 0, odczyt %08lx\r\n", R(0x2340));
    W(0x2344, 0xFFFFFFFFu);
    logf("r: 0x2344 <- ffffffff, odczyt %08lx, 0x2370 %08lx\r\n", R(0x2344), R(R_LSTAT));
    W(0x2344, 0);
    logf("r: 0x2344 <- 0, odczyt %08lx\r\n", R(0x2344));
    W(0x2340, a);
    W(0x2344, b);
    logf("r: przywrocone 0x2340 %08lx 0x2344 %08lx, 0x2370 %08lx, 0x2800 %08lx\r\n",
         R(0x2340), R(0x2344), R(R_LSTAT), R(R_ENGINE));
}

/* Lista w powierzchni: wiersze po lPitch bajtów, więc piszemy wiersz po wierszu. */
static volatile DWORD *fbword(DWORD i)
{
    DWORD per = (DWORD)target.lPitch / 4;
    return (volatile DWORD *)((BYTE *)target.lpSurface + (i / per) * target.lPitch) + i % per;
}

/* Czeka, aż 0x2130 = want albo minie ms; zwraca cykle albo 0. */
static unsigned long long wait_val(DWORD want, DWORD ms, unsigned long long t0)
{
    while ((R(0x2130) & 0x00FFFFFFu) != want)
        if (rdtsc() - t0 > g_cyc_us * 1000 * ms)
            return 0;
    return rdtsc() - t0;
}

static int try_fb(const char *what, DWORD start, DWORD words)
{
    static DWORD magic = 0x0011AA55u;
    unsigned long long t0, c, c2;
    DWORD i, want;
    int ok;

    magic += 0x01010101u;
    want = magic & 0x00FFFFFFu;
    for (i = 0; i < words; i++)
        *fbword(i) = NOP;
    *fbword(0) = REG(0x2130);
    *fbword(1) = want;
    /* drugi zapis na końcu: czas całej listy */
    *fbword(words - 2) = REG(0x2130);
    *fbword(words - 1) = want ^ 0x00FFFFFFu;
    (void)*fbword(words - 1);
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    W(0x2130, 0);
    W(0x2368, 0x00020000u);                 /* kanał 0 wyłączony, bez bitu 19 */
    W(0x2340, start);
    t0 = rdtsc();
    W(0x2344, ((words / 2) - 1) << 3);
    c = wait_val(want, 20, t0);
    if (!c) {
        W(0x2368, 0x00020001u);             /* kanał 0 z 0 na 1 */
        c = wait_val(want, 20, t0);
    }
    c2 = c ? wait_val(want ^ 0x00FFFFFFu, 50, t0) : 0;
    ok = c2 != 0;
    logf("f: %-12s 0x2340 %08lx 0x2344 %08lx: pierwszy zapis %s (%lu us), koniec %s",
         what, R(0x2340), R(0x2344), c ? "tak" : "nie", c ? (DWORD)(c / g_cyc_us) : 0,
         ok ? "tak" : "nie");
    if (ok)
        logf(" (%lu us, %lu.%lu ns/slowo)", (DWORD)(c2 / g_cyc_us),
             (DWORD)(c2 * 1000 / g_cyc_us / words), (DWORD)(c2 * 10000 / g_cyc_us / words % 10));
    logf(", 0x2130 %06lx, 0x2370 %08lx, 0x2800 %08lx\r\n", R(0x2130) & 0xFFFFFF, R(R_LSTAT), R(R_ENGINE));
    W(0x2368, 0x00020001u);
    if (!ok || !list_idle()) {
        cr3a_pulse();
        logf("f: reset AGP; 0x2370 %08lx, 0x2800 %08lx\r\n", R(R_LSTAT), R(R_ENGINE));
    }
    return ok;
}

static void probe_agp(const char *what)
{
    unsigned long long c;
    g_stuck = 0;
    g_buf[0] = REG(0x2130);
    g_buf[1] = 0x123456;
    c = run_list(2);
    logf("%s: lista AGP %s, 0x2130 %06lx\r\n", what, c ? "dziala" : "STANELA", R(0x2130) & 0xFFFFFF);
}

static int has(const char *s, char c)
{
    for (; *s; s++)
        if (*s == c)
            return 1;
    return 0;
}

static void execute(const char *tests)
{
    DWORD s2340 = R(0x2340), s2344 = R(0x2344);

    if (!tests || !*tests)
        tests = "r";
    logf("powierzchnia: offset %08lx, pitch %ld, 0x2368 %08lx\r\n", target_off, target.lPitch, R(0x2368));
    if (has(tests, 'r'))
        stage_r();
    if (has(tests, 'f')) {
        if (try_fb("bajty, 1 K", target_off, 1024) || try_fb("slowa 8 B, 1 K", target_off >> 3, 1024)) {
            DWORD st = (R(0x2340) == target_off) ? target_off : target_off >> 3;
            try_fb("32 K slow", st, FB_WORDS);
        }
        W(0x2340, s2340);
        W(0x2344, s2344);
        probe_agp("po etapie f");
    }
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
            int n = (int)(e - p) < 255 ? (int)(e - p) : 255;
            CopyMemory(line, p, n);
            line[n] = 0;
            out("%s", line);
        }
        p = e;
    }
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\LISTFB.TXT", *tests = "";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        tests = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("LISTFB\r\n");
    code = run(tests);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
