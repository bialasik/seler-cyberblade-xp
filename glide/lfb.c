/*
 * Bezpośredni dostęp do obrazu (LFB). Za RetroGPU (MIT, LICENSE.RetroGPU:
 * glide/src/lfb/lfb.c), bez skalowania i innych głębi koloru.
 *
 * Zapis 565 od góry i odczyt od góry dostają adres wprost w pamięci karty. Reszta pisze do bufora
 * w RAM wypełnionego wzorkiem; przy odblokowaniu na ekran idą tylko piksele, które się zmieniły.
 */
#include "g2.h"
#include <string.h>

static struct {
    int active, shadow, pipe;
    GrBuffer_t buffer;
    GrLfbWriteMode_t mode;
    GrOriginLocation_t origin;
    DWORD seed;
} lk;

static BYTE *shadow;
static DWORD shadow_size;
static GrColorFormat_t lfb_cfmt = GR_COLORFORMAT_ARGB;
static WORD lfb_depth;
static BYTE lfb_alpha = 0xFF;

#define STRIDE16 (g2.w <= 1024 ? 2048u : 4096u)
#define STRIDE32 (STRIDE16 * 2)

/* Wzorek: inny początek wiersza przy każdej blokadzie. W 555 najstarszy bit, a w 888 najstarszy
 * bajt mają wartości, których gra w tych trybach nie zapisze. */
#define PAT_N 3072
static WORD pat16[PAT_N], pat555[PAT_N];
static DWORD pat32[PAT_N], pat888[PAT_N];

static void pat_init(void)
{
    static int ready;
    DWORD r = 0x2545F491u;
    int i;

    if (ready++)
        return;
    for (i = 0; i < PAT_N; i++) {
        r = r * 1664525u + 1013904223u;
        pat32[i] = r ^ r >> 13;
        pat16[i] = (WORD)(pat32[i] >> 7);
        pat555[i] = (WORD)(pat16[i] | 0x8000);
        pat888[i] = (pat32[i] & 0xFFFFFF) | 0xA5000000u;
    }
}

static DWORD row_off(int y) { return ((DWORD)y * 37 + lk.seed) & 1023; }
static const WORD *srow16(int y) { return (lk.mode == GR_LFBWRITEMODE_555 ? pat555 : pat16) + row_off(y); }
static const DWORD *srow32(int y) { return (lk.mode == GR_LFBWRITEMODE_888 ? pat888 : pat32) + row_off(y); }

static int is32(GrLfbWriteMode_t m)
{
    return m == GR_LFBWRITEMODE_888 || m == GR_LFBWRITEMODE_8888 || m == GR_LFBWRITEMODE_565_DEPTH
        || m == GR_LFBWRITEMODE_555_DEPTH || m == GR_LFBWRITEMODE_1555_DEPTH;
}

static DWORD order(DWORD c)
{
    GrColorFormat_t save = g2.cfmt;

    g2.cfmt = lfb_cfmt;
    c = g2_argb(c);
    g2.cfmt = save;
    return c;
}

