/* Test hal/dp2.c na Macu (make -C hal test): losowe strumienie DrawPrimitives2 wykonuje prosty
 * interpreter, osobno oryginał i kopię z dp2_blend. Kolejne rysowania muszą mieć te same polecenia,
 * wierzchołki i stan; różnić może się tylko mieszanie z ditheringiem, wyłączone tam, gdzie wszystkie
 * wierzchołki mają alfę 255, a tekstury nie ma albo jest cała nieprzezroczysta i nic innego nie wpływa na alfę, oraz test alfa > 0, dołożony tam, gdzie piksel z alfą 0
 * niczego nie zmienia, i para ONE z INVSRCCOLOR zamieniona na równoważną INVDESTCOLOR z ONE (DP2_SCREEN). Stan na końcu i dla poleceń innych niż rysowanie musi
 * być stanem gry. AddressSanitizer pilnuje odczytu poza strumieniem, także w uszkodzonych. Pola muszą
 * zgadzać się z policzonymi tutaj, a bramka (dp2_gate_*) zasypiać tylko tam, gdzie sprawdzanie się nie opłaca. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dp2.h"

#define DIE(...) do { printf("BŁĄD (ziarno %u): ", g_seed); printf(__VA_ARGS__); puts(""); exit(1); } while (0)

static unsigned g_seed;
static uint32_t g_rnd;

static uint32_t rnd(uint32_t n)
{
    g_rnd = g_rnd * 1103515245u + 12345u;
    return (g_rnd >> 12) % n;
}

typedef struct { uint32_t rs[64], tss[3][32], h, bu, bv; int tex; } CTX;    /* pamięci stanów jak w oryginale; h: uchwyt, bu, bv: ramka */
#define FULL(h) ((h) % 3 == 0)      /* tekstury bez przezroczystych tekseli */
static int full_tex(void *u, uint32_t h) { return u == (void *)&full_tex && h && h < 50 && FULL(h); }
typedef struct {
    uint8_t op;
    uint32_t at, len, blend, dither, tex, keep, src, dst, edge, nv, amin, px, zbuf, sten, atest, aref, afunc, late;
    uint8_t body[600];
} EV;

#define NV 200
static uint8_t *g_vtx;
static uint32_t g_stride;

static uint32_t r16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }

static void set_rs(CTX *c, uint32_t id, uint32_t v)
{
    if (id >= 64 || c->rs[id] == v)
        return;
    c->rs[id] = v;
    if (id == 1) {
        c->tex = v && v < 50;               /* uchwyty od 50: spoza tablicy, tekstury nie ma */
        c->h = v;
        if (c->tex)
            c->tss[0][0] = v;
    }
    if (id == 21 && v >= 1 && v <= 8) {     /* kolor, alfa, argumenty alfy (9: bez zmian) według trybu */
        static const uint8_t m[9][4] = { { 0 }, { 2, 2, 2, 9 }, { 4, 2, 2, 0 }, { 13, 3, 9, 0 }, { 4, 4, 2, 0 }, { 2, 2, 2, 9 }, { 4, 2, 2, 0 }, { 2, 2, 2, 9 }, { 7, 3, 2, 0 } };
        c->tss[0][1] = m[v][0]; c->tss[0][4] = m[v][1];
        if (m[v][2] != 9) c->tss[0][5] = m[v][2];
        if (m[v][3] != 9) c->tss[0][6] = m[v][3];
    }
    if (v >= 1 && v <= 4) {
        if (id == 3 || id == 44) c->bu = v == 4;
        if (id == 3 || id == 45) c->bv = v == 4;
    }
}

/* Alfa piksela na pewno pełna, gdy wierzchołki mają 255: jeden stopień, bez ramki, a alfa z pełnej tekstury i wierzchołków. */
static int arg_full(const CTX *c, uint32_t a) { return !(a & 0x10) && ((a & 15) < 2 || ((a & 15) == 2 && FULL(c->h))); }
static int alpha_full(const CTX *c)
{
    const uint32_t *t = c->tss[0];
    if (!c->tex || t[1] == 1 || c->tss[1][1] != 1 || c->bu || c->bv || !FULL(c->h)) return 0;
    return t[4] == 2 ? arg_full(c, t[5]) : t[4] == 3 ? arg_full(c, t[6]) : t[4] >= 4 && t[4] <= 6 && arg_full(c, t[5]) && arg_full(c, t[6]);
}

