/* Test texup.c na Macu (make -C hal test): losowe strumienie z TEXBLT na modelu oryginału i układu. Listy idą do pierścienia
 * czterech buforów, a układ wykonuje je z opóźnieniem, także w trakcie naszych kopii. Każdy trójkąt pamięta, co powinien
 * zobaczyć w teksturach w kolejności gry, i porównuje to z pamięcią karty w chwili rysowania. Pamięć po zniszczonych teksturach
 * wraca od razu do użytku, a wpisy tekstur są używane ponownie, jak w sterowniku.
 * Między strumieniami gra wgrywa tekstury przez DirectDraw Blt (texblt.c), które potrafią przenieść się do puli: base to adres,
 * spod którego czyta układ, home właściwa pamięć. Pamięć w kolejności gry (g_sh) zna tylko home.
 * Przy każdym trójkącie tekstura, którą texalpha.c uznaje za nieprzezroczystą, musi taka być w kolejności gry. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dp2.h"
#include "texblt.h"
#include "texalpha.h"

#define DIE(...) do { printf("BŁĄD (ziarno %u): ", g_seed); printf(__VA_ARGS__); puts(""); exit(1); } while (0)
#define NS   40                     /* uchwyty 1..NS-1 */
#define VID  (48u << 10)
#define POOL (TB_PAGES * TB_PAGE)
#define NB   4

static unsigned g_seed;
static uint32_t g_rnd;
static uint32_t rnd(uint32_t n) { g_rnd = g_rnd * 1103515245u + 12345u; return (g_rnd >> 12) % n; }

typedef struct { int used, video, plain; uint32_t bpp, levels, w[12], h[12], pitch[12], off[12], size; uint8_t *base, *home; int pal, spal; uint32_t mask; } SURF;
static SURF __attribute__((aligned(16))) g_s[NS];
static uint8_t *g_vid, *g_sh;       /* pamięć karty naprawdę i w kolejności gry */
static uint8_t g_sys[NS][4096], g_ram[POOL];
static TEXUP t;
static TEXBLT g_b;
static TEXALPHA g_a;
static uint32_t g_stream;
static unsigned long long g_solid, g_found;

/* Losowe teksele: bez przezroczystych, z jednym przezroczystym albo dowolne. bytes: wiersz, sp: pitch. */
static void paint(uint8_t *p, uint32_t sp, uint32_t bytes, uint32_t rows, uint32_t bpp, uint32_t mask, int kind)
{
    uint32_t x, y, hole = rnd(rows * bytes * 8 / bpp);
    for (y = 0; y < rows; y++)
        for (x = 0; x < bytes; x++) {
            uint32_t m = mask >> x % 4 * 8 & 0xFF;
            p[y * sp + x] = (uint8_t)rnd(256);
            if (kind && !(kind == 2 && (y * bytes + x) / (bpp / 8) == hole)) p[y * sp + x] |= (uint8_t)m;
            else if (kind == 2) p[y * sp + x] &= (uint8_t)~m;
        }
}
/* Czy cały poziom ma pełną alfę w kolejności gry. */
static int solid(const SURF *q, uint32_t l)
{
    const uint8_t *p = g_sh + (q->home - g_vid) + q->off[l];
    uint32_t x, y;
    for (y = 0; y < q->h[l]; y++)
        for (x = 0; x < q->w[l] * q->bpp / 8; x++)
            if (~p[y * q->pitch[l] + x] & (q->mask >> x % 4 * 8 & 0xFF)) return 0;
    return 1;
}
static void surf_lose(SURF *q, int gone)
{
    uint32_t l;
    for (l = 0; l < q->levels; l++)
        if (gone) ta_free(&g_a, (uintptr_t)(q->home + q->off[l])); else ta_lose(&g_a, (uintptr_t)(q->home + q->off[l]));
}

/* Operacje w liście: trójkąt z tym, co ma zobaczyć, kopia w karcie, wypełnienie. */
typedef struct { int kind; uint32_t off, len, to; uint8_t *want; } OP;
enum { DRAW, BLIT, FILL, PAINT };
typedef struct { OP *op; int n, cap, closed; } LIST;
static LIST g_l[NB];
static int g_cur, g_kick, g_run = -1, g_pos;       /* zapisywana, następna do uruchomienia, uruchomiona i jej postęp */
static uint32_t g_no;               /* numer bieżącej listy */
static int g_mode;
static unsigned long long g_draws, g_copy, g_direct, g_wait, g_left, g_reason[TU_NCOUNT];

static void put3(int kind, uint32_t off, uint32_t len, uint32_t to, uint32_t seen)
{
    LIST *l = &g_l[g_cur];
    OP *o;

    if (l->n == l->cap) l->op = realloc(l->op, (l->cap = l->cap * 2 + 64) * sizeof *l->op);
    o = &l->op[l->n++];
    o->kind = kind; o->off = off; o->len = len; o->to = to; o->want = NULL;
    if (kind == DRAW) { o->want = malloc(len); memcpy(o->want, g_sh + seen, len); }
}
static void put(int kind, uint32_t off, uint32_t len, uint32_t to) { put3(kind, off, len, to, off); }

