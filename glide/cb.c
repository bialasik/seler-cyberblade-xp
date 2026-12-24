/*
 * glide2x.dll: zaplecze CyberBlade XP. Stan Glide na rejestry 3D (docs/08), trójkąty do listy.
 */
#include "cb.h"
#include "../hal/tridicd.h"

#define REG(r) TGL_REG(r)
#define EN_BASE   0x028401C0u
#define EN_DITHER 0x1u
#define EN_BLEND  0x2u
#define EN_FOG    0x4u
#define EN_SPEC   0x8u
#define EN_KEY    0x20u
#define EN_TEX1   0x200u
#define EN_TEX0   0x400u
#define EN_ATEST  0x8000u
#define EN_ZWRITE 0x80000u
#define EN_ZTEST  0x100000u

enum { S2C00, S2C04, S2C08, S2C0C, S2C10, S2C14, S2C2C, S2C24, S2C28, S2C30, S2C34, S2C38, S2C3C,
       S2C50, S2C54, S2C80, S2C84, S2C94, S2D18, S2D1C, NREG };
static const WORD st_reg[NREG] = {
    0x2C00, 0x2C04, 0x2C08, 0x2C0C, 0x2C10, 0x2C14, 0x2C2C, 0x2C24, 0x2C28, 0x2C30, 0x2C34, 0x2C38, 0x2C3C,
    0x2C50, 0x2C54, 0x2C80, 0x2C84, 0x2C94, 0x2D18, 0x2D1C
};

static struct {
    DWORD regs[NREG], sent[NREG];
    DWORD tb[TB_MAX][2], sent_tb[TB_MAX][2];
    int ntb, sent_ntb;
    DWORD fmt, sent_fmt;
    DWORD cmd;                  /* komenda trójkąta */
    int units, spec, iter;      /* iter: kolor i alfa wprost z wierzchołka */
    int skip;                   /* nic do narysowania (brak celu) */
    int wbuf, fog, needw;
    int vw;                     /* słów na wierzchołek */
    float zadd;                 /* przesunięcie albo stała Z (COMPARE_TO_BIAS) */
    int zconst;
    int zpass;                  /* osobny krok głębi: 1 z kluczem zkey, 2 bez klucza */
    DWORD zkey;
    float yflip;                /* początek u dołu: y = yflip − y */
    int flip;
    int flat;                   /* kolory stałe w całym stanie: fdiff, fspec */
    DWORD fdiff, fspec;
    int cullsign;               /* trójkąt z polem tego znaku odpada (0: rysujemy oba) */
    float us[2], vs[2];         /* skala współrzędnych tekstur: 1/256 razy proporcje */
    int st_tmu[2], w_tmu[2];    /* z którego tmuvtx współrzędne i 1/w */
    int rhw;                    /* 1/w dla układu: -1 z wierzchołka, 0 albo 1 z tmuvtx */
    int nost;                   /* gra nie podaje współrzędnych: układ czyta teksel 0 */
    int rewrap;                 /* bit 2·i: s, bit 2·i+1: t jednostki i się zawija */
    int mirror;                 /* te same bity: zawijanie lustrzane, okres to dwa powtórzenia */
    int post;                   /* tyle trójkątów czeka najwyżej na drugie przejście, 0: nie ma go */
    int npost;
    int after2d;                /* w liście jest operacja 2D, a po niej jeszcze żaden trójkąt (settle) */
    int tri, tri_vw, tri_w;     /* w liście jest trójkąt, a po nim jeszcze żadna operacja 2D (room_2d): jego słowa na */
    DWORD tri_cmd;              /* wierzchołek, szerokość celu i komenda */
} cb;

/* Drugie przejście: x, y, z, 1/w i kolor wierzchołków dokładnie tak, jak poszły w pierwszym. */
#define POST_MAX 128
static DWORD post_v[POST_MAX][3][5];

void g2_cb_reset(void)
{
    ZeroMemory(&cb, sizeof cb);
    tgl_list.owner = NULL;
    g2_tex_reset();
    G2_DIRTY();
}

void g2_sync(void)
{
    g2_cb_post();
    if (tgl_list.ok)
        tgl_list_sync();
}

/* Bufor Z: ooz wprost. Bufor W: układ trzyma ten sam zmiennoprzecinkowy kod 1/w co Voodoo, tylko
 * odwrócony (docs/08); 1/w wysyłamy razy 2, więc kod Voodoo = 0x10000 − nasz. */
WORD g2_depth_code(FxU16 v)
{
    DWORD r;

    if (!g2.zrep)
        return v;
    r = 0x10000u - v;
    return (WORD)(r > 0xFFFFu ? 0xFFFFu : r);
}

static DWORD blend(int f, int src)
{
    switch (f) {
    case GR_BLEND_ZERO:                 return 0x0000;
    case GR_BLEND_SRC_ALPHA:            return 0x0820;
    case GR_BLEND_SRC_COLOR:            return src ? 0x1040 : 0x0420;   /* jako źródło: DST_COLOR */
    case GR_BLEND_DST_ALPHA:            return 0x4100;                  /* cel bez alfy: 1 */
    case GR_BLEND_ONE:                  return 0x4100;
    case GR_BLEND_ONE_MINUS_SRC_ALPHA:  return 0x4920;
    case GR_BLEND_ONE_MINUS_SRC_COLOR:  return src ? 0x5140 : 0x4520;
    case GR_BLEND_ONE_MINUS_DST_ALPHA:  return 0x0000;
    case GR_BLEND_ALPHA_SATURATE:       return src ? 0x0000 : 0x0420;   /* cel: PREFOG_COLOR */
    default:                            return src ? 0x4100 : 0x0000;
    }
}

static int fill(const struct g2_surf *s, int x, int y, int w, int h, DWORD v);
static int copy2d(DWORD rop, DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h);
static DWORD zflips;

/* Na Voodoo wartość w buforze głębi znaczy to samo w trybie Z i W, u nas kod W jest odwrócony. Gdy gra
 * zmienia tryb tuż po czyszczeniu, czyścimy jeszcze raz w nowym zapisie, a później przepisujemy bufor. */