static void set_tss(CTX *c, uint32_t st, uint32_t id, uint32_t v)
{
    if (st > 2 || id >= 32 || c->tss[st][id] == v)
        return;
    c->tss[st][id] = v;
    if (st) return;
    if (!id) { c->tex = v && v < 50; c->h = v; }
    if (id == 12) c->tss[0][13] = c->tss[0][14] = v;
    if (v >= 1 && v <= 4) {
        if (id == 12 || id == 13) c->bu = v == 4;
        if (id == 12 || id == 14) c->bv = v == 4;
    }
}

static uint32_t up(uintptr_t base, uint32_t off) { return (uint32_t)(((base + off + 3) & ~(uintptr_t)3) - base); }

/* Pole trójkąta z wierzchołków przyciętych do 0-2047, tak jak ma je liczyć prim_px. */
static int64_t lim(const uint8_t *p)
{
    float f;
    memcpy(&f, p, 4);
    if (isnan(f)) return signbit(f) ? 0 : 2047;
    return f < 0 ? 0 : f > 2047 ? 2047 : (int64_t)f;
}

static uint32_t area(const uint8_t *a, const uint8_t *b, const uint8_t *c)
{
    int64_t d = (lim(b) - lim(a)) * (lim(c + 4) - lim(a + 4)) - (lim(c) - lim(a)) * (lim(b + 4) - lim(a + 4));
    return (uint32_t)((d < 0 ? -d : d) / 2);
}

/* Wykonuje strumień; zwraca liczbę zdarzeń (rysowania i polecenia, które widzą stan). */
static int run(CTX *c, const uint8_t *s, uint32_t len, EV *ev, int max)
{
    uint32_t o = 0, n, k, sz, i, late = 0;      /* late: po bloku stanów, którego parser nie zna */
    int ne = 0;

    while (o < len) {
        const uint8_t *p = s + o;
        uint32_t idx[700], ni = 0, a = 255, imm = 0;
        int seen = 1;
        n = r16(p + 2);
        switch (p[0]) {
        case 8:
            for (i = 0; i < n; i++) set_rs(c, r32(p + 4 + 8 * i), r32(p + 8 + 8 * i));
            sz = 4 + 8 * n; seen = 0; break;
        case 25:
            for (i = 0; i < n; i++) set_tss(c, r16(p + 4 + 8 * i), r16(p + 6 + 8 * i), r32(p + 8 + 8 * i));
            sz = 4 + 8 * n; seen = 0; break;
        case 1: sz = 4 + 4 * n; a = 0; break;
        case 2: sz = 4 + 4 * n; a = 0; break;
        case 3: for (i = 0; i < n; i++) for (k = 0; k < 3; k++) idx[ni++] = r16(p + 4 + 8 * i + 2 * k);
            sz = 4 + 8 * n; break;
        case 15: case 16: sz = 6; a = 0; break;
        case 17: sz = 8 + 2 * n; a = 0; break;
        case 18: for (i = 0; i < 3 * n; i++) idx[ni++] = r16(p + 4) + i; sz = 6; break;
        case 19: case 21: for (i = 0; i < n + 2; i++) idx[ni++] = r16(p + 4) + i; sz = 6; break;
        case 20: case 22: for (i = 0; i < n + 2; i++) idx[ni++] = r16(p + 4) + r16(p + 6 + 2 * i);
            sz = 10 + 2 * n; break;
        case 23: imm = up((uintptr_t)s, o + 8);
            for (i = 0; i < n + 2; i++) if (s[imm + i * g_stride + 0x13] < a) a = s[imm + i * g_stride + 0x13];
            sz = imm + (n + 2) * g_stride - o; break;
        case 24: sz = up((uintptr_t)s, o + 4) + 2 * n * g_stride - o; a = 0; break;
        case 26: for (i = 0; i < 3 * n; i++) idx[ni++] = r16(p + 4) + r16(p + 6 + 2 * i); sz = 6 + 6 * n; break;
        case 27: sz = 6 + 4 * n; a = 0; break;
        case 28: sz = 20; break;
        case 29: sz = 12; break;
        case 30: sz = 4 + 12 * n; break;
        case 31: sz = 12 + 4 * r16(p + 10); break;
        case 32: case 40: case 41: case 43: sz = 4 + 8 * n; break;
        case 38: sz = 4 + 36 * n; break;
        case 42: sz = 20 + 16 * n; break;
        case 39: sz = 4 + 12 * n; break;            /* sam blok wykonujemy po zapisaniu stanu, który zastał */
        default: DIE("interpreter: polecenie %u przy %u", p[0], o);
        }
        for (i = 0; i < ni; i++) {
            uint32_t v = idx[i] < NV ? g_vtx[idx[i] * g_stride + 0x13] : 0;
            if (v < a) a = v;
        }
        if (seen) {
            EV *e = &ev[ne++];
            if (ne > max) DIE("za dużo zdarzeń");
            e->op = p[0]; e->at = o; e->len = sz; e->amin = a; e->nv = n;
            e->blend = c->rs[27] != 0; e->dither = c->rs[26] != 0; e->src = c->rs[19]; e->dst = c->rs[20];
            e->edge = c->rs[40]; e->tex = c->tex && c->tss[0][1] != 1; e->keep = alpha_full(c);
            e->zbuf = c->rs[14]; e->sten = c->rs[52];
            e->atest = c->rs[15] != 0; e->aref = c->rs[24]; e->afunc = c->rs[25];
            e->px = 0;
            e->late = late;
            if (n && (p[0] == 3 || (p[0] >= 18 && p[0] <= 23) || p[0] == 26))
                for (i = 0; i < n; i++) {
                    int fan = p[0] == 21 || p[0] == 22 || p[0] == 23, l = p[0] == 3 || p[0] == 18 || p[0] == 26;
                    uint32_t j[3] = { l ? 3 * i : fan ? 0 : i, l ? 3 * i + 1 : i + 1, l ? 3 * i + 2 : i + 2 };
                    const uint8_t *q[3];
                    if (p[0] != 23 && (idx[j[0]] >= NV || idx[j[1]] >= NV || idx[j[2]] >= NV)) continue;
                    for (k = 0; k < 3; k++) q[k] = p[0] == 23 ? s + imm + j[k] * g_stride : g_vtx + idx[j[k]] * g_stride;
                    e->px += area(q[0], q[1], q[2]);
                }
            memset(e->body, 0, sizeof e->body);
            memcpy(e->body, p, sz < sizeof e->body ? sz : sizeof e->body);
            if (p[0] == 23)                 /* bez bajtów dopełnienia */
                memcpy(e->body + 8, s + imm, sizeof e->body - 8 < (n + 2) * g_stride ? sizeof e->body - 8 : (n + 2) * g_stride);
        }
        if (p[0] == 39)
            for (late = 1, i = 0; i < n; i++) {
                uint32_t v = r32(p + 8 + 12 * i);
                if (v & 1) set_rs(c, 19, v >> 4 & 15);
                if (v & 2) set_rs(c, 20, v >> 8 & 15);
                if (v & 4) set_rs(c, 27, v >> 12 & 1);
            }
        o += sz;
    }
    if (o != len) DIE("strumień kończy się przy %u zamiast %u", o, len);
    return ne;
}