static void gpu(int steps)
{
    while (g_run >= 0 && steps--) {
        LIST *l = &g_l[g_run];
        OP *o = &l->op[g_pos];
        if (g_pos == l->n) { l->n = 0; g_run = -1; return; }
        g_pos++;
        if (o->kind == DRAW) {
            if (memcmp(g_vid + o->off, o->want, o->len)) DIE("trójkąt widzi złą teksturę (pamięć %u, %u B)", o->off, o->len);
            free(o->want); g_draws++;
        } else if (o->kind == BLIT) memmove(g_vid + o->to, g_vid + o->off, o->len);
        else if (o->kind == PAINT) memset(g_vid + o->off, (int)o->to, o->len);
    }
}

static void drain(void) { gpu(1 << 30); gpu(1); }
static void kick(void)
{
    if (g_kick == g_cur) return;
    drain();
    if (g_l[g_kick].closed) { g_l[g_kick].closed = 0; g_run = g_kick; g_pos = 0; }
    g_kick = (g_kick + 1) % NB;
}
static void close_list(void)
{
    if (!g_l[g_cur].n) return;
    g_l[g_cur].closed = 1;
    g_cur = (g_cur + 1) % NB; g_no++;
    if ((g_cur + 1) % NB == g_kick) kick();
    if (g_run == g_cur) drain();
}
static void finish(void) { close_list(); while (g_kick != g_cur) kick(); drain(); }

/* ---- to, co HAL podaje texup.c ---- */
static uintptr_t t_entry(void *u, uint32_t h) { (void)u; return h && h < NS && g_s[h].used ? (uintptr_t)&g_s[h] : 0; }
static int g_tex[3];
static int g_rt, g_blk[4];
static uint32_t t_bound(void *u, uint32_t i) { return t_entry(u, (uint32_t)g_tex[i]) ? (uint32_t)g_tex[i] : 0; }
static int t_describe(void *u, uintptr_t e, TUSURF *s)
{
    SURF *q = (SURF *)e; uint32_t i;
    (void)u;
    s->video = q->video; s->plain = q->plain; s->bpp = q->bpp; s->levels = q->levels;
    for (i = 0; i < q->levels; i++) { s->w[i] = q->w[i]; s->h[i] = q->h[i]; s->pitch[i] = q->pitch[i]; s->bits[i] = q->base + q->off[i]; }
    return 1;
}
static int t_idle(void *u) { (void)u; gpu((int)rnd(3)); gpu(0); if (g_run >= 0 && g_pos == g_l[g_run].n) gpu(1); return g_run < 0; }
static int t_wait(void *u) { (void)u; if (!rnd(200)) return 0; drain(); g_wait++; return 1; }
static void t_copy(void *u, uint8_t *d, uint32_t dp, const uint8_t *s, uint32_t sp, uint32_t bytes, uint32_t rows)
{
    int i, after = 0;
    (void)u;
    if (d >= g_ram && d < g_ram + POOL) {
        if (d + dp * (rows - 1) + bytes > g_ram + POOL) DIE("kopia poza kopią puli");
        while (rows--) { memcpy(d, s, bytes); d += dp; s += sp; }
        return;
    }
    if (d < g_vid || d + dp * (rows - 1) + bytes > g_vid + VID + POOL) DIE("kopia poza pamięcią");
    if (g_run >= 0) {
        if (g_mode == 1) DIE("zapis w trakcie rysowania w trybie 1");
        for (i = 0; i < g_l[g_run].n; i++) {
            if (g_l[g_run].op[i].kind == DRAW) after = 1;
            else if (after && g_l[g_run].op[i].kind != PAINT) DIE("zapis przy operacji 2D za trójkątem");
        }
        g_direct++;
    }
    while (rows--) { memcpy(d, s, bytes); d += dp; s += sp; if (!rnd(4)) gpu(1); }
    g_copy++;
}
static void t_link(void *u, uintptr_t d, uintptr_t s) { (void)u; ((SURF *)d)->pal = ((SURF *)s)->pal; }
static void t_touch(void *u, uintptr_t d) { (void)u; tb_touch(&g_b, d); }
static void t_wrote(void *u, uintptr_t de, uintptr_t se, uint32_t l, const uint8_t *p, uint32_t sp, uint32_t bytes, uint32_t rows, int whole)
{
    SURF *d = (SURF *)de, *s = (SURF *)se;
    (void)u;
    if (!s) { surf_lose(d, 0); return; }
    ta_put(&g_a, (uintptr_t)(d->home + d->off[l]), d->mask == s->mask ? d->mask : 0, p, sp, bytes, rows, whole, g_stream);
}
static const TUOPS k_ops = { t_entry, t_bound, t_describe, t_idle, t_wait, t_copy, t_link, t_touch, t_wrote };
#define RUNNING (g_no - (uint32_t)((g_cur - g_kick + NB) % NB) - 1)
static int b_next(void *u) { (void)u; if (!rnd(200)) return 0; drain(); if (g_kick == g_cur) return 0; kick(); t.running = RUNNING; return 1; }
static int b_drain(void *u) { (void)u; finish(); tu_lists(&t, g_no, 0); t.running = RUNNING; return rnd(50) != 0; }
static void b_move(void *u, uintptr_t e, uint8_t *bits)
{
    SURF *q = (SURF *)e;
    uint32_t y, w = q->w[0] * q->bpp / 8;
    (void)u;
    for (y = 0; y < q->h[0]; y++)   /* resztę wiersza za tekselami model porównuje, a układ jej nie czyta */
        memcpy(bits + y * q->pitch[0] + w, g_sh + (q->home - g_vid) + y * q->pitch[0] + w, q->pitch[0] - w);
    q->base = bits;
}
static int b_alive(void *u, uintptr_t e, void *key, uint8_t *home) { SURF *q = (SURF *)e; (void)u; return q->used && key == q && q->home == home; }
static const TBOPS k_bops = { b_next, b_drain, b_move, b_alive };
static unsigned long long g_up[TB_NCOUNT], g_blts;

