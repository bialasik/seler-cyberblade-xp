/*
 * tridgl.dll, etap G4 (docs/07-opengl.md): trójkąty rysowane przez układ.
 *
 * Potok tnl Mesy liczy wierzchołki od razu w układzie sprzętowym (t_vertex): x, y w pikselach
 * celu (y od góry, środek piksela w liczbach całkowitych jak w D3D), z w [0, 1], 1/w, kolor
 * ARGB. Funkcje rysowania tnl kopiują trójkąty do listy komend (hw.c): słowo komendy i trzy
 * wierzchołki. Stan (cel, bufor Z, włączniki) idzie pakietami zapisu rejestrów, kodowanie
 * z przemiatania G1 (docs/08). Każda lista zaczyna się pełnym stanem, potem tylko zmiany.
 *
 * G4b: dwie jednostki tekstur (hwtex.c: tekstury w pamięci karty), tryby glTexEnv REPLACE,
 * MODULATE, DECAL i ADD, mieszanie i test alfa. Blok rejestrów tekstur idzie w całości
 * w kolejności oryginału, gdy się zmieni.
 *
 * Czego układ jeszcze nie robi (mgła, szablon, logika, maska koloru, GL_BLEND i COMBINE,
 * tekstury rzutowe, tryby wypełnienia, wygładzanie, wzorki, oświetlenie dwustronne, nożyczki
 * mniejsze od bufora), rysuje swrast do tych samych buforów w pamięci karty: cały stan
 * przełącza się wtedy na swrast_setup. Linie i punkty przy stanie sprzętowym rysuje swrast
 * od razu (po opróżnieniu listy). Przed każdym dostępem swrast do buforów (SpanRenderStart)
 * lista idzie do układu, a CPU czeka na koniec pracy układu.
 *
 * Kulling i przesunięcie Z (glPolygonOffset) liczy CPU przy kopiowaniu trójkąta, cieniowanie
 * płaskie to kolor ostatniego wierzchołka wpisany we wszystkie trzy (komenda zawsze Gouraud).
 * Clear koloru i Z16 to wypełnienia przez Blt naszego HAL-a.
 *
 * Kod własny.
 */
#include "tgl.h"

#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/macros.h"
#include "main/formats.h"
#include "main/imports.h"
#include "swrast/swrast.h"
#include "swrast_setup/swrast_setup.h"
#include "tnl/tnl.h"
#include "tnl/t_context.h"
#include "tnl/t_vertex.h"
#include "tnl/t_pipeline.h"
#include "surf.h"
#include "hwtex.h"
#include "hwtri.h"

#define REG(r)      (0x7F88000Fu | (((DWORD)(r) - 0x2000u) / 4u) << 4)
#define FMT_BASE    0xFFC30000u             /* słowo formatu: 0xFF80_0000 + stałe bity 22, 17, 16 */
#define FMT_Z       0x8000u
#define FMT_RHW     0x4000u
#define FMT_COLOR   0x2000u
#define FMT_TEX0    0x0C00u
#define FMT_TEX1    0x0300u
#define FMT_TRIS    0x0020u
#define CMD_TRI     0xFFE88081u             /* trzy nowe wierzchołki, Gouraud (docs/08) */
#define CMD_TEX1    0x00000010u             /* druga jednostka tekstur */
/* Bity 9-15 komendy: które gniazda wierzchołków układu wymienić (docs/08). Układ trzyma trzy
 * ostatnie wierzchołki S0, S1, S2 i rysuje trójkąt (S0, S1, S2) po wymianie:
 *   0x8000  trzy nowe (S0, S1, S2 z listy)
 *   0x7000  S0 = S2, S2 = nowy      -> (S2, S1, nowy): pasek
 *   0x3800  S1 = S2, S2 = nowy      -> (S0, S2, nowy): wachlarz, czworokąt 0-1-2, 0-2-3
 *   0x4600  S0 = S1, S1 = nowy      -> (S1, nowy, S2): drugi trójkąt czworokąta tnl */
#define CMD_SLOTS   0x0000FE00u
#define CMD_STRIP   0x00007000u
#define CMD_FAN     0x00003800u
#define CMD_QUAD2   0x00004600u

/* Rejestry stanu w kolejności wysyłania (jak oryginał: 0x2C2C przed buforem Z). */
enum { S2C00, S2C04, S2C2C, S2C24, S2C28, S2C30, S2C34, S2C38, S2C3C, S2C50, S2C54, S2C80,
       S2C84, S2C94, NSTATE };
static const WORD st_reg[NSTATE] = {
    0x2C00, 0x2C04, 0x2C2C, 0x2C24, 0x2C28, 0x2C30, 0x2C34, 0x2C38, 0x2C3C, 0x2C50, 0x2C54,
    0x2C80, 0x2C84, 0x2C94,
};

#define NSLOT       10                      /* gniazda poziomów tekstur (pewne 0-9, docs/08) */
#define TB_MAX      96                      /* zapisów w bloku tekstur */

#define EN_BASE     0x028401C0u             /* 0x2C04: bity 6, 7, 8 (perspektywa), 18, 23, 25 */
#define EN_DITHER   0x00000001u
#define EN_BLEND    0x00000002u
#define EN_TEX1     0x00000200u
#define EN_TEX0     0x00000400u
#define EN_ATEST    0x00008000u
#define EN_ZWRITE   0x00080000u
#define EN_ZTEST    0x00100000u

/* Operacje kombinerów (docs/08): kolor 16 bitów, alfa 12 bitów */
#define C_SEL1      0x0400u
#define C_SEL2      0x0C00u
#define C_MOD       0x0010u
#define C_ADD       0x0504u
#define C_BTA       0x0CA8u                 /* BLENDTEXTUREALPHA */
#define A_SEL1      0x400u
#define A_SEL2      0x800u
#define A_MOD       0x008u
#define A_ADD       0x804u

/* Powody rysowania przez swrast */
#define F_OFF       0x00001u                /* [gl] tri=0 */
#define F_HW        0x00002u                /* brak list albo układu */
#define F_BUF       0x00004u                /* bufory nie w pamięci karty, nie 565, FBO */
#define F_MODE      0x00008u                /* selekcja, sprzężenie zwrotne */
#define F_TEX       0x00010u
#define F_FOG       0x00020u
#define F_STENCIL   0x00040u
#define F_ALPHA     0x00080u
#define F_BLEND     0x00100u
#define F_LOGIC     0x00200u
#define F_MASK      0x00400u
#define F_POLY      0x00800u                /* wzorek, wygładzanie, tryb inny niż wypełnienie */
#define F_TWOSIDE   0x01000u
#define F_SCISSOR   0x02000u
#define F_SPEC      0x04000u
#define F_PROG      0x08000u
#define F_BUFMASK   (F_OFF | F_HW | F_BUF)

struct hwtri {
    GLcontext *ctx;
    GLuint reasons;
    int hw_funcs;                   /* zainstalowane nasze funkcje rysowania */
    int dirty;                      /* stan mógł się zmienić od ostatniego wysłania */
    int sw_prims;                   /* swrast w trakcie linii albo punktów */
    GLfloat vp[16];                 /* przekształcenie okna dla t_vertex */
    DWORD regs[NSTATE];
    DWORD sent[NSTATE];             /* wartości w bieżącej liście */
    DWORD fmt, sent_fmt;
    DWORD cmd;                      /* słowo komendy trójkąta */
    int units;                      /* 0, 1 albo 2 jednostki tekstur */
    int vw;                         /* słów na wierzchołek */
    struct gl_texture_object *tobj[2];
    DWORD tb[TB_MAX][2];            /* blok rejestrów tekstur (rejestr, wartość) */
    int ntb;
    DWORD sent_tb[TB_MAX][2];
    int sent_ntb;
    GLuint W, H;
    GLfloat mrd;                    /* najmniejsza różnica Z w jednostkach [0, 1] */
    struct gl_renderbuffer *crb, *zrb;
    DWORD zfmt;
    const struct corners *corners;
    int logs;
    DWORD tris, culled, swprims, switches, clears, swclears, texblocks, reused;
    /* Gniazda wierzchołków układu po ostatnim trójkącie (indeksy w VB), ważne tylko, gdy
     * zaraz za nim w tej samej liście nic innego nie zapisano (sv_p, sv_serial). */
    GLuint sv[3];
    DWORD *sv_p, sv_serial;
    GLuint sv_limit;                /* indeksy >= VB->Count to wierzchołki z obcinania */
    int sqclip;                     /* stan pozwala obciąć trójkąt do kwadratu tekstury */
    DWORD sq_clipped, sq_dropped, sq_extra;
    DWORD aop0;                     /* operacja alfa jednostki 0 */
    int acut;                       /* alphacut: trójkąty z alfą wierzchołków <= progu pomijane */
    DWORD ac_dropped;
};

