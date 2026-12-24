/*
 * tridgl.dll, etap G4b (docs/07-opengl.md): tekstury w pamięci karty.
 *
 * Mesa trzyma swoją kopię każdego poziomu (swrast rysuje z niej, gdy stan wymaga rysowania
 * programowego). Formaty kopii wybieramy tak, żeby miały układ bajtów formatów układu
 * (565, 1555, 4444, 8888, L8, A8L8; docs/08), więc ładowanie do karty to kopia wierszy.
 * GL_ALPHA i GL_INTENSITY trzymamy jako A8L8 (L = 0 albo L = A = I); kombinery liczą się
 * z formatu bazowego GL (hwtri.c).
 *
 * Każdy poziom to osobna powierzchnia DirectDraw (DDSCAPS_TEXTURE w pamięci karty), przydział
 * dopiero przy pierwszym rysowaniu przez układ. Gdy brak miejsca, z karty wypadają tekstury
 * najdawniej użyte (z wyjątkiem tych w jednostkach). Przed zapisem do poziomu albo zwolnieniem
 * pamięci, którą układ może jeszcze czytać, lista idzie do układu i CPU czeka na koniec pracy.
 *
 * Tekstury z paletą (GL_EXT_shared_texture_palette, MESA_FORMAT_CI8) trafiają do karty już
 * jako kolory: format według palety (565, 1555, 4444/8888, L8, A8L8), ponowne ładowanie po
 * zmianie palety (UpdateTexturePalette) albo przełączeniu na paletę wspólną.
 *
 * Jeden wątek rysujący naraz (jak w Quake 3); lista LRU nie ma blokady.
 *
 * Kod własny.
 */
#include "tgl.h"
#include "cpuprof.h"

#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/imports.h"
#include "main/formats.h"
#include "main/texformat.h"
#include "main/texobj.h"
#include "main/teximage.h"
#include "drivers/common/meta.h"
#include "main/texstore.h"
#include "main/mipmap.h"
#include "main/macros.h"
#include "surf.h"
#include "hwtex.h"
#include "alphaband.h"

struct ttex {
    struct gl_texture_object base;  /* musi być pierwsze */
    struct ttex *prev, *next;       /* lista LRU, głowa = ostatnio użyta */
    int listed;
    int tf;                         /* TGL_TF_* poziomów w karcie */
    DWORD code;
    int first, nlev;                /* poziomy first .. first + nlev - 1 w karcie */
    GLint maxlev;                   /* _MaxLevel i format poziomów, dla których to policzono; */
    gl_format mfmt;                 /* ważne przy nlev, dirty == 0; NONE: tekstura z paletą */
    GLuint w[HWTEX_MAXLEV], h[HWTEX_MAXLEV];
    struct tgl_tsurf lev[HWTEX_MAXLEV];
    DWORD bytes;
    DWORD dirty;                    /* bity poziomów Mesy (numer bezwzględny) do załadowania */
    DWORD part;                     /* z nich: zmieniony tylko prostokąt rect[] (TexSubImage) */
    GLushort rect[32][4];           /* x0, y0, x1, y1 (bez x1, y1) zmian od załadowania */
    DWORD lost_gen;
    int used;                       /* trafiła do listy od ostatniego końca pracy układu */
    DWORD used_epoch;               /* numer listy, w której była ostatnio */
    int copied;                     /* zmieniana kopią 2D w liście, */
    DWORD copy_epoch;               /* ostatnio w liście o tym numerze */
    DWORD frame;
    int dynamic;                    /* zmieniana po pierwszym użyciu z AGP: zostaje w karcie */
    DWORD black;                    /* bity poziomów (od first) z czarnym brzegiem (RGB = 0) */
    struct corners corners;
    struct alpha_bounds alpha, light;
    struct ab_mask *ab;
    struct hwtex_info layout;
    DWORD pal_hash;                 /* skrót palety obiektu (UpdateTexturePalette), 0: nieznany */
    DWORD pal_key;                  /* skrót palety, z której jest zawartość karty (0: brak) */
    gl_format ci_fmt;               /* format w karcie dla tekstury z paletą */
};

static struct {
    struct ttex *head, *tail;
    DWORD frame;
    DWORD bytes, peak;
    DWORD loads, load_bytes, evicts, oom, fails, parts;
    DWORD agp_bytes, agp_peak, agp_tex, agp_oom;    /* tekstury w pamięci AGP (agptex) */
    DWORD agp_moved;                /* przeniesione z AGP do karty po zmianie */
    DWORD loc_peak;                 /* szczyt w samej pamięci karty (bytes liczy też AGP) */
    int logged;
    DWORD shared_hash;              /* skrót palety wspólnej, 0: nieznany */
    DWORD pal_sets, pal_reloads;    /* zmiany palet; przeładowania tekstur z ich powodu */
} tx;

static inline struct ttex *T_(struct gl_texture_object *obj)
{
    return (struct ttex *)obj;
}

/* Listy przerwane resetem układu albo porzucone (tgl.h). Oznacza je dowolny wątek, tekstury przegląda rysujący. */
static volatile LONG lost_pend;
static volatile DWORD lost_epoch;
DWORD tgl_lost_n;

void tgl_lists_lost(DWORD epoch)
{
    if (!lost_pend || (LONG)(epoch - lost_epoch) < 0)
        lost_epoch = epoch;
    lost_pend = 1;
    tgl_lost_n++;
}

static void copies_lost(void)
{
    struct ttex *t;
    DWORD epoch = lost_epoch;
    int n = 0;

    lost_pend = 0;
    for (t = tx.head; t; t = t->next)
        if (t->copied && (LONG)(t->copy_epoch - epoch) >= 0) {
            t->dirty = ~0u;
            t->part = 0;
            t->copied = 0;
            n++;
        }
    if (n)
        tgl_log("hwtex: listy od %lu przepadły, tekstur do ponownego załadowania: %d", epoch, n);
}

/* ------------------------------------------------------------- formaty */

static int mesa_to_tf(gl_format f, DWORD *code)
{
    switch (f) {
    case MESA_FORMAT_RGB565:   *code = 0x21; return TGL_TF_565;
    case MESA_FORMAT_ARGB1555: *code = 0x22; return TGL_TF_1555;
    case MESA_FORMAT_ARGB4444: *code = 0x23; return TGL_TF_4444;
    case MESA_FORMAT_ARGB8888: *code = 0x25; return TGL_TF_8888;
    case MESA_FORMAT_L8:       *code = 0x08; return TGL_TF_L8;
    case MESA_FORMAT_AL88:     *code = 0x0A; return TGL_TF_A8L8;
    default:                   return -1;
    }
}

