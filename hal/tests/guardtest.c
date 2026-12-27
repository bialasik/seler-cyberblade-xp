/* Test dp2_scan, dp2_edge i dp2_guard z hal/dp2.c na Macu (make -C hal test): losowe strumienie DrawPrimitives2, w których część wierzchołków leży
 * poza zakresem układu. Prosty interpreter rozkłada oryginał i poprawioną kopię na trójkąty, odcinki i punkty. Sprawdza, że:
 * w kopii nic nie wychodzi poza zakres; prymitywy w zakresie są te same co do bajtu i w tej samej kolejności; z przyciętych
 * zostaje dokładnie część w zakresie (pole i środek ciężkości z niezależnego przycinania w double) z właściwymi z, kolorami i
 * teksturami; polecenia stanu się nie zmieniają. Przed przycinaniem dp2_edge: zmienia wierzchołki trójkątów tuż za krawędzią
 * ekranu i nic więcej, a dp2_scan zawsze je zgłasza. AddressSanitizer pilnuje odczytu poza strumieniem, także w uszkodzonych. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dp2.h"

#define DIE(...) do { printf("BŁĄD (ziarno %u): ", g_seed); printf(__VA_ARGS__); puts(""); exit(1); } while (0)
#define NV 60
#define ST 64

static unsigned g_seed;
static uint32_t g_rnd, g_stride, g_cols;
static uint8_t g_vtx[NV * ST];

static uint32_t rnd(uint32_t n) { g_rnd = g_rnd * 1103515245u + 12345u; return (g_rnd >> 12) % n; }
static double frnd(double a, double b) { return a + (b - a) * rnd(100000) / 99999.0; }
static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static float f(const uint8_t *v, int i) { float x; memcpy(&x, v + 4 * i, 4); return x; }
static uint32_t up(uintptr_t base, uint32_t off) { return (uint32_t)(((base + off + 3) & ~(uintptr_t)3) - base); }

typedef struct { int n, state, flat, cmd; uint8_t v[3][ST]; int32_t at[3]; } PRIM;     /* state: skrót poleceń stanu dotąd, cmd: numer polecenia, at: numer w tablicy albo -1 - miejsce w strumieniu */

static int g_edge;
static unsigned long long g_edges, g_edge_imm;

/* Wartości wokół zera i progu 1/512, także z najmniejszych i ujemnych. */
static float edge_value(void)
{
    static const uint32_t k[] = { 0, 0x80000000, 1, 0x80000001, 0x3AFFFFFF, 0x3B000000, 0x3B000001, 0xBAFFFFFF, 0xBB000000, 0x38800000, 0x3851B717,
                                  0xBF000000, 0x3F000000, 0x00800000 };
    float x;
    memcpy(&x, &k[rnd(sizeof k / sizeof *k)], 4);
    return x;
}

static int near_edge(float x) { return x > 0 && x < 1.0f / 512; }

static void vertex(uint8_t *v, int wild)
{
    uint32_t i;
    double w = frnd(0.01, 2), far = rnd(3) ? 2600 : rnd(2) ? 9000 : 3e6;
    float x[16];

    for (i = 0; i < 16; i++) x[i] = (float)frnd(-3, 3);
    x[0] = (float)(wild ? frnd(-far, far) : frnd(-2048, 2047));
    x[1] = (float)(wild ? frnd(-far, far) : frnd(-2048, 2047));
    x[2] = (float)frnd(0, 1); x[3] = (float)w;
    if (!rnd(9)) x[0] = 2047;
    if (!rnd(9)) x[1] = -2048;
    if (g_edge && !rnd(4)) x[rnd(2)] = edge_value();
    if (wild && !rnd(60)) x[rnd(2)] = rnd(2) ? NAN : INFINITY;
    memcpy(v, x, g_stride);
    for (i = 16; i < 16 + g_cols * 4; i++) v[i] = (uint8_t)rnd(256);
}

static int off(const uint8_t *v)
{
    return !(fabsf(f(v, 0)) <= 2048 && fabsf(f(v, 1)) <= 2048);
}