static void zrep(void)
{
    int r = g2_wbuf();
    DWORD z = TGL_SURF2D(g2.z.off, g2.z.pitch);

    if (r == g2.zrep)
        return;
    g2.zrep = r;
    g2_zchanged();
    if (!g2.has_aux)
        return;
    if (g2.zclean) {
        fill(&g2.z, 0, 0, g2.w, g2.h, g2_depth_code(g2.zraw));
        return;
    }
    /* Voodoo porównuje same kody, nieważne, w którym trybie powstały. NOT w miejscu zamienia zapis co do jedności,
     * a drugi raz przywraca go dokładnie. */
    copy2d(0x33, z, 0, 0, z, 0, 0, g2.w, g2.h);
    zflips++;
}

void g2_cb_log(void)
{
    if (zflips)
        tgl_log("cb: zmian trybu głębi z przepisaniem bufora: %lu", zflips);
    zflips = 0;
}

/* Filtr dwuliniowy układu ucina ułamki w obu krokach: stała alfa 255 dochodzi do testu jako 253–255, a
 * dokładnie przechodzą tylko wartości z zerową młodszą tetradą (docs/08). Próg przesuwamy o tę stratę,
 * żeby teksel równy progowi dał ten sam wynik co na Voodoo (np. „równe 255” dla wyciętych drzew). */
static DWORD alpha_test(int f, int ref, int loss)
{
    int t = ref, lo;

    if (loss && !(ref == 255 && (f == GR_CMP_GREATER || f == GR_CMP_LEQUAL))) {
        if (f == GR_CMP_GREATER || f == GR_CMP_LEQUAL) {        /* a > r to a >= r + 1 */
            f = f == GR_CMP_GREATER ? GR_CMP_GEQUAL : GR_CMP_LESS;
            t++;
        } else if (ref == 255)                                  /* powyżej 255 nic nie ma */
            f = f == GR_CMP_EQUAL ? GR_CMP_GEQUAL : f == GR_CMP_NOTEQUAL ? GR_CMP_LESS : f;
        lo = t & ~15;
        if (f != GR_CMP_EQUAL && f != GR_CMP_NOTEQUAL)
            lo += (t & 15) != 0;
        t = t - loss > lo ? t - loss : lo;
    }
    return (DWORD)f << 29 | (DWORD)t << 16;
}