static GLuint choose_format(GLcontext *ctx, GLint ifmt, GLenum format, GLenum type)
{
    int big = tgl_cfg.tex32;

    switch (ifmt) {
    case 3:
    case GL_RGB:
        return big ? MESA_FORMAT_ARGB8888 : MESA_FORMAT_RGB565;
    case GL_R3_G3_B2:
    case GL_RGB4:
    case GL_RGB5:
        return MESA_FORMAT_RGB565;
    case GL_RGB8:
    case GL_RGB10:
    case GL_RGB12:
    case GL_RGB16:
        return MESA_FORMAT_ARGB8888;
    case 4:
    case GL_RGBA:
        return big ? MESA_FORMAT_ARGB8888 : MESA_FORMAT_ARGB4444;
    case GL_RGBA2:
    case GL_RGBA4:
        return MESA_FORMAT_ARGB4444;
    case GL_RGB5_A1:
        return MESA_FORMAT_ARGB1555;
    case GL_RGBA8:
    case GL_RGB10_A2:
    case GL_RGBA12:
    case GL_RGBA16:
        return MESA_FORMAT_ARGB8888;
    case 1:
    case GL_LUMINANCE:
    case GL_LUMINANCE4:
    case GL_LUMINANCE8:
    case GL_LUMINANCE12:
    case GL_LUMINANCE16:
        return MESA_FORMAT_L8;
    case 2:
    case GL_LUMINANCE_ALPHA:
    case GL_LUMINANCE4_ALPHA4:
    case GL_LUMINANCE6_ALPHA2:
    case GL_LUMINANCE8_ALPHA8:
    case GL_LUMINANCE12_ALPHA4:
    case GL_LUMINANCE12_ALPHA12:
    case GL_LUMINANCE16_ALPHA16:
    case GL_ALPHA:
    case GL_ALPHA4:
    case GL_ALPHA8:
    case GL_ALPHA12:
    case GL_ALPHA16:
    case GL_INTENSITY:
    case GL_INTENSITY4:
    case GL_INTENSITY8:
    case GL_INTENSITY12:
    case GL_INTENSITY16:
        return MESA_FORMAT_AL88;
    default:
        return _mesa_choose_tex_format(ctx, ifmt, format, type);
    }
}

/* ------------------------------------------------------------- palety */

static const struct gl_color_table *palette_of(GLcontext *ctx, struct gl_texture_object *obj)
{
    return ctx->Texture.SharedPalette ? &ctx->Texture.Palette : &obj->Palette;
}

/* Skrót zawartości palety (FNV-1a po bajtach, z formatem i rozmiarem), nigdy 0. Gry ustawiają
 * paletę wspólną przed każdą teksturą na jej własną (Half-Life); tekstura jest przeładowana tylko
 * wtedy, gdy zawartość palety różni się od tej, z którą ją wgrano. */
static DWORD palette_hash(const struct gl_color_table *p)
{
    DWORD h = 2166136261u ^ p->_BaseFormat, n, i;
    const GLubyte *b = p->TableUB;

    switch (p->_BaseFormat) {
    case GL_RGBA: n = 4; break;
    case GL_RGB: n = 3; break;
    case GL_LUMINANCE_ALPHA: n = 2; break;
    default: n = 1; break;
    }
    h = (h ^ p->Size) * 16777619u;
    n *= p->Size;
    if (b)
        for (i = 0; i < n; i++)
            h = (h ^ b[i]) * 16777619u;
    return h ? h : 1;
}

/* Format karty dla palety: najmniejszy, który oddaje ją bez strat poza zaokrągleniem. */
static gl_format palette_format(const struct gl_color_table *p)
{
    GLuint i;
    int binary = 1, opaque = 1;

    switch (p->_BaseFormat) {
    case GL_ALPHA:
    case GL_LUMINANCE_ALPHA:
    case GL_INTENSITY:          return MESA_FORMAT_AL88;
    case GL_LUMINANCE:          return MESA_FORMAT_L8;
    case GL_RGB:                return MESA_FORMAT_RGB565;
    default:
        break;
    }
    for (i = 0; i < p->Size; i++) {
        GLfloat a = p->TableF[i * 4 + 3];
        if (a < 1.0f)
            opaque = 0;
        if (a > 0.0f && a < 1.0f)
            binary = 0;
    }
    if (opaque)
        return MESA_FORMAT_RGB565;
    if (binary)
        return MESA_FORMAT_ARGB1555;
    return tgl_cfg.tex32 ? MESA_FORMAT_ARGB8888 : MESA_FORMAT_ARGB4444;
}

static inline GLuint pf(GLfloat f, GLuint max)
{
    return f <= 0.0f ? 0 : f >= 1.0f ? max : (GLuint)(f * max + 0.5f);
}

/* Teksele formatu fmt dla każdego wpisu palety (jak f_ci8 w Mesie: GL_ALPHA ma RGB = 0,
 * GL_LUMINANCE i GL_RGB alfę 1). */
static void palette_texels(const struct gl_color_table *p, gl_format fmt, GLuint *out)
{
    const GLfloat *t = p->TableF;
    GLuint i;

    for (i = 0; i < p->Size; i++) {
        GLfloat r, g, b, a;
        switch (p->_BaseFormat) {
        case GL_ALPHA:              r = g = b = 0; a = t[i]; break;
        case GL_LUMINANCE:          r = g = b = t[i]; a = 1; break;
        case GL_LUMINANCE_ALPHA:    r = g = b = t[2 * i]; a = t[2 * i + 1]; break;
        case GL_INTENSITY:          r = g = b = a = t[i]; break;
        case GL_RGB:                r = t[3 * i]; g = t[3 * i + 1]; b = t[3 * i + 2]; a = 1; break;
        default:                    r = t[4 * i]; g = t[4 * i + 1]; b = t[4 * i + 2]; a = t[4 * i + 3];
        }
        switch (fmt) {
        case MESA_FORMAT_RGB565:
            out[i] = pf(r, 31) << 11 | pf(g, 63) << 5 | pf(b, 31);
            break;
        case MESA_FORMAT_ARGB1555:
            out[i] = (a >= 0.5f ? 0x8000u : 0) | pf(r, 31) << 10 | pf(g, 31) << 5 | pf(b, 31);
            break;
        case MESA_FORMAT_ARGB4444:
            out[i] = pf(a, 15) << 12 | pf(r, 15) << 8 | pf(g, 15) << 4 | pf(b, 15);
            break;
        case MESA_FORMAT_L8:
            out[i] = pf(r, 255);
            break;
        case MESA_FORMAT_AL88:
            out[i] = pf(a, 255) << 8 | pf(r, 255);
            break;
        default:
            out[i] = pf(a, 255) << 24 | pf(r, 255) << 16 | pf(g, 255) << 8 | pf(b, 255);
        }
    }
}