static uint8_t *g_p, *g_s;
static void p8(uint32_t v) { *g_p++ = (uint8_t)v; }
static void p16(uint32_t v) { p8(v); p8(v >> 8); }
static void p32(uint32_t v) { p16(v); p16(v >> 16); }
static void al(void) { while ((uintptr_t)g_p & 3) p8(0xEE); }

/* x i y: zwykle w okolicy ekranu, czasem dowolne bajty (także NaN i nieskończoność). */
static void place(uint8_t *v)
{
    float f[2] = { (float)(int)rnd(3000) - 400 + rnd(16) / 16.0f, (float)(int)rnd(2600) - 300 + rnd(16) / 16.0f };
    if (rnd(6)) memcpy(v, f, 8);
}

static void vertex(uint32_t alpha)
{
    uint32_t i;
    for (i = 0; i < g_stride; i++) p8(i == 0x13 ? alpha : rnd(256));
    place(g_p - g_stride);
}

static int g_rich;                  /* strumienie, w których para ONE z INVSRCCOLOR jest częsta */
static void rs(void)
{
    static const uint32_t id[] = { 1, 19, 20, 21, 26, 27, 27, 40, 7, 22, 14, 14, 15, 15, 24, 25, 52, 3, 44, 45 };
    uint32_t n = rnd(4), i, k;
    p8(8); p8(0); p16(n);
    for (i = 0; i < n; i++) {
        k = g_rich && rnd(2) ? 19 + rnd(2) : id[rnd(20)];
        p32(k);
        if (g_rich && (k == 19 || k == 20) && rnd(4)) { p32(k == 19 ? 2 : 4); continue; }
        p32(k == 1 ? (rnd(2) ? 0 : rnd(60)) : k == 19 ? (rnd(4) ? 5 : 2) : k == 20 ? (rnd(2) ? 6 : rnd(3) ? 4 : 2 + rnd(2))
            : k == 15 ? !rnd(4) : k == 24 ? (rnd(3) ? rnd(256) : rnd(4) ? 0 : 256 + rnd(9)) : k == 25 ? rnd(10) : k == 52 ? !rnd(6)
            : k == 3 || k == 44 || k == 45 ? (rnd(9) ? 1 + rnd(3) : 4) : k == 40 ? !rnd(8) : k == 27 ? rnd(4) != 0 : k == 21 ? rnd(9) : rnd(3));
    }
}