static inline struct hwtri *H_(GLcontext *ctx)
{
    return tgl_ctx_hwtri(ctx);
}

/* ------------------------------------------------------------- stan */

static void eval_buffers(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    struct gl_framebuffer *fb = ctx->DrawBuffer;
    struct gl_renderbuffer *c, *z;
    DWORD coff, cpitch, zoff = 0, zpitch = 0;

    h->crb = h->zrb = NULL;
    if (!fb || fb->Name != 0 || fb->_NumColorDrawBuffers != 1)
        return;
    c = fb->_ColorDrawBuffers[0];
    z = fb->Attachment[BUFFER_DEPTH].Renderbuffer;
    if (!c || c->Format != MESA_FORMAT_RGB565 || !tgl_vrb_hw(c, &coff, &cpitch)
        || c->Width != fb->Width || c->Height != fb->Height)
        return;
    if (z) {
        if (!tgl_vrb_hw(z, &zoff, &zpitch) || z->Width != fb->Width || z->Height != fb->Height)
            return;
        if (z->Format == MESA_FORMAT_Z16)
            h->zfmt = 0;
        else if (z->Format == MESA_FORMAT_Z24_S8)
            h->zfmt = 3;
        else
            return;
    }
    h->crb = c;
    h->zrb = z;
    h->W = fb->Width;
    h->H = fb->Height;
    h->mrd = fb->_DepthMaxF > 0 ? 1.0f / fb->_DepthMaxF : 0;
    h->regs[S2C50] = coff;
    h->regs[S2C54] = (cpitch & 0xFFFF) | 0x0C110000u;
    h->regs[S2C80] = 0x8000u | (h->H & 0x7FFF);
    h->regs[S2C84] = 0x20000000u | (h->W & 0xFFFF);
    if (z) {
        h->regs[S2C24] = zoff;
        h->regs[S2C28] = (zpitch & 0x1FFF) | 0x2000u | h->zfmt << 16;
    }
}

static GLuint eval_reasons(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    struct gl_framebuffer *fb = ctx->DrawBuffer;
    GLuint r = 0;

    if (!tgl_cfg.tri)
        r |= F_OFF;
    if (!tgl_list.ok)
        r |= F_HW;
    if (!h->crb)
        r |= F_BUF;
    if (ctx->RenderMode != GL_RENDER)
        r |= F_MODE;
    if (ctx->Fog.Enabled)
        r |= F_FOG;
    if (ctx->Stencil._Enabled)
        r |= F_STENCIL;
    if (ctx->Color._LogicOpEnabled)
        r |= F_LOGIC;
    if (!ctx->Color.ColorMask[0][0] || !ctx->Color.ColorMask[0][1] || !ctx->Color.ColorMask[0][2])
        r |= F_MASK;
    if (ctx->Polygon.StippleFlag || ctx->Polygon.SmoothFlag || ctx->Polygon.FrontMode != GL_FILL
        || ctx->Polygon.BackMode != GL_FILL)
        r |= F_POLY;
    if (ctx->Light.Enabled && ctx->Light.Model.TwoSide)
        r |= F_TWOSIDE;
    /* Nożyczki: trójkąty, linie i punkty 1 px tnl obcina do okienka widoku, więc nożyczki
     * obejmujące okienko (w granicach bufora) nic nie zmieniają (Quake 3: widoki w HUD-zie). */
    if (ctx->Scissor.Enabled && fb) {
        const struct gl_viewport_attrib *v = &ctx->Viewport;
        GLint x0 = MAX2(v->X, 0), y0 = MAX2(v->Y, 0);
        GLint x1 = MIN2(v->X + v->Width, (GLint)fb->Width);
        GLint y1 = MIN2(v->Y + v->Height, (GLint)fb->Height);
        if (ctx->Scissor.X > x0 || ctx->Scissor.Y > y0
            || ctx->Scissor.X + ctx->Scissor.Width < x1
            || ctx->Scissor.Y + ctx->Scissor.Height < y1
            || ctx->Point.Size > 1.0f || ctx->Line.Width > 1.0f)
            r |= F_SCISSOR;
    }
    if (ctx->_TriangleCaps & DD_SEPARATE_SPECULAR)
        r |= F_SPEC;
    if (ctx->FragmentProgram._Enabled || ctx->ATIFragmentShader._Enabled || ctx->Depth.BoundsTest)
        r |= F_PROG;
    return r;
}

/* Współczynnik mieszania dla celu 565 (alfa celu = 1); -1: brak odpowiednika. */
static int blend_factor(GLenum f, int src)
{
    switch (f) {
    case GL_ZERO:                   return 0x0000;
    case GL_ONE:                    return 0x4100;
    case GL_SRC_COLOR:              return 0x0420;
    case GL_ONE_MINUS_SRC_COLOR:    return 0x4520;
    case GL_SRC_ALPHA:              return 0x0820;
    case GL_ONE_MINUS_SRC_ALPHA:    return 0x4920;
    case GL_DST_COLOR:              return 0x1040;
    case GL_ONE_MINUS_DST_COLOR:    return 0x5140;
    case GL_DST_ALPHA:              return 0x4100;
    case GL_ONE_MINUS_DST_ALPHA:    return 0x0000;
    case GL_SRC_ALPHA_SATURATE:     return src ? 0x0100 : -1;
    default:                        return -1;
    }
}

static GLuint eval_blend(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;

    if (!(ctx->Color.BlendEnabled & 1))
        return 0;
    if (ctx->Color.BlendEquationRGB != GL_FUNC_ADD
        || blend_factor(ctx->Color.BlendSrcRGB, 1) < 0
        || blend_factor(ctx->Color.BlendDstRGB, 0) < 0)
        return F_BLEND;
    return 0;
}

/* glTexEnv na operacje kombinera według formatu bazowego (tabela GL 1.3). 0: brak. */
static int env_ops(GLenum mode, GLenum base, DWORD *cop, DWORD *aop)
{
    switch (mode) {
    case GL_REPLACE:
        if (base == GL_ALPHA)
            *cop = C_SEL2, *aop = A_SEL1;
        else if (base == GL_LUMINANCE || base == GL_RGB)
            *cop = C_SEL1, *aop = A_SEL2;
        else
            *cop = C_SEL1, *aop = A_SEL1;
        return 1;
    case GL_MODULATE:
        if (base == GL_ALPHA)
            *cop = C_SEL2, *aop = A_MOD;
        else if (base == GL_LUMINANCE || base == GL_RGB)
            *cop = C_MOD, *aop = A_SEL2;
        else
            *cop = C_MOD, *aop = A_MOD;
        return 1;
    case GL_DECAL:
        if (base == GL_RGB)
            *cop = C_SEL1, *aop = A_SEL2;
        else if (base == GL_RGBA)
            *cop = C_BTA, *aop = A_SEL2;
        else
            *cop = C_SEL2, *aop = A_SEL2;
        return 1;
    case GL_ADD:
        if (base == GL_ALPHA)
            *cop = C_SEL2, *aop = A_MOD;
        else if (base == GL_LUMINANCE || base == GL_RGB)
            *cop = C_ADD, *aop = A_SEL2;
        else if (base == GL_INTENSITY)
            *cop = C_ADD, *aop = A_ADD;
        else
            *cop = C_ADD, *aop = A_MOD;
        return 1;
    default:
        return 0;
    }
}

