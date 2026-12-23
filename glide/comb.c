/*
 * glide2x.dll: kombinery Voodoo na stopnie układu (docs-pl/43, sekcja 2; kody operacji docs/08).
 *
 * Kombiner koloru liczy out = f·(other − cL·local) + Y. Gdy tekstura występuje w nim najwyżej raz
 * jako czynnik, to out = B·T + A, gdzie B i A zależą tylko od wierzchołka. B idzie w kolorze
 * rozproszonym, A w kolorze zwierciadlanym, który układ dodaje po teksturowaniu. Współczynnik z alfy
 * tekstury daje mieszanie według alfy (BLENDTEXTUREALPHA). Przypadki spoza tej postaci rysujemy
 * w przybliżeniu i zapisujemy w logu.
 */
#include "cb.h"

#define OP_SEL1   0x0400
#define OP_SEL2   0x0C00
#define OP_MOD    0x0010
#define OP_ADD    0x0504
#define OP_ADDS   0x0544        /* arg1 + arg2 − 1/2 */
#define OP_SUB    0x0084
#define OP_BLDA   0x0CA0        /* arg1·Da + arg2·(1 − Da), Da: alfa wierzchołka */
#define OP_BLTA   0x0CA8        /* arg1·Ta + arg2·(1 − Ta) */
#define OP_BLCA   0x0CB0        /* arg1·Pa + arg2·(1 − Pa), Pa: alfa poprzedniej jednostki */
#define OP_SMOOTH 0x0C14
#define AOP_SEL1  0x400
#define AOP_SEL2  0x800
#define AOP_MOD   0x008
#define AOP_ADD   0x804
#define AOP_SUB   0x084

/* Argumenty jednostki 0. */
#define C1(src) ((src) << 12)
#define C1N     (1 << 10)
#define C1A     (1 << 11)
#define C2(src) ((src) << 8)
#define C2N     (1 << 6)
#define C2A     (1 << 7)
#define A1(src) ((src) << 4)
#define A1N     (1 << 3)
#define A2(src) ((src) << 1)
#define A2N     1
enum { S_SPEC, S_DIFF, S_TEX, S_FAC };          /* źródła koloru */
enum { SA_DIFF, SA_PREV, SA_TEX, SA_FAC };      /* źródła alfy */

struct g2_plan g2_plan;

/* Skąd współczynnik: 0 wierzchołek, 1 alfa tekstury, 2 kolor tekstury. */
static int fac_src(const struct g2_comb *c, int alpha)
{
    switch (c->factor & 7) {
    case GR_COMBINE_FACTOR_OTHER_ALPHA:
        return g2.s.ac.other == GR_COMBINE_OTHER_TEXTURE;
    case GR_COMBINE_FACTOR_TEXTURE_ALPHA:
        return 1;
    case GR_COMBINE_FACTOR_TEXTURE_RGB:
        return alpha ? 1 : 2;
    default:
        return 0;
    }
}

/* Rozkład funkcji: czy używa f, other, −local i jakie Y (0, 1 = local, 2 = alfa local). */
static void split(int func, int *cf, int *co, int *cl, int *y)
{
    *cf = *co = *cl = *y = 0;
    switch (func) {
    case GR_COMBINE_FUNCTION_LOCAL: *y = 1; break;
    case GR_COMBINE_FUNCTION_LOCAL_ALPHA: *y = 2; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER: *cf = *co = 1; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_ADD_LOCAL: *cf = *co = 1; *y = 1; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_ADD_LOCAL_ALPHA: *cf = *co = 1; *y = 2; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL: *cf = *co = *cl = 1; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL: *cf = *co = *cl = 1; *y = 1; break;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA: *cf = *co = *cl = 1; *y = 2; break;
    case GR_COMBINE_FUNCTION_SCALE_MINUS_LOCAL_ADD_LOCAL: *cf = *cl = 1; *y = 1; break;
    case GR_COMBINE_FUNCTION_SCALE_MINUS_LOCAL_ADD_LOCAL_ALPHA: *cf = *cl = 1; *y = 2; break;
    default: break;
    }
}

static void approx(const char *what, const struct g2_comb *c)
{
    static DWORD seen[16];
    static int n;
    DWORD key = (DWORD)(what[0] << 24 | c->func << 16 | c->factor << 12 | c->local << 8 | c->other << 4
                        | c->invert);
    int i;

    for (i = 0; i < n; i++)
        if (seen[i] == key)
            return;
    if (n < 16)
        seen[n++] = key;
    tgl_log("comb: przybliżenie, %s: funkcja %x, współczynnik %x, local %d, other %d, odwrócenie %d",
            what, c->func, c->factor, c->local, c->other, c->invert);
}