/* ---- model oryginału ---- */
static void draw(void)
{
    int i;
    for (i = 0; i < 3; i++) {
        SURF *q = &g_s[g_tex[i]];
        if (!g_tex[i] || !q->used || !q->video) continue;
        if (q->pal != q->spal) DIE("zła paleta");
        if (g_tex[i] >= 16 && q->mask) {            /* 12..15 bywają celem rysowania: HAL pomija takie tekstury */
            uint32_t l; int yes = 1, is = 1;
            for (l = 0; l < q->levels; l++) { yes &= ta_opaque(&g_a, (uintptr_t)(q->home + q->off[l]), g_stream); is &= solid(q, l); }
            if (yes && !is) DIE("tekstura %d uznana za nieprzezroczystą", g_tex[i]);
            g_solid += is; g_found += yes;
        }
        put3(DRAW, (uint32_t)(q->base - g_vid), q->size, 0, (uint32_t)(q->home - g_vid));
    }
    if (!g_l[g_cur].n || rnd(2)) put(DRAW, 0, 0, 0);
    if (g_rt && g_s[g_rt].used && g_s[g_rt].video) {
        uint32_t c = rnd(256), off = (uint32_t)(g_s[g_rt].base - g_vid);
        if (g_s[g_rt].base != g_s[g_rt].home) DIE("cel rysowania w puli");
        put(PAINT, off, g_s[g_rt].pitch[0] * g_s[g_rt].h[0], c);
        memset(g_sh + off, (int)c, g_s[g_rt].pitch[0] * g_s[g_rt].h[0]);
    }
}
/* Kopia poziom po poziomie według D3D; mem: 0 w kolejności gry, 1 naprawdę, 2 jako operacje w liście. */
static void texblt(const uint32_t *c, int mem)
{
    SURF *d = &g_s[c[0]], *s = &g_s[c[1]];
    uint32_t l, k = 0, y;
    int32_t r[4], x = (int32_t)c[2], yy = (int32_t)c[3];

    memcpy(r, c + 4, 16);
    while (k < s->levels && s->w[k] > d->w[0]) { k++; r[0] /= 2; r[1] /= 2; r[2] /= 2; r[3] /= 2; }
    for (l = 0; l < d->levels && l + k < s->levels; l++) {
        uint32_t n = (uint32_t)(r[2] - r[0]) * s->bpp / 8;
        for (y = 0; y < (uint32_t)(r[3] - r[1]); y++) {
            uint32_t to = (uint32_t)((mem ? d->base : d->home) - g_vid) + d->off[l] + ((uint32_t)yy + y) * d->pitch[l] + (uint32_t)x * d->bpp / 8;
            uint32_t from = s->off[l + k] + ((uint32_t)r[1] + y) * s->pitch[l + k] + (uint32_t)r[0] * s->bpp / 8;
            if (s->video) from += (uint32_t)((mem ? s->base : s->home) - g_vid);
            if (mem == 0) memmove(g_sh + to, s->video ? g_sh + from : s->base + from, n);
            else if (mem == 1) memmove(g_vid + to, s->base + from, n);
            else put(BLIT, from, n, to);
        }
        r[0] /= 2; r[1] /= 2; r[2] = (r[2] + 1) / 2; r[3] = (r[3] + 1) / 2; x /= 2; yy /= 2;
    }
}