static void gen(int opaque)
{
    uint32_t cmds = rnd(25), n, i, first;
    while (cmds--) {
        uint32_t op = rnd(22), base = rnd(opaque ? 90 : NV);
        n = rnd(8);
        switch (op) {
        case 0: case 1: case 2: rs(); break;
        case 3: case 4:
            n = rnd(3);
            p8(25); p8(0); p16(n);
            for (i = 0; i < n; i++) {
                static const uint32_t ids[] = { 0, 0, 1, 2, 4, 4, 5, 6, 12, 13, 14 };
                uint32_t id = ids[rnd(11)], st = rnd(5) == 0;
                p16(st); p16(id);
                p32(id == 0 ? (rnd(3) ? 0 : rnd(60)) : id == 1 && st ? 1 + !rnd(3) : id == 1 ? 1 + rnd(4) : id == 4 ? (rnd(6) ? 2 + rnd(5) : rnd(12))
                    : id > 6 ? (rnd(9) ? 1 + rnd(3) : 4) : rnd(6) ? rnd(3) : rnd(4) ? rnd(5) | rnd(2) << 5 : 0x10 | rnd(3));
            }
            break;
        case 5: p8(3); p8(0); p16(n); for (i = 0; i < 4 * n; i++) p16(rnd(opaque ? 100 : NV)); break;
        case 6: p8(18); p8(0); p16(n); p16(rnd(opaque ? 70 : NV - 24)); break;
        case 7: p8(19); p8(0); p16(n); p16(base > NV - 10 ? 0 : base); break;
        case 8: p8(21); p8(0); p16(n); p16(base > NV - 10 ? 0 : base); break;
        case 9: case 10: p8(op == 9 ? 20 : 22); p8(0); p16(n); p16(base); for (i = 0; i < n + 2; i++) p16(rnd(10)); break;
        case 11: case 12: p8(26); p8(0); p16(n); p16(base); for (i = 0; i < 3 * n; i++) p16(rnd(10)); break;
        case 13: p8(23); p8(0); p16(n); p32(0); al(); first = rnd(3); for (i = 0; i < n + 2; i++) vertex(first ? 255 : rnd(256)); break;
        case 14: p8(24); p8(0); p16(n); al(); for (i = 0; i < 2 * n; i++) vertex(255); break;
        case 15: p8(1); p8(0); p16(n); for (i = 0; i < 2 * n; i++) p16(rnd(NV)); break;
        case 16: p8(17); p8(0); p16(n); for (i = 0; i < n + 2; i++) p16(rnd(9)); break;
        case 17: p8(27); p8(0); p16(n); p16(0); for (i = 0; i < 2 * n; i++) p16(rnd(NV)); break;
        case 18: p8(42); p8(0); p16(n); for (i = 0; i < 4 + 4 * n; i++) p32(rnd(999)); break;
        case 19: p8(rnd(2) ? 28 : 41); if (g_p[-1] == 28) { p8(0); p16(1); for (i = 0; i < 4; i++) p32(i); }
                 else { p8(0); p16(1); p32(1); p32(2); } break;
        case 20: p8(31); p8(0); p16(1); p32(7); p16(0); p16(n); for (i = 0; i < n; i++) p32(i); break;
        case 21:
            if (rnd(4)) { p8(15 + rnd(2)); p8(0); p16(n); p16(rnd(20)); break; }
            n = rnd(3); p8(39); p8(0); p16(n);
            for (i = 0; i < n; i++) { p32(3); p32(rnd(8) | (rnd(2) ? 2 : 5) << 4 | (rnd(2) ? 4 : 6) << 8 | (rnd(3) != 0) << 12); p32(1); }
            break;
        }
    }
}

static void to_state(const CTX *c, DP2STATE *s)
{
    s->tex = c->tex; s->tss_tex = c->tss[0][0]; s->rs_tex = c->rs[1]; s->colorop = c->tss[0][1];
    s->mapblend = c->rs[21]; s->blend = c->rs[27]; s->dither = c->rs[26];
    s->src = c->rs[19]; s->dst = c->rs[20]; s->edge = c->rs[40];
    s->zwrite = c->rs[14]; s->stencil = c->rs[52];
    s->atest = c->rs[15]; s->aref = c->rs[24]; s->afunc = c->rs[25];
    s->handle = c->tex ? c->h : 0; s->alphaop = c->tss[0][4]; s->aarg1 = c->tss[0][5]; s->aarg2 = c->tss[0][6];
    s->next = c->tss[1][1]; s->border = c->bu | c->bv; s->known = s->mixed = 0;
}

