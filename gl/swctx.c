/*
 * tridgl.dll, etap G0: kontekst Mesy z rysowaniem programowym (swrast).
 *
 * Bufory koloru, Z i szablonu są w pamięci (renderbuffery programowe Mesy,
 * kolor zawsze RGBA 8888). SwapBuffers i glFlush przeliczają bufor do DIB-u
 * w formacie ekranu i kopiują go do okna przez GDI. To rozwiązanie przejściowe:
 * w G3 bufory staną się powierzchniami DirectDraw w pamięci karty.
 *
 * Etap G3 ([gl] vram=1, domyślnie): bufor rysowania (tylny przy podwójnym buforowaniu) i Z
 * są powierzchniami DirectDraw w pamięci karty (surf.c), SwapBuffers to Blt na ekran.
 * Przedni bufor przy podwójnym buforowaniu zostaje programowy (rysuje w nim mało kto).
 *
 * Tryb null (TRIDGL.INI: [gl] null=1): potok tnl liczy i buduje wierzchołki
 * w układzie zbliżonym do sprzętowego, ale trójkąty, Clear i kopia na ekran
 * nic nie robią. Służy do pomiaru kosztu samego rdzenia na wierzchołek.
 */
#include "tgl.h"

#include "main/glheader.h"
#include "main/context.h"
#include "main/framebuffer.h"
#include "main/renderbuffer.h"
#include "main/formats.h"
#include "main/extensions.h"
#include "main/imports.h"
#include "drivers/common/driverfuncs.h"
#include "drivers/common/meta.h"
#include "swrast/swrast.h"
#include "swrast_setup/swrast_setup.h"
#include "tnl/tnl.h"
#include "tnl/t_context.h"
#include "tnl/t_pipeline.h"
#include "tnl/t_vertex.h"
#include "vbo/vbo.h"
#include "surf.h"
#include "hwtri.h"
#include "hwtex.h"
#include "cpuprof.h"
#include "swrast_setup/ss_context.h"
#include "main/macros.h"
#include <math.h>

struct tgl_fb {
    struct gl_framebuffer *fb;
    HWND hwnd;
    struct tgl_pf pf;
    void *clipper;              /* obcinacz okna dla Blt na ekran (G3) */
    int vram;                   /* bufor rysowania i Z w pamięci karty (G3) */
    void *dib;                  /* piksele w formacie ekranu, od dołu */
    size_t dib_bytes;
    struct {
        BITMAPINFOHEADER h;
        DWORD masks[3];
    } bmi;
    struct tgl_fb *next;
};

struct tgl_ctx {
    GLcontext gl;
    struct tgl_pf pf;
    HDC hdc;                    /* DC z ostatniego DrvSetContext */
    struct tgl_fb *draw;
    int null_attrs;             /* tryb null: układ wierzchołka zainstalowany */
    char *ext;                  /* nasz GL_EXTENSIONS, budowany przy pierwszym pytaniu */
    void (*start)(GLcontext *);
    tnl_quad_func quad;
    DWORD fast, slow;
    DWORD restored;
    int hw_open;                /* tgl_hw_open udane albo nie: do zamknięcia przy zniszczeniu */
    int hw;                     /* układ dostępny przez HAL */
    struct hwtri *hwt;          /* trójkąty przez układ (G4) */
};

/*
 * Rozszerzenia zgłaszane aplikacjom, w tej kolejności, tylko włączone w Mesie.
 * Napis musi być krótki: Quake 3 1.11 kopiuje GL_EXTENSIONS do bufora 1024 znaków
 * i szuka w kopii, więc przy pełnej liście Mesy (ok. 3250 znaków, alfabetycznie)
 * nie widział GL_EXT_compiled_vertex_array ani GL_EXT_texture_env_add. Zestaw jak
 * w kartach klasy TNT2: to, co ma sens w sprzęcie, najważniejsze na początku.
 */
static const char *const g_ext_order[] = {
    "GL_ARB_multitexture",
    "GL_SGIS_multitexture",     /* nasze wrappery w icd.c, gdy jest ARB */
    "GL_EXT_compiled_vertex_array",
    "GL_EXT_texture_env_add",
    "GL_ARB_texture_env_add",
    "GL_EXT_texture_edge_clamp",
    "GL_SGIS_texture_edge_clamp",
    "GL_EXT_bgra",
    "GL_EXT_packed_pixels",
    "GL_EXT_texture_object",
    "GL_EXT_draw_range_elements",
    "GL_EXT_multi_draw_arrays",
    "GL_EXT_texture_env_combine",
    "GL_ARB_texture_env_combine",
    "GL_EXT_texture_lod_bias",
    "GL_EXT_secondary_color",
    "GL_EXT_separate_specular_color",
    "GL_EXT_fog_coord",
    "GL_EXT_stencil_wrap",
    "GL_EXT_blend_color",
    "GL_EXT_blend_minmax",
    "GL_EXT_blend_subtract",
    "GL_EXT_point_parameters",
    "GL_EXT_rescale_normal",
    "GL_EXT_shared_texture_palette",
    "GL_EXT_paletted_texture",
    "GL_ARB_transpose_matrix",
    "GL_ARB_texture_border_clamp",
    "GL_ARB_texture_mirrored_repeat",
    "GL_ARB_texture_compression",
    "GL_SGIS_generate_mipmap",
    "GL_NV_blend_square",
};