static void original(const uint8_t *in, const uint8_t *want, uint32_t len)
{
    uint32_t o, n, i;

    for (o = 0; o < len; o += dp2_op_size(in + o, len - o, 28)) {
        const uint32_t *a = (const uint32_t *)(in + o + 4), *b = (const uint32_t *)(want + o + 4);
        n = in[o + 2] | (uint32_t)in[o + 3] << 8;
        if (!rnd(4)) gpu((int)rnd(3));
        switch (in[o]) {
        case 8: for (i = 0; i < n; i++) if (a[i * 2] == 1) g_tex[0] = (int)a[i * 2 + 1]; break;
        case 25: for (i = 0; i < n; i++) if (!(a[i * 2] >> 16)) g_tex[a[i * 2] & 3] = (int)a[i * 2 + 1]; break;
        case 41: if (a[0]) g_rt = (int)a[0]; break;
        case 39: g_tex[0] = g_blk[a[1] & 3]; break;
        case 30: for (i = 0; i < n; i++) if (a[i * 3 + 2] < NS) g_s[a[i * 3 + 2]].pal = g_s[a[i * 3 + 2]].spal = (int)a[i * 3]; break;
        case 42: put(FILL, 0, 0, 0); break;
        case 18: draw(); if (!rnd(60)) close_list(); break;
        case 38:
            for (i = 0; i < n; i++, a += 9, b += 9) {
                if (!b[0] || !b[1] || !g_s[b[0]].used || !g_s[b[1]].used) continue;
                if (a[1]) {
                    if (g_s[b[1]].video) texblt(b, 2); else { finish(); texblt(b, 1); }
                    g_s[b[0]].pal = g_s[b[1]].pal;
                    g_left++;
                }
                texblt(b, 0);
                g_s[b[0]].spal = g_s[b[1]].spal;
            }
        }
    }
}

/* ---- gra ---- */
static int place(uint32_t size)     /* wolne miejsce, najchętniej świeżo zwolnione */
{
    uint32_t t, i;
    for (t = 0; t < 30; t++) {
        uint32_t at = rnd((VID - size) / 32) * 32;
        for (i = 1; i < NS; i++)
            if (g_s[i].used && g_s[i].video && at < g_s[i].home - g_vid + g_s[i].size && g_s[i].home - g_vid < at + size) break;
        if (i == NS) return (int)at;
    }
    return -1;
}
static void refill(SURF *q)
{
    uint32_t l, i, kind = rnd(5) ? 1 + !rnd(4) : 0;
    for (i = 0; i < q->size; i++) q->base[i] = (uint8_t)rnd(256);
    for (l = 0; l < q->levels; l++) paint(q->base + q->off[l], q->pitch[l], q->w[l] * q->bpp / 8, q->h[l], q->bpp, q->mask, kind == 2 && rnd(3) ? 1 : (int)kind);
}
static void create(uint32_t h)
{
    SURF *q = &g_s[h];
    uint32_t w, hh, l, at = 0, gap = rnd(3) == 0;

    memset(q, 0, sizeof *q);
    q->bpp = 8u << rnd(3); q->plain = rnd(12) != 0; q->video = h >= 12;
    w = 4u << rnd(3); hh = 4u << rnd(3);
    q->levels = rnd(2) ? 1 : 6;
    for (l = 0; l < q->levels; l++) {
        q->w[l] = w; q->h[l] = hh; q->pitch[l] = (w * q->bpp / 8 + 7) & ~7u; q->off[l] = at; at += q->pitch[l] * hh; if (gap && q->levels > 1 && !rnd(3)) at += 32u * rnd(12);
        if (w == 1 && hh == 1) { q->levels = l + 1; break; }
        w = w > 1 ? w / 2 : 1; hh = hh > 1 ? hh / 2 : 1;
    }
    q->size = at;
    if (q->video) { int p = place(at); if (p < 0) return; q->base = g_vid + p; } else q->base = g_sys[h];
    q->home = q->base;
    q->mask = q->bpp == 16 ? (rnd(3) ? 0x80008000u : rnd(2) ? 0xF000F000u : 0) : q->bpp == 32 ? (rnd(4) ? 0xFF000000u : 0) : 0;
    if (!q->video) refill(q);
    q->used = 1; q->pal = q->spal = (int)rnd(5);
    t.gen++;
}
static void sync_lists(int *lost) { tu_lists(&t, g_no, *lost); t.running = RUNNING; *lost = 0; }