/* Gra: calls wywołań na klatkę, px pikseli do zysku na klatkę od klatki from, idle: w ilu z 8 klatek układ czeka na procesor;
 * flips: czy robi Flip. Zwraca promile wywołań sprawdzonych, a w *late najdłuższą zwłokę (w klatkach) od początku zysku do
 * pierwszego sprawdzenia. */
static unsigned g_idle, g_zpx;
static unsigned play(unsigned frames, unsigned calls, unsigned px, unsigned from, int flips, unsigned *late, unsigned *naps)
{
    DP2GATE g;
    unsigned f, c;
    unsigned long long on = 0;

    memset(&g, 0, sizeof g);
    *late = ~0u;
    for (f = 0; f < frames; f++) {
        for (c = 0; c < calls; c++)
            if (dp2_gate_call(&g)) {
                on++;
                if (f >= from && c == calls / 2) {      /* zysk w jednym wywołaniu na klatkę */
                    dp2_gate_px(&g, px, g_zpx);
                    if (*late == ~0u) *late = f - from;
                }
            }
        if (flips) dp2_gate_flip(&g, f % 8 >= g_idle);
    }
    *naps = g.naps;
    return calls ? (unsigned)(on * 1000 / ((unsigned long long)frames * calls)) : 0;
}

static void gate(void)
{
    unsigned late, naps, r;
    DP2GATE g;

#define GATE(ok, what) do { if (!(ok)) { printf("BŁĄD bramki: %s: sprawdzone %u promili, zwłoka %u, przerwy %u\n", what, r, late, naps); exit(1); } } while (0)
    r = play(4000, 160, 500000, 0, 1, &late, &naps); GATE(r == 1000 && !naps, "NFS3 ma działać cały czas");
    r = play(4000, 20, 0, 0, 1, &late, &naps);       GATE(r < 70 && naps > 20, "GTA III ma spać");
    r = play(4000, 1000, 20000, 0, 1, &late, &naps); GATE(r < 70 && naps > 20, "pasek na 1000 wywołań ma spać");
    r = play(4000, 1000, 600000, 0, 1, &late, &naps); GATE(r == 1000 && !naps, "1000 wywołań z całym ekranem ma działać");
    r = play(4000, 20, 500000, 1000, 1, &late, &naps); GATE(r > 740 && late <= DP2_GATE_OFF, "zysk od klatki 1000");
    r = play(60000, 100, 0, 0, 0, &late, &naps);     GATE(r < 70 && naps > 5, "okno bez Flipów, bez zysku");
    r = play(20000, 100, 500000, 9000, 0, &late, &naps); GATE(r > 350 && late <= DP2_GATE_CALLS * 16 / 100 + 1, "okno bez Flipów, zysk od klatki 9000");
    r = play(500, 3000, 2000000, 0, 0, &late, &naps); GATE(r == 1000 && !naps, "okno bez Flipów, 3000 wywołań");
    r = play(4000, 0, 0, 0, 1, &late, &naps);        GATE(!naps, "menu bez trójkątów nie usypia");
    r = play(4000, 1, 0x80000000u, 0, 1, &late, &naps); GATE(r == 1000 && !naps, "suma pikseli bez przepełnienia");
    g_idle = 4; r = play(4000, 160, 500000, 0, 1, &late, &naps); GATE(r == 1000 && !naps, "układ zajęty w połowie klatek ma wystarczyć");
    g_idle = 5; r = play(4000, 160, 500000, 0, 1, &late, &naps); GATE(r < 70 && naps > 20, "układ czekający na procesor ma uśpić");
    g_idle = 0; g_zpx = 3000000;                /* 3DMark Helicopter: 3 mln pikseli z teksturą na 300 wywołań */
    r = play(4000, 300, 0, 0, 1, &late, &naps);      GATE(r == 1000 && !naps, "Helicopter ma działać cały czas");
    g_zpx = 400000;
    r = play(4000, 1000, 0, 0, 1, &late, &naps);     GATE(r < 70 && naps > 20, "pół ekranu z teksturą na 1000 wywołań ma spać");
    g_zpx = 0;
    memset(&g, 0, sizeof g);                    /* próg co do wywołania: 8 klatek po 10 wywołań */
    for (r = 0; r < 80; r++) { dp2_gate_call(&g); if (r % 10 == 9 && r < 79) dp2_gate_flip(&g, 1); }
    dp2_gate_px(&g, 79 * DP2_GATE_PX, DP2_GATE_PX * DP2_GATE_ZERO); dp2_gate_flip(&g, 1); late = naps = 0;
    GATE(!g.asleep && !g.calls && !g.px, "równo na progu zostaje");
    for (r = 0; r < 80; r++) { dp2_gate_call(&g); if (r % 10 == 9 && r < 79) dp2_gate_flip(&g, 1); }
    dp2_gate_px(&g, 80 * DP2_GATE_PX - 1, DP2_GATE_ZERO - 1); dp2_gate_flip(&g, 1);
    GATE(g.asleep && !dp2_gate_call(&g), "tuż pod progiem zasypia");
    puts("bramka: OK");
}

