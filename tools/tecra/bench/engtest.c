/*
 * ENGTEST.EXE: eksperymenty z silnikiem 2D przez MMIO, pytania etapu N1 z
 * docs/06-new-hal-mode.md. Kod własny; rejestry według opisu w docs/03 i docs/06.
 *
 *   ENGTEST [plik_wyników] [testy]
 *
 * Wyniki domyślnie w C:\TRIDTEST\ENGTEST.TXT. Testy to litery (domyślnie "abcdge"):
 *   a  odczyt rejestrów silnika (czy wracają zapisane wartości)
 *   b  przebieg 0x2800, 0x2120 i 0x2370 w trakcie wypełnienia 512x256
 *   c  kopia w obrębie jednej powierzchni z nakładaniem, cztery kierunki
 *   d  wypełnienia i kopie bez dodatkowych blitów 1x1, sprawdzone odczytem
 *   g  druga operacja zaprogramowana po samym bicie 31 rejestru 0x2800, gdy silnik
 *      jeszcze pracuje (tak czeka oryginał w trybie MMIO): czy obie wychodzą dobrze
 *   e  zapis do 0x216C tej samej wartości (początek obrazu 0): przebieg 0x2120 bit 2
 *   h  to samo przy zgaszonym i zapalonym bicie 2 rejestru CRTC 0x51 (NOVSYNC u oryginału);
 *      CR51 wraca potem do stanu zastanego
 *   f  druga operacja bez żadnego czekania (ryzyko zawieszenia; tylko jawnie)
 *   q  kolejka zapisów w pamięci karty, jak „Command List Control Unit” z datasheetu
 *      CyberBlade i1 (VT8601A): .drv włącza ją bez DirectDraw (0x2F00 adres/16, 0x2F04
 *      rozmiar/16 - 1, 0x2F08, bit 22 rejestru 0x2C04, GR2A bit 0), z DirectDraw wyłącza.
 *      Test włącza ją na chwilę, zleca operacje bez czekania i sprawdza wynik odczytem;
 *      potem przywraca zastane 0x2C04 i GR2A. Tylko jawnie
 *   s  koszt wąskich kopii a pitch (docs/11, skalowanie Tibii 7.6): przez kolejkę jak w q
 *      serie kopii kolumn o szerokości w i wysokości h przy pitchach źródła i celu podanych
 *      wprost (powierzchnie widziane z innym pitchem niż mają), czas do bezczynności i ns na
 *      wiersz kopii. Bez sprawdzania obrazu (to tylko pomiar). Tylko jawnie
 *   p  postęp kolejki: przez kolejkę 32 wypełnienia 512x32 w różnych kolorach i miejscach,
 *      potem odczyty 0x2138, 0x2140, 0x2150, 0x2158, 0x2F00-0x2F3C, 0x2120 i 0x2800 aż do
 *      bezczynności; zapisuje każdą zmianę (czy któryś rejestr pokazuje, dokąd doszła
 *      kolejka). Na koniec sprawdza wypełnienia odczytem. Tylko jawnie
 *
 * Adresy MMIO, framebuffera i G bierze z pamięci współdzielonej pośrednika HAL-a
 * (tryb measure albo new), więc wymaga naszego trid9910.dll. Działa w oknie, na dwóch
 * powierzchniach 512x256 w pamięci karty, tylko przy pulpicie w 16 bpp. Każdy test idzie
 * pod blokadą powierzchni ekranu: DirectDraw trzyma wtedy Win16Mutex, więc GDI nie
 * programuje silnika w tym samym czasie. W trakcie blokady tylko RDTSC i pamięć;
 * wyniki trafiają do pliku po jej zwolnieniu.
 *
 * Kod wyjścia: 0 = OK, 1-9 błąd przygotowania, 10 = silnik nie wrócił do bezczynności.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define SW 512
#define SH 256

#define R_STATUS 0x2120
#define R_CMD    0x2124
#define R_FLAGS  0x2128
#define R_DSTXY  0x2138
#define R_SRCXY  0x213C
#define R_SIZE   0x2140
#define R_DST    0x2150
#define R_SRC    0x2154
#define R_FG     0x2158
#define R_BG     0x215C
#define R_START  0x216C
#define R_LIST   0x2370
#define R_ENGINE 0x2800

/* Bezczynność wg trid9910.drv: 0x2800 & 0xC1FF77FF == 0x80AA02FF (docs/03). */
#define IDLE_MASK 0xC1FF77FFu
#define IDLE_WANT 0x80AA02FFu

static volatile BYTE *M;
static DWORD g_extra;                     /* bity 16 i 17 słowa komendy (z G+0x5E) */
static unsigned long long g_cyc_us;       /* cykle RDTSC na mikrosekundę */
static int g_stuck;                       /* silnik nie wrócił do bezczynności */

typedef struct SURF {
    LPDIRECTDRAWSURFACE s;
    WORD *p;                              /* adres liniowy */
    DWORD off, pitch;                     /* offset od framebuffera, pitch w bajtach */
} SURF;

static SURF s1, s2;

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }
static inline void W(DWORD r, DWORD v) { *(volatile DWORD *)(M + r) = v; }

static DWORD surf_reg(const SURF *s)
{
    return (s->off >> 4 & 0x1FFFFF) | (s->pitch >> 4) << 22;
}

static inline WORD *px(const SURF *s, DWORD x, DWORD y)
{
    return (WORD *)((BYTE *)s->p + y * s->pitch) + x;
}

/* Czeka na bezczynność, najwyżej 100 ms. 0 = OK. */
static int wait_idle(void)
{
    unsigned long long t0 = rdtsc();

    while ((R(R_ENGINE) & IDLE_MASK) != IDLE_WANT)
        if (rdtsc() - t0 > g_cyc_us * 100000) {
            g_stuck = 1;
            return -1;
        }
    return 0;
}