/* Wgranie przez DirectDraw: cały poziom albo prostokąt, z pamięci programu. */
static void dd_blt(int *lost)
{
    static uint8_t src[4096];
    uint32_t h = 12 + (rnd(3) ? 4 + rnd(4) : rnd(NS - 12)), l, i, sp, at, bytes, rows, off;
    SURF *q = &g_s[h];
    TBUP p;
    int moves, r;

    if (!q->used || !q->plain) return;
    l = rnd(q->levels);
    moves = q->levels == 1 && h >= 16;     /* 12..15 bywają celem rysowania */
    if (!moves && q->base != q->home) DIE("przeniesiona tekstura, której nie wolno");
    at = 0; bytes = q->w[l] * q->bpp / 8; rows = q->h[l];
    p.width = bytes; p.height = rows;
    if (!rnd(4)) { uint32_t x = rnd(q->w[l]), y = rnd(rows); at = y * q->pitch[l] + x * q->bpp / 8; bytes -= x * q->bpp / 8; rows -= y; if (rnd(2)) rows = 1; }
    sp = bytes + rnd(3) * 4;
    for (i = 0; i < sp * rows; i++) src[i] = (uint8_t)rnd(256);
    paint(src, sp, bytes, rows, q->bpp, q->mask, rnd(5) ? 1 + !rnd(4) : 0);
    p.entry = moves ? (uintptr_t)q : 0; p.key = moves ? (void *)q : (void *)&q->off[l];
    p.bits = q->home + q->off[l]; p.pitch = q->pitch[l]; p.at = at; p.bytes = bytes; p.rows = rows; p.src = src; p.sp = sp;
    sync_lists(lost);
    tu_start(&t);
    r = tb_upload(&g_b, &t, &k_ops, &k_bops, NULL, &p);
    off = (uint32_t)(p.bits - g_vid) + at;
    if (!r) {
        if (q->base != q->home) DIE("oryginał dostał teksturę z puli");
        finish();
    }
    for (i = 0; i < rows; i++) {
        memcpy(g_sh + off + i * p.pitch, src + i * sp, bytes);
        if (!r) memcpy(g_vid + off + i * p.pitch, src + i * sp, bytes);
    }
    ta_put(&g_a, (uintptr_t)p.bits, q->mask, src, sp, bytes, rows, !at && bytes == p.width && rows == p.height, g_stream);
    g_blts++;
}
/* Lock: program widzi właściwą treść i może ją zmienić. */
static void dd_lock(int *lost)
{
    SURF *q = &g_s[12 + rnd(NS - 12)];
    uint32_t off = (uint32_t)(q->home - g_vid), l, y, i;

    if (!q->used) return;
    ta_lose(&g_a, (uintptr_t)(q->home + q->off[0]));
    if (tb_find(&g_b, q)) { sync_lists(lost); tb_home(&g_b, &t, &k_ops, &k_bops, NULL, q); }
    finish();
    if (q->base != q->home) DIE("Lock tekstury z puli");
    for (l = 0; l < q->levels; l++)
        for (y = 0; y < q->h[l]; y++)
            if (memcmp(g_vid + off + q->off[l] + y * q->pitch[l], g_sh + off + q->off[l] + y * q->pitch[l], q->w[l] * q->bpp / 8)) DIE("Lock widzi złą treść");
    if (rnd(2)) for (y = 0; y < q->h[0]; y++) for (i = 0; i < q->w[0] * q->bpp / 8; i++) g_vid[off + y * q->pitch[0] + i] = g_sh[off + y * q->pitch[0] + i] = (uint8_t)rnd(256);
}

/* Każdy bajt każdego poziomu leży w którymś zakresie, a gdy starcza zakresów, nie ma w nich nic poza poziomami i przerwami. */
static void ranges_test(void)
{
    TUSURF s;
    uintptr_t lo[TU_RANGES], hi[TU_RANGES];
    uint32_t round, l, i, n, nr;

    for (round = 0; round < 20000; round++) {
        n = 1 + rnd(TU_LEVELS);
        for (l = 0; l < n; l++) {
            s.pitch[l] = rnd(300); s.h[l] = rnd(9);
            s.bits[l] = (uint8_t *)(uintptr_t)(4096 + rnd(rnd(2) ? 3000 : 60000));
        }
        nr = tu_ranges(&s, n, lo, hi);
        if (nr > TU_RANGES) DIE("za dużo zakresów");
        for (l = 0; l < n; l++) {
            uintptr_t a = (uintptr_t)s.bits[l], b = a + s.pitch[l] * s.h[l];
            for (i = 0; i < nr && (a < lo[i] || b > hi[i]); i++) ;
            if (a != b && i == nr) DIE("poziom %u poza zakresami", l);
        }
        if (n == 1 && nr && (lo[0] != (uintptr_t)s.bits[0] || hi[0] != lo[0] + s.pitch[0] * s.h[0])) DIE("zakres za duży");
    }
}

/* Gra jak GTA III: w każdej klatce powstaje nowa tekstura i dostaje treść przez TEXBLT, a układ jest klatkę z tyłu. Jedno
 * zgubienie śledzenia może kosztować kopię albo dwie, ale nie każdą następną: kopia oryginału zmienia listę w środku strumienia. */
static void chain_test(void)
{
    static DP2WALK walk;
    static uint32_t in[64], back[64];
    uint32_t frame, i, late = 0;

    g_seed = 0; g_rnd = 1; g_mode = 2;
    memset(g_s, 0, sizeof g_s); memset(g_tex, 0, sizeof g_tex); memset(g_vid, 0, VID); memset(g_sh, 0, VID);
    g_cur = g_kick = 0; g_run = -1; g_rt = 0;
    tu_reset(&t, 2); g_no = t.list; ta_reset(&g_a); tb_reset(&g_b, g_vid + VID, g_ram, 0, t.list);
    for (i = 1; i < NS; i++) {
        SURF *q = &g_s[i];
        if (i != 1 && i < 16) continue;
        q->used = q->plain = 1; q->video = i > 1; q->bpp = 16; q->levels = 1; q->w[0] = q->h[0] = 16; q->pitch[0] = 32; q->size = 512;
        q->home = q->base = i > 1 ? g_vid + (i - 16) * 2048 : g_sys[1];
    }
    for (frame = 0; frame < 300; frame++) {
        uint32_t h = 16 + frame % (NS - 16), *p = in, was = t.n[TU_BUSY];
        sync_lists(&(int){ 0 }); tu_settle(&t, &k_ops, NULL); t.gen++;             /* CreateSurfaceEx */
        for (i = 0; i < 512; i++) g_sys[1][i] = (uint8_t)rnd(256);
        *p++ = 25 | 1u << 16; *p++ = 0; *p++ = 16 + (frame + NS - 17) % (NS - 16);  /* poprzednia tekstura */
        *p++ = 38 | 1u << 16; *p++ = h; *p++ = 1; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 16; *p++ = 16; *p++ = 0;
        *p++ = 25 | 1u << 16; *p++ = 0; *p++ = h;
        i = (uint32_t)(p - in) * 4;
        memcpy(back, in, i);
        tu_lists(&t, g_no, frame % 100 == 50); t.running = RUNNING;
        dp2_walk((uint8_t *)in, i, 28, &walk);
        tu_stream(&t, &k_ops, NULL, (uint8_t *)in, i, 28, &walk);
        put(DRAW, 0, 0, 0);         /* lista nie jest pusta, więc oryginał zmieni ją przed swoją kopią */
        original((uint8_t *)in, (uint8_t *)back, i);
        draw();
        tu_done(&t, g_no);
        late += t.n[TU_BUSY] - was;
        put(DRAW, 0, 0, 0);
        close_list();
        while ((g_cur - g_kick + NB) % NB > 1) kick();                              /* układ klatkę z tyłu */
    }
    finish();
    if (memcmp(g_vid, g_sh, VID)) DIE("inna pamięć karty na końcu");
    if (late > 8) DIE("łańcuch: %u z %u kopii oddanych oryginałowi", late, frame);
    printf("texup: nowa tekstura co klatkę: oddanych %u z %u\n", late, frame);
}

