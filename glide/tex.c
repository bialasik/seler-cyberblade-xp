/*
 * glide2x.dll: jednostki tekstur i pamięć TMU (docs-pl/43, etap V3).
 *
 * Każda TMU to 2 MB ciągłej pamięci karty, adresy Glide przechodzą 1:1. Dzięki temu gra może
 * nadpisywać część tekstury, czytać środek łańcucha mipmap albo te same bajty w innym formacie, tak
 * jak na Voodoo. Formaty układu:
 *   565, 1555, 4444, I8 (L8), AI88 (A8L8)   wprost
 *   P8                                       paleta układu
 *   RGB332, A8, AI44, YIQ422                 paleta układu wyliczona z formatu
 *   ARGB8332, AYIQ8422, AP88                 kopia rozwinięta do 8888 (osobne 2 MB, na żądanie)
 *   każdy z kluczem koloru w TMU             tak samo (TEXCHROMA z Glide 3.x)
 * Wczytanie do miejsca, które układ może jeszcze czytać, idzie przez bufor pośredni i kopię 2D w liście
 * (g2_cb_copy), więc zachowuje kolejność z rysowaniem.
 */
#include "texfmt.h"
#include "cb.h"
#include "../gl/texlayout.h"

#define PAGE_SH 10                              /* strona 1 KB: gry układają małe kafelki obok siebie */
#define PAGES (G2_TMU_BYTES >> PAGE_SH)
#define NSLOT 10                                /* gniazda poziomów obu jednostek (docs/08) */

static DWORD used[G2_TMUS][PAGES];              /* epoka ostatniej listy, która czyta stronę */
static DWORD wrote[G2_TMUS][PAGES];             /* numer ostatniego zapisu */
static DWORD wserial;
static BYTE *shadow[G2_TMUS];                   /* surowe bajty tekstur rozwijanych do 8888 */
static int raw;                                 /* shadow dostaje wszystkie tekstury (klucz koloru w TMU) */
static struct { DWORD waits, stages, stage_bytes, direct_bytes, expands, pals; } stat;

/* Palety w kolejności układu (ABGR). serial: numer treści, 0 = nieustawiona. */
enum { PV_TABLE, PV_NCC0, PV_NCC1, PV_OWN, PV_332 = PV_OWN, PV_A8, PV_AI44, PV_N };
struct pal {
    DWORD serial;
    DWORD c[256];
};
static struct pal vpal[G2_TMUS][PV_OWN], cpal[PV_N - PV_OWN];
#define TABLES(t) vpal[g2.v3 ? 0 : (t)]         /* Glide 3.x ma jeden zestaw tablic */
static DWORD pserial;
static DWORD bank[2];                           /* serial palety w bankach układu */

static struct unit {
    struct hwtex_info ti;
    const struct pal *pal;
    int t;                                      /* TMU */
    DWORD p0, p1;                               /* strony TMU (p1 za ostatnią) */
    int t2;                                     /* druga TMU przy łączonych poziomach, -1 brak */
    DWORD q0, q1;
    int x;                                      /* wpis rozwiniętej kopii, -1 brak */
} un[2];

/* ----------------------------------------------------------------- stan */

static struct g2_tmu *tmu(GrChipID_t t)
{
    G2_DIRTY();
    return &g2.t[t == GR_TMU1];
}

static int have(GrChipID_t t) { return t == GR_TMU0 || (t == GR_TMU1 && g2_cfg.tmus == 2); }

FX_ENTRY(void) grTexFilterMode(GrChipID_t t, GrTextureFilterMode_t minf, GrTextureFilterMode_t magf)
{
    struct g2_tmu *m;

    if (!have(t))
        return;
    m = tmu(t);
    m->minf = (BYTE)minf;
    m->magf = (BYTE)magf;
}

FX_ENTRY(void) grTexClampMode(GrChipID_t t, GrTextureClampMode_t s, GrTextureClampMode_t v)
{
    struct g2_tmu *m;

    if (!have(t))
        return;
    m = tmu(t);
    m->cs = (BYTE)s;
    m->ct = (BYTE)v;
}

FX_ENTRY(void) grTexMipMapMode(GrChipID_t t, GrMipMapMode_t mode, FxBool blend)
{
    struct g2_tmu *m;

    if (!have(t))
        return;
    m = tmu(t);
    m->mip = (BYTE)mode;
    m->lodblend = blend != 0;
}

FX_ENTRY(void) grTexLodBiasValue(GrChipID_t t, float bias)
{
    if (have(t))
        tmu(t)->bias = bias;
}

