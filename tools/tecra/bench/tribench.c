/*
 * TRIBENCH.EXE: ile procesora kosztuje zapis trójkątów listy indeksowanej do listy komend: procedura oryginału obok własnej
 * pętli (tri.c) na tych samych rysowaniach z gry (tools/tecra/nfs3/mktri.py, docs/46, etap 6). Kod własny.
 *
 *   TRIBENCH plik_wyników plik.TRI [szerokość wysokość]     z rozmiarem ekranu: tylko oryginał i filtr pustych trójkątów (docs/48)
 *
 * Układ niczego nie dostaje: słowa idą do pożyczonego bufora AGP, którego nikt nie uruchamia (agplist.h), przy blokadzie
 * ekranu i bez kontekstu D3D. Na czas wywołania oryginału jego wskaźnik zapisu i kilka zmiennych pokazują na dane testu, potem
 * wracają. Każde rysowanie idzie PASSES razy w każdym wariancie, liczy się najkrótszy czas. Najpierw losowe wierzchołki we
 * wszystkich formatach: wynik ma być ten sam słowo w słowo. Kod wyjścia jak w agplist.h; 20 = zły plik, 21 = różnice.
 */
#define MAX_BYTES (1u << 20)
#include "agplist.h"
#include "tri.h"
#include "../../../hal/empty.h"

#define RVA_ILIST  0x48F20u                 /* lista indeksowana: (kontekst, wierzchołek 0, liczba, indeksy) */
#define RVA_UV0    0x5C8ACu                 /* przesunięcia współrzędnych tekstur w wierzchołku */
#define RVA_UV1    0x5C8B0u
#define RVA_EPS    0x5C8B4u                 /* próg pola przy odrzucaniu ścianek (float) */
#define RVA_LISTS  0x5D0F4u                 /* != 0: do listy, 0: przez MMIO */
#define G(rva)     (*(volatile DWORD *)(ORIG_BASE + (rva)))

enum { V_ORIG, V_OWN, V_AHEAD, V_TOUCH, V_BLOCK, V_SSE, V_TURN, V_FILL, V_EMPTY, V_FILTER, NV };
static const char *const k_name[NV] = { "oryginal", "wlasna", "wlasna + prefetch", "wlasna, najpierw odczyt",
                                        "wlasna, odczyt blokami", "wlasna SSE (movntps)",
                                        "wlasna + obrot wierzcholkow", "sam zapis tylu slow (rep stosd)",
                                        "filtr pustych + oryginal", "sam filtr pustych" };
enum { M_WARM, M_CULL, M_COLD, NM };
static const char *const k_mode[NM] = { "wierzcholki w pamieci podrecznej", "to samo, odrzucanie CCW", "wierzcholki poza pamiecia podreczna" };
#define PASSES 7
#define MAXD   2048

typedef struct { DWORD fmt, cmd, stride, nv, nt, nw, fvf, pad; } DRAW;
static DRAW *g_d[MAXD];
static DWORD g_n, g_tris, g_best[NM][NV][MAXD], g_words[NM][NV], g_bad, g_combos, g_badfmt[8];
static DWORD g_ctx[0x800 / 4];
static DWORD g_keep[6];
static const DWORD k_keep[6] = { RVA_WRITEPTR, RVA_UV0, RVA_UV1, RVA_EPS, RVA_LISTS, 0x5D0F0u };
static int g_kept;
static DWORD g_a[MAX_BYTES / 4], g_b[MAX_BYTES / 4];
static volatile DWORD g_sink;
static int g_only;
static DWORD g_scrw = 640, g_scrh = 480, g_removed;
static BYTE g_cmd[6 * 65536 + 16], g_cmd2[6 * 65536 + 16];


#define PUT8(o, v) do { const uint32_t *s_ = (const uint32_t *)(v); uint32_t q_ = s_[0], r_ = s_[1]; \
        (o)[0] = q_; (o)[1] = r_; q_ = s_[2]; r_ = s_[3]; (o)[2] = q_; (o)[3] = r_; q_ = s_[4]; r_ = s_[5]; \
        (o)[4] = q_; (o)[5] = r_; q_ = s_[6]; r_ = s_[7]; (o)[6] = q_; (o)[7] = r_; (o) += 8; } while (0)