static void eval(void)
{
    static const BYTE rev[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };      /* mniejsze <-> większe */
    const struct g2_state *s = &g2.s;
    const struct g2_plan *pl = &g2_plan;
    DWORD *r = cb.regs, en = EN_BASE, c;
    const struct g2_surf *t = &g2.cb[g2.target];
    int x0 = s->cx0, x1 = s->cx1, y0 = s->cy0, y1 = s->cy1, i, zt, zw, func;

    g2_cb_post();
    if (!g2.target_front)
        g2_cb_carry();
    if (g2.held == 1)
        g2_lfb_held();
    g2.dirty = 0;
    zrep();
    g2_comb_eval();
    cb.units = pl->units;
    cb.ntb = 0;
    if (cb.units) {
        cb.ntb = g2_tex_regs(cb.tb, pl);
        if (!cb.ntb)
            cb.units = 0;
        else
            en |= cb.units == 2 ? EN_TEX0 | EN_TEX1 : EN_TEX0;
    }
    cb.iter = pl->dk == DK_ITER && pl->ak == DK_ITER && !pl->sk;
    if ((cb.flat = !cb.iter && g2_comb_flat()) != 0) {
        static const GrVertex zero;
        g2_comb_vertex(&zero, &cb.fdiff, &cb.fspec);
    }

    /* głębia */
    cb.zconst = s->zmode == GR_DEPTHBUFFER_ZBUFFER_COMPARE_TO_BIAS
             || s->zmode == GR_DEPTHBUFFER_WBUFFER_COMPARE_TO_BIAS;
    cb.wbuf = g2_wbuf() && !cb.zconst;  /* stała: porównanie samych kodów, 1/w zostaje dla tekstur */
    zt = s->zmode != GR_DEPTHBUFFER_DISABLE && g2.has_aux;
    zw = s->zmask && g2.has_aux;
    func = zt ? g2_wbuf() ? rev[s->zfunc & 7] : s->zfunc & 7 : 7;
    if (zt || zw)
        en |= EN_ZTEST;
    if (zw)
        en |= EN_ZWRITE;
    cb.zpass = 0;
    if (cb.zconst && zt && zw) {
        /* Voodoo porównuje stałą, a zapisuje głębię piksela (czyszczenie pod kokpitem). Układ ma jedną
         * wartość do obu, więc głębię zapisuje osobny krok (zpass). Piksele, które porównanie odrzuca,
         * da się tam pominąć kluczem tylko wtedy, gdy mają w buforze dokładnie jedną wartość. */
        unsigned b = (WORD)s->zbias;

        if (s->zfunc == GR_CMP_NOTEQUAL || (s->zfunc == GR_CMP_LESS && b == 0) || (s->zfunc == GR_CMP_GREATER && b == 0xFFFF))
            cb.zpass = 1;
        else if (s->zfunc == GR_CMP_ALWAYS || (s->zfunc == GR_CMP_LEQUAL && b == 0) || (s->zfunc == GR_CMP_GEQUAL && b == 0xFFFF))
            cb.zpass = 2;
        else
            g2_once(1, "cb: porównanie głębi %d ze stałą %u: bez zapisu głębi", s->zfunc, b);
        cb.zkey = g2_depth_code((WORD)b);
        en &= ~EN_ZWRITE;
        zw = 0;
    }
    cb.zadd = cb.zconst ? (float)g2_depth_code((WORD)s->zbias) : (float)s->zbias;
    if (cb.wbuf && s->zbias)
        g2_once(2, "cb: przesunięcie bufora W o %d liczone na wierzchołkach", s->zbias);
    if (zw || cb.zpass) {
        g2.zclean = 0;
        g2_zchanged();
    }
    r[S2C24] = g2.has_aux ? g2.z.off : t->off;
    r[S2C28] = (g2.has_aux ? g2.z.pitch : t->pitch) | 0x2000u | (cb.wbuf ? 1u << 28 : 0) | (DWORD)func << 29;
    r[S2C2C] = 0x70000000u;

    /* test alfa, mieszanie, maska koloru */
    r[S2C34] = 0xE0000000u;
    if (s->atest != GR_CMP_ALWAYS) {
        en |= EN_ATEST;
        r[S2C34] = alpha_test(s->atest & 7, s->aref, pl->aloss);
    }
    r[S2C3C] = 0x41000000u;
    if (!(s->bsrc == GR_BLEND_ONE && s->bdst == GR_BLEND_ZERO)) {
        r[S2C3C] = blend(s->bsrc, 1) << 16 | blend(s->bdst, 0);
        if (r[S2C3C] != 0x41000000u)
            en |= EN_BLEND;
        /* Przezroczyste piksele odpadają w teście alfa, obraz bez zmian (alphazero w ICD, docs/09). */
        if (s->bsrc == GR_BLEND_SRC_ALPHA && (s->bdst == GR_BLEND_ONE_MINUS_SRC_ALPHA || s->bdst == GR_BLEND_ONE)
            && !(en & (EN_ZWRITE | EN_ATEST))) {
            en |= EN_ATEST;
            r[S2C34] = 4u << 29;
        }
    }
    r[S2C94] = s->rgbmask ? 0xFFFFFFFFu : 0;
    if (g2_cfg.dither && s->dither != GR_DITHER_DISABLE)
        en |= EN_DITHER;

    /* mgła i kolor dodawany */
    cb.fog = s->fogmode & 0xFF;
    r[S2C08] = 0x10;
    c = g2_argb(s->fogcolor);
    r[S2C0C] = c & 0xFFFFFF;
    r[S2C10] = 0;
    r[S2C14] = 0x3F800000u;
    if (cb.fog) {
        en |= EN_FOG;
        if (s->fogmode & GR_FOG_ADD2)           /* bez koloru mgły: (1 − f)·kolor */
            r[S2C0C] = 0;
        if (cb.fog == GR_FOG_WITH_TABLE || cb.fog == G2_FOG_COORD)
            g2_fog_knots();
    }
    if (pl->spec_add)
        en |= EN_SPEC;
    cb.spec = cb.fog || pl->sk;

    /* klucz koloru */
    r[S2D18] = r[S2D1C] = 0;
    c = g2_argb(s->chromaval) & 0xFFFFFF;
    if (g2_keyon(s) && cb.units && s->cc.other == GR_COMBINE_OTHER_TEXTURE) {
        en |= EN_KEY;
        r[S2D18] = g2_keymax() | 0xFF000000u;
        r[S2D1C] = c;
    }

    /* cel i okno obcinania; początek u dołu odwraca wiersze */
    r[S2C50] = t->off;
    r[S2C54] = 0x0C110000u | t->pitch;
    cb.flip = s->origin == GR_ORIGIN_LOWER_LEFT;
    cb.yflip = (float)g2.h;
    if (cb.flip) {
        i = g2.h - y0;
        y0 = g2.h - y1;
        y1 = i;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g2.w) x1 = g2.w;
    if (y1 > g2.h) y1 = g2.h;
    /* Klucz porównuje kolor other: przy stałej odpada wszystko albo nic. */
    cb.skip = x1 <= x0 || y1 <= y0 || (!s->rgbmask && !zw && !cb.zpass)
           || (g2_keyon(s) && s->cc.other == GR_COMBINE_OTHER_CONSTANT && g2_keyed(g2_argb(s->konst), c, g2_keymax()));
    if (cb.skip)
        return;
    r[S2C80] = 0x8000u | (DWORD)y1 | (DWORD)y0 << 16;
    r[S2C84] = 0x20000000u | (DWORD)x1 | (DWORD)x0 << 16;
    r[S2C00] = 0x10;
    r[S2C04] = en;
    r[S2C30] = r[S2C38] = 0;

    /* Bez zapisu głębi zasłonięte warstwy przechodzą oba kroki, więc trójkąty muszą iść pojedynczo. */
    cb.post = !pl->post || cb.units != 2 ? 0 : zt && zw ? POST_MAX : 1;
    cb.cullsign = s->cull == GR_CULL_NEGATIVE ? -1 : s->cull == GR_CULL_POSITIVE ? 1 : 0;
    cb.needw = cb.units || cb.wbuf || cb.fog == GR_FOG_WITH_TABLE;
    cb.nost = !g2.t[0].iter && !g2.t[1].iter;
    cb.rewrap = cb.mirror = 0;
    for (i = 0; i < cb.units; i++) {
        static const BYTE sd[2] = { GR_STWHINT_ST_DIFF_TMU0, GR_STWHINT_ST_DIFF_TMU1 };
        static const BYTE wd[2] = { GR_STWHINT_W_DIFF_TMU0, GR_STWHINT_W_DIFF_TMU1 };
        int m = pl->tmu[i], a = g2.t[m].aspect;

        /* s i t rosną do 256 wzdłuż dłuższego boku; krótszy ma 256 podzielone przez proporcje. */
        cb.us[i] = a > GR_ASPECT_1x1 ? (float)(1 << (a - GR_ASPECT_1x1)) / 256.f : 1.f / 256.f;
        cb.vs[i] = a < GR_ASPECT_1x1 ? (float)(1 << (GR_ASPECT_1x1 - a)) / 256.f : 1.f / 256.f;
        /* Bez podpowiedzi TMU 1 bierze współrzędne TMU 0, a 1/w wspólne z wierzchołka. */
        cb.st_tmu[i] = m == 1 && (s->stwhint & sd[1]) ? 1 : 0;
        cb.w_tmu[i] = m < 2 && (s->stwhint & wd[m]) ? m : -1;
        cb.rewrap |= (g2.t[m].cs != GR_TEXTURECLAMP_CLAMP ? 1 : 0) << 2 * i
                   | (g2.t[m].ct != GR_TEXTURECLAMP_CLAMP ? 2 : 0) << 2 * i;
        cb.mirror |= (g2.t[m].cs == G2_CLAMP_MIRROR ? 1 : 0) << 2 * i
                   | (g2.t[m].ct == G2_CLAMP_MIRROR ? 2 : 0) << 2 * i;
    }
    /* Układ ma jedno 1/w dla tekstur i bufora W. */
    cb.rhw = cb.units ? cb.w_tmu[0] : -1;
    if (cb.wbuf && cb.rhw >= 0) {
        g2_once(3, "cb: 1/w tekstury inne niż w buforze W: tekstura bez poprawki perspektywy");
        cb.rhw = -1;
    }
    cb.cmd = 0xFFE88081u | (cb.units == 2 ? 0x10u : 0);
    cb.fmt = 0xFFC3E020u | (cb.spec ? 0x1000u : 0) | (cb.units ? 0x0C00u : 0) | (cb.units == 2 ? 0x0300u : 0);
    cb.vw = 5 + (cb.spec ? 1 : 0) + 2 * cb.units;
}

/* Trójkąt za prawą krawędzią okna obcinania: nie ma czego narysować ani zepsuć. Oddziela trójkąty gry od operacji
 * 2D z tej samej listy, przed nimi (room_2d) i po nich (settle). Puste słowa tego nie robią. */