/* Czeka na bit 31 rejestru 0x2800, najwyżej 100 ms. Zwraca 0x2800 z chwili spełnienia. */
static DWORD wait_b31(void)
{
    unsigned long long t0 = rdtsc();
    DWORD v;

    while (!((v = R(R_ENGINE)) & 0x80000000u))
        if (rdtsc() - t0 > g_cyc_us * 100000) {
            g_stuck = 1;
            break;
        }
    return v;
}

static void fill(const SURF *d, DWORD x, DWORD y, DWORD w, DWORD h, DWORD color)
{
    W(R_DST, surf_reg(d));
    W(R_FG, color);
    W(R_DSTXY, x << 16 | y);
    W(R_SIZE, w << 16 | h);
    W(R_FLAGS, 0x4000);
    W(R_BG, 0xFFFF);
    W(R_CMD, 0xF0000000u | g_extra | 1 << 8 | 2);
}

static void copy(const SURF *d, DWORD dx, DWORD dy, const SURF *s, DWORD sx, DWORD sy,
                 DWORD w, DWORD h)
{
    W(R_DST, surf_reg(d));
    W(R_SRC, surf_reg(s));
    W(R_SRCXY, sx << 16 | sy);
    W(R_DSTXY, dx << 16 | dy);
    W(R_SIZE, w << 16 | h);
    W(R_FLAGS, 4);
    W(R_CMD, 0xCC000000u | g_extra | 1 << 8 | 1);
}

/* Liczba pikseli prostokąta różnych od koloru; *first = pierwszy (x << 16 | y). */
static DWORD check_fill(const SURF *s, DWORD x, DWORD y, DWORD w, DWORD h, WORD c, DWORD *first)
{
    DWORD i, j, bad = 0;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (*px(s, x + i, y + j) != c && !bad++)
                *first = (x + i) << 16 | (y + j);
    return bad;
}

static WORD pattern(DWORD x, DWORD y)
{
    return (WORD)(x * 7 + y * 131 + 0x1234);
}

static void put_pattern(const SURF *s)
{
    DWORD x, y;

    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++)
            *px(s, x, y) = pattern(x, y);
}

static DWORD rnd_state = 12345;
static DWORD rnd(DWORD n)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return (rnd_state >> 8) % n;
}

/* ---------- zapis przebiegu rejestrów ---------- */

typedef struct SAMPLE { DWORD t, e, s, l; } SAMPLE;
static SAMPLE g_tl[256];
static DWORD g_ntl;

/* Próbkuje 0x2800, 0x2120, 0x2370 od t0 i zapisuje zmiany; kończy po us mikrosekundach
 * albo po stop_idle_us ciągłej bezczynności (0: nie kończy przy bezczynności). */
static void timeline(unsigned long long t0, DWORD us_max, DWORD stop_idle_us)
{
    DWORD e0 = 0xFFFFFFFF, s0 = 0xFFFFFFFF, l0 = 0xFFFFFFFF;
    unsigned long long idle_since = 0, t;

    g_ntl = 0;
    for (;;) {
        DWORD e = R(R_ENGINE), s = R(R_STATUS), l = R(R_LIST);
        t = rdtsc();
        if ((e != e0 || s != s0 || l != l0) && g_ntl < 256) {
            g_tl[g_ntl].t = (DWORD)((t - t0) / g_cyc_us);
            g_tl[g_ntl].e = e;
            g_tl[g_ntl].s = s;
            g_tl[g_ntl].l = l;
            g_ntl++;
            e0 = e, s0 = s, l0 = l;
        }
        if (stop_idle_us) {
            if ((e & IDLE_MASK) == IDLE_WANT) {
                if (!idle_since)
                    idle_since = t;
                else if (t - idle_since > g_cyc_us * stop_idle_us)
                    break;
            } else {
                idle_since = 0;
            }
        }
        if (t - t0 > g_cyc_us * us_max)
            break;
    }
}

static void print_timeline(void)
{
    DWORD i;

    out("  %8s  %8s  %8s  %8s\r\n", "us", "0x2800", "0x2120", "0x2370");
    for (i = 0; i < g_ntl; i++)
        out("  %8lu  %08lx  %08lx  %08lx\r\n", g_tl[i].t, g_tl[i].e, g_tl[i].s, g_tl[i].l);
    if (g_ntl == 256)
        out("  (bufor pełny)\r\n");
}

/* ---------- testy ---------- */

static void test_a(void)
{
    static const DWORD regs[] = { R_FLAGS, R_DSTXY, R_SRCXY, R_SIZE, R_DST, R_SRC, R_FG, R_BG };
    DWORD before[8], after[8], i;

    for (i = 0; i < 8; i++)
        before[i] = R(regs[i]);
    for (i = 0; i < 8; i++)
        W(regs[i], 0x00120034u + i * 0x00010001u);
    for (i = 0; i < 8; i++)
        after[i] = R(regs[i]);
    for (i = 0; i < 8; i++)
        W(regs[i], before[i]);
    out("a) rejestry: przed, po zapisie 0x00120034+i*0x00010001 (bez komendy)\r\n");
    for (i = 0; i < 8; i++)
        out("  %04lx  %08lx  %08lx%s\r\n", regs[i], before[i], after[i],
            after[i] == 0x00120034u + i * 0x00010001u ? "  (wraca)" : "");
    out("  0x2120 %08lx  0x2124 %08lx  0x216C %08lx  0x2370 %08lx  0x2800 %08lx\r\n",
        R(R_STATUS), R(R_CMD), R(R_START), R(R_LIST), R(R_ENGINE));
}

static void test_b(void)
{
    unsigned long long t0;

    if (wait_idle())
        return;
    t0 = rdtsc();
    fill(&s1, 0, 0, SW, SH, 0x5A5A);
    timeline(t0, 20000, 50);
}

static const struct { DWORD sx, sy, dx, dy; const char *name; } k_dir[] = {
    { 0, 0, 8, 4, "cel w prawo i w dol" },
    { 8, 4, 0, 0, "cel w lewo i w gore" },
    { 0, 4, 8, 0, "cel w prawo i w gore" },
    { 8, 0, 0, 4, "cel w lewo i w dol" },
};
static DWORD g_dir_bad[4], g_dir_first[4];