#define TRI_TYPE static uint32_t *
#define TRI_FN list_ahead
#define TRI_AHEAD(i) __asm__ __volatile__("prefetchnta (%0); prefetchnta (%1); prefetchnta (%2)" :: \
                         "r"(vb + (i)[9] * stride), "r"(vb + (i)[10] * stride), "r"(vb + (i)[11] * stride))
#define TRI_PUT(o, v) PUT8(o, v)
#include "tri.inc"
#undef TRI_AHEAD

/* Najpierw po jednym odczycie z każdej linii trzech wierzchołków, dopiero potem zapis: brak w L1 w środku zapisu zajmuje bufor, w
 * którym zbierają się zapisy do AGP, i rozbija serię na małe transakcje. */
#define TRI_TYPE static uint32_t *
#define TRI_FN list_touch
#define TRI_FIRST(a, b, c) (void)(*(const volatile uint32_t *)(a), *(const volatile uint32_t *)((a) + 28), \
                                  *(const volatile uint32_t *)(b), *(const volatile uint32_t *)((b) + 28), \
                                  *(const volatile uint32_t *)(c), *(const volatile uint32_t *)((c) + 28))
#define TRI_PUT(o, v) PUT8(o, v)
#include "tri.inc"

/* Po 24 trójkąty: cały blok wierzchołków do L1, potem zapis. */
static uint32_t *list_block(uint32_t *out, const TRI *t, const uint16_t *idx, uint32_t n)
{
    while (n) {
        uint32_t k = n < 24 ? n : 24, i;
        for (i = 0; i < k * 3; i++) {
            const uint8_t *v = t->vtx + idx[i] * t->stride;
            __asm__ __volatile__("prefetchnta (%0); prefetchnta 28(%0)" :: "r"(v));
        }
        out = list_touch(out, t, idx, k);
        idx += k * 3, n -= k;
    }
    return out;
}
#undef TRI_FIRST

#define TRI_TURN
#define TRI_TYPE static uint32_t *
#define TRI_FN list_turn
#define TRI_PUT(o, v) PUT8(o, v)
#include "tri.inc"
#undef TRI_TURN

/* Kawałkami po 16 trójkątów do pamięci podręcznej, stamtąd całymi liniami po 32 B prosto do AGP. */
static uint32_t *list_sse(uint32_t *out, const TRI *t, const uint16_t *idx, uint32_t n)
{
    static uint32_t raw[(16 * TRI_MAX + 32)];
    uint32_t *s = (uint32_t *)(((DWORD)raw + 31) & ~31u), at = (DWORD)out >> 2 & 7, i, lines;

    out -= at;
    for (i = at; i--; )
        s[i] = 0;
    i = at;                                 /* słowa przed pierwszym własnym: zapisywane osobno */
    while (n) {
        DWORD k = n < 16 ? n : 16, have = (DWORD)(tri_list(s + at, t, idx, k) - s), j = 0;
        if (i && have >= 8) {
            for (j = i; j < 8; j++)
                out[j] = s[j];
            i = 0, j = 8;
        }
        if (!i) {
            const uint32_t *f = s + j;
            uint32_t *d = out + j;
            for (lines = (have - j) >> 3; lines; lines--, f += 8, d += 8)
                __asm__ __volatile__("movaps (%1), %%xmm0; movaps 16(%1), %%xmm1; movntps %%xmm0, (%0); movntps %%xmm1, 16(%0)"
                                     :: "r"(d), "r"(f) : "memory");
            j = (DWORD)(f - s);
            for (at = 0; j + at < have; at++)
                s[at] = f[at];
            out = d;
        } else {
            at = have;
        }
        idx += k * 3;
        n -= k;
    }
    for (; i < at; i++)
        out[i] = s[i];
    return out + at;
}

static void setup(TRI *t, const DRAW *d, DWORD cull, float eps)
{
    TRIFMT f;

    f.fmt = d->fmt, f.cmd = d->cmd;
    f.rhw = 12, f.diff = 16, f.spec = 20, f.uv0 = 24, f.uv1 = 32;
    t->vtx = (BYTE *)(d + 1);
    t->stride = d->stride;
    t->cull = cull;
    t->eps = eps;
    if (!tri_setup(t, &f))
        t->words = 0;
}

