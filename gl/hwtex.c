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
 * Jeden wątek rysujący naraz (jak w Quake 3); lista LRU nie ma blokady.
 *
 * Kod własny.
 */
#include "tgl.h"

#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/imports.h"
#include "main/formats.h"
#include "main/texformat.h"
#include "main/texobj.h"
#include "main/texstore.h"
#include "main/mipmap.h"
#include "main/macros.h"
#include "surf.h"
#include "hwtex.h"

struct ttex {
    struct gl_texture_object base;  /* musi być pierwsze */
    struct ttex *prev, *next;       /* lista LRU, głowa = ostatnio użyta */
    int listed;
    int tf;                         /* TGL_TF_* poziomów w karcie */
    DWORD code;
    int first, nlev;                /* poziomy first .. first + nlev - 1 w karcie */
    GLuint w[HWTEX_MAXLEV], h[HWTEX_MAXLEV];
    struct tgl_tsurf lev[HWTEX_MAXLEV];
    DWORD bytes;
    DWORD dirty;                    /* bity poziomów Mesy (numer bezwzględny) do załadowania */
    DWORD lost_gen;
    int used;                       /* trafiła do listy od ostatniego końca pracy układu */
    DWORD used_epoch;               /* numer listy, w której była ostatnio */
    DWORD frame;
    DWORD black;                    /* bity poziomów (od first) z czarnym brzegiem (RGB = 0) */
    struct corners corners;
};

static struct {
    struct ttex *head, *tail;
    DWORD frame;
    DWORD bytes, peak;
    DWORD loads, load_bytes, evicts, oom, fails;
    int logged;
} tx;

static inline struct ttex *T_(struct gl_texture_object *obj)
{
    return (struct ttex *)obj;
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

    if (t->nlev && maybe_busy(t))
        engine_sync();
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

static int tex_alloc(struct ttex *t, struct ttex *keep)
{
    int i, synced = 0;

    t->bytes = 0;
    for (i = 0; i < t->nlev; i++) {
        for (;;) {
            int r = tgl_tsurf_create(&t->lev[i], t->w[i], t->h[i], t->tf);
            if (r == 0)
                break;
            if (r == 1) {
                tx.oom++;
                if (evict_one(t, keep, &synced))
                    continue;
            }
            while (i-- > 0)
                tgl_tsurf_free(&t->lev[i]);
            t->nlev = 0;
            t->bytes = 0;
            return 0;
        }
        t->bytes += (DWORD)t->lev[i].pitch * t->h[i];
    }
    tx.bytes += t->bytes;
    if (tx.bytes > tx.peak)
        tx.peak = tx.bytes;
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

static void tex_load(struct ttex *t, int i)
{
    struct gl_texture_image *img = t->base.Image[0][t->first + i];
    GLuint bpp = _mesa_get_format_bytes(img->TexFormat);
    GLuint rowb = img->Width * bpp, srcs = img->RowStride * bpp, y;
    const GLubyte *src = img->Data;
    BYTE *dst = t->lev[i].mem;
    LONG pitch = t->lev[i].pitch;

    if (i == 0 && tgl_cfg.coverage == 2) {
        t->corners.side = 0;
        if (img->TexFormat == MESA_FORMAT_ARGB4444 && img->_BaseFormat == GL_RGBA
            && img->Width == img->Height && img->Width >= 8)
            corners_scan(&t->corners, img->Width, img->RowStride, (const GLushort *)src);
    }
    for (y = 0; y < img->Height; y++)
        memcpy(dst + y * pitch, src + y * srcs, rowb);
    if (tgl_cfg.sqclip && edges_black(img, bpp))
        t->black |= 1u << i;
    else
        t->black &= ~(1u << i);
    tx.loads++;
    tx.load_bytes += rowb * img->Height;
}

/* ------------------------------------------------------------- zewnętrzne */

int hwtex_validate(GLcontext *ctx, struct gl_texture_object *obj,
                   struct gl_texture_object *keep, struct hwtex_info *info)
{
    struct ttex *t = T_(obj);
    struct gl_texture_image *img;
    DWORD code, mask;
    int tf, first, n, i, synced = 0;
    (void)ctx;

    if (!tgl_cfg.tex || !obj || obj->Target != GL_TEXTURE_2D || !obj->_Complete)
        return 0;
    first = obj->BaseLevel;
    img = obj->Image[0][first];
    if (!img || img->Border || !img->Data || img->Width > 2048 || img->Height > 2048
        || (img->Width & (img->Width - 1)) || (img->Height & (img->Height - 1)))
        return 0;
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
                t->dirty = ~0u;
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
        t->dirty = ~0u;
    }
    t->lost_gen = tgl_surf_lost_gen;
    mask = (n >= 32 ? ~0u : (1u << n) - 1) << first;
    if (t->dirty & mask) {
        if (maybe_busy(t) && !synced) {
            engine_sync();
            synced = 1;
        }
        for (i = 0; i < n; i++)
            if (t->dirty & (1u << (first + i)))
            {
                unsigned long long t0 = tgl_tsc();
                tex_load(t, i);
                TP_ADD(TP_TEXLOAD, t0);
            }
        __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    }
    t->dirty = 0;
    t->frame = tx.frame;
    lru_front(t);

    info->code = t->code;
    info->nlev = n;
    for (i = 0; i < n; i++) {
        info->off[i] = t->lev[i].off;
        info->pitch[i] = (DWORD)t->lev[i].pitch;
        info->w[i] = t->w[i];
        info->h[i] = t->h[i];
    }
    for (info->lw = 0; (1u << info->lw) < t->w[0]; info->lw++)
        ;
    for (info->lh = 0; (1u << info->lh) < t->h[0]; info->lh++)
        ;
    return 1;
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
    tgl_log("hwtex: w karcie %lu KB (szczyt %lu KB), załadowań poziomów %lu (%lu KB), usunięć %lu,"
            " braków pamięci %lu, tekstur poza kartą %lu", tx.bytes >> 10, tx.peak >> 10, tx.loads,
            tx.load_bytes >> 10, tx.evicts, tx.oom, tx.fails);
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

static void tex_delete(GLcontext *ctx, struct gl_texture_object *obj)
{
    tex_unload(T_(obj));
    _mesa_delete_texture_object(ctx, obj);
}

static inline void mark(struct gl_texture_object *obj, GLint level)
{
    if (obj && level >= 0 && level < 32)
        T_(obj)->dirty |= 1u << level;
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
    mark(obj, level);
}

static void tex_gen_mipmap(GLcontext *ctx, GLenum target, struct gl_texture_object *obj)
{
    _mesa_generate_mipmap(ctx, target, obj);
    T_(obj)->dirty = ~0u;
}

void hwtex_init_functions(struct dd_function_table *f)
{
    f->NewTextureObject = tex_new;
    f->DeleteTexture = tex_delete;
    f->ChooseTextureFormat = choose_format;
    f->TexImage2D = tex_image2d;
    f->TexSubImage2D = tex_subimage2d;
    f->GenerateMipmap = tex_gen_mipmap;
}