static DWORD wrap_code(GLenum w)
{
    switch (w) {
    case GL_REPEAT:             return 1;
    case GL_MIRRORED_REPEAT:    return 2;
    case GL_CLAMP:
    case GL_CLAMP_TO_EDGE:      return 3;
    default:                    return 0;
    }
}

/* Jednostka tekstur gotowa dla układu. */
struct tunit {
    struct hwtex_info ti;
    DWORD cop, aop, wrap, filt;     /* filt: filtry pomniejszania i powiększania (0x2D30) */
    DWORD mip;                      /* filtr mipmap: 0 brak, 1 najbliższy, 2 liniowy */
    int nslot;                      /* gniazd (poziomów) w układzie */
    DWORD bias;
};

static GLuint eval_unit(struct hwtri *h, int u, struct tunit *t)
{
    GLcontext *ctx = h->ctx;
    struct gl_texture_unit *tu = &ctx->Texture.Unit[u];
    struct gl_texture_object *obj = tu->_Current;
    struct gl_texture_image *img;
    const GLfloat *m;
    DWORD ws, wt;
    GLfloat bias;

    if (tu->_ReallyEnabled != TEXTURE_2D_BIT || !obj || (tu->TexGenEnabled & Q_BIT))
        return F_TEX;
    if (ctx->Texture._TexMatEnabled & ENABLE_TEXMAT(u)) {
        m = ctx->TextureMatrixStack[u].Top->m;
        if (m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1)
            return F_TEX;                   /* współrzędne rzutowe */
    }
    img = obj->Image[0][obj->BaseLevel];
    if (!img || !env_ops(tu->EnvMode, img->_BaseFormat, &t->cop, &t->aop))
        return F_TEX;
    ws = wrap_code(obj->WrapS);
    wt = wrap_code(obj->WrapT);
    if (!ws || !wt)
        return F_TEX;
    t->wrap = ws | wt << 3;
    t->filt = obj->MagFilter == GL_LINEAR ? 0x2400u : 0;
    switch (obj->MinFilter) {
    case GL_NEAREST:                t->mip = 0; break;
    case GL_LINEAR:                 t->mip = 0; t->filt |= 0x90000u; break;
    case GL_NEAREST_MIPMAP_NEAREST: t->mip = 1; break;
    case GL_LINEAR_MIPMAP_NEAREST:  t->mip = 1; t->filt |= 0x90000u; break;
    case GL_NEAREST_MIPMAP_LINEAR:  t->mip = 2; break;
    case GL_LINEAR_MIPMAP_LINEAR:   t->mip = 2; t->filt |= 0x90000u; break;
    default:                        return F_TEX;
    }
    if (!hwtex_validate(ctx, obj, u ? ctx->Texture.Unit[0]._Current : ctx->Texture.Unit[1]._Current,
                        &t->ti))
        return F_TEX;
    t->nslot = t->mip ? t->ti.nlev : 1;
    bias = tu->LodBias + obj->LodBias;
    /* Układ liczy log2 skali z liniowym przybliżeniem mantysy: zaniża lambda o 0-0,086
     * (GLBENCH m, docs/09) i bierze dokładniejszy poziom niż OpenGL. +3/32 zrównuje progi
     * wyboru poziomu z regułą GL (round(lambda)); przy mieszaniu dwóch poziomów +2/32
     * daje najmniejszy średni błąd. */
    if (tgl_cfg.lodfix && t->mip)
        bias += t->mip == 1 ? 3.0f / 32 : 2.0f / 32;
    bias = bias < -16.0f ? -16.0f : bias > 15.9f ? 15.9f : bias;
    t->bias = (DWORD)IROUND(bias * 32.0f) & 0x3FFu;
    h->tobj[u] = obj;
    return 0;
}

static inline DWORD scale_of(GLuint w, GLuint hgt)
{
    DWORD sw = w == 1 ? 0x400u : 4096u / w, sh = hgt == 1 ? 0x4u : 4096u / hgt;
    return sw << 16 | sh;
}

static inline void tb_put(struct hwtri *h, DWORD reg, DWORD v)
{
    h->tb[h->ntb][0] = reg;
    h->tb[h->ntb][1] = v;
    h->ntb++;
}

/* Blok rejestrów tekstur w kolejności oryginału (docs/08, zapis G1: jedna jednostka, potem
 * druga z bitem 7 rejestru 0x2D00). */
static void build_tex_block(struct hwtri *h, struct tunit *t)
{
    DWORD addr[NSLOT + 2], pitch[NSLOT + 2], wd[NSLOT + 2], ht[NSLOT + 2];
    int dual = h->units == 2, n0 = t[0].nslot, n1 = dual ? t[1].nslot : 0;
    int first1, last0, last1, s, k;
    DWORD r2d00, r2d38, r2dc8, r2dd8, r2d0c, r2d10;

    if (n0 + n1 > NSLOT) {
        if (n1) {
            n1 = NSLOT - n0 < 1 ? 1 : NSLOT - n0;
            if (n1 > t[1].nslot)
                n1 = t[1].nslot;
        }
        if (n0 + n1 > NSLOT)
            n0 = NSLOT - n1;
    }
    last0 = n0 - 1;
    first1 = n0;
    last1 = n0 + n1 - 1;
    for (s = 0; s < NSLOT + 2; s++) {
        addr[s] = 0;
        pitch[s] = 0x2000u;
        wd[s] = ht[s] = 0;
    }
    for (s = 0; s < n0; s++) {
        GLuint w = t[0].ti.w[s], hh = t[0].ti.h[s], lw = 0, lh = 0;
        while ((1u << lw) < w) lw++;
        while ((1u << lh) < hh) lh++;
        addr[s] = t[0].ti.off[s];
        pitch[s] = (t[0].ti.pitch[s] & 0x1FFFu) | (dual && s == last0 ? 0 : 0x2000u);
        wd[s] = lw << 12 | w;
        ht[s] = lh << 12 | hh;
    }
    for (s = 0; s < n1; s++) {
        GLuint w = t[1].ti.w[s], hh = t[1].ti.h[s], lw = 0, lh = 0;
        while ((1u << lw) < w) lw++;
        while ((1u << lh) < hh) lh++;
        addr[first1 + s] = t[1].ti.off[s];
        pitch[first1 + s] = t[1].ti.pitch[s] & 0x1FFFu;
        wd[first1 + s] = lw << 12 | w;
        ht[first1 + s] = lh << 12 | hh;
    }

    r2d00 = t[0].wrap | t[0].ti.code << 10 | t[0].aop << 18;
    r2d38 = dual ? (DWORD)first1 << 24 : 0;
    r2dc8 = t[0].ti.lw << 28 | t[0].ti.lh << 20 | 0xFFu;
    if (dual)
        r2dc8 |= t[1].ti.lw << 24 | t[1].ti.lh << 16;
    r2dd8 = dual ? scale_of(t[1].ti.w[0], t[1].ti.h[0]) : scale_of(t[0].ti.w[0], t[0].ti.h[0]);
    r2d0c = 0x30000000u | (dual ? t[1].ti.code << 2 : 0);
    r2d10 = 0xC0000400u | (dual ? t[1].aop << 16 : 0);

    h->ntb = 0;
    tb_put(h, 0x2D00, r2d00);
    tb_put(h, 0x2D38, r2d38);
    tb_put(h, 0x2D94, pitch[10] << 16 | pitch[11]);
    for (s = 0; s <= last0; s++)
        tb_put(h, 0x2D50 + 4 * s, addr[s]);
    for (k = 0; k < NSLOT / 2; k++) {
        tb_put(h, 0x2D80 + 4 * k, pitch[2 * k] << 16 | pitch[2 * k + 1]);
        tb_put(h, 0x2D98 + 4 * k, wd[2 * k] << 16 | wd[2 * k + 1]);
        tb_put(h, 0x2DB0 + 4 * k, ht[2 * k] << 16 | ht[2 * k + 1]);
    }
    tb_put(h, 0x2DC8, r2dc8);
    tb_put(h, 0x2DD4, scale_of(t[0].ti.w[0], t[0].ti.h[0]));
    tb_put(h, 0x2DD8, r2dd8);
    tb_put(h, 0x2D30, (DWORD)last0 << 28 | t[0].mip << 24 | t[0].filt | t[0].bias);
    tb_put(h, 0x2D04, t[0].cop << 16 | 0x2120u);
    tb_put(h, 0x2D08, 0xFFFFFFFFu);
    tb_put(h, 0x2D0C, r2d0c);
    tb_put(h, 0x2D10, r2d10);
    tb_put(h, 0x2D28, 0);
    if (!dual)
        return;
    r2d00 = t[1].wrap | t[0].ti.code << 10 | t[0].aop << 18 | 0x80u;
    tb_put(h, 0x2D00, r2d00);
    tb_put(h, 0x2D0C, r2d0c);
    tb_put(h, 0x2D38, r2d38);
    for (s = first1; s <= last1; s++)
        tb_put(h, 0x2D50 + 4 * s, addr[s]);
    for (k = first1 / 2; k <= last1 / 2; k++) {
        tb_put(h, 0x2D80 + 4 * k, pitch[2 * k] << 16 | pitch[2 * k + 1]);
        tb_put(h, 0x2D98 + 4 * k, wd[2 * k] << 16 | wd[2 * k + 1]);
        tb_put(h, 0x2DB0 + 4 * k, ht[2 * k] << 16 | ht[2 * k + 1]);
    }
    tb_put(h, 0x2DC8, r2dc8);
    tb_put(h, 0x2DD8, r2dd8);
    tb_put(h, 0x2D34, (DWORD)last1 << 28 | t[1].mip << 24 | t[1].filt | (DWORD)first1 << 5);
    tb_put(h, 0x2D00, r2d00);
    tb_put(h, 0x2D10, r2d10);
    tb_put(h, 0x2D14, t[1].cop << 16 | 0x4422u);
}