/* Pola kontekstu, które czyta procedura listy, i indeks funkcji trójkąta: 1 kolor, 2 specular, 4 z, 8 tekstura, 16 rhw. */
static void context(DWORD fmt, DWORD cmd, DWORD fvf, DWORD stride, DWORD cull, int rhw, DWORD spec, DWORD uv0, DWORD uv1, float eps)
{
    g_ctx[0x3E0 / 4] = stride;
    g_ctx[0x3E4 / 4] = ~0u;
    g_ctx[0x38 / 4] = (fmt & TRI_DIFF ? 1 : 0) | (fmt & TRI_SPEC ? 2 : 0) | (fmt & TRI_Z ? 4 : 0) | (fmt & TRI_UV0 ? 8 : 0) | (rhw ? 16 : 0);
    g_ctx[0x4E8 / 4] = fmt & ~0x20u;
    g_ctx[0x4EC / 4] = cmd;
    g_ctx[0x44C / 4] = cull;
    g_ctx[0x3E8 / 4] = fvf;
    g_ctx[0x3D8 / 4] = spec;
    G(RVA_UV0) = uv0;
    G(RVA_UV1) = uv1;
    *(volatile float *)(ORIG_BASE + RVA_EPS) = eps;
}

static DWORD *original(DWORD *o, const void *v, DWORD n, const WORD *idx)
{
    G(RVA_WRITEPTR) = (DWORD)o;
    ((void (__cdecl *)(void *, const void *, DWORD, const WORD *))(ORIG_BASE + RVA_ILIST))(g_ctx, v, n, idx);
    return (DWORD *)G(RVA_WRITEPTR);
}

static void keep(int back)
{
    DWORD i;

    for (i = 0; i < 6; i++) {
        if (back)
            G(k_keep[i]) = g_keep[i];
        else
            g_keep[i] = G(k_keep[i]);
    }
    g_kept = !back;
}

/* Błąd w trakcie: zmienne oryginału muszą wrócić, zanim proces zniknie. */
static LONG WINAPI crash(EXCEPTION_POINTERS *e)
{
    if (g_kept)
        keep(1);
    out("wyjatek %08lx pod %08lx\r\n", e->ExceptionRecord->ExceptionCode, (DWORD)e->ExceptionRecord->ExceptionAddress);
    bench_close();
    ExitProcess(30);
    return 0;
}

static DWORD rnd(void)
{
    static DWORD x = 2463534242u;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return x;
}

/* Losowe trójkąty we wszystkich formatach, odrzucaniu i składzie wierzchołka: oryginał i własna pętla do zwykłej pamięci. */
static void formats(void)
{
    static DWORD v[64 * 10];
    static WORD idx[300 * 3];
    DWORD c, i;

    for (c = 0; c < 64 * 3 * 4; c++) {
        DWORD fmt = 0x434020u | (c & 1 ? TRI_Z : 0) | (c & 2 ? TRI_SPEC : 0) | (c & 4 ? TRI_DIFF : 0) | (c & 8 ? TRI_UV0 : 0);
        DWORD two = c >> 5 & 1, cull = 1 + (c >> 6) % 3, has = (c >> 6) / 3, cmd = 0x680081u, fvf, o = 16;
        DWORD *ea, *eb;
        float eps = c & 8 ? 0.f : 3.f;
        TRIFMT f;
        TRI t;

        if (two && !(c & 8))
            continue;
        if (two)
            fmt |= TRI_UV1, cmd |= 0x10;
        fvf = 4 | (has & 1 ? 0x40 : 0) | (has & 2 ? 0x80 : 0) | 0x200;
        f.fmt = fmt, f.cmd = cmd;
        f.rhw = c & 16 ? 12 : TRI_NONE;
        f.diff = has & 1 ? (LONG)o : TRI_NONE, o += has & 1 ? 4 : 0;
        f.spec = has & 2 ? (LONG)o : TRI_NONE, o += has & 2 ? 4 : 0;
        f.uv0 = o, f.uv1 = o + 8;
        for (i = 0; i < 64 * 10; i++)
            v[i] = rnd();
        for (i = 0; i < 64; i++) {
            float *p = (float *)((BYTE *)v + i * 40);
            p[0] = (float)(LONG)(rnd() % 64), p[1] = (float)(LONG)(rnd() % 64);
        }
        for (i = 0; i < 900; i++)
            idx[i] = rnd() % 64;
        for (i = 3; i < 900; i += 3)
            if (rnd() % 3) {
                DWORD a = rnd() % 3, b = (a + 1 + rnd() % 2) % 3, p = rnd() % 3, q = (p + 1 + rnd() % 2) % 3;
                idx[i + p] = idx[i - 3 + a], idx[i + q] = idx[i - 3 + b];
            }
        context(fmt, cmd, fvf, 40, cull, f.rhw >= 0, f.spec >= 0 ? f.spec : 0, f.uv0, f.uv1, eps);
        ea = original(g_a, v, 300, idx);
        t.vtx = (BYTE *)v, t.stride = 40, t.cull = cull, t.eps = eps;
        g_combos++;
        if (!tri_setup(&t, &f)) {
            eb = g_b;
        } else {
            g_b[0] = 0xFF800000u | fmt;
            eb = (DWORD *)tri_list((uint32_t *)g_b + 1, &t, idx, 300);
        }
        for (i = 0; ea - g_a == eb - g_b && i < (DWORD)(ea - g_a) && g_a[i] == g_b[i]; i++)
            ;
        if (ea - g_a != eb - g_b || i != (DWORD)(ea - g_a)) {
            if (!g_bad++)
                g_badfmt[0] = c, g_badfmt[1] = i, g_badfmt[2] = g_a[i], g_badfmt[3] = g_b[i], g_badfmt[4] = ea - g_a, g_badfmt[5] = eb - g_b;
        }
    }
}

