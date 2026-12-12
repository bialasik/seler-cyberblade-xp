/*
 * LISTTEST.EXE: własne listy komend przez jednostkę list układu (diagnoza D3,
 * docs/06-tryb-new.md). Mierzy czas układu na pakiet: same NOP-y, zapisy jednego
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
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define ORIG_BASE      0xB00B0000u
#define ORIG_TIMESTAMP 0x3A778660u
#define ORIG_IMAGESIZE 0x00069000u
#define RVA_WRITEPTR   0x5C910u             /* wskaźnik zapisu listy oryginału */
#define RVA_CURBUF     0x5C88Cu             /* opis bufora, do którego pisze */
#define RVA_KICKBUF    0x5CA80u             /* opis następnego bufora do uruchomienia */
#define RVA_NBUF       0x5C884u
#define RVA_BUFSIZE    0x5C880u
#define RVA_BUFTAB     0x5CAA0u             /* opisy po 0x18 B: +0 AGP, +4 początek, +8 koniec */
#define RVA_P          0x5CB88u             /* P (dane DirectDraw sterownika), adres płaski */

#define R_ENGINE  0x2800
#define R_LSTAT   0x2370
#define F56_MMIO  0x40000u                  /* G+0x56 bit 18: oryginał bez list (AGPCmdListOff) */

#define NOP       0xFF800000u
#define REG(r)    (0x7F88000Fu | (((r) - 0x2000u) / 4u) << 4)
#define BURST(r, n) (0x7FB00000u | (DWORD)(n) << 10 | ((r) - 0x2000u) / 4u)

#define MAX_BYTES (1u << 20)

static volatile BYTE *M;
static unsigned long long g_cyc_us;
static int g_stuck;
static DWORD *g_buf;                        /* adres liniowy pożyczonego bufora */
static DWORD g_agp, g_start_mode;
static DWORD g_save[MAX_BYTES / 4];

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }
static inline void W(DWORD r, DWORD v) { *(volatile DWORD *)(M + r) = v; }

static int list_idle(void)
{
    return !(R(R_LSTAT) & 0x100) && (R(R_ENGINE) & 0x80000001u) == 0x80000001u;
}

/* Czeka na koniec listy: pięć odczytów „gotowe” z rzędu, najwyżej 200 ms. */
static int wait_done(void)
{
    unsigned long long t0 = rdtsc();
    int ok = 0;

    while (ok < 5) {
        ok = list_idle() ? ok + 1 : 0;
        if (rdtsc() - t0 > g_cyc_us * 200000) {
            g_stuck = 1;
            return -1;
        }
    }
    return 0;
}

/* Uruchamia n słów z początku bufora (dopełnia NOP-ami do 16 B) i zwraca czas w cyklach
 * od uruchomienia do końca, albo 0 przy przekroczeniu limitu. */
static unsigned long long run_list(DWORD n)
{
    unsigned long long t0;
    DWORD bytes;

    while (n & 3)
        g_buf[n++] = NOP;
    bytes = n * 4;
    if (wait_done())
        return 0;
    /* Bufor AGP jest zapisywany z łączeniem zapisów: operacja z LOCK opróżnia bufory WC. */
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    t0 = rdtsc();
    W(0x236C, 0x10000000u);
    W(0x234C, ((bytes >> 3) - 1) << 13);
    W(0x2350, g_agp);
    W(0x2354, 0);
    W(0x2368, g_start_mode);
    if (wait_done())
        return 0;
    return rdtsc() - t0;
}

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

/* Bufor oryginału, którego nie używa: ani bieżący do zapisu, ani do uruchomienia,
 * ani następny po nich. 0 = OK. */
