/*
 * GLDPROBE.EXE: rozpoznanie sprzętu dla Glide (docs-pl/43, etap V0). Kod własny, kodowanie z docs/08.
 *
 *   GLDPROBE [plik_wyników] [grupy]
 *     p  paleta P8: kolejność słów i bajtów, dwa banki, podział na jednostki
 *     f  filtr dwuliniowy przed czy po odczycie palety, alfa z palety w teście alfa
 *     o  zmiana palety między trójkątami jednej listy, koszt zmiany
 *     w  bufor W (0x2C28 bit 28): co układ zapisuje dla Z16 i Z24
 *     m  tablica mgły: indeks w funkcji 1/w i z
 *     k  klucz koloru tekstury (0x2C04 bit 5, 0x2D18/0x2D1C)
 *     a  wyrównanie adresu i najmniejszy pitch tekstury
 *
 * Wszystko poza ekranem, na jednej powierzchni w pamięci karty (agplist.h). Odczyt procesorem.
 */
#define PROBE_SIDE 1920
#include "agplist.h"

#define WD 512u
#define HT 256u
#define ZOFF  0x080000u
#define TEX0  0x200000u
#define TEX1  0x280000u
#define SURF  (PROBE_SIDE * PROBE_SIDE * 2u)

#define EN_BASE 0x028401c0u
#define EN_BLEND 2u
#define EN_FOG 4u
#define EN_KEY 0x20u
#define EN_T1 0x200u
#define EN_T0 0x400u
#define EN_AT 0x8000u
#define EN_ZW 0x80000u
#define EN_ZT 0x100000u

struct tex { DWORD off, pitch, lw, lh, code, clamp; };
struct st {
    DWORD en, z28, fogmode, atest, key0, key1, filt, spec;
    struct tex t[2];
    int units, only1;                       /* only1: wynik to sama tekstura jednostki 1 */
};

static char g_txt[60000];
static DWORD g_len;

static void say(const char *f, ...)
{
    va_list a;

    va_start(a, f);
    if (g_len < sizeof g_txt - 600)
        g_len += (DWORD)wvsprintfA(g_txt + g_len, f, a);
    va_end(a);
}

static DWORD bits(float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    return u.d;
}

#define SET(r,v) do { *p++ = REG(r); *p++ = (v); } while (0)

static DWORD *state(DWORD *p, const struct st *s)
{
    const struct tex *a = &s->t[0], *b = &s->t[1];
    int i, dual = s->units == 2;
    DWORD z = s->z28 ? s->z28 : (WD * 2 | 0x2000u | 7u << 29);

    SET(0x2c00, 0x10);
    SET(0x2c04, EN_BASE | s->en | (s->units ? EN_T0 : 0) | (dual ? EN_T1 : 0));
    SET(0x2c08, s->fogmode ? s->fogmode : 0x10u);
    SET(0x2c0c, 0x00ffffffu);
    SET(0x2c10, 0);
    SET(0x2c14, bits(1.f));
    SET(0x2c2c, 0x70000000);
    SET(0x2c24, target_off + ZOFF);
    SET(0x2c28, z);
    SET(0x2c30, 0);
    SET(0x2c34, s->atest ? s->atest : 0xe0000000u);
    SET(0x2c38, 0);
    SET(0x2c3c, 0x41000000u);
    SET(0x2c50, target_off);
    SET(0x2c54, 0x0c110000u | WD * 2);
    SET(0x2c80, 0x8000 | HT);
    SET(0x2c84, 0x20000000 | WD);
    SET(0x2c94, 0xffffffffu);
    if (s->en & EN_KEY) {
        SET(0x2d18, s->key0);
        SET(0x2d1c, s->key1);
    }
    for (i = 0; i < s->units; i++) {
        DWORD wrap = s->t[i].clamp ? 0x1bu : 0x09u;

        SET(0x2d00, 0x10000000u | wrap | a->code << 10 | (DWORD)i << 7);
        SET(0x2d38, dual ? 0x01000000u : 0u);
        SET(0x2d50 + 4*i, target_off + s->t[i].off);
        SET(0x2d80, a->pitch << 16 | (dual ? b->pitch : 0x2000u));
        SET(0x2d98, (a->lw << 12 | 1u << a->lw) << 16 | (dual ? b->lw << 12 | 1u << b->lw : 0));
        SET(0x2db0, (a->lh << 12 | 1u << a->lh) << 16 | (dual ? b->lh << 12 | 1u << b->lh : 0));
        SET(0x2dc8, a->lw << 28 | a->lh << 20 | (dual ? b->lw << 24 | b->lh << 16 : 0) | 0xff);
        SET(0x2dd4, (4096u >> a->lw) << 16 | 4096u >> a->lh);
        SET(0x2dd8, dual ? (4096u >> b->lw) << 16 | 4096u >> b->lh : (4096u >> a->lw) << 16 | 4096u >> a->lh);
        SET(0x2d0c, 0x30000000u | (dual ? b->code << 2 : 0));
        /* Jednostka 0: sama tekstura. Jednostka 1: poprzedni wynik (arg2) albo sama tekstura. */
        SET(0x2d10, !dual ? 0xc0000400u : s->only1 ? 0xc4000400u : 0xc8000400u);
        SET(0x2d30 + 4*i, (i ? 0x10000020u : 0u) | s->filt);
        SET(0x2d04 + 16*i, i ? (s->only1 ? 0x04004422u : 0x0c004422u) : 0x04002120u);
    }
    *p++ = 0xffc3e020u | (s->spec ? 0x1000u : 0) | (s->units ? 0x0c00u : 0) | (dual ? 0x0300u : 0);
    return p;
}