static void test_c_one(int k)
{
    DWORD x, y, w = 300, h = 200, bad = 0;

    put_pattern(&s1);
    if (wait_idle())
        return;
    copy(&s1, k_dir[k].dx, k_dir[k].dy, &s1, k_dir[k].sx, k_dir[k].sy, w, h);
    if (wait_idle())
        return;
    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++) {
            WORD want = pattern(x, y);
            if (x >= k_dir[k].dx && x < k_dir[k].dx + w && y >= k_dir[k].dy && y < k_dir[k].dy + h)
                want = pattern(x - k_dir[k].dx + k_dir[k].sx, y - k_dir[k].dy + k_dir[k].sy);
            if (*px(&s1, x, y) != want && !bad++)
                g_dir_first[k] = x << 16 | y;
        }
    g_dir_bad[k] = bad;
}

static DWORD g_d_fill_bad, g_d_copy_bad, g_d_first;

static void test_d(void)
{
    DWORD i, first = 0;

    g_d_fill_bad = g_d_copy_bad = 0;
    for (i = 0; i < 300 && !g_stuck; i++) {
        DWORD w = 1 + rnd(SW), h = 1 + rnd(SH), x = rnd(SW - w + 1), y = rnd(SH - h + 1);
        WORD c = (WORD)rnd(0x10000);
        if (wait_idle())
            return;
        fill(&s2, x, y, w, h, c);
        if (wait_idle())
            return;
        if (check_fill(&s2, x, y, w, h, c, &first) && !g_d_fill_bad++)
            g_d_first = first;
    }
    put_pattern(&s1);
    for (i = 0; i < 300 && !g_stuck; i++) {
        DWORD w = 1 + rnd(SW), h = 1 + rnd(SH), sx = rnd(SW - w + 1), sy = rnd(SH - h + 1);
        DWORD dx = rnd(SW - w + 1), dy = rnd(SH - h + 1), a, b, bad = 0;
        if (wait_idle())
            return;
        copy(&s2, dx, dy, &s1, sx, sy, w, h);
        if (wait_idle())
            return;
        for (b = 0; b < h && !bad; b++)
            for (a = 0; a < w; a++)
                if (*px(&s2, dx + a, dy + b) != pattern(sx + a, sy + b)) {
                    bad = 1;
                    break;
                }
        g_d_copy_bad += bad;
    }
}

typedef struct GRES { DWORD e_at_b31, us_b31, us_idle, bad1, bad2; } GRES;
static GRES g_g[40];

/* Druga operacja po bicie 31 (wait_b31) albo bez czekania (nowait). */
static void test_two(GRES *r, int nowait, DWORD i)
{
    unsigned long long t0;
    WORD c1 = (WORD)(0x1000 + i * 77), c2 = (WORD)(0x8000 + i * 33);
    DWORD first = 0;

    if (wait_idle())
        return;
    t0 = rdtsc();
    fill(&s1, 0, 0, SW, SH, c1);
    if (nowait) {
        r->e_at_b31 = R(R_ENGINE);
        r->us_b31 = 0;
    } else {
        r->e_at_b31 = wait_b31();
        r->us_b31 = (DWORD)((rdtsc() - t0) / g_cyc_us);
    }
    fill(&s2, 16, 16, 64, 32, c2);
    if (wait_idle())
        return;
    r->us_idle = (DWORD)((rdtsc() - t0) / g_cyc_us);
    r->bad1 = check_fill(&s1, 0, 0, SW, SH, c1, &first);
    r->bad2 = check_fill(&s2, 16, 16, 64, 32, c2, &first);
}

static DWORD g_e_before, g_e_after;
static int g_e_done;

/* Czeka, aż nie będzie oczekującej zmiany początku obrazu (0x2120 bit 2), najwyżej 50 ms. */
static void eng_wait_flip(void)
{
    unsigned long long t0 = rdtsc();
    while (!(R(R_STATUS) & 4) && rdtsc() - t0 < g_cyc_us * 50000)
        ;
}

/* CRTC przez lustro portów VGA w MMIO (G+0x62 bit 26) albo przez porty, jak oryginał. */
static int g_crtc_mmio;

static BYTE crtc_rd(BYTE idx)
{
    BYTE v;
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3D4) = idx;
        return *(volatile BYTE *)(M + 0x3D5);
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"((WORD)0x3D5));
    return v;
}

static void crtc_wr(BYTE idx, BYTE v)
{
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3D4) = idx;
        *(volatile BYTE *)(M + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

static BYTE g_h_cr51;
static SAMPLE g_h_tl[2][32];
static DWORD g_h_n[2];
static int g_h_done;

static void test_h(void)
{
    int k;
    DWORD i;

    g_h_done = 0;
    if (R(R_START) != 0x06000000u || wait_idle())
        return;
    g_h_cr51 = crtc_rd(0x51);
    for (k = 0; k < 2; k++) {
        unsigned long long t0;
        crtc_wr(0x51, k ? (BYTE)(g_h_cr51 | 4) : (BYTE)(g_h_cr51 & ~4));
        eng_wait_flip();
        t0 = rdtsc();
        W(R_START, 0x06000000u);
        timeline(t0, 40000, 0);
        g_h_n[k] = g_ntl < 32 ? g_ntl : 32;
        for (i = 0; i < g_h_n[k]; i++)
            g_h_tl[k][i] = g_tl[i];
    }
    crtc_wr(0x51, g_h_cr51);
    g_h_done = 1;
}

static void test_e(void)
{
    unsigned long long t0;

    g_e_before = R(R_START);
    g_e_done = 0;
    if (g_e_before != 0x06000000u)       /* tylko początek obrazu 0 z bitami 25 i 26 */
        return;
    if (wait_idle())
        return;
    t0 = rdtsc();
    W(R_START, g_e_before);
    timeline(t0, 40000, 0);
    g_e_after = R(R_START);
    g_e_done = 1;
}

/* ---------- przygotowanie ---------- */

/* ---------- q: kolejka zapisów w pamięci karty ---------- */

#define R_3DEN  0x2C04                    /* bit 22: kolejka w pamięci karty (tak robi .drv) */
#define Q_EN    0x00400000u
#define R_QADDR 0x2F00                    /* adres obszaru / 16 */
#define R_QSIZE 0x2F04                    /* rozmiar / 16 - 1 */
#define R_QCFG  0x2F08
#define Q_SIZE  0x40000u                  /* 256 KB, jak w .drv */

static BYTE gr_rd(BYTE idx)
{
    BYTE v;
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3CE) = idx;
        return *(volatile BYTE *)(M + 0x3CF);
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3CE));
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"((WORD)0x3CF));
    return v;
}

