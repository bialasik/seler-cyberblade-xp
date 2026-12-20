/*
 * LISTTEST.EXE: własne listy komend przez jednostkę list układu (diagnoza D3,
 * docs/06-new-hal-mode.md). Mierzy czas układu na pakiet: same NOP-y, zapisy jednego
 * rejestru, zapisy seryjne. Kod własny; rejestry i pakiety według docs/03.
 *
 *   LISTTEST [plik_wyników] [testy]
 *
 * Wyniki domyślnie w C:\TRIDTEST\LISTTEST.TXT. Testy to litery (domyślnie "nrsk"):
 *   n  listy z samych NOP-ów (0xFF800000) różnej długości: czas pobrania słowa
 *   r  N zapisów rejestru tekstury 0x2D94 (pakiet 0x7F88_iiiF + wartość), wartość stała
 *   v  to samo z wartością zmienianą co pakiet
 *   s  N zapisów seryjnych po 16 słów do 0x2CC0 (pakiet 0x7FB0 | 16 << 10 | iii)
 *   k  N zapisów rejestru 2D 0x2130 (klucz koloru źródła), dla porównania z 3D
 *
 * Bufor listy pożycza od oryginalnego HAL-a 6.50.6046 (opis ringu w docs/06): bierze
 * bufor, którego oryginał nie używa w tej chwili, zapamiętuje jego początek, a po teście
 * go przywraca. Działa tylko wtedy, gdy oryginał nie pracuje na listach (tryb new poza
 * kontekstem D3D: G+0x56 bit 18) i jego ring jest pusty. Uruchomienie listy jak
 * u oryginału: 0x236C, 0x234C (długość), 0x2350 (adres AGP), 0x2354, 0x2368. Koniec:
 * 0x2370 bit 8 = 0 i 0x2800 bity 0 i 31 = 1, pięć odczytów z rzędu. Wszystko pod
 * blokadą powierzchni ekranu (Win16Mutex), jak w ENGTEST.
 *
 * Po teście 0x2D94 dostaje 0x20002000 (wartość, którą wysyła oryginał), a 0x2130 zero;
 * paleta 0x2CC0 zostaje nadpisana (oryginał ładuje ją przy każdej teksturze z paletą).
 *
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = układ nie skończył listy.
 */
#include "agplist.h"

/* Najkrótszy z trzech przebiegów, w nanosekundach. */
static DWORD best_ns(DWORD n)
{
    unsigned long long best = ~0ull, t;
    int k;

    for (k = 0; k < 3 && !g_stuck; k++) {
        t = run_list(n);
        if (t && t < best)
            best = t;
    }
    return g_stuck || best == ~0ull ? 0 : (DWORD)(best * 1000 / g_cyc_us);
}

typedef struct RES { const char *what; DWORD count, words, ns; } RES;
static RES g_res[32];
static DWORD g_nres;

static void add(const char *what, DWORD count, DWORD words, DWORD ns)
{
    if (g_nres < 32) {
        g_res[g_nres].what = what;
        g_res[g_nres].count = count;
        g_res[g_nres].words = words;
        g_res[g_nres].ns = ns;
        g_nres++;
    }
}

static void test_n(void)
{
    static const DWORD k[] = { 16, 1024, 16384, 65536, 262144 };
    unsigned i;
    DWORD j;

    for (i = 0; i < 5 && !g_stuck; i++) {
        for (j = 0; j < k[i]; j++)
            g_buf[j] = NOP;
        add("NOP", k[i], k[i], best_ns(k[i]));
    }
}

static void test_reg(DWORD reg, int vary, const char *what)
{
    static const DWORD k[] = { 16, 256, 4096, 32768 };
    unsigned i;
    DWORD j;

    for (i = 0; i < 4 && !g_stuck; i++) {
        for (j = 0; j < k[i]; j++) {
            g_buf[2 * j] = REG(reg);
            g_buf[2 * j + 1] = vary ? 0x20002000u + (j & 0xFF) : 0x20002000u;
        }
        add(what, k[i], 2 * k[i], best_ns(2 * k[i]));
    }
}

static void test_s(void)
{
    static const DWORD k[] = { 16, 256, 4096 };
    unsigned i;
    DWORD j, w, n;

    for (i = 0; i < 3 && !g_stuck; i++) {
        n = 0;
        for (j = 0; j < k[i]; j++) {
            g_buf[n++] = BURST(0x2CC0u, 16);
            for (w = 0; w < 16; w++)
                g_buf[n++] = 0xFF000000u | (w * 0x111111u);
        }
        add("seria 16 slow do 0x2CC0", k[i], n, best_ns(n));
    }
}

static void execute(const char *tests)
{
    const char *t;
    for (t = tests; *t && !g_stuck; t++) {
        mark((DWORD)(BYTE)*t);
        switch (*t) {
        case 'n': test_n(); break;
        case 'r': test_reg(0x2D94u, 0, "zapis 0x2D94, wartosc stala"); break;
        case 'v': test_reg(0x2D94u, 1, "zapis 0x2D94, wartosc zmienna"); break;
        case 's': test_s(); break;
        case 'k': test_reg(0x2130u, 0, "zapis 0x2130 (2D)"); break;
        }
    }
    if (!g_stuck) {
        g_buf[0] = REG(0x2D94u);
        g_buf[1] = 0x20002000u;
        g_buf[2] = REG(0x2130u);
        g_buf[3] = 0;
        run_list(4);
    }
}

static void report(void)
{
    DWORD i;
    out("%-30s %8s %8s %10s %9s %9s\r\n", "lista", "pakiety", "slowa", "czas ns", "ns/pakiet", "ns/slowo");
    for (i = 0; i < g_nres; i++)
        out("%-30s %8lu %8lu %10lu %9lu %9lu\r\n", g_res[i].what, g_res[i].count, g_res[i].words,
            g_res[i].ns, g_res[i].ns / g_res[i].count, g_res[i].ns / g_res[i].words);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\LISTTEST.TXT", *tests = "nrsk";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        tests = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("LISTTEST, testy %s, pierscien %s\r\n", tests, bench_ring() ? "tak" : "nie");
    code = run(tests);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
