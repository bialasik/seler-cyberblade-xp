/* Test kick.c na Macu (make -C hal test): losowe klatki na modelu pierścienia list oryginału i układu, z zegarem w cyklach.
 * Sprawdza, że starty w trakcie klatki nie zmieniają kolejności list, nie każą procesorowi czekać, nie zachodzą przy
 * zablokowanej powierzchni ani przy oczekującej zmianie obrazu, a ich liczba i liczba pytań o układ mają granicę.
 * Na końcu porównuje czas klatki z opcją i bez niej: przy Lock co klatkę ma być krótszy, bez synchronizacji taki sam, bo bramka
 * ma nie obudzić opcji ani wtedy, ani przy Lock, który nie musi czekać, ani przy rzadkich synchronizacjach.
 * present(): gry, które pokazują klatkę przez Blt (kick_present). Kopia w liście niesie numer klatki, więc wiadomo, kiedy klatka
 * pojawiła się na ekranie.
 * flips(): długie klatki, które oryginał dzieli na dwie listy. Kolejka ma mieć najwyżej maxq klatek, a procesor nie ma czekać na klatkę,
 * którą układ dopiero dostał. W obu kick_behind ma poznać, czy układ rysuje jeszcze poprzednią klatkę. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kick.h"

#define DIE(...) do { printf("BŁĄD (ziarno %u): ", g_seed); printf(__VA_ARGS__); puts(""); exit(1); } while (0)
#define US    1000u                 /* cykle na mikrosekundę */
#define SIZE  65536u
#define START 7u                    /* µs, które start kosztuje układ */

static unsigned g_seed;
static uint32_t g_rnd;
static uint32_t rnd(uint32_t n) { g_rnd = g_rnd * 1103515245u + 12345u; return (g_rnd >> 12) % n; }

static struct { uint32_t used, closed, work, first, copy; } g_l[4];   /* praca w µs, numer pierwszej operacji; numer kopii + 1 */
static uint32_t g_nb, g_cur, g_first, g_op, g_ran;
static uint32_t g_closes;                                       /* ile list zamknięto */
static uint64_t g_t, g_gpu, g_flip, g_waited;                   /* zegar, koniec pracy układu, przyjęcie zmiany obrazu */
static int g_locked, g_kicking;
static uint32_t g_shown;                                        /* tyle klatek jest już na ekranie albo w uruchomionej liście */
static uint64_t g_show_t[400];                                  /* kiedy */
static uint32_t g_reads, g_off;

static void go(uint64_t t) { if (t > g_t) { if (g_kicking) DIE("start w trakcie klatki czekał na układ"); g_waited += t - g_t; g_t = t; } }
static void m_start(void)
{
    if (g_l[g_first].closed) {
        go(g_gpu); go(g_flip);
        if (g_l[g_first].first != g_ran) DIE("lista poza kolejnością");
        g_ran += g_l[g_first].used / 8;
        g_l[g_first].closed = 0;
        if (g_l[g_first].copy) {
            if (g_l[g_first].copy != g_shown + 1) DIE("klatki na ekranie poza kolejnością");
            g_show_t[g_shown++] = g_t;      /* kopia jest zawsze na początku listy */
        }
        g_gpu = g_t + (g_l[g_first].work + START) * US;
        g_t += 10 * US;
    }
    g_first = (g_first + 1) % g_nb;
}
static void m_close(void)
{
    if (!g_l[g_cur].used) return;
    g_l[g_cur].closed = 1;
    g_closes++;
    g_cur = (g_cur + 1) % g_nb;
    if ((g_cur + 1) % g_nb == g_first) m_start();
    g_l[g_cur].used = g_l[g_cur].work = g_l[g_cur].copy = 0; g_l[g_cur].first = g_op;
}
static void put(uint32_t bytes, uint32_t work)
{
    if (g_l[g_cur].used + bytes > SIZE) m_close();
    g_l[g_cur].used += bytes; g_l[g_cur].work += work; g_op += bytes / 8;
}
static void drain(void) { m_close(); while (g_first != g_cur) m_start(); go(g_gpu); }
static int k_allowed(void) { return !g_locked; }
static int k_ready(void) { g_reads++; return g_t >= g_gpu && g_t >= g_flip; }
static void k_ring(KICKRING *r)
{
    r->cur = 100 + g_cur; r->first = 100 + g_first; r->begin = 0x1000 + g_off + g_cur * SIZE; r->at = r->begin + g_l[g_cur].used; r->end = r->begin + SIZE;
}
static void lock(KICK *k)
{
    KICKRING r;
    uint64_t t = g_t;
    k_ring(&r); int had = !kick_empty(&r);
    drain(); g_t += 16 * US;
    k_ring(&r); kick_note(k, &r, KICK_2D, had, (uint32_t)(g_t - t));
}