struct vt { float x, y, z, w; DWORD c, s; float u, v; };

static DWORD *vtx(DWORD *p, const struct st *s, const struct vt *v)
{
    int i;

    *p++ = bits(v->x - 0.5f);
    *p++ = bits(v->y - 0.5f);
    *p++ = bits(v->z);
    *p++ = bits(v->w);
    *p++ = v->c;
    if (s->spec)
        *p++ = v->s;
    for (i = 0; i < s->units; i++) {
        *p++ = bits(v->u);
        *p++ = bits(v->v);
    }
    return p;
}

/* Prostokąt (x,y) w x h; teksele u0..u1 w poziomie (ułamki tekstury), v stałe rosnące do v1. */
static DWORD *quad(DWORD *p, const struct st *s, float x, float y, float w, float h, float z, float rw,
                   DWORD c, float u0, float u1, float v0, float v1)
{
    struct vt q[4];
    static const BYTE k[6] = { 0, 1, 3, 0, 3, 2 };
    int i;

    for (i = 0; i < 4; i++) {
        q[i].x = x + (i & 1 ? w : 0);
        q[i].y = y + (i & 2 ? h : 0);
        q[i].z = z;
        q[i].w = rw;
        q[i].c = c;
        q[i].s = 0xff000000u;
        q[i].u = i & 1 ? u1 : u0;
        q[i].v = i & 2 ? v1 : v0;
    }
    for (i = 0; i < 6; i++) {
        if (!(i % 3))
            *p++ = 0xffe88081u | (s->units == 2 ? 0x10u : 0);
        p = vtx(p, s, &q[k[i]]);
    }
    return p;
}

/* Paleta do banku 0 albo 1, jak w oryginale: indeks w 0x2CBC przed każdą szesnastką.
 * Słowo palety to ABGR (R w najmłodszym bajcie, jak PALETTEENTRY), pal[] jest w ARGB. */
static DWORD abgr(DWORD c) { return (c & 0xff00ff00u) | (c >> 16 & 255) | (c & 255) << 16; }

static DWORD *palette(DWORD *p, DWORD bank, const DWORD *pal)
{
    DWORD i, k;

    for (i = 0; i < 256; i += 16) {
        SET(0x2cbc, bank << 16 | i);
        *p++ = BURST(0x2cc0, 16);
        for (k = 0; k < 16; k++)
            *p++ = abgr(pal[i + k]);
    }
    return p;
}