static uint32_t hash(uint32_t h, const uint8_t *p, uint32_t n) { while (n--) h = (h ^ *p++) * 16777619u; return h; }

static int run(const uint8_t *s, uint32_t len, PRIM *pr, int max, uint32_t *end)
{
    uint32_t o = 0, n, sz, i, h = 1, k[3];
    int np = 0, flat = 0, cmd = 0;

    while (o < len) {
        const uint8_t *p = s + o, *base = g_vtx;
        uint32_t nv = 3, cnt, at;

        n = cnt = r16(p + 2);
        cmd++;
        switch (p[0]) {
        case 1: case 2: sz = 4 + 4 * n; break;
        case 3: case 8: case 25: sz = 4 + 8 * n; break;
        case 39: sz = 4 + 12 * n; break;
        case 15: case 16: case 18: case 19: case 21: sz = 6; break;
        case 17: sz = 8 + 2 * n; break;
        case 20: case 22: sz = 10 + 2 * n; break;
        case 23: at = up((uintptr_t)s, o + 8); base = s + at; sz = at + (n + 2) * g_stride - o; break;
        case 24: at = up((uintptr_t)s, o + 4); base = s + at; sz = at + 2 * n * g_stride - o; break;
        case 26: sz = 6 + 6 * n; break;
        case 27: sz = 6 + 4 * n; break;
        case 42: sz = 20 + 16 * n; break;
        default: DIE("interpreter: polecenie %u przy %u", p[0], o);
        }
        if (p[0] == 8)
            for (i = 0; i < n; i++) if (r32(p + 4 + 8 * i) == 9) flat = r32(p + 8 + 8 * i) == 1;
        if (p[0] == 8 || p[0] == 25 || p[0] == 39 || p[0] == 42) { h = hash(h, p, sz); o += sz; continue; }
        if (p[0] == 1) nv = 1;
        if (p[0] == 2 || (p[0] >= 15 && p[0] <= 17) || p[0] == 24 || p[0] == 27) nv = 2;
        for (i = 0; i < cnt; i++) {
            uint32_t j, reps = nv == 1 ? r16(p + 4 + 4 * i) : 1, q;
            for (q = 0; q < reps; q++) {
                for (j = 0; j < 3; j++) k[j] = i * nv + j;
                switch (p[0]) {
                case 1: k[0] = r16(p + 6 + 4 * i) + q; break;
                case 2: k[0] = r16(p + 4 + 4 * i); k[1] = r16(p + 6 + 4 * i); break;
                case 3: for (j = 0; j < 3; j++) k[j] = r16(p + 4 + 8 * i + 2 * j); break;
                case 15: case 18: for (j = 0; j < 3; j++) k[j] += r16(p + 4); break;
                case 16: k[0] = r16(p + 4) + i; k[1] = k[0] + 1; break;
                case 17: k[0] = r16(p + 4) + r16(p + 6 + 2 * i); k[1] = r16(p + 4) + r16(p + 8 + 2 * i); break;
                case 19: case 20: k[0] = i; k[1] = i & 1 ? i + 2 : i + 1; k[2] = i & 1 ? i + 1 : i + 2; break;
                case 21: case 22: case 23: k[0] = i + 1; k[1] = i + 2; k[2] = 0; break;
                case 26: case 27: for (j = 0; j < nv; j++) k[j] = r16(p + 4) + r16(p + 6 + 2 * (i * nv + j)); break;
                }
                if (p[0] == 19 || p[0] == 21) for (j = 0; j < 3; j++) k[j] += r16(p + 4);
                if (p[0] == 20 || p[0] == 22) for (j = 0; j < 3; j++) k[j] = r16(p + 4) + r16(p + 6 + 2 * k[j]);
                if (np == max) DIE("za dużo prymitywów");
                pr[np].n = (int)nv; pr[np].state = (int)h; pr[np].flat = flat; pr[np].cmd = cmd;
                for (j = 0; j < nv; j++) {
                    if (base == g_vtx && k[j] >= NV) DIE("wierzchołek %u spoza tablicy (polecenie %u)", k[j], p[0]);
                    memcpy(pr[np].v[j], base + k[j] * g_stride, g_stride);
                    pr[np].at[j] = base == g_vtx ? (int32_t)k[j] : -1 - (int32_t)(base + k[j] * g_stride - s);
                }
                np++;
            }
        }
        o += sz;
    }
    if (o != len) DIE("strumień kończy się przy %u zamiast %u", o, len);
    *end = h;
    return np;
}