static DWORD x565(DWORD c)
{
    DWORD r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;

    return (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

static WORD c555(DWORD v) { return (WORD)((v & 0x7FE0) << 1 | (v >> 4 & 0x20) | (v & 0x1F)); }

static const struct g2_surf *surf(GrBuffer_t b)
{
    if (b == GR_BUFFER_AUXBUFFER || b == GR_BUFFER_DEPTHBUFFER)
        return g2.has_aux ? &g2.z : NULL;
    if (b != GR_BUFFER_FRONTBUFFER && g2.open)
        g2_cb_carry();
    return &g2.cb[b == GR_BUFFER_FRONTBUFFER ? g2.front : g2.back];
}

static int is_aux(GrBuffer_t b) { return b == GR_BUFFER_AUXBUFFER || b == GR_BUFFER_DEPTHBUFFER; }

/* Odczyt z pamięci karty po 8 bajtów: każdy to jedna transakcja, niezależnie od szerokości.
 * FILD/FISTP przenoszą 64 bity bez zmian. */
static void vcopy(void *dst, const BYTE *src, DWORD bytes)
{
    BYTE *d = dst;

    for (; bytes && ((DWORD)src & 7); bytes -= 2, d += 2, src += 2)
        *(WORD *)d = *(const volatile WORD *)src;
    for (; bytes >= 8; bytes -= 8, d += 8, src += 8)
        __asm__ __volatile__("fildll %1; fistpll %0" : "=m"(*(unsigned long long *)d)
                             : "m"(*(const unsigned long long *)src) : "st");
    for (; bytes; bytes -= 2, d += 2, src += 2)
        *(WORD *)d = *(const volatile WORD *)src;
}

static void depth_row(WORD *d, int n)
{
    int x;

    if (g2_wbuf())
        for (x = 0; x < n; x++)
            d[x] = g2_depth_code(d[x]);
}

static FxBool lock(GrLock_t type, GrBuffer_t buffer, GrLfbWriteMode_t mode, GrOriginLocation_t origin,
                   FxBool pipe, GrLfbInfo_t *info)
{
    const struct g2_surf *s = surf(buffer);
    int write = (type & 1) == GR_LFB_WRITE_ONLY, aux = is_aux(buffer), y;
    DWORD stride, need;

    if (!g2.open || !info || !s)
        return FXFALSE;
    if (lk.active)
        grLfbUnlock(GR_LFB_WRITE_ONLY, lk.buffer);
    g2_sync();
    g2.zclean = 0;
    if (origin == GR_ORIGIN_ANY)
        origin = g2.s.origin;
    if (mode == GR_LFBWRITEMODE_ANY)
        mode = aux ? GR_LFBWRITEMODE_ZA16 : GR_LFBWRITEMODE_565;
    lk.active = 1;
    lk.buffer = buffer;
    lk.mode = mode;
    lk.origin = origin;
    lk.pipe = pipe && write && !aux;
    lk.shadow = g2.v1 || origin == GR_ORIGIN_LOWER_LEFT || (aux && g2_wbuf())
             || (write && (lk.pipe || mode != (aux ? GR_LFBWRITEMODE_ZA16 : GR_LFBWRITEMODE_565)));
    info->size = sizeof *info;
    info->writeMode = mode;
    info->origin = origin;
    if (!lk.shadow) {
        info->lfbPtr = s->mem;
        info->strideInBytes = s->pitch;
        return FXTRUE;
    }
    stride = write && is32(mode) ? STRIDE32 : STRIDE16;
    need = (g2.v1 ? STRIDE32 : stride) * (DWORD)g2.h;    /* w glide.dll adres nie może się zmienić */
    if (need > shadow_size) {
        if (shadow)
            VirtualFree(shadow, 0, MEM_RELEASE);
        shadow = VirtualAlloc(NULL, need, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        shadow_size = shadow ? need : 0;
        if (!shadow) {
            lk.active = 0;
            return FXFALSE;
        }
    }
    if (!write) {
        for (y = 0; y < g2.h; y++) {
            int sy = origin == GR_ORIGIN_LOWER_LEFT ? g2.h - 1 - y : y;
            WORD *d = (WORD *)(shadow + (DWORD)y * stride);

            vcopy(d, s->mem + (DWORD)sy * s->pitch, (DWORD)g2.w * 2);
            if (aux)
                depth_row(d, g2.w);
        }
    } else {
        pat_init();
        lk.seed = lk.seed * 1664525u + 1013904223u + g2.frame;
        for (y = 0; y < g2.h; y++)
            if (is32(mode))
                memcpy(shadow + (DWORD)y * stride, srow32(y), (DWORD)g2.w * 4);
            else
                memcpy(shadow + (DWORD)y * stride, srow16(y), (DWORD)g2.w * 2);
    }
    info->lfbPtr = shadow;
    info->strideInBytes = stride;
    return FXTRUE;
}

/* ------------------------------------------------- potok pikseli w procesorze
 * Voodoo prowadzi takie zapisy przez klucz koloru, test alfa, głębię i mieszanie, a pomija
 * kombinery (t18 w RetroGPU). */

static int pass(int f, DWORD a, DWORD b)
{
    switch (f) {
    case GR_CMP_NEVER:    return 0;
    case GR_CMP_LESS:     return a < b;
    case GR_CMP_EQUAL:    return a == b;
    case GR_CMP_LEQUAL:   return a <= b;
    case GR_CMP_GREATER:  return a > b;
    case GR_CMP_NOTEQUAL: return a != b;
    case GR_CMP_GEQUAL:   return a >= b;
    default:              return 1;
    }
}

/* other: kolor drugiej strony (celu dla źródła, źródła dla celu); alfa celu to 255 */
static int factor(int f, int src, int other, int sa)
{
    switch (f) {
    case GR_BLEND_ZERO: case GR_BLEND_ONE_MINUS_DST_ALPHA: return 0;
    case GR_BLEND_SRC_ALPHA:                               return sa;
    case GR_BLEND_SRC_COLOR:                               return other;
    case GR_BLEND_ONE_MINUS_SRC_ALPHA:                     return 255 - sa;
    case GR_BLEND_ONE_MINUS_SRC_COLOR:                     return 255 - other;
    case GR_BLEND_ALPHA_SATURATE:                          return src ? 0 : other;
    default:                                               return 255;
    }
}

static void pixel(DWORD src, WORD depth, WORD *px, WORD *z)
{
    const struct g2_state *s = &g2.s;
    int sa = (int)(src >> 24), k;
    DWORD out = src, d;

    if (g2_keyon(s) && g2_keyed(src, g2_argb(s->chromaval), g2_keymax()))
        return;
    if (!pass(s->atest, (DWORD)sa, s->aref))
        return;
    if (s->zmode != GR_DEPTHBUFFER_DISABLE && z) {
        if (s->zfunc != GR_CMP_ALWAYS && !pass(s->zfunc, depth, g2_depth_code(*z)))
            return;
        if (s->zmask)
            *z = g2_depth_code(depth);
    }
    if (!s->rgbmask)
        return;
    if (!(s->bsrc == GR_BLEND_ONE && s->bdst == GR_BLEND_ZERO)) {
        d = x565(*px);
        out = 0;
        for (k = 0; k < 24; k += 8) {
            int sc = (int)(src >> k & 0xFF), dc = (int)(d >> k & 0xFF);
            int v = (sc * factor(s->bsrc, 1, dc, sa) + dc * factor(s->bdst, 0, sc, sa) + 127) / 255;

            out |= (DWORD)(v > 255 ? 255 : v) << k;
        }
    }
    *px = g2_565(out);
}

/* Zapisana wartość -> ARGB i głębia */
static DWORD decode(DWORD v, WORD *depth)
{
    DWORD a = (DWORD)lfb_alpha << 24;

    *depth = lfb_depth;
    switch (lk.mode) {
    case GR_LFBWRITEMODE_565_DEPTH:
        *depth = (WORD)(v >> 16);
        /* dalej */
    case GR_LFBWRITEMODE_565:
        return a | x565(v);
    case GR_LFBWRITEMODE_555_DEPTH:
    case GR_LFBWRITEMODE_1555_DEPTH:
        *depth = (WORD)(v >> 16);
        /* dalej */
    case GR_LFBWRITEMODE_555:
    case GR_LFBWRITEMODE_1555:
        if (lk.mode == GR_LFBWRITEMODE_1555 || lk.mode == GR_LFBWRITEMODE_1555_DEPTH)
            a = v & 0x8000 ? 0xFF000000u : 0;
        return a | x565(c555(v));
    case GR_LFBWRITEMODE_888:
        return a | (order(v) & 0xFFFFFF);
    default:
        return order(v);
    }
}

/* Potok, który niczego nie zmienia, to zwykły zapis. */
static int plain(void)
{
    const struct g2_state *s = &g2.s;

    return !g2_keyon(s) && s->atest == GR_CMP_ALWAYS && s->zmode == GR_DEPTHBUFFER_DISABLE && s->rgbmask
        && s->bsrc == GR_BLEND_ONE && s->bdst == GR_BLEND_ZERO
        && s->cx0 <= 0 && s->cy0 <= 0 && s->cx1 >= g2.w && s->cy1 >= g2.h;
}

/* n pikseli w formacie lk.mode do wiersza dy (od góry) od kolumny x0. pat: piksele równe wzorkowi zostają. */
static void put_row(const struct g2_surf *s, int aux, int dy, int x0, const BYTE *row, const BYTE *pat, int n, int pipe)
{
    const struct g2_state *st = &g2.s;
    int w32 = is32(lk.mode), x, lo = 0, hi = n;
    int zfmt = lk.mode == GR_LFBWRITEMODE_565_DEPTH || lk.mode == GR_LFBWRITEMODE_555_DEPTH
            || lk.mode == GR_LFBWRITEMODE_1555_DEPTH;
    WORD *d = (WORD *)(s->mem + (DWORD)dy * s->pitch) + x0;
    WORD *z = g2.has_aux ? (WORD *)(g2.z.mem + (DWORD)dy * g2.z.pitch) + x0 : NULL;

    if (pipe) {                         /* okno obcinania działa tylko w potoku */
        int cy = st->origin == GR_ORIGIN_LOWER_LEFT ? g2.h - 1 - dy : dy;

        if (cy < st->cy0 || cy >= st->cy1)
            return;
        lo = st->cx0 > x0 ? st->cx0 - x0 : 0;
        hi = st->cx1 - x0 < n ? st->cx1 - x0 : n;
    }
    for (x = lo; x < hi; x++) {
        DWORD v = w32 ? ((const DWORD *)row)[x] : ((const WORD *)row)[x], c;
        WORD dep;

        if (pat && v == (w32 ? ((const DWORD *)pat)[x] : ((const WORD *)pat)[x]))
            continue;
        if (aux || lk.mode == GR_LFBWRITEMODE_ZA16) {
            d[x] = aux ? g2_depth_code((WORD)v) : (WORD)v;
            continue;
        }
        c = decode(v, &dep);
        if (pipe) {
            pixel(c, dep, &d[x], z ? &z[x] : NULL);
            continue;
        }
        d[x] = g2_565(c);
        if (z && zfmt)
            z[x] = g2_depth_code(dep);
    }
}

static void write_back(void)
{
    const struct g2_surf *s = surf(lk.buffer);
    int aux = is_aux(lk.buffer), w32 = is32(lk.mode), pipe = lk.pipe && !plain(), y;
    DWORD stride = w32 ? STRIDE32 : STRIDE16;

    for (y = 0; y < g2.h; y++) {
        const BYTE *row = shadow + (DWORD)y * stride;
        const BYTE *pat = w32 ? (const BYTE *)srow32(y) : (const BYTE *)srow16(y);

        if (memcmp(row, pat, (DWORD)g2.w * (w32 ? 4 : 2)))
            put_row(s, aux, lk.origin == GR_ORIGIN_LOWER_LEFT ? g2.h - 1 - y : y, 0, row, pat, g2.w, pipe);
    }
}

FxBool g2_lfb_region(GrBuffer_t dst, FxU32 x, FxU32 y, GrLfbWriteMode_t fmt, GrOriginLocation_t origin, FxU32 w,
                     FxU32 h, FxBool pipe, FxI32 stride, const void *data)
{
    const struct g2_surf *s = surf(dst);
    int aux = is_aux(dst), r;

    if (!g2.open || !s || x + w > (FxU32)g2.w || y + h > (FxU32)g2.h)
        return FXFALSE;
    if (g2_tracing)
        g2_trace_lfb();
    if (lk.active)
        grLfbUnlock(GR_LFB_WRITE_ONLY, lk.buffer);
    g2_sync();
    g2.zclean = 0;
    lk.mode = fmt;
    pipe = pipe && !aux && !plain();
    for (r = 0; r < (int)h; r++) {
        const BYTE *row = (const BYTE *)data + r * stride;
        int dy = origin == GR_ORIGIN_LOWER_LEFT ? g2.h - 1 - ((int)y + r) : (int)y + r;

        if (fmt == GR_LFBWRITEMODE_565 && !pipe && !aux)
            memcpy(s->mem + (DWORD)dy * s->pitch + x * 2, row, w * 2);
        else
            put_row(s, aux, dy, (int)x, row, NULL, (int)w, pipe);
    }
    return FXTRUE;
}

FX_ENTRY(FxBool) grLfbLock(GrLock_t type, GrBuffer_t buffer, GrLfbWriteMode_t mode, GrOriginLocation_t origin,
                           FxBool pipe, GrLfbInfo_t *info)
{
    if (g2_tracing && (type & 1) == GR_LFB_WRITE_ONLY)
        g2_trace_lfb();
    return lock(type, buffer, mode, origin, pipe, info);
}

FX_ENTRY(FxBool) grLfbUnlock(GrLock_t type, GrBuffer_t buffer)
{
    (void)buffer;
    if (!lk.active)
        return FXFALSE;
    if (lk.shadow && (type & 1) == GR_LFB_WRITE_ONLY && g2.open) {
        g2_sync();
        g2.zclean = 0;
        write_back();
    }
    lk.active = 0;
    return FXTRUE;
}

FX_ENTRY(FxBool) grLfbReadRegion(GrBuffer_t src, FxU32 sx, FxU32 sy, FxU32 w, FxU32 h, FxU32 stride, void *dst)
{
    const struct g2_surf *s = surf(src);
    FxU32 y;

    if (!g2.open || !s || sx + w > (FxU32)g2.w || sy + h > (FxU32)g2.h)
        return FXFALSE;
    g2_sync();
    g2.zclean = 0;
    for (y = 0; y < h; y++) {
        FxU32 r = g2.s.origin == GR_ORIGIN_LOWER_LEFT ? (FxU32)g2.h - 1 - (sy + y) : sy + y;
        WORD *d = (WORD *)((BYTE *)dst + y * stride);

        vcopy(d, s->mem + r * s->pitch + sx * 2, w * 2);
        if (is_aux(src))
            depth_row(d, (int)w);
    }
    return FXTRUE;
}

/* Formaty źródła mają te same numery co tryby zapisu. */
FX_ENTRY(FxBool) grLfbWriteRegion(GrBuffer_t dst, FxU32 dx, FxU32 dy, GrLfbSrcFmt_t fmt, FxU32 w, FxU32 h,
                                  FxI32 stride, void *data)
{
    if (fmt > GR_LFB_SRC_FMT_ZA16) {
        g2_once(40, "lfb: grLfbWriteRegion: format %d nieobsługiwany", (int)fmt);
        return FXFALSE;
    }
    return g2_lfb_region(dst, dx, dy, fmt, g2.s.origin, w, h, FXFALSE, stride, data);
}

FX_ENTRY(void) grLfbWriteColorFormat(GrColorFormat_t f) { lfb_cfmt = f; }
FX_ENTRY(void) grLfbConstantAlpha(GrAlpha_t a) { lfb_alpha = a; }
FX_ENTRY(void) grLfbConstantDepth(FxU16 d) { lfb_depth = d; }

FX_ENTRY(void) grLfbWriteColorSwizzle(FxBool bytes, FxBool words)
{
    if (bytes || words)
        g2_once(41, "lfb: grLfbWriteColorSwizzle pominięte");
}

static GrBuffer_t current(void) { return g2.target_front ? GR_BUFFER_FRONTBUFFER : GR_BUFFER_BACKBUFFER; }

FX_ENTRY(FxBool) guFbReadRegion(int x, int y, int w, int h, void *dst, const int stride)
{
    return grLfbReadRegion(current(), (FxU32)x, (FxU32)y, (FxU32)w, (FxU32)h, (FxU32)stride, dst);
}

FX_ENTRY(FxBool) guFbWriteRegion(int x, int y, int w, int h, const void *src, const int stride)
{
    return grLfbWriteRegion(current(), (FxU32)x, (FxU32)y, GR_LFB_SRC_FMT_565, (FxU32)w, (FxU32)h, stride, (void *)src);
}