FX_ENTRY(void) grTexCombine(GrChipID_t t, GrCombineFunction_t rf, GrCombineFactor_t rfac, GrCombineFunction_t af,
                            GrCombineFactor_t afac, FxBool rinv, FxBool ainv)
{
    struct g2_tmu *m;

    if (!have(t))
        return;
    m = tmu(t);
    m->rf = (BYTE)rf;
    m->rfac = (BYTE)rfac;
    m->af = (BYTE)af;
    m->afac = (BYTE)afac;
    m->rinv = rinv != 0;
    m->ainv = ainv != 0;
    m->iter = rf != GR_COMBINE_FUNCTION_ZERO || af != GR_COMBINE_FUNCTION_ZERO;
}

FX_ENTRY(void) grTexNCCTable(GrChipID_t t, GrNCCTable_t table)
{
    if (have(t))
        tmu(t)->ncc = table == GR_NCCTABLE_NCC1;
}

FX_ENTRY(void) grTexSource(GrChipID_t t, FxU32 addr, FxU32 evenodd, GrTexInfo *info)
{
    struct g2_tmu *m;

    if (!have(t) || !info)
        return;
    m = tmu(t);
    m->addr = addr;
    m->evenodd = (BYTE)evenodd;
    m->lsmall = (BYTE)info->smallLod;
    m->llarge = (BYTE)info->largeLod;
    m->aspect = (BYTE)info->aspectRatio;
    m->fmt = (BYTE)info->format;
    m->valid = info->largeLod <= info->smallLod && info->smallLod <= GR_LOD_1
            && info->aspectRatio <= GR_ASPECT_1x8 && tex_valid_format(info->format);
}

FX_ENTRY(void) grTexDetailControl(GrChipID_t t, int bias, FxU8 scale, float max)
{
    (void)t; (void)bias; (void)scale; (void)max;
    g2_once(31, "tex: grTexDetailControl pominięte");
}

FX_ENTRY(void) grTexMultibase(GrChipID_t t, FxBool on)
{
    (void)t;
    if (on)
        g2_once(32, "tex: grTexMultibase pominięte");
}

FX_ENTRY(void) grTexMultibaseAddress(GrChipID_t t, GrTexBaseRange_t range, FxU32 addr, FxU32 evenodd, GrTexInfo *info)
{
    (void)t; (void)range; (void)addr; (void)evenodd; (void)info;
    g2_once(33, "tex: grTexMultibaseAddress pominięte");
}

FX_ENTRY(FxU32) grTexMinAddress(GrChipID_t t) { (void)t; return 0; }
FX_ENTRY(FxU32) grTexMaxAddress(GrChipID_t t) { return have(t) ? G2_TMU_BYTES - 8 : 0; }

FX_ENTRY(FxU32) grTexCalcMemRequired(GrLOD_t lmin, GrLOD_t lmax, GrAspectRatio_t aspect, GrTextureFormat_t fmt)
{
    return tex_mem_required(lmin, lmax, aspect, fmt, GR_MIPMAPLEVELMASK_BOTH);
}

FX_ENTRY(FxU32) grTexTextureMemRequired(FxU32 evenodd, GrTexInfo *i)
{
    return tex_mem_required(i->smallLod, i->largeLod, i->aspectRatio, i->format, evenodd);
}

/* ------------------------------------------------- zapis do pamięci TMU */

static int busy(DWORD epoch) { return epoch && (LONG)(epoch - tgl_done_epoch) >= 0; }

/* Bufor pośredni: wiersze po 2048 bajtów, przydzielane w kółko; wiersz jest wolny, gdy układ skończył
 * listę z jego kopią. */
#define STAGE_H 256
static DWORD srow[STAGE_H];
static int shead;

static int stage_rows(int n)
{
    int i, y;

    if (shead + n > STAGE_H)
        shead = 0;
    y = shead;
    for (i = 0; i < n; i++)
        if (busy(srow[y + i])) {
            g2_sync();
            stat.waits++;
            break;
        }
    shead = y + n;
    return y;
}

static int staged(int t, DWORD off, const BYTE *src, DWORD n)
{
    DWORD x = off & 2047, rows = (x + n + 2047) >> 11, y = off >> 11, dst, st;
    int r;

    if (n & 1 || off & 1 || rows > STAGE_H / 2)
        return 0;
    if (!g2.stage.dd && !g2_win_extra(&g2.stage, 1024, STAGE_H, "bufor pośredni"))
        return 0;
    r = stage_rows((int)rows);
    memcpy(g2.stage.mem + (DWORD)r * 2048 + x, src, n);
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    dst = TGL_SURF2D(g2.tm[t].off, 2048);
    st = TGL_SURF2D(g2.stage.off, 2048);
    stat.stages++;
    stat.stage_bytes += n;
    while (n) {
        DWORD w = 2048 - x, h = 1;

        if (!x && n >= 2048)
            h = n >> 11;
        else if (w > n)
            w = n;
        if (!g2_cb_copy(dst, (int)x / 2, (int)y, st, (int)x / 2, r, (int)w / 2, (int)h))
            return 0;
        while (h--) {
            srow[r++] = tgl_list_epoch;
            y++;
            n -= w;
        }
        x = 0;
    }
    return 1;
}