/* ------------------------------------------------------------- LRU i pamięć */

static void lru_unlink(struct ttex *t)
{
    if (!t->listed)
        return;
    if (t->prev)
        t->prev->next = t->next;
    else
        tx.head = t->next;
    if (t->next)
        t->next->prev = t->prev;
    else
        tx.tail = t->prev;
    t->prev = t->next = NULL;
    t->listed = 0;
}

static void lru_front(struct ttex *t)
{
    if (tx.head == t)
        return;
    lru_unlink(t);
    t->next = tx.head;
    if (tx.head)
        tx.head->prev = t;
    tx.head = t;
    if (!tx.tail)
        tx.tail = t;
    t->listed = 1;
}

/* Układ mógł jeszcze nie skończyć list, w których jest ta tekstura. */
static int maybe_busy(const struct ttex *t)
{
    return t->used && (LONG)(t->used_epoch - tgl_done_epoch) >= 0;
}

static void engine_sync(void)
{
    if (tgl_list.ok) {
        unsigned long long t0 = tgl_tsc();
        tgl_list_flush();
        tgl_list_idle(1000);
        TP_ADD(TP_SYNC, t0);
    }
}

static void tex_unload(struct ttex *t)
{
    int i;

    hwtri_bg_flush(1);                      /* odroczone tło może używać tej tekstury */
    if (t->nlev && maybe_busy(t))
        engine_sync();
    if (t->nlev && t->lev[0].agp)
        tx.agp_bytes -= t->bytes;
    for (i = 0; i < t->nlev; i++)
        tgl_tsurf_free(&t->lev[i]);
    tx.bytes -= t->bytes;
    t->bytes = 0;
    t->nlev = 0;
    t->used = 0;
    lru_unlink(t);
}

/* Najdawniej użyta tekstura poza keep; najpierw tylko nieużywane w tej klatce. */
static int evict_one(struct ttex *keep1, struct ttex *keep2, int *synced)
{
    int pass;

    for (pass = 0; pass < 2; pass++) {
        struct ttex *t;
        for (t = tx.tail; t; t = t->prev) {
            if (t == keep1 || t == keep2 || !t->nlev)
                continue;
            if (pass == 0 && t->frame == tx.frame)
                continue;
            if (!*synced) {
                engine_sync();
                *synced = 1;
            }
            tex_unload(t);
            tx.evicts++;
            return 1;
        }
    }
    return 0;
}

/* Wszystkie poziomy w jednym rodzaju pamięci (układ ma jedną flagę pamięci na jednostkę).
 * 0: OK, 1: brak miejsca, -1: inny błąd; przy błędzie nic nie zostaje przydzielone. */
static int tex_alloc_in(struct ttex *t, int agp)
{
    int i;

    for (i = 0; i < t->nlev; i++) {
        int r = agp ? tgl_tsurf_create_agp(&t->lev[i], t->w[i], t->h[i], t->tf)
                    : tgl_tsurf_create(&t->lev[i], t->w[i], t->h[i], t->tf);
        if (r) {
            while (i-- > 0)
                tgl_tsurf_free(&t->lev[i]);
            return r;
        }
    }
    return 0;
}

/* Czy tekstura ma iść najpierw do AGP. W 32 bpp kolor i Z zajmują całą szynę pamięci karty,
 * a tekstury z AGP przychodzą drugą drogą (docs/42). Tekstury zmieniane w trakcie gry zostają
 * w karcie, bo tylko tam zmiana idzie kopią 2D w liście, bez czekania na układ. W 16 bpp
 * najpierw karta. agptex=2 (diagnoza): zawsze AGP, 3 (docs/38): tylko tekstury z jednym
 * poziomem, 4: zawsze karta. */
static int agp_first(const struct ttex *t)
{
    switch (tgl_cfg.agptex) {
    case 1:  return !t->dynamic && tgl_surf_desktop_bpp() == 32;
    case 2:  return 1;
    case 3:  return t->nlev == 1;
    default: return 0;
    }
}

/* Pamięć według agp_first, a gdy w niej brak miejsca, druga (bez usuwania innych tekstur,
 * docs/09); dopiero gdy i tam brak, usuwamy najdawniej użytą teksturę i próbujemy od nowa. */
static int tex_alloc(struct ttex *t, struct ttex *keep)
{
    int i, r, agp = 0, synced = 0;

    t->bytes = 0;
    for (;;) {
        int k, n = 0, order[2];
        order[n++] = agp_first(t);
        if (tgl_cfg.agptex)
            order[n++] = !order[0];
        r = 1;
        for (k = 0; k < n && r == 1; k++) {
            agp = order[k];
            r = tex_alloc_in(t, agp);
            if (agp && r == 1)
                tx.agp_oom++;
            else if (agp && r < 0) {        /* brak sterty AGP albo adresu: jak bez agptex */
                tgl_cfg.agptex = 0;
                tgl_log("hwtex: tekstury w AGP niedostępne, agptex wyłączone");
                r = 1;
            }
        }
        if (r == 0)
            break;
        if (r == 1) {
            tx.oom++;
            if (evict_one(t, keep, &synced))
                continue;
        }
        t->nlev = 0;
        return 0;
    }
    for (i = 0; i < t->nlev; i++)
        t->bytes += (DWORD)t->lev[i].pitch * t->h[i];
    tx.bytes += t->bytes;
    if (tx.bytes > tx.peak)
        tx.peak = tx.bytes;
    if (agp) {
        tx.agp_tex++;
        tx.agp_bytes += t->bytes;
        if (tx.agp_bytes > tx.agp_peak)
            tx.agp_peak = tx.agp_bytes;
    }
    if (tx.bytes - tx.agp_bytes > tx.loc_peak)
        tx.loc_peak = tx.bytes - tx.agp_bytes;
    return 1;
}