static volatile WORD *cb(void) { return (volatile WORD *)target.lpSurface; }
static volatile BYTE *mem(DWORD off) { return (volatile BYTE *)target.lpSurface + off; }
static WORD px(DWORD x, DWORD y) { return cb()[y * WD + x]; }

static void clear(WORD c)
{
    DWORD i;
    for (i = 0; i < WD * HT; i++)
        cb()[i] = c;
}

static int go(DWORD *p) { return run_list((DWORD)(p - g_buf)) ? 0 : -1; }

static WORD to565(DWORD c) { return (WORD)((c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 0x1f)); }

static void pal_a(DWORD *q)                 /* każdy wpis inny: R = i, G = 255 - i, B = i * 7 */
{
    DWORD i;
    for (i = 0; i < 256; i++)
        q[i] = 0xff000000u | i << 16 | (255 - i) << 8 | (i * 7 & 255);
}

static void pal_b(DWORD *q)                 /* inna zależność, żadnych wspólnych wpisów z pal_a */
{
    DWORD i;
    for (i = 0; i < 256; i++)
        q[i] = 0xff000000u | (255 - i) << 16 | (i * 5 & 255) << 8 | i;
}

static void idx_tex(DWORD off)              /* 256 x 4: teksel = numer kolumny */
{
    DWORD i;
    for (i = 0; i < 1024; i++)
        mem(off)[i] = (BYTE)i;
}

static struct st P8(void)
{
    struct st s;
    ZeroMemory(&s, sizeof s);
    s.units = 1;
    s.t[0].off = TEX0; s.t[0].pitch = 256; s.t[0].lw = 8; s.t[0].lh = 2; s.t[0].code = 3;
    s.t[1] = s.t[0];
    s.t[1].off = TEX1;
    return s;
}