/* Palety: 256 wpisów z zimnej pamięci do AGP w 16 porcjach z nagłówkiem, jak przy zmianie tekstury w oryginale. */
enum { P_ORIG, P_AHEAD, P_BOTH, P_WARM, NP };
static const char *const k_pal[NP] = { "rep movsl po 16 (jak oryginal)", "to samo po prefetch calej palety", "prefetch i kopiowanie bez rep",
                                       "rep movsl, paleta juz w pamieci podrecznej" };
#define NPAL 512
static DWORD g_pal[NPAL][260], g_paltime[NP];
static BYTE g_evict[1 << 20];

static void palettes(void)
{
    DWORD p, v, i, j, s = 0;

    for (v = 0; v < NP; v++)
        g_paltime[v] = ~0u;
    for (p = 0; p < 4; p++)
        for (v = 0; v < NP; v++) {
            unsigned long long sum = 0, t0;
            for (i = 0; i < sizeof g_evict; i += 32)
                s += g_evict[i];
            for (i = 0; i < NPAL; i++) {
                const DWORD *q = g_pal[i];
                DWORD *o = g_buf + (i & 127) * 320;
                if (v == P_WARM)
                    for (j = 0; j < 256; j += 8)
                        s += ((volatile DWORD *)q)[j];
                t0 = rdtsc();
                if (v == P_AHEAD || v == P_BOTH)
                    for (j = 0; j < 256; j += 8)
                        __asm__ __volatile__("prefetchnta (%0)" :: "r"(q + j));
                for (j = 0; j < 256; j += 16, o += 19) {
                    o[0] = REG(0x2CBC), o[1] = j, o[2] = BURST(0x2CC0, 16);
                    if (v == P_BOTH) {
                        DWORD k;
                        for (k = 0; k < 16; k += 4) {
                            DWORD a = q[j + k], b = q[j + k + 1], c = q[j + k + 2], d = q[j + k + 3];
                            o[3 + k] = a, o[4 + k] = b, o[5 + k] = c, o[6 + k] = d;
                        }
                    } else {
                        DWORD n = 16;
                        const DWORD *f = q + j;
                        DWORD *d = o + 3;
                        __asm__ __volatile__("rep movsl" : "+S"(f), "+D"(d), "+c"(n) :: "memory");
                    }
                }
                sum += rdtsc() - t0;
            }
            i = (DWORD)(sum * 100 / g_cyc_us / NPAL);
            if (i < g_paltime[v])
                g_paltime[v] = i;
        }
    g_sink = s;
}

/* Całe strumienie, jak w GTA III: guard czyta wierzchołki, potem palety strumienia pobiera się z wyprzedzeniem (albo nie), a na
 * końcu oryginał na zmianę wysyła paletę i trójkąty. Czas na paletę, razem z całą resztą. */
#define NHINT 7
#define NBATCH 7
#define SV 900u                             /* bajty wierzchołków na paletę, tak jak na skraju miasta w GTA III */
static const char *const k_hint[NHINT] = { "bez", "nta", "t0", "nta po dotknieciu", "t0 po dotknieciu", "t1 po dotknieciu", "sam odczyt" };
static const DWORD k_batch[NBATCH] = { 1, 4, 16, 48, 96, 160, 256 };
static DWORD g_stream[NHINT][NBATCH];
static WORD g_order[NPAL];
static BYTE g_sv[NPAL * SV];