/* Wszystkie teksele pierwszego i ostatniego wiersza oraz kolumny mają RGB = 0 (sqclip). */
static int edges_black(const struct gl_texture_image *img, GLuint bpp)
{
    GLuint w = img->Width, hh = img->Height, x, y;
    const GLubyte *d = img->Data;

    for (y = 0; y < hh; y++) {
        const GLubyte *row = d + (size_t)y * img->RowStride * bpp;
        GLuint step = (y == 0 || y == hh - 1) ? 1 : (w > 1 ? w - 1 : 1);
        for (x = 0; x < w; x += step) {
            const GLubyte *p = row + x * bpp;
            DWORD v;
            switch (img->TexFormat) {
            case MESA_FORMAT_RGB565:   v = *(const GLushort *)p; break;
            case MESA_FORMAT_ARGB1555: v = *(const GLushort *)p & 0x7FFFu; break;
            case MESA_FORMAT_ARGB4444: v = *(const GLushort *)p & 0x0FFFu; break;
            case MESA_FORMAT_ARGB8888: v = *(const GLuint *)p & 0xFFFFFFu; break;
            case MESA_FORMAT_L8:       v = p[0]; break;
            case MESA_FORMAT_AL88:     v = p[0]; break;
            default:                   return 0;
            }
            if (v)
                return 0;
        }
    }
    return 1;
}

/* Prostokąt do załadowania: cały poziom albo suma zmian z TexSubImage (przycięta). */
struct trect { GLuint x0, y0, x1, y1; };

static void load_rect(const struct ttex *t, int i, const struct gl_texture_image *img,
                      struct trect *r)
{
    int lev = t->first + i;

    r->x0 = r->y0 = 0;
    r->x1 = img->Width;
    r->y1 = img->Height;
    if (t->part & (1u << lev)) {
        const GLushort *q = t->rect[lev];
        r->x0 = MIN2(q[0], img->Width);
        r->y0 = MIN2(q[1], img->Height);
        r->x1 = MIN2(q[2], img->Width);
        r->y1 = MIN2(q[3], img->Height);
        if (r->x1 < r->x0)
            r->x1 = r->x0;
        if (r->y1 < r->y0)
            r->y1 = r->y0;
    }
}

/* Cel zapisu tekseli: teksel (x, y) prostokąta trafia pod mem + (y - oy) * pitch + (x - ox) * bpp.
 * Poziom w karcie: mem = lev.mem, ox = oy = 0; bufor pośredni: początek przydzielonych wierszy
 * i lewy górny róg prostokąta. */
struct tdst { BYTE *mem; LONG pitch; GLuint ox, oy; };

/* Poziom z paletą: indeksy na teksele formatu t->ci_fmt. */
static void tex_load_ci(struct ttex *t, int i, const struct gl_color_table *pal,
                        const struct tdst *to)
{
    struct gl_texture_image *img = t->base.Image[0][t->first + i];
    GLuint bpp = _mesa_get_format_bytes(t->ci_fmt), mask = pal->Size - 1, x, y;
    GLuint lut[256];
    BYTE *dst;
    LONG pitch = to->pitch;
    struct trect r;

    load_rect(t, i, img, &r);
    dst = to->mem - (LONG)to->oy * pitch - (LONG)(to->ox * bpp);
    palette_texels(pal, t->ci_fmt, lut);
    for (y = r.y0; y < r.y1; y++) {
        const GLubyte *s = (const GLubyte *)img->Data + (size_t)y * img->RowStride;
        BYTE *d = dst + y * pitch;
        switch (bpp) {
        case 1:
            for (x = r.x0; x < r.x1; x++)
                d[x] = (BYTE)lut[s[x] & mask];
            break;
        case 2:
            for (x = r.x0; x < r.x1; x++)
                ((WORD *)d)[x] = (WORD)lut[s[x] & mask];
            break;
        default:
            for (x = r.x0; x < r.x1; x++)
                ((DWORD *)d)[x] = lut[s[x] & mask];
        }
    }
    t->black &= ~(1u << i);
    tx.loads++;
    if (r.x1 - r.x0 < img->Width || r.y1 - r.y0 < img->Height)
        tx.parts++;
    tx.load_bytes += (r.x1 - r.x0) * bpp * (r.y1 - r.y0);
}

static void tex_load(struct ttex *t, int i, const struct tdst *to)
{
    struct gl_texture_image *img = t->base.Image[0][t->first + i];
    GLuint bpp = _mesa_get_format_bytes(img->TexFormat);
    GLuint srcs = img->RowStride * bpp, y, rowb;
    const GLubyte *src = img->Data;
    LONG pitch = to->pitch;
    BYTE *dst = to->mem - (LONG)to->oy * pitch - (LONG)(to->ox * bpp);
    struct trect r;

    /* Metadane (obrysy, czarne brzegi) zawsze z całego poziomu w RAM: po zmianie prostokąta
     * mogą być inne, a odczyt z RAM jest tani wobec zapisu do karty. */
    load_rect(t, i, img, &r);
    rowb = (r.x1 - r.x0) * bpp;

    if (!i && tgl_cfg.sqclip == 2) {
        unsigned rgb = img->TexFormat == MESA_FORMAT_RGB565 ? 0xffff :
                       img->TexFormat == MESA_FORMAT_ARGB4444 ? 0x0fff :
                       img->TexFormat == MESA_FORMAT_ARGB1555 ? 0x7fff : 0;
        t->light.side = 0;
        if (rgb && img->Width == img->Height && img->Width >= 8 && img->Width <= 64)
            tex_bounds_scan(&t->light, img->Width, img->RowStride, (const GLushort *)src, rgb);
    }
    if (!i && tgl_cfg.alphaclip) {
        t->alpha.side = 0;
        if (img->TexFormat == MESA_FORMAT_ARGB4444 && img->_BaseFormat == GL_RGBA
            && img->Width == img->Height && img->Width >= 8 && img->Width <= 256)
            alpha_scan(&t->alpha, img->Width, img->RowStride, (const GLushort *)src);
        if (tgl_cfg.alphaclip == 3 && t->alpha.side == 64) {
            if (!t->ab) t->ab = malloc(sizeof *t->ab);
            if (t->ab) ab_scan(t->ab, (const GLushort *)src, img->RowStride);
        }
    }
    if (i == 0 && tgl_cfg.coverage == 2) {
        t->corners.side = 0;
        if (img->TexFormat == MESA_FORMAT_ARGB4444 && img->_BaseFormat == GL_RGBA
            && img->Width == img->Height && img->Width >= 8)
            corners_scan(&t->corners, img->Width, img->RowStride, (const GLushort *)src);
    }
    for (y = r.y0; y < r.y1; y++)
        memcpy(dst + y * pitch + r.x0 * bpp, src + y * srcs + r.x0 * bpp, rowb);
    if (tgl_cfg.sqclip && edges_black(img, bpp))
        t->black |= 1u << i;
    else
        t->black &= ~(1u << i);
    tx.loads++;
    if (r.x1 - r.x0 < img->Width || r.y1 - r.y0 < img->Height)
        tx.parts++;
    tx.load_bytes += rowb * (r.y1 - r.y0);
}

