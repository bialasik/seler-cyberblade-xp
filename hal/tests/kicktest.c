/* Test kick.c na Macu (make -C hal test): losowe klatki na modelu pierścienia list oryginału i układu, z zegarem w cyklach.
 * Sprawdza, że starty w trakcie klatki nie zmieniają kolejności list, nie każą procesorowi czekać, nie zachodzą przy
 * zablokowanej powierzchni ani przy oczekującej zmianie obrazu, a ich liczba i liczba pytań o układ mają granicę.
 * Na końcu porównuje czas klatki z opcją i bez niej: przy Lock co klatkę ma być krótszy, bez synchronizacji taki sam, bo bramka
 * ma nie obudzić opcji ani wtedy, ani przy Lock, który nie musi czekać, ani przy rzadkich synchronizacjach. */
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

static struct { uint32_t used, closed, work, first; } g_l[4];   /* praca w µs, numer pierwszej operacji */
static uint32_t g_nb, g_cur, g_first, g_op, g_ran;
static uint64_t g_t, g_gpu, g_flip, g_waited;                   /* zegar, koniec pracy układu, przyjęcie zmiany obrazu */
static int g_locked, g_kicking;
static uint32_t g_reads, g_off;

static void go(uint64_t t) { if (t > g_t) { if (g_kicking) DIE("start w trakcie klatki czekał na układ"); g_waited += t - g_t; g_t = t; } }
static void m_start(void)
{
    if (g_l[g_first].closed) {
        go(g_gpu); go(g_flip);
        if (g_l[g_first].first != g_ran) DIE("lista poza kolejnością");
        g_ran += g_l[g_first].used / 8;
        g_l[g_first].closed = 0;
        g_gpu = g_t + (g_l[g_first].work + START) * US;
        g_t += 10 * US;
    }
    g_first = (g_first + 1) % g_nb;
}
static void m_close(void)
{
    if (!g_l[g_cur].used) return;
    g_l[g_cur].closed = 1;
    g_cur = (g_cur + 1) % g_nb;
    if ((g_cur + 1) % g_nb == g_first) m_start();
    g_l[g_cur].used = g_l[g_cur].work = 0; g_l[g_cur].first = g_op;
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
static const KICKOPS k_ops = { k_allowed, k_ready, k_ring, k_close, k_start };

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
    g_cur = g_first = g_op = g_ran = 0; g_gpu = g_flip = g_waited = 0; g_locked = 0; g_reads = 0;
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
        while ((g_cur + g_nb - g_first) % g_nb > 1) m_start();      /* maxq=2 */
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