static void gr_wr(BYTE idx, BYTE v)
{
    if (g_crtc_mmio) {
        *(volatile BYTE *)(M + 0x3CE) = idx;
        *(volatile BYTE *)(M + 0x3CF) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3CE));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3CF));
}

/* Czekanie jak w .drv: na czas odpytywania gasi GR2A bit 0, potem przywraca. Zwraca
 * mikrosekundy od t0 do bezczynności; przebieg rejestrów w g_tl, gdy tl. */
static DWORD wait_idle_q(unsigned long long t0, int tl)
{
    BYTE gr = gr_rd(0x2A);
    DWORD us;

    if (gr & 1)
        gr_wr(0x2A, (BYTE)(gr & ~1));
    if (tl)
        timeline(t0, 100000, 20);
    if (wait_idle())
        us = 0xFFFFFFFF;
    else
        us = (DWORD)((rdtsc() - t0) / g_cyc_us);
    if (gr & 1)
        gr_wr(0x2A, gr);
    return us;
}

static DWORD g_q_c04, g_q_a, g_q_s, g_q_c, g_q_area, g_q_c04_on, g_q_a_after;
static BYTE g_q_gr2a;
static int g_q_state;                     /* 1 rejestry nie jak w .drv, 2 nakładanie, 3 zrobiony */
static DWORD g_qa_us, g_qa_bad;
static DWORD g_qb_issue, g_qb_us, g_qb_bad[4];
static DWORD g_qc_issue, g_qc_us, g_qc_bad, g_qc_first;
static SAMPLE g_qb_tl[64];
static DWORD g_qb_n;
/* D: GR2A bit 0 = 0, E: GR2A bit 0 = 1; przebieg czytany wprost, bez gaszenia bitu. */
static DWORD g_qd_issue[2], g_qd_us[2], g_qd_bad[2][4], g_qd_n[2];
static SAMPLE g_qd_tl[2][48];

static int overlaps(DWORD a0, DWORD a1, DWORD b0, DWORD b1)
{
    return a0 < b1 && b0 < a1;
}