/* Wyłączone całkiem: GLSL (kompilator usunięty, glsl_stub.c). Bez nich Mesa
 * zgłasza wersję 1.5 zamiast 2.1. */
static const char *const g_ext_off[] = {
    "GL_ARB_shader_objects",
    "GL_ARB_vertex_shader",
    "GL_ARB_fragment_shader",
    "GL_ARB_shading_language_100",
    "GL_ARB_shading_language_120",
};

/* Rozszerzenie włączone: w Mesie albo nasze (wrappery w icd.c). */
static int ext_on(struct tgl_ctx *c, const char *name)
{
    /* Quake 2 3.14 z SGIS: 42,4 fps wobec 51,3 przez dwa przejścia (mapa świateł przy każdej
     * powierzchni, koszt przeliczenia stanu), więc domyślnie nie zgłaszamy (sgis=1 włącza). */
    if (!strcmp(name, "GL_SGIS_multitexture")) {
        if (!tgl_cfg.sgis)
            return 0;
        name = "GL_ARB_multitexture";
    }
    return _mesa_extension_is_enabled(&c->gl, name);
}

static const char *build_ext_string(struct tgl_ctx *c)
{
    size_t len = 1, i;
    char *s;

    for (i = 0; i < sizeof(g_ext_order) / sizeof(g_ext_order[0]); i++)
        if (ext_on(c, g_ext_order[i]))
            len += strlen(g_ext_order[i]) + 1;
    s = malloc(len);
    if (!s)
        return "";
    s[0] = 0;
    for (i = 0; i < sizeof(g_ext_order) / sizeof(g_ext_order[0]); i++)
        if (ext_on(c, g_ext_order[i])) {
            strcat(s, g_ext_order[i]);
            strcat(s, " ");
        }
    tgl_log("GL_EXTENSIONS: %u znaków", (unsigned)strlen(s));
    c->ext = s;
    return s;
}

extern int _mesa_x86_cpu_features;     /* x86/common_x86.c */

static struct tgl_fb *g_fbs;
static CRITICAL_SECTION g_fb_cs;
static LONG g_fb_cs_init;

static void fb_lock(void)
{
    /* Pierwsze wywołanie zawsze z DrvSetContext, więc bez wyścigu w praktyce;
     * InterlockedExchange chroni przed podwójną inicjalizacją. */
    if (!InterlockedExchange(&g_fb_cs_init, 1))
        InitializeCriticalSection(&g_fb_cs);
    EnterCriticalSection(&g_fb_cs);
}

static void fb_unlock(void)
{
    LeaveCriticalSection(&g_fb_cs);
}

static struct tgl_ctx *tgl_of(const GLcontext *ctx)
{
    return (struct tgl_ctx *)ctx->DriverCtx;
}

/* Prostokąt 1:1 na programowym pbufferze. Po transformacji i obcinaniu
 * przez TNL, przed podziałem na trójkąty. Inne stany obsługuje swrast. */
static DWORD swap_rb(DWORD p)
{
    return (p & 0xff00ff00u) | ((p & 255) << 16) | ((p >> 16) & 255);
}