/* ------------------------------------------------------------- bufor pośredni */

/*
 * Zmiana prostokąta tekstury, której układ może jeszcze używać (docs/15, zadanie 01): zamiast
 * czekać na koniec list, teksele idą do bufora pośredniego w karcie, a do listy kopia 2D do
 * tekstury, więc układ zmienia ją w kolejności z rysowaniem (mapy świateł Quake 2 przy
 * światłach dynamicznych: kilkanaście zmian na klatkę). Wiersze bufora przydzielane po kolei;
 * wiersz wolny, gdy lista z jego kopią jest skończona (epoki list jak przy teksturach).
 * Kopie zawsze w formacie 16 bpp, także przy pulpicie 32 bpp (format należy do operacji 2D,
 * docs/42); teksele 8 i 32 bit jako pary albo połówki pikseli 16 bit.
 */
#define STAGE_W     512             /* pikseli 16 bit w wierszu */
#define STAGE_H     256
#define STAGE_REC   64
static struct {
    struct tgl_tsurf s;
    int state;                      /* 0 jeszcze nie, 1 jest, -1 nie da się */
    int head;                       /* następny wiersz */
    struct { int y0, y1; DWORD epoch; } rec[STAGE_REC];
    int nrec;
    DWORD copies, bytes, waits, fallback;
} st;

static int stage_ready(void)
{
    if (st.state == 1 && !tgl_tsurf_alive(&st.s)) {
        ZeroMemory(&st.s, sizeof st.s);
        st.state = 0;
    }
    if (st.state == 1 && tgl_tsurf_restore(&st.s) < 0) {
        tgl_tsurf_free(&st.s);
        st.state = 0;
    }
    if (st.state == 0) {
        st.state = tgl_tsurf_create(&st.s, STAGE_W, STAGE_H, TGL_TF_565) == 0
                   && !(st.s.off & 15) && !(st.s.pitch & 15) && st.s.pitch <= 0x3FF0 ? 1 : -1;
        if (st.state < 0)
            tgl_log("hwtex: bez bufora pośredniego dla zmian tekstur w użyciu");
        st.head = 0;
        st.nrec = 0;
    }
    return st.state == 1;
}

/* Pierwszy z h wolnych wierszy bufora; przy zajętym wierszu czekamy na układ. */
static int stage_rows(int h)
{
    int y0, i, j, busy = 0;

    if (st.head + h > STAGE_H)
        st.head = 0;
    y0 = st.head;
    for (i = 0; i < st.nrec; i++)
        if (st.rec[i].y0 < y0 + h && y0 < st.rec[i].y1
            && (LONG)(st.rec[i].epoch - tgl_done_epoch) >= 0)
            busy = 1;
    if (busy || st.nrec == STAGE_REC) {
        engine_sync();
        st.waits++;
        st.nrec = 0;                        /* kopie są zrobione albo przepadły z listą; jej numer się wtedy nie zmienia,
                                             * więc po nim zapis nigdy by się nie zwolnił */
    }
    for (i = j = 0; i < st.nrec; i++)
        if ((LONG)(st.rec[i].epoch - tgl_done_epoch) >= 0)
            st.rec[j++] = st.rec[i];
    st.nrec = j;
    st.head = y0 + h;
    return y0;
}

/* 1: prostokąt poziomu i jest w liście jako kopia 2D (bez czekania na układ). */
static int stage_level(struct ttex *t, int i, const struct gl_color_table *pal)
{
    struct gl_texture_image *img = t->base.Image[0][t->first + i];
    gl_format f = pal ? t->ci_fmt : img->TexFormat;
    GLuint bpp = _mesa_get_format_bytes(f), x0, x1, w16, h;
    struct tgl_tsurf *lv = &t->lev[i];
    struct trect r;
    struct tdst to;
    int y0;

    if (!(t->part & (1u << (t->first + i))) || lv->agp || (lv->off & 15)
        || (lv->pitch & 15) || lv->pitch > 0x3FF0)
        return 0;                           /* kopia 2D tylko do pamięci karty */
    load_rect(t, i, img, &r);
    if (r.x1 <= r.x0 || r.y1 <= r.y0)
        return 1;
    if (bpp == 1) {                         /* L8: pełne pary tekseli */
        r.x0 &= ~1u;
        r.x1 = MIN2((r.x1 + 1) & ~1u, img->Width);
        if ((r.x1 - r.x0) & 1)
            return 0;
    } else if (bpp != 2 && bpp != 4)
        return 0;
    x0 = r.x0 * bpp / 2;
    x1 = r.x1 * bpp / 2;
    w16 = x1 - x0;
    h = r.y1 - r.y0;
    if (w16 > STAGE_W || h > STAGE_H || !stage_ready())
        return 0;
    if (tgl_list_room(24) != TGL_HW_OK || !tgl_list.ok)
        return 0;
    y0 = stage_rows((int)h);
    /* Zapis z sumą prostokątów przyciętą jak wyżej (L8: do par). */
    t->rect[t->first + i][0] = (GLushort)r.x0;
    t->rect[t->first + i][2] = (GLushort)r.x1;
    to.mem = st.s.mem + (LONG)y0 * st.s.pitch;
    to.pitch = st.s.pitch;
    to.ox = r.x0;
    to.oy = r.y0;
    if (pal)
        tex_load_ci(t, i, pal, &to);
    else
        tex_load(t, i, &to);
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    if (!tgl_list_copy2d(TGL_SURF2D(lv->off, lv->pitch), (int)x0, (int)r.y0,
                         TGL_SURF2D(st.s.off, st.s.pitch), 0, y0, (int)w16, (int)h, 2)) {
        st.fallback++;
        return 0;                           /* bufor pośredni zapisany na próżno; ładujemy wprost */
    }
    st.rec[st.nrec].y0 = y0;
    st.rec[st.nrec].y1 = y0 + (int)h;
    st.rec[st.nrec].epoch = tgl_list_epoch;
    st.nrec++;
    st.copies++;
    tgl_tex_copies++;
    st.bytes += w16 * 2 * h;
    t->used = t->copied = 1;
    t->used_epoch = t->copy_epoch = tgl_list_epoch;
    return 1;
}

/* ------------------------------------------------------------- zewnętrzne */