static void test_q(DWORD g_flat)
{
    unsigned long long t0;
    DWORD i, first;

    g_q_state = 0;
    if (wait_idle())
        return;
    g_q_gr2a = gr_rd(0x2A);
    g_q_c04 = R(R_3DEN);
    g_q_a = R(R_QADDR);
    g_q_s = R(R_QSIZE);
    g_q_c = R(R_QCFG);
    g_q_area = *(DWORD *)(g_flat - 0x652A + 0x2D55);     /* DGROUP:0x2D55, początek obszaru */
    /* 0x2F00 czyta się jako 0 (zapis ustawia wskaźniki kolejki, odczyt ich nie oddaje). */
    if (g_q_s != Q_SIZE / 16 - 1 || g_q_c != (0x880000u | Q_SIZE / 32)
        || (g_q_a != 0 && g_q_a != g_q_area >> 4) || (g_q_area & 15)) {
        g_q_state = 1;
        return;
    }
    if (overlaps(g_q_area, g_q_area + Q_SIZE, s1.off, s1.off + s1.pitch * SH)
        || overlaps(g_q_area, g_q_area + Q_SIZE, s2.off, s2.off + s2.pitch * SH)) {
        g_q_state = 2;
        return;
    }

    /* Włączenie jak w .drv po zniszczeniu obiektu DirectDraw: adres, rozmiar, konfiguracja,
     * bit 22 rejestru 0x2C04, GR2A bit 0. */
    W(R_QADDR, g_q_area >> 4);
    W(R_QSIZE, Q_SIZE / 16 - 1);
    W(R_QCFG, 0x880000u | Q_SIZE / 32);
    g_q_a_after = R(R_QADDR);
    W(R_3DEN, g_q_c04 | Q_EN);
    gr_wr(0x2A, (BYTE)(g_q_gr2a | 1));
    g_q_c04_on = R(R_3DEN);

    /* A: jedno wypełnienie 512x256. */
    t0 = rdtsc();
    fill(&s1, 0, 0, SW, SH, 0x1111);
    g_qa_us = wait_idle_q(t0, 0);
    g_qa_bad = check_fill(&s1, 0, 0, SW, SH, 0x1111, &first);

    /* B: wypełnienie 512x256 i od razu trzy wypełnienia 64x32 w drugiej powierzchni. */
    if (!g_stuck) {
        t0 = rdtsc();
        fill(&s1, 0, 0, SW, SH, 0x2222);
        fill(&s2, 0, 0, 64, 32, 0x3333);
        fill(&s2, 100, 50, 64, 32, 0x4444);
        fill(&s2, 200, 100, 64, 32, 0x5555);
        g_qb_issue = (DWORD)((rdtsc() - t0) * 10 / g_cyc_us);       /* w 0,1 us */
        g_qb_us = wait_idle_q(t0, 1);
        g_qb_n = g_ntl < 64 ? g_ntl : 64;
        for (i = 0; i < g_qb_n; i++)
            g_qb_tl[i] = g_tl[i];
        g_qb_bad[0] = check_fill(&s1, 0, 0, SW, SH, 0x2222, &first);
        g_qb_bad[1] = check_fill(&s2, 0, 0, 64, 32, 0x3333, &first);
        g_qb_bad[2] = check_fill(&s2, 100, 50, 64, 32, 0x4444, &first);
        g_qb_bad[3] = check_fill(&s2, 200, 100, 64, 32, 0x5555, &first);
    }

    /* C: wzór w s1, tło s2, potem 50 kopii 32x32 bez czekania, siatka 10x5. */
    if (!g_stuck) {
        DWORD k, x, y;
        put_pattern(&s1);
        fill(&s2, 0, 0, SW, SH, 0x0000);
        wait_idle_q(rdtsc(), 0);
        t0 = rdtsc();
        for (k = 0; k < 50; k++)
            copy(&s2, (k % 10) * 48, (k / 10) * 48, &s1, (k % 10) * 40 + 3, (k / 10) * 44 + 5, 32, 32);
        g_qc_issue = (DWORD)((rdtsc() - t0) * 10 / g_cyc_us);
        g_qc_us = wait_idle_q(t0, 0);
        g_qc_bad = 0;
        for (k = 0; k < 50; k++)
            for (y = 0; y < 32; y++)
                for (x = 0; x < 32; x++) {
                    WORD want = pattern((k % 10) * 40 + 3 + x, (k / 10) * 44 + 5 + y);
                    if (*px(&s2, (k % 10) * 48 + x, (k / 10) * 48 + y) != want && !g_qc_bad++)
                        g_qc_first = k << 16 | y << 8 | x;
                }
    }

    /* D i E: to samo co B przy GR2A bit 0 = 0, potem = 1, przebieg czytany bez gaszenia
     * bitu (czy kolejka działa bez GR2A bit 0 i czy stan da się wtedy czytać). */
    {
        int v;
        for (v = 0; v < 2 && !g_stuck; v++) {
            DWORD c = 0x6000 + v * 0x1000;
            gr_wr(0x2A, v ? (BYTE)(g_q_gr2a | 1) : (BYTE)(g_q_gr2a & ~1));
            t0 = rdtsc();
            fill(&s1, 0, 0, SW, SH, c);
            fill(&s2, 0, 0, 64, 32, c + 1);
            fill(&s2, 100, 50, 64, 32, c + 2);
            fill(&s2, 200, 100, 64, 32, c + 3);
            g_qd_issue[v] = (DWORD)((rdtsc() - t0) * 10 / g_cyc_us);
            timeline(t0, 20000, 20);
            g_qd_us[v] = g_ntl ? g_tl[g_ntl - 1].t : 0;
            g_qd_n[v] = g_ntl < 48 ? g_ntl : 48;
            for (i = 0; i < g_qd_n[v]; i++)
                g_qd_tl[v][i] = g_tl[i];
            wait_idle_q(rdtsc(), 0);
            g_qd_bad[v][0] = check_fill(&s1, 0, 0, SW, SH, (WORD)c, &first);
            g_qd_bad[v][1] = check_fill(&s2, 0, 0, 64, 32, (WORD)(c + 1), &first);
            g_qd_bad[v][2] = check_fill(&s2, 100, 50, 64, 32, (WORD)(c + 2), &first);
            g_qd_bad[v][3] = check_fill(&s2, 200, 100, 64, 32, (WORD)(c + 3), &first);
        }
        gr_wr(0x2A, (BYTE)(g_q_gr2a | 1));
    }

    /* Powrót do stanu zastanego (DirectDraw: kolejka wyłączona). */
    wait_idle_q(rdtsc(), 0);
    W(R_3DEN, g_q_c04);
    gr_wr(0x2A, g_q_gr2a);
    g_q_state = 3;
}

static void print_q(void)
{
    DWORD i;

    out("q) kolejka w pamieci karty: GR2A %02lx, 0x2C04 %08lx, 0x2F00 %08lx, 0x2F04 %08lx, "
        "0x2F08 %08lx, obszar z DGROUP:0x2D55 %08lx\r\n", (DWORD)g_q_gr2a, g_q_c04, g_q_a, g_q_s,
        g_q_c, g_q_area);
    if (g_q_state == 1) {
        out("  pominiety: rejestry 0x2F00-0x2F08 nie takie, jak ustawia .drv\r\n");
        return;
    }
    if (g_q_state == 2) {
        out("  pominiety: obszar nachodzi na powierzchnie testu\r\n");
        return;
    }
    if (g_q_state != 3) {
        out("  nie uruchomiony (silnik zajety przed testem)\r\n");
        return;
    }
    out("  0x2F00 po zapisie %08lx; po wlaczeniu 0x2C04 %08lx; po tescie przywrocone 0x2C04 %08lx, GR2A %02lx\r\n",
        g_q_a_after, g_q_c04_on, R(R_3DEN), (DWORD)gr_rd(0x2A));
    out("  A: wypelnienie 512x256: do bezczynnosci %lu us, zle piksele %lu\r\n", g_qa_us, g_qa_bad);
    out("  B: 512x256 i trzy 64x32 bez czekania: zapis %lu.%lu us, do bezczynnosci %lu us, "
        "zle %lu %lu %lu %lu\r\n", g_qb_issue / 10, g_qb_issue % 10, g_qb_us, g_qb_bad[0],
        g_qb_bad[1], g_qb_bad[2], g_qb_bad[3]);
    out("  %8s  %8s  %8s  %8s\r\n", "us", "0x2800", "0x2120", "0x2370");
    for (i = 0; i < g_qb_n; i++)
        out("  %8lu  %08lx  %08lx  %08lx\r\n", g_qb_tl[i].t, g_qb_tl[i].e, g_qb_tl[i].s,
            g_qb_tl[i].l);
    out("  C: 50 kopii 32x32 bez czekania: zapis %lu.%lu us, do bezczynnosci %lu us, zle piksele %lu",
        g_qc_issue / 10, g_qc_issue % 10, g_qc_us, g_qc_bad);
    if (g_qc_bad)
        out(" (pierwszy: kopia %lu, y %lu, x %lu)", g_qc_first >> 16, g_qc_first >> 8 & 0xFF,
            g_qc_first & 0xFF);
    out("\r\n");
    for (i = 0; i < 2; i++) {
        DWORD j;
        out("  %c: jak B przy GR2A bit 0 = %lu, przebieg bez gaszenia bitu: zapis %lu.%lu us, "
            "ostatnia zmiana %lu us, zle %lu %lu %lu %lu\r\n", i ? 'E' : 'D', i, g_qd_issue[i] / 10,
            g_qd_issue[i] % 10, g_qd_us[i], g_qd_bad[i][0], g_qd_bad[i][1], g_qd_bad[i][2],
            g_qd_bad[i][3]);
        for (j = 0; j < g_qd_n[i]; j++)
            out("  %8lu  %08lx  %08lx  %08lx\r\n", g_qd_tl[i][j].t, g_qd_tl[i][j].e,
                g_qd_tl[i][j].s, g_qd_tl[i][j].l);
    }
}