static int pb_rect(GLcontext *ctx, SWvertex **v)
{
    struct gl_framebuffer *fb = ctx->DrawBuffer;
    struct gl_renderbuffer *rb = fb->_ColorDrawBuffers[0];
    struct gl_texture_unit *u = &ctx->Texture.Unit[0];
    struct gl_texture_object *obj = u->_Current;
    struct gl_texture_image *img;
    int x[4], y[4], s[4], t[4], i, left, bottom, right, top, sx, sy, dx, dy;
    int alpha = ctx->Color.AlphaEnabled;
    if (fb->Name || !rb || !rb->Data || rb->Format != MESA_FORMAT_RGBA8888 ||
        ctx->RenderMode != GL_RENDER || ctx->Texture._EnabledUnits != 1 ||
        u->_ReallyEnabled != TEXTURE_2D_BIT || !obj || u->EnvMode != GL_MODULATE ||
        (obj->MinFilter != GL_NEAREST && obj->MinFilter != GL_LINEAR) ||
        (obj->MagFilter != GL_NEAREST && obj->MagFilter != GL_LINEAR) ||
        ctx->Fog.ColorSumEnabled || ctx->Query.CurrentOcclusionObject || ctx->Query.CondRenderQuery ||
        ctx->Color.BlendEnabled || ctx->Color._LogicOpEnabled || ctx->Scissor.Enabled ||
        ctx->Depth.Test || ctx->Stencil.Enabled || ctx->Fog.Enabled || ctx->Light.Enabled ||
        ctx->Polygon.CullFlag || ctx->Polygon.StippleFlag || ctx->Polygon.SmoothFlag ||
        ctx->Polygon.FrontMode != GL_FILL || ctx->Polygon.BackMode != GL_FILL ||
        !SWSETUP_CONTEXT(ctx)->intColors || ctx->FragmentProgram._Current ||
        (alpha && (ctx->Color.AlphaFunc != GL_GREATER || ctx->Color.AlphaRef != 0)))
        return 0;
    img = obj->Image[0][obj->BaseLevel];
    if (!img || !img->Data || img->Border || img->TexFormat != MESA_FORMAT_ARGB8888 ||
        img->_BaseFormat != GL_RGBA)
        return 0;
    for (i = 0; i < 4; i++) {
        const GLfloat *p = v[i]->attrib[FRAG_ATTRIB_WPOS];
        const GLfloat *uv = v[i]->attrib[FRAG_ATTRIB_TEX0];
        GLfloat a = uv[0] * img->Width, b = uv[1] * img->Height;
        if (!ctx->Color.ColorMask[0][i] || *(DWORD *)v[i]->color != 0xffffffffu ||
            p[3] != 1 || uv[3] != 1 || !(p[0] >= 0 && p[0] <= 32768 &&
            p[1] >= 0 && p[1] <= 32768 && a >= 0 && a <= img->Width &&
            b >= 0 && b <= img->Height))
            return 0;
        x[i] = (int)(p[0]+0.5f); y[i] = (int)(p[1]+0.5f);
        s[i] = (int)(a+0.5f); t[i] = (int)(b+0.5f);
        if (fabsf(p[0]-x[i]) > 0.001f || fabsf(p[1]-y[i]) > 0.001f ||
            fabsf(a-s[i]) > 0.001f || fabsf(b-t[i]) > 0.001f)
            return 0;
    }
    if (!((x[0]==x[1] && x[2]==x[3] && y[0]==y[3] && y[1]==y[2]) ||
          (y[0]==y[1] && y[2]==y[3] && x[0]==x[3] && x[1]==x[2])))
        return 0;
    left = MIN2(x[0],x[2]); right = MAX2(x[0],x[2]);
    bottom = MIN2(y[0],y[2]); top = MAX2(y[0],y[2]);
    dx = (s[2] > s[0]) == (x[2] > x[0]) ? 1 : -1;
    dy = (t[2] > t[0]) == (y[2] > y[0]) ? 1 : -1;
    for (i = 1; i < 4; i++)
        if (s[i]-s[0] != dx*(x[i]-x[0]) || t[i]-t[0] != dy*(y[i]-y[0]))
            return 0;
    right = MIN2(right, (int)rb->Width);
    top = MIN2(top, (int)rb->Height);
    if (left >= right || bottom >= top)
        return 1;
    sx = s[0] + dx*(left-x[0]) - (dx < 0);
    sy = t[0] + dy*(bottom-y[0]) - (dy < 0);
    /* Po pełnej kopii odtworzenie tych samych pikseli jest zbędne. */
    if (!obj->BaseLevel && dx == 1 && dy == 1 && sx == left && sy == bottom &&
        hwtex_mirrored(rb, obj)) {
        tgl_of(ctx)->restored++;
        return 1;
    }
    int changed = 0;
    for (i = bottom; i < top; i++, sy += dy) {
        const DWORD *src = (DWORD *)img->Data + sy*img->RowStride + sx;
        DWORD *dst = (DWORD *)rb->Data + i*rb->Width + left;
        int j;
        for (j = 0; j < right-left; j++) {
            DWORD p = src[j*dx];
            if (!alpha || (p >> 24)) {
                DWORD q = swap_rb(p);
                if (dst[j] != q) {
                    dst[j] = q;
                    changed = 1;
                }
            }
        }
    }
    if (changed)
        hwtex_changed(rb);
    return 1;
}

static void pb_quad(GLcontext *ctx, GLuint a, GLuint b, GLuint c, GLuint d)
{
    struct tgl_ctx *tc = tgl_of(ctx);
    SWvertex *vs = SWSETUP_CONTEXT(ctx)->verts;
    SWvertex *v[] = {vs+a,vs+b,vs+c,vs+d};
    if (pb_rect(ctx, v))
        tc->fast++;
    else {
        tc->slow++;
        tc->quad(ctx, a, b, c, d);
    }
}

static void pb_start(GLcontext *ctx)
{
    struct tgl_ctx *tc = tgl_of(ctx);
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    tc->start(ctx);
    if (tnl->Driver.Render.Quad != pb_quad) {
        tc->quad = tnl->Driver.Render.Quad;
        tnl->Driver.Render.Quad = pb_quad;
    }
}