static void tex_layout(struct ttex *t)
{
    int i;
    t->layout.code = t->code;
    t->layout.mem = t->nlev && t->lev[0].agp ? 2 : 0;
    t->layout.nlev = t->nlev;
    for (i = 0; i < t->nlev; i++)
        tex_set_level(&t->layout, i, t->lev[i].off, t->lev[i].pitch, t->w[i], t->h[i]);
}

const struct hwtex_info *hwtex_validate(GLcontext *ctx, struct gl_texture_object *obj,
                                        struct gl_texture_object *keep)
{
    struct ttex *t = T_(obj);
    struct gl_texture_image *img;
    const struct gl_color_table *pal = NULL;
    DWORD code, mask;
    int tf, first, n, i, synced = 0;

    if (!tgl_cfg.tex || !obj || obj->Target != GL_TEXTURE_2D || !obj->_Complete)
        return 0;
    if (lost_pend)
        copies_lost();
    first = obj->BaseLevel;
    img = obj->Image[0][first];
    /* Bez zmian od ostatniego pełnego sprawdzenia: każda zmiana obrazów gasi to przez dirty (mark),
     * a wyładowanie przez nlev. Sprawdzanie poziomów od nowa to do 20 linii pamięci na teksturę. */
    if (t->nlev && !t->dirty && t->first == first && t->maxlev == obj->_MaxLevel && img
        && img->TexFormat == t->mfmt && t->lost_gen == tgl_surf_lost_gen) {
        t->part = 0;
        t->frame = tx.frame;
        lru_front(t);
        return &t->layout;
    }
    if (!img || img->Border || !img->Data || img->Width > 2048 || img->Height > 2048
        || (img->Width & (img->Width - 1)) || (img->Height & (img->Height - 1)))
        return 0;
    if (img->TexFormat == MESA_FORMAT_CI8) {
        DWORD key;
        pal = palette_of(ctx, obj);
        if (!pal->Size || !pal->TableF || pal->Size > 256 || (pal->Size & (pal->Size - 1)))
            return 0;
        if (ctx->Texture.SharedPalette) {
            if (!tx.shared_hash)
                tx.shared_hash = palette_hash(pal);
            key = tx.shared_hash;
        } else {
            if (!t->pal_hash)
                t->pal_hash = palette_hash(pal);
            key = t->pal_hash;
        }
        if (t->pal_key != key) {
            if (t->pal_key)
                tx.pal_reloads++;
            t->pal_key = key;
            t->ci_fmt = palette_format(pal);
            t->dirty = ~0u, t->part = 0;
        }
        tf = mesa_to_tf(t->ci_fmt, &code);
    } else
        tf = mesa_to_tf(img->TexFormat, &code);
    if (tf < 0)
        return 0;
    n = obj->_MaxLevel - first + 1;
    if (n > HWTEX_MAXLEV)
        n = HWTEX_MAXLEV;
    for (i = 0; i < n; i++) {
        struct gl_texture_image *im = obj->Image[0][first + i];
        if (!im || !im->Data || im->TexFormat != img->TexFormat)
            break;
    }
    n = i;
    if (n < 1)
        return 0;

    /* Inny układ poziomów niż w karcie: od nowa. */
    if (t->nlev) {
        int same = t->tf == tf && t->first == first && t->nlev == n;
        for (i = 0; same && i < n; i++)
            same = t->w[i] == obj->Image[0][first + i]->Width
                && t->h[i] == obj->Image[0][first + i]->Height;
        if (!same)
            tex_unload(t);
    }
    mask = (n >= 32 ? ~0u : (1u << n) - 1) << first;
    if ((t->dirty & mask) && t->nlev && t->lev[0].agp && tgl_cfg.agptex == 1 && !t->dynamic) {
        t->dynamic = 1;
        if (tgl_surf_desktop_bpp() == 32) {
            tex_unload(t);
            tx.agp_moved++;
        }
    }
    /* Zmiana trybu ekranu albo DOS: powierzchnie odtworzone bez zawartości. */
    if (t->nlev && t->lost_gen != tgl_surf_lost_gen) {
        for (i = 0; i < t->nlev; i++) {
            int r = tgl_tsurf_restore(&t->lev[i]);
            if (r < 0) {
                int j;
                for (j = 0; j < t->nlev; j++)
                    if (!tgl_tsurf_alive(&t->lev[j]))
                        ZeroMemory(&t->lev[j], sizeof t->lev[j]);
                tex_unload(t);
                break;
            }
            if (r > 0)
                t->dirty = ~0u, t->part = 0;
        }
    }
    if (!t->nlev) {
        t->black = 0;
        t->tf = tf;
        t->code = code;
        t->first = first;
        t->nlev = n;
        for (i = 0; i < n; i++) {
            t->w[i] = obj->Image[0][first + i]->Width;
            t->h[i] = obj->Image[0][first + i]->Height;
        }
        if (!tex_alloc(t, T_(keep))) {
            tx.fails++;
            if (tx.logged < 16) {
                tx.logged++;
                tgl_log("hwtex: tekstura %u %ux%u (%d poziomów) nie mieści się w karcie, w karcie %lu KB",
                        obj->Name, t->w[0], t->h[0], n, tx.bytes >> 10);
            }
            return 0;
        }
        t->dirty = ~0u, t->part = 0;
        tex_layout(t);
    } else if (t->lost_gen != tgl_surf_lost_gen) {
        /* DirectDraw mógł zmienić adresy i odstępy wierszy. */
        tex_layout(t);
    }
    t->lost_gen = tgl_surf_lost_gen;
    if (t->dirty & mask) {
        hwtri_bg_flush(1);
        for (i = 0; i < n; i++)
            if (t->dirty & (1u << (first + i)))
            {
                unsigned long long t0 = tgl_tsc();
                struct tdst to;
                if (!synced && maybe_busy(t)) {
                    if (tgl_cfg.texstage && stage_level(t, i, pal)) {
                        TP_ADD(TP_TEXLOAD, t0);
                        continue;
                    }
                    {
                        CPX_BEGIN(ts);
                        engine_sync();
                        CPX_END(ts, CPX_TEXSYNC);
                    }
                    synced = 1;
                    t0 = tgl_tsc();
                }
                to.mem = t->lev[i].mem;
                to.pitch = t->lev[i].pitch;
                to.ox = to.oy = 0;
                if (pal)
                    tex_load_ci(t, i, pal, &to);
                else
                    tex_load(t, i, &to);
                TP_ADD(TP_TEXLOAD, t0);
            }
        __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    }
    t->dirty = 0;
    t->part = 0;
    t->maxlev = obj->_MaxLevel;
    t->mfmt = pal ? MESA_FORMAT_NONE : img->TexFormat;
    t->frame = tx.frame;
    lru_front(t);