static DWORD *off_tri(DWORD *p, DWORD cmd, int vw, int w)
{
    int i, k;

    *p++ = cmd;
    for (i = 0; i < 3; i++) {
        *(float *)p++ = (float)w + (i == 1 ? 10.f : 8.f);
        *(float *)p++ = i == 2 ? 2.f : 0.f;
        *p++ = 0;
        *(float *)p++ = 1.f;
        for (k = 4; k < vw; k++)
            *p++ = 0;
    }
    return p;
}

/* Pierwszy trójkąt po operacji 2D układ wstrzymuje do jej końca, ale zapisów stanu, które idą za nim, już
 * nie. Taki trójkąt rysuje się więc z cudzym stanem, a zmiana liczby jednostek tekstur (0x2D00) zatrzymuje
 * układ (pewne, replay.c, docs-pl/43). Następny trójkąt czeka natomiast na poprzedni. */
static DWORD *settle(DWORD *p, DWORD cmd, int vw, int w)
{
    cb.tri = 1;
    cb.tri_cmd = cmd;
    cb.tri_vw = vw;
    cb.tri_w = w;
    if (!cb.after2d)
        return p;
    cb.after2d = 0;
    return off_tri(p, cmd, vw, w);
}

static DWORD *emit(DWORD *p)
{
    int full = tgl_list.fresh || tgl_list.owner != &cb, i;

    for (i = 0; i < NREG; i++)
        if (full || cb.sent[i] != cb.regs[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = cb.sent[i] = cb.regs[i];
        }
    if (tgl_list.owner != &cb && !tgl_list.fresh)
        g2_tex_banks_lost();
    if (cb.units)
        p = g2_tex_pal_emit(p, &g2_plan);       /* po 0x2C04: bit 9 wybiera banki */
    if (cb.ntb && (full || cb.ntb != cb.sent_ntb || memcmp(cb.tb, cb.sent_tb, (size_t)cb.ntb * 8))) {
        for (i = 0; i < cb.ntb; i++) {
            *p++ = REG(cb.tb[i][0]);
            *p++ = cb.tb[i][1];
        }
        memcpy(cb.sent_tb, cb.tb, (size_t)cb.ntb * 8);
        cb.sent_ntb = cb.ntb;
    }
    if (full || cb.sent_fmt != cb.fmt)
        *p++ = cb.sent_fmt = cb.fmt;
    tgl_list.fresh = 0;
    tgl_list.owner = &cb;
    if (cb.units)
        g2_tex_used(&g2_plan);
    return settle(p, cb.cmd, cb.vw, g2.w);
}

/* Miejsce na słowa i aktualny stan w liście; NULL: brak list. */
static int need_state = 1;

/* Zmieniły się teksele: zapis rejestrów tekstur unieważnia pamięć podręczną układu. */
void g2_cb_tex_changed(void)
{
    cb.sent_ntb = 0;
    G2_DIRTY();
}

/* Miejsce na stan jest liczone z zapasem (palety, cały blok tekstur) i bywa większe niż krok listy.
 * tgl_list_room uruchomiłoby wtedy listę przy pracującym układzie i czekało na niego. Dlatego pyta
 * o mało (przy bezczynnym układzie uruchamia listę), a potem samo przesunięcie progu; po zapisie
 * stanu próg wraca (soft). */
static DWORD *soft;

/* Uruchomienie listy to kilkanaście odczytów rejestrów (ok. 10 us procesora). Gdy układ przy nim stoi,
 * procesor nie nadąża i drobne listy tylko go spowalniają: krok rośnie do listmax KB. Gdy układ pracuje,
 * wraca krok najmniejszy, żeby koniec jego pracy zauważyć od razu (docs-pl/43, Carmageddon 2). */
static int step_room(DWORD words)
{
    DWORD run = tgl_list.serial, ext = tgl_prof.extend;
    int r = tgl_list_room(words);

    if (tgl_prof.extend != ext)
        tgl_cfg.listkb = 1;
    else if (tgl_list.serial != run && tgl_cfg.listkb < g2_cfg.listmax)
        tgl_cfg.listkb *= 2;
    return r;
}

static int room(DWORD words)
{
    int r;

    soft = NULL;
    if (words <= 200)
        return step_room(words);
    r = step_room(100);
    if (r != TGL_HW_OK)
        return r;
    soft = tgl_list.end;
    r = tgl_list_room_big(words);
    if (tgl_list.end == soft || soft < tgl_list.base || soft > tgl_list.cap)
        soft = NULL;
    return r;
}

static DWORD *reserve(DWORD words)
{
    if (tgl_kq)
        tgl_list_take_slow();
    if (need_state || tgl_list.fresh || tgl_list.owner != &cb)
        words += 2 * (NREG + TB_MAX) + 40 + (cb.units ? 2 * 16 * 19u : 0);
    if (words > (DWORD)(tgl_list.end - tgl_list.p))
        room(words);
    if (!tgl_list.ok) {
        if (!tgl_list_open() || tgl_list_room(words + 2 * (NREG + TB_MAX) + 40 + 2 * 16 * 19u) != TGL_HW_OK)
            return NULL;
    }
    if (need_state || tgl_list.fresh || tgl_list.owner != &cb) {
        tgl_list.p = emit(tgl_list.p);
        need_state = 0;
        if (soft && soft >= tgl_list.p + 3 * 16)
            tgl_list.end = soft;
        soft = NULL;
    }
    return tgl_list.p;
}

/* ------------------------------------------------------------ wierzchołki */

static inline int f2i(float v)
{
    int i;

    __asm__ __volatile__("fistpl %0" : "=m"(i) : "t"(v) : "st");
    return i;
}

/* Voodoo liczy położenia w szesnastych piksela, w 16 bitach (12.4). Wyższe bity przepadają, a gry
 * korzystają z tego, dodając 3 << 18 do zaokrąglenia. Obcięcie w dół: odjęte prawie pół kroku. */
static inline float snap(float v)
{
    return (float)(short)f2i(v * 16.f - 0.499f) * (1.f / 16.f);
}

static inline DWORD color(const GrVertex *v)
{
    int r = f2i(v->r), g = f2i(v->g), b = f2i(v->b), a = f2i(v->a);

    if ((r | g | b | a) & ~255) {
        r = r < 0 ? 0 : r > 255 ? 255 : r;
        g = g < 0 ? 0 : g > 255 ? 255 : g;
        b = b < 0 ? 0 : b > 255 ? 255 : b;
        a = a < 0 ? 0 : a > 255 ? 255 : a;
    }
    return (DWORD)a << 24 | (DWORD)r << 16 | (DWORD)g << 8 | (DWORD)b;
}

struct xy { float x, y, st[4]; };

/* Współrzędne tekstur trójkąta w powtórzeniach tekstury. Układ gubi dokładność i zawijanie przy
 * dużych wartościach (od ok. 2048 powtórzeń), więc odejmujemy całe powtórzenia. */
#define REWRAP 16.f

static void coords(struct xy *q, const GrVertex *const v[3])
{
    int i, n, k;

    for (i = 0; i < cb.units; i++)
        for (n = 0; n < 3; n++) {
            const GrTmuVertex *t = &v[n]->tmuvtx[cb.st_tmu[i]];
            float o = cb.w_tmu[i] < 0 ? v[n]->oow : v[n]->tmuvtx[cb.w_tmu[i]].oow, r;

            r = cb.nost ? 0 : o != 0 ? 1.f / o : 1.f;
            q[n].st[2 * i] = t->sow * r * cb.us[i];
            q[n].st[2 * i + 1] = t->tow * r * cb.vs[i];
        }
    for (k = 0; k < 2 * cb.units; k++) {
        float a = q[0].st[k], b;

        if ((a < REWRAP && a > -REWRAP) || !(cb.rewrap >> k & 1))
            continue;
        if (a > 1e9f || a < -1e9f)
            continue;
        b = cb.mirror >> k & 1 ? 2.f * (float)f2i(a * 0.5f) : (float)f2i(a);
        q[0].st[k] -= b;
        q[1].st[k] -= b;
        q[2].st[k] -= b;
    }
}

static inline DWORD *vertex(DWORD *p, const GrVertex *v, const struct xy *q)
{
    float z, w = 1.f;
    DWORD d, sp = 0;
    int i;

    *(float *)p = q->x - 0.5f;
    *(float *)(p + 1) = q->y - 0.5f;
    z = cb.zconst ? cb.zadd : v->ooz + cb.zadd;
    z = z < 0 ? 0 : z > 65535.f ? 65535.f : z;
    *(float *)(p + 2) = z * (1.f / 65536.f);
    if (cb.needw) {
        w = cb.rhw < 0 ? v->oow : v->tmuvtx[cb.rhw].oow;
        w = w > 1e-9f ? w : 1e-9f;
        if (cb.wbuf && cb.zadd != 0)
            w = g2_oow_bias(w, (int)cb.zadd);
        w += w;                             /* bufor W: pełne 16 oktaw kodu Voodoo */
    }
    *(float *)(p + 3) = w;
    if (cb.iter)
        d = color(v);
    else if (cb.flat)
        d = cb.fdiff, sp = cb.fspec;
    else
        g2_comb_vertex(v, &d, &sp);
    p[4] = d;
    p += 5;
    if (cb.spec) {
        DWORD f = 255;

        if (cb.fog)
            f = 255 - g2_fog_vertex(v, cb.fog);
        *p++ = sp | f << 24;
    }
    for (i = 0; i < 2 * cb.units; i++)
        *(float *)p++ = q->st[i];
    return p;
}

static void tri(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    const GrVertex *const v[3] = { a, b, c };
    struct xy q[3];
    float area;
    DWORD *p;

    q[0].x = snap(a->x); q[0].y = snap(a->y);
    q[1].x = snap(b->x); q[1].y = snap(b->y);
    q[2].x = snap(c->x); q[2].y = snap(c->y);
    area = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[2].x - q[0].x) * (q[1].y - q[0].y);
    if (area == 0 || (cb.cullsign && (area < 0 ? -1 : 1) == cb.cullsign))
        return;
    if (cb.flip) {
        q[0].y = cb.yflip - q[0].y;
        q[1].y = cb.yflip - q[1].y;
        q[2].y = cb.yflip - q[2].y;
    }
    if (cb.units)
        coords(q, v);
    p = reserve(1 + 3 * (DWORD)cb.vw);
    if (!p)
        return;
    *p++ = cb.cmd;
    if (cb.post) {
        DWORD t[3][16], *d = post_v[cb.npost][0];
        int i;

        for (i = 0; i < 3; i++, d += 5) {
            vertex(t[i], v[i], &q[i]);
            CopyMemory(p + i * cb.vw, t[i], (size_t)cb.vw * 4);
            CopyMemory(d, t[i], 20);
        }
        tgl_list.p = p + 3 * cb.vw;
        g2.tris++;
        if ((t[0][4] & t[1][4] & t[2][4] & 0xFFFFFF) != 0xFFFFFF && ++cb.npost >= cb.post)
            g2_cb_post();
        return;
    }
    p = vertex(p, a, &q[0]);
    p = vertex(p, b, &q[1]);
    p = vertex(p, c, &q[2]);
    tgl_list.p = p;
    g2.tris++;
}