static void client_size(HWND hwnd, GLuint *w, GLuint *h)
{
    RECT r;

    if (!hwnd || !GetClientRect(hwnd, &r))
        r.left = r.top = r.right = r.bottom = 0;
    *w = r.right > r.left ? (GLuint)(r.right - r.left) : 1;
    *h = r.bottom > r.top ? (GLuint)(r.bottom - r.top) : 1;
}

static GLvisual *make_visual(const struct tgl_pf *pf)
{
    int rgb = pf->color == 16 ? 5 : 8;
    int g = pf->color == 16 ? 6 : 8;

    return _mesa_create_visual(pf->db ? GL_TRUE : GL_FALSE, GL_FALSE,
                               rgb, g, rgb, pf->alpha,
                               pf->depth, pf->stencil,
                               0, 0, 0, 0, 1);
}

/* ------------------------------------------------- bufory okien */

static struct tgl_fb *fb_find(HWND hwnd)
{
    struct tgl_fb *f;

    if (!hwnd)
        return NULL;
    for (f = g_fbs; f; f = f->next)
        if (f->hwnd == hwnd)
            return f;
    return NULL;
}

/* Okno zniknęło: oddajemy bufory Mesy i DIB. Sam opis zostaje na liście (bez
 * okna), bo kontekst może go jeszcze wskazywać w c->draw; to kilkadziesiąt
 * bajtów na zniszczone okno. Uwaga: Windows może dać nowemu oknu ten sam
 * uchwyt; wtedy bufor dostanie stary format. Do poprawy w G3. */
static void fb_release(struct tgl_fb *f)
{
    f->hwnd = NULL;
    _mesa_reference_framebuffer(&f->fb, NULL);
    tgl_clipper_free(f->clipper);
    f->clipper = NULL;
    free(f->dib);
    f->dib = NULL;
    f->dib_bytes = 0;
}

/* G3: bufor rysowania i Z w pamięci karty. 0: nie wyszło, framebuffer bez zmian. */
static int fb_add_vram(GLcontext *ctx, struct gl_framebuffer *fb, const struct tgl_pf *pf)
{
    struct gl_renderbuffer *c = NULL, *z = NULL;
    int kind, zs = pf->depth > 16 || pf->stencil > 0;

    tgl_dd_acquire();
    kind = tgl_vrb_color_kind(pf->alpha);
    if (kind >= 0)
        c = tgl_vrb_new(ctx, (enum tgl_vrb_kind)kind);
    if (c && (pf->depth || pf->stencil))
        z = tgl_vrb_new(ctx, zs ? TGL_VRB_Z24S8 : TGL_VRB_Z16);
    tgl_dd_release();
    if (!c || ((pf->depth || pf->stencil) && !z)) {
        tgl_log("bufory w pamięci karty niedostępne (kolor %d, Z %d): bufory programowe",
                kind, z != NULL);
        if (c)
            c->Delete(c);
        if (z)
            z->Delete(z);
        return 0;
    }
    _mesa_add_renderbuffer(fb, pf->db ? BUFFER_BACK_LEFT : BUFFER_FRONT_LEFT, c);
    if (pf->db)
        _mesa_add_color_renderbuffers(ctx, fb, 8, pf->alpha ? 8 : 0,
                                      GL_TRUE, GL_FALSE, GL_FALSE, GL_FALSE);
    if (z) {
        if (pf->depth)
            _mesa_add_renderbuffer(fb, BUFFER_DEPTH, z);
        if (pf->stencil)
            _mesa_add_renderbuffer(fb, BUFFER_STENCIL, z);
    }
    return 1;
}

/* Powierzchnie utracone przy zmianie trybu ekranu albo przełączeniu na DOS: odtworzenie. */
static void fb_validate(struct tgl_fb *f)
{
    GLuint i;

    for (i = 0; i < BUFFER_COUNT; i++) {
        struct gl_renderbuffer *rb = f->fb->Attachment[i].Renderbuffer;
        if (tgl_vrb_is(rb))
            tgl_vrb_validate(rb);
    }
}

static struct tgl_fb *fb_get(HWND hwnd, const struct tgl_pf *pf, GLcontext *ctx)
{
    struct tgl_fb *f = fb_find(hwnd);
    GLvisual *vis;
    GLuint w, h;