/* s: wąskie kopie przy różnych pitchach (kolejka włączona jak w q). */
typedef struct SCFG { DWORD ps, pd, w, h, n; } SCFG;
static const SCFG k_s[] = {
    { 64, 64, 2, 128, 400 }, { 128, 128, 2, 128, 400 }, { 256, 256, 2, 128, 400 },
    { 512, 512, 2, 128, 400 }, { 1024, 1024, 2, 128, 400 }, { 2048, 2048, 2, 128, 400 },
    { 960, 1600, 2, 128, 400 }, { 240, 400, 2, 128, 400 }, { 240, 400, 2, 512, 100 },
    { 960, 1600, 2, 352, 100 }, { 240, 400, 2, 352, 400 }, { 1024, 1024, 16, 128, 400 },
    { 256, 256, 16, 128, 400 }, { 1024, 1024, 1, 128, 400 }, { 256, 256, 1, 128, 400 },
};
#define NS (sizeof k_s / sizeof k_s[0])
static DWORD g_s_us[NS], g_s_issue[NS];
static int g_s_state;

static void test_s(DWORD g_flat)
{
    BYTE gr2a;
    DWORD c04, area, i, k;

    g_s_state = 0;
    if (wait_idle())
        return;
    area = *(DWORD *)(g_flat - 0x652A + 0x2D55);
    if (R(R_QSIZE) != Q_SIZE / 16 - 1 || R(R_QCFG) != (0x880000u | Q_SIZE / 32) || (area & 15)
        || overlaps(area, area + Q_SIZE, s1.off, s1.off + s1.pitch * SH)
        || overlaps(area, area + Q_SIZE, s2.off, s2.off + s2.pitch * SH)) {
        g_s_state = 1;
        return;
    }
    gr2a = gr_rd(0x2A);
    c04 = R(R_3DEN);
    W(R_QADDR, area >> 4);
    W(R_QSIZE, Q_SIZE / 16 - 1);
    W(R_QCFG, 0x880000u | Q_SIZE / 32);
    W(R_3DEN, c04 | Q_EN);
    gr_wr(0x2A, (BYTE)(gr2a | 1));
    for (k = 0; k < NS && !g_stuck; k++) {
        const SCFG *c = &k_s[k];
        SURF a = s1, b = s2;
        unsigned long long t0;
        a.pitch = c->ps;
        b.pitch = c->pd;
        if (c->h * c->ps > s1.pitch * SH || c->h * c->pd > s2.pitch * SH) {
            g_s_us[k] = 0;
            continue;
        }
        t0 = rdtsc();
        for (i = 0; i < c->n; i++)
            copy(&b, (i * 5) % (c->pd / 2 - c->w), 0, &a, (i * 3) % (c->ps / 2 - c->w), 0, c->w, c->h);
        g_s_issue[k] = (DWORD)((rdtsc() - t0) / g_cyc_us);
        g_s_us[k] = wait_idle_q(t0, 0);
    }
    wait_idle_q(rdtsc(), 0);
    W(R_3DEN, c04);
    gr_wr(0x2A, gr2a);
    g_s_state = 2;
}

static void print_s(void)
{
    DWORD k;

    if (g_s_state != 2) {
        out("s) pominiety (%s)\r\n", g_s_state == 1 ? "kolejka nie jak w .drv albo nakladanie" : "silnik zajety");
        return;
    }
    out("s) waskie kopie przez kolejke: pitch zrodla i celu, szerokosc x wysokosc, liczba kopii\r\n");
    for (k = 0; k < NS; k++) {
        const SCFG *c = &k_s[k];
        DWORD rows = c->h * c->n;
        if (!g_s_us[k]) {
            out("  %4lu %4lu %2lux%-3lu x%-3lu  pominiete (poza powierzchnia)\r\n", c->ps, c->pd, c->w, c->h, c->n);
            continue;
        }
        out("  %4lu %4lu %2lux%-3lu x%-3lu  %6lu us (zapis %lu us), %lu ns na wiersz, %lu ns na kopie\r\n",
            c->ps, c->pd, c->w, c->h, c->n, g_s_us[k], g_s_issue[k],
            (DWORD)((unsigned long long)g_s_us[k] * 1000 / rows), g_s_us[k] * 1000 / c->n);
    }
}

/* p: postęp kolejki. */
#define NPREG 22
static const DWORD k_preg[NPREG] = {
    0x2120, 0x2800, 0x2138, 0x2140, 0x2150, 0x2158,
    0x2F00, 0x2F04, 0x2F08, 0x2F0C, 0x2F10, 0x2F14, 0x2F18, 0x2F1C,
    0x2F20, 0x2F24, 0x2F28, 0x2F2C, 0x2F30, 0x2F34, 0x2F38, 0x2F3C,
};
typedef struct PSAMP { DWORD t, v[NPREG]; } PSAMP;
static PSAMP g_p[300];
static DWORD g_np, g_p_issue, g_p_bad, g_p_reads;
static int g_p_state;

