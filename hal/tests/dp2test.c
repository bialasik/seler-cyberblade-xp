/* Test hal/dp2.c na Macu (make -C hal test): losowe strumienie DrawPrimitives2 wykonuje prosty
 * interpreter, osobno oryginał i kopię z dp2_opaque. Kolejne rysowania muszą mieć te same polecenia,
 * wierzchołki i stan; różnić może się tylko mieszanie z ditheringiem, wyłączone tam, gdzie wszystkie
 * wierzchołki mają alfę 255, a tekstury nie ma. Stan na końcu i dla poleceń innych niż rysowanie musi
 * być stanem gry. AddressSanitizer pilnuje odczytu poza strumieniem, także w uszkodzonych. Pole bez mieszania musi
 * zgadzać się z policzonym tutaj, a bramka (dp2_gate_*) zasypiać tylko tam, gdzie sprawdzanie się nie opłaca. */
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

typedef struct { uint32_t rs[64], tss[3][32]; int tex; } CTX;       /* pamięci stanów jak w oryginale */
typedef struct { uint8_t op; uint32_t at, len, blend, dither, tex, src, dst, edge, nv, amin, px; uint8_t body[600]; } EV;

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
        if (c->tex)
            c->tss[0][0] = v;
    }
    if (id == 21 && v >= 1 && v <= 8)
        c->tss[0][1] = 4;
}

static void set_tss(CTX *c, uint32_t st, uint32_t id, uint32_t v)
{
    if (st > 2 || id >= 32 || c->tss[st][id] == v)
        return;
    c->tss[st][id] = v;
    if (!st && !id)
        c->tex = v && v < 50;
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
    uint32_t o = 0, n, k, sz, i;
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
            e->edge = c->rs[40]; e->tex = c->tex && c->tss[0][1] != 1;
            e->px = 0;
            if (a == 255 && n && (p[0] == 3 || (p[0] >= 18 && p[0] <= 23) || p[0] == 26))
                for (i = 0; i < n; i++) {
                    int fan = p[0] == 21 || p[0] == 22 || p[0] == 23, l = p[0] == 3 || p[0] == 18 || p[0] == 26;
                    uint32_t j[3] = { l ? 3 * i : fan ? 0 : i, l ? 3 * i + 1 : i + 1, l ? 3 * i + 2 : i + 2 };
                    const uint8_t *q[3];
                    for (k = 0; k < 3; k++) q[k] = p[0] == 23 ? s + imm + j[k] * g_stride : g_vtx + idx[j[k]] * g_stride;
                    e->px += area(q[0], q[1], q[2]);
                }
            memset(e->body, 0, sizeof e->body);
            memcpy(e->body, p, sz < sizeof e->body ? sz : sizeof e->body);
            if (p[0] == 23)                 /* bez bajtów dopełnienia */
                memcpy(e->body + 8, s + imm, sizeof e->body - 8 < (n + 2) * g_stride ? sizeof e->body - 8 : (n + 2) * g_stride);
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

static void rs(void)
{
    static const uint32_t id[] = { 1, 19, 20, 21, 26, 27, 27, 40, 7, 22 };
    uint32_t n = rnd(4), i, k;
    p8(8); p8(0); p16(n);
    for (i = 0; i < n; i++) {
        k = id[rnd(10)];
        p32(k);
        p32(k == 1 ? (rnd(2) ? 0 : rnd(60)) : k == 19 ? (rnd(4) ? 5 : 2) : k == 20 ? (rnd(4) ? 6 : 2)
            : k == 40 ? !rnd(8) : k == 27 ? rnd(4) != 0 : k == 21 ? rnd(9) : rnd(3));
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
                uint32_t id = rnd(3);
                p16(rnd(5) == 0); p16(id);
                p32(id == 0 ? (rnd(3) ? 0 : rnd(60)) : 1 + rnd(4));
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
        case 21: p8(15 + rnd(2)); p8(0); p16(n); p16(rnd(20)); break;
        }
    }
}