/* Pole wierzchołka, według którego tniemy trójkąt: 1/w albo współrzędna mgły (numer liczby w GrVertex). */
enum { V_FOG = 2, V_OOW = 8 };
#define FIELD(v, k) (((const float *)(v))[k])

/* Część wielokąta po stronie pole >= lev (keep 1) albo <= lev (keep 0). Punkt na krawędzi liczymy zawsze
 * od mniejszej wartości, więc sąsiednie trójkąty dostają ten sam. */
static int cut(GrVertex *o, const GrVertex *in, int n, int by, float lev, int keep)
{
    int i, k, m = 0;

    for (i = 0; i < n; i++) {
        const GrVertex *a = &in[i], *b = &in[i + 1 < n ? i + 1 : 0];
        float va = FIELD(a, by), vb = FIELD(b, by);

        if (keep ? va >= lev : va <= lev)
            o[m++] = *a;
        if ((va < lev && vb > lev) || (va > lev && vb < lev)) {
            const float *lo = (const float *)(va < vb ? a : b), *hi = (const float *)(va < vb ? b : a);
            float t = (lev - lo[by]) / (hi[by] - lo[by]);

            for (k = 0; k < (int)(sizeof(GrVertex) / sizeof(float)); k++)
                ((float *)&o[m])[k] = lo[k] + (hi[k] - lo[k]) * t;
            ((float *)&o[m++])[by] = lev;
        }
    }
    return m;
}