static void k_close(void) { if (g_locked) DIE("zamknięcie przy Lock"); m_close(); }
static void k_start(void) { if (g_locked) DIE("start przy Lock"); m_start(); }
static uint32_t k_lists(uint32_t from) { return from < 100 || from >= 100 + g_nb ? ~0u : (g_cur + g_nb - (from - 100)) % g_nb; }
static uint32_t k_closed(void) { return k_lists(100 + g_first); }
static const KICKOPS k_ops = { k_allowed, k_ready, k_ring, k_close, k_start, k_lists };

/* Tuż przed pokazaniem klatki, która zaczęła się od operacji op: czy układ rysuje jeszcze coś sprzed niej. lists: na ile list jest już
 * podzielona; od g_nb pierścień się zawija i kick_behind może się mylić. */
static uint32_t g_ahead, g_level, g_wrapped;
static void behind(const KICK *k, uint32_t op, uint32_t lists)
{
    int busy = g_t < g_gpu, truth = busy && g_ran <= op, got = busy && kick_behind(k, &k_ops);
    if (lists >= g_nb) { g_wrapped++; return; }
    if (k->from && got != truth) DIE("kick_behind %d zamiast %d (list %u, uruchomione %u, klatka od %u)", got, truth, lists, g_ran, op);
    if (truth) g_ahead++; else g_level++;
}

static uint32_t kick(KICK *k, int closed)
{
    uint32_t n;
    g_kicking = 1;
    n = kick_try(k, &k_ops, closed, (uint32_t)g_t);
    g_kicking = 0;
    return n;
}

/* Jedna gra; zwraca µs. sync: 1 Lock w środku i na końcu klatki, 2 także rysowanie przy Lock, 3 Lock tylko w co 20. klatce, 4 Lock
 * po długiej pauzie, gdy układ dawno skończył. heavy: 10 = praca układu równa pracy procesora. */
static uint64_t play(int on, int sync, uint32_t heavy, int vsync, uint32_t gap, KICK *k)
{
    uint32_t f, c, calls = 20 + rnd(150);
    uint64_t t0;

    memset(g_l, 0, sizeof g_l);
    g_cur = g_first = g_op = g_ran = 0; g_gpu = g_flip = g_waited = 0; g_locked = 0; g_reads = 0; g_shown = 0;
    g_t = t0 = (uint64_t)rnd(1u << 16) << 16;                       /* licznik cykli przekręca się w trakcie */
    kick_reset(k, (uint32_t)on, 256, gap * US, 100 * US, 300 * US);
    for (f = 0; f < 60; f++) {
        g_t += rnd(3000) * US;                                      /* gra liczy */
        if (sync == 4) { g_t += 60000 * US; if (g_first != g_cur) m_start(); g_t += 60000 * US; lock(k); }
        for (c = 0; c < calls; c++) {
            uint32_t cpu = 5 + rnd(60);
            if (g_first != g_cur && g_t >= g_gpu && g_t >= g_flip) m_start();       /* oryginał sam rusza gotową listę */
            KICKRING r;
            k_ring(&r); int had = !kick_empty(&r);
            if (rnd(5)) put((8 + rnd(400)) & ~7u, cpu * heavy / 10);
            g_t += cpu * US;
            k_ring(&r); kick_note(k, &r, KICK_DRAW, had, cpu * US);
            kick(k, 0);
            if (sync == 2 && !rnd(40)) { lock(k); g_locked = 1; }   /* program pisze i rysuje na przemian */
            else if (g_locked && !rnd(3)) g_locked = 0;
            if ((sync == 1 || sync == 2 || (sync == 3 && f % 20 == 9)) && c == calls / 2) lock(k);
        }
        g_locked = 0;
        if (sync == 1 || sync == 2) lock(k);
        put(64, 1); m_close();                                      /* Flip zamyka listę */
        kick_end(k, &k_ops); kick_trim(k, &k_ops, 2);
        if (vsync) g_flip = (g_gpu > g_t ? g_gpu : g_t) / (16600 * US) * (16600 * US) + 16600 * US;
        kick_frame(k);
        kick(k, 1);
    }
    drain();
    if (g_ran != g_op) DIE("nie wszystko narysowane: %u z %u", g_ran, g_op);
    if (g_first != g_cur || g_l[g_cur].used) DIE("coś zostało w pierścieniu");
    if (!on && k->started) DIE("start przy wyłączonej opcji");
    if ((sync == 0 || sync > 2) && k->awake) DIE("bramka obudzona niepotrzebnie (%d)", sync);
    if (sync == 4 && k->started > f + 1) DIE("starty przy śpiącej bramce");
    if (k->started > (g_t - t0) / (gap * US) + 1) DIE("za dużo startów: %u", k->started);
    if (g_reads > (g_t - t0) / (100 * US) + 1) DIE("za dużo pytań o układ: %u", g_reads);
    return (g_t - t0) / US;
}