static uint8_t *g_p;
static void p8(uint32_t v) { *g_p++ = (uint8_t)v; }
static void p16(uint32_t v) { p8(v); p8(v >> 8); }
static void p32(uint32_t v) { p16(v); p16(v >> 16); }
static void head(uint32_t op, uint32_t n) { p8(op); p8(0); p16(n); }

static void gen(int wild)
{
    uint32_t cmds = rnd(14), n, i;

    while (cmds--) {
        n = rnd(7);
        switch (rnd(17)) {
        case 0: case 1: head(8, n); for (i = 0; i < n; i++) { p32(rnd(3) ? 9 : 27); p32(1 + rnd(2)); } break;
        case 2: head(25, n); for (i = 0; i < 2 * n; i++) p32(rnd(5)); break;
        case 3: head(3, n); for (i = 0; i < 4 * n; i++) p16(rnd(NV)); break;
        case 4: head(18, n); p16(rnd(NV - 18)); break;
        case 5: head(19, n); p16(rnd(NV - 8)); break;
        case 6: head(21, n); p16(rnd(NV - 8)); break;
        case 7: case 8: head(rnd(2) ? 20 : 22, n); p16(rnd(20)); for (i = 0; i < n + 2; i++) p16(rnd(NV - 20)); break;
        case 9: head(26, n); p16(rnd(20)); for (i = 0; i < 3 * n; i++) p16(rnd(NV - 20)); break;
        case 10: head(23, n); p32(0); while ((uintptr_t)g_p & 3) p8(0xEE);
            for (i = 0; i < n + 2; i++) { vertex(g_p, wild && !rnd(4)); g_p += g_stride; } break;
        case 11: head(24, n); while ((uintptr_t)g_p & 3) p8(0xEE);
            for (i = 0; i < 2 * n; i++) { vertex(g_p, wild && !rnd(4)); g_p += g_stride; } break;
        case 12: head(1, n); for (i = 0; i < n; i++) { p16(rnd(5)); p16(rnd(NV - 5)); } break;
        case 13: head(rnd(2) ? 15 : 16, n); p16(rnd(NV - 14)); break;
        case 14: head(17, n); p16(rnd(20)); for (i = 0; i <= n; i++) p16(rnd(NV - 20)); break;
        case 15: head(rnd(2) ? 27 : 2, n); if (g_p[-4] == 27) p16(rnd(20)); for (i = 0; i < 2 * n; i++) p16(rnd(NV - 20)); break;
        case 16: if (rnd(2)) { head(42, 1); for (i = 0; i < 8; i++) p32(i); } else { head(39, 1); p32(3); p32(1); p32(1); } break;
        }
    }
}

/* Niezależne przycinanie samego położenia: pole ze znakiem i środek ciężkości. */
static double area(double (*v)[2], int n, double *c)
{
    double a = 0;
    int i;

    c[0] = c[1] = 0;
    for (i = 1; i + 1 < n; i++) {
        double q = ((v[i][0] - v[0][0]) * (v[i + 1][1] - v[0][1]) - (v[i][1] - v[0][1]) * (v[i + 1][0] - v[0][0])) / 2;
        a += q;
        c[0] += q * (v[0][0] + v[i][0] + v[i + 1][0]) / 3;
        c[1] += q * (v[0][1] + v[i][1] + v[i + 1][1]) / 3;
    }
    if (fabs(a) > 1e-9) { c[0] /= a; c[1] /= a; }
    return a;
}