int main(int argc, char **argv)
{
    static DP2WALK walk;
    static uint32_t store[2][2048], buf2;
    unsigned first = argc > 1 ? (unsigned)atoi(argv[1]) : 1, rounds = argc > 2 ? (unsigned)atoi(argv[2]) : 3000, i;

    (void)buf2;
    alarm(100);
    g_vid = malloc(VID + POOL); g_sh = malloc(VID);
    g_rnd = first; ranges_test(); if (TU_LOG > 64) chain_test();
    for (g_seed = first; g_seed < first + rounds; g_seed++) {
        int calls, seen, mid, lost = 0, quiet, skip, early, blts, locks;
        g_rnd = g_seed * 2654435761u;
        memset(g_s, 0, sizeof g_s); memset(g_tex, 0, sizeof g_tex); memset(g_blk, 0, sizeof g_blk); g_rt = 0;
        g_cur = g_kick = 0; g_run = -1; g_mode = 1 + (int)rnd(2);
        for (i = 0; i < VID; i++) g_vid[i] = g_sh[i] = (uint8_t)rnd(256);
        tu_reset(&t, (uint32_t)g_mode); g_no = t.list;
        ta_reset(&g_a); g_a.credit = (int32_t)rnd(1 << 20);
        tb_reset(&g_b, g_vid + VID, g_ram, rnd(6) ? rnd(2) ? TB_PAGES - rnd(4) : 2 + rnd(TB_PAGES - 4) : 0, t.list);
        blts = rnd(4) ? 1 + (int)rnd(12) : 0; locks = rnd(3) ? 0 : 20;
        mid = rnd(3) == 0;                          /* gra z czyszczeniem w środku klatki, blokami stanów i celami rysowania */
        quiet = rnd(3) ? 0 : (int)rnd(60);          /* na początku bez TEXBLT */
        early = (int)rnd(2);                        /* opcja kick: wolny układ rusza zaraz po strumieniu */
        for (i = 1; i < NS; i++) create(i);
        for (calls = 0; calls < 200; calls++) {
            uint8_t *s = (uint8_t *)store[0], *p = s;
            uint32_t cmds = 1 + rnd(12), d, w[9], h;
#define OPC(op, n) (p[0] = (op), p[1] = 0, p[2] = (uint8_t)(n), p[3] = 0, p += 4)
#define P32(v) (w[0] = (uint32_t)(v), memcpy(p, w, 4), p += 4)
            if (!rnd(6)) {          /* zmiana tekstur: dziennik najpierw, jak przed CreateSurfaceEx */
                if (t.active && !lost) { tu_lists(&t, g_no, 0); t.running = RUNNING; tu_settle(&t, &k_ops, NULL); }
                h = 12 + rnd(NS - 12);
                if (tb_find(&g_b, &g_s[h])) { sync_lists(&lost); tu_settle(&t, &k_ops, NULL); tb_forget(&g_b, &t, &k_bops, NULL, &g_s[h]); if (g_s[h].base != g_s[h].home) DIE("zniszczona tekstura została w puli");
                    /* W domu została stara treść, a g_sh ma nową. Nowa tekstura w tym miejscu miałaby w grze treść nieokreśloną, więc ją ustalamy. */
                    {   uint32_t off = (uint32_t)(g_s[h].home - g_vid), n = g_s[h].size;
                        if (rnd(2)) { finish(); memcpy(g_vid + off, g_sh + off, n); }
                        else { put(PAINT, off, n, 7); memset(g_sh + off, 7, n); lost = 1; } } }
                if (g_s[h].used) surf_lose(&g_s[h], 1);
                g_s[h].used = 0; if (rnd(4)) create(h); }
            if (!rnd(4)) { h = 1 + rnd(11); if (g_s[h].used) refill(&g_s[h]); }
            while (cmds--) switch (rnd(mid ? 14 : 10)) {
            case 0: case 1: case 2: OPC(25, 1); P32(rnd(5) ? 0 : 1 + rnd(2)); P32(rnd(8) ? 12 + rnd(NS - 12) : 0); break;
            case 3: case 4: case 5: OPC(18, 1); p += 2; break;
            case 6: OPC(8, 1); P32(rnd(2) ? 1 : 27); P32(12 + rnd(NS - 12)); break;
            case 7: if (rnd(3)) break; h = rnd(4) ? 1 : 1 + rnd(6); OPC(30, h); while (h--) { P32(rnd(5)); P32(0); P32(1 + rnd(NS - 1)); } break;
            case 8: case 9:
                if (calls < quiet) break;
                h = 1 + rnd(2);
                OPC(38, h);
                for (; h; h--) {
                    uint32_t src = rnd(10) ? 1 + rnd(11) : 12 + rnd(NS - 12), k;
                    /* cel o tym samym formacie i rozmiarze jednego z poziomów źródła */
                    for (d = 12 + (rnd(2) ? rnd(4) : rnd(NS - 12)), i = 0; i < NS; i++, d = d + 1 < NS ? d + 1 : 12) {
                        for (k = 0; g_s[d].used && k < g_s[src].levels; k++) if (g_s[d].w[0] == g_s[src].w[k] && g_s[d].h[0] == g_s[src].h[k]) break;
                        if (g_s[d].used && g_s[src].used && d != src && k < g_s[src].levels && g_s[d].bpp == g_s[src].bpp) break;
                    }
                    if (i == NS) d = src = 0;
                    memset(w, 0, sizeof w); w[0] = d; w[1] = src; w[6] = g_s[src].w[0]; w[7] = g_s[src].h[0];
                    if (d && !rnd(3) && g_s[d].w[0] == g_s[src].w[0]) {     /* kawałek z równym przesunięciem */
                        w[4] = rnd(w[6] / 4) * 4; w[5] = rnd(w[7] / 4) * 4; w[6] = w[4] + 4; w[7] = w[5] + 4;
                        w[2] = rnd(g_s[d].w[0] / 4) * 4; w[3] = rnd(g_s[d].h[0] / 4) * 4;
                        if (g_s[d].levels > 3 || g_s[src].levels > 3) w[2] = w[4], w[3] = w[5];
                    }
                    memcpy(p, w, 36); p += 36;
                }
                break;
            case 10: OPC(42, 0); p += 16; break;
            case 11: OPC(39, 1); P32(3); P32(rnd(4)); P32(1); break;
            case 12: OPC(41, 1); P32(rnd(4) ? 12 + rnd(4) : 0); P32(0); OPC(18, 1); p += 2; break;
            case 13: g_blk[rnd(4)] = (int)(rnd(3) ? 12 + rnd(NS - 12) : 0); break;
            }
            /* wyrównanie poleceń do 4 bajtów w modelu: TRIANGLELIST ma 6 bajtów */
            { uint8_t *q, *e = p, *z = (uint8_t *)store[1]; uint32_t sz, len2 = 0;
              for (q = s; q < e; q += sz) { sz = dp2_op_size(q, (uint32_t)(e - q), 28); memcpy(z + len2, q, sz); len2 += sz; if (sz & 3) { memcpy(z + len2, q, sz); len2 += sz; } }
              memcpy(s, z, len2); p = s + len2; }
            g_stream++;
            if (g_a.credit < 1 && rnd(3)) g_a.credit = (int32_t)rnd(1 << 20);
            tu_lists(&t, g_no, lost);
            lost = 0;
            t.running = RUNNING;
            {   uint32_t o, n, bad = 0, was = t.n[TU_FORMAT];
                for (o = 0; o < (uint32_t)(p - s); o += dp2_op_size(s + o, (uint32_t)(p - s) - o, 28))
                    for (n = s[o] == 38 ? s[o + 2] : 0; n--;) {
                        const uint32_t *c = (uint32_t *)(s + o + 4) + n * 9;
                        bad += c[0] && (!g_s[c[0]].plain || !g_s[c[1]].plain || g_s[c[1]].video);
                    }
                /* Bez śledzenia HAL woła tu_stream tylko dla strumieni z TEXBLT i SETRENDERTARGET. */
                for (o = 0; !t.active && o < (uint32_t)(p - s) && !(dp2_flags(s[o]) & DP2_COPY); o += dp2_op_size(s + o, (uint32_t)(p - s) - o, 28)) ;
                skip = !t.active && o == (uint32_t)(p - s);
                if (skip) lost |= !rnd(9);
                if (!skip) dp2_walk(s, (uint32_t)(p - s), 28, &walk);
                seen = skip ? 0 : tu_stream(&t, &k_ops, NULL, s, (uint32_t)(p - s), 28, &walk);
                if (t.n[TU_FORMAT] - was > bad) DIE("zwykła kopia odrzucona");
            }
            if (seen < 0) DIE("strumień odrzucony");
            original(s, (uint8_t *)store[1], (uint32_t)(p - s));
            if (!skip) tu_done(&t, g_no);
            if (early && g_run < 0 && g_kick == g_cur) { close_list(); kick(); }
            if (memcmp(s, store[1], (size_t)(p - s))) DIE("strumień gry nie wrócił do poprzedniej treści");
            /* Między strumieniami: Clear, kopia przez DirectDraw, o której texup.c nic nie wie, i zmiany listy. */
            if (!rnd(6)) { tu_lists(&t, g_no, lost); tu_2d(&t); put(FILL, 0, 0, 0); }
            if (!rnd(mid ? 8 : 40)) {
                uint32_t n = 4 + rnd(60), from = rnd(VID - n), to = rnd(VID - n);
                if (from + n <= to || to + n <= from) {
                    int known = t.active && !lost && rnd(4);
                    for (i = 12; i < NS; i++)
                        if (g_s[i].used && g_s[i].home - g_vid < to + n && to < g_s[i].home - g_vid + g_s[i].size) surf_lose(&g_s[i], 0);
                    for (i = 12; i < NS; i++)       /* HAL odsyła do domu źródło i cel */
                        if (tb_find(&g_b, &g_s[i])) {
                            uint32_t a = (uint32_t)(g_s[i].home - g_vid), z = a + g_s[i].size;
                            if ((a < from + n && from < z) || (a < to + n && to < z)) { sync_lists(&lost); tb_home(&g_b, &t, &k_ops, &k_bops, NULL, &g_s[i]); }
                        }
                    if (known) sync_lists(&lost);
                    if (rnd(4)) close_list();
                    put(BLIT, from, n, to); memmove(g_sh + to, g_sh + from, n);
                    if (known) {
                        uint32_t was = t.list;
                        sync_lists(&lost);
                        if (t.list == was) tu_2d(&t);
                        tu_range(&t, g_vid + from, n, t.list); tu_range(&t, g_vid + to, n, t.list);
                    } else lost = 1;
                }
            }
            if (!rnd(3)) { close_list(); if (rnd(3)) kick(); if (rnd(2)) { tu_lists(&t, g_no, lost); tu_2d(&t); put(FILL, 0, 0, 0); } }
            if (blts && !rnd((uint32_t)blts)) { int k = 1 + (int)rnd(3); while (k--) { dd_blt(&lost); if (!rnd(3)) gpu((int)rnd(4)); } }
            if (locks && !rnd((uint32_t)locks)) dd_lock(&lost);
            gpu((int)rnd(12));
        }
        for (i = 0; i < TU_NCOUNT; i++) g_reason[i] += t.n[i];
        for (i = 0; i < TB_NCOUNT; i++) g_up[i] += g_b.n[i];
        sync_lists(&lost); tb_home(&g_b, &t, &k_ops, &k_bops, NULL, NULL);
        if (g_b.nres) DIE("ktoś został w puli");
        finish();
        if (memcmp(g_vid, g_sh, VID)) DIE("inna pamięć karty na końcu");
        {   uint8_t bad[300]; uint32_t n = rnd(300);            /* śmieci: tylko nie czytać poza końcem i nie stanąć */
            for (i = 0; i < n; i++) bad[i] = (uint8_t)(rnd(3) ? rnd(45) : rnd(256));
            for (i = 0; i + 1 < n; i += 4) bad[i + 1] = 0;
            uint8_t *e = malloc(n ? n : 1); memcpy(e, bad, n); memset(g_s, 0, sizeof g_s);
            i = rnd(2) ? 28 : 0; dp2_walk(e, n, i, &walk); tu_stream(&t, &k_ops, NULL, e, n, i, &walk); tu_done(&t, t.list); free(e); }
    }
    if (rounds >= 1000 && TU_LOG > 64 && g_reason[TU_COPIED] * 5 <= g_reason[TU_BUSY]) DIE("za mało własnych kopii: %llu", g_reason[TU_COPIED]);
    if (rounds >= 1000 && g_found * 100 < g_solid * 25) DIE("za mało rozpoznanych: %llu z %llu", g_found, g_solid);
    printf("texalpha: nieprzezroczystych przy trójkącie %llu, rozpoznanych %llu\n", g_solid, g_found);
    printf("texup: %u gier, trójkątów %llu, kopii poziomów %llu (w trakcie rysowania %llu, czekań %llu), TEXBLT oryginału %llu\n"
           "  nasze %llu, po czekaniu %llu, wprost %llu; oddane: w użyciu %llu, format %llu, za dużo %llu, paleta %llu, czas %llu\n"
           "  Blt %llu: w miejscu %llu, przeniesione %llu, po czekaniu %llu, odesłane dla miejsca %llu, odesłane na żądanie %llu, oryginał %llu\nOK\n",
           rounds, g_draws, g_copy, g_direct, g_wait, g_left, g_reason[0], g_reason[1], g_reason[2], g_reason[3], g_reason[4], g_reason[5], g_reason[6], g_reason[7],
           g_blts, g_up[0], g_up[1], g_up[2], g_up[3], g_up[4], g_up[5]);
    return 0;
}