/* Współczynnik to alfa wierzchołka, a mnożony kolor też się zmienia: iloczyn liczy układ, bo na
 * wierzchołkach wyszedłby liniowy. Alfa rozproszona musi wtedy nieść alfę z wierzchołka (ia). */
static int by_alpha(const struct g2_comb *c, int co, int cl, int y, int ot, int ia, struct g2_plan *p,
                    DWORD *op, DWORD *arg)
{
    const struct g2_comb *a = &g2.s.ac;
    int f = c->factor & 7, fi = c->factor & 8;

    if (!ia || g2.s.delta0 || c->invert
        || !((f == GR_COMBINE_FACTOR_LOCAL_ALPHA && a->local == GR_COMBINE_LOCAL_ITERATED)
             || (f == GR_COMBINE_FACTOR_OTHER_ALPHA && a->other == GR_COMBINE_OTHER_ITERATED)))
        return 0;
    if (cl && y == 1 && c->local == GR_COMBINE_LOCAL_ITERATED) {
        if (!co) {                                  /* L·(1 − f) */
            *op = OP_MOD;
            *arg = C1(S_DIFF) | C2(S_DIFF) | C2A | (fi ? 0 : C2N);
        } else if (ot) {                            /* T·f + L·(1 − f) */
            *op = OP_BLDA;
            *arg = fi ? C1(S_DIFF) | C2(S_TEX) : C1(S_TEX) | C2(S_DIFF);
        } else
            goto other;
        p->dk = DK_L;
        return 1;
    }
    if (ot || !co || c->other != GR_COMBINE_OTHER_ITERATED)
        return 0;
other:
    if (cl && y == 1) {                             /* O·f + L·(1 − f) */
        *op = OP_BLDA;
        *arg = fi ? C1(S_SPEC) | C2(S_DIFF) : C1(S_DIFF) | C2(S_SPEC);
        p->sk = SK_L;
    } else if (!cl && !y) {                         /* O·f */
        *op = OP_MOD;
        *arg = C1(S_DIFF) | C2(S_DIFF) | C2A | (fi ? C2N : 0);
    } else
        return 0;
    p->dk = DK_O;
    return 1;
}

/* Czy operacja koloru czyta alfę rozproszoną: postacie z by_alpha. */
static int reads_da(DWORD op, DWORD arg)
{
    return op == OP_BLDA || (arg & (C1(3) | C1A)) == (C1(S_DIFF) | C1A) || (arg & (C2(3) | C2A)) == (C2(S_DIFF) | C2A);
}

/* Kolor. Zwraca 1, gdy potrzebna tekstura, a 2, gdy sam stopień układu bez tekstury. */
static int color(struct g2_plan *p, int ia, DWORD *op, DWORD *arg)
{
    const struct g2_comb *c = &g2.s.cc;
    int cf, co, cl, y, fs, fi = c->factor & 8, one, ot;

    split(c->func, &cf, &co, &cl, &y);
    fs = cf ? fac_src(c, 0) : 0;
    ot = co && c->other == GR_COMBINE_OTHER_TEXTURE;
    one = c->factor == GR_COMBINE_FACTOR_ONE;
    p->sk = SK_NONE;
    p->spec_add = 0;
    *op = OP_SEL2;
    *arg = C1(S_TEX) | C2(S_DIFF);
    if (cf && !fs && by_alpha(c, co, cl, y, ot, ia, p, op, arg))
        return ot ? 1 : 2;
    if (!ot && !fs) {                               /* bez tekstury */
        int iter = !c->invert && !g2.s.delta0
                 && ((c->func == GR_COMBINE_FUNCTION_LOCAL && c->local == GR_COMBINE_LOCAL_ITERATED)
                     || (c->func == GR_COMBINE_FUNCTION_SCALE_OTHER && one
                         && c->other == GR_COMBINE_OTHER_ITERATED));
        p->dk = iter ? DK_ITER : DK_OUT;
        return 0;
    }
    if (ot && !fs) {                                /* B·T + A */
        *op = OP_MOD;
        p->dk = DK_F;
        if (c->invert) {
            *arg |= C1N;
            p->sk = SK_INV;
        } else if (cl && !y) {                      /* f·(T − L): ujemne A */
            if (!one)
                approx("kolor T - L ze współczynnikiem", c);
            *op = OP_SUB;
            p->dk = DK_L;
        } else {
            if (cl || y)
                p->sk = SK_A;
            if (one)
                *op = OP_SEL1;
        }
        p->spec_add = p->sk != SK_NONE;
        return 1;
    }
    if (cl && y == 1 && fs == 1) {                  /* f·(O − L) + L według alfy tekstury */
        DWORD a = ot ? C1(S_TEX) | C2(S_DIFF) : C1(S_DIFF) | C2(S_SPEC);

        if (!co) {                                  /* L·(1 − f) */
            *op = OP_MOD;
            *arg = C1(S_DIFF) | C2(S_TEX) | C2A | (fi ? 0 : C2N);
            p->dk = DK_L;
        } else {
            *op = OP_BLTA;
            if (fi)
                a = ot ? C1(S_DIFF) | C2(S_TEX) : C1(S_SPEC) | C2(S_DIFF);
            if (c->invert)
                a |= C1N | C2N;
            *arg = a;
            p->dk = ot ? DK_L : DK_O;
            p->sk = ot ? SK_NONE : SK_L;            /* argument, nie dodawanie */
            return 1;
        }
    } else {                                        /* f·X + Y, f z tekstury */
        *op = OP_MOD;
        *arg = (ot ? C1(S_TEX) : C1(S_DIFF)) | C2(S_TEX) | (fs == 1 ? C2A : 0) | (fi ? C2N : 0);
        p->dk = DK_X;
        if (y) {
            p->sk = SK_Y;
            p->spec_add = 1;
        }
        if (cl)
            approx("kolor według tekstury minus local", c);
    }
    if (c->invert)
        approx("kolor odwrócony", c);
    return 1;
}