static void to_state(const CTX *c, DP2STATE *s)
{
    s->tex = c->tex; s->tss_tex = c->tss[0][0]; s->rs_tex = c->rs[1]; s->colorop = c->tss[0][1];
    s->mapblend = c->rs[21]; s->blend = c->rs[27]; s->dither = c->rs[26];
    s->src = c->rs[19]; s->dst = c->rs[20]; s->edge = c->rs[40];
}

/* Gra: calls wywołań na klatkę, px pikseli do zysku na klatkę od klatki from; flips: czy robi Flip. Zwraca promile wywołań
 * sprawdzonych, a w *late najdłuższą zwłokę (w klatkach) od początku zysku do pierwszego sprawdzenia. */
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
                    dp2_gate_px(&g, px);
                    if (*late == ~0u) *late = f - from;
                }
            }
        if (flips) dp2_gate_flip(&g);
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
    memset(&g, 0, sizeof g);                    /* próg co do wywołania: 8 klatek po 10 wywołań */
    for (r = 0; r < 80; r++) { dp2_gate_call(&g); if (r % 10 == 9 && r < 79) dp2_gate_flip(&g); }
    dp2_gate_px(&g, 80 * DP2_GATE_PX); dp2_gate_flip(&g); late = naps = 0;
    GATE(!g.asleep && !g.calls && !g.px, "równo na progu zostaje");
    for (r = 0; r < 80; r++) { dp2_gate_call(&g); if (r % 10 == 9 && r < 79) dp2_gate_flip(&g); }
    dp2_gate_px(&g, 80 * DP2_GATE_PX - 1); dp2_gate_flip(&g);
    GATE(g.asleep && !dp2_gate_call(&g), "tuż pod progiem zasypia");
    puts("bramka: OK");
}