    if (f && f->fb)
        return f;
    vis = make_visual(pf);
    if (!vis)
        return NULL;
    f = calloc(1, sizeof(*f));
    if (!f) {
        _mesa_destroy_visual(vis);
        return NULL;
    }
    f->hwnd = hwnd;
    f->pf = *pf;
    f->fb = _mesa_create_framebuffer(vis);
    _mesa_destroy_visual(vis);
    if (!f->fb) {
        free(f);
        return NULL;
    }
    f->vram = !pf->offscreen && tgl_cfg.vram && !tgl_cfg.null && fb_add_vram(ctx, f->fb, pf);
    if (!f->vram)
        _mesa_add_soft_renderbuffers(f->fb, GL_TRUE, pf->depth > 0, pf->stencil > 0,
                                     GL_FALSE, GL_FALSE, GL_FALSE);
    client_size(hwnd, &w, &h);
    _mesa_resize_framebuffer(ctx, f->fb, w, h);
    if (pf->offscreen)
        hwtex_track_pb(f->fb->Attachment[BUFFER_FRONT_LEFT].Renderbuffer);
    f->next = g_fbs;
    g_fbs = f;
    tgl_log("bufor okna %08lx: %ux%u", (DWORD)hwnd, w, h);
    return f;
}

void tgl_forget_window(HWND hwnd)
{
    struct tgl_fb *f;

    fb_lock();
    f = fb_find(hwnd);
    if (f)
        fb_release(f);      /* kontekst, który go rysuje, trzyma własną referencję */
    fb_unlock();
}

static void fb_check_size(GLcontext *ctx, struct tgl_fb *f)
{
    GLuint w, h;

    client_size(f->hwnd, &w, &h);
    if (w != f->fb->Width || h != f->fb->Height)
        _mesa_resize_framebuffer(ctx, f->fb, w, h);
}

/* Kopia bufora koloru do okna. buffer: BUFFER_FRONT_LEFT albo BUFFER_BACK_LEFT. */
static void present(GLcontext *ctx, struct tgl_fb *f, HDC hdc, int buffer)
{
    struct gl_renderbuffer *rb = f->fb->Attachment[buffer].Renderbuffer;
    GLuint w = f->fb->Width, h = f->fb->Height, x, y;
    int bpp = f->pf.color;
    size_t pitch = ((size_t)w * (bpp / 8) + 3) & ~(size_t)3;
    size_t need = pitch * h;
    int src_px;

    if (f->pf.offscreen || tgl_cfg.null || !rb || !hdc)
        return;
    if (tgl_vrb_is(rb)) {
        tgl_vrb_present(rb, f->hwnd, &f->clipper);
        return;
    }
    if (!rb->Data)
        return;
    src_px = rb->Format == MESA_FORMAT_RGB888 ? 3 : 4;
    if (need > f->dib_bytes) {
        free(f->dib);
        f->dib = malloc(need);
        f->dib_bytes = f->dib ? need : 0;
        if (!f->dib)
            return;
    }
    for (y = 0; y < h; y++) {
        const GLubyte *s = rb->GetPointer(ctx, rb, 0, y);
        GLubyte *d = (GLubyte *)f->dib + pitch * y;

        if (!s)
            return;
        if (bpp == 16) {
            WORD *d16 = (WORD *)d;
            for (x = 0; x < w; x++, s += src_px)
                d16[x] = (WORD)(((s[0] & 0xF8) << 8) | ((s[1] & 0xFC) << 3) | (s[2] >> 3));
        } else {
            for (x = 0; x < w; x++, s += src_px, d += 4) {
                d[0] = s[2];
                d[1] = s[1];
                d[2] = s[0];
                d[3] = 0;
            }
        }
    }
    ZeroMemory(&f->bmi, sizeof(f->bmi));
    f->bmi.h.biSize = sizeof(f->bmi.h);
    f->bmi.h.biWidth = w;
    f->bmi.h.biHeight = h;          /* dodatnia: wiersz 0 na dole, jak w GL */
    f->bmi.h.biPlanes = 1;
    f->bmi.h.biBitCount = (WORD)bpp;
    if (bpp == 16) {
        f->bmi.h.biCompression = BI_BITFIELDS;
        f->bmi.masks[0] = 0xF800;
        f->bmi.masks[1] = 0x07E0;
        f->bmi.masks[2] = 0x001F;
    } else {
        f->bmi.h.biCompression = BI_RGB;
    }
    SetDIBitsToDevice(hdc, 0, 0, w, h, 0, 0, 0, h, f->dib,
                      (BITMAPINFO *)&f->bmi, DIB_RGB_COLORS);
}

/* ------------------------------------------------ funkcje sterownika */

static const GLubyte *drv_get_string(GLcontext *ctx, GLenum name)
{
    struct tgl_ctx *c = tgl_of(ctx);

    switch (name) {
    case GL_EXTENSIONS:
        return (const GLubyte *)(c->ext ? c->ext : build_ext_string(c));
    case GL_VENDOR:
        return (const GLubyte *)"Seler Driver";
    case GL_RENDERER:
        return (const GLubyte *)(tgl_cfg.null ? "CyberBlade XP (tridgl null)"
                                 : c->draw && c->draw->vram ? "CyberBlade XP (tridgl)"
                                 : "CyberBlade XP (tridgl software)");
    default:
        return NULL;
    }
}