/* Gra bez Flipa: klatkę pokazuje Blt. maxq 0: jak oryginał. sync: 1 Lock w środku klatki. Zwraca µs, a w lag średnie opóźnienie od początku klatki
 * do obrazu w setnych klatki. */
static uint64_t present(uint32_t maxq, int on, int sync, uint32_t cpu, uint32_t gpu, int jitter, uint32_t *lag, KICK *k)
{
    enum { N = 200 };
    static uint64_t t0[N];
    uint32_t f, c, calls = 10 + rnd(40), ahead;
    uint32_t from = 0, mark = g_closes;
    uint64_t start, sum = 0;

    memset(g_l, 0, sizeof g_l);
    g_cur = g_first = g_op = g_ran = 0; g_gpu = g_flip = g_waited = 0; g_locked = 0; g_reads = 0; g_shown = 0;
    g_t = start = (uint64_t)rnd(1u << 16) << 16;
    kick_reset(k, (uint32_t)on, 256, 500 * US, 100 * US, 300 * US);
    for (f = 0; f < N; f++) {
        uint32_t mine = jitter ? rnd(2 * cpu) : cpu, work = jitter ? rnd(2 * gpu) : gpu;
        KICKRING r;
        t0[f] = g_t;
        for (c = 0; c < calls; c++) {
            k_ring(&r); int had = !kick_empty(&r);
            uint64_t t = g_t;
            /* Oryginał pyta tylko o koniec transferu, a potem czeka na resztę pracy układu: zwykle kilkadziesiąt µs. */
            if (g_first != g_cur && g_t + rnd(rnd(12) ? 60 : 900) * US >= g_gpu) m_start();
            if (c) put(200, work / (calls - 1));                    /* pierwsze wywołanie zmienia tylko stan */
            k_ring(&r); kick_note(k, &r, KICK_DRAW, had, (uint32_t)(g_t - t));
            kick(k, 0);
            g_t += mine / calls * US;
            if (sync && c == calls / 2) lock(k);
        }
        k_ring(&r); int had = !kick_empty(&r);
        uint64_t t = g_t;
        if (maxq) behind(k, from, g_closes - mark);
        m_close();
        if (g_first != g_cur && g_t >= g_gpu) m_start();
        if (g_l[g_cur].used) DIE("kopia nie na początku listy");
        from = g_op; mark = g_closes;                               /* kopia należy już do następnej klatki */
        put(64, 700); g_l[g_cur].copy = f + 1;
        k_ring(&r); kick_note(k, &r, KICK_2D, had, (uint32_t)(g_t - t));
        kick_frame(k);
        g_locked = !rnd(50);
        uint32_t left = g_first;
        kick_present(k, &k_ops, maxq);
        if (!on && k->started) DIE("start przy wyłączonej opcji");
        if ((g_locked || !maxq) && (g_first != left || k->show)) DIE("zmiana kolejki przy Lock albo maxq=0");
        ahead = f + 1 - g_shown;            /* klatki, których układ jeszcze nie pokazał */
        if (maxq && !g_locked && ahead > maxq + 1) DIE("maxq=%u, a w kolejce %u klatek", maxq, ahead);
        g_locked = 0;
        kick(k, 1);
    }
    start = g_t - start;
    drain();
    if (g_ran != g_op || g_shown != N) DIE("nie wszystko pokazane: %u klatek", g_shown);
    if (!sync && k->awake) DIE("bramka obudzona kopią na ekran");
    for (f = 10; f < N; f++) sum += g_show_t[f] - t0[f];
    *lag = (uint32_t)(sum * 100 * N / (N - 10) / start);
    return start / US;
}