/* Pole długich poleceń: szacowane z kilku trójkątów, więc sprawdzamy rząd wielkości. big: co drugi trójkąt większy. */
static void long_prims(void)
{
    static uint8_t cmd[8 + 2 * 3 * 3000], buf[40000];
    unsigned n, i, big;

    g_stride = 32;
    g_vtx = calloc(6, 32);
    for (i = 0; i < 6; i++) {
        float f[2] = { i % 3 == 1 ? (i < 3 ? 20 : 60) : 0, i % 3 == 2 ? 10 : 0 };
        memcpy(g_vtx + i * 32, f, 8);
    }
    for (big = 0; big < 2; big++)
        for (n = 1; n <= 3000; n += n < 40 ? 1 : 37) {
            DP2STATE st = { .tex = 1, .colorop = 4, .blend = 1, .src = 5, .dst = 6, .afunc = 8 };
            DP2IN in = { cmd, 6 + 6 * n, g_vtx, 6, 32, NULL, NULL };
            DP2OUT out;
            double want = 100.0 * n + (big ? 200.0 * (n / 2) : 0);
            cmd[0] = 26; cmd[2] = (uint8_t)n; cmd[3] = (uint8_t)(n >> 8);
            for (i = 0; i < 3 * n; i++)
                cmd[6 + 2 * i] = (uint8_t)(i % 3 + (big && i / 3 % 2 ? 3 : 0));
            if (dp2_blend(&in, &st, DP2_ZERO, buf, sizeof buf, &out) != DP2_CHANGED || out.zprims != 1
                || (n <= DP2_PXTRIS || !big ? out.zpx != want : out.zpx < want * 0.45 || out.zpx > want * 1.6)) {
                printf("BŁĄD: pole %u zamiast %.0f przy %u trójkątach\n", out.zpx, want, n);
                exit(1);
            }
        }
    free(g_vtx);
    puts("długie polecenia: OK");
}