/* Pentium III pomija pobranie, gdy strony nie ma w TLB: najpierw zwykły odczyt z każdej strony palety. */
#define TOUCH() (s += ((volatile DWORD *)q)[0] + ((volatile DWORD *)q)[255])
#define FETCH(h) do { DWORD k_; for (k_ = 0; k_ < 256; k_ += 8) __asm__ __volatile__(h " (%0)" :: "r"(q + k_)); } while (0)
static void streams(void)
{
    DWORD p, h, b, i, j, k, n, s = 0;

    for (i = 0; i < NPAL; i++)
        g_order[i] = (WORD)i;
    for (i = NPAL - 1; i; i--) {
        WORD x = g_order[i];
        g_order[i] = g_order[j = rnd() % (i + 1)], g_order[j] = x;
    }
    for (h = 0; h < NHINT; h++)
        for (b = 0; b < NBATCH; b++)
            g_stream[h][b] = ~0u;
    for (p = 0; p < 4; p++)
        for (b = 0; b < NBATCH; b++)
            for (h = 0; h < NHINT; h++) {
                unsigned long long t0;
                for (i = 0; i < sizeof g_evict; i += 32)
                    s += g_evict[i];
                t0 = rdtsc();
                for (i = 0; i < NPAL; i += n) {
                    n = NPAL - i < k_batch[b] ? NPAL - i : k_batch[b];
                    for (j = 0; j < n * SV; j += 32)
                        s += g_sv[i * SV + j];
                    for (k = 0; k < n; k++) {
                        const DWORD *q = g_pal[g_order[i + k]];
                        switch (h) {
                        case 1: FETCH("prefetchnta"); break;
                        case 2: FETCH("prefetcht0"); break;
                        case 3: TOUCH(); FETCH("prefetchnta"); break;
                        case 4: TOUCH(); FETCH("prefetcht0"); break;
                        case 5: TOUCH(); FETCH("prefetcht1"); break;
                        case 6:
                            for (j = 0; j < 256; j += 8)
                                s += ((volatile DWORD *)q)[j];
                            break;
                        }
                    }
                    for (k = 0; k < n; k++) {
                        const DWORD *q = g_pal[g_order[i + k]], *f;
                        DWORD *o = g_buf + ((i + k) & 127) * 1024, *d, c;
                        for (j = 0; j < 256; j += 16, o += 19) {
                            o[0] = REG(0x2CBC), o[1] = j, o[2] = BURST(0x2CC0, 16);
                            f = q + j, d = o + 3, c = 16;
                            __asm__ __volatile__("rep movsl" : "+S"(f), "+D"(d), "+c"(c) :: "memory");
                        }
                        f = (DWORD *)(g_sv + (i + k) * SV), d = o, c = SV / 4;
                        __asm__ __volatile__("rep movsl" : "+S"(f), "+D"(d), "+c"(c) :: "memory");
                    }
                }
                i = (DWORD)((rdtsc() - t0) * 100 / g_cyc_us / NPAL);
                if (i < g_stream[h][b])
                    g_stream[h][b] = i;
            }
    g_sink = s;
}