/* Średnie z losowych gier: opóźnienie i czas klatki przy maxq 0, 1 i 2. */
static void presents(void)
{
    static const char *const name[4] = { "hamuje układ", "hamuje procesor", "po równo, zmiennie", "Lock co klatkę" };
    /* Najwięcej: opóźnienie przy maxq 1 i 2, czas klatki przy maxq 1 i 2 wobec 0. Klatki od zera do dwóch średnich to skrajność. */
    static const double top[4][4] = { { 2.05, 3.1, 1.015, 1.01 }, { 1.32, 1.32, 1.005, 1.005 }, { 1.8, 2.4, 1.11, 1.02 }, { 1.2, 1.2, 1.005, 1.005 } };
    uint64_t t[4][3] = { { 0 } }, lag[4][3] = { { 0 } };
    uint32_t games[4] = { 0 }, l;
    static KICK k;

    for (g_seed = 1; g_seed <= 2000; g_seed++) {
        uint32_t s = g_seed * 2654435761u, q, kind, ms;
        for (q = 0; q < 3; q++) {
            g_rnd = s; g_nb = 3 + rnd(2); g_off = rnd(2) ? 0xB0000000u : 0; kind = rnd(4); ms = 4000 + rnd(20000);
            t[kind][q] += present(q, 1, kind == 3, kind == 0 ? ms / 3 : ms, kind == 1 ? ms / 3 : ms, kind == 2, &l, &k);
            lag[kind][q] += l;
        }
        present(rnd(4), 0, kind == 3, ms, ms, 1, &l, &k);           /* kick=0: samo skracanie kolejki */
        games[kind]++;
    }
    for (l = 0; l < 4; l++) {
        double n = games[l], a = lag[l][0] / n / 100, b = lag[l][1] / n / 100, c = lag[l][2] / n / 100;
        printf("Blt na ekran, %-20s opóźnienie w klatkach %.2f, maxq=1 %.2f, maxq=2 %.2f; czas klatki %+.1f%% i %+.1f%%\n", name[l], a, b, c,
               100. * t[l][1] / t[l][0] - 100, 100. * t[l][2] / t[l][0] - 100);
        if (b > top[l][0] || c > top[l][1] || t[l][1] > t[l][0] * top[l][2] || t[l][2] > t[l][0] * top[l][3])
            DIE("maxq nie skraca opóźnienia albo za dużo kosztuje");
    }
}

/* Gra z Flipem, w której każda klatka ma parts list (ostatnia krótka), a z jitter od jednej do parts. Zwraca µs. */
static uint64_t flips(uint32_t maxq, int on, uint32_t parts, uint32_t cpu, uint32_t gpu, int jitter, KICK *k)
{
    enum { N = 200 };
    static uint32_t op[N];
    uint32_t f, c;
    uint64_t start;

    memset(g_l, 0, sizeof g_l);
    g_cur = g_first = g_op = g_ran = 0; g_gpu = g_flip = g_waited = 0; g_locked = 0; g_reads = 0; g_shown = 0;
    g_t = start = (uint64_t)rnd(1u << 16) << 16;
    kick_reset(k, (uint32_t)on, 256, 500 * US, 100 * US, 300 * US);
    for (f = 0; f < N; f++) {
        uint32_t mine = jitter ? cpu / 2 + rnd(cpu) : cpu, work = jitter ? gpu / 2 + rnd(gpu) : gpu, old, was;
        uint32_t p = jitter ? 1 + rnd(parts) : parts, calls = 20 * p, bytes = p == 1 ? 200 : (SIZE * (p - 1) + SIZE / 16) / calls & ~7u;
        op[f] = g_op;
        uint32_t mark = g_closes;
        for (c = 0; c < calls; c++) {
            KICKRING r;
            k_ring(&r); int had = !kick_empty(&r);
            if (g_first != g_cur && g_t >= g_gpu) m_start();
            put(bytes, work / calls);
            k_ring(&r); kick_note(k, &r, KICK_DRAW, had, 0);
            kick(k, 0);
            g_t += mine / calls * US;
        }
        put(64, 1);
        behind(k, op[f], g_closes - mark);
        m_close();
        old = maxq && f + 1 >= maxq ? op[f + 1 - maxq] : 0;             /* pierwsza lista najstarszej dozwolonej klatki */
        was = g_ran;
        uint32_t n = k_closed();
        kick_end(k, &k_ops); kick_trim(k, &k_ops, maxq);
        if (!maxq && g_ran != was) DIE("maxq=0 zmienia kolejkę");
        if (maxq && f + 1 >= maxq && g_ran <= old) DIE("maxq=%u, a klatka %u jeszcze czeka", maxq, f + 1 - maxq);
        if (f <= maxq) n = k_closed();                                  /* pierwszej klatki po starcie nie da się policzyć */
        if (n != k_closed() && was > old) DIE("procesor czekał na klatkę, która już ruszyła");
        if (n != k_closed() && g_l[(g_first + g_nb - 1) % g_nb].first > old) DIE("ruszyła lista, która mogła poczekać");
        kick_frame(k);
        kick(k, 1);
    }
    start = g_t - start;
    drain();
    if (g_ran != g_op) DIE("nie wszystko narysowane: %u z %u", g_ran, g_op);
    return start / US;
}