/* Tekstury: jednostki, blok rejestrów, format wierzchołka. Zwraca powody rysowania przez
 * swrast (F_TEX). */
static GLuint eval_tex(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    GLbitfield en = ctx->Texture._EnabledUnits;
    struct tunit t[2];
    GLuint r;
    int u;

    h->units = 0;
    h->tobj[0] = h->tobj[1] = NULL;
    h->ntb = 0;
    h->corners = NULL;
    if (!en)
        return 0;
    if (!(en & 1) || (en & ~3u))
        return F_TEX;
    for (u = 0; u < ((en & 2) ? 2 : 1); u++) {
        r = eval_unit(h, u, &t[u]);
        if (r) {
            h->tobj[0] = h->tobj[1] = NULL;
            return r;
        }
    }
    h->units = (en & 2) ? 2 : 1;
    h->aop0 = t[0].aop;
    if (tgl_cfg.coverage == 2 && h->units == 1 && !t[0].bias
        && (t[0].aop == A_MOD || t[0].aop == A_SEL1)
        && h->tobj[0]->MinLod <= 0 && h->tobj[0]->MaxLod >= 0)
        h->corners = hwtex_corners(h->tobj[0]);
    build_tex_block(h, t);
    return 0;
}

static void eval_regs(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    DWORD en = EN_BASE;
    int ztest = ctx->Depth.Test && h->zrb;

    if (tgl_cfg.dither && ctx->Color.DitherFlag)
        en |= EN_DITHER;
    if (ztest) {
        en |= EN_ZTEST;
        if (ctx->Depth.Mask)
            en |= EN_ZWRITE;
        h->regs[S2C28] = (h->regs[S2C28] & 0x1FFFFFFFu) | (DWORD)(ctx->Depth.Func - GL_NEVER) << 29;
    }
    h->regs[S2C34] = 0xE0000000u;           /* test alfa: zawsze */
    if (ctx->Color.AlphaEnabled) {
        GLubyte ref;
        CLAMPED_FLOAT_TO_UBYTE(ref, ctx->Color.AlphaRef);
        en |= EN_ATEST;
        h->regs[S2C34] = (DWORD)(ctx->Color.AlphaFunc - GL_NEVER) << 29 | (DWORD)ref << 16;
    }
    h->regs[S2C3C] = 0x41000000u;           /* jeden, zero */
    h->acut = 0;
    if (ctx->Color.BlendEnabled & 1) {
        /* G5: przy alfa=0 oba równania zachowują kolor celu. Nie wolno
         * pominąć zapisu głębokości ani zmieniać testu alfa aplikacji.
         * Dithering może zmienić kolor nawet dla alfa=0 (GLBENCH 116/117).
         * Szablon i równania inne niż ADD wykluczają tę ścieżkę wcześniej. */
        if (tgl_cfg.alphazero && !(en & (EN_ZWRITE | EN_ATEST | EN_DITHER))
            && ctx->Color.BlendSrcRGB == GL_SRC_ALPHA
            && (ctx->Color.BlendDstRGB == GL_ONE_MINUS_SRC_ALPHA
                || ctx->Color.BlendDstRGB == GL_ONE)) {
            en |= EN_ATEST;
            /* alphacut (opcja zmieniająca obraz, domyślnie 0): pomija też fragmenty
             * z alfa <= alphacut/255, czyli zmieniające cel najwyżej o tyle poziomów. */
            h->regs[S2C34] = (DWORD)(GL_GREATER - GL_NEVER) << 29
                           | (DWORD)(tgl_cfg.alphacut & 0xFF) << 16;
            /* Alfa fragmentu <= alfa wierzchołka, gdy alfa to kolor razy tekstura albo sam
             * kolor: trójkąt z alfą wszystkich wierzchołków <= progu można pominąć w całości
             * (układ płaci za fragment odrzucony testem alfa prawie tyle co za rysowany). */
            h->acut = tgl_cfg.alphacut > 0 && h->units <= 1
                      && (h->units == 0 || h->aop0 == A_MOD || h->aop0 == A_SEL2);
        }
        en |= EN_BLEND;
        h->regs[S2C3C] = (DWORD)blend_factor(ctx->Color.BlendSrcRGB, 1) << 16
                       | (DWORD)blend_factor(ctx->Color.BlendDstRGB, 0);
    }
    if (h->units >= 1)
        en |= EN_TEX0;
    if (h->units == 2)
        en |= EN_TEX1;
    h->regs[S2C00] = 0x10;
    h->regs[S2C04] = en;
    h->regs[S2C2C] = 0x70000000u;
    h->regs[S2C30] = 0;
    h->regs[S2C38] = 0;
    h->regs[S2C94] = 0xFFFFFFFFu;
}

/* x' = x - 0,5 i y' = H - y - 0,5: środki pikseli D3D w liczbach całkowitych, wiersz 0 u góry. */
static void eval_viewport(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    const struct gl_viewport_attrib *v = &ctx->Viewport;
    GLfloat hw = v->Width * 0.5f, hh = v->Height * 0.5f;

    memset(h->vp, 0, sizeof h->vp);
    h->vp[MAT_SX] = hw;
    h->vp[MAT_TX] = v->X + hw - 0.5f;
    h->vp[MAT_SY] = -hh;
    h->vp[MAT_TY] = (GLfloat)h->H - (v->Y + hh) - 0.5f;
    h->vp[MAT_SZ] = (v->Far - v->Near) * 0.5f;
    h->vp[MAT_TZ] = (v->Far + v->Near) * 0.5f;
    h->vp[15] = 1.0f;
}