static int alpha(struct g2_plan *p, DWORD *op, DWORD *arg)
{
    const struct g2_comb *c = &g2.s.ac;
    int cf, co, cl, y, fs, fi = c->factor & 8, one, ot;

    split(c->func, &cf, &co, &cl, &y);
    fs = cf ? fac_src(c, 1) : 0;
    ot = co && c->other == GR_COMBINE_OTHER_TEXTURE;
    one = c->factor == GR_COMBINE_FACTOR_ONE;
    *op = AOP_SEL2;
    *arg = A1(SA_TEX) | A2(SA_DIFF);
    if (!ot && !fs) {
        int iter = !c->invert
                 && (((c->func == GR_COMBINE_FUNCTION_LOCAL || c->func == GR_COMBINE_FUNCTION_LOCAL_ALPHA)
                      && c->local == GR_COMBINE_LOCAL_ITERATED)
                     || (c->func == GR_COMBINE_FUNCTION_SCALE_OTHER && one
                         && c->other == GR_COMBINE_OTHER_ITERATED));
        p->ak = iter ? DK_ITER : DK_OUT;
        return 0;
    }
    if (ot && !fs) {
        if (cl && !y) {
            *op = AOP_SUB;
            p->ak = DK_L;
        } else if (y && one && !cl) {
            *op = AOP_ADD;
            p->ak = DK_L;
        } else if (one) {                           /* T, także f·(T − L) + L przy f = 1 */
            *op = AOP_SEL1;
            p->ak = DK_F;
        } else {
            *op = AOP_MOD;
            p->ak = DK_F;
            if (y || cl)
                approx("alfa T·f + local", c);
        }
        if (c->invert) {
            *arg |= A1N;
            if (*op != AOP_SEL1)
                approx("alfa odwrócona", c);
        }
        return 1;
    }
    *op = AOP_MOD;
    if (!co) {                                      /* L·(1 − f) */
        *arg = A1(SA_DIFF) | A2(SA_TEX) | (fi ? 0 : A2N);
        p->ak = DK_L;
    } else {
        *arg = (ot ? A1(SA_TEX) : A1(SA_DIFF)) | A2(SA_TEX) | (fi ? A2N : 0);
        p->ak = DK_X;
        if (cl || y)
            approx("alfa według tekstury plus local", c);
    }
    if (c->invert)
        approx("alfa odwrócona", c);
    return 1;
}

/* Kombiner TMU 0: wynik z local (tekstura TMU 0) i other (wynik TMU 1). MUL z dopełnieniem albo z alfą
 * local w kolorze; pozostałe wymagają gołych tekstur na wejściu drugiego stopnia. BUMP: other − local +
 * alfa local, wypukłości z dwóch przesuniętych kopii mapy wysokości. */