static void long_frames(void)
{
    uint64_t t[3][3] = { { 0 } };
    uint32_t p, q;
    static KICK k;

    for (g_seed = 1; g_seed <= 1500; g_seed++) {
        uint32_t s = g_seed * 2654435761u;
        for (q = 0; q < 3; q++) {
            g_rnd = s; g_nb = 4; g_off = rnd(2) ? 0xB0000000u : 0; p = 1 + rnd(3);
            uint32_t ms = 10000 + rnd(30000), other = ms - rnd(ms / 4);
            t[p - 1][q] += rnd(2) ? flips(q, (int)rnd(2), p, ms, other, 0, &k) : flips(q, (int)rnd(2), p, other, ms, 0, &k);
        }
        g_rnd = s ^ 0x5A5A5A5A; g_nb = 3 + rnd(2);
        flips(rnd(5), (int)rnd(2), 1 + rnd(g_nb - 1), 2000 + rnd(30000), 2000 + rnd(30000), 1, &k);
    }
    for (p = 0; p < 3; p++) {
        printf("Flip, klatka z list: %u; czas klatki przy maxq=1 %+.1f%%, przy maxq=2 %+.1f%%\n", p + 1, 100. * t[p][1] / t[p][0] - 100,
               100. * t[p][2] / t[p][0] - 100);
        if (t[p][1] > t[p][0] * 1.02 || t[p][2] > t[p][0] * 1.01) DIE("maxq spowalnia długie klatki");
    }
}

int main(void)
{
    static KICK k;
    uint64_t sum[5][2] = { { 0 } }, st[5] = { 0 };
    static const char *const name[5] = { "bez synchronizacji", "Lock dwa razy na klatkę", "Lock i rysowanie razem", "Lock co 20 klatek", "Lock bez czekania" };
    int games[5] = { 0 };
    int kind, on;

    for (g_seed = 1; g_seed <= 6000; g_seed++) {
        uint32_t s = g_seed * 2654435761u, heavy, gap;
        for (on = 0; on < 2; on++) {
            g_rnd = s; g_nb = 3 + rnd(2); kind = (int)rnd(5); heavy = 4 + rnd(16); gap = 100u << rnd(5); g_off = rnd(2) ? 0xB0000000u : 0;
            sum[kind][on] += play(on, kind, heavy, !rnd(4), gap, &k);
            if (on) { st[kind] += k.started; games[kind]++; }
        }
    }
    presents();
    long_frames();
    printf("kick_behind: układ o klatkę z tyłu %u razy, na bieżąco %u, klatek z listami w całym pierścieniu %u\n", g_ahead, g_level, g_wrapped);
    if (g_ahead < 10000 || g_level < 10000) DIE("kick_behind prawie niesprawdzone");
    g_seed = 0; g_nb = 4;                                           /* śmieci w danych oryginału: nic nie robić */
    memset(g_l, 0, sizeof g_l); g_cur = g_first = 0; g_gpu = g_flip = 0; g_t = 1u << 30;
    kick_reset(&k, 1, 256, US, US, US); k.awake = 1;
    if (kick(&k, 1)) DIE("start pustej listy");
    g_l[0].used = SIZE + 8; if (kick(&k, 1)) DIE("start przy zapisie poza buforem");
    g_l[0].used = 128; if (kick(&k, 1)) DIE("start zbyt małej listy");
    for (kind = 0; kind < 5; kind++) {
        double n = games[kind] * 60000., off = (double)sum[kind][0] / n, with = (double)sum[kind][1] / n;
        printf("kick: %-24s %.2f -> %.2f ms na klatkę, startów na klatkę %.1f\n", name[kind], off, with, (double)st[kind] / games[kind] / 60);
        if (with > off * (kind == 1 || kind == 2 ? .95 : 1.002)) DIE("opcja nie pomaga albo szkodzi");
    }
    puts("OK");
    return 0;
}