static void test_p(DWORD g_flat)
{
    BYTE gr2a;
    DWORD c04, area, i, k, first;
    unsigned long long t0, t;
    DWORD last[NPREG];

    g_p_state = 0;
    g_np = 0;
    if (wait_idle())
        return;
    area = *(DWORD *)(g_flat - 0x652A + 0x2D55);
    if (R(R_QSIZE) != Q_SIZE / 16 - 1 || R(R_QCFG) != (0x880000u | Q_SIZE / 32) || (area & 15)
        || overlaps(area, area + Q_SIZE, s1.off, s1.off + s1.pitch * SH)) {
        g_p_state = 1;
        return;
    }
    gr2a = gr_rd(0x2A);
    c04 = R(R_3DEN);
    W(R_QADDR, area >> 4);
    W(R_QSIZE, Q_SIZE / 16 - 1);
    W(R_QCFG, 0x880000u | Q_SIZE / 32);
    W(R_3DEN, c04 | Q_EN);
    gr_wr(0x2A, (BYTE)(gr2a | 1));
    for (k = 0; k < NPREG; k++)
        last[k] = 0xFFFFFFFF;
    t0 = rdtsc();
    for (i = 0; i < 32; i++)
        fill(&s1, 0, (i * 8) % SH, SW, 32 < SH - (i * 8) % SH ? 32 : SH - (i * 8) % SH, 0x1000 + i);
    g_p_issue = (DWORD)((rdtsc() - t0) / g_cyc_us);
    g_p_reads = 0;
    for (;;) {
        DWORD v[NPREG];
        int ch = 0;
        for (k = 0; k < NPREG; k++) {
            v[k] = R(k_preg[k]);
            if (v[k] != last[k])
                ch = 1;
        }
        g_p_reads++;
        t = rdtsc();
        if (ch && g_np < 300) {
            g_p[g_np].t = (DWORD)((t - t0) / g_cyc_us);
            for (k = 0; k < NPREG; k++)
                g_p[g_np].v[k] = last[k] = v[k];
            g_np++;
        }
        if ((v[1] & IDLE_MASK) == IDLE_WANT && !(v[0] & 0xA0))
            break;
        if (t - t0 > g_cyc_us * 100000) {
            g_stuck = 1;
            break;
        }
    }
    wait_idle_q(rdtsc(), 0);
    W(R_3DEN, c04);
    gr_wr(0x2A, gr2a);
    /* Ostatnie wypełnienie każdego wiersza wygrywa: wiersz y ma kolor największego i z (i*8) <= y < i*8+32. */
    g_p_bad = 0;
    for (i = 0; i < SH; i++) {
        DWORD want = 0, j;
        for (j = 0; j < 32; j++)
            if ((j * 8) % SH <= i && i < (j * 8) % SH + 32)
                want = 0x1000 + j;
        g_p_bad += check_fill(&s1, 0, i, SW, 1, (WORD)want, &first);
    }
    g_p_state = 2;
}

static void print_p(void)
{
    DWORD i, k, changed = 0;

    if (g_p_state != 2) {
        out("p) pominiety (%s)\r\n", g_p_state == 1 ? "kolejka nie jak w .drv albo nakladanie" : "silnik zajety");
        return;
    }
    for (i = 1; i < g_np; i++)
        for (k = 0; k < NPREG; k++)
            if (g_p[i].v[k] != g_p[i - 1].v[k])
                changed |= 1u << k;
    out("p) postep kolejki: 32 wypelnienia 512x32, zapis %lu us, %lu odczytow, zle piksele %lu\r\n",
        g_p_issue, g_p_reads, g_p_bad);
    out("  stale:");
    for (k = 0; k < NPREG; k++)
        if (!(changed & 1u << k))
            out(" %04lx=%08lx", k_preg[k], g_np ? g_p[0].v[k] : 0);
    out("\r\n  %8s", "us");
    for (k = 0; k < NPREG; k++)
        if (changed & 1u << k)
            out("  %8lx", k_preg[k]);
    out("\r\n");
    for (i = 0; i < g_np; i++) {
        out("  %8lu", g_p[i].t);
        for (k = 0; k < NPREG; k++)
            if (changed & 1u << k)
                out("  %08lx", g_p[i].v[k]);
        out("\r\n");
    }
}