int main(int argc, char **argv)
{
    static EV e0[64], e1[64];
    unsigned rounds = argc > 1 ? (unsigned)atoi(argv[1]) : 300000, i, k;
    unsigned long long draws = 0, off = 0, could = 0, on = 0, zcould = 0, changed = 0, broken = 0, full = 0, px, zpx, pixels = 0, tprims = 0, tcould = 0, son = 0, scould = 0, swapped;
    unsigned mine, saved = 0;

    gate();
    long_prims();

    for (g_seed = 1; g_seed <= rounds; g_seed++) {
        CTX c, a, b;
        DP2IN in; DP2STATE st; DP2OUT out;
        uint8_t *raw, *buf, *exact;
        uint32_t len, shift, cap, what;
        int n0, n1, r, opaque;

        g_rnd = g_seed * 2654435761u;
        opaque = rnd(3) != 0;
        g_rich = !rnd(3);
        g_stride = 0x14 + 4 * rnd(2) + 8 * rnd(3);
        g_vtx = malloc(NV * g_stride);
        for (i = 0; i < NV * g_stride; i++) g_vtx[i] = (uint8_t)rnd(256);
        for (i = 0; i < NV; i++) place(g_vtx + i * g_stride);
        for (i = 0; i < NV; i++) g_vtx[i * g_stride + 0x13] = (opaque ? i < 100 : rnd(8) != 0) ? 255 : (uint8_t)rnd(256);
        memset(&c, 0, sizeof c);
        c.tss[0][1] = 1 + rnd(4);
        c.tss[0][4] = rnd(5) ? 2 + rnd(5) : rnd(20); c.tss[0][5] = rnd(5) ? 2 : rnd(5) | rnd(4) << 4; c.tss[0][6] = rnd(5) ? rnd(2) : rnd(5) | rnd(4) << 4;
        c.tss[1][1] = rnd(6) ? 1 : 4; c.bu = !rnd(20); c.bv = !rnd(20);
        c.rs[19] = rnd(4) ? 5 : 2; c.rs[20] = rnd(3) ? 6 : 1 + rnd(4); c.rs[26] = rnd(2); c.rs[27] = rnd(4) != 0;
        c.rs[7] = rnd(2); c.rs[14] = rnd(2); c.rs[15] = !rnd(4); c.rs[24] = rnd(3) ? 0 : rnd(300); c.rs[25] = rnd(8) ? 8 : rnd(9);
        if (g_rich && rnd(2)) { c.rs[19] = 2; c.rs[20] = 4; }
        what = rnd(2) ? DP2_OPAQUE | DP2_ZERO | DP2_TEX | DP2_SCREEN : rnd(16);
        if (rnd(3)) { c.tex = 1; c.h = c.tss[0][0] = 1 + rnd(9); if (rnd(2)) c.rs[1] = c.h; }
        raw = malloc(20000);
        shift = rnd(4);
        g_p = g_s = raw + shift;
        gen(opaque);
        len = (uint32_t)(g_p - g_s);
        exact = malloc(len + 4 + shift);                /* koniec strumienia = koniec bloku */
        exact += ((uintptr_t)g_s - (uintptr_t)exact) & 3;
        memcpy(exact, g_s, len);
        to_state(&c, &st);
        in.cmd = exact; in.len = len; in.vtx = g_vtx; in.nvtx = NV; in.stride = g_stride; in.full = full_tex; in.u = (void *)&full_tex;
        cap = rnd(20) ? 20000 : rnd(len + 200) + 4;
        buf = malloc(cap);
        r = dp2_blend(&in, &st, what, buf, cap, &out);
        a = b = c;
        n0 = run(&a, exact, len, e0, 64);
        for (k = i = 0; i < (unsigned)n0; i++) k |= e0[i].op == 39;     /* blok stanów */
        if ((r == DP2_UNKNOWN) != (k && !(what & DP2_SCREEN)) && r != DP2_FULL) DIE("poprawny strumień uznany za nieznany albo odwrotnie");
        if (r == DP2_FULL) { full++; if (cap == 20000) DIE("brak miejsca w dużym buforze"); }
        if (r == DP2_CHANGED) {
            changed++;
            if (((uintptr_t)out.cmd ^ (uintptr_t)exact) & 3) DIE("inne wyrównanie");
            for (k = i = 0; i < out.nins; i++) k += out.ilen[i];
            if (out.len != len + k) DIE("długość %u, było %u, wstawek %u po razem %u", out.len, len, out.nins, k);
            n1 = run(&b, out.cmd, out.len, e1, 64);
            if (n0 != n1) DIE("zdarzeń %d zamiast %d", n1, n0);
            if (memcmp(&a, &b, sizeof a)) DIE("inny stan na końcu");
        } else {
            memcpy(e1, e0, sizeof e0);
            n1 = n0;
        }
        swapped = 0;
        for (mine = px = zpx = i = 0; i < (unsigned)n0; i++) {
            EV *x = &e0[i], *y = &e1[i];
            int solid = x->nv && x->amin == 255 && x->blend && x->src == 5 && x->dst == 6 && !x->edge
                && (x->op == 3 || (x->op >= 18 && x->op <= 23) || x->op == 26);
            int plain = solid && !x->tex, texd = solid && x->tex && x->keep, free_ = (plain && (what & DP2_OPAQUE)) || (texd && (what & DP2_TEX));
            int zero = x->nv && x->op < 28 && x->blend && x->src == 5 && (x->dst == 6 || x->dst == 2) && !x->edge
                && !x->atest && !x->zbuf && !x->sten && x->aref < 256 && x->afunc >= 1 && x->afunc <= 8;
            int isoff = x->blend && !y->blend, ison = !x->atest && y->atest;
            int scr = x->nv && x->op < 28 && x->blend && x->src == 2 && x->dst == 4 && !x->edge, isscr = x->src != y->src || x->dst != y->dst;
            if (x->op != y->op || x->len != y->len || memcmp(x->body, y->body, sizeof x->body)) DIE("inne polecenie %u", i);
            if (x->tex != y->tex || x->edge != y->edge || x->zbuf != y->zbuf || x->sten != y->sten) DIE("inny stan przy %u", i);
            if (r == DP2_CHANGED && dp2_src_offset(&out, y->at) != x->at)
                DIE("przesunięcie %u -> %u zamiast %u", y->at, dp2_src_offset(&out, y->at), x->at);
            if (x->nv || x->op > 27) {              /* bez trójkątów stan jest obojętny */
                if (isoff && (!free_ || y->dither)) DIE("mieszanie wyłączone źle przy %u (op %u)", i, x->op);
                if (!isoff && (x->blend != y->blend || x->dither != y->dither)) DIE("stan gry zmieniony przy %u", i);
                if (ison && (!zero || y->aref || y->afunc != 5)) DIE("test alfa dołożony źle przy %u (op %u)", i, x->op);
                if (!ison && (x->atest != y->atest || x->aref != y->aref || x->afunc != y->afunc)) DIE("test alfa gry zmieniony przy %u", i);
                if (ison && !(what & DP2_ZERO)) DIE("poprawka, o którą nikt nie prosił, przy %u", i);
            }
            /* Przy wyłączonym mieszaniu współczynniki rysowania są obojętne. */
            if (isscr && (y->src != 10 || y->dst != 2 || !(what & DP2_SCREEN) || !(scr || (x->op < 28 && (!x->blend || !x->nv))))) DIE("para %u, %u zamiast %u, %u przy %u (op %u)", y->src, y->dst, x->src, x->dst, i, x->op);
            if (scr && !x->late && r >= 0 && (what & DP2_SCREEN)) { scould++; if (!isscr) DIE("para niezamieniona przy %u", i); }
            son += scr && isscr; swapped += scr && isscr;
            if (x->late && (isoff || ison)) DIE("oszczędzanie po bloku stanów przy %u", i);
            if (isoff && x->nv) px += x->px;
            if (ison && x->nv) zpx += x->px;
            free_ = free_ && !x->late; texd = texd && !x->late; zero = zero && !x->late;
            draws++; off += isoff && x->nv; could += free_ && r >= 0; tprims += isoff && x->nv && x->tex; tcould += texd && r >= 0 && (what & DP2_TEX);
            if (isoff && x->nv && x->tex) mine++;
            on += ison && x->nv && x->tex; zcould += zero && x->tex && !isoff && r >= 0 && (what & DP2_ZERO);
        }
        if (r == DP2_CHANGED && (out.px != px || out.zpx != zpx)) DIE("pole %u i %u zamiast %llu i %llu", out.px, out.zpx, px, zpx);
        {
            static DP2WALK w;
            if (!dp2_walk(exact, len, g_stride, &w)) DIE("przegląd nieudany");
            if (swapped && !dp2_screen(exact, &w, c.rs[19], c.rs[20])) DIE("dp2_screen pominąłby %llu poleceń", swapped);
            if (r == DP2_CHANGED && out.sprims < swapped) DIE("zamienionych %u, policzonych %llu", out.sprims, swapped);
            saved += !dp2_screen(exact, &w, c.rs[19], c.rs[20]);
        }
        if (r == DP2_CHANGED && out.tprims != mine) DIE("poleceń z teksturą %u zamiast %u", out.tprims, mine);
        pixels += px;
        /* Uszkodzony strumień: obcięty albo z losowym bajtem; ma tylko nie czytać poza końcem. */
        if (len) {
            uint32_t cut = rnd(len + 1);
            uint8_t *bad = malloc(cut ? cut : 1);
            memcpy(bad, exact, cut);
            for (k = rnd(3); k && cut; k--) bad[rnd(cut)] = (uint8_t)rnd(256);
            in.cmd = bad; in.len = cut;
            free(buf); buf = malloc(20000);
            broken += dp2_blend(&in, &st, what, buf, 20000, &out) == DP2_UNKNOWN;
            free(bad);
        }
        free(buf); free(raw); free(g_vtx);
        /* exact przesunięty: zwolnić od początku bloku nie da się po adresie, więc zostaje */
    }
    printf("%u strumieni, zmienionych %llu, bez miejsca %llu, uszkodzonych odrzuconych %llu\n", rounds, changed, full, broken);
    printf("%llu poleceń ze stanem, mieszanie wyłączone w %llu z %llu możliwych, test alfa dołożony w %llu z %llu\n", draws, off, could, on, zcould);
    printf("średnie pole w zmienionym strumieniu %llu pikseli\n", changed ? pixels / changed : 0);
    printf("para zamieniona w %llu poleceniach (pewnych %llu), strumieni bez przeglądania dla niej %u\n", son, scould, saved);
    if (!scould || son < scould || saved < rounds / 5) DIE("za mało zamian albo pominięć");
    printf("z teksturą bez mieszania %llu z %llu możliwych\n", tprims, tcould);
    if (off * 100 < could * 95 || !off) DIE("za mało wyłączonych");
    if (tprims * 100 < tcould * 90 || tprims < rounds / 25) DIE("za mało wyłączonych z teksturą");
    if (on != zcould || !on) DIE("test alfa nie wszędzie, gdzie wolno");
    puts("OK");
    return 0;
}