/* ------------------------------------------------------------- lista */

static void emit_state(struct hwtri *h)
{
    int full = tgl_list.fresh || tgl_list.owner != h;
    DWORD *p = tgl_list.p;
    int i;

    for (i = 0; i < NSTATE; i++)
        if (full || h->sent[i] != h->regs[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = h->regs[i];
            h->sent[i] = h->regs[i];
        }
    if (h->ntb && (full || h->ntb != h->sent_ntb
                   || memcmp(h->tb, h->sent_tb, h->ntb * sizeof h->tb[0]))) {
        for (i = 0; i < h->ntb; i++) {
            *p++ = REG(h->tb[i][0]);
            *p++ = h->tb[i][1];
        }
        memcpy(h->sent_tb, h->tb, h->ntb * sizeof h->tb[0]);
        h->sent_ntb = h->ntb;
        h->texblocks++;
    }
    if (full || h->sent_fmt != h->fmt) {
        *p++ = h->fmt;
        h->sent_fmt = h->fmt;
    }
    tgl_list.p = p;
    tgl_list.fresh = 0;
    tgl_list.owner = h;
    h->dirty = 0;
    /* Nowa lista i każda zmiana stanu przechodzą tędy. Do następnego
     * opróżnienia kolejne trójkąty używają tych samych tekstur. */
    if (h->tobj[0]) {
        hwtex_used(h->tobj[0]);
        if (h->tobj[1])
            hwtex_used(h->tobj[1]);
    }
}

/* Pełny stan po zmianie odcinka ma najwyżej NSTATE + TB_MAX zapisów
 * po dwa słowa i jedno słowo formatu. Próg 1 KB mieści stan i trójkąt. */
static inline DWORD *reserve(struct hwtri *h, DWORD words)
{
    int dirty = tgl_list.fresh || tgl_list.owner != h || h->dirty;
    DWORD needed = words + (dirty ? 2 * (NSTATE + h->ntb) + 1 : 0);

    if (needed > (DWORD)(tgl_list.end - tgl_list.p))
        tgl_list_room(needed);
    if (tgl_list.fresh || tgl_list.owner != h || h->dirty)
        emit_state(h);
    return tgl_list.p;
}

/* ------------------------------------------------------------- rysowanie */

static void sw_end(struct hwtri *h)
{
    if (h->sw_prims) {
        _swrast_render_finish(h->ctx);
        h->sw_prims = 0;
    }
}

static void sw_begin(struct hwtri *h)
{
    if (!h->sw_prims) {
        _swrast_render_start(h->ctx);       /* SpanRenderStart: lista do układu i koniec pracy */
        h->sw_prims = 1;
    }
}

static inline const GLfloat *vert(GLcontext *ctx, GLuint e)
{
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    return (const GLfloat *)(tnl->clipspace.vertex_buf + e * tnl->clipspace.vertex_size);
}

/* Wierzchołek sprzętowy (5 słów) na wierzchołek swrast. */
static void to_sw(struct hwtri *h, const GLfloat *v, SWvertex *d)
{
    const GLubyte *c = (const GLubyte *)&v[4];

    memset(d, 0, sizeof *d);
    d->attrib[FRAG_ATTRIB_WPOS][0] = v[0] + 0.5f;
    d->attrib[FRAG_ATTRIB_WPOS][1] = (GLfloat)h->H - v[1] - 0.5f;
    d->attrib[FRAG_ATTRIB_WPOS][2] = v[2] * h->ctx->DrawBuffer->_DepthMaxF;
    d->attrib[FRAG_ATTRIB_WPOS][3] = v[3];
    d->color[0] = c[2];
    d->color[1] = c[1];
    d->color[2] = c[0];
    d->color[3] = c[3];
    d->attrib[FRAG_ATTRIB_COL0][0] = c[2] * (1.0f / 255);
    d->attrib[FRAG_ATTRIB_COL0][1] = c[1] * (1.0f / 255);
    d->attrib[FRAG_ATTRIB_COL0][2] = c[0] * (1.0f / 255);
    d->attrib[FRAG_ATTRIB_COL0][3] = c[3] * (1.0f / 255);
    d->attrib[FRAG_ATTRIB_TEX0][3] = 1.0f;
    d->attrib[FRAG_ATTRIB_TEX1][3] = 1.0f;
    if (h->units >= 1) {
        d->attrib[FRAG_ATTRIB_TEX0][0] = v[5];
        d->attrib[FRAG_ATTRIB_TEX0][1] = v[6];
    }
    if (h->units == 2) {
        d->attrib[FRAG_ATTRIB_TEX1][0] = v[7];
        d->attrib[FRAG_ATTRIB_TEX1][1] = v[8];
    }
    d->pointSize = h->ctx->Point.Size;
}

static void hw_points(GLcontext *ctx, GLuint first, GLuint last)
{
    struct hwtri *h = H_(ctx);
    struct vertex_buffer *VB = &TNL_CONTEXT(ctx)->vb;
    SWvertex s;
    GLuint i;

    sw_begin(h);
    for (i = first; i < last; i++) {
        GLuint e = VB->Elts ? VB->Elts[i] : i;
        if (VB->ClipMask[e])
            continue;
        to_sw(h, vert(ctx, e), &s);
        _swrast_Point(ctx, &s);
        h->swprims++;
    }
}

static void hw_line(GLcontext *ctx, GLuint e0, GLuint e1)
{
    struct hwtri *h = H_(ctx);
    SWvertex a, b;

    sw_begin(h);
    to_sw(h, vert(ctx, e0), &a);
    to_sw(h, vert(ctx, e1), &b);
    _swrast_Line(ctx, &a, &b);
    h->swprims++;
}

/* Format ma 5, 7 albo 9 słów. Przy długości zmiennej GCC generuje
 * rep movsb także dla krótkich kopii do AGP na Pentium III. */
static inline void put_vertex(DWORD *dst, const GLfloat *v, int words)
{
    memcpy(dst, v, 5 * sizeof *dst);
    if (words >= 7)
        memcpy(dst + 5, v + 5, 2 * sizeof *dst);
    if (words == 9)
        memcpy(dst + 7, v + 7, 2 * sizeof *dst);
}

/*
 * sqclip (G5, docs/09): światła dynamiczne Quake 3 to tekstura 16×16 z czarnym brzegiem,
 * GL_CLAMP, mieszanie DST_COLOR/ONE albo ONE/ONE bez zapisu Z. Ok. połowa pola takich
 * trójkątów leży poza kwadratem [0,1]² współrzędnych tekstury, gdzie fragment ma RGB = 0
 * i nie zmienia celu. Obcinamy trójkąt do tego kwadratu na CPU: s·rhw, t·rhw, x, y, z i rhw
 * są liniowe w ekranie, więc obcięty wielokąt pokrywa dokładnie fragmenty wewnątrz.
 * Fragmenty przy samej krawędzi (do pół teksela) też są czarne, więc różnice na nowych
 * krawędziach nie zmieniają obrazu. Kolor nowych wierzchołków liniowo w ekranie: tak układ
 * interpoluje kolor (GLBENCH l: najmniej różnic, prawdopodobne).
 */
static int sqclip_ok(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    struct gl_texture_object *obj = h->tobj[0];
    struct gl_texture_image *img;
    DWORD en = h->regs[S2C04];

    if (!tgl_cfg.sqclip || h->units != 1 || !obj || !(en & EN_BLEND)
        || (en & (EN_ZWRITE | EN_DITHER)) || ctx->Light.ShadeModel == GL_FLAT
        || ctx->Polygon.OffsetFill || ctx->Color.BlendDstRGB != GL_ONE)
        return 0;
    if (ctx->Color.BlendSrcRGB != GL_ONE && ctx->Color.BlendSrcRGB != GL_DST_COLOR
        && ctx->Color.BlendSrcRGB != GL_SRC_ALPHA)
        return 0;
    if ((obj->WrapS != GL_CLAMP && obj->WrapS != GL_CLAMP_TO_EDGE)
        || (obj->WrapT != GL_CLAMP && obj->WrapT != GL_CLAMP_TO_EDGE))
        return 0;
    /* Kolor fragmentu = tekstura razy kolor albo sama tekstura (nie GL_ADD, nie GL_ALPHA). */
    img = obj->Image[0][obj->BaseLevel];
    if (!img || img->_BaseFormat == GL_ALPHA)
        return 0;
    switch (ctx->Texture.Unit[0].EnvMode) {
    case GL_MODULATE:
    case GL_REPLACE:
        break;
    case GL_DECAL:
        if (img->_BaseFormat != GL_RGB)
            return 0;
        break;
    default:
        return 0;
    }
    return hwtex_black_edges(obj);
}

#define SQ_MAXV 10
#define SQ_N    10                      /* x, y, z, rhw, s·rhw, t·rhw, B, G, R, A */

static inline int sq_out(const GLfloat *v)
{
    return (v[5] < 0.0f) | (v[5] > 1.0f) << 1 | (v[6] < 0.0f) << 2 | (v[6] > 1.0f) << 3;
}

/* Trójkąt wymaga obcinania: 0 bez zmian, 1 obcięty (wysłany), -1 poza kwadratem. */
static int sq_tri(struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2)
{
    const GLfloat *src[3] = { v0, v1, v2 };
    GLfloat P[2][SQ_MAXV][SQ_N];
    const GLfloat *orig[2][SQ_MAXV];
    int o0 = sq_out(v0), o1 = sq_out(v1), o2 = sq_out(v2);
    int n = 3, cur = 0, i, k, vw = h->vw;
    DWORD *p;

    if (!(o0 | o1 | o2))
        return 0;
    if (o0 & o1 & o2)
        return -1;
    for (i = 0; i < 3; i++) {
        const GLfloat *v = src[i];
        const GLubyte *c = (const GLubyte *)&v[4];
        GLfloat *d = P[0][i];
        d[0] = v[0]; d[1] = v[1]; d[2] = v[2]; d[3] = v[3];
        d[4] = v[5] * v[3]; d[5] = v[6] * v[3];
        d[6] = c[0]; d[7] = c[1]; d[8] = c[2]; d[9] = c[3];
        orig[0][i] = v;
    }
    for (k = 0; k < 4 && n >= 3; k++) {
        int bit = 1 << k, c2 = 4 + (k >> 1), m = 0, j;
        GLfloat lim = (k & 1) ? 1.0f : 0.0f, sg = (k & 1) ? -1.0f : 1.0f;
        if (!((o0 | o1 | o2) & bit))
            continue;
        for (i = 0; i < n; i++) {
            const GLfloat *a = P[cur][i], *b = P[cur][i + 1 < n ? i + 1 : 0];
            GLfloat da = sg * (a[c2] - lim * a[3]), db = sg * (b[c2] - lim * b[3]);
            if (da >= 0 && m < SQ_MAXV) {
                memcpy(P[!cur][m], a, sizeof P[0][0]);
                orig[!cur][m++] = orig[cur][i];
            }
            if ((da >= 0) != (db >= 0) && m < SQ_MAXV) {
                GLfloat t = da / (da - db);
                for (j = 0; j < SQ_N; j++)
                    P[!cur][m][j] = a[j] + t * (b[j] - a[j]);
                /* Dokładnie na prostej: bez zaokrągleń w s albo t. */
                P[!cur][m][c2] = lim * P[!cur][m][3];
                orig[!cur][m++] = NULL;
            }
        }
        n = m;
        cur = !cur;
    }
    if (n < 3) {
        h->sq_dropped++;
        return -1;
    }
    p = reserve(h, 1 + 3 * vw + (n - 3) * (1 + vw));
    for (i = 0; i < n; i++) {
        DWORD *d = p + (i < 3 ? 1 + i * vw : 1 + 3 * vw + (i - 3) * (1 + vw) + 1);
        if (i >= 3)
            d[-1] = (h->cmd & ~CMD_SLOTS) | CMD_FAN;
        if (orig[cur][i]) {
            put_vertex(d, orig[cur][i], vw);
        } else {
            const GLfloat *a = P[cur][i];
            GLfloat r = a[3], ir = r > 0 ? 1.0f / r : 0.0f, f[2];
            GLubyte c[4];
            int j;
            for (j = 0; j < 4; j++) {
                GLfloat x = a[6 + j] + 0.5f;
                c[j] = x <= 0 ? 0 : x >= 255.0f ? 255 : (GLubyte)x;
            }
            f[0] = a[4] * ir;
            f[1] = a[5] * ir;
            memcpy(d, a, 4 * sizeof *d);
            memcpy(d + 4, c, 4);
            memcpy(d + 5, f, 2 * sizeof *d);
        }
    }
    p[0] = h->cmd;
    tgl_list.p = p + 1 + 3 * vw + (n - 3) * (1 + vw);
    h->sv_p = NULL;
    h->tris += n - 2;
    h->sq_clipped++;
    h->sq_extra += n - 3;
    return 1;
}

static void hw_tri(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2)
{
    struct hwtri *h = H_(ctx);
    const GLfloat *v0 = vert(ctx, e0), *v1 = vert(ctx, e1), *v2 = vert(ctx, e2);
    GLfloat ex = v0[0] - v2[0], ey = v0[1] - v2[1];
    GLfloat fx = v1[0] - v2[0], fy = v1[1] - v2[1];
    GLfloat cc = ex * fy - ey * fx;         /* y w dół: CCW w GL daje cc < 0 */
    DWORD *p;
    int vw;

    if (ctx->Polygon.CullFlag) {
        GLboolean front = (cc < 0) == (ctx->Polygon.FrontFace == GL_CCW);
        GLenum m = ctx->Polygon.CullFaceMode;
        if (m == GL_FRONT_AND_BACK || (m == GL_BACK && !front) || (m == GL_FRONT && front)) {
            h->culled++;
            return;
        }
    }
    if (tgl_cfg.coverage) {
        struct gl_texture_object *obj = h->tobj[0];
        struct gl_texture_image *img = obj ? obj->Image[0][obj->BaseLevel] : NULL;
        int blend = ctx->Color.BlendEnabled & 1;
        int group = blend ? (ctx->Color.BlendDstRGB == GL_ONE ? 2 : 3) : (h->units == 2);
        if (h->corners && FABSF(cc) >= 8192 && blend && !ctx->Color.AlphaEnabled
            && (h->regs[S2C04] & EN_ATEST) && !ctx->Polygon.OffsetFill)
            coverage_corners(FABSF(cc) * 0.5f, corners_estimate(h->corners, v0, v1, v2, cc));
        coverage_tri(group, obj ? obj->Name : 0,
                     (DWORD)ctx->Color.BlendSrcRGB << 16 | ctx->Color.BlendDstRGB,
                     img ? img->Width : 0, img ? img->Height : 0, h->regs[S2C04],
                     FABSF(cc) * 0.5f,
                     !(((const GLubyte *)&v0[4])[3] | ((const GLubyte *)&v1[4])[3]
                       | ((const GLubyte *)&v2[4])[3]));
    }
    sw_end(h);
    if (h->acut && ((const GLubyte *)&v0[4])[3] <= tgl_cfg.alphacut
        && ((const GLubyte *)&v1[4])[3] <= tgl_cfg.alphacut
        && ((const GLubyte *)&v2[4])[3] <= tgl_cfg.alphacut) {
        h->ac_dropped++;
        return;
    }
    if (h->sqclip && sq_tri(h, v0, v1, v2))
        return;
    vw = h->vw;
    p = reserve(h, 1 + 3 * vw);
    if (p == h->sv_p && tgl_list.serial == h->sv_serial && e0 < h->sv_limit
        && e1 < h->sv_limit && e2 < h->sv_limit) {
        DWORD code = 0;
        GLuint nv = 0;
        if (e0 == h->sv[2] && e1 == h->sv[1]) {
            code = CMD_STRIP; nv = e2;
            h->sv[0] = h->sv[2]; h->sv[2] = e2;
        } else if (e0 == h->sv[0] && e1 == h->sv[2]) {
            code = CMD_FAN; nv = e2;
            h->sv[1] = h->sv[2]; h->sv[2] = e2;
        } else if (e0 == h->sv[1] && e2 == h->sv[2]) {
            code = CMD_QUAD2; nv = e1;
            h->sv[0] = h->sv[1]; h->sv[1] = e1;
        }
        if (code) {
            p[0] = (h->cmd & ~CMD_SLOTS) | code;
            put_vertex(p + 1, vert(ctx, nv), vw);
            tgl_list.p = h->sv_p = p + 1 + vw;
            h->tris++;
            h->reused++;
            return;
        }
    }
    p[0] = h->cmd;
    put_vertex(p + 1, v0, vw);
    put_vertex(p + 1 + vw, v1, vw);
    put_vertex(p + 1 + 2 * vw, v2, vw);
    /* Lista leży w pamięci AGP z łączeniem zapisów: odczyt z niej kosztuje ok. 0,25 µs na
     * słowo, więc poprawki liczymy z wierzchołków źródłowych. */
    if (ctx->Light.ShadeModel == GL_FLAT)
        p[5] = p[5 + vw] = ((const DWORD *)v2)[4];
    if (ctx->Polygon.OffsetFill) {
        const GLfloat *vs[3] = { v0, v1, v2 };
        GLfloat off = ctx->Polygon.OffsetUnits * h->mrd, z;
        int i;
        if (cc != 0) {
            GLfloat ez = v0[2] - v2[2], fz = v1[2] - v2[2];
            GLfloat a = (ey * fz - ez * fy) / cc, b = (ez * fx - ex * fz) / cc;
            off += MAX2(FABSF(a), FABSF(b)) * ctx->Polygon.OffsetFactor;
        }
        for (i = 0; i < 3; i++) {
            z = vs[i][2] + off;
            z = z < 0 ? 0 : z > 1 ? 1 : z;
            p[3 + vw * i] = *(const DWORD *)&z;
        }
    }
    tgl_list.p = p + 1 + 3 * vw;
    h->tris++;
    /* Wierzchołki zmienione dla tego trójkąta (kolor płaski, przesunięcie Z) nie nadają się
     * do ponownego użycia. */
    if (tgl_cfg.vreuse && ctx->Light.ShadeModel != GL_FLAT && !ctx->Polygon.OffsetFill) {
        h->sv[0] = e0; h->sv[1] = e1; h->sv[2] = e2;
        h->sv_p = tgl_list.p;
        h->sv_serial = tgl_list.serial;
    } else {
        h->sv_p = NULL;
    }
}

static void hw_quad(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2, GLuint e3)
{
    hw_tri(ctx, e0, e1, e3);
    hw_tri(ctx, e1, e2, e3);
}

static void hw_install_attrs(struct hwtri *h)
{
    static const struct tnl_attr_map map[] = {
        { _TNL_ATTRIB_POS,    EMIT_4F_VIEWPORT, 0 },
        { _TNL_ATTRIB_COLOR0, EMIT_4UB_4F_BGRA, 0 },
        { _TNL_ATTRIB_TEX0,   EMIT_2F, 0 },
        { _TNL_ATTRIB_TEX1,   EMIT_2F, 0 },
    };
    GLcontext *ctx = h->ctx;
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    DWORD fmt;
    GLuint i;

    _tnl_install_attrs(ctx, map, 2 + h->units, h->vp, 0);
    /* _tnl_install_attrs nie zmienia wskaźnika przekształcenia, gdy układ się nie zmienił
     * (swrast_setup ma xyzw w tym samym miejscu), więc ustawiamy go zawsze. */
    for (i = 0; i < tnl->clipspace.attr_count; i++)
        tnl->clipspace.attr[i].vp = h->vp;
    fmt = FMT_BASE | FMT_Z | FMT_RHW | FMT_COLOR | FMT_TRIS;
    h->cmd = CMD_TRI;
    h->vw = 5;
    if (h->units >= 1) {
        fmt |= FMT_TEX0;
        h->vw += 2;
    }
    if (h->units == 2) {
        fmt |= FMT_TEX1;
        h->cmd |= CMD_TEX1;
        h->vw += 2;
    }
    if (fmt != h->fmt)
        h->dirty = 1;
    h->fmt = fmt;
}

static void hw_start(GLcontext *ctx)
{
    struct hwtri *h = H_(ctx);
    struct vertex_buffer *VB = &TNL_CONTEXT(ctx)->vb;

    VB->AttribPtr[VERT_ATTRIB_POS] = VB->NdcPtr;
    hw_install_attrs(h);
    h->sv_p = NULL;                         /* nowy VB: indeksy znaczą co innego */
    h->sv_limit = VB->Count;
}

static void hw_finish(GLcontext *ctx)
{
    sw_end(H_(ctx));
}

static void hw_prim(GLcontext *ctx, GLenum prim)
{
    (void)ctx; (void)prim;
}

static void install(struct hwtri *h, int hw)
{
    GLcontext *ctx = h->ctx;
    TNLcontext *tnl = TNL_CONTEXT(ctx);

    if (hw == h->hw_funcs)
        return;
    h->switches++;
    h->hw_funcs = hw;
    if (!hw) {
        _swsetup_Wakeup(ctx);
        return;
    }
    tnl->Driver.Render.Start = hw_start;
    tnl->Driver.Render.Finish = hw_finish;
    tnl->Driver.Render.PrimitiveNotify = hw_prim;
    tnl->Driver.Render.ResetLineStipple = _swrast_ResetLineStipple;
    tnl->Driver.Render.BuildVertices = _tnl_build_vertices;
    tnl->Driver.Render.CopyPV = _tnl_copy_pv;
    tnl->Driver.Render.Interp = _tnl_interp;
    tnl->Driver.Render.ClippedPolygon = _tnl_RenderClippedPolygon;
    tnl->Driver.Render.ClippedLine = _tnl_RenderClippedLine;
    tnl->Driver.Render.Points = hw_points;
    tnl->Driver.Render.Line = hw_line;
    tnl->Driver.Render.Triangle = hw_tri;
    tnl->Driver.Render.Quad = hw_quad;
    tnl->Driver.Render.PrimTabVerts = _tnl_render_tab_verts;
    tnl->Driver.Render.PrimTabElts = _tnl_render_tab_elts;
    tnl->Driver.Render.Multipass = NULL;
    _tnl_need_projected_coords(ctx, GL_TRUE);
    _tnl_invalidate_vertices(ctx, ~0);
    hw_install_attrs(h);
}

/* ------------------------------------------------------------- swrast */

/* Przed każdym dostępem swrast do buforów: lista do układu i koniec pracy (także Blt). */
static void span_start(GLcontext *ctx)
{
    (void)ctx;
    if (tgl_list.ok) {
        unsigned long long t0 = tgl_tsc();
        tgl_list_flush();
        tgl_list_idle(1000);
        TP_ADD(TP_SYNC, t0);
    }
}

/* ------------------------------------------------------------- zewnętrzne */

struct hwtri *hwtri_create(GLcontext *ctx)
{
    struct hwtri *h = calloc(1, sizeof *h);

    if (!h)
        return NULL;
    h->ctx = ctx;
    _swrast_GetDeviceDriverReference(ctx)->SpanRenderStart = span_start;
    return h;
}

void hwtri_destroy(struct hwtri *h)
{
    if (!h)
        return;
    if (tgl_list.owner == h)
        tgl_list.owner = NULL;
    tgl_log("hwtri: trójkątów %lu, odrzuconych %lu, linii i punktów przez swrast %lu, przełączeń %lu,"
            " Clear przez układ %lu, przez swrast %lu, bloków tekstur %lu, z jednym nowym"
            " wierzchołkiem %lu", h->tris, h->culled,
            h->swprims, h->switches, h->clears, h->swclears, h->texblocks, h->reused);
    if (tgl_cfg.alphacut)
        tgl_log("hwtri: alphacut %d: pominiętych trójkątów %lu", tgl_cfg.alphacut, h->ac_dropped);
    if (tgl_cfg.sqclip)
        tgl_log("hwtri: sqclip: obciętych %lu, pominiętych %lu, dodatkowych trójkątów %lu",
                h->sq_clipped, h->sq_dropped, h->sq_extra);
    hwtex_log_stats();
    tgl_prof_log();
    free(h);
}

static void update(GLcontext *ctx);

void hwtri_update(GLcontext *ctx)
{
    unsigned long long t0 = tgl_tsc();
    update(ctx);
    TP_ADD(TP_UPDATE, t0);
}

static void update(GLcontext *ctx)
{
    struct hwtri *h = H_(ctx);
    GLuint r;

    if (!h)
        return;
    if (tgl_cfg.tri && !tgl_list.ok)
        tgl_list_open();
    eval_buffers(h);
    r = eval_reasons(h);
    if (!r)
        r |= eval_blend(h);
    if (!r)
        r |= eval_tex(h);
    h->sqclip = 0;
    if (!r) {
        eval_regs(h);
        eval_viewport(h);
        h->sqclip = sqclip_ok(h);
    } else {
        h->units = 0;
        h->tobj[0] = h->tobj[1] = NULL;
        h->ntb = 0;
    }
    h->dirty = 1;
    if (r != h->reasons && h->logs < 40) {
        h->logs++;
        tgl_log("hwtri: %s (powody %05lx)", r ? "swrast" : "układ", (DWORD)r);
    }
    h->reasons = r;
    install(h, r == 0);
}

/*
 * Wypełnienie prostokąta silnikiem 2D wprost w liście ICD, bez Blt HAL-a (G5). Tak robi
 * Clear oryginał w D3D (zapis list D3DBENCH, test clear): cel 0x2150 (offset/16, pitch/16
 * od bitu 22), kolor 0x2158, 0x215C = ~0, pozycja 0x2138, rozmiar 0x2140, 0x2128 = 0x4004,
 * komenda 0x2124 (ROP 0xF0, 16 bpp, wypełnienie), a po nim dwa razy wypełnienie 1×1 w tym
 * samym miejscu; powtarzamy je jak oryginał (prawdopodobnie domykają pracę 2D przed
 * następnym 3D). Tylko bufory 16-bitowe (565 i Z16). 1: zapisane do listy.
 */
static int list_fill(struct gl_renderbuffer *rb, int x, int y, int w, int h, DWORD v)
{
    DWORD off, pitch, cmd, *p;

    if (!tgl_list.ok || !tgl_vrb_hw(rb, &off, &pitch) || (off & 15) || (pitch & 15)
        || pitch > 0x3FF0 || x < 0 || y < 0 || x + w > 0x7FFF || y + h > 0x7FFF)
        return 0;
    if (tgl_list_room(24) != TGL_HW_OK || !tgl_list.ok)
        return 0;
    cmd = 0xF0000000u | tgl_hw_cmd2d_extra() | 1u << 8 | 2u;
    p = tgl_list.p;
    *p++ = REG(0x2150); *p++ = off >> 4 | pitch >> 4 << 22;
    *p++ = REG(0x2158); *p++ = v & 0xFFFF;
    *p++ = REG(0x215C); *p++ = 0xFFFFFFFFu;
    *p++ = REG(0x2138); *p++ = (DWORD)x << 16 | (DWORD)y;
    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = REG(0x2128); *p++ = 0x4004u;
    *p++ = REG(0x2124); *p++ = cmd;
    *p++ = REG(0x2140); *p++ = 0x00010001u;
    *p++ = REG(0x2124); *p++ = cmd;
    *p++ = REG(0x2140); *p++ = 0x00010001u;
    *p++ = REG(0x2124); *p++ = cmd;
    tgl_list.p = p;
    return 1;
}

/* Wypełnienie: w liście, a gdy się nie da, Blt HAL-a (po uruchomieniu listy). */
static int hw_fill(struct gl_renderbuffer *rb, int x, int y, int w, int h, DWORD v, int *flushed)
{
    if (tgl_cfg.lclear && list_fill(rb, x, y, w, h, v))
        return 1;
    if (!*flushed) {
        tgl_list_flush();
        *flushed = 1;
    }
    return tgl_vrb_fill(rb, x, y, w, h, v);
}

GLbitfield hwtri_clear(GLcontext *ctx, GLbitfield mask)
{
    struct hwtri *h = H_(ctx);
    struct gl_framebuffer *fb = ctx->DrawBuffer;
    int x, y, w, hh, did = 0, flushed = 0;
    GLbitfield cbit;

    if (!h || (h->reasons & F_BUFMASK))
        return mask;
    x = fb->_Xmin;
    w = fb->_Xmax - fb->_Xmin;
    hh = fb->_Ymax - fb->_Ymin;
    y = (int)fb->Height - fb->_Ymax;
    if (w <= 0 || hh <= 0)
        return mask & ~(BUFFER_BITS_COLOR | BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL);
    cbit = 1u << fb->_ColorDrawBufferIndexes[0];
    if ((mask & cbit) && ctx->Color.ColorMask[0][0] && ctx->Color.ColorMask[0][1]
        && ctx->Color.ColorMask[0][2]) {
        GLubyte c[3];
        UNCLAMPED_FLOAT_TO_UBYTE(c[0], ctx->Color.ClearColor[0]);
        UNCLAMPED_FLOAT_TO_UBYTE(c[1], ctx->Color.ClearColor[1]);
        UNCLAMPED_FLOAT_TO_UBYTE(c[2], ctx->Color.ClearColor[2]);
        did++;
        if (hw_fill(h->crb, x, y, w, hh,
                    ((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | (c[2] >> 3), &flushed))
            mask &= ~cbit;
    }
    if ((mask & BUFFER_BIT_DEPTH) && h->zrb && h->zfmt == 0 && ctx->Depth.Mask) {
        did++;
        if (hw_fill(h->zrb, x, y, w, hh, (DWORD)(ctx->Depth.Clear * fb->_DepthMaxF), &flushed))
            mask &= ~BUFFER_BIT_DEPTH;
    }
    if (did)
        h->clears++;
    if (tgl_cfg.earlyclear && did && !flushed && (GLuint)w == h->W && (GLuint)hh == h->H)
        tgl_list_after_clear();
    if (mask & (BUFFER_BITS_COLOR | BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL))
        h->swclears++;
    return mask;
}

void hwtri_flush(GLcontext *ctx)
{
    (void)ctx;
    if (tgl_list.ok)
        tgl_list_flush();
}

void hwtri_finish(GLcontext *ctx)
{
    (void)ctx;
    if (tgl_list.ok) {
        unsigned long long t0;
        tgl_list_flush();
        t0 = tgl_tsc();
        tgl_list_idle(1000);
        TP_ADD(TP_FINISH, t0);
    }
}
