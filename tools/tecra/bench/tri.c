/* Pętla trójkątów: opis w tri.h, szablon w tri.inc. */
#include "tri.h"

int tri_setup(TRI *t, const TRIFMT *f)
{
    uint32_t i, k = 0;

#define W(o, a, b) (t->w[k].off = (o), t->w[k].and = (a), t->w[k].or = (b), k++)
    if (!(f->fmt & TRI_RHW) || ((f->fmt & TRI_UV0) != 0 && (f->fmt & TRI_UV0) != TRI_UV0)
        || ((f->fmt & TRI_UV1) != 0 && ((f->fmt & TRI_UV1) != TRI_UV1 || !(f->fmt & TRI_UV0) || f->uv1 < 0))
        || ((f->fmt & TRI_UV1) != 0) != ((f->cmd & 0x10) != 0) || ((f->fmt & TRI_UV0) && f->uv0 < 0))
        return 0;
    W(0, ~0u, 0);
    W(4, ~0u, 0);
    if (f->fmt & TRI_Z)
        W(8, ~0u, 0);
    if (f->rhw >= 0)
        W(f->rhw, ~0u, 0);
    else
        W(0, 0, 0x3F800000u);
    if (f->fmt & TRI_DIFF)
        W(f->diff >= 0 ? f->diff : 0, f->diff >= 0 ? ~0u : 0, f->diff >= 0 ? 0 : 0xFFFFFFFFu);
    if (f->fmt & TRI_SPEC)
        W(f->spec >= 0 ? f->spec : 0, f->spec >= 0 ? ~0u : 0, f->spec >= 0 ? 0 : 0xFF000000u);
    if (f->fmt & TRI_UV0) {
        W(f->uv0, ~0u, 0);
        W(f->uv0 + 4, ~0u, 0);
    }
    if (f->fmt & TRI_UV1) {
        W(f->uv1, ~0u, 0);
        W(f->uv1 + 4, ~0u, 0);
    }
#undef W
    t->words = k;
    t->cmd = 0xFF800000u | (f->cmd & ~0xFE00u);
    for (i = 0; i < k && t->w[i].and == ~0u && t->w[i].off == (int32_t)(4 * i); i++)
        ;
    t->straight = i == k;
    return 1;
}

#define TRI_TYPE static uint32_t *
#define TRI_FN list_any
#define TRI_PUT(o, v) do { \
        uint32_t k_; \
        for (k_ = 0; k_ < t->words; k_++) \
            (o)[k_] = (*(const uint32_t *)((v) + t->w[k_].off) & t->w[k_].and) | t->w[k_].or; \
        (o) += t->words; \
    } while (0)
#include "tri.inc"

/* Typowy wierzchołek gier: x, y, z, rhw, kolor, specular, u, v bez żadnych zmian. */
#define TRI_TYPE static uint32_t *
#define TRI_FN list_8
#define TRI_PUT(o, v) do { \
        const uint32_t *s_ = (const uint32_t *)(v); \
        uint32_t q_ = s_[0], r_ = s_[1]; \
        (o)[0] = q_; (o)[1] = r_; q_ = s_[2]; r_ = s_[3]; \
        (o)[2] = q_; (o)[3] = r_; q_ = s_[4]; r_ = s_[5]; \
        (o)[4] = q_; (o)[5] = r_; q_ = s_[6]; r_ = s_[7]; \
        (o)[6] = q_; (o)[7] = r_; \
        (o) += 8; \
    } while (0)
#include "tri.inc"

uint32_t *tri_list(uint32_t *out, const TRI *t, const uint16_t *idx, uint32_t n)
{
    return t->straight && t->words == 8 ? list_8(out, t, idx, n) : list_any(out, t, idx, n);
}