enum { TO_LOCAL, TO_OTHER, TO_MUL, TO_ADD, TO_SUB, TO_SMOOTH, TO_BLA, TO_BOA, TO_BUMP, TO_LOD, TO_OOA, TO_CONST };
#define TF_N 1          /* współczynnik odwrócony */
#define TF_A 2          /* alfa local zamiast koloru */
#define TF_X 4          /* tylko w przybliżeniu */

static int tmu_kind(int func, int fac, int inv, int alpha, int *fl)
{
    int one = fac == GR_COMBINE_FACTOR_ONE, n = fac & 8 ? TF_N : 0;

    *fl = 0;
    switch (func) {
    case GR_COMBINE_FUNCTION_ZERO:
        (void)inv;
        return TO_CONST;
    case GR_COMBINE_FUNCTION_SCALE_OTHER:
        if (one)
            return TO_OTHER;
        *fl = n;
        if ((fac & 7) == GR_COMBINE_FACTOR_OTHER_ALPHA && !alpha)
            return TO_OOA;
        if ((fac & 7) == GR_COMBINE_FACTOR_LOCAL_ALPHA && !alpha)
            *fl |= TF_A;
        if (!(fac & 7) || (fac & 7) > GR_COMBINE_FACTOR_LOCAL_ALPHA)
            *fl |= TF_X;
        return TO_MUL;
    case GR_COMBINE_FUNCTION_LOCAL:
        return TO_LOCAL;
    case GR_COMBINE_FUNCTION_LOCAL_ALPHA:
        *fl = alpha ? 0 : TF_A;
        return TO_LOCAL;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_ADD_LOCAL:
    case GR_COMBINE_FUNCTION_SCALE_OTHER_ADD_LOCAL_ALPHA:
        *fl = !alpha && func == GR_COMBINE_FUNCTION_SCALE_OTHER_ADD_LOCAL_ALPHA ? TF_A : 0;
        if (fac == 0)
            return TO_LOCAL;
        if (fac == GR_COMBINE_FACTOR_ONE_MINUS_LOCAL && !*fl)
            return TO_SMOOTH;
        if (!one)
            *fl |= TF_X;
        return TO_ADD;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL:
        if (!one)
            *fl = TF_X;
        return TO_SUB;
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL_ALPHA:
        if (!alpha) {
            *fl = fac == 0 ? TF_A : one ? 0 : TF_X;
            return fac == 0 ? TO_LOCAL : TO_BUMP;
        }
        /* fall through: dla alfy local i alfa local to jedno */
    case GR_COMBINE_FUNCTION_SCALE_OTHER_MINUS_LOCAL_ADD_LOCAL:
        *fl = n;
        if (one)
            return TO_OTHER;
        switch (fac & 7) {
        case GR_COMBINE_FACTOR_LOCAL_ALPHA: return TO_BLA;
        case GR_COMBINE_FACTOR_OTHER_ALPHA: return TO_BOA;
        case GR_COMBINE_FACTOR_LOD_FRACTION: return TO_LOD;
        default:
            *fl = fac == 0 ? 0 : TF_X;
            return TO_LOCAL;
        }
    default:
        *fl = TF_X;
        return TO_LOCAL;
    }
}

static void tmu_approx(int id)
{
    const struct g2_tmu *t = &g2.t[0];

    g2_once(id, "comb: przybliżenie dwóch TMU: kolor %x/%x, alfa %x/%x, kombiner koloru %x/%x", t->rf, t->rfac,
            t->af, t->afac, g2.s.cc.func, g2.s.cc.factor);
}

/* Voodoo ma za teksturami trzeci stopień (razy kolor), układ nie. Gdy piksel jest iloczynem źródła i tego,
 * co leży w buforze, kolor może domnożyć osobne przejście: dst·B po narysowaniu samych tekstur. */
static int post_ok(const struct g2_plan *p, DWORD cop, DWORD carg)
{
    const struct g2_state *s = &g2.s;

    return cop == OP_MOD && carg == (C1(S_TEX) | C2(S_DIFF)) && !p->sk && !s->cc.invert && !(s->fogmode & 0xFF)
        && s->atest == GR_CMP_ALWAYS && !g2_keyon(s) && s->rgbmask
        && ((s->bsrc == GR_BLEND_ONE && s->bdst == GR_BLEND_ZERO)
            || ((s->bsrc == GR_BLEND_DST_COLOR || s->bsrc == GR_BLEND_ZERO)
                && (s->bdst == GR_BLEND_SRC_COLOR || s->bdst == GR_BLEND_ZERO)));
}