struct hwtri *tgl_ctx_hwtri(GLcontext *ctx)
{
    return tgl_of(ctx)->hwt;
}

static void drv_update_state(GLcontext *ctx, GLuint new_state)
{
    _swrast_InvalidateState(ctx, new_state);
    _swsetup_InvalidateState(ctx, new_state);
    _vbo_InvalidateState(ctx, new_state);
    _tnl_InvalidateState(ctx, new_state);
    if (tgl_of(ctx)->hwt)
        hwtri_update(ctx);
}

static void drv_clear(GLcontext *ctx, GLbitfield mask)
{
    unsigned long long t0 = tgl_tsc();

    if ((mask & BUFFER_BIT_BACK_LEFT) && !ctx->Scissor.Enabled)
        tgl_frame_cclear = 1;
    if (tgl_of(ctx)->hwt)
        mask = hwtri_clear(ctx, mask);
    if (mask)
        _swrast_Clear(ctx, mask);
    TP_ADD(TP_CLEAR, t0);
}

static void drv_get_buffer_size(GLframebuffer *fb, GLuint *w, GLuint *h)
{
    struct tgl_fb *f;

    fb_lock();
    for (f = g_fbs; f && f->fb != fb; f = f->next)
        ;
    if (f)
        client_size(f->hwnd, w, h);
    else
        *w = fb->Width, *h = fb->Height;
    fb_unlock();
}

static void drv_viewport(GLcontext *ctx, GLint x, GLint y, GLsizei w, GLsizei h)
{
    struct tgl_ctx *c = tgl_of(ctx);
    (void)x; (void)y; (void)w; (void)h;
    if (c->draw && c->draw->fb && ctx->DrawBuffer == c->draw->fb)
        fb_check_size(ctx, c->draw);
}

/* glFlush wołany wprost przez program, a nie przez Finish i SwapBuffers: tylko wtedy przy
 * lazyfinish lista idzie do wątku od razu (postęp bez następnego SwapBuffers). */
static int internal_flush;

static void drv_flush(GLcontext *ctx)
{
    struct tgl_ctx *c = tgl_of(ctx);

    if (c->hwt)
        hwtri_flush(ctx, !internal_flush);
    if (!c->draw || !c->draw->fb || ctx->DrawBuffer != c->draw->fb)
        return;
    if (!c->pf.db || ctx->DrawBuffer->_ColorDrawBufferIndexes[0] == BUFFER_FRONT_LEFT) {
        _swrast_flush(ctx);
        present(ctx, c->draw, c->hdc, BUFFER_FRONT_LEFT);
    }
}

static void drv_finish(GLcontext *ctx)
{
    internal_flush++;
    drv_flush(ctx);
    internal_flush--;
    if (tgl_of(ctx)->hwt)
        hwtri_finish(ctx);
}

static void drv_clear_null(GLcontext *ctx, GLbitfield mask)
{
    (void)ctx; (void)mask;
}

/* ----------------------------------------------- tryb null (pomiar) */

static void null_start(GLcontext *ctx)
{
    struct tgl_ctx *c = tgl_of(ctx);

    if (!c->null_attrs) {
        /* Wierzchołek jak TL w D3D z dwiema teksturami: xyzw, kolor BGRA, 2x uv. */
        static const struct tnl_attr_map map[] = {
            { _TNL_ATTRIB_POS,    EMIT_4F_VIEWPORT, 0 },
            { _TNL_ATTRIB_COLOR0, EMIT_4UB_4F_BGRA, 0 },
            { _TNL_ATTRIB_TEX0,   EMIT_2F,          0 },
            { _TNL_ATTRIB_TEX1,   EMIT_2F,          0 },
        };
        _tnl_need_projected_coords(ctx, GL_TRUE);
        _tnl_install_attrs(ctx, map, 4, ctx->Viewport._WindowMap.m, 0);
        c->null_attrs = 1;
    }
}

static void null_finish(GLcontext *ctx) { (void)ctx; }
static void null_prim(GLcontext *ctx, GLenum p) { (void)ctx; (void)p; }
static void null_reset_stipple(GLcontext *ctx) { (void)ctx; }
static void null_points(GLcontext *ctx, GLuint a, GLuint b) { (void)ctx; (void)a; (void)b; }
static void null_line(GLcontext *ctx, GLuint a, GLuint b) { (void)ctx; (void)a; (void)b; }
static void null_tri(GLcontext *ctx, GLuint a, GLuint b, GLuint d)
{ (void)ctx; (void)a; (void)b; (void)d; }
static void null_quad(GLcontext *ctx, GLuint a, GLuint b, GLuint d, GLuint e)
{ (void)ctx; (void)a; (void)b; (void)d; (void)e; }
static void null_poly(GLcontext *ctx, const GLuint *e, GLuint n) { (void)ctx; (void)e; (void)n; }