/* Kod głębi (nasz, zwykły bufor 16 bit). Kod W jest liniowy względem 1/w w każdej oktawie. */
static float depth_of(const GrVertex *v)
{
    float z = v->ooz, w = v->oow, step = 1.f;
    int e = 0;

    if (g2_wbuf()) {
        if (w >= 1.f)
            z = 65535.f;
        else {
            for (; e < 16 && w <= step * 0.5f; e++)
                step *= 0.5f;
            z = e > 15 ? 0 : 65536.f - ((float)e + 2.f - 2.f * w / step) * 4096.f;
        }
    }
    return z < 0 ? 0 : z > 65535.f ? 65535.f : z;
}

/* Zapis samej głębi wielokąta: kolor zamaskowany, porównanie zawsze prawdziwe. Bufor głębi jest też
 * teksturą, a klucz odrzuca piksele o wartości zkey. Ta wartość nie powstaje ani nie znika w tym kroku,
 * więc nieaktualna pamięć podręczna tekstur nie szkodzi. */
static void zpoly(const GrVertex *v, int n)
{
    DWORD r[NREG], *p, lw = 1, lh = 1;
    int i, k, full;

    if (tgl_kq)
        tgl_list_take_slow();
    room(2 * NREG + 64 + 22 * (DWORD)n);
    soft = NULL;
    if (!tgl_list.ok)
        return;
    memcpy(r, cb.regs, sizeof r);
    r[S2C04] = EN_BASE | EN_ZTEST | EN_ZWRITE | (cb.zpass == 1 ? EN_TEX0 | EN_KEY : 0);
    r[S2C28] = g2.z.pitch | 0x2000u | 7u << 29;
    r[S2C34] = 0xE0000000u;
    r[S2C3C] = 0x41000000u;
    r[S2C94] = 0;
    r[S2D1C] = (cb.zkey >> 11) << 19 | (cb.zkey >> 5 & 63) << 10 | (cb.zkey & 31) << 3;
    r[S2D18] = r[S2D1C] | 0xFF070307u;
    p = tgl_list.p;
    full = tgl_list.fresh || tgl_list.owner != &cb;
    if (tgl_list.owner != &cb && !tgl_list.fresh)
        g2_tex_banks_lost();
    for (i = 0; i < NREG; i++)
        if (full || cb.sent[i] != r[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = cb.sent[i] = r[i];
        }
    if (cb.zpass == 1) {
        while ((1 << lw) < g2.w) lw++;
        while ((1 << lh) < g2.h) lh++;
#define R(a, x) (*p++ = REG(a), *p++ = (x))
        R(0x2D00, 0x1Bu | 0x21u << 10 | 0x800u << 18);
        R(0x2D38, 0);
        R(0x2D50, g2.z.off);
        R(0x2D80, (g2.z.pitch | 0x2000u) << 16 | 0x2000u);
        R(0x2D98, (lw << 12 | 1u << lw) << 16);
        R(0x2DB0, (lh << 12 | 1u << lh) << 16);
        R(0x2DC8, lw << 28 | lh << 20 | 0xFFu);
        R(0x2DD4, (4096u >> lw) << 16 | 4096u >> lh);
        R(0x2D30, 0);
        R(0x2D04, 0x0C000000u | 2u << 8 | 2u << 1);
        R(0x2D08, 0xFFFFFFFFu);
        R(0x2D0C, 0x30000000u);
        R(0x2D10, 0xC0000400u);
#undef R
        cb.sent_ntb = 0;
    }
    cb.sent_fmt = 0xFFC3E020u | (cb.zpass == 1 ? 0x0C00u : 0);
    *p++ = cb.sent_fmt;
    p = settle(p, 0xFFE88081u, cb.zpass == 1 ? 7 : 5, g2.w);
    for (i = 2; i < n; i++) {
        const GrVertex *t[3] = { &v[0], &v[i - 1], &v[i] };

        *p++ = 0xFFE88081u;
        for (k = 0; k < 3; k++) {
            float x = snap(t[k]->x), y = snap(t[k]->y);

            if (cb.flip)
                y = cb.yflip - y;
            *(float *)p++ = x - 0.5f;
            *(float *)p++ = y - 0.5f;
            *(float *)p++ = depth_of(t[k]) * (1.f / 65536.f);
            *(float *)p++ = 1.f;
            *p++ = 0xFFFFFFFFu;
            if (cb.zpass == 1) {
                *(float *)p++ = x / (float)(1 << lw);
                *(float *)p++ = y / (float)(1 << lh);
            }
        }
    }
    tgl_list.p = p;
    tgl_list.fresh = 0;
    tgl_list.owner = &cb;
    need_state = 1;
}

static void zpass(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    G2_BIG GrVertex buf[2][8], part[8];
    GrVertex *p = buf[0], *r = buf[1], *t;
    float area = (snap(b->x) - snap(a->x)) * (snap(c->y) - snap(a->y)) - (snap(c->x) - snap(a->x)) * (snap(b->y) - snap(a->y));
    float lo, lev;
    int n = 3, m;

    if (area == 0 || (cb.cullsign && (area < 0 ? -1 : 1) == cb.cullsign))
        return;
    p[0] = *a;
    p[1] = *b;
    p[2] = *c;
    if (g2_wbuf()) {                    /* cięcie na granicach oktaw 1/w, od najbliższej */
        lo = a->oow < b->oow ? a->oow : b->oow;
        lo = lo < c->oow ? lo : c->oow;
        for (lev = 1.f; lev > lo && lev > 1.f / 65536.f && n >= 3; lev *= 0.5f) {
            m = cut(part, p, n, V_OOW, lev, 1);
            n = cut(r, p, n, V_OOW, lev, 0);
            t = p;
            p = r;
            r = t;
            if (m >= 3)
                zpoly(part, m);
        }
    }
    if (n >= 3)
        zpoly(p, n);
}

static void color_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c);

/* Drugie przejście: bufor razy kolor wierzchołków zebranych trójkątów (g2_plan.post). Tam, gdzie pierwsze
 * zapisało głębię, rysuje tylko na niej. cb.regs to jeszcze stan pierwszego. */