    return &t->layout;
}

int hwtex_black_edges(struct gl_texture_object *obj)
{
    const struct ttex *t = T_(obj);
    DWORD need;

    if (!t->nlev)
        return 0;
    if (obj->MinFilter == GL_NEAREST || obj->MinFilter == GL_LINEAR)
        need = 1;
    else
        need = t->nlev >= 32 ? ~0u : (1u << t->nlev) - 1;
    return (t->black & need) == need;
}

/* Po sprawdzeniu czarnych brzegów i CLAMP w sqclip_ok. */
const struct alpha_bounds *hwtex_light_bounds(struct gl_texture_object *obj)
{
    const struct alpha_bounds *a = &T_(obj)->light;
    return a->side && (obj->MinFilter == GL_LINEAR || obj->MinFilter == GL_NEAREST) ? a : NULL;
}

const struct ab_mask *hwtex_ab_mask(struct gl_texture_object *obj)
{
    return T_(obj)->ab;
}

const struct alpha_bounds *hwtex_alpha_bounds(struct gl_texture_object *obj)
{
    const struct alpha_bounds *a = &T_(obj)->alpha;
    if (!a->side || obj->Image[0][obj->BaseLevel]->TexFormat != MESA_FORMAT_ARGB4444
        || (a->border && (obj->WrapS == GL_REPEAT || obj->WrapT == GL_REPEAT)))
        return NULL;
    return a;
}

const struct corners *hwtex_corners(struct gl_texture_object *obj)
{
    const struct corners *m = &T_(obj)->corners;
    if (!m->side || (m->border && (obj->WrapS == GL_REPEAT || obj->WrapT == GL_REPEAT)))
        return NULL;
    return m;
}

void hwtex_used(struct gl_texture_object *obj)
{
    struct ttex *t = T_(obj);

    t->used = 1;
    t->used_epoch = tgl_list_epoch;
}

void hwtex_frame(void)
{
    tx.frame++;
}

void hwtex_log_stats(void)
{
    tgl_log("hwtex: w karcie %lu KB (szczyt %lu KB), załadowań poziomów %lu (%lu KB, w tym"
            " fragmentów %lu), usunięć %lu, braków pamięci %lu, tekstur poza kartą %lu",
            (tx.bytes - tx.agp_bytes) >> 10, tx.loc_peak >> 10, tx.loads, tx.load_bytes >> 10,
            tx.parts, tx.evicts, tx.oom, tx.fails);
    if (tx.agp_tex || tx.agp_oom)
        tgl_log("hwtex: w AGP %lu KB (szczyt %lu KB, razem z kartą %lu KB), tekstur umieszczonych"
                " w AGP %lu, przeniesionych do karty po zmianie %lu, braku miejsca w AGP %lu",
                tx.agp_bytes >> 10, tx.agp_peak >> 10, tx.peak >> 10, tx.agp_tex, tx.agp_moved,
                tx.agp_oom);
    if (tx.pal_sets)
        tgl_log("hwtex: zmian palet %lu, przeładowań tekstur z paletą po zmianie zawartości %lu",
                tx.pal_sets, tx.pal_reloads);
    if (st.copies || st.state)
        tgl_log("hwtex: zmiany tekstur w użyciu przez kopię 2D w liście: %lu (%lu KB), czekań na"
                " wolne wiersze %lu, kopii nieudanych %lu, bufor %s", st.copies, st.bytes >> 10,
                st.waits, st.fallback, st.state > 0 ? "jest" : st.state < 0 ? "niedostępny" : "nieużyty");
}

/* ------------------------------------------------------------- funkcje Mesy */

static struct gl_texture_object *tex_new(GLcontext *ctx, GLuint name, GLenum target)
{
    struct ttex *t = CALLOC_STRUCT(ttex);
    (void)ctx;

    if (!t)
        return NULL;
    _mesa_initialize_texture_object(&t->base, name, target);
    return &t->base;
}

/* Ostatnia pełna kopia pbuffer -> poziom 0. Tylko dla zwykłego bufora
 * RGBA8 Mesy o stałym rozmiarze. Po zapisie przez swrast lub udostępnieniu
 * wskaźnika do piksela nie zakładamy już zgodności obu obrazów.
 * Jak LRU tekstur, obsługuje jeden wątek rysujący. */
static struct gl_renderbuffer *mirror_rb;
static struct gl_texture_object *mirror_tex;

int hwtex_mirrored(struct gl_renderbuffer *rb, struct gl_texture_object *obj)
{
    return rb == mirror_rb && obj == mirror_tex;
}

void hwtex_changed(struct gl_renderbuffer *rb)
{
    if (rb == mirror_rb)
        mirror_tex = NULL;
}

static struct gl_renderbuffer rgba_ops;
#define TRACK_WRITE(name, coord) \
static void track_##name(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, \
                         coord x, coord y, const void *data, const GLubyte *mask) \
{ \
    hwtex_changed(rb); \
    rgba_ops.name(ctx, rb, n, x, y, data, mask); \
}
TRACK_WRITE(PutRow, GLint)
TRACK_WRITE(PutRowRGB, GLint)
TRACK_WRITE(PutMonoRow, GLint)
TRACK_WRITE(PutValues, const GLint *)
TRACK_WRITE(PutMonoValues, const GLint *)
#undef TRACK_WRITE

static void *track_pointer(GLcontext *ctx, struct gl_renderbuffer *rb, GLint x, GLint y)
{
    hwtex_changed(rb);
    return rgba_ops.GetPointer(ctx, rb, x, y);
}

static void track_delete(struct gl_renderbuffer *rb)
{
    if (rb == mirror_rb) {
        mirror_rb = NULL;
        mirror_tex = NULL;
    }
    rgba_ops.Delete(rb);
}

void hwtex_track_pb(struct gl_renderbuffer *rb)
{
    if (!rb || rb->Format != MESA_FORMAT_RGBA8888 || rb->GetPointer == track_pointer)
        return;
    if (!rgba_ops.Delete) {
        rgba_ops.PutRow = rb->PutRow;
        rgba_ops.PutRowRGB = rb->PutRowRGB;
        rgba_ops.PutMonoRow = rb->PutMonoRow;
        rgba_ops.PutValues = rb->PutValues;
        rgba_ops.PutMonoValues = rb->PutMonoValues;
        rgba_ops.GetPointer = rb->GetPointer;
        rgba_ops.Delete = rb->Delete;
    }
    rb->PutRow = track_PutRow;
    rb->PutRowRGB = track_PutRowRGB;
    rb->PutMonoRow = track_PutMonoRow;
    rb->PutValues = track_PutValues;
    rb->PutMonoValues = track_PutMonoValues;
    rb->GetPointer = track_pointer;
    rb->Delete = track_delete;
}

