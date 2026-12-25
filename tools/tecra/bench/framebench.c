/*
 * FRAMEBENCH.EXE: czas układu dla klatki D3D nagranej z gry, w wariantach (tools/tecra/nfs3/mkframe.py, docs/33).
 * Kod własny. Listy przygotowuje Mac; tu dochodzi tylko początek pamięci testu w adresach koloru, Z i tekstur.
 *
 *   FRAMEBENCH plik_wyników plik_list
 *
 * Własna powierzchnia 1920x1920x16 poza ekranem (kolor, Z, tekstury), pożyczony bufor AGP, blokada ekranu na czas
 * testu i limit 200 ms na listę (agplist.h). Każda lista idzie trzy razy, liczy się najkrótszy czas. Uruchamiać pod
 * strażnikiem GPUWD.EXE. Kod wyjścia jak w agplist.h; 20 = zły plik list.
 */
#define PROBE_SIDE 1920
#include "agplist.h"

#define MAXL 64
#define SURF (PROBE_SIDE * PROBE_SIDE * 2u)

typedef struct { char name[48]; DWORD nw, nr; } HEAD;

static BYTE *g_file;
static DWORD g_size, g_n, g_done, g_t[MAXL][3], g_check[MAXL];
static HEAD *g_h[MAXL];

static int load(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD r, o = 8, i, j;

    if (f == INVALID_HANDLE_VALUE)
        return 0;
    g_size = GetFileSize(f, NULL);
    g_file = VirtualAlloc(NULL, g_size + 4, MEM_COMMIT, PAGE_READWRITE);
    if (!g_file || !ReadFile(f, g_file, g_size, &r, NULL) || r != g_size || g_size < 8 || *(DWORD *)g_file != 0x314D5246u) {
        CloseHandle(f);
        return 0;
    }
    CloseHandle(f);
    g_n = ((DWORD *)g_file)[1];
    if (g_n > MAXL)
        return 0;
    for (i = 0; i < g_n; i++) {
        HEAD *h = (HEAD *)(g_file + o);
        DWORD *w, *rel;
        if (o + sizeof *h > g_size || h->nw > MAX_BYTES / 4 - 4 || h->nr > h->nw)
            return 0;
        if (o + sizeof *h + (h->nw + h->nr) * 4 > g_size)
            return 0;
        w = (DWORD *)(h + 1);
        rel = w + h->nw;
        for (j = 0; j < h->nr; j++)         /* adresy względne muszą się mieścić w powierzchni testu */
            if ((rel[j] & 0x0FFFFFFFu) >= h->nw
                || ((w[rel[j] & 0x0FFFFFFFu] & (rel[j] >> 28 ? 0x3FFFFFu : 0xFFFFFFFFu)) << (rel[j] >> 28)) >= SURF)
                return 0;
        g_h[i] = h;
        o += sizeof *h + (h->nw + h->nr) * 4;
    }
    return 1;
}

static void execute(const char *tests)
{
    volatile DWORD *s = target.lpSurface;
    DWORD i, j, k;

    (void)tests;
    g_poll_gap_us = 5;
    for (i = 0; i < g_n; i++) {
        HEAD *h = g_h[i];
        DWORD *w = (DWORD *)(h + 1), *rel = w + h->nw;

        for (j = 0; j < h->nr; j++)
            w[rel[j] & 0x0FFFFFFFu] += target_off >> (rel[j] >> 28);
        for (j = 0; j < SURF / 4; j++)      /* kolor i Z czyści sama lista; tekstury białe z alfą 1 */
            s[j] = 0xFFFFFFFFu;
        CopyMemory(g_buf, w, h->nw * 4);
        for (k = 0; k < 3; k++) {
            unsigned long long c = run_list(h->nw);
            if (!c)
                return;
            g_t[i][k] = (DWORD)(c / g_cyc_us);
        }
        for (j = 0; j < 1024 * 768; j++)    /* cały obraz w 32 bpp, w 16 bpp także bufor Z za nim */
            g_check[i] = (g_check[i] ^ s[j]) * 0x01000193u;
        g_done = i + 1;
    }
}

static void report(void)
{
    DWORD i, k;

    for (i = 0; i < g_done; i++) {
        DWORD b = g_t[i][0];
        for (k = 1; k < 3; k++)
            if (g_t[i][k] < b)
                b = g_t[i][k];
        out("%6lu us  (%lu %lu %lu)  slow %lu  suma %08lx  %s\r\n", b, g_t[i][0], g_t[i][1], g_t[i][2], g_h[i]->nw,
            g_check[i], g_h[i]->name);
    }
    if (g_done < g_n)
        out("przerwane na liscie %lu: %s\r\n", g_done, g_h[g_done]->name);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *in = next_arg(&p);
    int code;

    if (!res || !in || bench_open(res))
        ExitProcess(2);
    code = load(in) ? run(in) : 20;
    out("kod %ld\r\n", (LONG)code);
    bench_close();
    ExitProcess((UINT)code);
}