/* Bajty tekstury pod adres TMU. */
static void put(int t, DWORD off, const BYTE *src, DWORD n)
{
    DWORD p, p0, p1;
    int b = 0;

    if (off >= G2_TMU_BYTES)
        return;
    if (n > G2_TMU_BYTES - off)
        n = G2_TMU_BYTES - off;
    if (!n)
        return;
    p0 = off >> PAGE_SH;
    p1 = (off + n - 1) >> PAGE_SH;
    if (g2_tracing)
        g2_trace_tex(t, off, src, n);
    wserial++;
    for (p = p0; p <= p1; p++) {
        b |= busy(used[t][p]);
        wrote[t][p] = wserial;
    }
    if (b && staged(t, off, src, n)) {
        for (p = p0; p <= p1; p++)
            used[t][p] = tgl_list_epoch;
    } else {
        if (b) {
            g2_sync();
            stat.waits++;
        }
        memcpy(g2.tm[t].mem + off, src, n);
        stat.direct_bytes += n;
    }
    g2_cb_tex_changed();
}

static int expanded(int fmt)
{
    return fmt == GR_TEXFMT_ARGB_8332 || fmt == GR_TEXFMT_AYIQ_8422 || fmt == GR_TEXFMT_AP_88;
}

/* Wiersz poziomu krótszy niż 4 bajty: układ nie ma takiego pitcha (docs/08). */
static int narrow(GrLOD_t lod, GrAspectRatio_t aspect, GrTextureFormat_t fmt)
{
    int w, h;

    tex_store_dims(lod, aspect, &w, &h);
    return w * tex_bpp(fmt) < 4 && h > 1;
}