static void tex_delete(GLcontext *ctx, struct gl_texture_object *obj)
{
    if (obj == mirror_tex)
        mirror_tex = NULL;
    tex_unload(T_(obj));
    free(T_(obj)->ab);
    _mesa_delete_texture_object(ctx, obj);
}

static inline void mark(struct gl_texture_object *obj, GLint level)
{
    if (obj == mirror_tex)
        mirror_tex = NULL;
    if (obj && level >= 0 && level < 32) {
        T_(obj)->dirty |= 1u << level;
        T_(obj)->part &= ~(1u << level);
    }
}

/* Zmiana prostokąta (glTexSubImage2D): przy następnym ładowaniu tylko suma prostokątów,
 * chyba że poziom jest już do załadowania w całości. */
static inline void mark_rect(struct gl_texture_object *obj, GLint level, GLint x, GLint y,
                             GLsizei w, GLsizei h)
{
    struct ttex *t = T_(obj);
    DWORD bit;
    GLushort *r;

    if (!obj || level < 0 || level >= 32 || w <= 0 || h <= 0 || x < 0 || y < 0
        || x + w > 0xFFFF || y + h > 0xFFFF) {
        mark(obj, level);
        return;
    }
    if (obj == mirror_tex)
        mirror_tex = NULL;
    bit = 1u << level;
    r = t->rect[level];
    if (!(t->dirty & bit)) {
        t->dirty |= bit;
        t->part |= bit;
        r[0] = (GLushort)x; r[1] = (GLushort)y; r[2] = (GLushort)(x + w); r[3] = (GLushort)(y + h);
    } else if (t->part & bit) {
        r[0] = MIN2(r[0], (GLushort)x); r[1] = MIN2(r[1], (GLushort)y);
        r[2] = MAX2(r[2], (GLushort)(x + w)); r[3] = MAX2(r[3], (GLushort)(y + h));
    }
}

/* Mesa już przycięła oba prostokąty. RAM pbuffer ma bajty RGBA,
 * tekstura ARGB8888 ma BGRA. Pomijamy tymczasowy obraz i konwersję przez float. */
static void pb_copy(GLcontext *ctx, GLenum target, GLint level, GLint xo, GLint yo,
                    GLint x, GLint y, GLsizei w, GLsizei h)
{
    struct gl_renderbuffer *rb = ctx->ReadBuffer->_ColorReadBuffer;
    struct gl_texture_object *obj = _mesa_get_current_tex_object(ctx, target);
    struct gl_texture_image *img = _mesa_select_tex_image(ctx, obj, target, level);
    int i, j;
    int changed = 0;
    int full;
    if (target != GL_TEXTURE_2D || ctx->ReadBuffer->Name || !rb || !rb->Data ||
        rb->Format != MESA_FORMAT_RGBA8888 || !img->Data || img->TexFormat != MESA_FORMAT_ARGB8888 ||
        img->_BaseFormat != GL_RGBA || ctx->_ImageTransferState) {
        _mesa_meta_CopyTexSubImage2D(ctx, target, level, xo, yo, x, y, w, h);
        return;
    }
    full = rb->GetPointer == track_pointer && !level && !xo && !yo && !x && !y &&
           w == (int)rb->Width && h == (int)rb->Height;
    if (full && hwtex_mirrored(rb, obj))
        return;
    for (i = 0; i < h; i++) {
        const DWORD *src = (DWORD *)rb->Data + (y+i)*rb->Width+x;
        DWORD *dst = (DWORD *)img->Data + (yo+i)*img->RowStride+xo;
        for (j = 0; j < w; j++) {
            DWORD p = src[j];
            DWORD q = (p & 0xff00ff00u) | ((p & 255) << 16) | ((p >> 16) & 255);
            if (dst[j] != q) {
                dst[j] = q;
                changed = 1;
            }
        }
    }
    if (changed)
        mark(obj, level);
    if (full) {
        mirror_tex = obj;
        mirror_rb = rb;
    }
}

static void tex_image2d(GLcontext *ctx, GLenum target, GLint level, GLint ifmt, GLint w, GLint h,
                        GLint border, GLenum format, GLenum type, const GLvoid *pixels,
                        const struct gl_pixelstore_attrib *packing,
                        struct gl_texture_object *obj, struct gl_texture_image *img)
{
    _mesa_store_teximage2d(ctx, target, level, ifmt, w, h, border, format, type, pixels, packing,
                           obj, img);
    mark(obj, level);
}

static void tex_subimage2d(GLcontext *ctx, GLenum target, GLint level, GLint x, GLint y,
                           GLsizei w, GLsizei h, GLenum format, GLenum type, const GLvoid *pixels,
                           const struct gl_pixelstore_attrib *packing,
                           struct gl_texture_object *obj, struct gl_texture_image *img)
{
    _mesa_store_texsubimage2d(ctx, target, level, x, y, w, h, format, type, pixels, packing,
                              obj, img);
    mark_rect(obj, level, x + (GLint)img->Border, y + (GLint)img->Border, w, h);
}

/* Zmiana palety obiektu albo wspólnej (obj == NULL): tekstury z paletą do ponownego ładowania. */
static void tex_palette(GLcontext *ctx, struct gl_texture_object *obj)
{
    tx.pal_sets++;
    if (obj)
        T_(obj)->pal_hash = palette_hash(&obj->Palette);
    else
        tx.shared_hash = palette_hash(&ctx->Texture.Palette);
}

static void tex_gen_mipmap(GLcontext *ctx, GLenum target, struct gl_texture_object *obj)
{
    if (obj == mirror_tex)
        mirror_tex = NULL;
    _mesa_generate_mipmap(ctx, target, obj);
    T_(obj)->dirty = ~0u, T_(obj)->part = 0;
}

void hwtex_init_functions(struct dd_function_table *f)
{
    f->NewTextureObject = tex_new;
    f->DeleteTexture = tex_delete;
    f->ChooseTextureFormat = choose_format;
    f->CopyTexSubImage2D = pb_copy;
    f->TexImage2D = tex_image2d;
    f->TexSubImage2D = tex_subimage2d;
    f->GenerateMipmap = tex_gen_mipmap;
    f->UpdateTexturePalette = tex_palette;
}