static void t_palette(void)
{
    DWORD a[256], b[256], *p, n, i, k;
    struct st s;

    pal_a(a);
    pal_b(b);
    idx_tex(TEX0);
    idx_tex(TEX1);
    say("[p] P8: kto widzi ktora palete (A i B w bankach 0 i 1, rozna kolejnosc ladowania)\r\n");
    for (n = 0; n < 4; n++) {
        static const char *const nm[] = { "A->0", "A->0, B->1", "B->1, A->0", "A->0, rysunek, B->1" };

        clear(0x1234);
        p = g_buf;
        if (n == 2)
            p = palette(p, 1, b);
        p = palette(p, 0, a);
        if (n == 1)
            p = palette(p, 1, b);
        if (n == 3) {
            s = P8();
            p = state(p, &s);
            p = quad(p, &s, 0, 32, 256, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
            p = palette(p, 1, b);
        }
        for (i = 0; i < 3; i++) {
            s = P8();
            s.units = i ? 2 : 1;
            s.only1 = i == 1;
            p = state(p, &s);
            p = quad(p, &s, 0, (float)(i * 8), 256, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
        }
        if (go(p))
            return;
        say("%s\r\n", nm[n]);
        for (i = 0; i < 3; i++) {
            static const char *const w[] = { "  sama jednostka 0", "  jednostka 1 z dwoch", "  jednostka 0 z dwoch" };
            DWORD da = 0, db = 0;
            for (k = 0; k < 256; k++) {
                da += px(k, i * 8 + 1) != to565(a[k]);
                db += px(k, i * 8 + 1) != to565(b[k]);
            }
            say("%s: rozne od A %lu, od B %lu\r\n", w[i], da, db);
        }
    }
    say("piksele 0..3 i 255: %04lx %04lx %04lx .. %04lx\r\n", (DWORD)px(0, 1), (DWORD)px(1, 1), (DWORD)px(2, 1),
        (DWORD)px(255, 1));
}

static void t_filter(void)
{
    DWORD a[256], *p, i;
    struct st s = P8();

    for (i = 0; i < 256; i++)               /* środek zakresu zielony, 0 czerwony, 255 niebieski */
        a[i] = i == 0 ? 0x40ff0000u : i == 255 ? 0xc00000ffu : 0xff00ff00u;
    for (i = 0; i < 1024; i++)              /* 2 kolumny: 0 | 255, powtarzane co 2 teksele */
        mem(TEX0)[i] = (BYTE)(i & 1 ? 255 : 0);
    clear(0);
    s.filt = 0x92400u;
    p = palette(g_buf, 0, a);
    p = state(p, &s);
    p = quad(p, &s, 0, 0, 64, 4, .5f, 1.f, ~0u, 0, 2.f / 256, 0, 1);    /* 2 teksele na 64 piksele */
    s.en = EN_AT;                           /* test alfa: przechodzi alfa >= 0x80 */
    s.atest = 6u << 29 | 0x80u << 16;
    p = state(p, &s);
    p = quad(p, &s, 0, 8, 64, 4, .5f, 1.f, ~0u, 0, 2.f / 256, 0, 1);
    if (go(p))
        return;
    say("[f] filtr dwuliniowy, wpis 0 czerwony (alfa 40), 255 niebieski (alfa C0), reszta zielona\r\nkolor:");
    for (i = 0; i < 64; i += 4)
        say(" %04lx", (DWORD)px(i, 1));
    say("\r\ntest alfa >= 80:");
    for (i = 0; i < 64; i += 4)
        say(" %04lx", (DWORD)px(i, 9));
    say("\r\n");
}

static void t_order(void)
{
    DWORD a[256], b[256], *p, i, bad = 0, k;
    struct st s = P8();
    unsigned long long c0, c1;

    pal_a(a);
    pal_b(b);
    idx_tex(TEX0);
    clear(0);
    p = g_buf;
    for (i = 0; i < 60; i++) {              /* naprzemiennie, duże prostokąty, bez czekania */
        p = palette(p, 0, i & 1 ? b : a);
        if (!i)
            p = state(p, &s);
        p = quad(p, &s, 0, (float)(i * 4), 256, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
    }
    c1 = run_list((DWORD)(p - g_buf));
    if (!c1)
        return;
    for (i = 0; i < 60; i++)
        for (k = 0; k < 256; k++) {
            DWORD y = i * 4;
            const DWORD *q = i & 1 ? b : a;
            if (px(k, y) != to565(q[k]) || px(k, y + 3) != to565(q[k]))
                bad++;
        }
    p = state(g_buf, &s);
    for (i = 0; i < 60; i++)
        p = quad(p, &s, 0, (float)(i * 4), 256, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
    c0 = run_list((DWORD)(p - g_buf));
    if (!c0)
        return;
    say("[o] 60 zmian palety miedzy prostokatami: zle piksele %lu; czas %lu us, bez zmian %lu us\r\n", bad,
        (DWORD)(c1 / g_cyc_us), (DWORD)(c0 / g_cyc_us));
}

static const float RW[] = {
    4.f, 2.f, 1.5f, 1.f, .999f, .75f, .5f, .3f, .25f, .125f, .1f, .0625f, .03125f, .015625f, .01f, .0078125f,
    .00390625f, .001953125f, .001f, .0009765625f, .00048828125f, .000244140625f, .0001220703125f,
    .00006103515625f, .000030517578125f, .0000152587890625f
};
#define NRW (sizeof RW / sizeof RW[0])

static void t_wbuf(void)
{
    DWORD *p, i, m;
    struct st s;

    say("[w] zapisana wartosc Z; kolumny: 1/w * 10^6, Z16 bez bitu 28, Z16 z bitem 28, Z24 bez, Z24 z\r\n");
    for (m = 0; m < 2; m++) {
        DWORD v[4][NRW], k;

        for (k = 0; k < 4; k++) {
            DWORD wide = k >> 1;

            ZeroMemory(&s, sizeof s);
            s.en = EN_ZT | EN_ZW;
            s.z28 = (wide ? WD * 4 | 3u << 16 : WD * 2) | 0x2000u | 7u << 29 | (k & 1 ? 1u << 28 : 0);
            for (i = 0; i < WD * HT; i++)
                ((volatile DWORD *)mem(ZOFF))[i] = 0;
            p = state(g_buf, &s);
            for (i = 0; i < NRW; i++)       /* m = 0: z stałe 0,5; m = 1: z = 1 / 1/w ograniczone */
                p = quad(p, &s, (float)(i * 16), 0, 16, 8, m ? (float)i / NRW : .5f, RW[i], ~0u, 0, 0, 0, 0);
            if (go(p))
                return;
            for (i = 0; i < NRW; i++)
                v[k][i] = wide ? ((volatile DWORD *)mem(ZOFF))[4 * WD + i * 16 + 8]
                               : ((volatile WORD *)mem(ZOFF))[4 * WD + i * 16 + 8];
        }
        say(m ? "z zmienne (i/26):\r\n" : "z = 0.5:\r\n");
        for (i = 0; i < NRW; i++)
            say("%lu %04lx %04lx %08lx %08lx\r\n", (DWORD)(RW[i] * 1000000.f), v[0][i], v[1][i], v[2][i], v[3][i]);
    }
    /* Kierunek porównania z bitem 28: najpierw bliski (1/w = 0,5), potem daleki (0,1), funkcja k. */
    say("porownanie z bitem 28 (blisko czerwony, potem daleko zielony):");
    for (m = 0; m < 2; m++) {
        ZeroMemory(&s, sizeof s);
        s.en = EN_ZT | EN_ZW;
        s.z28 = WD * 2 | 0x2000u | 7u << 29 | 1u << 28;
        p = state(g_buf, &s);
        p = quad(p, &s, 0, 0, 16, 8, .5f, .5f, 0xffff0000u, 0, 0, 0, 0);
        s.z28 = WD * 2 | 0x2000u | (m ? 6u : 3u) << 29 | 1u << 28;
        p = state(p, &s);
        p = quad(p, &s, 0, 0, 16, 8, .5f, .1f, 0xff00ff00u, 0, 0, 0, 0);
        if (go(p))
            return;
        say(" funkcja %s: %04lx", m ? ">=" : "<=", (DWORD)px(8, 4));
    }
    say("\r\n");
    /* Interpolacja: 1/w od 1 do 0,01 przez 256 pikseli. */
    ZeroMemory(&s, sizeof s);
    s.en = EN_ZT | EN_ZW;
    s.z28 = WD * 2 | 0x2000u | 7u << 29 | 1u << 28;
    p = state(g_buf, &s);
    {
        struct vt q[4];
        static const BYTE k[6] = { 0, 1, 3, 0, 3, 2 };
        for (i = 0; i < 4; i++) {
            ZeroMemory(&q[i], sizeof q[i]);
            q[i].x = i & 1 ? 256.f : 0;
            q[i].y = i & 2 ? 8.f : 0;
            q[i].z = .5f;
            q[i].w = i & 1 ? .01f : 1.f;
            q[i].c = ~0u;
        }
        for (i = 0; i < 6; i++) {
            if (!(i % 3))
                *p++ = 0xffe88081u;
            p = vtx(p, &s, &q[k[i]]);
        }
    }
    if (go(p))
        return;
    say("rampa 1/w 1..0.01, co 16 px:");
    for (i = 0; i < 256; i += 16)
        say(" %04lx", (DWORD)((volatile WORD *)mem(ZOFF))[4 * WD + i]);
    say("\r\n");
}

/* Tablica mgły: 256 bajtów, wpis 0 w najmłodszym bajcie pierwszego słowa. */
static DWORD *fogtab(DWORD *p, int nib)
{
    DWORD i;

    SET(0x2cbc, 0x20000u);
    for (i = 0; i < 256; i += 4) {
        DWORD k, v = 0;
        for (k = 0; k < 4; k++) {
            DWORD e = i + k;
            v |= (nib == 0 ? (e >> 4) * 17 : nib == 1 ? (e & 15) * 17 : e) << (8 * k);
        }
        SET(0x2cc0, v);
    }
    return p;
}

#define NF 64
static float g_fw[NF];

static void t_fog(void)
{
    static const DWORD modes[] = { 0x1bu, 0x1bu, 0x1bu, 0x1bu };
    DWORD *p, i, m, n;
    float w = 1.f;

    for (i = 0; i < NF; i++) {              /* w = 2^(i/4) */
        g_fw[i] = w;
        w *= 1.189207115f;
    }
    say("[m] indeks tablicy mgly (tryb 1B); kolumny co cwierc oktawy w od 1\r\n");
    for (m = 0; m < 4; m++) {
        WORD v[3][NF];
        for (n = 0; n < 3; n++) {
            struct st s;

            ZeroMemory(&s, sizeof s);
            s.en = EN_FOG | (m == 3 ? EN_ZT | EN_ZW : 0);
            s.fogmode = modes[m];
            s.spec = m != 1;                /* m = 1: wierzchołek bez słowa zwierciadlanego */
            if (m == 3)
                s.z28 = WD * 2 | 0x2000u | 7u << 29 | 1u << 28;
            clear(0x1234);
            p = fogtab(g_buf, (int)n);
            p = state(p, &s);
            for (i = 0; i < NF; i++)        /* m = 2: 1/w stałe, zmienia się z */
                p = quad(p, &s, (float)(i * 8), 0, 8, 8, m == 2 ? (float)i / NF : .5f,
                         m == 2 ? .25f : 1.f / g_fw[i], 0xff000000u, 0, 0, 0, 0);
            if (go(p))
                return;
            for (i = 0; i < NF; i++)
                v[n][i] = px(i * 8 + 4, 4);
        }
        say(m == 0 ? "z 0.5, w zmienne:" : m == 1 ? "jw. bez slowa zwierciadlanego:" :
            m == 2 ? "w = 4, z zmienne 0..1:" : "w zmienne, bufor W wlaczony:");
        for (i = 0; i < NF; i++) {
            DWORD hi = (v[0][i] >> 5 & 63) >> 2, lo = (v[1][i] >> 5 & 63) >> 2;
            say(" %02lx", hi << 4 | lo);
        }
        say("\r\n  tablica i (G 6 bit):");
        for (i = 0; i < NF; i++)
            say(" %02lx", (DWORD)(v[2][i] >> 5 & 63) << 2);
        say("\r\n");
    }
    /* Czy układ interpoluje między wpisami: rampa w 4..8 na 256 pikselach, tablica i. */
    {
        struct st s;
        struct vt q[4];
        static const BYTE k[6] = { 0, 1, 3, 0, 3, 2 };

        ZeroMemory(&s, sizeof s);
        s.en = EN_FOG;
        s.fogmode = 0x1b;
        s.spec = 1;
        p = g_buf;
        SET(0x2cbc, 0x20000u);
        for (i = 0; i < 64; i++)            /* co drugi wpis 0 i 255: bez interpolacji tylko skrajne */
            SET(0x2cc0, 0xff00ff00u);
        p = state(p, &s);
        for (i = 0; i < 4; i++) {
            ZeroMemory(&q[i], sizeof q[i]);
            q[i].x = i & 1 ? 256.f : 0;
            q[i].y = i & 2 ? 8.f : 0;
            q[i].z = .5f;
            q[i].w = i & 1 ? .125f : .25f;
            q[i].c = 0xff000000u;
            q[i].s = 0xff000000u;
        }
        for (i = 0; i < 6; i++) {
            if (!(i % 3))
                *p++ = 0xffe88081u;
            p = vtx(p, &s, &q[k[i]]);
        }
        if (go(p))
            return;
        say("rampa w 4..8, wpisy na przemian 0 i FF, G co 4 px:");
        for (i = 0; i < 256; i += 4)
            say(" %02lx", (DWORD)(px(i, 4) >> 5 & 63));
        say("\r\n");
    }
}

static void t_key(void)
{
    /* 565: czerwony, zielony, niebieski, biały, prawie zielony (G o 1 niżej), czarny ... */
    static const WORD c[8] = { 0xf800, 0x07e0, 0x001f, 0xffff, 0x07c0, 0x0000, 0x07e1, 0x8410 };
    static const struct { DWORD lo, hi; const char *n; } k[] = {
        { 0xff00ff00u, 0xff00ff00u, "00FF00..00FF00" }, { 0xff00fc00u, 0xff00fc00u, "00FC00..00FC00" },
        { 0xff000000u, 0xff00ff00u, "000000..00FF00" }, { 0xff000000u, 0xff000000u, "000000..000000" },
        { 0xffff0000u, 0xffff0000u, "FF0000..FF0000" }, { 0xfff80000u, 0xfff80000u, "F80000..F80000" },
        { 0xff000000u, 0xffffffffu, "000000..FFFFFF" },
        { 0xffffffffu, 0xff000000u, "FFFFFF..000000" }, { 0xff00ff00u, 0xff000000u, "00FF00..000000" },
        { 0xff00ff00u, 0xff00f800u, "00FF00..00F800" }, { 0xff00f800u, 0xff00ff00u, "00F800..00FF00" },
        { 0x0000ff00u, 0x0000ff00u, "alfa 0, 00FF00" }, { 0x000007e0u, 0x000007e0u, "surowe 07E0" }
    };
    DWORD *p, i, n, f, a[256];
    struct st s;

    for (i = 0; i < 64; i++)
        ((volatile WORD *)mem(TEX0))[i] = c[i & 7];
    say("[k] klucz koloru 565, tlo 1234, teksele f800 07e0 001f ffff 07c0 0000 07e1 8410\r\n");
    for (f = 0; f < 2; f++)
        for (n = 0; n < sizeof k / sizeof k[0]; n++) {
            ZeroMemory(&s, sizeof s);
            s.en = EN_KEY;
            s.units = 1;
            s.filt = f ? 0x92400u : 0;
            s.t[0].off = TEX0; s.t[0].pitch = 16; s.t[0].lw = 3; s.t[0].lh = 3; s.t[0].code = 0x21;
            s.key0 = k[n].lo;
            s.key1 = k[n].hi;
            clear(0x1234);
            p = state(g_buf, &s);
            p = quad(p, &s, 0, 0, 64, 64, .5f, 1.f, ~0u, 0, 1, 0, 1);
            if (go(p))
                return;
            say("%s %s:", f ? "liniowy" : "punktowy", k[n].n);
            for (i = 0; i < 64; i += f ? 4 : 8)
                say(" %04lx", (DWORD)px(i + (f ? 0 : 4), 4));
            say("\r\n");
        }
    /* To samo z paletą: 0x2D18 = góra, 0x2D1C = dół zakresu na każdy bajt osobno. */
    pal_a(a);
    idx_tex(TEX0);
    for (n = 0; n < 7; n++) {
        static const DWORD hi[] = { 0xffffffffu, 0x7fffffffu, 0xff7fffffu, 0xffff7fffu, 0xffffff7fu, 0, 0x00ffffffu };
        static const DWORD lo[] = { 0, 0x40000000u, 0x00400000u, 0x00004000u, 0x00000040u, 0, 0 };
        DWORD cnt = 0, first = 256, last = 0;

        s = P8();
        s.en = EN_KEY;
        s.key0 = hi[n];
        s.key1 = lo[n];
        clear(0x1234);
        p = state(g_buf, &s);
        if (n == 6)
            a[100] &= 0x00ffffffu;          /* jeden wpis z alfą 0 */
        p = palette(p, 0, a);
        p = quad(p, &s, 0, 0, 256, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
        if (go(p))
            return;
        for (i = 0; i < 256; i++)
            if (px(i, 1) == 0x1234) {
                cnt++;
                last = i;
                if (first == 256)
                    first = i;
            }
        say("P8, zakres %08lx..%08lx: zniklo %lu", lo[n], hi[n], cnt);
        if (cnt)
            say(" (%lu do %lu)", first, last);
        say("\r\n");
    }
}

static void t_align(void)
{
    static const DWORD off[] = { 0, 1, 2, 4, 8, 16, 24, 32, 64 };
    DWORD a[256], *p, i, n, k;
    struct st s = P8();

    pal_a(a);
    for (i = 0; i < 8192; i++)              /* bajt = adres mod 256 */
        mem(TEX0)[i] = (BYTE)i;
    say("[a] adres P8 64x4, przesuniecie -> pierwszy teksel:");
    for (n = 0; n < sizeof off / sizeof off[0]; n++) {
        s.t[0].off = TEX0 + off[n];
        s.t[0].pitch = 64; s.t[0].lw = 6; s.t[0].lh = 2;
        clear(0);
        p = palette(g_buf, 0, a);
        p = state(p, &s);
        p = quad(p, &s, 0, 0, 64, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
        if (go(p))
            return;
        for (k = 0; k < 256 && px(0, 0) != to565(a[k]); k++)
            ;
        say(" %lu->%lu", off[n], k);
    }
    say("\r\npitch (szerokosc = pitch, wysokosc 4): teksel w wierszu 1, 2, 3");
    for (n = 1; n <= 6; n++) {
        s.t[0].off = TEX0;
        s.t[0].pitch = 1u << n; s.t[0].lw = n; s.t[0].lh = 2;
        clear(0);
        p = palette(g_buf, 0, a);
        p = state(p, &s);
        p = quad(p, &s, 0, 0, (float)(1u << n), 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
        if (go(p))
            return;
        say("; %lu:", 1ul << n);
        for (i = 1; i < 4; i++) {
            for (k = 0; k < 256 && px(0, i) != to565(a[k]); k++)
                ;
            say(" %lu", k);
        }
    }
    say("\r\n");
    /* Pitch większy niż szerokość: 8 tekseli w wierszu co 16 i co 24 bajty. */
    for (n = 16; n <= 40; n += 8) {
        s.t[0].off = TEX0;
        s.t[0].pitch = n; s.t[0].lw = 3; s.t[0].lh = 2;
        clear(0);
        p = palette(g_buf, 0, a);
        p = state(p, &s);
        p = quad(p, &s, 0, 0, 8, 4, .5f, 1.f, ~0u, 0, 1, 0, 1);
        if (go(p))
            return;
        say("8 px, pitch %lu:", n);
        for (i = 0; i < 4; i++) {
            for (k = 0; k < 256 && px(0, i) != to565(a[k]); k++)
                ;
            say(" %lu", k);
        }
        say("; ");
    }
    say("\r\n");
}

/* Stan bez klucza, mgły i testu alfa, żeby nic nie zostało dla programu, który go nie ustawia. */
static void restore(void)
{
    struct st s;

    if (g_stuck)
        return;
    ZeroMemory(&s, sizeof s);
    go(state(g_buf, &s));
}
#undef SET

static void execute(const char *tests)
{
    DWORD i;

    g_poll_gap_us = 3;
    for (i = 0; i < 0x300000u / 4; i++)
        ((volatile DWORD *)target.lpSurface)[i] = 0;
    for (; *tests && !g_stuck; tests++)
        switch (*tests) {
        case 'p': t_palette(); break;
        case 'f': t_filter(); break;
        case 'o': t_order(); break;
        case 'w': t_wbuf(); break;
        case 'm': t_fog(); break;
        case 'k': t_key(); break;
        case 'a': t_align(); break;
        }
    restore();
}

static void report(void)
{
    DWORD i = 0, k;

    while (i < g_len) {                     /* out() ma krótki bufor: po kawałku */
        char part[201];
        for (k = 0; k < 200 && i < g_len; k++)
            part[k] = g_txt[i++];
        part[k] = 0;
        out("%s", part);
    }
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *path = next_arg(&p), *tests = next_arg(&p);
    int code;

    if (bench_open(path ? path : "C:\\TRIDTEST\\GLDPROBE.TXT") < 0)
        ExitProcess(255);
    out("GLDPROBE\r\n");
    code = run(tests ? tests : "pfowmka");
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