static BYTE *shadow_of(int t)
{
    if (!shadow[t])
        shadow[t] = VirtualAlloc(NULL, G2_TMU_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return shadow[t];
}

/* Klucz koloru w TMU: teksel z zakresu staje się zerem razem z alfą, jeszcze przed filtrem. Układ tego nie
 * ma, więc taka tekstura idzie przez kopię 8888. Do niej trzeba surowych bajtów każdego formatu: wcześniej
 * wgrane bierzemy z pamięci karty przy pierwszym włączeniu. */
void g2_tex_key(GrChipID_t t, int on)
{
    int i;

    if (!have(t) || !g2.open)
        return;
    if (on && !raw) {
        g2_sync();
        raw = 1;
        for (i = 0; i < g2_cfg.tmus; i++)
            if (shadow_of(i))
                CopyMemory(shadow[i], g2.tm[i].mem, G2_TMU_BYTES);
    }
    tmu(t)->key = (BYTE)on;
}

void g2_tex_keyrange(GrChipID_t t, DWORD lo, DWORD hi)
{
    struct g2_tmu *m;

    if (!have(t))
        return;
    m = tmu(t);
    m->klo = lo;
    m->khi = hi;
}

FX_ENTRY(void) grTexDownloadMipMapLevelPartial(GrChipID_t t, FxU32 addr, GrLOD_t lod, GrLOD_t large,
                                               GrAspectRatio_t aspect, GrTextureFormat_t fmt, FxU32 evenodd,
                                               void *data, int start, int end)
{
    static BYTE wide[256 * 4];
    const BYTE *src = data;
    DWORD off, n;
    int w, h, sw, sh, bpp, i;

    if (!have(t) || !g2.open || !data || !tex_valid_format(fmt) || lod > GR_LOD_1 || !tex_level_in(lod, evenodd))
        return;
    tex_dims(lod, aspect, &w, &h);
    tex_store_dims(lod, aspect, &sw, &sh);
    if (start < 0)
        start = 0;
    if (end >= h)
        end = h - 1;
    if (end < start)
        return;
    bpp = tex_bpp(fmt);
    off = addr + tex_level_offset(lod, large, aspect, fmt, evenodd) + (DWORD)(start * sw * bpp);
    n = (DWORD)((end - start + 1) * sw * bpp);
    if (sw != w) {                              /* szerokość 1: w pamięci dwa teksele */
        for (i = 0; i < end - start + 1; i++)
            if (bpp == 2)
                ((WORD *)wide)[2 * i] = ((WORD *)wide)[2 * i + 1] = ((const WORD *)src)[i];
            else
                wide[2 * i] = wide[2 * i + 1] = src[i];
        src = wide;
    }
    if (n == 1) {                               /* 1x1 w 8 bitach */
        wide[0] = wide[1] = src[0];
        src = wide;
        n = 2;
    }
    if ((raw || expanded(fmt) || narrow(lod, aspect, fmt)) && shadow_of(t == GR_TMU1) && off + n <= G2_TMU_BYTES)
        memcpy(shadow[t == GR_TMU1] + off, src, n);
    put(t == GR_TMU1, off, src, n);
}

FX_ENTRY(void) grTexDownloadMipMapLevel(GrChipID_t t, FxU32 addr, GrLOD_t lod, GrLOD_t large, GrAspectRatio_t aspect,
                                        GrTextureFormat_t fmt, FxU32 evenodd, void *data)
{
    grTexDownloadMipMapLevelPartial(t, addr, lod, large, aspect, fmt, evenodd, data, 0, 255);
}

FX_ENTRY(void) grTexDownloadMipMap(GrChipID_t t, FxU32 addr, FxU32 evenodd, GrTexInfo *i)
{
    BYTE *d = i->data;
    GrLOD_t l;

    for (l = i->largeLod; l <= i->smallLod && l <= GR_LOD_1; l++) {
        grTexDownloadMipMapLevel(t, addr, l, i->largeLod, i->aspectRatio, i->format, evenodd, d);
        d += tex_level_data_bytes(l, i->aspectRatio, i->format);
    }
}

/* --------------------------------------------------------------- palety */

static DWORD rgba(int r, int g, int b, int a)
{
#define CL(v) (DWORD)((v) < 0 ? 0 : (v) > 255 ? 255 : (v))
    return CL(a) << 24 | CL(b) << 16 | CL(g) << 8 | CL(r);
#undef CL
}

static int sx9(DWORD v) { return (int)(v << 23) >> 23; }

static void const_pals(void)
{
    int i;

    if (cpal[0].serial)
        return;
    for (i = 0; i < 256; i++) {
        int r = i >> 5, g = i >> 2 & 7, b = i & 3, l = i & 15, a = i >> 4;

        cpal[PV_332 - PV_OWN].c[i] = rgba(r << 5 | r << 2 | r >> 1, g << 5 | g << 2 | g >> 1, b * 0x55, 255);
        cpal[PV_A8 - PV_OWN].c[i] = rgba(i, i, i, i);
        cpal[PV_AI44 - PV_OWN].c[i] = rgba(l * 17, l * 17, l * 17, a * 17);
    }
    for (i = 0; i < PV_N - PV_OWN; i++)
        cpal[i].serial = ++pserial;
}

FX_ENTRY(void) grTexDownloadTablePartial(GrChipID_t t, GrTexTable_t type, void *data, int start, int end)
{
    struct pal *p;
    int i, ch = 0;

    if (!have(t) || !data || type > (g2.v3 ? G2_TABLE_6666 : GR_TEXTABLE_PALETTE))
        return;
    if (type >= GR_TEXTABLE_PALETTE) {
        const DWORD *s = data;

        p = &TABLES(t == GR_TMU1)[PV_TABLE];
        for (i = start < 0 ? 0 : start; i <= end && i < 256; i++) {
            DWORD v = s[i], c;

            /* 6666: karta zostawia sześć starszych bitów każdej składowej, także alfy */
            v = type == G2_TABLE_6666 ? (v & 0xFCFCFCFCu) | (v >> 6 & 0x03030303u) : v | 0xFF000000u;
            c = (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16;

            ch |= p->c[i] != c;
            p->c[i] = c;
        }
    } else {
        const DWORD *k = (const DWORD *)((const GuNccTable *)data)->packed_data;

        p = &TABLES(t == GR_TMU1)[type == GR_TEXTABLE_NCC1 ? PV_NCC1 : PV_NCC0];
        for (i = 0; i < 256; i++) {
            int y = (int)(k[i >> 6] >> ((i >> 4 & 3) * 8) & 0xFF);
            DWORD I = k[4 + (i >> 2 & 3)], Q = k[8 + (i & 3)];
            DWORD c = rgba(y + sx9(I >> 18) + sx9(Q >> 18), y + sx9(I >> 9) + sx9(Q >> 9), y + sx9(I) + sx9(Q), 255);

            ch |= p->c[i] != c;
            p->c[i] = c;
        }
    }
    if (ch || !p->serial) {
        p->serial = ++pserial;
        G2_DIRTY();
        if (g2_tracing)
            g2_trace_pal(t == GR_TMU1, (int)(p - TABLES(t == GR_TMU1)), p->c);
    }
}

void g2_tex_trace_pals(void)
{
    int t, i;

    for (t = 0; t < g2_cfg.tmus; t++)
        for (i = 0; i < PV_OWN; i++)
            g2_trace_pal(t, i, TABLES(t)[i].c);
}

FX_ENTRY(void) grTexDownloadTable(GrChipID_t t, GrTexTable_t type, void *data)
{
    grTexDownloadTablePartial(t, type, data, 0, 255);
}

static const struct pal *pal_of(const struct g2_tmu *m, int t)
{
    switch (m->fmt) {
    case GR_TEXFMT_P_8: case GR_TEXFMT_AP_88:
        return &TABLES(t)[PV_TABLE];
    case GR_TEXFMT_YIQ_422: case GR_TEXFMT_AYIQ_8422:
        return &TABLES(t)[m->ncc ? PV_NCC1 : PV_NCC0];
    case GR_TEXFMT_RGB_332: case GR_TEXFMT_ARGB_8332:
        return &cpal[PV_332 - PV_OWN];
    case GR_TEXFMT_ALPHA_8:
        return &cpal[PV_A8 - PV_OWN];
    case GR_TEXFMT_ALPHA_INTENSITY_44:
        return &cpal[PV_AI44 - PV_OWN];
    default:
        return NULL;
    }
}

/* ------------------------------------------------ kopie rozwinięte do 8888 */

#define XN 64
static struct {
    BYTE live, t, lsmall, llarge, aspect, fmt, evenodd, key;
    DWORD addr, ws, ps;                         /* zapis TMU i paleta, z których powstała */
    DWORD klo, khi;
    DWORD off, end, epoch;
} xc[XN];
static DWORD xhead;
static int xnext;

static int up(DWORD v, int bits) { return (int)(v << (8 - bits) | v >> (2 * bits - 8)); }

/* Teksel jako ARGB; paleta i rgba() mają kolejność ABGR. */
static DWORD texel(const struct g2_tmu *m, const BYTE *s, const struct pal *p, int i)
{
    DWORD v, c;

    v = tex_bpp(m->fmt) == 1 ? s[i] : ((const WORD *)s)[i];
    switch (m->fmt) {
    case GR_TEXFMT_INTENSITY_8:
        c = 0xFF000000u | v * 0x10101u;
        break;
    case GR_TEXFMT_ALPHA_INTENSITY_88:
        c = (v & 0xFF) * 0x10101u | v >> 8 << 24;
        break;
    case GR_TEXFMT_RGB_565:
        c = rgba(up(v & 31, 5), up(v >> 5 & 63, 6), up(v >> 11, 5), 255);
        break;
    case GR_TEXFMT_ARGB_1555:
        c = rgba(up(v & 31, 5), up(v >> 5 & 31, 5), up(v >> 10 & 31, 5), v >> 15 ? 255 : 0);
        break;
    case GR_TEXFMT_ARGB_4444:
        c = rgba(up(v & 15, 4), up(v >> 4 & 15, 4), up(v >> 8 & 15, 4), up(v >> 12, 4));
        break;
    default:
        c = p->c[v & 0xFF];
        if (tex_bpp(m->fmt) == 2)
            c = (c & 0xFFFFFF) | v >> 8 << 24;
        c = (c & 0xFF00FF00u) | (c >> 16 & 0xFF) | (c & 0xFF) << 16;
    }
    return m->key && g2_keyed(c, m->klo, m->khi) ? 0 : c;
}

/* Numer wpisu z aktualną kopią tekstury m albo -1. */
static int expand(const struct g2_tmu *m, int t)
{
    const struct pal *p = pal_of(m, t);
    DWORD end = m->addr + tex_mem_required(m->lsmall, m->llarge, m->aspect, m->fmt, m->evenodd), ws = 0, pg, need = 0, off;
    int i, l, w, h, sw, sh, x, y;

    if (!shadow[t] || end > G2_TMU_BYTES || (!g2.xc.dd && !g2_win_extra(&g2.xc, 1024, 1024, "kopie 8888")))
        return -1;
    for (pg = m->addr >> PAGE_SH; pg <= (end - 1) >> PAGE_SH; pg++)
        if ((LONG)(wrote[t][pg] - ws) > 0)
            ws = wrote[t][pg];
    for (i = 0; i < XN; i++)
        if (xc[i].live && xc[i].addr == m->addr && xc[i].t == t && xc[i].fmt == m->fmt && xc[i].llarge == m->llarge
            && xc[i].lsmall == m->lsmall && xc[i].aspect == m->aspect && xc[i].evenodd == m->evenodd
            && xc[i].ws == ws && xc[i].ps == (p ? p->serial : 0)
            && xc[i].key == m->key && (!m->key || (xc[i].klo == m->klo && xc[i].khi == m->khi)))
            return i;
    for (l = m->llarge; l <= m->lsmall; l++) {
        tex_dims(l, m->aspect, &w, &h);
        need += (DWORD)(w * h) * 4;
    }
    if (xhead + need > G2_TMU_BYTES)
        xhead = 0;
    off = xhead;
    xhead = (xhead + need + 63) & ~63u;
    x = xnext;
    xnext = (xnext + 1) % XN;
    for (i = 0; i < XN; i++)
        if (xc[i].live && (i == x || (xc[i].off < off + need && off < xc[i].end))) {
            if (busy(xc[i].epoch)) {
                g2_sync();
                stat.waits++;
            }
            xc[i].live = 0;
        }
    xc[x].live = 1;
    xc[x].t = (BYTE)t;
    xc[x].lsmall = m->lsmall;
    xc[x].llarge = m->llarge;
    xc[x].aspect = m->aspect;
    xc[x].fmt = m->fmt;
    xc[x].evenodd = m->evenodd;
    xc[x].addr = m->addr;
    xc[x].ws = ws;
    xc[x].ps = p ? p->serial : 0;
    xc[x].key = m->key;
    xc[x].klo = m->klo;
    xc[x].khi = m->khi;
    xc[x].off = off;
    xc[x].end = off + need;
    xc[x].epoch = 0;
    for (l = m->llarge; l <= m->lsmall; l++) {
        const BYTE *s = shadow[t] + m->addr + tex_level_offset(l, m->llarge, m->aspect, m->fmt, m->evenodd);
        DWORD *d = (DWORD *)(g2.xc.mem + off);

        tex_dims(l, m->aspect, &w, &h);
        tex_store_dims(l, m->aspect, &sw, &sh);
        for (y = 0; y < h; y++, s += sw * tex_bpp(m->fmt))
            for (i = 0; i < w; i++)
                *d++ = texel(m, s, p, i);
        off += (DWORD)(w * h) * 4;
    }
    stat.expands++;
    return x;
}

/* ------------------------------------------------------------- rejestry */

static int unit_info(struct unit *u, int t, int merge)
{
    static const BYTE code[16] = { [GR_TEXFMT_RGB_332] = 3, [GR_TEXFMT_YIQ_422] = 3, [GR_TEXFMT_ALPHA_8] = 3,
        [GR_TEXFMT_INTENSITY_8] = 8, [GR_TEXFMT_ALPHA_INTENSITY_44] = 3, [GR_TEXFMT_P_8] = 3,
        [GR_TEXFMT_RGB_565] = 0x21, [GR_TEXFMT_ARGB_1555] = 0x22, [GR_TEXFMT_ARGB_4444] = 0x23,
        [GR_TEXFMT_ALPHA_INTENSITY_88] = 0x0A };
    const struct g2_tmu *m = &g2.t[t], *o = &g2.t[!t];
    int l, w, h, sw, sh, bpp = tex_bpp(m->fmt), i = 0;
    DWORD off;

    if (t != G2_TMUS && !m->valid)
        return 0;
    ZeroMemory(u, sizeof *u);
    u->t = t;
    u->t2 = u->x = -1;
    u->pal = NULL;
    if (t == G2_TMUS) {                         /* działanie bez tekstury: adres byle ważny */
        u->t = 0;
        u->ti.code = 0x21;
        tex_set_level(&u->ti, 0, g2.tm[0].off, 16, 8, 8);
        u->ti.nlev = 1;
        return 1;
    }
    const_pals();
    if (m->key || expanded(m->fmt) || narrow(m->llarge, m->aspect, m->fmt)) {
        u->x = expand(m, t);
        if (u->x < 0)
            return 0;
        u->ti.code = 0x25;
        off = xc[u->x].off;
        for (l = m->llarge; l <= m->lsmall; l++) {
            tex_dims(l, m->aspect, &w, &h);
            tex_set_level(&u->ti, i++, g2.xc.off + off, (unsigned)w * 4, (unsigned)w, (unsigned)h);
            off += (DWORD)(w * h) * 4;
        }
        u->ti.nlev = i;
        return 1;
    }
    u->ti.code = code[m->fmt & 15];
    u->pal = u->ti.code == 3 ? pal_of(m, t) : NULL;
    for (l = m->llarge; l <= m->lsmall; l++) {
        const struct g2_tmu *s = m;
        int st = t;

        if (!tex_level_in(l, m->evenodd)) {
            if (!merge)
                continue;                       /* poziom jest w drugiej TMU */
            s = o;
            st = !t;
        }
        tex_store_dims(l, m->aspect, &sw, &sh);
        tex_dims(l, m->aspect, &w, &h);
        off = s->addr + tex_level_offset(l, s->llarge, s->aspect, s->fmt, s->evenodd);
        if ((sw * bpp < 4 && h > 1) || (off & 3) || off + (DWORD)(sw * bpp * h) > G2_TMU_BYTES)
            break;
        tex_set_level(&u->ti, i++, g2.tm[st].off + off, (unsigned)(sw * bpp < 4 ? 4 : sw * bpp), (unsigned)w, (unsigned)h);
        if (!merge && m->evenodd != GR_MIPMAPLEVELMASK_BOTH)
            break;                              /* co drugi poziom: bez filtra mipmap */
    }
    u->ti.nlev = i;
    if (!i)
        return 0;
    u->p0 = m->addr >> PAGE_SH;
    u->p1 = (m->addr + tex_mem_required(m->lsmall, m->llarge, m->aspect, m->fmt, m->evenodd) + (1u << PAGE_SH) - 1) >> PAGE_SH;
    if (u->p1 > PAGES)
        u->p1 = PAGES;
    if (merge) {
        u->t2 = !t;
        u->q0 = o->addr >> PAGE_SH;
        u->q1 = (o->addr + tex_mem_required(o->lsmall, o->llarge, o->aspect, o->fmt, o->evenodd) + (1u << PAGE_SH) - 1) >> PAGE_SH;
        if (u->q1 > PAGES)
            u->q1 = PAGES;
    }
    return 1;
}

static DWORD filter(const struct g2_tmu *m, int merge, int nlev, DWORD *bias)
{
    DWORD f = (m->magf == GR_TEXTUREFILTER_BILINEAR ? 0x2400u : 0) | (m->minf == GR_TEXTUREFILTER_BILINEAR ? 0x90000u : 0);
    int b, mip = m->mip == GR_MIPMAP_DISABLE || nlev < 2 ? 0 : merge ? 2 : 1;

    if (!mip) {
        *bias = 0;
        return f;
    }
    /* Voodoo bierze poziom floor(lambda), układ round(lambda) z poprawką 3/32 (docs/09). */
    b = (int)(m->bias * 4.f) * 8 + (mip == 1 ? -16 + 3 : 2);
    b = b < -511 ? -511 : b > 511 ? 511 : b;
    *bias = (DWORD)b & 0x3FF;
    return f | (DWORD)mip << 24;
}

static DWORD wrap(const struct g2_tmu *m)
{
    static const BYTE code[3] = { [GR_TEXTURECLAMP_WRAP] = 1, [GR_TEXTURECLAMP_CLAMP] = 3, [G2_CLAMP_MIRROR] = 2 };

    return code[m->cs > 2 ? 0 : m->cs] | (DWORD)code[m->ct > 2 ? 0 : m->ct] << 3;
}

/* Blok rejestrów tekstur w kolejności oryginału, jak build_tex_block w gl/hwtri.c. */
int g2_tex_regs(DWORD (*tb)[2], const struct g2_plan *pl)
{
    DWORD addr[NSLOT], pitch[NSLOT + 2], wd[NSLOT + 2], ht[NSLOT + 2], filt[2], bias[2], c0, c1 = 0;
    int dual = pl->units == 2, i, s, k, n = 0, n0, n1 = 0, first1, last0, last1;
    const struct hwtex_info *t0 = &un[0].ti, *t1 = &un[1].ti;
    DWORD r2d00, r2d38, r2dc8, r2d0c, r2d10;

#define PUT(r, v) (tb[n][0] = (r), tb[n++][1] = (v))
    for (i = 0; i < pl->units; i++)
        if (!unit_info(&un[i], pl->tmu[i], pl->merge))
            return 0;
    n0 = t0->nlev;
    filt[0] = filter(&g2.t[pl->tmu[0]], pl->merge, n0, &bias[0]);
    if (!(filt[0] >> 24 & 3))
        n0 = 1;
    c0 = t0->code;
    if (dual) {
        n1 = t1->nlev;
        filt[1] = filter(&g2.t[pl->tmu[1]], 0, n1, &bias[1]);
        if (!(filt[1] >> 24 & 3))
            n1 = 1;
        c1 = t1->code;
        if (n0 + n1 > NSLOT) {                  /* najmniejsze poziomy odpadają */
            if (n1 <= NSLOT / 2)
                n0 = NSLOT - n1;
            else if (n0 <= NSLOT / 2)
                n1 = NSLOT - n0;
            else
                n0 = n1 = NSLOT / 2;
        }
    }
    last0 = n0 - 1;
    first1 = n0;
    last1 = n0 + n1 - 1;
    for (s = 0; s < NSLOT + 2; s++) {
        const struct hwtex_info *ti = s >= first1 ? t1 : t0;

        i = s >= first1 ? s - first1 : s;
        if (s > last1) {
            pitch[s] = 0x2000u;
            wd[s] = ht[s] = 0;
            continue;
        }
        addr[s] = ti->off[i];
        pitch[s] = ti->pitch[i] | (dual && s >= last0 ? 0 : 0x2000u);
        wd[s] = ti->wd[i];
        ht[s] = ti->ht[i];
    }
    r2d00 = wrap(&g2.t[pl->tmu[0]]) | c0 << 10 | (DWORD)pl->aop[0] << 18;
    r2d38 = dual ? (DWORD)first1 << 24 : 0;
    r2dc8 = t0->lw << 28 | t0->lh << 20 | 0xFFu | (dual ? t1->lw << 24 | t1->lh << 16 : 0);
    r2d0c = 0x30000000u | c1 << 2;
    r2d10 = 0xC0000400u | (dual ? (DWORD)pl->aop[1] << 16 : 0);
    PUT(0x2D00, r2d00);
    PUT(0x2D38, r2d38);
    PUT(0x2D94, pitch[10] << 16 | pitch[11]);
    for (s = 0; s <= last0; s++)
        PUT(0x2D50 + 4 * s, addr[s]);
    for (k = 0; k < NSLOT / 2; k++) {
        PUT(0x2D80 + 4 * k, pitch[2 * k] << 16 | pitch[2 * k + 1]);
        PUT(0x2D98 + 4 * k, wd[2 * k] << 16 | wd[2 * k + 1]);
        PUT(0x2DB0 + 4 * k, ht[2 * k] << 16 | ht[2 * k + 1]);
    }
    PUT(0x2DC8, r2dc8);
    PUT(0x2DD4, t0->scale);
    PUT(0x2DD8, dual ? t1->scale : t0->scale);
    PUT(0x2D30, (DWORD)last0 << 28 | filt[0] | bias[0]);
    PUT(0x2D04, (DWORD)pl->cop[0] << 16 | pl->arg[0]);
    PUT(0x2D08, 0xFFFFFFFFu);
    PUT(0x2D0C, r2d0c);
    PUT(0x2D10, r2d10);
    PUT(0x2D28, 0);
    if (!dual)
        return n;
    r2d00 = wrap(&g2.t[pl->tmu[1]]) | c0 << 10 | (DWORD)pl->aop[0] << 18 | 0x80u;
    PUT(0x2D00, r2d00);
    PUT(0x2D0C, r2d0c);
    PUT(0x2D38, r2d38);
    for (s = first1; s <= last1; s++)
        PUT(0x2D50 + 4 * s, addr[s]);
    PUT(0x2DC8, r2dc8);
    PUT(0x2DD8, t1->scale);
    PUT(0x2D34, (DWORD)last1 << 28 | filt[1] | (filt[1] >> 24 & 3 ? bias[1] : (DWORD)first1 << 5));
    PUT(0x2D00, r2d00);
    PUT(0x2D10, r2d10);
    PUT(0x2D14, (DWORD)pl->cop[1] << 16 | pl->arg[1]);
#undef PUT
    return n;
}

/* Układ przeczyta te tekstury w liście, która jest teraz zapisywana. */
void g2_tex_used(const struct g2_plan *pl)
{
    int i;
    DWORD p;

    for (i = 0; i < pl->units; i++) {
        const struct unit *u = &un[i];

        if (u->x >= 0) {
            xc[u->x].epoch = tgl_list_epoch;
            continue;
        }
        for (p = u->p0; p < u->p1; p++)
            used[u->t][p] = tgl_list_epoch;
        if (u->t2 >= 0)
            for (p = u->q0; p < u->q1; p++)
                used[u->t2][p] = tgl_list_epoch;
    }
}

/* Banki palet. Przy jednej teksturze układ czyta oba na zmianę, a zapis trafia do obu (docs/08). */
static int pal_mask(const struct g2_plan *pl)
{
    const struct pal *a = un[0].pal, *b = un[1].pal;

    if (!pl->units)
        return 0;
    if (pl->units == 1)
        return a && (bank[0] != a->serial || bank[1] != a->serial) ? 1 : 0;
    return (a && bank[0] != a->serial ? 1 : 0) | (b && bank[1] != b->serial ? 2 : 0);
}

DWORD g2_tex_pal_words(const struct g2_plan *pl)
{
    int m = pal_mask(pl);

    return (m & 1 ? 16 * 19u : 0) + (m & 2 ? 16 * 19u : 0);
}

DWORD *g2_tex_pal_emit(DWORD *p, const struct g2_plan *pl)
{
    int m = pal_mask(pl), b, i, k;

    for (b = 0; b < 2; b++) {
        const struct pal *s = un[b].pal;

        if (!(m >> b & 1))
            continue;
        for (i = 0; i < 256; i += 16) {
            *p++ = TGL_REG(0x2CBC);
            *p++ = (DWORD)(b << 16 | i);
            *p++ = 0x7FB00000u | 16u << 10 | (0x2CC0 - 0x2000) / 4;     /* 16 słów do jednego rejestru */
            for (k = 0; k < 16; k++)
                *p++ = s->c[i + k];
        }
        bank[b] = s->serial;
        if (pl->units == 1)
            bank[1] = s->serial;
        stat.pals++;
    }
    return p;
}

void g2_tex_banks_lost(void) { bank[0] = bank[1] = 0; }

/* Nowe okno: inne powierzchnie, układ stoi. */
void g2_tex_reset(void)
{
    ZeroMemory(used, sizeof used);
    ZeroMemory(srow, sizeof srow);
    ZeroMemory(xc, sizeof xc);
    ZeroMemory(&stat, sizeof stat);
    shead = xnext = 0;
    xhead = 0;
    g2_tex_banks_lost();
}

void g2_tex_log(void)
{
    tgl_log("tex: wprost %lu KB, przez bufor pośredni %lu razy %lu KB, czekań %lu, rozwinięć %lu, palet %lu",
            stat.direct_bytes >> 10, stat.stages, stat.stage_bytes >> 10, stat.waits, stat.expands, stat.pals);
}