/* Alfa tekstury zamiast jej koloru w argumencie stopnia 0. */
static WORD tex_alpha(DWORD arg)
{
    return (WORD)((arg >> 12 & 3) == S_TEX ? arg | C1A : (arg >> 8 & 3) == S_TEX ? arg | C2A : arg);
}

/* Jednostki układu dla kombinerów TMU. ct, at: kolor i alfa używają tekstury; op i arg to stan
 * kombinera koloru i alfy dla jednej tekstury. */
static void tmus(struct g2_plan *p, int ct, int at, DWORD cop, DWORD carg, DWORD aop, DWORD aarg)
{
    const struct g2_tmu *t = &g2.t[0], *u = &g2.t[1];
    int ck, ak, cf, af, use, L = 0, O = 1, one;

    p->units = 1;
    p->merge = 0;
    p->tmu[0] = 0;
    p->tmu[1] = 1;
    p->cop[0] = (WORD)cop;
    p->aop[0] = (WORD)aop;
    p->arg[0] = (WORD)(carg | aarg);
    if (g2_cfg.tmus == 2 && !t->valid && u->valid) {
        p->tmu[0] = 1;
        return;
    }
    ck = tmu_kind(t->rf, t->rfac, t->rinv, 0, &cf);
    ak = tmu_kind(t->af, t->afac, t->ainv, 1, &af);
    if ((ct && cf & TF_X) || (at && af & TF_X))
        tmu_approx(58);
    if (g2_cfg.tmus < 2 || !u->valid) {
        if (ct && ck == TO_LOCAL && cf & TF_A)
            p->arg[0] = tex_alpha(p->arg[0]);
        return;
    }
    if (!ct) ck = ak;
    if (!at) ak = ck;
    if (ck == TO_LOD) {                             /* parzyste i nieparzyste poziomy w dwóch TMU */
        p->merge = (t->evenodd ^ u->evenodd) == GR_MIPMAPLEVELMASK_BOTH && t->fmt == u->fmt && t->aspect == u->aspect
                && t->llarge == u->llarge && t->lsmall == u->lsmall;
        if (!p->merge)
            tmu_approx(50);
        return;
    }
    /* Które tekstury są potrzebne: bit 0 local, bit 1 other. */
    if (ck == TO_CONST || ak == TO_CONST) {         /* obie stałe obsłużył g2_comb_eval */
        tmu_approx(51);
        ck = ck == TO_CONST ? TO_LOCAL : ck;
        ak = ak == TO_CONST ? TO_LOCAL : ak;
    }
    use = ck == TO_LOCAL ? 1 : ck == TO_OTHER || ck == TO_OOA ? 2 : 3;
    use |= ak == TO_LOCAL ? 1 : ak == TO_OTHER || ak == TO_OOA ? 2 : 3;
    if (use != 3 && !(ct && ck == TO_OOA)) {
        p->tmu[0] = use == 2;
        if (ct && ck == TO_LOCAL && cf & TF_A)
            p->arg[0] = tex_alpha(p->arg[0]);
        return;
    }
    p->units = 2;
    p->arg[1] = 0x4422;                             /* arg1 = tekstura, arg2 = poprzednia jednostka */
    one = cop == OP_SEL1 || !ct;
    if (ct && ck > TO_MUL && ck < TO_LOD) {         /* najpierw other, potem działanie z local */
        L = 1;
        O = 0;
        if (!one && post_ok(p, cop, carg)) {
            p->post = 1;
            p->cop[0] = (WORD)(cop = OP_SEL1);
        } else if (!one)
            tmu_approx(52);
    }
    if (ct && ck == TO_OOA) {                       /* other·alfa other w stopniu 0 */
        L = 1;
        O = 0;
    }
    p->tmu[L] = use & 1 ? 0 : G2_TMUS;
    p->tmu[O] = 1;
#define USES(k, tx) ((k) == TO_LOCAL ? (tx) == 0 : (k) == TO_OTHER || (k) == TO_OOA ? (tx) == 1 : 1)
    /* kolor */
    if (!ct)
        p->cop[1] = OP_SEL2;
    else if (ck == TO_OOA) {
        p->cop[0] = OP_MOD;
        p->arg[0] = (WORD)(aarg | C1(S_TEX) | C2(S_TEX) | C2A | (cf & TF_N ? C2N : 0));
        p->cop[1] = one ? OP_SEL2 : OP_MOD;
        if (!one) {
            p->arg[1] = (p->arg[1] & 0x7FF) | 1 << 13;      /* arg1 = kolor wierzchołka */
            if (cop != OP_MOD || carg != (C1(S_TEX) | C2(S_DIFF)))
                tmu_approx(57);
        }
    } else {
        if (!USES(ck, p->tmu[0])) {                 /* stopień 0 niesie sam współczynnik B */
            if (cop != OP_SEL1 && cop != OP_MOD)
                tmu_approx(53);
            p->cop[0] = OP_SEL2;
        } else if (cop != OP_SEL1 && cop != OP_MOD)
            tmu_approx(54);
        p->cop[1] = USES(ck, p->tmu[1]) ? OP_MOD : OP_SEL2;
        switch (ck) {
        case TO_MUL:                                /* local w jednostce 0 */
            if (cf & TF_N) p->arg[0] ^= C1N;
            if (cf & TF_A) p->arg[0] |= C1A;
            break;
        case TO_ADD:
            p->cop[1] = OP_ADD;
            if (cf & TF_A) p->arg[1] |= 1 << 12;        /* alfa w kolorze argumentu 1 */
            break;
        case TO_SMOOTH: p->cop[1] = OP_SMOOTH; break;
        case TO_SUB: p->cop[1] = OP_SUB; break;
        case TO_BLA: p->cop[1] = OP_BLTA; break;
        case TO_BOA: p->cop[1] = OP_BLCA; break;
        default: break;
        }
        /* other − local i mieszanie: arg1 = poprzednia (other), arg2 = tekstura (local) */
        if (ck == TO_SUB || ((ck == TO_BLA || ck == TO_BOA) && !(cf & TF_N)))
            p->arg[1] = (p->arg[1] & 0x3F) | 4 << 13 | 2 << 8;
        if (ck == TO_BUMP) {                        /* other + (1 − local) − 1/2 */
            p->cop[1] = OP_ADDS;
            p->arg[1] = (p->arg[1] & 0x3F) | 4 << 13 | 2 << 8 | C2N;
            g2_once(59, "comb: wypukłości: alfa mapy wysokości przyjęta jako 1/2");
        }
    }
    /* alfa */
    if (!at) {
        p->aop[1] = AOP_SEL2;
        if (ct && ck == TO_BOA) {                   /* stopień 1 miesza według alfy other ze stopnia 0 */
            p->aop[0] = AOP_SEL1;
            p->arg[1] &= (WORD)~0x3F;               /* alfa wyniku: z wierzchołka */
        }
    } else if (ct && ck == TO_BOA && ak == TO_OTHER) {
        if (aop != AOP_SEL1 && aop != AOP_MOD)
            tmu_approx(55);
        p->aop[0] = AOP_SEL1;
        p->aop[1] = aop == AOP_MOD ? AOP_MOD : AOP_SEL2;
        p->arg[1] = (p->arg[1] & (WORD)~0x3F) | 1 << 1;     /* arg1 = wierzchołek, arg2 = stopień 0 */
    } else {
        if (!USES(ak, p->tmu[0])) {
            if (aop != AOP_SEL1 && aop != AOP_MOD)
                tmu_approx(55);
            p->aop[0] = AOP_SEL2;
        }
        p->aop[1] = USES(ak, p->tmu[1]) ? AOP_MOD : AOP_SEL2;
        if (ak == TO_MUL && (af & TF_N)) {
            if (L == 0)
                p->arg[0] ^= A1N;
            else
                p->arg[1] ^= A1N;
        }
        if (ak == TO_ADD)
            p->aop[1] = AOP_ADD;
        else if (ak == TO_SUB) {                    /* other − local */
            p->aop[1] = AOP_SUB;
            if (L == 1)
                p->arg[1] = (p->arg[1] & (WORD)~0x3F) | 1 << 4 | 2 << 1;
        } else if (ak > TO_MUL && ak != TO_OOA)
            tmu_approx(56);
    }
#undef USES
}

