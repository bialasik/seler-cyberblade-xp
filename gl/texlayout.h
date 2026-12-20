/* Część stanu tekstury zależna wyłącznie od przydziału powierzchni.
 * Rejestry wymiarów zawierają wymiar oraz jego log2 w bitach 12..15. */
#ifndef TGL_TEXLAYOUT_H
#define TGL_TEXLAYOUT_H

#define HWTEX_MAXLEV 12

struct hwtex_info {
    unsigned code, scale;
    unsigned mem;                   /* pamięć poziomów: 0 karta, 2 AGP (0x2D0C b11-12, 0x2D04 b14-15) */
    int nlev;
    unsigned off[HWTEX_MAXLEV];
    unsigned short pitch[HWTEX_MAXLEV], wd[HWTEX_MAXLEV], ht[HWTEX_MAXLEV];
    unsigned lw, lh;
};

static inline unsigned tex_dimension(unsigned size)
{
    unsigned log = 0;
    while ((1u << log) < size) log++;
    return (log << 12) | size;
}

static inline void tex_set_level(struct hwtex_info *t, int i, unsigned off, unsigned pitch,
                                 unsigned w, unsigned h)
{
    t->off[i] = off;
    t->pitch[i] = pitch & 0x1fffu;
    t->wd[i] = tex_dimension(w);
    t->ht[i] = tex_dimension(h);
    if (!i) {
        t->lw = t->wd[0] >> 12;
        t->lh = t->ht[0] >> 12;
        t->scale = ((w == 1 ? 0x400u : 4096u / w) << 16) | (h == 1 ? 4u : 4096u / h);
    }
}
#endif