static void execute(const char *tests)
{
    DWORD m, p, v, i, j, pos;
    TRI t;

    (void)tests;
    (void)run_list;                         /* z agplist.h; tu układ nic nie dostaje */
    keep(0);
    G(RVA_LISTS) = 1;
    if (!g_only) {
        formats();
        palettes();
        streams();
    }
    for (i = 0; i < NM * NV * MAXD; i++)
        ((DWORD *)g_best)[i] = ~0u;
    for (m = 0; m < NM; m++)
        for (p = 0; p < PASSES; p++)
            for (v = 0; v < NV; v++) {
                if (g_only && v != V_ORIG && v < V_EMPTY)
                    continue;
                g_words[m][v] = 0;
                for (pos = i = 0; i < g_n; i++) {
                    DRAW *d = g_d[i];
                    const BYTE *vt = (BYTE *)(d + 1);
                    const WORD *idx = (WORD *)(vt + d->nv * d->stride);
                    DWORD cull = m == M_CULL ? 3 : 1, *o, *e, need = d->nt * (1 + 3 * d->stride / 4) + 1, c;
                    unsigned long long t0;

                    if (need * 4 > MAX_BYTES)
                        continue;
                    if ((pos + need) * 4 > MAX_BYTES)
                        pos = 0;
                    o = g_buf + pos;
                    if (m != M_COLD) {
                        DWORD s = 0;
                        for (j = 0; j < d->nv * d->stride + d->nt * 6; j += 32)
                            s += vt[j];
                        g_sink = s;
                    }
                    setup(&t, d, cull, 0.f);
                    if (!t.words)
                        continue;
                    context(d->fmt, d->cmd, d->fvf, d->stride, cull, 1, 20, 24, 32, 0.f);
                    if (v >= V_EMPTY) {         /* polecenie INDEXEDTRIANGLELIST2, jak od runtime'u */
                        *(DWORD *)g_cmd = 26 | d->nt << 16;
                        *(WORD *)(g_cmd + 4) = 0;
                        CopyMemory(g_cmd + 6, idx, d->nt * 6);
                    }
                    t0 = rdtsc();
                    if (v == V_ORIG) {
                        e = original(o, vt, d->nt, idx);
                    } else if (v >= V_EMPTY) {
                        static DP2WALK w;
                        DP2IN in = { g_cmd, 6 + d->nt * 6, vt, d->nv, d->stride, NULL, NULL };
                        EMPTYIN ei = { g_scrw, g_scrh, 1 };
                        EMPTYOUT eo;
                        int k;
                        w.flags = DP2_DRAW | DP2_TRI, w.refs = d->nt * 3;
                        k = empty_drop(&in, &ei, &w, g_cmd2, sizeof g_cmd2, &eo);
                        e = o;
                        if (v == V_EMPTY && k != DP2_CHANGED)
                            e = original(o, vt, d->nt, (const WORD *)(g_cmd + 6));
                        else if (v == V_EMPTY && eo.len)
                            e = original(o, vt, (eo.len - 6) / 6, (const WORD *)(eo.cmd + 6));
                        if (!m && !p && v == V_EMPTY && k == DP2_CHANGED)
                            g_removed += eo.tris;
                    } else if (v == V_FILL) {
                        DWORD n = d->nw + 1, *q = o;
                        __asm__ __volatile__("rep stosl" : "+D"(q), "+c"(n) : "a"(NOP) : "memory");
                        e = q;
                    } else {
                        uint32_t *q = (uint32_t *)o;
                        *q++ = 0xFF800000u | d->fmt;
                        q = !(t.straight && t.words == 8) || v == V_OWN ? tri_list(q, &t, idx, d->nt)
                            : v == V_AHEAD ? list_ahead(q, &t, idx, d->nt - (d->nt > 3 ? 3 : 0))
                            : v == V_TOUCH ? list_touch(q, &t, idx, d->nt) : v == V_BLOCK ? list_block(q, &t, idx, d->nt)
                            : v == V_SSE ? list_sse(q, &t, idx, d->nt) : list_turn(q, &t, idx, d->nt);
                        if (v == V_AHEAD && t.straight && t.words == 8 && d->nt > 3)
                            q = tri_list(q, &t, idx + (d->nt - 3) * 3, 3);
                        e = (DWORD *)q;
                    }
                    c = (DWORD)(rdtsc() - t0);
                    if (c < g_best[m][v][i])
                        g_best[m][v][i] = c;
                    pos = e - g_buf;
                    g_words[m][v] += e - o;
                }
            }
    keep(1);
}