/* Filtr dwuliniowy układu gubi do 2/255 na teksturę (docs/08). Liczą się tekstury, od których alfa rośnie. */
static int alpha_loss(const struct g2_plan *p, DWORD aop, DWORD aarg)
{
    int i, k, f, use = 1, n = 0;

    if (p->units == 0 || aop == AOP_SUB || aarg & (A1N | A2N))
        return 0;
    if (g2_cfg.tmus == 2 && g2.t[1].valid) {
        k = tmu_kind(g2.t[0].af, g2.t[0].afac, g2.t[0].ainv, 1, &f);
        use = !g2.t[0].valid || k == TO_OTHER || k == TO_OOA ? 2 : k == TO_LOCAL ? 1 : k == TO_MUL && !(f & TF_N) ? 3 : 0;
    }
    for (i = 0; i < G2_TMUS; i++)
        if (use >> i & 1 && (g2.t[i].minf == GR_TEXTUREFILTER_BILINEAR || g2.t[i].magf == GR_TEXTUREFILTER_BILINEAR))
            n += 2;
    return n;
}

static int by_src_alpha(int f)
{
    return f == GR_BLEND_SRC_ALPHA || f == GR_BLEND_ONE_MINUS_SRC_ALPHA;
}

void g2_comb_eval(void)
{
    struct g2_plan *p = &g2_plan;
    DWORD cop, carg, aop, aarg;
    int ct, at, used;

    /* Alfa piksela liczy się tylko w mieszaniu i teście alfa. */
    at = 0;
    p->post = 0;
    p->aloss = 0;
    p->ak = DK_ITER;
    aop = AOP_SEL2;
    aarg = A1(SA_TEX) | A2(SA_DIFF);
    used = g2.s.atest != GR_CMP_ALWAYS || by_src_alpha(g2.s.bsrc) || by_src_alpha(g2.s.bdst);
    if (used)
        at = alpha(p, &aop, &aarg);
    ct = color(p, p->ak == DK_ITER || (p->ak == DK_L && g2.s.ac.local == GR_COMBINE_LOCAL_ITERATED), &cop, &carg);
    if (!used && !reads_da(cop, carg) && (p->dk != DK_ITER || g2.s.delta0))
        p->ak = DK_ZERO;                        /* alfy wierzchołka nikt nie czyta: może być stała */
    if ((g2.s.fogmode & 0xFF) && (g2.s.fogmode & GR_FOG_MULT2)) {   /* sam kolor mgły razy f */
        p->dk = DK_ZERO;
        p->sk = SK_NONE;
        p->spec_add = 0;
        ct = 0;
        cop = OP_SEL2;
        carg = C1(S_TEX) | C2(S_DIFF);
    }
    p->units = 0;
    p->merge = 0;
    if ((ct == 1 || at) && g2.t[0].rf == GR_COMBINE_FUNCTION_ZERO && g2.t[0].af == GR_COMBINE_FUNCTION_ZERO) {
        p->tc = g2.t[0].rinv ? 255 : 0;             /* tekstura stała: wszystko na wierzchołkach */
        p->ta = g2.t[0].ainv ? 255 : 0;
        p->sk = SK_NONE;
        p->spec_add = 0;
        p->dk = DK_OUT;
        p->ak = DK_OUT;
        return;
    }
    if (ct == 1 || at)
        tmus(p, ct, at, cop, carg, aop, aarg);
    else if (ct == 2) {
        p->units = 1;
        p->tmu[0] = G2_TMUS;
        p->cop[0] = (WORD)cop;
        p->aop[0] = (WORD)aop;
        p->arg[0] = (WORD)(carg | aarg);
    }
    if (at)
        p->aloss = (BYTE)alpha_loss(p, aop, aarg);
}