static int clipd(double (*v)[2], int n)
{
    double t[12][2];
    int s, i, m;

    for (s = 0; s < 4; s++) {
        double lim = s & 1 ? 2047 : -2048;
        for (i = m = 0; i < n; i++) {
            double *a = v[i], *b = v[(i + 1) % n], da = (a[s >> 1] - lim) * (s & 1 ? -1 : 1), db = (b[s >> 1] - lim) * (s & 1 ? -1 : 1);
            if (da >= 0) memcpy(t[m++], a, 16);
            if ((da >= 0) != (db >= 0)) { double q = da / (da - db); t[m][0] = a[0] + (b[0] - a[0]) * q; t[m][1] = a[1] + (b[1] - a[1]) * q; m++; }
        }
        memcpy(v, t, sizeof t); n = m;
    }
    return n;
}

/* Wartości pierwotnego prymitywu w punkcie wierzchołka v. */
static void check_vertex(const PRIM *o, const uint8_t *v)
{
    double x = f(v, 0), y = f(v, 1), b[3] = { 1, 0, 0 }, w = 0, scale = 1;
    uint32_t i, j;

    if (o->n == 3) {
        double x0 = f(o->v[0], 0), y0 = f(o->v[0], 1), x1 = f(o->v[1], 0) - x0, y1 = f(o->v[1], 1) - y0;
        double x2 = f(o->v[2], 0) - x0, y2 = f(o->v[2], 1) - y0, d = x1 * y2 - x2 * y1;
        double len = fmax(hypot(x1, y1), fmax(hypot(x2, y2), hypot(x2 - x1, y2 - y1)));
        if (fabs(d) < 1e3 || fabs(d) / len < 50) return;       /* bardzo wąski: położenie nie wyznacza wag */
        b[1] = ((x - x0) * y2 - (y - y0) * x2) / d; b[2] = ((y - y0) * x1 - (x - x0) * y1) / d; b[0] = 1 - b[1] - b[2];
        scale = 1 + len / (fabs(d) / len);
    } else {
        double dx = (double)f(o->v[1], 0) - f(o->v[0], 0), dy = (double)f(o->v[1], 1) - f(o->v[0], 1), d = dx * dx + dy * dy;
        if (d < 100) return;
        b[1] = ((x - f(o->v[0], 0)) * dx + (y - f(o->v[0], 1)) * dy) / d; b[0] = 1 - b[1];
    }
    for (i = 0; i < (uint32_t)o->n; i++) w += b[i] * f(o->v[i], 3);
    for (j = 2; j < 4; j++) {
        double e = 0;
        for (i = 0; i < (uint32_t)o->n; i++) e += b[i] * f(o->v[i], (int)j);
        if (fabs(e - f(v, (int)j)) > 2e-3 * scale) DIE("%s = %g zamiast %g", j == 2 ? "z" : "rhw", f(v, (int)j), e);
    }
    for (j = 16; j < 16 + g_cols * 4; j++) {
        double e = 0;
        for (i = 0; i < (uint32_t)o->n; i++) e += b[i] * o->v[o->flat ? 0 : i][j];
        if (fabs(e - v[j]) > 1.8 + 0.3 * scale) DIE("kolor %u zamiast %g", v[j], e);
    }
    for (j = 4 + g_cols; j < g_stride / 4; j++) {
        double e = 0;
        for (i = 0; i < (uint32_t)o->n; i++) e += b[i] * f(o->v[i], (int)j) * f(o->v[i], 3);
        if (w > 0.02 && fabs(e / w - f(v, (int)j)) > 2e-2 * scale / w) DIE("tekstura %g zamiast %g (w %g)", f(v, (int)j), e / w, w);
    }
}

static int same_pos(const PRIM *a, const PRIM *b)
{
    int k, r = a->n == b->n && a->state == b->state;

    for (k = 0; k < a->n; k++) r &= !memcmp(a->v[k], b->v[k], 16);
    return r;
}

/* Czy polecenie b to skrawek przyciętego prymitywu bez pola (długości), a nie pierwszy z następnych prymitywów w zakresie.
 * Gdy wygląda na oba naraz (zdegenerowany prymityw gry), rozstrzyga następne polecenie. */