static void report(void)
{
    static const DWORD lim[] = { 5, 20, 100, ~0u };
    DWORD m, v, i, k;

    out("formaty: %lu zestawow po 300 trojkatow, innych niz oryginal %lu\r\n", g_combos, g_bad);
    if (g_bad)
        out("  pierwszy: zestaw %lx, slowo %lu: %08lx, wlasna %08lx, dlugosci %lu i %lu\r\n", g_badfmt[0], g_badfmt[1], g_badfmt[2],
            g_badfmt[3], g_badfmt[4], g_badfmt[5]);
    out("paleta 256 wpisow do AGP:");
    for (v = 0; v < NP; v++)
        out("%s %lu,%02lu us %s", v ? "," : "", g_paltime[v] / 100, g_paltime[v] % 100, k_pal[v]);
    out("\r\nstrumien (odczyt wierzcholkow, pobranie palet, wyslanie palet i trojkatow), us na palete:\r\n palet w strumieniu");
    for (k = 0; k < NBATCH; k++)
        out(" %6lu", k_batch[k]);
    for (v = 0; v < NHINT; v++) {
        out("\r\n %-18s", k_hint[v]);
        for (k = 0; k < NBATCH; k++)
            out(" %3lu,%02lu", g_stream[v][k] / 100, g_stream[v][k] % 100);
    }
    if (!g_n) {
        out("\r\n");
        return;
    }
    out("\r\nrysowan %lu, trojkatow %lu, pustych %lu (ekran %lux%lu)\r\n", g_n, g_tris, g_removed, g_scrw, g_scrh);
    for (m = 0; m < NM; m++) {
        out("\r\n%s\r\n", k_mode[m]);
        for (v = 0; v < NV; v++) {
            if (g_only && v != V_ORIG && v < V_EMPTY)
                continue;
            unsigned long long all = 0, part[4] = { 0, 0, 0, 0 };
            DWORD tr[4] = { 0, 0, 0, 0 };
            for (i = 0; i < g_n; i++)
                if (g_best[m][v][i] != ~0u) {
                    all += g_best[m][v][i];
                    for (k = 0; g_d[i]->nt > lim[k]; k++)
                        ;
                    part[k] += g_best[m][v][i], tr[k] += g_d[i]->nt;
                }
            out("%7lu us  slow %7lu  ns na trojkat:", (DWORD)(all / g_cyc_us), g_words[m][v]);
            for (k = 0; k < 4; k++)
                out(" %5lu", tr[k] ? (DWORD)(part[k] * 1000 / g_cyc_us / tr[k]) : 0);
            out("  %s\r\n", k_name[v]);
        }
    }
    out("(ns na trojkat w rysowaniach do 5, do 20, do 100 i dluzszych)\r\n");
}

static int load(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, r, o = 8, i, j;
    BYTE *b;

    if (f == INVALID_HANDLE_VALUE)
        return 0;
    size = GetFileSize(f, NULL);
    b = VirtualAlloc(NULL, size + 64, MEM_COMMIT, PAGE_READWRITE);
    r = 0;
    if (!b || !ReadFile(f, b, size, &r, NULL) || r != size || size < 8 || *(DWORD *)b != 0x31495254u)
        return 0;
    CloseHandle(f);
    g_n = ((DWORD *)b)[1];
    if (!g_n || g_n > MAXD)
        return 0;
    for (i = 0; i < g_n; i++) {
        DRAW *d = (DRAW *)(b + o);
        WORD *x;
        DWORD room = size - o;
        if (room < sizeof *d || d->stride < 32 || d->stride > 40 || (d->stride & 3) || !d->nt || d->nt > 65535 || !d->nv || d->nv > 65535
            || d->nw > d->nt * TRI_MAX
            || sizeof *d + d->nv * d->stride + ((d->nt * 3 + 1) & ~1u) * 2 + d->nw * 4 > room)
            return 0;
        x = (WORD *)((BYTE *)(d + 1) + d->nv * d->stride);
        for (j = 0; j < d->nt * 3; j++)
            if (x[j] >= d->nv)
                return 0;
        g_d[i] = d;
        g_tris += d->nt;
        o += sizeof *d + d->nv * d->stride + ((d->nt * 3 + 1) & ~1u) * 2 + d->nw * 4;
    }
    return 1;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *in = next_arg(&p), *w = next_arg(&p), *h = next_arg(&p);
    int code;

    if (!res || !in || bench_open(res))
        ExitProcess(2);
    if (w && h) {
        g_only = 1;
        for (g_scrw = 0; *w >= '0' && *w <= '9'; w++)
            g_scrw = g_scrw * 10 + (DWORD)(*w - '0');
        for (g_scrh = 0; *h >= '0' && *h <= '9'; h++)
            g_scrh = g_scrh * 10 + (DWORD)(*h - '0');
    }
    SetUnhandledExceptionFilter(crash);
    code = (in[0] == '-' && !in[1]) || load(in) ? run(in) : 20;     /* "-": tylko palety */
    if (!code && g_bad)
        code = 21;
    out("kod %ld\r\n", (LONG)code);
    bench_close();
    ExitProcess((UINT)code);
}