/* ------------------------------------------------- wartości na wierzchołku */

static inline float cl1(float v) { return v < 0 ? 0 : v > 255.f ? 255.f : v; }

static inline DWORD u8(float v)
{
    int i;

    __asm__ __volatile__("fistpl %0" : "=m"(i) : "t"(v) : "st");
    return (DWORD)(i < 0 ? 0 : i > 255 ? 255 : i);
}

static inline float ub(DWORD v) { return (float)(int)(v & 255); }

/* tex: kolor albo alfa tekstury, gdy jest stała (g2_plan.tc, ta) */
static float fac(int factor, float local, float al, float ao, float tex)
{
    float x = 0;

    switch (factor & 7) {
    case GR_COMBINE_FACTOR_LOCAL: x = local; break;
    case GR_COMBINE_FACTOR_OTHER_ALPHA: x = ao; break;
    case GR_COMBINE_FACTOR_LOCAL_ALPHA: x = al; break;
    case GR_COMBINE_FACTOR_TEXTURE_ALPHA: x = (float)g2_plan.ta; break;
    case GR_COMBINE_FACTOR_TEXTURE_RGB: x = tex; break;
    default: break;
    }
    return (factor & 8 ? 255.f - x : x) * (1.f / 255.f);
}

/* f 0..1, reszta 0..255. */
static float value(int kind, const struct g2_comb *c, float f, float L, float O, float al)
{
    int cf, co, cl, y;
    float r;

    switch (kind) {
    case DK_F: return f * 255.f;
    case DK_L: return L;
    case DK_O: return O;
    case DK_ZERO: return 0;
    default: break;
    }
    split(c->func, &cf, &co, &cl, &y);
    if (kind == DK_X)
        return cl1((co ? O : 0) - (cl ? L : 0));
    r = (cf ? f * ((co ? O : 0) - (cl ? L : 0)) : 0) + (y == 1 ? L : y == 2 ? al : 0);
    r = cl1(r);
    return c->invert ? 255.f - r : r;
}