void g2_cb_post(void)
{
    DWORD r[NREG], *p;
    int i, k, full, n = cb.npost;

    if (!n)
        return;
    cb.npost = 0;
    if (tgl_kq)
        tgl_list_take_slow();
    room(2 * NREG + 24 + 16 * (DWORD)n);
    soft = NULL;
    if (!tgl_list.ok)
        return;
    memcpy(r, cb.regs, sizeof r);
    r[S2C04] = EN_BASE | EN_BLEND | (r[S2C04] & (EN_ZTEST | EN_DITHER));
    if (cb.post > 1)
        r[S2C28] = (r[S2C28] & 0x1FFFFFFFu) | (DWORD)GR_CMP_EQUAL << 29;
    r[S2C3C] = blend(GR_BLEND_ZERO, 1) << 16 | blend(GR_BLEND_SRC_COLOR, 0);
    p = tgl_list.p;
    full = tgl_list.fresh || tgl_list.owner != &cb;
    if (tgl_list.owner != &cb && !tgl_list.fresh)
        g2_tex_banks_lost();
    for (i = 0; i < NREG; i++)
        if (full || cb.sent[i] != r[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = cb.sent[i] = r[i];
        }
    if (full)
        cb.sent_ntb = 0;
    *p++ = cb.sent_fmt = 0xFFC3E020u;
    p = settle(p, 0xFFE88081u, 5, g2.w);
    for (i = 0; i < n; i++) {
        const DWORD *s = post_v[i][0];

        *p++ = 0xFFE88081u;
        for (k = 0; k < 15; k++)
            *p++ = s[k];
    }
    tgl_list.p = p;
    tgl_list.fresh = 0;
    tgl_list.owner = &cb;
    need_state = 1;
}

/* Licznik 1/w w Voodoo ma 16 bitów części całkowitej, więc 65536 zawija się do zera, czyli do najdalszej
 * głębi. Gry czyszczą tak tło (Uprising: oow = 65536 w trybie COMPARE_TO_BIAS). */
static const GrVertex *wrap_w(GrVertex *o, const GrVertex *v)
{
    float w = v->oow;

    if (!(w >= 65536.f))
        return v;
    *o = *v;
    w = w < 2147483648.f ? w - (float)((DWORD)w >> 16) * 65536.f : 0;
    o->oow = w > 1.f / 131072.f ? w : 1.f / 131072.f;
    return o;
}

void g2_cb_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    int st = g2.dirty;
    GrVertex o[3];

    g2.tris_in++;
    if (g2.dirty) {
        eval();
        need_state = 1;
    }
    if (g2_tracing) {
        if (st)
            g2_trace_state();
        g2_trace_tri(a, b, c);
    }
    if (cb.skip || !g2.open)
        return;
    a = wrap_w(&o[0], a);
    b = wrap_w(&o[1], b);
    c = wrap_w(&o[2], c);
    color_tri(a, b, c);
    if (cb.zpass) {
        if (g2.s.atest != GR_CMP_ALWAYS || g2_keyon(&g2.s))
            g2_once(4, "cb: krok głębi pomija test alfa i klucz koloru");
        zpass(a, b, c);
    }
}

static void color_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    if (cb.fog == GR_FOG_WITH_TABLE || cb.fog == G2_FOG_COORD) {
        int by = cb.fog == G2_FOG_COORD ? V_FOG : V_OOW;
        int sa = g2_fog_seg(FIELD(a, by)), sb = g2_fog_seg(FIELD(b, by)), sc = g2_fog_seg(FIELD(c, by)), s, e, i, n, m;

        if (sa != sb || sa != sc) {
            G2_BIG GrVertex buf[2][8], part[8];
            GrVertex *p = buf[0], *r = buf[1], *t;

            s = sa < sb ? sa : sb;
            s = s < sc ? s : sc;
            e = sa > sb ? sa : sb;
            e = e > sc ? e : sc;
            p[0] = *a;
            p[1] = *b;
            p[2] = *c;
            n = 3;
            for (; s <= e && n >= 3; s++) {     /* od najbliższego odcinka */
                if (s < e) {
                    float lev = g2_fog_knot(s);

                    m = cut(part, p, n, by, lev, 1);
                    n = cut(r, p, n, by, lev, 0);
                    t = p;
                    p = r;
                    r = t;
                } else {
                    CopyMemory(part, p, (size_t)n * sizeof *p);
                    m = n;
                }
                for (i = 2; i < m; i++)
                    tri(&part[0], &part[i - 1], &part[i]);
            }
            return;
        }
    }
    tri(a, b, c);
}

/* ------------------------------------------------------------ czyszczenie */

/* Miejsce na operację 2D. Układ zaczyna ją po trójkątach z tej samej listy, ale prosto za ostatnim z nich potrafi
 * na niej stanąć, gdy procesor pisze w tym czasie do pamięci karty (nowe tekstury w buforze pośrednim): bez trójkąta
 * poza ekranem raz na ok. 100 list, z nim ani razu na 433 tysiące (pewne, replay.c). O trójkątach po operacji
 * pamięta settle. Dwie puste kopie 1x1, które dopisuje oryginał, nie są wtedy potrzebne. */
static int room_2d(void)
{
    if (tgl_kq)
        tgl_list_take_slow();
    if ((tgl_list_room(64) != TGL_HW_OK || !tgl_list.ok) && (!tgl_list_open() || tgl_list_room(64) != TGL_HW_OK))
        return 0;
    if (cb.tri && !tgl_list.fresh)
        tgl_list.p = off_tri(tgl_list.p, cb.tri_cmd, cb.tri_vw, cb.tri_w);
    cb.tri = 0;
    cb.after2d = need_state = 1;
    return 1;
}

static int copy2d(DWORD rop, DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h)
{
    DWORD *p;

    if (!room_2d())
        return 0;
    p = tgl_list.p;
    *p++ = REG(0x2150); *p++ = dst;
    *p++ = REG(0x2154); *p++ = src;
    *p++ = REG(0x2138); *p++ = (DWORD)dx << 16 | (DWORD)dy;
    *p++ = REG(0x213C); *p++ = (DWORD)sx << 16 | (DWORD)sy;
    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = REG(0x2128); *p++ = 4u;
    *p++ = REG(0x2124); *p++ = rop << 24 | tgl_hw_cmd2d_extra() | TGL_FMT2D(2) | 1u;
    tgl_list.p = p;
    return 1;
}

int g2_cb_copy(DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h)
{
    return copy2d(0xCC, dst, dx, dy, src, sx, sy, w, h);
}

/* Kod W jest w karcie odwrócony (0x10000 - kod), a silnik 2D ma tylko działania na bitach: po NOT wychodzi kod
 * o 1 mniejszy. */
