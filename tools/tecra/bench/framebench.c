/*
 * FRAMEBENCH.EXE: czas układu dla klatki D3D nagranej z gry, w wariantach (tools/tecra/nfs3/mkframe.py, docs/33).
 * Kod własny. Listy przygotowuje Mac; tu dochodzi tylko początek pamięci testu w adresach koloru, Z i tekstur.
 *
 *   FRAMEBENCH plik_wyników plik_list [plik_tekstur]
 *
 * Plik tekstur (mkframe.py z pamięcią karty z gry) trafia za kolor i Z, od bajtu TEXBASE; bez niego tekstury są białe z alfą 1.
 * Własna powierzchnia 2048x3000x16 poza ekranem (kolor, Z, tekstury), pożyczony bufor AGP, blokada ekranu na czas
 * testu i limit 200 ms na listę (agplist.h). Każda lista idzie trzy razy, liczy się najkrótszy czas. Uruchamiać pod
 * strażnikiem GPUWD.EXE. Obraz każdej listy jest porównany z obrazem poprzedniej: liczba innych pikseli, największa
 * różnica każdego bajtu (A R G B, sens ma w 32 bpp) i prostokąt, w którym leżą. Kod wyjścia jak w agplist.h; 20 = zły plik list.
 */
#define PROBE_SIDE 2048
#define PROBE_W 2048
#define PROBE_H 3000
#define MAX_BYTES (3u << 20)
#include "agplist.h"

#define MAXL 64
#define SURF (PROBE_W * PROBE_H * 2u)
#define TEXBASE (3u << 20)                  /* 1024x768x16 kolor i Z; przy 32 bpp tekstury nadal białe */

typedef struct { char name[48]; DWORD nw, nr; } HEAD;

static BYTE *g_file, *g_tex;
static DWORD g_texsize;
static DWORD g_size, g_n, g_done, g_t[MAXL][3], g_check[MAXL];
static HEAD *g_h[MAXL];
static DWORD g_img[3][1024 * 768];
static const char *g_dump;
static struct { DWORD n, max[4], x0, y0, x1, y1, at, was, is; } g_d[2 * MAXL];

static void compare(DWORD i, const DWORD *was, const DWORD *is)
{
    DWORD j, k;

    g_d[i].x0 = g_d[i].y0 = ~0u;
    for (j = 0; j < 1024 * 768; j++) {
        DWORD x = j % 1024, y = j / 1024;
        if (was[j] == is[j])
            continue;
        if (!g_d[i].n++)
            g_d[i].at = j, g_d[i].was = was[j], g_d[i].is = is[j];
        for (k = 0; k < 4; k++) {
            int d = (int)(was[j] >> k * 8 & 0xFF) - (int)(is[j] >> k * 8 & 0xFF);
            if (d < 0)
                d = -d;
            if ((DWORD)d > g_d[i].max[k])
                g_d[i].max[k] = d;
        }
        if (x < g_d[i].x0) g_d[i].x0 = x;
        if (x > g_d[i].x1) g_d[i].x1 = x;
        if (y < g_d[i].y0) g_d[i].y0 = y;
        if (y > g_d[i].y1) g_d[i].y1 = y;
    }
}

static BYTE *read_file(const char *path, DWORD *size)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BYTE *b;
    DWORD r;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    *size = GetFileSize(f, NULL);
    b = VirtualAlloc(NULL, *size + 4, MEM_COMMIT, PAGE_READWRITE);
    if (b && (!ReadFile(f, b, *size, &r, NULL) || r != *size))
        b = NULL;
    CloseHandle(f);
    return b;
}

static int load(const char *path, const char *tex)
{
    DWORD o = 8, i, j;

    g_file = read_file(path, &g_size);
    if (!g_file || g_size < 8 || *(DWORD *)g_file != 0x314D5246u)
        return 0;
    if (tex && (!(g_tex = read_file(tex, &g_texsize)) || g_texsize > SURF - TEXBASE))
        return 0;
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

/* Kolor (pierwsze 1024x768 po 16 bitów) listy i do pliku PRZEDROSTEKnn.IMG. */
static void dump(DWORD i, const DWORD *img)
{
    char path[MAX_PATH];
    HANDLE f;
    DWORD n;

    wsprintfA(path, "%s%02lu.IMG", g_dump, i);
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return;
    WriteFile(f, img, 1024 * 768 * 2, &n, NULL);
    CloseHandle(f);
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
        /* Kolor i Z czyści sama lista. Tekstur listy nie zmieniają, więc wystarczy raz. */
        for (j = 0; j < (g_tex && i ? TEXBASE : SURF) / 4; j++)
            s[j] = 0xFFFFFFFFu;
        for (j = 0; g_tex && !i && j < g_texsize / 4; j++)
            s[TEXBASE / 4 + j] = ((DWORD *)g_tex)[j];
        CopyMemory(g_buf, w, h->nw * 4);
        for (k = 0; k < 3; k++) {
            unsigned long long c = run_list(h->nw);
            if (!c)
                return;
            g_t[i][k] = (DWORD)(c / g_cyc_us);
        }
        for (j = 0; j < 1024 * 768; j++)    /* cały obraz w 32 bpp, w 16 bpp także bufor Z za nim */
            g_check[i] = (g_check[i] ^ (g_img[i & 1][j] = s[j])) * 0x01000193u;
        if (i)
            compare(i, g_img[~i & 1], g_img[i & 1]);
        if (i > 1)
            compare(MAXL + i, g_img[2], g_img[i & 1]);
        if (!i)
            CopyMemory(g_img[2], g_img[0], sizeof g_img[2]);
        if (g_dump)
            dump(i, g_img[i & 1]);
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
        for (k = 0; k < 2; k++) {
            DWORD j = k * MAXL + i;
            if (g_d[j].n)
                out("           inne niz w %s: %lu pikseli, najwyzej A %lu R %lu G %lu B %lu, x %lu-%lu y %lu-%lu, np. %lu,%lu: %08lx -> %08lx\r\n",
                    k ? "pierwszej" : "poprzedniej", g_d[j].n, g_d[j].max[3], g_d[j].max[2], g_d[j].max[1], g_d[j].max[0], g_d[j].x0,
                    g_d[j].x1, g_d[j].y0, g_d[j].y1, g_d[j].at % 1024, g_d[j].at / 1024, g_d[j].was, g_d[j].is);
        }
    }
    if (g_done < g_n)
        out("przerwane na liscie %lu: %s\r\n", g_done, g_h[g_done]->name);
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *in = next_arg(&p), *tex = next_arg(&p);
    int code;

    g_dump = next_arg(&p);

    if (!res || !in || bench_open(res))
        ExitProcess(2);
    code = load(in, tex) ? run(in) : 20;
    out("kod %ld\r\n", (LONG)code);
    bench_close();
    ExitProcess((UINT)code);
}