static int make_surf(LPDIRECTDRAW dd, SURF *s, DWORD fb)
{
    DDSURFACEDESC d;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = SW;
    d.dwHeight = SH;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    if (IDirectDraw_CreateSurface(dd, &d, &s->s, NULL) != DD_OK)
        return -1;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    if (IDirectDrawSurface_Lock(s->s, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK)
        return -1;
    s->p = d.lpSurface;
    s->pitch = (DWORD)d.lPitch;
    IDirectDrawSurface_Unlock(s->s, NULL);
    s->off = (DWORD)s->p - fb;
    if (s->off >= 16u << 20 || (s->off & 15) || (s->pitch & 15))
        return -1;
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
    const char *t;
    int code = 0, k;
    DWORD i;

    if (!ring || !ring->mmio || !ring->fb || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie measure albo new)\r\n");
        return 1;
    }
    M = (volatile BYTE *)ring->mmio;
    {
        DWORD g5e = *(DWORD *)(ring->g_flat + 0x5E);
        DWORD g5a = *(DWORD *)(ring->g_flat + 0x5A), g62 = *(DWORD *)(ring->g_flat + 0x62);
        g_extra = (g5e & 4 ? 0x20000u : 0) | (g5e & 0x10 ? 0 : 0x10000u);
        g_crtc_mmio = (g62 & 0x04000000u) != 0;
        out("MMIO %08lx, framebuffer %08lx, G %08lx, G+0x5E %08lx, bity komendy %08lx\r\n",
            ring->mmio, ring->fb, ring->g_flat, g5e, g_extra);
        out("G+0x56 %08lx, G+0x5A %08lx, G+0x62 %08lx (CRTC przez %s)\r\n",
            *(DWORD *)(ring->g_flat + 0x56), g5a, g62, g_crtc_mmio ? "MMIO" : "porty");
    }
    calibrate();
    out("zegar: %lu MHz\r\n", (DWORD)g_cyc_us);

    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 2;
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) {
        code = 3;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    IDirectDraw_GetDisplayMode(dd, &d);
    if (d.ddpfPixelFormat.dwRGBBitCount != 16) {
        out("pulpit nie jest w 16 bpp (%lu)\r\n", d.ddpfPixelFormat.dwRGBBitCount);
        code = 4;
        goto done;
    }
    if (make_surf(dd, &s1, ring->fb) || make_surf(dd, &s2, ring->fb)) {
        out("nie udalo sie przygotowac powierzchni\r\n");
        code = 5;
        goto done;
    }
    out("powierzchnie: offset %08lx i %08lx, pitch %lu\r\n\r\n", s1.off, s2.off, s1.pitch);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 6;
        goto done;
    }

    for (t = tests; *t && !g_stuck; t++) {
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        mark((DWORD)(BYTE)*t);
        /* Blokada ekranu = Win16Mutex: GDI stoi, dopóki trwa test. */
        if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
            code = 7;
            break;
        }
        switch (*t) {
        case 'a': test_a(); break;
        case 'b': test_b(); break;
        case 'c': for (k = 0; k < 4; k++) test_c_one(k); break;
        case 'd': test_d(); break;
        case 'e': test_e(); break;
        case 'h': test_h(); break;
        case 'g': for (i = 0; i < 20; i++) test_two(&g_g[i], 0, i); break;
        case 'f': for (i = 0; i < 20; i++) test_two(&g_g[20 + i], 1, i); break;
        case 'q': test_q(ring->g_flat); break;
        case 's': test_s(ring->g_flat); break;
        case 'p': test_p(ring->g_flat); break;
        }
        IDirectDrawSurface_Unlock(prim, NULL);
        switch (*t) {
        case 'b':
            out("b) przebieg rejestrow, wypelnienie 512x256 od t = 0:\r\n");
            print_timeline();
            break;
        case 'c':
            out("c) kopia z nakladaniem 300x200 w jednej powierzchni, flagi 0x2128 = 4:\r\n");
            for (k = 0; k < 4; k++)
                out("  %-24s zle piksele %6lu%s\r\n", k_dir[k].name, g_dir_bad[k],
                    g_dir_bad[k] ? " (pierwszy: zob. nizej)" : "");
            for (k = 0; k < 4; k++)
                if (g_dir_bad[k])
                    out("  %-24s pierwszy zly piksel x=%lu y=%lu\r\n", k_dir[k].name,
                        g_dir_first[k] >> 16, g_dir_first[k] & 0xFFFF);
            break;
        case 'd':
            out("d) bez blitow 1x1: 300 wypelnien, zle %lu; 300 kopii, zle %lu\r\n",
                g_d_fill_bad, g_d_copy_bad);
            if (g_d_fill_bad)
                out("  pierwszy zly piksel wypelnienia x=%lu y=%lu\r\n", g_d_first >> 16,
                    g_d_first & 0xFFFF);
            break;
        case 'e':
            if (!g_e_done) {
                out("e) pominiety: 0x216C = %08lx (oczekiwane 06000000)\r\n", g_e_before);
                break;
            }
            out("e) zapis 0x216C = %08lx, po %08lx; przebieg od zapisu:\r\n", g_e_before, g_e_after);
            print_timeline();
            break;
        case 'h':
            if (!g_h_done) {
                out("h) pominiety: 0x216C = %08lx\r\n", R(R_START));
                break;
            }
            out("h) CR51 zastany %02lx; zapis 0x216C przy CR51 bit 2 = 0, potem = 1:\r\n",
                (DWORD)g_h_cr51);
            for (k = 0; k < 2; k++) {
                out("  CR51 bit 2 = %d:\r\n", k);
                for (i = 0; i < g_h_n[k]; i++)
                    out("  %8lu  %08lx  %08lx  %08lx\r\n", g_h_tl[k][i].t, g_h_tl[k][i].e,
                        g_h_tl[k][i].s, g_h_tl[k][i].l);
            }
            break;
        case 'q':
            print_q();
            break;
        case 's':
            print_s();
            break;
        case 'p':
            print_p();
            break;
        case 'g':
        case 'f':
            out("%c) druga operacja %s; wypelnienie 512x256, potem 64x32 w drugiej powierzchni:\r\n",
                *t, *t == 'g' ? "po bicie 31 rejestru 0x2800" : "BEZ czekania");
            out("  %3s  %8s  %8s  %8s  %8s  %8s\r\n", "nr", "0x2800", "us b31", "us koniec",
                "zle 1", "zle 2");
            for (i = 0; i < 20; i++) {
                GRES *r = &g_g[(*t == 'g' ? 0 : 20) + i];
                out("  %3lu  %08lx  %8lu  %8lu  %8lu  %8lu\r\n", i, r->e_at_b31, r->us_b31,
                    r->us_idle, r->bad1, r->bad2);
            }
            break;
        }
    }
    if (g_stuck) {
        out("SILNIK NIE WROCIL DO BEZCZYNNOSCI: 0x2120 %08lx 0x2370 %08lx 0x2800 %08lx\r\n",
            R(R_STATUS), R(R_LIST), R(R_ENGINE));
        code = 10;
    }
    mark(0);
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (s2.s)
        IDirectDrawSurface_Release(s2.s);
    if (s1.s)
        IDirectDrawSurface_Release(s1.s);
    IDirectDraw_Release(dd);
    return code;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\ENGTEST.TXT", *tests = "abcdge";
    int code;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        tests = a;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("ENGTEST, testy %s, pierscien %s\r\n", tests, bench_ring() ? "tak" : "nie");
    code = run(tests);
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