int g2_cb_zread(const struct g2_surf *d, int flip)
{
    DWORD rop = g2.zrep ? 0x33 : 0xCC, to = TGL_SURF2D(d->off, d->pitch), from = TGL_SURF2D(g2.z.off, g2.z.pitch);
    int y;

    g2_cb_post();
    if (!flip)
        return copy2d(rop, to, 0, 0, from, 0, 0, g2.w, g2.h);
    for (y = 0; y < g2.h; y++)
        if (!copy2d(rop, to, 0, y, from, 0, g2.h - 1 - y, g2.w, 1))
            return 0;
    return 1;
}

static int fill(const struct g2_surf *s, int x, int y, int w, int h, DWORD v)
{
    DWORD cmd, *p;

    if (!room_2d())
        return 0;
    cmd = 0xF0000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(2) | 2u;
    p = tgl_list.p;
    *p++ = REG(0x2150); *p++ = TGL_SURF2D(s->off, s->pitch);
    *p++ = REG(0x2158); *p++ = v & 0xFFFF;
    *p++ = REG(0x215C); *p++ = 0xFFFFFFFFu;
    *p++ = REG(0x2138); *p++ = (DWORD)x << 16 | (DWORD)y;
    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = REG(0x2128); *p++ = 0x4004u;
    *p++ = REG(0x2124); *p++ = cmd;
    tgl_list.p = p;
    return 1;
}

/* Cała klatka gry rozciągnięta na ekran jednym trójkątem z filtrem dwuliniowym (rejestry jak scale3d
 * w hal/newhal.c). Środki skrajnych pikseli trafiają w środki skrajnych tekseli, więc filtr nie sięga
 * poza obraz. */
void g2_cb_stretch(const struct g2_surf *d, int dw, int dh, const struct g2_surf *s, int sw, int sh, int smooth)
{
    DWORD lw = 1, lh = 1, *p, i;
    float kx = (float)(sw - 1) / (float)(dw - 1), ky = (float)(sh - 1) / (float)(dh - 1), u[2], v[2];

    while ((1 << lw) < sw) lw++;
    while ((1 << lh) < sh) lh++;
    u[0] = (0.5f - 0.5f * kx) / (float)(1 << lw);
    u[1] = (0.5f + (2.f * (float)dw - 0.5f) * kx) / (float)(1 << lw);
    v[0] = (0.5f - 0.5f * ky) / (float)(1 << lh);
    v[1] = (0.5f + (2.f * (float)dh - 0.5f) * ky) / (float)(1 << lh);
    if (tgl_list_room(100) != TGL_HW_OK || !tgl_list.ok) {
        if (!tgl_list_open() || tgl_list_room(100) != TGL_HW_OK)
            return;
    }
    p = tgl_list.p;
#define R(r, x) (*p++ = REG(r), *p++ = (x))
    R(0x2C00, 0x10);
    R(0x2C04, EN_BASE | EN_TEX0);
    R(0x2C28, 0xE0000000u);
    R(0x2C50, d->off);
    R(0x2C54, 0x0C110000u | d->pitch);
    R(0x2C80, 0x8000u | (DWORD)dh);
    R(0x2C84, 0x20000000u | (DWORD)dw);
    R(0x2C94, 0xFFFFFFFFu);
    R(0x2D00, 0x1Bu | 0x21u << 10 | 0x800u << 18);
    R(0x2D04, 0x0C000000u | 2u << 8 | 2u << 1);
    R(0x2D08, 0xFFFFFFFFu);
    R(0x2D0C, 0x30000000u);
    R(0x2D10, 0xC0000400u);
    R(0x2D38, 0);
    R(0x2D50, s->off);
    R(0x2D80, (s->pitch | 0x2000u) << 16 | 0x2000u);
    R(0x2D98, (lw << 12 | 1u << lw) << 16);
    R(0x2DB0, (lh << 12 | 1u << lh) << 16);
    R(0x2DC8, lw << 28 | lh << 20 | 0xFFu);
    R(0x2DD4, (4096u >> lw) << 16 | 4096u >> lh);
    R(0x2D30, smooth ? 0x92400u : 0);
#undef R
    *p++ = 0xFFC3E020u | 0x0C00u;
    p = settle(p, 0xFFE88081u, 7, dw);
    *p++ = 0xFFE88081u;
    for (i = 0; i < 3; i++) {
        *(float *)p++ = (i == 1 ? 2.f * (float)dw : 0) - 0.5f;
        *(float *)p++ = (i == 2 ? 2.f * (float)dh : 0) - 0.5f;
        *p++ = 0;
        *(float *)p++ = 1.f;
        *p++ = 0xFFFFFFFFu;
        *(float *)p++ = u[i == 1];
        *(float *)p++ = v[i == 2];
    }
    tgl_list.p = p;
    tgl_list.fresh = 0;
    tgl_list.owner = NULL;                      /* następny trójkąt wysyła cały stan */
    cb.sent_ntb = 0;
}

/* Gra z dwoma buforami oczekuje po zamianie w tylnym swojej poprzedniej klatki. Gdy krążą trzy, dostaje ją
 * skopiowaną, zanim użyje bufora; pełne czyszczenie kopię znosi. */
void g2_cb_carry(void)
{
    int from = g2.carry - 1;

    if (from < 0)
        return;
    g2.carry = 0;
    g2_cb_stretch(&g2.cb[g2.back], g2.w, g2.h, &g2.cb[from], g2.w, g2.h, 0);
}

void g2_cb_clear(int x0, int y0, int x1, int y1, int color, DWORD c565, int depth, DWORD zval)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g2.w) x1 = g2.w;
    if (y1 > g2.h) y1 = g2.h;
    if (g2_tracing)
        g2_trace_clear(x0, y0, x1, y1, color, c565, depth, zval);
    if (x1 <= x0 || y1 <= y0)
        return;
    g2_cb_post();
    if (color && !g2.target_front) {
        if (!x0 && !y0 && x1 == g2.w && y1 == g2.h)
            g2.carry = 0;
        g2_cb_carry();
    }
    if (color)
        fill(&g2.cb[g2.target], x0, y0, x1 - x0, y1 - y0, c565);
    if (depth && g2.has_aux) {
        int full = !x0 && !y0 && x1 == g2.w && y1 == g2.h;

        if (full)
            g2.zrep = g2_wbuf();
        else
            zrep();
        fill(&g2.z, x0, y0, x1 - x0, y1 - y0, g2_depth_code((WORD)zval));
        g2.zraw = (WORD)zval;
        g2.zclean = full;
        g2_zchanged();
    }
    tgl_list_after_clear();
}