static void null_install(GLcontext *ctx)
{
    TNLcontext *tnl = TNL_CONTEXT(ctx);

    tnl->Driver.Render.Start = null_start;
    tnl->Driver.Render.Finish = null_finish;
    tnl->Driver.Render.PrimitiveNotify = null_prim;
    tnl->Driver.Render.ResetLineStipple = null_reset_stipple;
    tnl->Driver.Render.BuildVertices = _tnl_build_vertices;
    tnl->Driver.Render.CopyPV = _tnl_copy_pv;
    tnl->Driver.Render.Interp = _tnl_interp;
    tnl->Driver.Render.ClippedPolygon = null_poly;
    tnl->Driver.Render.ClippedLine = null_line;
    tnl->Driver.Render.Points = null_points;
    tnl->Driver.Render.Line = null_line;
    tnl->Driver.Render.Triangle = null_tri;
    tnl->Driver.Render.Quad = null_quad;
    tnl->Driver.Render.PrimTabVerts = _tnl_render_tab_verts;
    tnl->Driver.Render.PrimTabElts = _tnl_render_tab_elts;
    tnl->Driver.Render.Multipass = NULL;
}

/* ------------------------------------------------------- kontekst */

struct tgl_ctx *tgl_ctx_create(HDC hdc, const struct tgl_pf *pf)
{
    struct dd_function_table f;
    struct tgl_ctx *c;
    GLcontext *ctx;
    GLvisual *vis;

    (void)hdc;
    c = calloc(1, sizeof(*c));
    if (!c)
        return NULL;
    c->pf = *pf;
    vis = make_visual(pf);
    if (!vis) {
        free(c);
        return NULL;
    }

    _mesa_init_driver_functions(&f);
    f.GetString = drv_get_string;
    f.UpdateState = drv_update_state;
    f.GetBufferSize = drv_get_buffer_size;
    f.Viewport = drv_viewport;
    f.Flush = drv_flush;
    f.Finish = drv_finish;
    f.Clear = tgl_cfg.null ? drv_clear_null : drv_clear;
    if (tgl_cfg.hw && tgl_cfg.vram && tgl_cfg.tri && tgl_cfg.tex && !tgl_cfg.null)
        hwtex_init_functions(&f);

    ctx = &c->gl;
    if (!_mesa_initialize_context(ctx, vis, NULL, &f, c)) {
        _mesa_destroy_visual(vis);
        free(c);
        return NULL;
    }
    _mesa_destroy_visual(vis);

    /* Bez 2.0/2.1: GLSL jest wyłączony (glsl_stub.c). */
    _mesa_enable_sw_extensions(ctx);
    _mesa_enable_1_3_extensions(ctx);
    _mesa_enable_1_4_extensions(ctx);
    _mesa_enable_1_5_extensions(ctx);
    _mesa_enable_extension(ctx, "GL_EXT_texture_env_add");
    _mesa_enable_extension(ctx, "GL_EXT_shared_texture_palette");
    {
        size_t i;
        for (i = 0; i < sizeof(g_ext_off) / sizeof(g_ext_off[0]); i++)
            _mesa_disable_extension(ctx, g_ext_off[i]);
    }
    /* Granice sprzętu (docs/03: tekstury do 2048x2048); dwie jednostki tekstur
     * jak w TNT2 i Quake 3, trzecia jednostka układu do decyzji w G1. */
    ctx->Const.MaxTextureLevels = 12;
    ctx->Const.MaxTextureUnits = 2;
    ctx->Const.MaxTextureImageUnits = 2;
    ctx->Const.MaxTextureCoordUnits = 2;
    _mesa_meta_init(ctx);

    if (!_swrast_CreateContext(ctx) || !_vbo_CreateContext(ctx) ||
        !_tnl_CreateContext(ctx) || !_swsetup_CreateContext(ctx)) {
        tgl_log("tgl_ctx_create: brak pamięci na moduły Mesy");
        _mesa_free_context_data(ctx);
        free(c);
        return NULL;
    }
    TNL_CONTEXT(ctx)->Driver.RunPipeline = hwtri_run_pipeline;
    if (tgl_cfg.cpuprof)
        cpuprof_context(ctx);
    /* Mgła zawsze na wierzchołek (współczynnik z tnl), także przy GL_NICEST i w swrast:
     * układ ma mgłę z wierzchołka, a obie ścieżki dają wtedy ten sam obraz. */
    _tnl_allow_pixel_fog(ctx, GL_FALSE);
    _swrast_allow_pixel_fog(ctx, GL_FALSE);
    /* bit 5 = SSE (po sprawdzeniu, że system zapisuje rejestry XMM), 3 = MMX */
    tgl_log("cechy CPU w Mesie: %08lx", (DWORD)_mesa_x86_cpu_features);
    if (tgl_cfg.null)
        null_install(ctx);
    else
        _swsetup_Wakeup(ctx);
    if (pf->offscreen && !tgl_cfg.null) {
        c->start = TNL_CONTEXT(ctx)->Driver.Render.Start;
        TNL_CONTEXT(ctx)->Driver.Render.Start = pb_start;
    }
    if (tgl_cfg.hw && !pf->offscreen) {
        c->hw_open = 1;
        c->hw = tgl_hw_open();
    }
    if (c->hw && tgl_cfg.vram && !tgl_cfg.null)
        c->hwt = hwtri_create(ctx);
    return c;
}