static int borrow(char *why, int whylen)
{
    BYTE *b = (BYTE *)ORIG_BASE;
    IMAGE_NT_HEADERS *nt;
    DWORD n, size, cur, kick, wptr, i, e = 0;
    BYTE *p;

    if (IsBadReadPtr(b, 0x1000)) {
        wsprintfA(why, "oryginal nie lezy pod %08lx", ORIG_BASE);
        return -1;
    }
    nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != ORIG_TIMESTAMP || nt->OptionalHeader.SizeOfImage != ORIG_IMAGESIZE) {
        wsprintfA(why, "inna wersja oryginalu");
        return -1;
    }
    n = *(DWORD *)(b + RVA_NBUF);
    size = *(DWORD *)(b + RVA_BUFSIZE);
    cur = *(DWORD *)(b + RVA_CURBUF);
    kick = *(DWORD *)(b + RVA_KICKBUF);
    wptr = *(DWORD *)(b + RVA_WRITEPTR);
    p = *(BYTE **)(b + RVA_P);
    if (n < 3 || n > 8 || size < MAX_BYTES || !p) {
        wsprintfA(why, "ring oryginalu: %lu buforow po %lu B", n, size);
        return -1;
    }
    if (cur != kick || wptr != *(DWORD *)(cur + 4)) {
        wsprintfA(why, "ring oryginalu nie jest pusty");
        return -1;
    }
    for (i = 0; i < n; i++) {
        e = ORIG_BASE + RVA_BUFTAB + i * 0x18;
        if (e != cur && e != *(DWORD *)(cur + 0x14))
            break;
    }
    if (i == n)
        return -1;
    g_agp = *(DWORD *)e;
    g_buf = *(DWORD **)(e + 4);
    g_start_mode = (p[0x543] & 2) ? 0xA0001u : 0xA0000u;
    wsprintfA(why, "%lu buforow po %lu KB, pozyczony nr %lu: liniowy %08lx, AGP %08lx, start %05lx",
              n, size >> 10, i, (DWORD)g_buf, g_agp, g_start_mode);
    (void)whylen;
    return 0;
}

static void calibrate(void)
{
    LONGLONG a = now(), b;
    unsigned long long t0 = rdtsc();

    do
        b = now();
    while (us(b - a) < 20000);
    g_cyc_us = (rdtsc() - t0) / us(b - a);
    if (!g_cyc_us)
        g_cyc_us = 1;
}

static int run(const char *tests)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    char why[160];
    const char *t;
    int code = 0;
    DWORD i, g56;

    if (!ring || !ring->mmio || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie new)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    calibrate();
    /* Nasz HAL przestawia oryginał na MMIO przy DriverInit, czyli przy tworzeniu obiektu
     * DirectDraw: bit 18 sprawdzamy dopiero potem. */
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    g56 = *(DWORD *)(ring->g_flat + 0x56);
    out("MMIO %08lx, G+0x56 %08lx, zegar %lu MHz\r\n", ring->mmio, g56, (DWORD)g_cyc_us);
    if (!(g56 & F56_MMIO)) {
        out("oryginal pracuje na listach (G+0x56 bit 18 = 0): istnieje kontekst D3D albo nie tryb new\r\n");
        code = 2;
        goto done;
    }
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) {
        code = 4;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 5;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    /* Blokada ekranu = Win16Mutex: GDI ani inny program nie ruszy układu w trakcie. */
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
    if (borrow(why, sizeof why) < 0) {
        IDirectDrawSurface_Unlock(prim, NULL);
        out("bufor: %s\r\n", why);
        code = 7;
        goto done;
    }
    CopyMemory(g_save, g_buf, MAX_BYTES);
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
    CopyMemory(g_buf, g_save, MAX_BYTES);
    IDirectDrawSurface_Unlock(prim, NULL);

    out("bufor: %s\r\n\r\n", why);
    out("%-30s %8s %8s %10s %9s %9s\r\n", "lista", "pakiety", "slowa", "czas ns", "ns/pakiet", "ns/slowo");
    for (i = 0; i < g_nres; i++)
        out("%-30s %8lu %8lu %10lu %9lu %9lu\r\n", g_res[i].what, g_res[i].count, g_res[i].words,
            g_res[i].ns, g_res[i].ns / g_res[i].count, g_res[i].ns / g_res[i].words);
    if (g_stuck) {
        out("uklad nie skonczyl listy w 200 ms: 0x2370 %08lx, 0x2800 %08lx\r\n", R(R_LSTAT), R(R_ENGINE));
        code = 10;
    }
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (dd)
        IDirectDraw_Release(dd);
    return code;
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