static int sliver(const PRIM *b, int nb, const PRIM *next, int n)
{
    double q[3][2] = { { 0 } }, c[2], sum = 0;
    int i, k;

    for (i = 0; i < nb && b[i].cmd == b->cmd; i++) {
        for (k = 0; k < b->n; k++) { q[k][0] = f(b[i].v[k], 0); q[k][1] = f(b[i].v[k], 1); }
        sum += b->n == 3 ? fabs(area(q, 3, c)) : hypot(q[1][0] - q[0][0], q[1][1] - q[0][1]);
    }
    if (sum > 1.5) return 0;
    for (; n--; next++)
        if (!off(next->v[0]) && !off(next->v[1]) && (next->n < 3 || !off(next->v[2])))
            return !same_pos(b, next) || (i < nb && same_pos(b + i, next));
    return 1;
}

/* dp2_scan i dp2_edge na strumieniu in; o: prymitywy sprzed zmiany. Zwraca wynik dp2_scan. */
static int check_edge(const DP2IN *in, DP2WALK *w, uint8_t *cmd)
{
    static PRIM o[400], t[400];
    static uint8_t vtx[NV * ST], ref[NV], old[8000];
    uint32_t h0, h1, want = 0, moved = 0, got, i;
    int n, m, x, k, c, r = dp2_scan(in, w), outside = 0;

    n = run(in->cmd, in->len, o, 400, &h0);
    if (r < 0) DIE("poprawny strumień uznany za nieznany");
    for (x = 0; x < n; x++) for (k = 0; k < o[x].n; k++) {
        outside |= off(o[x].v[k]);
        for (c = 0; c < 2; c++) want |= o[x].n == 3 && near_edge(f(o[x].v[k], c));
    }
    if (outside && !(r & DP2_OFF)) DIE("scan nie widzi wierzchołka poza zakresem");
    if (want && !(r & DP2_EDGE)) DIE("scan nie widzi wierzchołka przy krawędzi");
    if (!g_edge && !outside && (r & DP2_EDGE)) DIE("scan widzi krawędź, której nie ma");
    if (!(r & DP2_EDGE)) return r;
    memcpy(vtx, g_vtx, sizeof vtx); memcpy(old, in->cmd, in->len); memset(ref, 0, sizeof ref);
    got = dp2_edge(in);
    m = run(in->cmd, in->len, t, 400, &h1);
    if (m != n || h0 != h1) DIE("edge zmienia polecenia");
    for (x = 0; x < n; x++) for (k = 0; k < o[x].n; k++) {
        if (o[x].n == 3 && o[x].at[k] >= 0) ref[o[x].at[k]] = 1;
        for (c = 0; c < (int)g_stride / 4; c++) {
            float a = f(o[x].v[k], c), b = f(t[x].v[k], c);
            if (o[x].n == 3 && c < 2 && near_edge(a)) { if (memcmp(&b, "\0\0\0\0", 4)) DIE("zostało %g", b); }
            else if (memcmp(&a, &b, 4) && !(c < 2 && near_edge(a) && b == 0 && o[x].at[k] >= 0)) DIE("zmienione %g na %g", a, b);
        }
    }
    for (i = 0; i < NV; i++)
        if (!ref[i] && memcmp(vtx + i * g_stride, g_vtx + i * g_stride, g_stride)) DIE("zmieniony wierzchołek %u, którego nie ma w trójkącie", i);
    for (i = 0; i < NV; i++) moved += memcmp(vtx + i * g_stride, g_vtx + i * g_stride, g_stride) != 0;
    for (i = 0; i < in->len; i++) if (cmd[i] != old[i]) { want |= 2; break; }
    if ((got != 0) != ((want & 1) != 0)) DIE("licznik %u, a wierzchołki przy krawędzi: %u", got, want & 1);
    if (got < moved) DIE("licznik %u, zmienione %u", got, moved);
    if (dp2_edge(in)) DIE("drugi raz coś zmienia");
    g_edges += got; g_edge_imm += want >> 1;
    return r;
}