static float added(int kind, const struct g2_comb *c, float f, float L, float al)
{
    int cf, co, cl, y;
    float a;

    if (kind == SK_L)
        return L;
    split(c->func, &cf, &co, &cl, &y);
    a = y == 1 ? L : y == 2 ? al : 0;
    if (kind == SK_Y)
        return a;
    if (cl)
        a -= f * L;
    return kind == SK_INV ? 255.f - a - f * 255.f : a;
}

/* 1: g2_comb_vertex daje to samo dla każdego wierzchołka (składniki stałe albo kolor z trybu delta 0). */
int g2_comb_flat(void)
{
    const struct g2_state *s = &g2.s;
    const struct g2_plan *p = &g2_plan;
    int cf, co, cl, y, k = s->cc.factor & 7;
    int av = s->ac.local != GR_COMBINE_LOCAL_CONSTANT || s->ac.other == GR_COMBINE_OTHER_ITERATED;

    split(s->cc.func, &cf, &co, &cl, &y);
    if (p->ak == DK_ITER || (p->ak != DK_ZERO && av) || s->cc.local == GR_COMBINE_LOCAL_DEPTH)
        return 0;
    if (av && (y == 2 || k == GR_COMBINE_FACTOR_LOCAL_ALPHA || k == GR_COMBINE_FACTOR_OTHER_ALPHA))
        return 0;
    return s->delta0 || (p->dk != DK_ITER && s->cc.local != GR_COMBINE_LOCAL_ITERATED
                         && s->cc.other != GR_COMBINE_OTHER_ITERATED);
}

void g2_comb_vertex(const GrVertex *v, DWORD *diff, DWORD *spec)
{
    const struct g2_state *s = &g2.s;
    const struct g2_plan *p = &g2_plan;
    DWORD k, d, sp = 0;
    float it[4], depth = 0, al, ao, ka;
    int i;

    if (s->delta0) {
        it[0] = ub(s->delta0_argb >> 16);
        it[1] = ub(s->delta0_argb >> 8);
        it[2] = ub(s->delta0_argb);
    } else {
        it[0] = cl1(v->r);
        it[1] = cl1(v->g);
        it[2] = cl1(v->b);
    }
    it[3] = cl1(v->a);
    k = g2_argb(s->konst);
    ka = ub(k >> 24);
    if (s->ac.local == GR_COMBINE_LOCAL_DEPTH || s->cc.local == GR_COMBINE_LOCAL_DEPTH)
        depth = cl1((v->ooz + (float)s->zbias) * (1.f / 256.f));
    al = s->ac.local == GR_COMBINE_LOCAL_CONSTANT ? ka : s->ac.local == GR_COMBINE_LOCAL_DEPTH ? depth : it[3];
    ao = s->ac.other == GR_COMBINE_OTHER_CONSTANT ? ka : s->ac.other == GR_COMBINE_OTHER_TEXTURE ? (float)p->ta : it[3];

    if (p->ak == DK_ITER)
        d = u8(it[3]) << 24;
    else
        d = u8(value(p->ak, &s->ac, fac(s->ac.factor, al, al, ao, (float)p->ta), al, ao, al)) << 24;
    for (i = 0; i < 3; i++) {
        int sh = 16 - 8 * i;
        float kc = ub(k >> sh), L, O, f;

        if (p->dk == DK_ITER) {
            d |= u8(it[i]) << sh;
            continue;
        }
        L = s->cc.local == GR_COMBINE_LOCAL_CONSTANT ? kc : s->cc.local == GR_COMBINE_LOCAL_DEPTH ? depth : it[i];
        O = s->cc.other == GR_COMBINE_OTHER_CONSTANT ? kc : s->cc.other == GR_COMBINE_OTHER_TEXTURE ? (float)p->tc : it[i];
        f = fac(s->cc.factor, L, al, ao, (float)p->tc);
        d |= u8(value(p->dk, &s->cc, f, L, O, al)) << sh;
        if (p->sk)
            sp |= u8(added(p->sk, &s->cc, f, L, al)) << sh;
    }
    *diff = d;
    *spec = sp;
}
