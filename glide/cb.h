/* glide2x.dll: plan rysowania, czyli stan kombinerów Glide przełożony na układ (comb.c -> cb.c). */
#ifndef CB_H
#define CB_H
#include "g2.h"

/* Co trafia do wierzchołka. Kombiner Voodoo to out = f·(other − cL·local) + Y, gdzie Y to 0, local
 * albo alfa local. Składniki bez tekstury liczy procesor na wierzchołkach, resztę układ. */
enum { DK_ITER, DK_OUT, DK_F, DK_L, DK_O, DK_X, DK_ZERO };  /* kolor rozproszony; X = other − cL·local */
enum { SK_NONE, SK_A, SK_INV, SK_Y, SK_L };             /* dodawany; A = Y − f·cL·local, INV = 1 − A − f */

struct g2_plan {
    int units;                  /* 0, 1 albo 2 jednostki tekstur układu */
    BYTE tmu[2];                /* z której TMU bierze teksturę jednostka 0 i 1; G2_TMUS: bez tekstury */
    BYTE merge;                 /* poziomy parzyste i nieparzyste z obu TMU: filtr trójliniowy */
    BYTE dk, ak, sk;            /* kolor i alfa rozproszona, kolor dodawany */
    BYTE tc, ta;                /* kolor i alfa tekstury, gdy TMU daje stałą (ZERO, ONE) */
    BYTE spec_add;              /* układ dodaje kolor zwierciadlany (0x2C04 bit 3) */
    BYTE aloss;                 /* o ile filtr układu może zaniżyć testowaną alfę (0..4 z 255) */
    BYTE post;                  /* kolor rozproszony domnaża drugie przejście (cb.c) */
    WORD cop[2], aop[2];        /* operacje (docs/08) */
    WORD arg[2];                /* argumenty: młodsze 16 bitów 0x2D04 i 0x2D14 */
};
extern struct g2_plan g2_plan;

void g2_comb_eval(void);                                /* g2.s, g2.t -> g2_plan */
int g2_comb_flat(void);                                 /* kolory te same dla każdego wierzchołka */
void g2_comb_vertex(const GrVertex *v, DWORD *diff, DWORD *spec);   /* kolory ARGB wierzchołka */

/* tex.c: rejestry tekstur dla planu; 0: brak ważnej tekstury */
int g2_tex_regs(DWORD (*tb)[2], const struct g2_plan *pl);
void g2_tex_used(const struct g2_plan *pl);
DWORD g2_tex_pal_words(const struct g2_plan *pl);       /* ile słów zajmie paleta do wysłania */
DWORD *g2_tex_pal_emit(DWORD *p, const struct g2_plan *pl);
void g2_tex_banks_lost(void);
void g2_tex_reset(void);
void g2_tex_log(void);
void g2_tex_trace_pals(void);
void g2_cb_tex_changed(void);                           /* cb.c: blok tekstur wysłać od nowa */
#define TB_MAX 64
#endif