int main(int argc, char **argv)
{
    static PRIM a[400], b[4000];
    unsigned first = argc > 1 ? (unsigned)atoi(argv[1]) : 1, rounds = argc > 2 ? (unsigned)atoi(argv[2]) : 50000, i, j;
    unsigned long long good = 0, cut = 0, gone = 0, same = 0, full = 0, reject = 0;

    alarm(100);                                 /* zapętlenie to też błąd */
    for (g_seed = first; g_seed < first + rounds; g_seed++) {
        uint8_t raw[8000], *s = raw + g_seed % 4, *exact, *buf;
        uint32_t len, cap, ha, hb;
        int wild, na, nb, r, x, y, flat0 = 0;
        DP2IN in; DP2OUT out;

        g_rnd = g_seed * 2654435761u;
        g_cols = rnd(3); g_stride = 16 + 4 * g_cols + 8 * rnd(3);
        wild = rnd(4) != 0;
        g_edge = rnd(3) == 0;
        j = (unsigned)g_edge; g_edge &= (int)rnd(2);            /* czasem tylko wierzchołki w strumieniu są przy krawędzi */
        for (i = 0; i < NV; i++) vertex(g_vtx + i * g_stride, wild && !rnd(5));
        g_edge = (int)j;
        g_p = s; gen(wild); len = (uint32_t)(g_p - s);
        exact = malloc(len + 8); exact += ((uintptr_t)s - (uintptr_t)exact) & 3; memcpy(exact, s, len);
        in.cmd = exact; in.len = len; in.vtx = g_vtx; in.nvtx = NV; in.stride = g_stride;
        cap = rnd(20) ? 65536 : rnd(len + 300) + 1;
        buf = malloc(cap);
        r = check_edge(&in, &out.w, exact);
        r = r & DP2_OFF ? dp2_guard(&in, g_cols, flat0, buf, cap, &out) : DP2_SAME;
        na = run(exact, len, a, 400, &ha);
        if (r == DP2_UNKNOWN) DIE("poprawny strumień uznany za nieznany");
        if (r == DP2_FULL) { full++; if (cap == 65536) DIE("brak miejsca w dużym buforze"); goto broken; }
        for (x = 0, j = 0; x < na; x++) for (y = 0; y < a[x].n; y++) j |= (unsigned)off(a[x].v[y]);
        if (r == DP2_SAME) { same++; if (j) DIE("zostawiony trójkąt poza zakresem"); goto broken; }
        if (!j && !wild) DIE("zmiana bez potrzeby");
        nb = run(out.cmd, out.len, b, 4000, &hb);
        if (ha != hb) DIE("inne polecenia stanu");
        for (x = y = 0; x < na; x++) {
            PRIM *o = &a[x];
            int bad = 0, nan = 0, k, n;
            for (k = 0; k < o->n; k++) { bad |= off(o->v[k]); nan |= !isfinite(f(o->v[k], 0)) || !isfinite(f(o->v[k], 1)); }
            if (!bad) {
                if (y >= nb || b[y].n != o->n || b[y].state != o->state) DIE("brak prymitywu %d", x);
                for (k = 0; k < o->n; k++) {
                    /* przepisany wierzchołek (_IMM, odcinek) przy cieniowaniu płaskim ma barwę pierwszego */
                    if (memcmp(b[y].v[k], o->v[k], 16) || memcmp(b[y].v[k] + 16 + 4 * g_cols, o->v[k] + 16 + 4 * g_cols, g_stride - 16 - 4 * g_cols)
                        || (memcmp(b[y].v[k] + 16, o->v[k] + 16, 4 * g_cols) && !(o->flat && !memcmp(b[y].v[k] + 16, o->v[0] + 16, 4 * g_cols))))
                        DIE("inny wierzchołek %d prymitywu %d", k, x);
                }
                y++; good++;
                continue;
            }
            if (o->n == 1 || nan) { gone++; continue; }
            if (o->n == 3) {
                double p[12][2], q[3][2], c[2], d[2], c2[2] = { 0, 0 }, e, sum = 0, big = 0;
                for (k = 0; k < 3; k++) { p[k][0] = f(o->v[k], 0); p[k][1] = f(o->v[k], 1); big = fmax(big, fmax(fabs(p[k][0]), fabs(p[k][1]))); }
                n = clipd(p, 3); e = area(p, n, c);
                /* Przycięty trójkąt to jedno polecenie. Skrawek bez pola może zniknąć: wtedy polecenie należy do następnych. */
                if (y < nb && b[y].n == 3 && b[y].state == o->state && (fabs(e) > 0.5 || (n >= 3 && sliver(b + y, nb - y, a + x + 1, na - x - 1)))) {
                    int cmd = b[y].cmd;
                    for (; y < nb && b[y].cmd == cmd; y++) {
                        double t;
                        for (k = 0; k < 3; k++) { if (off(b[y].v[k])) DIE("poza zakresem"); q[k][0] = f(b[y].v[k], 0); q[k][1] = f(b[y].v[k], 1); check_vertex(o, b[y].v[k]); }
                        t = area(q, 3, d); sum += t; c2[0] += t * d[0]; c2[1] += t * d[1];
                    }
                }
                if (fabs(sum - e) > 1e-4 * fabs(e) + 2.5 + big * 5e-3) DIE("pole %g zamiast %g (prymityw %d z %d)", sum, e, x, na);
                if (fabs(e) > 5000 + big && (fabs(c2[0] / sum - c[0]) > 2 || fabs(c2[1] / sum - c[1]) > 2)) DIE("inne miejsce");
                cut++;
            } else {
                double t0 = 0, t1 = 1, x0 = f(o->v[0], 0), y0 = f(o->v[0], 1), dx = f(o->v[1], 0) - x0, dy = f(o->v[1], 1) - y0, l;
                int s1;
                for (s1 = 0; s1 < 4; s1++) {
                    double p0 = s1 & 2 ? y0 : x0, dd = s1 & 2 ? dy : dx, lo = s1 & 1 ? 2047 - p0 : p0 + 2048, m = s1 & 1 ? dd : -dd;
                    if (m == 0) { if (lo < 0) t1 = -1; } else if (m > 0) t1 = fmin(t1, lo / m); else t0 = fmax(t0, lo / m);
                }
                l = t1 > t0 ? (t1 - t0) * hypot(dx, dy) : 0;
                if (y < nb && b[y].n == 2 && b[y].state == o->state && l > 0.5) {
                    double g = hypot(f(b[y].v[1], 0) - f(b[y].v[0], 0), f(b[y].v[1], 1) - f(b[y].v[0], 1));
                    if (off(b[y].v[0]) || off(b[y].v[1])) DIE("odcinek poza zakresem");
                    if (fabs(g - l) > 1e-3 * l + 1.5) DIE("odcinek %g zamiast %g", g, l);
                    check_vertex(o, b[y].v[0]); check_vertex(o, b[y].v[1]);
                    y++; cut++;
                } else if (l > 0.5) DIE("brak odcinka %g", l);
                else if (y < nb && b[y].n == 2 && b[y].state == o->state && sliver(b + y, nb - y, a + x + 1, na - x - 1)) y++;
                else gone++;
            }
        }
        if (y != nb) DIE("%d prymitywów za dużo", nb - y);
broken:
        if (len) {                                      /* obcięty albo z losowym bajtem: tylko nie czytać poza końcem */
            uint32_t n = rnd(len + 1);
            uint8_t *bad = malloc(n ? n : 1);
            memcpy(bad, exact, n);
            if (n && rnd(2)) bad[rnd(n)] = (uint8_t)rnd(256);
            in.cmd = bad; in.len = n;
            r = dp2_scan(&in, &out.w);
            reject += r == DP2_UNKNOWN;
            if (r > 0 && (r & DP2_EDGE)) dp2_edge(&in);
            if (r > 0 && (r & DP2_OFF)) dp2_guard(&in, g_cols, 0, buf, cap, &out);
            free(bad);
        }
        free(buf);
    }
    printf("guard: %u strumieni, bez zmian %llu, bez miejsca %llu; prymitywów bez zmian %llu, przyciętych %llu, pustych %llu; uszkodzonych odrzuconych %llu; przy krawędzi %llu, strumieni z _IMM przy krawędzi %llu\nOK\n",
           rounds, same, full, good, cut, gone, reject, g_edges, g_edge_imm);
    return 0;
}