int main(int argc, char **argv)
{
    static EV e0[64], e1[64];
    unsigned rounds = argc > 1 ? (unsigned)atoi(argv[1]) : 200000, i, k;
    unsigned long long draws = 0, off = 0, could = 0, changed = 0, broken = 0, full = 0, px, pixels = 0;

    gate();

    for (g_seed = 1; g_seed <= rounds; g_seed++) {
        CTX c, a, b;
        DP2IN in; DP2STATE st; DP2OUT out;
        uint8_t *raw, *buf, *exact;
        uint32_t len, shift, cap;
        int n0, n1, r, opaque;

        g_rnd = g_seed * 2654435761u;
        opaque = rnd(3) != 0;
        g_stride = 0x14 + 4 * rnd(2) + 8 * rnd(3);
        g_vtx = malloc(NV * g_stride);
        for (i = 0; i < NV * g_stride; i++) g_vtx[i] = (uint8_t)rnd(256);
        for (i = 0; i < NV; i++) place(g_vtx + i * g_stride);
        for (i = 0; i < NV; i++) g_vtx[i * g_stride + 0x13] = (opaque ? i < 100 : rnd(8) != 0) ? 255 : (uint8_t)rnd(256);
        memset(&c, 0, sizeof c);
        c.tss[0][1] = 1 + rnd(4);
        c.rs[19] = rnd(4) ? 5 : 2; c.rs[20] = rnd(4) ? 6 : 1; c.rs[26] = rnd(2); c.rs[27] = rnd(4) != 0;
        if (!rnd(4)) { c.tex = 1; c.tss[0][0] = 5; if (rnd(2)) c.rs[1] = 5; }
        raw = malloc(20000);
        shift = rnd(4);
        g_p = g_s = raw + shift;
        gen(opaque);
        len = (uint32_t)(g_p - g_s);
        exact = malloc(len + 4 + shift);                /* koniec strumienia = koniec bloku */
        exact += ((uintptr_t)g_s - (uintptr_t)exact) & 3;
        memcpy(exact, g_s, len);
        to_state(&c, &st);
        in.cmd = exact; in.len = len; in.vtx = g_vtx; in.nvtx = NV; in.stride = g_stride;
        cap = rnd(20) ? 20000 : rnd(len + 200) + 4;
        buf = malloc(cap);
        r = dp2_opaque(&in, &st, buf, cap, &out);
        a = b = c;
        n0 = run(&a, exact, len, e0, 64);
        if (r == DP2_UNKNOWN) DIE("poprawny strumień uznany za nieznany");
        if (r == DP2_FULL) { full++; if (cap == 20000) DIE("brak miejsca w dużym buforze"); }
        if (r == DP2_CHANGED) {
            changed++;
            if (((uintptr_t)out.cmd ^ (uintptr_t)exact) & 3) DIE("inne wyrównanie");
            if (out.len != len + out.nins * DP2_INSLEN) DIE("długość %u, było %u, wstawek %u", out.len, len, out.nins);
            n1 = run(&b, out.cmd, out.len, e1, 64);
            if (n0 != n1) DIE("zdarzeń %d zamiast %d", n1, n0);
            if (memcmp(&a, &b, sizeof a)) DIE("inny stan na końcu");
        } else {
            memcpy(e1, e0, sizeof e0);
            n1 = n0;
        }
        for (px = i = 0; i < (unsigned)n0; i++) {
            EV *x = &e0[i], *y = &e1[i];
            int free_ = x->nv && x->amin == 255 && !x->tex && x->blend && x->src == 5 && x->dst == 6 && !x->edge
                && (x->op == 3 || (x->op >= 18 && x->op <= 23) || x->op == 26);
            int isoff = x->blend && !y->blend;
            if (x->op != y->op || x->len != y->len || memcmp(x->body, y->body, sizeof x->body)) DIE("inne polecenie %u", i);
            if (x->tex != y->tex || x->src != y->src || x->dst != y->dst || x->edge != y->edge) DIE("inny stan przy %u", i);
            if (r == DP2_CHANGED && dp2_src_offset(&out, y->at) != x->at)
                DIE("przesunięcie %u -> %u zamiast %u", y->at, dp2_src_offset(&out, y->at), x->at);
            if (x->nv || x->op > 27) {              /* bez trójkątów stan jest obojętny */
                if (isoff && (!free_ || y->dither)) DIE("mieszanie wyłączone źle przy %u (op %u)", i, x->op);
                if (!isoff && (x->blend != y->blend || x->dither != y->dither)) DIE("stan gry zmieniony przy %u", i);
            }
            if (isoff && x->nv) px += x->px;
            draws++; off += isoff && x->nv; could += free_ && r >= 0;
        }
        if (r == DP2_CHANGED && out.px != px) DIE("pole %u zamiast %llu", out.px, px);
        pixels += px;
        /* Uszkodzony strumień: obcięty albo z losowym bajtem; ma tylko nie czytać poza końcem. */
        if (len) {
            uint32_t cut = rnd(len + 1);
            uint8_t *bad = malloc(cut ? cut : 1);
            memcpy(bad, exact, cut);
            for (k = rnd(3); k && cut; k--) bad[rnd(cut)] = (uint8_t)rnd(256);
            in.cmd = bad; in.len = cut;
            free(buf); buf = malloc(20000);
            broken += dp2_opaque(&in, &st, buf, 20000, &out) == DP2_UNKNOWN;
            free(bad);
        }
        free(buf); free(raw); free(g_vtx);
        /* exact przesunięty: zwolnić od początku bloku nie da się po adresie, więc zostaje */
    }
    printf("%u strumieni, zmienionych %llu, bez miejsca %llu, uszkodzonych odrzuconych %llu\n", rounds, changed, full, broken);
    printf("%llu poleceń ze stanem, mieszanie wyłączone w %llu z %llu możliwych\n", draws, off, could);
    printf("średnie pole w zmienionym strumieniu %llu pikseli\n", changed ? pixels / changed : 0);
    if (off * 100 < could * 95 || !off) DIE("za mało wyłączonych");
    puts("OK");
    return 0;
}