void tgl_ctx_destroy(struct tgl_ctx *c)
{
    GLcontext *ctx = &c->gl;
    GET_CURRENT_CONTEXT(cur);

    if (c->hwt)
        hwtri_finish(ctx);
    if (cur == ctx)
        _mesa_make_current(NULL, NULL, NULL);
    if (c->pf.offscreen)
        tgl_log("pbuffer: prostokąty %lu, w tym bez zmian %lu, swrast %lu",
                c->fast, c->restored, c->slow);
    hwtri_destroy(c->hwt);
    c->hwt = NULL;
    _swsetup_DestroyContext(ctx);
    _tnl_DestroyContext(ctx);
    _vbo_DestroyContext(ctx);
    _swrast_DestroyContext(ctx);
    _mesa_meta_free(ctx);
    _mesa_free_context_data(ctx);
    if (c->hw_open)
        tgl_hw_close();
    free(c->ext);
    free(c);
}

int tgl_ctx_make_current(struct tgl_ctx *c, HDC hdc)
{
    struct tgl_fb *f;
    HWND hwnd;
    int ok;

    if (!c) {
        _mesa_make_current(NULL, NULL, NULL);
        return 1;
    }
    hwnd = WindowFromDC(hdc);
    if (!hwnd)
        return 0;           /* rysowanie do bitmapy w pamięci: nieobsługiwane */
    fb_lock();
    f = fb_get(hwnd, &c->pf, &c->gl);
    if (f) {
        fb_check_size(&c->gl, f);
        fb_validate(f);
    }
    fb_unlock();
    if (!f)
        return 0;
    ok = _mesa_make_current(&c->gl, f->fb, f->fb);
    if (ok) {
        c->hdc = hdc;
        c->draw = f;
        if (c->hwt)
            hwtri_update(&c->gl);
    }
    return ok;
}

int tgl_ctx_share(struct tgl_ctx *from, struct tgl_ctx *to)
{
    if (!from || !to)
        return 0;
    return _mesa_share_state(&to->gl, &from->gl);
}

int tgl_ctx_copy(struct tgl_ctx *src, struct tgl_ctx *dst, UINT mask)
{
    if (!src || !dst)
        return 0;
    _mesa_copy_context(&src->gl, &dst->gl, mask);
    return 1;
}

static int swap(HDC hdc);

int tgl_swap(HDC hdc)
{
    unsigned long long t0 = tgl_tsc();
    int r;

    if (tgl_cfg.delayus > 0) {
        unsigned long long end = t0 + tgl_cyc_ms() * (unsigned long long)tgl_cfg.delayus / 1000;
        while (tgl_tsc() < end)
            ;
    }
    r = swap(hdc);

    TP_ADD(TP_SWAP, t0);
    tgl_prof_frame();
    tgl_list_handoff();
    return r;
}

static int swap(HDC hdc)
{
    GET_CURRENT_CONTEXT(ctx);
    HWND hwnd = WindowFromDC(hdc);
    struct tgl_fb *f;

    fb_lock();
    f = fb_find(hwnd);
    fb_unlock();
    if (!f || !f->fb)
        return 0;
    if (!f->pf.db)
        return 1;
    if (ctx && ctx->DrawBuffer == f->fb) {
        internal_flush++;
        _mesa_notifySwapBuffers(ctx);   /* opróżnia wierzchołki, swrast i listę układu */
        internal_flush--;
        _swrast_flush(ctx);
        if (tgl_cfg.zskip == 3 || tgl_cfg.zskip == 5)
            hwtri_zskip_check(ctx);
        if (tgl_cfg.grid && f->fb->Attachment[BUFFER_BACK_LEFT].Renderbuffer) {
            tgl_list_sync();
            tgl_vrb_grid(f->fb->Attachment[BUFFER_BACK_LEFT].Renderbuffer);
        }
        present(ctx, f, hdc, BUFFER_BACK_LEFT);
        fb_check_size(ctx, f);
        fb_validate(f);
        hwtex_frame();
        if (tgl_of(ctx)->hwt)
            hwtri_update(ctx);
    } else if (ctx) {
        present(ctx, f, hdc, BUFFER_BACK_LEFT);
    }
    return 1;
}
