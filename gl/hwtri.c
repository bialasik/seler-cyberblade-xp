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
 * Funkcje znane z ICD Tridenta 6077 (docs/07): nożyczki jako prostokąt obcinania układu,
 * maska koloru (0x2C94), mgła z wierzchołka i kolor zwierciadlany (słowo specular), szablon
 * przy buforze 24+8. Linie, punkty i glPolygonMode LINE/POINT rysujemy czworokątami w tej
 * samej liście (szeroka linia i punkt GL), bez kodu prymitywu linii układu. Clear koloru
 * z maską, Z 24 bit i szablonu to czworokąt 3D.
 *
 * Czego układ jeszcze nie robi (logika, GL_BLEND i COMBINE, tekstury rzutowe, wygładzanie,
 * wzorki, oświetlenie dwustronne, szablon dwustronny), rysuje swrast do tych samych buforów
 * w pamięci karty: cały stan przełącza się wtedy na swrast_setup. Linie z wzorkiem albo
 * wygładzaniem i punkty z tłumieniem rysuje swrast od razu (po opróżnieniu listy). Przed
 * każdym dostępem swrast do buforów (SpanRenderStart) lista idzie do układu, a CPU czeka na
 * koniec pracy układu.
 *
 * Kulling i przesunięcie Z (glPolygonOffset) liczy CPU przy kopiowaniu trójkąta, cieniowanie
 * płaskie to kolor ostatniego wierzchołka wpisany we wszystkie trzy (komenda zawsze Gouraud).
 * Clear koloru i Z to wypełnienia silnikiem 2D w liście.
 *
 * Cel koloru: RGB565, XRGB8888 albo ARGB8888 (docs/42). Przy celu z alfą mieszanie, maska
 * i Clear obejmują też alfę celu.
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
#include "overdraw.h"
#include "front.h"
#include "tricmd.h"
#include "texstrip.h"
#include "cpuprof.h"
#define ZB_MARGIN (tgl_cfg.zmargin)
#include "zbound.h"
#include "zband.h"
#include "alphaband.h"
#include "sqband.h"

/* Gałąź rzadka w pętli trójkątów. Bez tych podpowiedzi GCC po kilkunastu warunkach z return uznaje
 * resztę hw_tri za zimną i optymalizuje ją pod rozmiar (kopie jako "rep movsl"). */
#define RARE(x)     __builtin_expect(!!(x), 0)

#define REG(r)      (0x7F88000Fu | (((DWORD)(r) - 0x2000u) / 4u) << 4)
#define FMT_BASE    0xFFC30000u             /* słowo formatu: 0xFF80_0000 + stałe bity 22, 17, 16 */
#define FMT_Z       0x8000u
#define FMT_RHW     0x4000u
#define FMT_COLOR   0x2000u
#define FMT_SPEC    0x1000u                 /* kolor zwierciadlany, alfa = współczynnik mgły */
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

/* Rejestry stanu w kolejności wysyłania (jak oryginał: 0x2C2C przed buforem Z). Mgła i szablon
 * (od S2C08) idą dopiero od pierwszego użycia w kontekście (h->opt): Quake 3 ich nie używa. */
enum { S2C00, S2C04, S2C2C, S2C24, S2C28, S2C30, S2C34, S2C38, S2C3C, S2C50, S2C54, S2C80,
       S2C84, S2C94, NBASE, S2C08 = NBASE, S2C0C, S2C60, S2C64, S2C68, S2C6C, S2C70, NSTATE };
static const WORD st_reg[NSTATE] = {
    0x2C00, 0x2C04, 0x2C2C, 0x2C24, 0x2C28, 0x2C30, 0x2C34, 0x2C38, 0x2C3C, 0x2C50, 0x2C54,
    0x2C80, 0x2C84, 0x2C94, 0x2C08, 0x2C0C, 0x2C60, 0x2C64, 0x2C68, 0x2C6C, 0x2C70,
};
#define C00_STENCIL 0x00000100u             /* 0x2C00 bit 8: test szablonu */

#define NSLOT       10                      /* gniazda poziomów tekstur (pewne 0-9, docs/08) */
#define TB_MAX      96                      /* zapisów w bloku tekstur */
#define NFB         24                      /* różnych powodów swrast w logu */

#define EN_BASE     0x028401C0u             /* 0x2C04: bity 6, 7, 8 (perspektywa), 18, 23, 25 */
#define EN_DITHER   0x00000001u
#define EN_BLEND    0x00000002u
#define EN_FOG      0x00000004u
#define EN_SPEC     0x00000008u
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
/* Dla GL_COMBINE (docs/08, tabela operacji) */
#define C_MOD2X     0x0011u
#define C_MOD4X     0x0012u
#define C_ADDS      0x0544u                 /* ADDSIGNED */
#define C_ADDS2X    0x0545u
#define C_SUB       0x0084u
#define C_BDA       0x0CA0u                 /* BLENDDIFFUSEALPHA */
#define C_BFA       0x0CA4u                 /* BLENDFACTORALPHA */
#define C_BCA       0x0CB0u                 /* BLENDCURRENTALPHA */
#define A_MOD2X     0x009u
#define A_MOD4X     0x00Au
#define A_ADDS      0x844u
#define A_ADDS2X    0x845u
#define A_SUB       0x084u
#define A_BDA       0x8A0u
#define A_BTA       0x890u
#define A_BFA       0x898u
#define A_BCA       0x89Cu

/* Powody rysowania przez swrast */
#define F_OFF       0x00001u                /* [gl] tri=0 */
#define F_HW        0x00002u                /* brak list albo układu */
#define F_BUF       0x00004u                /* bufory nie w pamięci karty, inny format, FBO */
#define F_MODE      0x00008u                /* selekcja, sprzężenie zwrotne */
#define F_TEX       0x00010u
#define F_FOG       0x00020u
#define F_STENCIL   0x00040u
#define F_ALPHA     0x00080u
#define F_BLEND     0x00100u
#define F_LOGIC     0x00200u
#define F_POLY      0x00800u                /* wzorek, wygładzanie, tryb inny niż wypełnienie */
#define F_TWOSIDE   0x01000u
#define F_PROG      0x08000u
#define F_BUFMASK   (F_OFF | F_HW | F_BUF)

struct hwtri {
#ifdef TGL_WORLD_PROBE
    DWORD world_mode, world_states, world_mod, world_mip[2];
#ifdef TGL_WORLD_SCAN
    int world_class;
    double world_area[5];
    DWORD world_tri[5];
#endif
#endif
    GLcontext *ctx;
    DWORD opaque;                   /* 1: trójkąt bez mieszania, z pełną maską koloru */
    GLuint reasons;
    int hw_funcs;                   /* zainstalowane nasze funkcje rysowania */
    int dirty;                      /* stan mógł się zmienić od ostatniego wysłania */
    int sw_prims;                   /* swrast w trakcie linii albo punktów */
    GLfloat vp[16];                 /* przekształcenie okna dla t_vertex */
    DWORD regs[NSTATE];
    DWORD sent[NSTATE];             /* wartości w bieżącej liście */
    DWORD fmt, sent_fmt;
    DWORD cmd;                      /* słowo komendy trójkąta */
    struct tri_run run;
    int units;                      /* 0, 1 albo 2 jednostki tekstur */
    int vw;                         /* słów na wierzchołek */
    struct gl_texture_object *tobj[2];
    struct ts_unit ts[2];           /* wymiary i mipmapy dla reguły pasów (texstrip.h) */
    struct { BYTE lw, lh, mip, nlev; DWORD bias; } ts_in[2];    /* z eval_tex, do ts[] w ts_prep */
    BYTE ts_ready, ts_big;          /* ts[] aktualne; któraś tekstura nie mieści się w pamięci podręcznej */
    DWORD tb[TB_MAX][2];            /* blok rejestrów tekstur (rejestr, wartość) */
    int ntb;
    DWORD sent_tb[TB_MAX][2];
    int sent_ntb;
    DWORD sent_copies;              /* tgl_tex_copies przy ostatnim zapisie bloku tekstur */
    GLuint W, H;
    GLfloat mrd;                    /* najmniejsza różnica Z w jednostkach [0, 1] */
    struct gl_renderbuffer *crb, *zrb;
    DWORD zfmt;
    int cpp;                        /* bajtów na piksel celu: 2 albo 4 */
    int dalpha;                     /* cel ma kanał alfa (ARGB8888) */
    DWORD x84;                      /* stałe bity 0x2C84 dla formatu celu */
    int swrites;                    /* stan rysowania może zmieniać szablon */
    struct tgl_zmap zmap;           /* plaster Z, dla którego policzono vp i trzy wartości niżej */
    GLfloat zbase, zinv, ztop;      /* Z w buforze = zbase + Z okna * zinv, ztop odpowiada 1 */
    GLfloat bgtop, bgslack;         /* bgdefer: ztop i stały zapas w jednostkach 1/65535 */
    GLfloat bgcut;                  /* bgdefer: trójkąt z całym Z poniżej na pewno nie sięga 1 */
    int z24;                        /* trójkąty stanu idą przez z24_tri (zedge albo ownput) */
    int zedge;                      /* zslice: test Z, który odróżnia 1 od "dalej niż plaster" */
    const struct corners *corners;
    const struct alpha_bounds *alpha, *light;
    int alpha_mip;
    DWORD alpha_clipped, alpha_dropped, alpha_extra;
    int logs;
    DWORD tris, culled, swprims, switches, clears, swclears, texblocks, reused;
    /* Gniazda wierzchołków układu po ostatnim trójkącie (indeksy w VB), ważne tylko, gdy
     * zaraz za nim w tej samej liście nic innego nie zapisano (sv_p, sv_serial). */
    GLuint sv[3];
    DWORD *sv_p, sv_serial;
    GLuint sv_limit;                /* indeksy >= VB->Count to wierzchołki z obcinania */
    int sqclip;                     /* stan pozwala obciąć trójkąt do kwadratu tekstury */
    int sqband;                     /* sqclip: pasy nożyczek zamiast nowych wierzchołków (Z 24 bit) */
    int ownput;                     /* duże trójkąty stanu zapamiętać w own (Z 24 bit) */
    int guard;                      /* W4.1: viewport obejmuje nożyczki, pas ochronny dozwolony */
    DWORD guarded, guard_far;       /* trójkąty w pasie ochronnym / poza nim (obcina Mesa) */
    DWORD sq_clipped, sq_dropped, sq_extra;
    DWORD aop0;                     /* operacja alfa jednostki 0 */
    int acut;                       /* alphacut: trójkąty z alfą wierzchołków <= progu pomijane */
    DWORD ac_dropped;
    int opt;                        /* wysyłać rejestry mgły i szablonu (od S2C08) */
    int spec;                       /* wierzchołek ma słowo koloru zwierciadlanego i mgły */
    int tex0;                       /* indeks u0 w wierzchołku */
    int front, front_first;         /* sortowanie grup w obrębie listy */
    int scis_empty;                 /* nożyczki puste: nic nie rysować */
    int asc_on;                     /* alphaclip=2: w regs nożyczki zawężone dla jednego trójkąta */
    GLfloat asc_shift;              /* z zawężoną górą: test LEQUAL i Z bliższe o tyle (top_shift) */
    DWORD asc_80, asc_84, asc_28;   /* nożyczki i test Z stanu (do przywrócenia) */
    DWORD asc_tris, asc_dropped;
    DWORD ab_test, ab_hit, ab_parts;
    double ab_cut;
    double asc_saved;               /* pole obrysu trójkąta poza zawężonymi nożyczkami */
    DWORD tstrip;                   /* texstrip: próg ts_large, TS_NEVER = stan bez pasów */
    DWORD ts_tris, ts_parts, ts_seen, ts_full;
    double ts_area, ts_ns;
    int zcand;                      /* zskip: test LESS/LEQUAL bez zapisu, można go pominąć */
    int zskipping;                  /* zskip=2: w regs test Z zdjęty dla udowodnionego trójkąta */
    int bgsky;                      /* bgdefer: stan tła (LEQUAL z zapisem Z16, bez mieszania) */
    int bgsafe;                     /* bgdefer: 1 = nieprzezroczysty zapis Z (LESS/LEQUAL),
                                     * 2 = EQUAL; 0 = kończy odroczenie */
    int bgnew;                      /* następne zebrane tło zaczyna się pełnym stanem */
    GLuint bsv[3];                  /* bgdefer: jak sv, dla słów tła w RAM */
    DWORD *bsv_p;
    int unfilled;                   /* glPolygonMode inny niż GL_FILL */
    int hwlines, hwpoints;          /* linie i punkty jako czworokąty w liście */
    DWORD lines, points, qclears;
    DWORD tfactor, bcolor;          /* 0x2D08 (stała GL_CONSTANT) i 0x2D28 (kolor ramki) */
    /* Licznik rysowania przez swrast (log=1): powody i szczegół pierwszego z nich (why). */
    DWORD why, wa, wb, wc;
    struct fbsig {
        GLuint r;
        DWORD why, a, b, c;
        DWORD runs, verts;
        unsigned long long cyc;
    } fb[NFB];
    int nfb, fbcur;
};

/* Szczegół powodu swrast (pierwszy znaleziony), do logu przy log=1. */
enum {
    W_UNITS = 1, W_TARGET, W_TEXMAT, W_ENV, W_COMBINE, W_WRAP, W_FILTER, W_LOAD, W_BLEND,
    W_CONST, W_BORDER, W_N
};
static const char *const why_name[W_N] = {
    "", "jednostki", "cel albo texgen Q", "macierz rzutowa", "tryb glTexEnv", "GL_COMBINE",
    "adresowanie", "filtr", "tekstura nie w karcie", "mieszanie", "dwie różne stałe GL_CONSTANT",
    "dwa różne kolory ramki"
};
#define WHY(h, w, u, A, B, C) ((h)->why = (DWORD)(w) | (DWORD)(u) << 8, (h)->wa = (DWORD)(A), \
                               (h)->wb = (DWORD)(B), (h)->wc = (DWORD)(C))

/* zskip (W2.3, docs/27): dolne granice Z w RAM, jedna siatka na proces (bufor Z okna). */
static struct zbound zb;
static struct {
    double cand, proven, vertex;    /* pole kandydatów, udowodnionych, udowodnionych bez płaszczyzny */
    double tiles;                   /* zskip=1: pole razy udział przechodzących kafelków obrysu */
    double rows;                    /* zskip=1: to samo dla całych wierszy kafelków */
    DWORD tris, proofs, switches;
} zs_cur, zs_all;
static struct zs_sample { DWORD cand, proven, vertex, tiles, rows; } *zs_samples;
static DWORD zs_count;

static DWORD zq_test, zq_pass, zq_parts;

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
    DWORD coff, cpitch, cfmt, zoff = 0, zpitch = 0;

    h->crb = h->zrb = NULL;
    if (!fb || fb->Name != 0 || fb->_NumColorDrawBuffers != 1)
        return;
    c = fb->_ColorDrawBuffers[0];
    z = fb->Attachment[BUFFER_DEPTH].Renderbuffer;
    if (!c || !tgl_vrb_hw(c, &coff, &cpitch) || c->Width != fb->Width || c->Height != fb->Height)
        return;
    if (c->Format != MESA_FORMAT_RGB565 && c->Format != MESA_FORMAT_ARGB8888)
        return;
    h->cpp = c->Format == MESA_FORMAT_RGB565 ? 2 : 4;
    h->dalpha = c->_BaseFormat == GL_RGBA;
    cfmt = h->cpp == 2 ? 0x0C110000u : h->dalpha ? 0x0C330000u : 0x0C320000u;
    /* Bit 29 rejestru 0x2C84 oryginał zapala tylko przy celu 16 bpp (docs/42). */
    h->x84 = h->cpp == 2 ? 0x20000000u : 0;
    if (cpitch > 0x1FFF)                    /* pole pitch w 0x2C54 ma 13 bitów */
        return;
    if (z) {
        if (!tgl_vrb_hw(z, &zoff, &zpitch) || z->Width != fb->Width || z->Height != fb->Height)
            return;
        if (z->Format != MESA_FORMAT_Z16 && z->Format != MESA_FORMAT_Z24_S8)
            return;
        h->zfmt = z->Format == MESA_FORMAT_Z16 ? 0 : 3;
    }
    if (fb->Width > 2047 || fb->Height > 2047)    /* pola prostokąta obcinania mają 11 bitów */
        return;
    h->crb = c;
    h->zrb = z;
    h->W = fb->Width;
    h->H = fb->Height;
    h->mrd = fb->_DepthMaxF > 0 ? 1.0f / fb->_DepthMaxF : 0;
    h->regs[S2C50] = coff;
    h->regs[S2C54] = cpitch | cfmt;
    h->regs[S2C80] = 0x8000u | (h->H & 0x7FFF);
    h->regs[S2C84] = h->x84 | (h->W & 0xFFFF);
    if (z) {
        h->regs[S2C24] = zoff;
        h->regs[S2C28] = (zpitch & 0x1FFF) | 0x2000u | h->zfmt << 16;
    }
    /* Nożyczki: prostokąt obcinania układu (0x2C80 = dół | góra << 16, 0x2C84 = prawa | lewa
     * << 16, prawa i dół poza prostokątem; tak ustawia go ICD Tridenta 6077 dla prostokątów
     * okna). Obejmuje też linie i punkty szersze niż 1 px. */
    h->scis_empty = 0;
    if (ctx->Scissor.Enabled) {
        GLint x0 = MAX2(ctx->Scissor.X, 0);
        GLint x1 = MIN2(ctx->Scissor.X + ctx->Scissor.Width, (GLint)h->W);
        GLint y0 = MAX2(ctx->Scissor.Y, 0);
        GLint y1 = MIN2(ctx->Scissor.Y + ctx->Scissor.Height, (GLint)h->H);
        if (x0 >= x1 || y0 >= y1) {
            h->scis_empty = 1;
        } else {
            h->regs[S2C80] = 0x8000u | (DWORD)(h->H - y0) | (DWORD)(h->H - y1) << 16;
            h->regs[S2C84] = h->x84 | (DWORD)x1 | (DWORD)x0 << 16;
        }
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
    /* Mgła: współczynnik na wierzchołek z tnl (pixel fog wyłączone w swctx.c), w układzie
     * jako alfa koloru zwierciadlanego (tryb 0x10). */
    if (ctx->Fog.Enabled && !TNL_CONTEXT(ctx)->_DoVertexFog)
        r |= F_FOG;
    /* Szablon: tylko bufor 24+8, jedna strona. */
    if (ctx->Stencil._Enabled && (!h->zrb || h->zfmt != 3 || ctx->Stencil._TestTwoSide))
        r |= F_STENCIL;
    if (ctx->Color._LogicOpEnabled)
        r |= F_LOGIC;
    /* Wzorek i wygładzanie wielokątów: swrast. Tryby LINE i POINT rysujemy liniami i punktami
     * w liście, poza przesunięciem Z dla linii i punktów. */
    if (ctx->Polygon.StippleFlag || ctx->Polygon.SmoothFlag)
        r |= F_POLY;
    if ((ctx->Polygon.FrontMode != GL_FILL || ctx->Polygon.BackMode != GL_FILL)
        && (ctx->Polygon.OffsetLine || ctx->Polygon.OffsetPoint))
        r |= F_POLY;
    if (ctx->Light.Enabled && ctx->Light.Model.TwoSide)
        r |= F_TWOSIDE;
    (void)fb;
    if (ctx->FragmentProgram._Enabled || ctx->ATIFragmentShader._Enabled || ctx->Depth.BoundsTest)
        r |= F_PROG;
    return r;
}

/* Współczynnik mieszania; -1: brak odpowiednika. Bity 10-14 to współczynnik koloru, 5-8 alfy
 * (układ liczy je osobno, docs/42), więc glBlendFuncSeparate to złożenie dwóch kodów. Cel bez
 * alfy ma alfę 1: DST_ALPHA to jeden, a ONE_MINUS_DST_ALPHA zero (bez odczytu celu). Wszystkie
 * pary sprawdzone liczbowo w GLBENCH B. */
#define BF_RGB 0x7C00u
#define BF_A   0x01E0u
static int blend_factor(GLenum f, int src, int dalpha)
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
    case GL_DST_ALPHA:              return dalpha ? 0x0C40 : 0x4100;
    case GL_ONE_MINUS_DST_ALPHA:    return dalpha ? 0x4D40 : 0x0000;
    case GL_SRC_ALPHA_SATURATE:     return src ? (dalpha ? 0x1500 : 0x0100) : -1;
    default:                        return -1;
    }
}

static GLuint eval_blend(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;

    if (!(ctx->Color.BlendEnabled & 1))
        return 0;
    if (ctx->Color.BlendEquationRGB != GL_FUNC_ADD
        || blend_factor(ctx->Color.BlendSrcRGB, 1, h->dalpha) < 0
        || blend_factor(ctx->Color.BlendDstRGB, 0, h->dalpha) < 0
        || (h->dalpha && ctx->Color.ColorMask[0][3]
            && (ctx->Color.BlendEquationA != GL_FUNC_ADD
                || blend_factor(ctx->Color.BlendSrcA, 1, 1) < 0
                || blend_factor(ctx->Color.BlendDstA, 0, 1) < 0))) {
        WHY(h, W_BLEND, 0, ctx->Color.BlendEquationRGB, ctx->Color.BlendSrcRGB,
            ctx->Color.BlendDstRGB);
        return F_BLEND;
    }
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

/* Adresowanie; GL_CLAMP_TO_BORDER to obcięcie z bitem ramki (*border = 1). */
static DWORD wrap_code(GLenum w, int *border)
{
    *border = 0;
    switch (w) {
    case GL_REPEAT:             return 1;
    case GL_MIRRORED_REPEAT:    return 2;
    case GL_CLAMP:
    case GL_CLAMP_TO_EDGE:      return 3;
    case GL_CLAMP_TO_BORDER:    *border = 1; return 3;
    default:                    return 0;
    }
}

static inline DWORD f2ub(GLfloat f)
{
    return f <= 0.0f ? 0 : f >= 1.0f ? 255 : (DWORD)IROUND(f * 255.0f);
}

static inline DWORD argb_of(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    return f2ub(a) << 24 | f2ub(r) << 16 | f2ub(g) << 8 | f2ub(b);
}

/* Kolor ramki jak teksel formatu bazowego (GL 2.1, 3.8.8 i tabela 3.21). */
static DWORD border_of(const struct gl_texture_object *obj, GLenum base)
{
    const GLfloat *c = obj->BorderColor.f;

    switch (base) {
    case GL_ALPHA:              return argb_of(0, 0, 0, c[3]);
    case GL_LUMINANCE:          return argb_of(c[0], c[0], c[0], 1);
    case GL_LUMINANCE_ALPHA:    return argb_of(c[0], c[0], c[0], c[3]);
    case GL_INTENSITY:          return argb_of(c[0], c[0], c[0], c[0]);
    case GL_RGB:                return argb_of(c[0], c[1], c[2], 1);
    default:                    return argb_of(c[0], c[1], c[2], c[3]);
    }
}

/*
 * GL_COMBINE (ARB/EXT_texture_env_combine) na kombiner układu (docs/08). Układ ma dwa
 * argumenty na kanał, więc INTERPOLATE tylko z alfą jako trzecim argumentem (operacje
 * BLEND*ALPHA, przy ONE_MINUS_SRC_ALPHA argumenty zamienione). DOT3 i reszta: swrast.
 */
static int comb_src(int u, GLenum src, int alpha)
{
    if (src == GL_TEXTURE0 + (GLenum)u)
        src = GL_TEXTURE;
    switch (src) {
    case GL_TEXTURE:        return 2;
    case GL_CONSTANT:       return 3;
    case GL_PRIMARY_COLOR:  return alpha ? 0 : 1;
    case GL_PREVIOUS:       return u == 0 ? (alpha ? 0 : 1) : (alpha ? 1 : 4);
    default:                return -1;      /* GL_TEXTUREn innej jednostki (crossbar) */
    }
}

/* Pola argumentu k (0 = argument 1, 1 = argument 2) w słowie argumentów jednostki u. */
static DWORD carg(int u, int k, DWORD src, DWORD comp, DWORD alpha)
{
    if (k == 0)
        return u ? src << 13 | comp << 11 | alpha << 12 : src << 12 | comp << 10 | alpha << 11;
    return src << 8 | comp << 6 | alpha << 7;
}

static DWORD aarg(int k, DWORD src, DWORD comp)
{
    return k == 0 ? src << 4 | comp << 3 : src << 1 | comp;
}

/* Jeden kanał (kolor albo alfa). 0: gotowe; inaczej numer przypadku do logu. */
static int comb_chan(int u, const struct gl_tex_env_combine_state *c, int alpha, DWORD *op,
                     DWORD *args, int *konst)
{
    static const DWORD cmod[3] = { C_MOD, C_MOD2X, C_MOD4X }, amod[3] = { A_MOD, A_MOD2X, A_MOD4X };
    GLenum mode = alpha ? c->ModeA : c->ModeRGB;
    GLuint shift = alpha ? c->ScaleShiftA : c->ScaleShiftRGB;
    const GLenum *src = alpha ? c->SourceA : c->SourceRGB;
    const GLenum *opd = alpha ? c->OperandA : c->OperandRGB;
    int a[2] = { 0, 1 }, n = 2, k;
    DWORD o;

    if (shift > 2)
        return 1;
    switch (mode) {
    case GL_REPLACE:
        if (shift)
            return 1;
        o = alpha ? A_SEL1 : C_SEL1;
        n = 1;
        break;
    case GL_MODULATE:
        o = alpha ? amod[shift] : cmod[shift];
        break;
    case GL_ADD:
        if (shift)
            return 1;
        o = alpha ? A_ADD : C_ADD;
        break;
    case GL_ADD_SIGNED:
        if (shift > 1)
            return 1;
        o = alpha ? (shift ? A_ADDS2X : A_ADDS) : (shift ? C_ADDS2X : C_ADDS);
        break;
    case GL_SUBTRACT:
        if (shift)
            return 1;
        o = alpha ? A_SUB : C_SUB;
        break;
    case GL_INTERPOLATE: {
        GLenum s2 = src[2] == GL_TEXTURE0 + (GLenum)u ? GL_TEXTURE : src[2];
        if (shift)
            return 1;
        if (opd[2] == GL_ONE_MINUS_SRC_ALPHA)
            a[0] = 1, a[1] = 0;
        else if (opd[2] != GL_SRC_ALPHA)
            return 2;                           /* interpolacja kolorem */
        switch (s2) {
        case GL_PRIMARY_COLOR:  o = alpha ? A_BDA : C_BDA; break;
        case GL_TEXTURE:        o = alpha ? A_BTA : C_BTA; break;
        case GL_CONSTANT:       o = alpha ? A_BFA : C_BFA; *konst = 1; break;
        case GL_PREVIOUS:       o = u ? (alpha ? A_BCA : C_BCA) : (alpha ? A_BDA : C_BDA); break;
        default:                return 3;
        }
        break;
    }
    default:
        return 4;                               /* DOT3 i rozszerzenia NV/ATI */
    }
    *op = o;
    *args = 0;
    for (k = 0; k < 2; k++) {
        int i = a[k < n ? k : 0], sc = comb_src(u, src[i], alpha);
        GLenum d = opd[i];
        if (sc < 0)
            return 5;
        if (sc == 3)
            *konst = 1;
        if (alpha)
            *args |= aarg(k, (DWORD)sc, d == GL_ONE_MINUS_SRC_ALPHA);
        else
            *args |= carg(u, k, (DWORD)sc, d == GL_ONE_MINUS_SRC_COLOR || d == GL_ONE_MINUS_SRC_ALPHA,
                          d == GL_SRC_ALPHA || d == GL_ONE_MINUS_SRC_ALPHA);
    }
    return 0;
}

/* Jednostka tekstur gotowa dla układu. */
struct tunit {
    const struct hwtex_info *ti;
    DWORD cop, aop, wrap, filt;     /* filt: filtry pomniejszania i powiększania (0x2D30) */
    DWORD arg;                      /* argumenty koloru i alfy (0x2D04/0x2D14 bity 0-15) */
    int comb;                       /* GL_COMBINE */
    int konst;                      /* używa stałej GL_CONSTANT (0x2D08) */
    int bord;                       /* ramka: bit 0 U, bit 1 V */
    DWORD kcolor, bcolor;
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
    GLenum base;
    int bs, bt;

    if (tu->_ReallyEnabled != TEXTURE_2D_BIT || !obj || (tu->TexGenEnabled & Q_BIT)) {
        WHY(h, W_TARGET, u, tu->_ReallyEnabled, tu->TexGenEnabled, 0);
        return F_TEX;
    }
    if (ctx->Texture._TexMatEnabled & ENABLE_TEXMAT(u)) {
        m = ctx->TextureMatrixStack[u].Top->m;
        if (m[3] != 0 || m[7] != 0 || m[11] != 0 || m[15] != 1) {
            WHY(h, W_TEXMAT, u, 0, 0, 0);
            return F_TEX;                   /* współrzędne rzutowe */
        }
    }
    img = obj->Image[0][obj->BaseLevel];
    if (!img) {
        WHY(h, W_LOAD, u, 0, 0, 0);
        return F_TEX;
    }
    /* Tekstury z paletą: hwtex.c zamienia indeksy na kolory palety; tryby liczy się jak dla
     * RGBA (tak robi Mesa, texstate.c). */
    base = img->_BaseFormat == GL_COLOR_INDEX ? GL_RGBA : img->_BaseFormat;
    t->arg = u ? 0x4422u : 0x2120u;
    t->comb = t->konst = 0;
    t->kcolor = argb_of(tu->EnvColor[0], tu->EnvColor[1], tu->EnvColor[2], tu->EnvColor[3]);
    if (tu->EnvMode == GL_COMBINE) {
        const struct gl_tex_env_combine_state *c = &tu->Combine;
        DWORD ca = 0, aa = 0;
        int e = comb_chan(u, c, 0, &t->cop, &ca, &t->konst);
        if (!e)
            e = 8 + comb_chan(u, c, 1, &t->aop, &aa, &t->konst);
        if (e && e != 8) {
            WHY(h, W_COMBINE, u, (c->ModeRGB & 0xFFFFu) << 16 | (c->ModeA & 0xFFFFu),
                (DWORD)e << 24 | c->ScaleShiftRGB << 20 | c->ScaleShiftA << 16 | (base & 0xFFFFu),
                (c->SourceRGB[2] & 0xFFFFu) << 16 | (c->OperandRGB[2] & 0xFFFFu));
            return F_TEX;
        }
        t->arg = ca | aa;
        t->comb = 1;
    } else if (!env_ops(tu->EnvMode, base, &t->cop, &t->aop)) {
        WHY(h, W_ENV, u, tu->EnvMode, base, 0);
        return F_TEX;
    }
    ws = wrap_code(obj->WrapS, &bs);
    wt = wrap_code(obj->WrapT, &bt);
    if (!ws || !wt) {
        WHY(h, W_WRAP, u, obj->WrapS, obj->WrapT, 0);
        return F_TEX;
    }
    t->wrap = ws | wt << 3;
    t->bord = bs | bt << 1;
    t->bcolor = t->bord ? border_of(obj, base) : 0;
    t->filt = obj->MagFilter == GL_LINEAR ? 0x2400u : 0;
    switch (obj->MinFilter) {
    case GL_NEAREST:                t->mip = 0; break;
    case GL_LINEAR:                 t->mip = 0; t->filt |= 0x90000u; break;
    case GL_NEAREST_MIPMAP_NEAREST: t->mip = 1; break;
    case GL_LINEAR_MIPMAP_NEAREST:  t->mip = 1; t->filt |= 0x90000u; break;
    case GL_NEAREST_MIPMAP_LINEAR:  t->mip = 2; break;
    case GL_LINEAR_MIPMAP_LINEAR:   t->mip = 2; t->filt |= 0x90000u; break;
    default:
        WHY(h, W_FILTER, u, obj->MinFilter, 0, 0);
        return F_TEX;
    }
    {
        CPX_BEGIN(tv);
        t->ti = hwtex_validate(ctx, obj, ctx->Texture.Unit[1-u]._Current);
        CPX_END(tv, CPX_TEXVAL);
    }
    if (!t->ti) {
        WHY(h, W_LOAD, u, img->TexFormat, img->Width, img->Height);
        return F_TEX;
    }
    t->nslot = t->mip ? t->ti->nlev : 1;
    bias = tu->LodBias + obj->LodBias;
    /* Układ liczy log2 skali z liniowym przybliżeniem mantysy: zaniża lambda o 0-0,086
     * (GLBENCH m, docs/09) i bierze dokładniejszy poziom niż OpenGL. +3/32 zrównuje progi
     * wyboru poziomu z regułą GL (round(lambda)); przy mieszaniu dwóch poziomów +2/32
     * daje najmniejszy średni błąd. */
    if (tgl_cfg.lodfix && t->mip)
        bias += t->mip == 1 ? 3.0f / 32 : 2.0f / 32;
    bias = bias < -16.0f ? -16.0f : bias > 15.9f ? 15.9f : bias;
    /* Bez filtra mipmap pole przesunięcia wybiera gniazdo (jednostka 1, docs/38), więc jak
     * oryginał wysyłamy je tylko z mipmapami. */
    t->bias = t->mip ? (DWORD)IROUND(bias * 32.0f) & 0x3FFu : 0;
    h->tobj[u] = obj;
    return 0;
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
        /* Układ ma 10 gniazd poziomów na obie jednostki. Obcięte poziomy mogą być osiągalne
         * (MaxLod domyślnie 1000): obraz różni się wtedy przy bardzo małych pomniejszeniach.
         * Rysowanie programowe dla każdej dużej tekstury byłoby zbyt kosztowne, więc tylko
         * ślad w logu (docs/27, W1). */
        static int logged;
        if (logged < 4 && (h->tobj[0]->MaxLod >= (GLfloat)n0
                           || (n1 && h->tobj[1]->MaxLod >= (GLfloat)n1))) {
            logged++;
            tgl_log("hwtri: łańcuch mipmap obcięty do %d gniazd (jednostki %d + %d)", NSLOT, n0, n1);
        }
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
    for (s = last1 + 1; s < NSLOT + 2; s++) {
        pitch[s] = 0x2000u;
        wd[s] = ht[s] = 0;
    }
    for (s = 0; s <= last1; s++) {
        const struct hwtex_info *ti = t[s >= first1].ti;
        int i = s >= first1 ? s - first1 : s;
        addr[s] = ti->off[i];
        pitch[s] = ti->pitch[i] | (dual && s >= last0 ? 0 : 0x2000u);
        wd[s] = ti->wd[i];
        ht[s] = ti->ht[i];
    }

    r2d00 = t[0].wrap | t[0].ti->code << 10 | t[0].aop << 18;
    r2d38 = (dual ? (DWORD)first1 << 24 : 0)
          | (dual && (t[1].bord & 1) ? 0x8000u : 0) | (dual && (t[1].bord & 2) ? 0x4000u : 0);
    r2dc8 = t[0].ti->lw << 28 | t[0].ti->lh << 20 | 0xFFu;
    if (dual)
        r2dc8 |= t[1].ti->lw << 24 | t[1].ti->lh << 16;
    r2dd8 = dual ? t[1].ti->scale : t[0].ti->scale;
    /* Pamięć tekstury (0 karta, 2 AGP): jednostka 0 w 0x2D0C bity 11-12, jednostka 1 w 0x2D04
     * bity 14-15 (pola argumentów jednostki 0 kończą się na bicie 13; docs/09). */
    r2d0c = 0x30000000u | (dual ? t[1].ti->code << 2 : 0) | t[0].ti->mem << 11;
    r2d10 = 0xC0000400u | (dual ? t[1].aop << 16 : 0)
          | ((t[0].bord & 1) ? 0x8000u : 0) | ((t[0].bord & 2) ? 0x4000u : 0);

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
    tb_put(h, 0x2DD4, t[0].ti->scale);
    tb_put(h, 0x2DD8, r2dd8);
    tb_put(h, 0x2D30, (DWORD)last0 << 28 | t[0].mip << 24 | t[0].filt | t[0].bias);
    tb_put(h, 0x2D04, t[0].cop << 16 | t[0].arg | (dual ? t[1].ti->mem << 14 : 0));
    tb_put(h, 0x2D08, h->tfactor);
    tb_put(h, 0x2D0C, r2d0c);
    tb_put(h, 0x2D10, r2d10);
    tb_put(h, 0x2D28, h->bcolor);
    if (!dual)
        return;
    r2d00 = t[1].wrap | t[0].ti->code << 10 | t[0].aop << 18 | 0x80u;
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
    /* Bity 0-9 jak w oryginale: z filtrem mipmap przesunięcie LOD jednostki 1 (jak 0x2D30;
     * pierwsze gniazdo daje wtedy 0x2D38 bity 24-27), bez mipmap numer gniazda w bitach 5-9.
     * first1 << 5 przy mipmapach działało jak przesunięcie LOD o first1 poziomów (docs/38). */
    tb_put(h, 0x2D34, (DWORD)last1 << 28 | t[1].mip << 24 | t[1].filt
                      | (t[1].mip ? t[1].bias : (DWORD)first1 << 5));
    tb_put(h, 0x2D00, r2d00);
    tb_put(h, 0x2D10, r2d10);
    tb_put(h, 0x2D14, t[1].cop << 16 | t[1].arg);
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
    h->alpha = NULL;
    if (!en)
        return 0;
    if (!(en & 1) || (en & ~3u)) {
        WHY(h, W_UNITS, 0, en, 0, 0);
        return F_TEX;
    }
    for (u = 0; u < ((en & 2) ? 2 : 1); u++) {
        r = eval_unit(h, u, &t[u]);
        if (r) {
            h->tobj[0] = h->tobj[1] = NULL;
            return r;
        }
    }
    h->units = (en & 2) ? 2 : 1;
    /* Stała i kolor ramki są w układzie jedne dla obu jednostek. Zajętość stałej osobno:
     * 0xFFFFFFFF to też zwykła biała stała (docs/13 §4, docs/27). */
    h->tfactor = 0xFFFFFFFFu;
    h->bcolor = 0;
    for (u = 0; u < h->units; u++) {
        if (t[u].konst) {
            if (u && t[0].konst && h->tfactor != t[u].kcolor) {
                WHY(h, W_CONST, u, h->tfactor, t[u].kcolor, 0);
                h->tobj[0] = h->tobj[1] = NULL;
                return F_TEX;
            }
            h->tfactor = t[u].kcolor;
        }
        if (t[u].bord) {
            if (u && t[0].bord && h->bcolor != t[u].bcolor) {
                WHY(h, W_BORDER, u, h->bcolor, t[u].bcolor, 0);
                h->tobj[0] = h->tobj[1] = NULL;
                return F_TEX;
            }
            h->bcolor = t[u].bcolor;
        }
    }
    /* acut: alfa jednostki 0 = tekstura razy diffuse albo diffuse (tylko tryby glTexEnv). */
    h->aop0 = t[0].comb ? 0 : t[0].aop;
    if (tgl_cfg.coverage == 2 && h->units == 1 && !t[0].bias
        && (t[0].aop == A_MOD || t[0].aop == A_SEL1)
        && h->tobj[0]->MinLod <= 0 && h->tobj[0]->MaxLod >= 0)
        h->corners = hwtex_corners(h->tobj[0]);
    if (tgl_cfg.alphaclip && h->units == 1 && (h->aop0 == A_MOD || h->aop0 == A_SEL1)
        && t[0].bias <= 3 && !t[0].bord && h->tobj[0]->MinLod <= 0 && h->tobj[0]->MaxLod >= 0) {
        h->alpha = hwtex_alpha_bounds(h->tobj[0]);
        h->alpha_mip = t[0].mip != 0;
    }
    if (tgl_cfg.coverage == 4 || h->units <= tgl_cfg.texstrip) {
        h->ts_ready = h->ts_big = 0;
        for (u = 0; u < h->units; u++) {
            h->ts_in[u].lw = (BYTE)t[u].ti->lw;
            h->ts_in[u].lh = (BYTE)t[u].ti->lh;
            h->ts_in[u].mip = (BYTE)t[u].mip;
            h->ts_in[u].nlev = (BYTE)t[u].nslot;
            h->ts_in[u].bias = t[u].bias;
            h->ts_big |= !ts_fits(t[u].ti->lw, t[u].ti->lh, h->units);
        }
    }
    build_tex_block(h, t);
    return 0;
}

/* Operacja szablonu GL na kod układu (docs/08). */
static DWORD stencil_op(GLenum op)
{
    switch (op) {
    case GL_ZERO:           return 1;
    case GL_REPLACE:        return 2;
    case GL_INCR:           return 3;
    case GL_DECR:           return 4;
    case GL_INVERT:         return 5;
    case GL_INCR_WRAP_EXT:  return 6;
    case GL_DECR_WRAP_EXT:  return 7;
    default:                return 0;   /* GL_KEEP */
    }
}

/* Maska zapisu koloru (0x2C94): bity jak w ARGB 8888 niezależnie od formatu celu (zmierzone
 * na celu 565 w GLBENCH x: maska 0xF800 zapisała zielony, nie czerwony). Alfa celu, który jej
 * nie ma, zawsze zapisywana: pełna maska to zapis całego piksela bez odczytu. */
static DWORD color_mask(const struct hwtri *h, const GLubyte *m, DWORD *en, DWORD *c3c)
{
    DWORD rgb = (m[0] ? 0x00FF0000u : 0) | (m[1] ? 0x0000FF00u : 0) | (m[2] ? 0x000000FFu : 0);

    if (!h->dalpha || (m[3] && rgb) || (!m[3] && !rgb))
        return rgb | (m[3] || !h->dalpha ? 0xFF000000u : 0);
    /* Samo RGB albo sama alfa: maska 0x2C94 tego nie robi (0x00FFFFFF zeruje alfę, 0xFF000000 nic
     * nie zapisuje), zachowuje je mieszanie z osobną parą zero, jeden. */
    *en |= EN_BLEND;
    if (rgb) {
        *c3c = (*c3c & (BF_RGB << 16 | BF_RGB)) | (0x4100u & BF_A);
        return rgb | 0xFF000000u;
    }
    *c3c = (*c3c & (BF_A << 16 | BF_A)) | (0x4100u & BF_RGB);
    return 0xFFFFFFFFu;
}

#ifdef TGL_WORLD_PROBE
#include "../tools/tecra/q3/worldprobe.inc"
#endif

static void eval_regs(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    DWORD en = EN_BASE, c00 = 0x10;
    int ztest = ctx->Depth.Test && h->zrb;
    int stencil = ctx->Stencil._Enabled;

    if (tgl_cfg.dither && ctx->Color.DitherFlag && h->cpp == 2)
        en |= EN_DITHER;
    if (ztest) {
        en |= EN_ZTEST;
        if (ctx->Depth.Mask)
            en |= EN_ZWRITE;
        h->regs[S2C28] = (h->regs[S2C28] & 0x1FFFFFFFu) | (DWORD)(ctx->Depth.Func - GL_NEVER) << 29;
    } else if (tgl_cfg.zalways && h->zrb) {
        /* Próba (G5): test Z ALWAYS bez zapisu zamiast wyłączonego testu, obraz bez zmian. */
        en |= EN_ZTEST;
        h->regs[S2C28] = (h->regs[S2C28] & 0x1FFFFFFFu) | 7u << 29;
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
        if (tgl_cfg.alphazero && !(en & (EN_ZWRITE | EN_ATEST | EN_DITHER)) && !stencil
            && ctx->Color.BlendSrcRGB == GL_SRC_ALPHA
            && (ctx->Color.BlendDstRGB == GL_ONE_MINUS_SRC_ALPHA
                || ctx->Color.BlendDstRGB == GL_ONE)
            && (!h->dalpha || !ctx->Color.ColorMask[0][3]
                || ctx->Color.BlendDstA == GL_ONE_MINUS_SRC_ALPHA
                || ctx->Color.BlendDstA == GL_ONE)) {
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
        h->regs[S2C3C] = (DWORD)blend_factor(ctx->Color.BlendSrcRGB, 1, h->dalpha) << 16
                       | (DWORD)blend_factor(ctx->Color.BlendDstRGB, 0, h->dalpha);
        if (h->dalpha && ctx->Color.ColorMask[0][3])
            h->regs[S2C3C] = (h->regs[S2C3C] & (BF_RGB << 16 | BF_RGB))
                           | ((DWORD)blend_factor(ctx->Color.BlendSrcA, 1, 1) & BF_A) << 16
                           | ((DWORD)blend_factor(ctx->Color.BlendDstA, 0, 1) & BF_A);
    }
    h->regs[S2C94] = 0xFFFFFFFFu;
    if (*(const DWORD *)ctx->Color.ColorMask[0] != 0xFFFFFFFFu)     /* 4 bajty 0 albo 0xFF */
        h->regs[S2C94] = color_mask(h, ctx->Color.ColorMask[0], &en, &h->regs[S2C3C]);
    if (h->units >= 1)
        en |= EN_TEX0;
    if (h->units == 2)
        en |= EN_TEX1;
    if (ctx->Fog.Enabled) {
        GLubyte c[3];
        CLAMPED_FLOAT_TO_UBYTE(c[0], ctx->Fog.Color[0]);
        CLAMPED_FLOAT_TO_UBYTE(c[1], ctx->Fog.Color[1]);
        CLAMPED_FLOAT_TO_UBYTE(c[2], ctx->Fog.Color[2]);
        en |= EN_FOG;
        h->regs[S2C08] = 0x10;              /* mgła z wierzchołka */
        h->regs[S2C0C] = (DWORD)c[0] << 16 | (DWORD)c[1] << 8 | c[2];
        h->opt = 1;
    }
    if (ctx->_TriangleCaps & DD_SEPARATE_SPECULAR)
        en |= EN_SPEC;
    if (stencil) {
        GLint ref = CLAMP(ctx->Stencil.Ref[0], 0, 255);
        c00 |= C00_STENCIL;
        h->regs[S2C60] = ctx->Stencil.WriteMask[0] & 0xFF;
        h->regs[S2C64] = ctx->Stencil.ValueMask[0] & 0xFF;
        h->regs[S2C68] = (DWORD)ref;
        h->regs[S2C6C] = h->regs[S2C24];
        /* Bity 0-15: pitch bufora szablonu (w G1 0x400 przy buforze 256 × 4 bajty). */
        h->regs[S2C70] = (DWORD)(ctx->Stencil.Function[0] - GL_NEVER) << 25
                       | stencil_op(ctx->Stencil.FailFunc[0]) << 22
                       | stencil_op(ctx->Stencil.ZFailFunc[0]) << 19
                       | stencil_op(ctx->Stencil.ZPassFunc[0]) << 16
                       | (h->regs[S2C28] & 0x1FFF);
        h->opt = 1;
    }
    h->regs[S2C00] = c00;
#ifdef TGL_WORLD_PROBE
    en = world_probe(h, en);
#endif
    h->regs[S2C04] = en;
    h->regs[S2C2C] = 0x70000000u;
    h->regs[S2C30] = 0;
    h->regs[S2C38] = 0;
    h->unfilled = ctx->Polygon.FrontMode != GL_FILL || ctx->Polygon.BackMode != GL_FILL;
    h->hwlines = !ctx->Line.SmoothFlag && !ctx->Line.StippleFlag;
    h->hwpoints = !ctx->Point.PointSprite;
}

/*
 * Plastry Z (zslice, docs/42). Pełny Clear Z24S8 kosztuje układ tyle co cała warstwa koloru, więc
 * zamiast czyścić bufor przesuwamy zakres Z okna do coraz bliższego plastra bufora i czyścimy
 * raz na zslice klatek. Wszystko, co zostało z poprzednich klatek, leży wtedy dalej niż bieżący
 * plaster i zachowuje się jak Z = 1. Wartości niżej to sumy potęg dwójki, więc Z okna 1 daje
 * dokładnie ztop. 1: odwzorowanie się zmieniło i vp trzeba policzyć na nowo.
 */
static struct {
    int stop;                       /* program nie nadaje się do plastrów (zmap_settle) */
    DWORD skips, settles;           /* pominięte czyszczenia, dorównania do dokładnej 1 */
} zm;

static int zmap_sync(struct hwtri *h)
{
    static const struct tgl_zmap whole;
    const struct tgl_zmap *m = h->zrb && h->zfmt == 3 ? tgl_vrb_zmap(h->zrb) : &whole;

    if (h->zinv != 0 && m->k == h->zmap.k && m->n == h->zmap.n)
        return 0;
    h->zmap = *m;
    h->ztop = 1.0f - (GLfloat)m->n / (GLfloat)(1 << m->k);
    h->zinv = m->k ? (GLfloat)(TGL_ZGAP - 1) / (GLfloat)(TGL_ZGAP << m->k) : 1.0f;
    h->zbase = h->ztop - h->zinv;
    h->bgtop = h->ztop * 65535.0f;
    h->bgslack = (GLfloat)(ZB_MARGIN + 1) / (GLfloat)(1 << m->k);
    h->bgcut = (h->bgtop - h->bgslack - (GLfloat)((int)(ZB_GWRITE / 256) + 1)) / 65535.0f;
    return 1;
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
    if (tgl_cfg.zslice) {
        zmap_sync(h);
        h->vp[MAT_SZ] *= h->zinv;
        h->vp[MAT_TZ] = h->zbase + h->vp[MAT_TZ] * h->zinv;
    }
    h->vp[15] = 1.0f;
}

/* ------------------------------------------------------------- lista */

static DWORD *emit_state(struct hwtri *h, DWORD *p)
{
    int full = (tgl_list.fresh & TGL_LIST_NEW) || tgl_list.owner != h;
    int off = tgl_list.fresh & TGL_LIST_2D, first = 0;
    int i, n = h->opt ? NSTATE : NBASE;
    int alone = !(tgl_list.fresh & TGL_LIST_NEW) && tgl_list.lone;
    DWORD *start = p;

    tgl_prof_mark();
    if (tgl_list.p2d) {             /* pierwsza zmiana stanu po operacjach 2D (hw.c, tgl_list_room_2d) */
        first = p == tgl_list.p2d;
        if (p == tgl_list.p2d + 1 + 3 * tgl_list.tri_vw)
            alone = 1;
        tgl_list.p2d = NULL;
    }
    tgl_list.lone = 0;

    h->run.next = NULL;             /* także gdy wracamy do tego samego adresu listy */
    for (i = 0; i < n; i++)
        if (full || h->sent[i] != h->regs[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = h->regs[i];
            h->sent[i] = h->regs[i];
        }
    if (h->ntb) {
        int same = !full && h->ntb == h->sent_ntb && !memcmp(h->tb, h->sent_tb, h->ntb * sizeof h->tb[0]);
        if (same && h->sent_copies != tgl_tex_copies) {
            tgl_n2d_stale++;                /* nowa treść pod tymi samymi rejestrami (tgl.h) */
            same = !tgl_cfg.sync2d;
        }
        h->sent_copies = tgl_tex_copies;
        if (!same) {
            for (i = 0; i < h->ntb; i++) {
                *p++ = REG(h->tb[i][0]);
                *p++ = h->tb[i][1];
            }
            memcpy(h->sent_tb, h->tb, h->ntb * sizeof h->tb[0]);
            h->sent_ntb = h->ntb;
            h->texblocks++;
        }
    }
    if (full || h->sent_fmt != h->fmt) {
        *p++ = h->fmt;
        h->sent_fmt = h->fmt;
    }
    if (alone && p != start)
        tgl_n2d_alone++;
    tgl_list.fresh = 0;
    tgl_list.owner = h;
    tgl_list.tri_cmd = h->cmd;
    tgl_list.tri_vw = h->vw;
    tgl_list.tri_w = (int)h->W;
    h->dirty = 0;
    /* Nowa lista i każda zmiana stanu przechodzą tędy. Do następnego
     * opróżnienia kolejne trójkąty używają tych samych tekstur. */
    if (h->tobj[0]) {
        hwtex_used(h->tobj[0]);
        if (h->tobj[1])
            hwtex_used(h->tobj[1]);
    }
    if (off)
        p = tgl_off_tri(p, h->cmd, h->vw, (int)h->W);
    if (first)
        tgl_list.p2d = p;           /* tu zacznie się pierwszy trójkąt */
    return p;
}

/* frontsort. Miejsce w AGP rezerwujemy od razu (tgl_list.p i epoki tekstur
 * działają normalnie), ale słowa kolejnych grup składamy w RAM. Przed każdym
 * uruchomieniem listy wypełniamy rezerwację w jednym przebiegu, bez odczytów
 * AGP. Jedna kolejka na listę, pod tą samą ochroną tgl_list_take. */
#define FRONT_WORDS 32768
static struct {
    DWORD *dst;
    struct hwtri *owner;
    DWORD color, depth;
    DWORD words[FRONT_WORDS];
    struct front_box boxes[FRONT_MAX];
    unsigned count, used;
    DWORD groups, moved;
} fq;

/* Listy odebrane (hw.c, list_sink): zebrane grupy przepadają, cel w AGP nie jest już nasz. */
void hwtri_front_discard(void)
{
    fq.count = fq.used = 0;
}

void hwtri_front_flush(void)
{
    unsigned order[FRONT_MAX], i;
    DWORD *dst = fq.dst;
    if (!fq.count)
        return;
    fq.moved += front_order(fq.boxes, fq.count, order);
    fq.groups += fq.count;
    for (i = 0; i < fq.count; i++) {
        const struct front_box *b = &fq.boxes[order[i]];
        unsigned n = b->end - b->begin;
        memcpy(dst, fq.words + b->begin, n * sizeof(DWORD));
        dst += n;
    }
    fq.count = fq.used = 0;
}

static int front_ok(struct hwtri *h, const struct vertex_buffer *vb)
{
    GLcontext *ctx = h->ctx;
    DWORD en = h->regs[S2C04];
    unsigned i;
    if (h->units != 2 || h->opt || h->unfilled || h->zfmt != 0
        || (tgl_cfg.sync2d && h->spec)      /* jedna długość wierzchołka we wszystkich grupach (tri_vw) */
        || (en & (EN_BLEND | EN_ATEST | EN_ZWRITE | EN_ZTEST)) != (EN_ZWRITE | EN_ZTEST)
        || (h->regs[S2C00] & C00_STENCIL) || ctx->Polygon.OffsetFill
        || ctx->Depth.Func != GL_LEQUAL || h->regs[S2C94] != 0xffffffffu)
        return 0;
    for (i = 0; i < vb->PrimitiveCount; i++)
        if (vb->Primitive[i].mode < GL_TRIANGLES || vb->Primitive[i].mode > GL_POLYGON)
            return 0;
    return 1;
}

static DWORD *front_reserve(struct hwtri *h, const GLfloat *a, const GLfloat *b, const GLfloat *c)
{
    struct front_box *box;
    DWORD *p;
    DWORD need = 2 * (NSTATE + h->ntb) + 2 + 3 * h->vw;
    if (fq.count && (fq.dst + fq.used != tgl_list.p || fq.used + need > FRONT_WORDS
                     || fq.owner != h || fq.color != h->regs[S2C50] || fq.depth != h->regs[S2C24]
                     || (h->front_first && fq.count == FRONT_MAX)))
        hwtri_front_flush();
    if ((DWORD)(tgl_list.end - tgl_list.p) < need)
        tgl_list_room(need);        /* może opróżnić fq i zmienić odcinek */
    p = fq.words + fq.used;
    if (!fq.count || h->front_first) {
        if (!fq.count) {
            fq.dst = tgl_list.p;
            fq.owner = h;
            fq.color = h->regs[S2C50];
            fq.depth = h->regs[S2C24];
        }
        box = &fq.boxes[fq.count++];
        box->begin = fq.used;
        memcpy(box->lo, a, sizeof box->lo);
        memcpy(box->hi, a, sizeof box->hi);
        h->front_first = 0;
        h->sv_p = NULL;
        /* Każda grupa jest samodzielna. Po sortowaniu nie znamy stanu
         * końcowego, więc następny zwykły reserve też wyśle pełny stan. */
        tgl_list.owner = NULL;
        tgl_list.p2d = NULL;
        p = emit_state(h, p);
        tgl_list.owner = NULL;
    } else {
        box = &fq.boxes[fq.count-1];
        front_extend(box, a);
    }
    front_extend(box, b);
    front_extend(box, c);
    return p;
}

static inline void tri_commit(struct hwtri *h, DWORD *end)
{
    if (RARE(h->front)) {
        fq.boxes[fq.count-1].end = fq.used = (unsigned)(end - fq.words);
        tgl_list.p = fq.dst + fq.used;
    } else {
        tgl_list.p = end;
    }
}

/* Pełny stan po zmianie odcinka ma najwyżej NSTATE + TB_MAX zapisów
 * po dwa słowa i jedno słowo formatu. Próg 1 KB mieści stan i trójkąt. */
static inline DWORD *reserve(struct hwtri *h, DWORD words)
{
    int dirty = tgl_list.fresh || tgl_list.owner != h || h->dirty;
    DWORD needed = words + (dirty ? 2 * (NSTATE + h->ntb) + 1 : 0)
                   + (RARE(tgl_list.fresh & TGL_LIST_2D) ? TGL_OFF_MAX : 0);

    if (RARE(needed > (DWORD)(tgl_list.end - tgl_list.p)))
        tgl_list_room(needed);
    if (RARE(tgl_list.fresh || tgl_list.owner != h || h->dirty))
        tgl_list.p = emit_state(h, tgl_list.p);
    return tgl_list.p;
}

/* ------------------------------------------------------------- zskip */

static inline struct zb_rect zs_rect(const struct hwtri *h)
{
    struct zb_rect r;
    DWORD sx = h->regs[S2C84], sy = h->regs[S2C80];
    r.l = (int)((sx >> 16) & 0x1FFF);
    r.r = (int)(sx & 0xFFFF);
    r.t = (int)((sy >> 16) & 0x7FFF);
    r.b = (int)(sy & 0x7FFF);
    return r;
}

/* Przed prymitywem, który nie przeszedł przez dowód: test Z z powrotem w stanie. */
static inline void zs_restore(struct hwtri *h)
{
    if (h->zskipping) {
        h->zskipping = 0;
        h->regs[S2C04] |= EN_ZTEST;
        h->dirty = 1;
    }
}

/* Zapis Z (śledzenie granic) albo dowód dla trójkąta bez zapisu. */
static void __attribute__((noinline)) zs_tri(struct hwtri *h, const GLfloat *v0, const GLfloat *v1,
                                             const GLfloat *v2, GLfloat cc)
{
    GLcontext *ctx = h->ctx;
    struct zb_rect r = zs_rect(h);
    DWORD en = h->regs[S2C04];
    int proven;

    zb_sync(&zb, h->zrb, h->W, h->H, tgl_surf_lost_gen);
    if ((en & (EN_ZTEST | EN_ZWRITE)) == (EN_ZTEST | EN_ZWRITE)) {
        if (ctx->Polygon.OffsetFill) {
            GLfloat lx = MIN2(MIN2(v0[0], v1[0]), v2[0]), hx = MAX2(MAX2(v0[0], v1[0]), v2[0]);
            GLfloat ly = MIN2(MIN2(v0[1], v1[1]), v2[1]), hy = MAX2(MAX2(v0[1], v1[1]), v2[1]);
            zb_write_box(&zb, lx, ly, hx, hy, 0.0f, &r);
        } else if (tgl_cfg.zskip >= 4) {
            zb_band_write(&zb, v0, v1, v2, &r);
        } else
            zb_write_tri(&zb, v0, v1, v2, &r, 1);
        return;
    }
    if (tgl_cfg.zskip >= 4)
        return;                             /* dowód dopiero po zawężeniu nożyczek */
    if (!h->zcand) {
        zs_restore(h);
        return;
    }
    proven = zb_proves(&zb, v0, v1, v2, &r, ctx->Depth.Func == GL_LESS, 1);
    zs_cur.tris++;
    zs_cur.cand += FABSF(cc) * 0.5f;
    if (proven) {
        zs_cur.proofs++;
        zs_cur.proven += FABSF(cc) * 0.5f;
        zs_cur.tiles += FABSF(cc) * 0.5f;
        zs_cur.rows += FABSF(cc) * 0.5f;
        if (tgl_cfg.zskip == 1 && zb_proves(&zb, v0, v1, v2, &r, ctx->Depth.Func == GL_LESS, 0))
            zs_cur.vertex += FABSF(cc) * 0.5f;
    } else if (tgl_cfg.zskip == 1) {
        unsigned pass, rows, total;
        zb_count(&zb, v0, v1, v2, &r, ctx->Depth.Func == GL_LESS, &pass, &rows, &total);
        if (total) {
            zs_cur.tiles += FABSF(cc) * 0.5f * pass / total;
            zs_cur.rows += FABSF(cc) * 0.5f * rows / total;
        }
    }
    if (tgl_cfg.zskip >= 2 && proven != h->zskipping) {
        h->zskipping = proven;
        if (proven)
            h->regs[S2C04] &= ~EN_ZTEST;
        else
            h->regs[S2C04] |= EN_ZTEST;
        h->dirty = 1;
        zs_cur.switches++;
    }
}

void hwtri_zskip_frame(void)
{
    if (tgl_cfg.zskip >= 4)
        return;
    if (!zs_samples)
        zs_samples = calloc(FRAME_SAMPLES, sizeof *zs_samples);
    if (zs_samples && zs_count < FRAME_SAMPLES) {
        zs_samples[zs_count].cand = (DWORD)zs_cur.cand;
        zs_samples[zs_count].proven = (DWORD)zs_cur.proven;
        zs_samples[zs_count].vertex = (DWORD)zs_cur.vertex;
        zs_samples[zs_count].tiles = (DWORD)zs_cur.tiles;
        zs_samples[zs_count].rows = (DWORD)zs_cur.rows;
        zs_count++;
    }
    zs_all.cand += zs_cur.cand;
    zs_all.proven += zs_cur.proven;
    zs_all.vertex += zs_cur.vertex;
    zs_all.tiles += zs_cur.tiles;
    zs_all.rows += zs_cur.rows;
    zs_all.tris += zs_cur.tris;
    zs_all.proofs += zs_cur.proofs;
    zs_all.switches += zs_cur.switches;
    memset(&zs_cur, 0, sizeof zs_cur);
}

/* zskip=3: co 16. klatkę przy stojącym układzie porównanie granic z buforem Z16 w karcie.
 * Granica większa od najmniejszej wartości w kafelku to błąd śledzenia zapisów. */
static DWORD zc_checks, zc_tiles, zc_bad, zc_logged;

void hwtri_zskip_check(GLcontext *ctx)
{
    static DWORD frame;
    static unsigned short row[ZB_SIDE * ZB_TILE];
    struct hwtri *h = H_(ctx);
    unsigned short tmin[ZB_SIDE];
    unsigned tx, ty, r, x;

    frame++;
    if (!h || !h->zrb || h->zfmt != 0 || zb.zrb != h->zrb || (frame & 15))
        return;
    tgl_list_sync();
    zc_checks++;
    for (ty = 0; ty * ZB_TILE < zb.h; ty++) {
        memset(tmin, 0xFF, sizeof tmin);
        for (r = ty * ZB_TILE; r < (ty + 1) * ZB_TILE && r < zb.h; r++) {
            h->zrb->GetRow(ctx, h->zrb, zb.w, 0, (GLint)(h->H - 1 - r), row);
            for (x = 0; x < zb.w; x++)
                if (row[x] < tmin[x >> ZB_SHIFT])
                    tmin[x >> ZB_SHIFT] = row[x];
        }
        for (tx = 0; tx * ZB_TILE < zb.w; tx++) {
            zc_tiles++;
            if (zb.lo[ty][tx] > tmin[tx]) {
                zc_bad++;
                if (zc_logged < 40) {
                    zc_logged++;
                    tgl_log("zskip: klatka %lu kafelek %u,%u granica %u, w buforze najmniej %u",
                            frame, tx, ty, zb.lo[ty][tx], tmin[tx]);
                }
            }
        }
    }
}

void hwtri_zskip_log(void)
{
    DWORD i;
    if (tgl_cfg.zskip >= 4)
        tgl_log("zband: candidates=%lu hit=%lu parts=%lu",
                zq_test, zq_pass, zq_parts);
    if (tgl_cfg.zskip == 3 || tgl_cfg.zskip == 5)
        tgl_log("zskip: sprawdzeń %lu, kafelków %lu, granic za wysokich %lu", zc_checks, zc_tiles,
                zc_bad);
    if (tgl_cfg.zskip >= 4)
        return;
    tgl_log("zskip=%d: kandydatów %lu (pole %lu tys. px), udowodnionych %lu (pole %lu tys. px,"
            " bez płaszczyzny %lu tys. px), przełączeń testu %lu, pole przechodzących kafelków"
            " %lu tys. px, całych wierszy %lu tys. px", tgl_cfg.zskip,
            zs_all.tris, (DWORD)(zs_all.cand / 1000), zs_all.proofs,
            (DWORD)(zs_all.proven / 1000), (DWORD)(zs_all.vertex / 1000), zs_all.switches,
            (DWORD)(zs_all.tiles / 1000), (DWORD)(zs_all.rows / 1000));
    for (i = 0; zs_samples && i < zs_count; i++)
        tgl_log("zs %lu %lu %lu %lu %lu %lu", i, zs_samples[i].cand, zs_samples[i].proven,
                zs_samples[i].vertex, zs_samples[i].tiles, zs_samples[i].rows);
    free(zs_samples);
    zs_samples = NULL;
    zs_count = 0;
    memset(&zs_all, 0, sizeof zs_all);
}

/* ------------------------------------------------- góra nożyczek przy Z 24 bit (docs/42) */

/*
 * Zawężona góra nożyczek zmienia Z trójkąta, pozostałe krawędzie wcale (GLBENCH E i G). Układ zaczyna
 * wtedy od innego wiersza i inaczej zaokrągla: najwyżej 3 kroki 2^-24 i |dz/dx| razy ok. 1/2^20 na
 * każdy pominięty wiersz. W Z16 to ginie, a przy Z 24 bit test na powierzchni, która już jest
 * w buforze, gubiłby całe wiersze. Trójkąt z zawężoną górą idzie więc z testem LEQUAL i Z bliższym
 * o TOP_BIAS + |dz/dx| * TOP_SLOPE (zapas do 1984 wierszy). Test EQUAL programu wolno tak zastąpić
 * tylko wtedy, gdy ten sam trójkąt zapisał już Z z testem LESS albo LEQUAL: w buforze nie ma wtedy
 * nic dalszego od niego. Pamięta to own: skróty wierzchołków dużych trójkątów, ważne do chwili,
 * w której Z mogło się oddalić (own.gen).
 */
#define TOP_BIAS  (1.0f / (1 << 22))
#define TOP_SLOPE (1.0f / 512)
#define OWN_N     1024                      /* potęga dwójki */
#define OWN_MINCC 4096.0f                   /* mniejszych trójkątów nie opłaca się zawężać */
static struct {
    DWORD key[OWN_N][2];
    DWORD gen, hits, misses;
} own;

static inline int top_fixed(const struct hwtri *h)
{
    return h->zfmt == 3 && (h->regs[S2C04] & EN_ZTEST);
}

/* Funkcja testu Z, którą dostaje układ: GL_NEVER … GL_ALWAYS. */
static inline GLenum top_func(const struct hwtri *h)
{
    return GL_NEVER + (h->regs[S2C28] >> 29);
}

static inline DWORD top_lequal(DWORD r28)
{
    return (r28 & 0x1FFFFFFFu) | (DWORD)(GL_LEQUAL - GL_NEVER) << 29;
}

/* Suma po wierzchołkach: ich kolejność nie zmienia Z (GLBENCH E). */
static DWORD *own_key(const struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2,
                      DWORD k[2])
{
    const GLfloat *v[3] = { v0, v1, v2 };
    DWORD a = (own.gen ^ tgl_surf_lost_gen << 16) * 0x9E3779B1u;
    DWORD b = (h->regs[S2C80] * 0x85EBCA77u ^ h->regs[S2C84]) * 0xC2B2AE3Du ^ h->regs[S2C24];
    int i;

    for (i = 0; i < 3; i++) {
        const DWORD *d = (const DWORD *)v[i];
        DWORD x = d[0] * 0x9E3779B1u, y = d[1] * 0x85EBCA77u, z = d[2] * 0xC2B2AE3Du;
        DWORD m = x ^ (y << 13 | y >> 19) ^ (z << 7 | z >> 25);
        m = (m ^ m >> 15) * 0x27D4EB2Fu;
        a += m ^ m >> 13;
        b += (m ^ x) * 0x165667B1u;
    }
    k[0] = a;
    k[1] = b;
    return own.key[a & (OWN_N - 1)];
}

static void own_put(const struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2)
{
    DWORD k[2], *e = own_key(h, v0, v1, v2, k);
    e[0] = k[0];
    e[1] = k[1];
}

/* O ile przybliżyć Z trójkąta, żeby przy Z 24 bit wolno było zawęzić górę nożyczek; 0 = nie wolno.
 * Przesunięte wartości nie mogą trafić do bufora, stąd warunek na zapis Z. cc: dwa pola trójkąta. */
static GLfloat top_shift(const struct hwtri *h, const GLfloat *v0, const GLfloat *v1,
                         const GLfloat *v2, GLfloat cc)
{
    GLenum func = top_func(h);
    GLfloat dx, z;

    if ((h->regs[S2C04] & EN_ZWRITE) || (func != GL_LEQUAL && func != GL_EQUAL) || !(FABSF(cc) >= 1))
        return 0;
    if (func == GL_EQUAL) {
        DWORD k[2], *e = own_key(h, v0, v1, v2, k);
        if (e[0] != k[0] || e[1] != k[1]) {
            own.misses++;
            return 0;
        }
        own.hits++;
    }
    dx = ((v0[2] - v2[2]) * (v1[1] - v2[1]) - (v1[2] - v2[2]) * (v0[1] - v2[1])) / cc;
    z = TOP_BIAS + FABSF(dx) * TOP_SLOPE;
    return MIN2(MIN2(v0[2], v1[2]), v2[2]) >= z ? z : 0;
}

/* Zmiana stanu z testem Z 24 bit: czy jego trójkąty zapamiętywać i czy mogą oddalić Z. */
static void own_state(struct hwtri *h)
{
    GLenum func = top_func(h);

    if (!(h->regs[S2C04] & EN_ZWRITE))
        return;
    if (func == GL_LESS || func == GL_LEQUAL)
        h->ownput = !(h->regs[S2C04] & EN_ATEST) && !(h->regs[S2C00] & C00_STENCIL)
                    && !h->ctx->Polygon.OffsetFill && !h->unfilled;
    else if (func != GL_EQUAL && func != GL_NEVER)
        own.gen++;
}

static void top_copy(const GLfloat *v[3], GLfloat copy[3][10], int vw, GLfloat shift)
{
    int i;

    for (i = 0; i < 3; i++) {
        memcpy(copy[i], v[i], vw * sizeof(GLfloat));
        copy[i][2] -= shift;
        v[i] = copy[i];
    }
}

/* ------------------------------------------------------------- alphaclip=2 */

/* Nożyczki stanu z powrotem przed każdym prymitywem i Clear (W2.1). */
static inline void asc_restore(struct hwtri *h)
{
    if (RARE(h->asc_on)) {
        h->asc_on = 0;
        h->regs[S2C80] = h->asc_80;
        h->regs[S2C84] = h->asc_84;
        h->regs[S2C28] = h->asc_28;
        h->asc_shift = 0;
        h->dirty = 1;
    }
}

/* Pole części wspólnej prostokąta l, t, r, b i prostokąta opisanego na trójkącie. */
static double tri_box(const GLfloat *v0, const GLfloat *v1, const GLfloat *v2, struct zb_rect s)
{
    GLfloat lx = MIN2(MIN2(v0[0], v1[0]), v2[0]), hx = MAX2(MAX2(v0[0], v1[0]), v2[0]);
    GLfloat ly = MIN2(MIN2(v0[1], v1[1]), v2[1]), hy = MAX2(MAX2(v0[1], v1[1]), v2[1]);
    return (double)MAX2(MIN2(hx, (GLfloat)s.r) - MAX2(lx, (GLfloat)s.l), 0)
         * (double)MAX2(MIN2(hy, (GLfloat)s.b) - MAX2(ly, (GLfloat)s.t), 0);
}

/* W2.1 (docs/27): obrys części trójkąta z niezerową alfą (otoczka jak alphaclip) jako
 * nożyczki układu; wierzchołki bez zmian, więc fragmenty wewnątrz obrysu dostają te same
 * wartości. Poza obrysem alfa tekstury jest zerowa, a ścieżka alphazero i tak je odrzuca.
 * -1: trójkąt całkiem poza otoczką (pominąć), 0: bez zmian, 1: nożyczki zawężone. */
static int asc_tri(struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2,
                   float cc)
{
    const struct alpha_bounds *mask = h->alpha;
    const GLfloat *src[3] = { v0, v1, v2 };
    GLfloat P[2][SQ_MAXV][SQ_N];
    const GLfloat *orig[2][SQ_MAXV];
    int o0, o1, o2, n = 3, cur = 0, i, k;
    struct zb_rect s = zs_rect(h);
    GLfloat lx, hx, ly, hy;
    int l, r, t, b, top, fixed = top_fixed(h);
    GLfloat shift = fixed ? top_shift(h, v0, v1, v2, cc) : 0;
    double cut;

    o0 = alpha_out(mask, v0);
    o1 = alpha_out(mask, v1);
    o2 = alpha_out(mask, v2);
    if ((o0 | o1 | o2) < 0 || (h->alpha_mip && !alpha_base(v0, v1, v2, cc, mask->side)))
        return 0;
    if (!(o0 | o1 | o2))
        return 0;
    if (o0 & o1 & o2) {
        h->asc_dropped++;
        return -1;
    }
    for (i = 0; i < 3; i++) {
        const GLfloat *v = src[i];
        GLfloat *d = P[0][i];
        memset(d, 0, sizeof P[0][0]);
        d[0] = v[0]; d[1] = v[1]; d[2] = v[2]; d[3] = v[3];
        d[4] = v[5] * v[3]; d[5] = v[6] * v[3];
        orig[0][i] = v;
    }
    for (k = 0; k < 8 && n >= 3; k++) {
        if (!((o0 | o1 | o2) & (1 << k)))
            continue;
        n = tex_clip_plane(k, mask, n, P[cur], orig[cur], P[!cur], orig[!cur]);
        if (n < 0)
            return 0;
        cur = !cur;
    }
    if (n < 3) {
        h->asc_dropped++;
        return -1;
    }
    lx = hx = P[cur][0][0];
    ly = hy = P[cur][0][1];
    for (i = 1; i < n; i++) {
        lx = MIN2(lx, P[cur][i][0]); hx = MAX2(hx, P[cur][i][0]);
        ly = MIN2(ly, P[cur][i][1]); hy = MAX2(hy, P[cur][i][1]);
    }
    if (!(lx > -4096.0f && hx < 4096.0f && ly > -4096.0f && hy < 4096.0f))
        return 0;
    /* Środki pikseli w liczbach całkowitych; zapas 1 px z każdej strony. */
    l = MAX2(px_floor(lx) - 1, s.l);
    t = fixed && !shift ? s.t : MAX2(px_floor(ly) - 1, s.t);
    r = MIN2(px_floor(hx) + 2, s.r);
    b = MIN2(px_floor(hy) + 2, s.b);
    if (l >= r || t >= b) {
        h->asc_dropped++;
        return -1;
    }
    /* Zysk: obrys trójkąta w nożyczkach minus nowy prostokąt. */
    top = fixed && !shift ? MAX2(t, px_floor(MIN2(MIN2(v0[1], v1[1]), v2[1]))) : t;
    cut = tri_box(v0, v1, v2, s) - (double)(r - l) * (double)(b - top);
    if (cut < 4096.0)
        return 0;
    h->asc_80 = h->regs[S2C80];
    h->asc_84 = h->regs[S2C84];
    h->asc_28 = h->regs[S2C28];
    h->asc_on = 1;
    h->asc_shift = shift;
    if (shift)
        h->regs[S2C28] = top_lequal(h->regs[S2C28]);
    h->regs[S2C80] = 0x8000u | (DWORD)b | (DWORD)t << 16;
    h->regs[S2C84] = h->x84 | (DWORD)r | (DWORD)l << 16;
    h->dirty = 1;
    h->asc_tris++;
    h->asc_saved += cut;
    return 1;
}

/* ------------------------------------------------------------- rysowanie */

static void sw_end(struct hwtri *h)
{
    if (RARE(h->sw_prims)) {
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
    d->attrib[FRAG_ATTRIB_WPOS][2] = (v[2] - h->zbase) / h->zinv * h->ctx->DrawBuffer->_DepthMaxF;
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
    if (h->spec) {
        const GLubyte *s = (const GLubyte *)&v[5];
        d->attrib[FRAG_ATTRIB_COL1][0] = s[2] * (1.0f / 255);
        d->attrib[FRAG_ATTRIB_COL1][1] = s[1] * (1.0f / 255);
        d->attrib[FRAG_ATTRIB_COL1][2] = s[0] * (1.0f / 255);
        d->attrib[FRAG_ATTRIB_FOGC][0] = s[3] * (1.0f / 255);   /* współczynnik mgły */
    }
    if (h->units >= 1) {
        d->attrib[FRAG_ATTRIB_TEX0][0] = v[h->tex0];
        d->attrib[FRAG_ATTRIB_TEX0][1] = v[h->tex0 + 1];
    }
    if (h->units == 2) {
        d->attrib[FRAG_ATTRIB_TEX1][0] = v[h->tex0 + 2];
        d->attrib[FRAG_ATTRIB_TEX1][1] = v[h->tex0 + 3];
    }
    d->pointSize = h->ctx->Point.Size;
}

/* Linia i punkt przez swrast (wzorek, wygładzanie, punkty z tłumieniem i sprite'y). */
static void sw_line(struct hwtri *h, const GLfloat *v0, const GLfloat *v1)
{
    SWvertex a, b;

    sw_begin(h);
    to_sw(h, v0, &a);
    to_sw(h, v1, &b);
    _swrast_Line(h->ctx, &a, &b);
    h->swprims++;
}

static void sw_point(struct hwtri *h, const GLfloat *v, GLfloat size)
{
    SWvertex s;

    sw_begin(h);
    to_sw(h, v, &s);
    s.pointSize = size;     /* to_sw daje glPointSize; tłumienie liczy etap tnl na wierzchołek */
    _swrast_Point(h->ctx, &s);
    h->swprims++;
}

/* Format ma od 5 do 10 słów. Przy długości zmiennej GCC generuje rep movsb także dla
 * krótkich kopii do AGP na Pentium III, więc każda długość ma stały rozmiar kopii. */
static inline void put_vertex(DWORD *dst, const GLfloat *v, int words)
{
    const DWORD *s = (const DWORD *)v;

    dst[0] = s[0]; dst[1] = s[1]; dst[2] = s[2]; dst[3] = s[3]; dst[4] = s[4];
    switch (words) {
    case 6:  dst[5] = s[5]; break;
    case 7:  dst[5] = s[5]; dst[6] = s[6]; break;
    case 8:  dst[5] = s[5]; dst[6] = s[6]; dst[7] = s[7]; break;
    case 9:  dst[5] = s[5]; dst[6] = s[6]; dst[7] = s[7]; dst[8] = s[8]; break;
    case 10: dst[5] = s[5]; dst[6] = s[6]; dst[7] = s[7]; dst[8] = s[8]; dst[9] = s[9]; break;
    }
}


/* ------------------------------------------------------------- bgdefer (W3.1, docs/27) */

/*
 * Tło Z=1 (niebo) po pełnym Clear Z do 1 (0xFFFF w Z16, 0xFFFFFF w Z24; niżej progi w
 * jednostkach 1/65535 dla obu). Zamiast rysować je od razu, zbieramy jego
 * słowa w RAM (ten sam stan, LEQUAL z zapisem Z, te same pasy wierzchołków) i wysyłamy
 * później: rysuje się wtedy tylko tam, gdzie nic go nie zakryło.
 * Dopóki odroczenie trwa, utrzymujemy dla każdego piksela: Z = 0xFFFF wtedy i tylko
 * wtedy, gdy nic po Clear nie zmieniło koloru. Dopuszczamy w międzyczasie tylko:
 *  - nieprzezroczyste trójkąty z LESS/LEQUAL i zapisem Z, bez mieszania, z pełną maską
 *    koloru (kolor zastąpiony bez zależności od tła, Z < 0xFFFF);
 *  - trójkąty z EQUAL (nie trafią w piksel z 0xFFFF);
 * oba z Z wierzchołków i zapasem z błędu interpolacji (zb_slack) poniżej 0xFFFF. Wszystko
 * inne (mieszanie z LEQUAL, Clear Z, swrast, kopia, Finish, zmiana tekstur) najpierw
 * wysyła tło. Tło z LEQUAL rysuje się dokładnie tam, gdzie Z nadal 0xFFFF. Kolor może się
 * różnić o 1-2 poziomy przy krawędziach zasłon (układ liczy teksturę inaczej obok pikseli
 * odrzuconych testem Z; to samo daje sama zmiana kolejności w programie, GLBENCH n 255/256).
 */
#define BG_WORDS 32768
#define BG_HDR   256
enum { BG_STATE, BG_ZMAX, BG_TARGET, BG_NR };
static const char *const bg_reason[BG_NR] = { "stan", "Z blisko 1", "cel" };
static struct {
    int open;                       /* od pełnego Clear Z16 do 0xFFFF */
    int flushing;
    struct hwtri *owner;
    struct gl_renderbuffer *crb, *zrb;
    unsigned gen;                   /* tgl_surf_lost_gen przy Clear */
    unsigned used, nhdr;
    struct gl_texture_object *tex[BG_HDR][2];
    DWORD words[BG_WORDS];
    DWORD opens, held, sent, dropped, flushes, closes[BG_NR], steep;
    double area;
    DWORD tri_cmd;                  /* trójkąt ostatniego stanu w words (jak w tgl_list) */
    int tri_vw, tri_w;
} bgq;

void hwtri_bg_flush(int close)
{
    if (bgq.flushing)
        return;
    if (bgq.used) {
        unsigned i, n = bgq.used;
        bgq.flushing = 1;
        int room = -1;
        if (bgq.gen != tgl_surf_lost_gen || !tgl_list.ok
            || (room = tgl_list_room_big(n)) != TGL_HW_OK || !tgl_list.ok
            || (DWORD)(tgl_list.end - tgl_list.p) < n) {
            if (bgq.dropped++ < 4)
                tgl_log("hwtri: bgdefer: tło utracone (pokolenie %lu/%lu, lista %d, miejsce %d,"
                        " wolne %ld, słów %u)", (DWORD)bgq.gen, (DWORD)tgl_surf_lost_gen,
                        tgl_list.ok, room, (long)(tgl_list.end - tgl_list.p), n);
        } else {
            memcpy(tgl_list.p, bgq.words, n * sizeof(DWORD));
            tgl_list.p += n;
            tgl_list.owner = NULL;          /* następne rysowanie wyśle pełny stan */
            tgl_list.fresh &= ~TGL_LIST_2D; /* trójkąt poza ekranem jest za pierwszym stanem tła */
            tgl_list.p2d = NULL;
            tgl_list.tri_cmd = bgq.tri_cmd;
            tgl_list.tri_vw = bgq.tri_vw;
            tgl_list.tri_w = bgq.tri_w;
            for (i = 0; i < bgq.nhdr; i++) {
                if (bgq.tex[i][0])
                    hwtex_used(bgq.tex[i][0]);
                if (bgq.tex[i][1])
                    hwtex_used(bgq.tex[i][1]);
            }
            bgq.sent += n;
            bgq.flushes++;
        }
        bgq.used = bgq.nhdr = 0;
        if (bgq.owner) {
            bgq.owner->bgnew = 1;
            bgq.owner->sv_p = NULL;
            bgq.owner->bsv_p = NULL;
        }
        bgq.flushing = 0;
    }
    if (close)
        bgq.open = 0;
}

static void bg_close(int reason)
{
    if (bgq.open)
        bgq.closes[reason]++;
    hwtri_bg_flush(1);
}

/* Trójkąt tła: słowa do RAM. Pierwszy po zmianie stanu zaczyna się pełnym stanem. Zapis Z
 * zostaje: tło przechodzi tylko tam, gdzie Z nadal 0xFFFF, i zapisuje tam to samo co
 * w oryginale, więc bufor Z po klatce się nie zmienia. */
static void bg_hold(struct hwtri *h, GLuint e0, GLuint e1, GLuint e2, const GLfloat *v0,
                    const GLfloat *v1, const GLfloat *v2, GLfloat cc)
{
    DWORD need = 2 * (NSTATE + h->ntb) + 2 + 3 * h->vw + (tgl_cfg.sync2d ? TGL_OFF_MAX : 0), *p;
    int vw = h->vw;

    if (bgq.used + need > BG_WORDS || (h->bgnew && bgq.nhdr == BG_HDR))
        hwtri_bg_flush(0);
    p = bgq.words + bgq.used;
    if (h->bgnew) {
        struct tgl_list keep = tgl_list;
        DWORD *s = p;
        tgl_list.owner = NULL;              /* pełny stan, jak w front_reserve */
        tgl_list.p2d = NULL;
        /* Tło może trafić do listy prosto za Clear, więc pierwsza grupa ma własny trójkąt poza ekranem. */
        tgl_list.fresh = tgl_cfg.sync2d && !bgq.used ? TGL_LIST_2D : 0;
        p = emit_state(h, p);
        bgq.tri_cmd = tgl_list.tri_cmd;
        bgq.tri_vw = tgl_list.tri_vw;
        bgq.tri_w = tgl_list.tri_w;
        tgl_list = keep;
        tgl_list.owner = NULL;
        bgq.tex[bgq.nhdr][0] = h->tobj[0];
        bgq.tex[bgq.nhdr][1] = h->tobj[0] ? h->tobj[1] : NULL;
        bgq.nhdr++;
        h->bgnew = 0;
        h->bsv_p = NULL;
    }
    /* Te same pasy i wachlarze co w zwykłej drodze (hw_tri): układ zaokrągla inaczej przy
     * innej kolejności wierzchołków, a obraz ma być ten sam (W3.1, pełne zrzuty). */
    if (p == h->bsv_p && e0 < h->sv_limit && e1 < h->sv_limit && e2 < h->sv_limit) {
        DWORD code = 0;
        GLuint nv = 0;
        if (e0 == h->bsv[2] && e1 == h->bsv[1]) {
            code = CMD_STRIP; nv = e2;
            h->bsv[0] = h->bsv[2]; h->bsv[2] = e2;
        } else if (e0 == h->bsv[0] && e1 == h->bsv[2]) {
            code = CMD_FAN; nv = e2;
            h->bsv[1] = h->bsv[2]; h->bsv[2] = e2;
        } else if (e0 == h->bsv[1] && e2 == h->bsv[2]) {
            code = CMD_QUAD2; nv = e1;
            h->bsv[0] = h->bsv[1]; h->bsv[1] = e1;
        }
        if (code) {
            p[0] = (h->cmd & ~CMD_SLOTS) | code;
            put_vertex(p + 1, vert(h->ctx, nv), vw);
            h->bsv_p = p + 1 + vw;
            bgq.used = (unsigned)(h->bsv_p - bgq.words);
            h->sv_p = NULL;
            h->tris++;
            if (h->opaque)
                tgl_frame_oparea += FABSF(cc) * 0.5f;
            h->reused++;
            bgq.held++;
            bgq.area += FABSF(cc) * 0.5f;
            return;
        }
    }
    p[0] = h->cmd;
    put_vertex(p + 1, v0, vw);
    put_vertex(p + 1 + vw, v1, vw);
    put_vertex(p + 1 + 2 * vw, v2, vw);
    if (h->ctx->Light.ShadeModel == GL_FLAT)
        p[5] = p[5 + vw] = ((const DWORD *)v2)[4];
    bgq.used = (unsigned)(p + 1 + 3 * vw - bgq.words);
    if (tgl_cfg.vreuse && h->ctx->Light.ShadeModel != GL_FLAT) {
        h->bsv[0] = e0; h->bsv[1] = e1; h->bsv[2] = e2;
        h->bsv_p = bgq.words + bgq.used;
    } else
        h->bsv_p = NULL;
    h->sv_p = NULL;
    h->tris++;
            if (h->opaque)
                tgl_frame_oparea += FABSF(cc) * 0.5f;
    bgq.held++;
    bgq.area += FABSF(cc) * 0.5f;
}

/* 1: trójkąt zebrany jako tło. 0: rysować zwykłą drogą (wcześniej, gdy trzeba, wysłane tło). */
static int bg_tri(struct hwtri *h, GLuint e0, GLuint e1, GLuint e2, const GLfloat *v0,
                  const GLfloat *v1, const GLfloat *v2, GLfloat cc)
{
    GLfloat A, B, g16, zmax, slack;

    if (bgq.owner != h || bgq.crb != h->crb || bgq.zrb != h->zrb) {
        bg_close(BG_TARGET);
        return 0;
    }
    if (bgq.open && h->bgsky && v0[2] == h->ztop && v1[2] == h->ztop && v2[2] == h->ztop) {
        bg_hold(h, e0, e1, e2, v0, v1, v2, cc);
        return 1;
    }
    if (!h->bgsafe) {
        bg_close(BG_STATE);
        return 0;
    }
    /* Zapas jest najwyżej bgslack + ZB_GWRITE/256 (przy G < ZB_GWRITE): poniżej tego progu
     * wynik jest pewny bez liczenia płaszczyzny (W4.2). Przy plastrach stały zapas maleje
     * razem z nimi: w Z24S8 układ nie wychodzi ponad wierzchołki o więcej niż 1/2^24
     * (GLBENCH d z D). */
    zmax = MAX2(MAX2(v0[2], v1[2]), v2[2]);
    if (zmax < h->bgcut)
        return 0;
    zmax *= 65535.0f;
    /* Zapas ponad największe Z wierzchołków. Zwykły trójkąt: błąd interpolacji z GLBENCH q
     * (zb_slack). Zdegenerowany (pole < 0,5 px) i stromy: GLBENCH d, ok. 25 tys. trójkątów
     * z rozstępem Z do 0,41, wynik układu najwyżej 1 jednostkę Z16 ponad wierzchołkami. */
    slack = h->bgslack;
    if (!zb_plane(v0, v1, v2, &A, &B, &g16) || g16 >= ZB_GWRITE)
        bgq.steep++;
    else
        slack += (GLfloat)(int)(g16 * (1.0f / 256));
    if (!(zmax + slack < h->bgtop)) {
        bg_close(BG_ZMAX);
        return 0;
    }
    return 0;
}

static void bg_eval(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    DWORD en = h->regs[S2C04];
    int base = tgl_cfg.bgdefer && h->zrb && !h->unfilled
               && !(h->regs[S2C00] & C00_STENCIL) && !ctx->Polygon.OffsetFill
               && (en & EN_ZTEST);
    int opaque = base && (en & EN_ZWRITE) && !(en & EN_BLEND)
                 && h->regs[S2C94] == 0xffffffffu
                 && (ctx->Depth.Func == GL_LESS || ctx->Depth.Func == GL_LEQUAL);
    h->bgsafe = opaque ? 1 : base && ctx->Depth.Func == GL_EQUAL ? 2 : 0;
    h->bgsky = opaque && ctx->Depth.Func == GL_LEQUAL && !(en & EN_ATEST);
    h->bgnew = 1;
}

/* Po Clear: odroczenie od nowa, gdy Z całego bufora wypełnione jedynką przez układ. */
static void bg_open(struct hwtri *h)
{
    bgq.open = 1;
    bgq.owner = h;
    bgq.crb = h->crb;
    bgq.zrb = h->zrb;
    bgq.gen = tgl_surf_lost_gen;
    bgq.opens++;
    h->bgnew = 1;
}

static void bg_log(void)
{
    tgl_log("hwtri: bgdefer: otwarć %lu, trójkątów tła %lu (%lu tys. px), słów %lu w %lu"
            " wysłaniach, utraconych %lu, zamknięć: %s %lu, %s %lu, %s %lu; po drodze trójkątów"
            " zdegenerowanych lub stromych %lu",
            bgq.opens, bgq.held, (DWORD)(bgq.area / 1000), bgq.sent, bgq.flushes, bgq.dropped,
            bg_reason[0], bgq.closes[0], bg_reason[1], bgq.closes[1], bg_reason[2],
            bgq.closes[2], bgq.steep);
}

/* ------------------------------------------------------------- linie, punkty, tryby wielokątów */

static void zmap_settle(struct hwtri *h);

/* Czworokąt (a, b, c, d): trójkąt (a, b, c) i (a, c, d) z jednym nowym wierzchołkiem. */
/* Początek czworokąta albo koła (linie, punkty): koniec odroczeń i przy zskip zapis Z
 * w obrysie lx..hx, ly..hy (współrzędne układu) z najmniejszym Z prymitywu. */
static void prim_begin(struct hwtri *h, GLfloat lx, GLfloat ly, GLfloat hx, GLfloat hy, GLfloat z)
{
    bg_close(BG_STATE);
    asc_restore(h);
    if (h->zedge && h->zmap.n && z >= h->ztop)
        zmap_settle(h);
    if (tgl_cfg.zskip && h->zrb) {
        zs_restore(h);
        if ((h->regs[S2C04] & (EN_ZTEST | EN_ZWRITE)) == (EN_ZTEST | EN_ZWRITE)) {
            GLcontext *ctx = h->ctx;
            struct zb_rect r = zs_rect(h);
            if (ctx->Polygon.OffsetLine || ctx->Polygon.OffsetPoint || ctx->Polygon.OffsetFill)
                z = 0.0f;
            zb_sync(&zb, h->zrb, h->W, h->H, tgl_surf_lost_gen);
            zb_write_box(&zb, lx, ly, hx, hy, z, &r);
        }
    }
}

static void emit_quad(struct hwtri *h, GLfloat q[4][10])
{
    int vw = h->vw;
    DWORD *p;
    GLfloat lx = q[0][0], hx = q[0][0], ly = q[0][1], hy = q[0][1], z = q[0][2];
    int i;

    for (i = 1; i < 4; i++) {
        lx = MIN2(lx, q[i][0]); hx = MAX2(hx, q[i][0]);
        ly = MIN2(ly, q[i][1]); hy = MAX2(hy, q[i][1]);
        z = MIN2(z, q[i][2]);
    }
    prim_begin(h, lx, ly, hx, hy, z);
    p = reserve(h, 2 + 4 * vw);

    p[0] = h->cmd;
    put_vertex(p + 1, q[0], vw);
    put_vertex(p + 1 + vw, q[1], vw);
    put_vertex(p + 1 + 2 * vw, q[2], vw);
    p += 1 + 3 * vw;
    p[0] = (h->cmd & ~CMD_SLOTS) | CMD_FAN;
    put_vertex(p + 1, q[3], vw);
    tgl_list.p = p + 1 + vw;
    h->sv_p = NULL;
}

/*
 * Linia jako równoległobok: odcinek przesunięty o ±szerokość/2 wzdłuż krótszej osi, czyli
 * szeroka linia GL bez wygładzania. Przy szerokości 1 daje jeden piksel w każdej kolumnie
 * (wierszu) dłuższej osi; od reguły GL dla linii 1 px może się różnić najwyżej pikselem
 * końcowym. Bez czekania na układ i bez swrast (dawniej każda partia linii opróżniała listę).
 * flat: kolor wierzchołka wiodącego przy cieniowaniu płaskim.
 */
static void line_emit(struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *flat)
{
    GLcontext *ctx = h->ctx;
    GLfloat q[4][10];
    GLfloat w = (GLfloat)(int)(ctx->Line.Width + 0.5f), ox = 0, oy = 0, bx = 0, by = 0;
    size_t n = h->vw * sizeof(GLfloat);
    int i;

    if (w < 1)
        w = 1;
    if (w > ctx->Const.MaxLineWidth)
        w = ctx->Const.MaxLineWidth;
    /* Linia dokładnie na granicy pikseli (współrzędne całkowite w oknie) trafia w krawędź
     * czworokąta i wybór wiersza albo kolumny zależałby od szumu zaokrągleń. Przesunięcie
     * o 1/16 piksela wzdłuż krótszej osi rozstrzyga to jak zaokrąglenie połówki w górę w GL:
     * kolumna w prawo (jak swrast), wiersz w górę okna (w y w dół: mniejsze y). */
    if (FABSF(v1[0] - v0[0]) >= FABSF(v1[1] - v0[1])) {
        oy = w * 0.5f;
        by = -1.0f / 16;
    } else {
        ox = w * 0.5f;
        bx = 1.0f / 16;
    }
    memcpy(q[0], v0, n);
    memcpy(q[1], v0, n);
    memcpy(q[2], v1, n);
    memcpy(q[3], v1, n);
    q[0][0] = v0[0] + bx + ox; q[0][1] = v0[1] + by + oy;
    q[1][0] = v0[0] + bx - ox; q[1][1] = v0[1] + by - oy;
    q[2][0] = v1[0] + bx - ox; q[2][1] = v1[1] + by - oy;
    q[3][0] = v1[0] + bx + ox; q[3][1] = v1[1] + by + oy;
    if (flat)
        for (i = 0; i < 4; i++)
            memcpy(&q[i][4], &flat[4], sizeof(GLfloat));
    emit_quad(h, q);
    h->lines++;
}

/*
 * Rozmiar punktu jak w swrast (get_size w s_points.c): z tłumieniem (EXT_point_parameters)
 * rozmiar wierzchołka z etapu tnl, inaczej glPointSize; potem granice użytkownika
 * (GL_POINT_SIZE_MIN/MAX) i implementacji.
 */
static GLfloat point_size(GLcontext *ctx, GLuint e)
{
    GLfloat size = ctx->Point.Size;

    if (ctx->Point._Attenuated) {
        const GLvector4f *ps = TNL_CONTEXT(ctx)->vb.AttribPtr[_TNL_ATTRIB_POINTSIZE];
        if (ps && ps->data)
            size = *(const GLfloat *)((const GLubyte *)ps->data + e * ps->stride);
    }
    size = CLAMP(size, ctx->Point.MinSize, ctx->Point.MaxSize);
    if (ctx->Point.SmoothFlag)
        return CLAMP(size, ctx->Const.MinPointSizeAA, ctx->Const.MaxPointSizeAA);
    return CLAMP(size, ctx->Const.MinPointSize, ctx->Const.MaxPointSize);
}

/*
 * Punkt jako kwadrat o boku round(rozmiar). Środek jak w GL: przy boku nieparzystym w środku
 * piksela, przy parzystym na rogu. Współrzędne sprzętowe: x' = x - 0,5, y' = H - y - 0,5.
 */
static void point_emit(struct hwtri *h, const GLfloat *v, GLfloat size)
{
    GLfloat q[4][10];
    GLfloat sz = (GLfloat)(int)(size + 0.5f), cx, cy, r;
    size_t n = h->vw * sizeof(GLfloat);
    int i;

    if (sz < 1)
        sz = 1;
    if ((int)sz & 1) {
        cx = FLOORF(v[0] + 0.5f);
        cy = CEILF(v[1] + 0.5f) - 1.0f;
    } else {
        cx = FLOORF(v[0] + 1.0f) - 0.5f;
        cy = CEILF(v[1]) - 0.5f;
    }
    r = sz * 0.5f;
    for (i = 0; i < 4; i++)
        memcpy(q[i], v, n);
    q[0][0] = cx - r; q[0][1] = cy - r;
    q[1][0] = cx + r; q[1][1] = cy - r;
    q[2][0] = cx + r; q[2][1] = cy + r;
    q[3][0] = cx - r; q[3][1] = cy + r;
    emit_quad(h, q);
    h->points++;
}

/*
 * Punkt wygładzony (GL_POINT_SMOOTH) jak smooth_point w swrast: koło o promieniu
 * r = rozmiar/2 wokół pozycji wierzchołka, pokrycie 1 do odległości r - 0,707 i 0 od
 * r + 0,707 (środki pikseli), pokrycie mnoży alfę. W układzie: wielokąt wewnętrzny
 * z alfą wierzchołka i pierścień do promienia zewnętrznego z alfą 0; liniowa interpolacja
 * koloru daje brzeg bliski swrast. Przy małym promieniu wewnętrznym wachlarz ze środka.
 * Współrzędne układu: środki pikseli w liczbach całkowitych, środek koła (v[0], v[1]).
 */
#define DISC_MAX 24
static const GLfloat *disc_dir(int n)
{
    static GLfloat tab[DISC_MAX + 1][DISC_MAX][2];
    static char ready[DISC_MAX + 1];
    int i;

    if (!ready[n]) {
        /* Obrót o pół kroku: bez wierzchołka na osiach (garby w wierszu albo kolumnie
         * pikseli). Promień między wielokątem wpisanym a opisanym (1/cos(pi/2n)), żeby
         * środki pikseli przy łuku wypadały po tej samej stronie co w kole. */
        double k = 1.0 / cos(M_PI / (2.0 * n));
        for (i = 0; i < n; i++) {
            double a = 2.0 * M_PI * (i + 0.5) / n;
            tab[n][i][0] = (GLfloat)(cos(a) * k);
            tab[n][i][1] = (GLfloat)(sin(a) * k);
        }
        ready[n] = 1;
    }
    return &tab[n][0][0];
}

static void disc_emit(struct hwtri *h, const GLfloat *v, GLfloat size)
{
    int vw = h->vw, n, i, center;
    size_t nb = vw * sizeof(GLfloat);
    GLfloat r = 0.5f * size, rin = r - 0.7071f, rout = r + 0.7071f;
    GLfloat in[DISC_MAX][10], out[DISC_MAX][10], c[10];
    const GLfloat *d;
    DWORD *p;

    /* Boki co ok. 3 px obwodu zewnętrznego; cięciwa odstaje od łuku najwyżej o ok. 0,2 px. */
    n = (int)(2.0f * (GLfloat)M_PI * rout / 3.0f) + 1;
    n = CLAMP(n, 12, DISC_MAX);
    d = disc_dir(n);
    center = rin < 0.5f;
    memcpy(c, v, nb);
    for (i = 0; i < n; i++) {
        memcpy(out[i], v, nb);
        out[i][0] = v[0] + rout * d[2 * i];
        out[i][1] = v[1] + rout * d[2 * i + 1];
        ((GLubyte *)&out[i][4])[3] = 0;
        if (!center) {
            memcpy(in[i], v, nb);
            in[i][0] = v[0] + rin * d[2 * i];
            in[i][1] = v[1] + rin * d[2 * i + 1];
        }
    }
    prim_begin(h, v[0] - rout, v[1] - rout, v[0] + rout, v[1] + rout, v[2]);
    if (center) {
        /* Wachlarz: środek, out[0..n-1], out[0]. */
        p = reserve(h, n + (n + 2) * vw);   /* 3 + (n - 1) wierzchołków */
        p[0] = h->cmd;
        put_vertex(p + 1, c, vw);
        put_vertex(p + 1 + vw, out[0], vw);
        put_vertex(p + 1 + 2 * vw, out[1], vw);
        p += 1 + 3 * vw;
        for (i = 2; i <= n; i++) {
            p[0] = (h->cmd & ~CMD_SLOTS) | CMD_FAN;
            put_vertex(p + 1, out[i % n], vw);
            p += 1 + vw;
        }
    } else {
        /* Wnętrze: wachlarz in[0], in[1..n-1]. Pierścień: pasek in0, out0, in1, out1, ...,
         * in0, out0; w układzie co drugi trójkąt paska to 0x7000, pozostałe 0x3800 (docs/08). */
        p = reserve(h, 2 + 6 * vw + (3 * n - 4) * (1 + vw));   /* wnętrze n, pierścień 2n + 1 */
        p[0] = h->cmd;
        put_vertex(p + 1, in[0], vw);
        put_vertex(p + 1 + vw, in[1], vw);
        put_vertex(p + 1 + 2 * vw, in[2], vw);
        p += 1 + 3 * vw;
        for (i = 3; i < n; i++) {
            p[0] = (h->cmd & ~CMD_SLOTS) | CMD_FAN;
            put_vertex(p + 1, in[i], vw);
            p += 1 + vw;
        }
        p[0] = h->cmd;
        put_vertex(p + 1, in[0], vw);
        put_vertex(p + 1 + vw, out[0], vw);
        put_vertex(p + 1 + 2 * vw, in[1], vw);
        p += 1 + 3 * vw;
        for (i = 1; i <= n; i++) {
            p[0] = (h->cmd & ~CMD_SLOTS) | CMD_STRIP;
            put_vertex(p + 1, out[i % n], vw);
            p += 1 + vw;
            if (i < n) {
                p[0] = (h->cmd & ~CMD_SLOTS) | CMD_FAN;
                put_vertex(p + 1, in[(i + 1) % n], vw);
                p += 1 + vw;
            }
        }
    }
    tgl_list.p = p;
    h->sv_p = NULL;
    h->points++;
}

static void hw_point(struct hwtri *h, GLuint e)
{
    GLcontext *ctx = h->ctx;
    GLfloat size = point_size(ctx, e);

    if (ctx->Point.SmoothFlag)
        disc_emit(h, vert(ctx, e), size);
    else
        point_emit(h, vert(ctx, e), size);
}

static void hw_points(GLcontext *ctx, GLuint first, GLuint last)
{
    struct hwtri *h = H_(ctx);
    struct vertex_buffer *VB = &TNL_CONTEXT(ctx)->vb;
    GLuint i;

    if (h->scis_empty)
        return;
    if (h->hwpoints)
        sw_end(h);
    for (i = first; i < last; i++) {
        GLuint e = VB->Elts ? VB->Elts[i] : i;
        if (VB->ClipMask[e])
            continue;
        if (h->hwpoints)
            hw_point(h, e);
        else
            sw_point(h, vert(ctx, e), point_size(ctx, e));
    }
}

static void hw_line(GLcontext *ctx, GLuint e0, GLuint e1)
{
    struct hwtri *h = H_(ctx);
    const GLfloat *v1 = vert(ctx, e1);

    if (h->scis_empty)
        return;
    if (!h->hwlines) {
        sw_line(h, vert(ctx, e0), v1);
        return;
    }
    sw_end(h);
    line_emit(h, vert(ctx, e0), v1, ctx->Light.ShadeModel == GL_FLAT ? v1 : NULL);
}

static int culled(GLcontext *ctx, GLfloat cc)
{
    GLboolean front = (cc < 0) == (ctx->Polygon.FrontFace == GL_CCW);
    GLenum m = ctx->Polygon.CullFaceMode;

    return ctx->Polygon.CullFlag
           && (m == GL_FRONT_AND_BACK || (m == GL_BACK && !front) || (m == GL_FRONT && front));
}

static void hw_tri(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2);

static void tri_filled(struct hwtri *h, GLuint e0, GLuint e1, GLuint e2)
{
    int u = h->unfilled;

    h->unfilled = 0;
    hw_tri(h->ctx, e0, e1, e2);
    h->unfilled = u;
}

/* glPolygonMode LINE i POINT: krawędzie i wierzchołki z flagą krawędzi (tnl ustawia flagi
 * dla krawędzi wewnętrznych pasków, wachlarzy i wielokątów). Wielokąt to trójkąt albo
 * czworokąt, kolor płaski z ostatniego wierzchołka. */
static void unfilled(struct hwtri *h, const GLuint *e, int n, GLfloat cc)
{
    GLcontext *ctx = h->ctx;
    struct vertex_buffer *VB = &TNL_CONTEXT(ctx)->vb;
    GLboolean front = (cc < 0) == (ctx->Polygon.FrontFace == GL_CCW);
    GLenum mode = front ? ctx->Polygon.FrontMode : ctx->Polygon.BackMode;
    const GLfloat *flat = ctx->Light.ShadeModel == GL_FLAT ? vert(ctx, e[n - 1]) : NULL;
    int i;

    if (mode == GL_FILL) {
        if (n == 3) {
            tri_filled(h, e[0], e[1], e[2]);
        } else {
            tri_filled(h, e[0], e[1], e[3]);
            tri_filled(h, e[1], e[2], e[3]);
        }
        return;
    }
    if ((mode == GL_LINE && h->hwlines) || (mode == GL_POINT && h->hwpoints))
        sw_end(h);
    for (i = 0; i < n; i++) {
        if (!VB->EdgeFlag[e[i]])
            continue;
        if (mode == GL_POINT) {
            if (h->hwpoints)
                hw_point(h, e[i]);
            else
                sw_point(h, vert(ctx, e[i]), point_size(ctx, e[i]));
        } else if (h->hwlines) {
            line_emit(h, vert(ctx, e[i]), vert(ctx, e[(i + 1) % n]), flat);
        } else {
            sw_line(h, vert(ctx, e[i]), vert(ctx, e[(i + 1) % n]));
        }
    }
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

    /* Fragment poza kwadratem nie zmienia celu tylko bez mgły, koloru zwierciadlanego
     * i szablonu (szablon zmienia się także dla fragmentów bez wpływu na kolor), a czarny
     * teksel z alfą 1 zmieniałby alfę celu. */
    if (!tgl_cfg.sqclip || (h->dalpha && ctx->Color.ColorMask[0][3]) || h->units != 1 || !obj || !(en & EN_BLEND) || h->spec
        || (h->regs[S2C00] & C00_STENCIL)
        || (en & (EN_ZWRITE | EN_DITHER | EN_FOG | EN_SPEC)) || ctx->Light.ShadeModel == GL_FLAT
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

static inline int sq_out(const GLfloat *v)
{
    return (v[5] < 0.0f) | (v[5] > 1.0f) << 1 | (v[6] < 0.0f) << 2 | (v[6] > 1.0f) << 3;
}

/* Światło przy Z 24 bit (docs/42): układ dostaje cały trójkąt w pasach nożyczek wokół obciętego
 * wielokąta P (sqband.h), bo wierzchołki z obcinania zmieniłyby Z. Zwraca to samo co sq_tri. */
static int sq_bands(struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2,
                    const GLfloat P[][SQ_N], int n, float cc)
{
    struct zb_rect box[SB_MAX], s = zs_rect(h);
    DWORD sx = h->regs[S2C84], sy = h->regs[S2C80], z28 = h->regs[S2C28];
    const GLfloat *v[3] = { v0, v1, v2 };
    GLfloat copy[3][10], shift;
    int i, m, vw = h->vw;
    double cut;

    if (FABSF(cc) < 4 * SB_COST)            /* całe pole trójkąta tańsze niż zmiana nożyczek */
        return 0;
    shift = top_shift(h, v0, v1, v2, cc);
    m = sb_plan(P, n, h->light != NULL, !shift, s, box);
    cut = tri_box(v0, v1, v2, s);
    if (m < 0)
        return 0;
    if (!m) {
        h->sq_dropped++;
        return -1;
    }
    for (i = 0; i < m; i++)
        cut -= tri_box(v0, v1, v2, box[i]);
    if (cut < 2 * SB_COST * (m + 1))        /* z prostokąta na trójkąt przypada najwyżej połowa */
        return 0;
    if (shift) {
        top_copy(v, copy, vw, shift);
        h->regs[S2C28] = top_lequal(z28);
    }
    h->sv_p = NULL;
    h->run.next = NULL;
    for (i = 0; i < m; i++) {
        DWORD *p;
        h->regs[S2C80] = 0x8000u | (DWORD)box[i].b | (DWORD)box[i].t << 16;
        h->regs[S2C84] = h->x84 | (DWORD)box[i].r | (DWORD)box[i].l << 16;
        h->dirty = 1;
        p = reserve(h, 1 + 3 * vw);
        p[0] = h->cmd;
        put_vertex(p + 1, v[0], vw);
        put_vertex(p + 1 + vw, v[1], vw);
        put_vertex(p + 1 + 2 * vw, v[2], vw);
        tri_commit(h, p + 1 + 3 * vw);
    }
    h->regs[S2C84] = sx;
    h->regs[S2C80] = sy;
    h->regs[S2C28] = z28;
    h->dirty = 1;
    h->tris++;
    h->sq_clipped++;
    h->sq_extra += m - 1;
    return 1;
}

/* Obcięcie do kwadratu światła albo do otoczki alfa. Wartości u*r, v*r i r
 * są liniowe w ekranie. Po ośmiu cięciach zostaje najwyżej 11 wierzchołków.
 * 0 bez zmian, 1 obcięty (wysłany), -1 całkiem poza. */
static int sq_tri(struct hwtri *h, const GLfloat *v0, const GLfloat *v1, const GLfloat *v2,
                  const struct alpha_bounds *mask, float cc)
{
    const GLfloat *src[3] = { v0, v1, v2 };
    GLfloat P[2][SQ_MAXV][SQ_N];
    const GLfloat *orig[2][SQ_MAXV];
    int o0, o1, o2;
    int n = 3, cur = 0, i, k, vw = h->vw;
    int alpha = mask != NULL;
    DWORD *p;

    if (alpha) {
        o0 = alpha_out(mask, v0);
        o1 = alpha_out(mask, v1);
        o2 = alpha_out(mask, v2);
        if ((o0 | o1 | o2) < 0 ||
            (h->alpha_mip && !alpha_base(v0, v1, v2, cc, mask->side)))
            return 0;
    } else if (h->light && FABSF(cc) >= 8192 && v0[3] > 0 && v1[3] > 0 && v2[3] > 0) {
        /* CLAMP i czarne brzegi pozwalają także na UV poza kwadratem. */
        mask = h->light;
        o0 = bounds_out(mask, v0);
        o1 = bounds_out(mask, v1);
        o2 = bounds_out(mask, v2);
    } else {
        o0 = sq_out(v0);
        o1 = sq_out(v1);
        o2 = sq_out(v2);
    }
    if (!(o0 | o1 | o2))
        return 0;
    if (o0 & o1 & o2) {
        if (alpha) h->alpha_dropped++;
        return -1;
    }
    for (i = 0; i < 3; i++) {
        const GLfloat *v = src[i];
        const GLubyte *c = (const GLubyte *)&v[4];
        GLfloat *d = P[0][i];
        d[0] = v[0]; d[1] = v[1]; d[2] = v[2]; d[3] = v[3];
        d[4] = v[5] * v[3]; d[5] = v[6] * v[3];
        d[6] = c[0]; d[7] = c[1]; d[8] = c[2]; d[9] = c[3];
        orig[0][i] = v;
    }
    for (k = 0; k < (mask ? 8 : 4) && n >= 3; k++) {
        if (!((o0 | o1 | o2) & (1 << k)))
            continue;
        n = tex_clip_plane(k, mask, n, P[cur], orig[cur], P[!cur], orig[!cur]);
        if (n < 0) return 0;
        cur = !cur;
    }
    if (n < 3) {
        if (alpha) h->alpha_dropped++;
        else h->sq_dropped++;
        return -1;
    }
    if (h->sqband && !alpha)
        return sq_bands(h, v0, v1, v2, (const GLfloat (*)[SQ_N])P[cur], n, cc);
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
    if (alpha) {
        h->alpha_clipped++;
        h->alpha_extra += n - 3;
    } else {
        h->sq_clipped++;
        h->sq_extra += n - 3;
    }
    return 1;
}

static void hw_tri_in(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2);

/* Sortowanie i odroczone tło składają własne grupy w RAM. Kontynuacje
 * stosujemy tylko w zwykłej liście, bez przechodzenia między VB. */
static inline DWORD *tri_data(struct hwtri *h, DWORD *p, DWORD cmd,
                              const GLfloat *v, unsigned words)
{
    if (RARE(tgl_cfg.cmdreuse) && !h->front)
        return tri_begin(&h->run, p, tgl_list.serial, cmd, ((const DWORD *)v)[0], words);
    *p++ = cmd;
    return p;
}

static void hw_tri(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2)
{
    CPX_BEGIN(t0);
    hw_tri_in(ctx, e0, e1, e2);
    CPX_END(t0, CPX_TRI);
}

/* Tylko duże efekty bez zapisu Z. Nie rozcinamy geometrii ani nie zmieniamy
 * kolejności warstw. Pasy rozdzielają oryginalne nożyczki wzdłuż osi Y. */
static int zs_emit_bands(struct hwtri *h, const GLfloat *a, const GLfloat *b, const GLfloat *c)
{
    struct zb_band band[ZB_SIDE];
    struct zb_rect s = zs_rect(h);
    DWORD en = h->regs[S2C04], sy = h->regs[S2C80];
    int i, n, top = s.t, vw = h->vw;
    if (h->zfmt != 0 || !h->zcand || !(en & EN_BLEND) || h->front || h->sqclip ||
        h->ctx->Light.ShadeModel == GL_FLAT || zb.zrb != h->zrb ||
        zb.gen != tgl_surf_lost_gen || h->W != zb.w || h->H != zb.h)
        return 0;
    zq_test++;
    n = zb_bands(&zb, a, b, c, s, h->ctx->Depth.Func == GL_LESS, band);
    if (!n) return 0;
    zq_pass++;
    zq_parts += n;
    h->sv_p = NULL;
    for (i = 0; i < n; i++) {
        DWORD *p;
        h->regs[S2C80] = 0x8000u | (DWORD)band[i].end | (DWORD)top << 16;
        h->regs[S2C04] = band[i].skip ? en & ~EN_ZTEST : en;
        h->dirty = 1;
        p = reserve(h, 1 + 3*vw);
        p[0] = h->cmd;
        put_vertex(p + 1, a, vw);
        put_vertex(p + 1 + vw, b, vw);
        put_vertex(p + 1 + 2*vw, c, vw);
        tri_commit(h, p + 1 + 3*vw);
        top = band[i].end;
    }
    h->regs[S2C80] = sy;
    h->regs[S2C04] = en;
    h->dirty = 1;
    h->tris++;
    return 1;
}

/* alphaclip=3: po asc_tri. Zostawiamy oryginalny stan Z i kolejność
 * warstw. Bez dowodu pustego pasa obowiązuje wariant 2. */
static int ab_emit(struct hwtri *h, const GLfloat *a, const GLfloat *b,
                   const GLfloat *c, float cc)
{
    struct zb_rect boxes[AB_MAX];
    DWORD sx = h->regs[S2C84], sy = h->regs[S2C80];
    unsigned cut;
    int i, n, vw = h->vw;
    if (h->alpha->side != 64 || (h->alpha_mip && !alpha_base(a, b, c, cc, 64)) || h->front || tgl_cfg.zskip ||
        a[3] != b[3] || a[3] != c[3] || h->unfilled || top_fixed(h))
        return 0;
    h->ab_test++;
    n = ab_bands(hwtex_ab_mask(h->tobj[0]), a, b, c, cc, zs_rect(h), boxes, &cut);
    if (n < 0) return 0;
    h->ab_hit++;
    h->ab_parts += n;
    h->ab_cut += cut;
    h->sv_p = NULL;
    h->run.next = NULL;
    for (i = 0; i < n; i++) {
        DWORD *p;
        h->regs[S2C80] = 0x8000u | (DWORD)boxes[i].t << 16 | boxes[i].b;
        h->regs[S2C84] = h->x84 | (DWORD)boxes[i].l << 16 | boxes[i].r;
        h->dirty = 1;
        p = reserve(h, 1 + 3*vw);
        p[0] = h->cmd;
        put_vertex(p + 1, a, vw);
        put_vertex(p + 1 + vw, b, vw);
        put_vertex(p + 1 + 2*vw, c, vw);
        tri_commit(h, p + 1 + 3*vw);
    }
    h->regs[S2C84] = sx;
    h->regs[S2C80] = sy;
    h->dirty = 1;
    h->tris += n;
    return 1;
}

/* texstrip (docs/41): ten sam trójkąt w rozłącznych pasach nożyczek. Każdy piksel rysuje się raz,
 * więc mieszanie i kolejność się nie zmieniają. Przy jednej teksturze Z jest identyczne co do bitu;
 * przy dwóch układ sam z siebie myli Z pojedynczych pikseli, a pasy to nasilają. */
/* ts[] dopiero przy pierwszym dużym trójkącie stanu: większość stanów (modele) ich nie ma. */
static void ts_prep(struct hwtri *h)
{
    int u;
    for (u = 0; u < h->units; u++) {
        h->ts[u].w = (GLfloat)(1u << h->ts_in[u].lw);
        h->ts[u].h = (GLfloat)(1u << h->ts_in[u].lh);
        h->ts[u].mip = h->ts_in[u].mip;
        h->ts[u].nlev = h->ts_in[u].nlev;
        h->ts[u].k4 = ts_pow4((GLfloat)((int)(h->ts_in[u].bias ^ 0x200u) - 0x200) / 32.0f);
    }
    h->ts_ready = 1;
}

static int ts_emit(struct hwtri *h, const GLfloat *a, const GLfloat *b, const GLfloat *c, float cc)
{
    struct zb_rect s = zs_rect(h);
    struct ts_plan plan;
    DWORD sx = h->regs[S2C84];
    int x, e, vw = h->vw, flat = h->ctx->Light.ShadeModel == GL_FLAT;

    h->ts_seen++;
    if (!h->ts_ready)
        ts_prep(h);
    if (!ts_quick(h->ts, h->units, a, b, c, h->tex0, cc, s.l, s.r))
        return 0;
    h->ts_full++;
    if (!ts_eval(h->ts, h->units, a, b, c, h->tex0, cc, s.l, s.t, s.r, s.b, &plan))
        return 0;
    h->sv_p = NULL;
    h->run.next = NULL;
    for (x = plan.l; x < plan.r; x = e) {
        DWORD *p;
        e = ts_next(&plan, x);
        h->regs[S2C84] = h->x84 | (DWORD)x << 16 | (DWORD)e;
        h->dirty = 1;
        p = reserve(h, 1 + 3*vw);
        p[0] = h->cmd;
        put_vertex(p + 1, a, vw);
        put_vertex(p + 1 + vw, b, vw);
        put_vertex(p + 1 + 2*vw, c, vw);
        if (flat)                           /* kolor ostatniego wierzchołka, jak w hw_tri_in */
            p[5] = p[5 + vw] = ((const DWORD *)c)[4];
        tri_commit(h, p + 1 + 3*vw);
        h->ts_parts++;
    }
    h->regs[S2C84] = sx;
    h->dirty = 1;
    h->tris++;
    h->ts_tris++;
    h->ts_area += plan.area;
    h->ts_ns += plan.ns;
    if (h->opaque)
        tgl_frame_oparea += FABSF(cc) * 0.5f;
    return 1;
}

/* Trójkąt stanu z Z 24 bit: zapis na Z = 1 przy plastrach i skrót do own. Osobna funkcja, żeby
 * droga Z16 nie płaciła za nic ponad jeden warunek. */
static void __attribute__((noinline)) z24_tri(struct hwtri *h, const GLfloat *v0, const GLfloat *v1,
                                              const GLfloat *v2, GLfloat cc)
{
    if (h->zedge && h->zmap.n && v0[2] >= h->ztop && v1[2] >= h->ztop && v2[2] >= h->ztop)
        zmap_settle(h);
    if (h->ownput && FABSF(cc) >= OWN_MINCC)
        own_put(h, v0, v1, v2);
}

/* Trójkąt z górą nożyczek zawężoną przez asc_tri przy Z 24 bit: kopia z Z bliższym o asc_shift.
 * Stan z h->alpha nie ma cieniowania płaskiego ani przesunięcia Z (update). */
static void __attribute__((noinline)) asc_emit(struct hwtri *h, const GLfloat *v0, const GLfloat *v1,
                                               const GLfloat *v2, GLfloat cc)
{
    const GLfloat *v[3] = { v0, v1, v2 };
    GLfloat copy[3][10];
    int vw = h->vw;
    DWORD *p;

    top_copy(v, copy, vw, h->asc_shift);
    h->sv_p = NULL;
    if (ts_large(cc, h->tstrip) && !h->front && ts_emit(h, v[0], v[1], v[2], cc))
        return;
    p = h->front ? front_reserve(h, v[0], v[1], v[2]) : reserve(h, 1 + 3 * vw);
    p = tri_data(h, p, h->cmd, v[0], 3 * vw);
    put_vertex(p, v[0], vw);
    put_vertex(p + vw, v[1], vw);
    put_vertex(p + 2 * vw, v[2], vw);
    tri_commit(h, p + 3 * vw);
    h->tris++;
}

/* coverage (diagnoza): pokrycie i warstwy z trójkąta. Poza hw_tri_in, żeby jej ramka była mała. */
static void __attribute__((noinline)) tri_coverage(struct hwtri *h, const GLfloat *v0, const GLfloat *v1,
                                                   const GLfloat *v2, GLfloat cc)
{
    GLcontext *ctx = h->ctx;
    struct gl_texture_object *obj = h->tobj[0];
    struct gl_texture_image *img = obj ? obj->Image[0][obj->BaseLevel] : NULL;
    int blend = ctx->Color.BlendEnabled & 1;
    int group = blend ? (ctx->Color.BlendDstRGB == GL_ONE ? 2 : 3) : (h->units == 2);
    if (tgl_cfg.coverage == 3) {
        DWORD en = h->regs[S2C04], sx = h->regs[S2C84], sy = h->regs[S2C80];
        int write = !!(en & EN_ZWRITE);
        int uncertain = write && (ctx->Color.AlphaEnabled || ctx->Polygon.OffsetFill);
        struct od_alpha alpha = {0};
        if (group == 3 && (en & EN_ATEST) && !ctx->Color.AlphaEnabled
            && h->units == 1 && !h->spec && (h->aop0 == A_MOD || h->aop0 == A_SEL1)
            && v0[3] == v1[3] && v0[3] == v2[3] && img
            && img->TexFormat == MESA_FORMAT_ARGB4444 && img->_BaseFormat == GL_RGBA
            && img->Width > 1 && img->Height > 1 && img->RowStride >= img->Width) {
            alpha.pixels = img->Data;
            alpha.w = img->Width;
            alpha.h = img->Height;
            alpha.stride = img->RowStride;
        }
        od_triangle(&od_grid, &od_current, v0, v1, v2, cc,
                    (sx >> 16) & 0x1fff, sy >> 16, sx & 0xffff, sy & 0x7fff,
                    (en & EN_ZTEST) ? h->regs[S2C28] >> 29 : 7, write,
                    group == 1 && write && !uncertain, group == 3, uncertain, &alpha);
    }
    if (tgl_cfg.coverage == 4 && h->units && FABSF(cc) >= TS_MINCC && !ctx->Polygon.OffsetFill) {
        struct ts_plan plan;
        struct zb_rect s = zs_rect(h);
        if (!h->ts_ready)
            ts_prep(h);
        if (ts_eval(h->ts, h->units, v0, v1, v2, h->tex0, cc, s.l, s.t, s.r, s.b, &plan))
            coverage_strips(h->units == 2, plan.area, plan.ns, (plan.r - plan.l) / plan.strip);
    }
    if (h->corners && !h->spec && FABSF(cc) >= 8192 && blend && !ctx->Color.AlphaEnabled
        && (h->regs[S2C04] & EN_ATEST) && !ctx->Polygon.OffsetFill)
        coverage_corners(FABSF(cc) * 0.5f, corners_estimate(h->corners, v0, v1, v2, cc));
    coverage_tri(group, obj ? obj->Name : 0,
                 (DWORD)ctx->Color.BlendSrcRGB << 16 | ctx->Color.BlendDstRGB,
                 img ? img->Width : 0, img ? img->Height : 0, h->regs[S2C04],
                 FABSF(cc) * 0.5f,
                 !(((const GLubyte *)&v0[4])[3] | ((const GLubyte *)&v1[4])[3]
                   | ((const GLubyte *)&v2[4])[3]));
}

static void hw_tri_in(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2)
{
    struct hwtri *h = H_(ctx);
    const GLfloat *v0 = vert(ctx, e0), *v1 = vert(ctx, e1), *v2 = vert(ctx, e2);
    GLfloat ex = v0[0] - v2[0], ey = v0[1] - v2[1];
    GLfloat fx = v1[0] - v2[0], fy = v1[1] - v2[1];
    GLfloat cc = ex * fy - ey * fx;         /* y w dół: CCW w GL daje cc < 0 */
    DWORD *p;
    int vw;

    asc_restore(h);
    if (culled(ctx, cc)) {
        h->culled++;
        return;
    }
    if (RARE(h->scis_empty))
        return;
    if (RARE(h->unfilled)) {
        GLuint e[3];
        e[0] = e0; e[1] = e1; e[2] = e2;
        unfilled(h, e, 3, cc);
        return;
    }
#ifdef TGL_WORLD_SCAN
    if (h->world_class)
        world_scan(h, v0, v1, v2, FABSF(cc) * 0.5f);
#endif
    if (RARE(tgl_cfg.zskip) && h->zrb)
        zs_tri(h, v0, v1, v2, cc);
    if (RARE(tgl_cfg.coverage))
        tri_coverage(h, v0, v1, v2, cc);
    sw_end(h);
    if (RARE(h->acut) && ((const GLubyte *)&v0[4])[3] <= tgl_cfg.alphacut
        && ((const GLubyte *)&v1[4])[3] <= tgl_cfg.alphacut
        && ((const GLubyte *)&v2[4])[3] <= tgl_cfg.alphacut) {
        h->ac_dropped++;
        return;
    }
    if ((bgq.open || bgq.used) && bg_tri(h, e0, e1, e2, v0, v1, v2, cc))
        return;
    if (h->z24 && (h->zedge || FABSF(cc) >= OWN_MINCC))
        z24_tri(h, v0, v1, v2, cc);
    if (h->alpha && !h->spec && FABSF(cc) >= 8192) {
        /* Obcinanie geometrii (alphaclip=1) zmieniałoby Z 24 bit, zawsze więc nożyczki. */
        if (tgl_cfg.alphaclip == 2 || tgl_cfg.alphaclip == 3 || top_fixed(h)) {
            if (asc_tri(h, v0, v1, v2, cc) < 0)
                return;
            if (tgl_cfg.alphaclip == 3 && FABSF(cc) >= 65536 && ab_emit(h, v0, v1, v2, cc))
                return;
            if (h->asc_shift) {
                asc_emit(h, v0, v1, v2, cc);
                return;
            }
        } else if (sq_tri(h, v0, v1, v2, h->alpha, cc))
            return;
    }
    if (h->sqclip && sq_tri(h, v0, v1, v2, NULL, cc))
        return;
    if (RARE(tgl_cfg.zskip >= 4) && h->zcand && FABSF(cc) >= 32768 &&
        zs_emit_bands(h, v0, v1, v2))
        return;
    if (RARE(ts_large(cc, h->tstrip)) && !h->front && ts_emit(h, v0, v1, v2, cc))
        return;
    vw = h->vw;
    p = RARE(h->front) ? front_reserve(h, v0, v1, v2) : reserve(h, 1 + 3 * vw);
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
            const GLfloat *v = vert(ctx, nv);
            p = tri_data(h, p, (h->cmd & ~CMD_SLOTS) | code, v, vw);
            put_vertex(p, v, vw);
            h->sv_p = p + vw;
            tri_commit(h, h->sv_p);
            h->tris++;
            if (h->opaque)
                tgl_frame_oparea += FABSF(cc) * 0.5f;
            h->reused++;
            return;
        }
    }
    p = tri_data(h, p, h->cmd, v0, 3 * vw);
    put_vertex(p, v0, vw);
    put_vertex(p + vw, v1, vw);
    put_vertex(p + 2 * vw, v2, vw);
    /* Lista leży w pamięci AGP z łączeniem zapisów: odczyt z niej kosztuje ok. 0,25 µs na
     * słowo, więc poprawki liczymy z wierzchołków źródłowych. */
    if (RARE(ctx->Light.ShadeModel == GL_FLAT))
        p[4] = p[4 + vw] = ((const DWORD *)v2)[4];
    if (RARE(ctx->Polygon.OffsetFill)) {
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
            z = z < h->zbase ? h->zbase : z > h->ztop ? h->ztop : z;
            p[2 + vw * i] = *(const DWORD *)&z;
        }
    }
    tri_commit(h, p + 3 * vw);
    h->tris++;
            if (h->opaque)
                tgl_frame_oparea += FABSF(cc) * 0.5f;
    /* Wierzchołki zmienione dla tego trójkąta (kolor płaski, przesunięcie Z) nie nadają się
     * do ponownego użycia. */
    if (tgl_cfg.vreuse && ctx->Light.ShadeModel != GL_FLAT && !ctx->Polygon.OffsetFill) {
        h->sv[0] = e0; h->sv[1] = e1; h->sv[2] = e2;
        h->sv_p = p + 3 * vw;
        h->sv_serial = tgl_list.serial;
    } else {
        h->sv_p = NULL;
    }
}

static void hw_quad(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2, GLuint e3)
{
    struct hwtri *h = H_(ctx);

    if (h->unfilled) {
        const GLfloat *v0 = vert(ctx, e0), *v1 = vert(ctx, e1);
        const GLfloat *v2 = vert(ctx, e2), *v3 = vert(ctx, e3);
        GLfloat cc = (v2[0] - v0[0]) * (v3[1] - v1[1]) - (v2[1] - v0[1]) * (v3[0] - v1[0]);
        GLuint e[4];
        if (culled(ctx, cc)) {
            h->culled++;
            return;
        }
        if (h->scis_empty)
            return;
        e[0] = e0; e[1] = e1; e[2] = e2; e[3] = e3;
        unfilled(h, e, 4, cc);
        return;
    }
    hw_tri(ctx, e0, e1, e3);
    hw_tri(ctx, e1, e2, e3);
}

static void hw_install_attrs(struct hwtri *h)
{
    GLcontext *ctx = h->ctx;
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    struct tnl_attr_map map[6];
    DWORD fmt, en = h->regs[S2C04];
    GLuint i, n = 0;

    /* x, y, z, rhw, kolor BGRA, [zwierciadlany BGR + mgła], u0, v0, u1, v1 (docs/08) */
    map[n].attrib = _TNL_ATTRIB_POS;    map[n].format = EMIT_4F_VIEWPORT; map[n++].offset = 0;
    map[n].attrib = _TNL_ATTRIB_COLOR0; map[n].format = EMIT_4UB_4F_BGRA; map[n++].offset = 0;
    h->spec = (en & (EN_FOG | EN_SPEC)) != 0;
    if (h->spec) {
        if (en & EN_SPEC) {
            map[n].attrib = _TNL_ATTRIB_COLOR1; map[n].format = EMIT_3UB_3F_BGR; map[n++].offset = 0;
        } else {
            map[n].attrib = 0; map[n].format = EMIT_PAD; map[n++].offset = 3;
        }
        if (en & EN_FOG) {
            map[n].attrib = _TNL_ATTRIB_FOG; map[n].format = EMIT_1UB_1F; map[n++].offset = 0;
        } else {
            map[n].attrib = 0; map[n].format = EMIT_PAD; map[n++].offset = 1;
        }
    }
    for (i = 0; i < (GLuint)h->units; i++) {
        map[n].attrib = _TNL_ATTRIB_TEX0 + i; map[n].format = EMIT_2F; map[n++].offset = 0;
    }
    _tnl_install_attrs(ctx, map, n, h->vp, 0);
    /* _tnl_install_attrs nie zmienia wskaźnika przekształcenia, gdy układ się nie zmienił
     * (swrast_setup ma xyzw w tym samym miejscu), więc ustawiamy go zawsze. */
    for (i = 0; i < tnl->clipspace.attr_count; i++)
        tnl->clipspace.attr[i].vp = h->vp;
    fmt = FMT_BASE | FMT_Z | FMT_RHW | FMT_COLOR | FMT_TRIS;
    h->cmd = CMD_TRI;
    h->vw = 5;
    if (h->spec) {
        fmt |= FMT_SPEC;
        h->vw++;
    }
    h->tex0 = h->vw;
    if (h->units >= 1) {
        fmt |= FMT_TEX0;
        h->vw += 2;
    }
    if (h->units == 2) {
        fmt |= FMT_TEX1;
        h->cmd |= CMD_TEX1;
#ifdef TGL_WORLD_PROBE
        if (!(en & EN_TEX1))
            h->cmd &= ~CMD_TEX1;
#endif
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
    CPX_BEGIN(t0);

    VB->AttribPtr[VERT_ATTRIB_POS] = VB->NdcPtr;
    if (tgl_cfg.zslice && zmap_sync(h))     /* Clear zmienił plaster bez zmiany stanu GL */
        eval_viewport(h);
    hw_install_attrs(h);
    h->sv_p = NULL;                         /* nowy VB: indeksy znaczą co innego */
    h->run.next = NULL;
    h->bsv_p = NULL;
    h->sv_limit = VB->Count;
    h->front_first = h->front = tgl_cfg.frontsort && !(tgl_list.fresh & TGL_LIST_2D) && front_ok(h, VB);
    CPX_END(t0, CPX_START);
}

static void hw_finish(GLcontext *ctx)
{
    sw_end(H_(ctx));
}

static void hw_prim(GLcontext *ctx, GLenum prim)
{
    (void)ctx; (void)prim;
}

/* ------------------------------------------------------------- pas ochronny (W4.1) */

/* Układ przyjmuje współrzędne okna z pasa ochronnego (oryginalny HAL zgłasza D3D
 * −2048…+2047, docs/03) i obcina piksele nożyczkami. Mesa obcina do viewportu, więc pas
 * wolno użyć tylko, gdy viewport obejmuje cały prostokąt nożyczek (inaczej układ narysowałby
 * piksele poza viewportem). */
static int guard_ok(const struct hwtri *h)
{
    const GLcontext *ctx = h->ctx;
    const struct gl_viewport_attrib *v = &ctx->Viewport;
    GLint x0 = 0, y0 = 0, x1 = (GLint)h->W, y1 = (GLint)h->H;

    if (!tgl_cfg.guard || !h->crb)
        return 0;
    if (ctx->Scissor.Enabled) {
        x0 = MAX2(ctx->Scissor.X, 0);
        x1 = MIN2(ctx->Scissor.X + ctx->Scissor.Width, x1);
        y0 = MAX2(ctx->Scissor.Y, 0);
        y1 = MIN2(ctx->Scissor.Y + ctx->Scissor.Height, y1);
    }
    return v->X <= x0 && v->X + v->Width >= x1 && v->Y <= y0 && v->Y + v->Height >= y1;
}

/* Wołane przez łatkę Mesy 0003 (clip_elt_triangles) przed obcinaniem trójkąta. Trójkąt
 * wychodzący tylko za boki viewportu, z wierzchołkami w pasie ochronnym, idzie do układu bez
 * obcinania: dla wierzchołków poza viewportem liczymy współrzędne okna sami (Mesa zeruje dla
 * nich współrzędne rzutowane), kopie wierzchołków leżą za VB->Count jak wierzchołki z
 * obcinania Mesy. */
static GLboolean hw_clip_tri(GLcontext *ctx, GLuint e0, GLuint e1, GLuint e2, GLubyte ormask)
{
    struct hwtri *h = H_(ctx);
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    struct vertex_buffer *VB = &tnl->vb;
    const GLfloat (*coord)[4] = (const GLfloat (*)[4])VB->ClipPtr->data;
    const GLfloat lo = -(GLfloat)tgl_cfg.guardlim, hi = (GLfloat)tgl_cfg.guardlim - 1;
    GLuint e[3], i, vsize = tnl->clipspace.vertex_size;
    GLfloat w[3][4];

    if (!h || !h->guard || (ormask & ~(CLIP_RIGHT_BIT | CLIP_LEFT_BIT | CLIP_TOP_BIT | CLIP_BOTTOM_BIT)))
        return GL_FALSE;
    if (VB->ClipPtr->stride != 4 * sizeof(GLfloat) || VB->Count + 3 > VB->Size)
        return GL_FALSE;
    e[0] = e0; e[1] = e1; e[2] = e2;
    for (i = 0; i < 3; i++) {
        const GLfloat *c;
        GLfloat oow;
        if (!VB->ClipMask[e[i]])
            continue;
        c = coord[e[i]];
        if (!(c[3] > 0.0f))
            return GL_FALSE;
        oow = 1.0F / c[3];
        w[i][0] = h->vp[MAT_SX] * (c[0] * oow) + h->vp[MAT_TX];
        w[i][1] = h->vp[MAT_SY] * (c[1] * oow) + h->vp[MAT_TY];
        w[i][2] = h->vp[MAT_SZ] * (c[2] * oow) + h->vp[MAT_TZ];
        w[i][3] = oow;
        if (!(w[i][0] >= lo && w[i][0] <= hi && w[i][1] >= lo && w[i][1] <= hi)) {
            h->guard_far++;
            return GL_FALSE;
        }
    }
    for (i = 0; i < 3; i++) {
        GLubyte *dst;
        if (!VB->ClipMask[e[i]])
            continue;
        dst = tnl->clipspace.vertex_buf + (VB->Count + i) * vsize;
        memcpy(dst, tnl->clipspace.vertex_buf + e[i] * vsize, vsize);
        memcpy(dst, w[i], sizeof w[i]);
        e[i] = VB->Count + i;
    }
    h->guarded++;
    hw_tri(ctx, e[0], e[1], e[2]);
    return GL_TRUE;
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
        tnl->Driver.Render.ClipTri = NULL;
        return;
    }
    tnl->Driver.Render.ClipTri = tgl_cfg.guard ? hw_clip_tri : NULL;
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
    /* swrast może pisać do bufora Z (rysowanie, Clear, glDrawPixels): granice zskip nieważne. */
    if (tgl_cfg.zskip && ctx->Depth.Mask)
        zb_forget(&zb);
    own.gen++;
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
    h->tstrip = TS_NEVER;
    h->ctx = ctx;
    zmap_sync(h);                           /* całe Z; bez zslice nic już tego nie zmienia */
#ifdef TGL_WORLD_PROBE
    h->world_mode = GetPrivateProfileIntA("gl", "worldprobe", 0, TGL_INI);
#endif
    h->fbcur = -1;
    _swrast_GetDeviceDriverReference(ctx)->SpanRenderStart = span_start;
    return h;
}

/* Wpis licznika swrast dla powodów r i szczegółu z eval_*; ostatni wpis zbiera resztę. */
static int fb_find(struct hwtri *h, GLuint r)
{
    int i;

    for (i = 0; i < h->nfb; i++) {
        const struct fbsig *s = &h->fb[i];
        if (s->r == r && s->why == h->why && s->a == h->wa && s->b == h->wb && s->c == h->wc)
            return i;
    }
    if (h->nfb == NFB - 1) {
        h->fb[NFB - 1].r = ~0u;
        return NFB - 1;
    }
    h->fb[i].r = r;
    h->fb[i].why = h->why;
    h->fb[i].a = h->wa;
    h->fb[i].b = h->wb;
    h->fb[i].c = h->wc;
    h->nfb++;
    return i;
}

/* RunPipeline tnl: przy log=1 liczy przebiegi, wierzchołki i czas rysowania przez swrast
 * według powodu (h->fbcur ustawia update). */
void hwtri_run_pipeline(GLcontext *ctx)
{
    struct hwtri *h = H_(ctx);

    tgl_list_take();

    if (tgl_cfg.cpuprof) {
        unsigned long long t0 = tgl_tsc();
        cpuprof_pipeline(ctx);
        _tnl_run_pipeline(ctx);
        cpuprof_pipe_time(tgl_tsc() - t0);
        return;
    }
    if (h && h->fbcur >= 0) {
        struct fbsig *s = &h->fb[h->fbcur];
        unsigned long long t0 = tgl_tsc();
        s->verts += TNL_CONTEXT(ctx)->vb.Count;
        _tnl_run_pipeline(ctx);
        s->cyc += tgl_tsc() - t0;
        s->runs++;
        return;
    }
    _tnl_run_pipeline(ctx);
}

static void fb_log(struct hwtri *h)
{
    unsigned long long cms = tgl_cyc_ms();
    int i;

    for (i = 0; i < NFB; i++) {
        const struct fbsig *s = &h->fb[i];
        DWORD w = s->why & 0xFF;
        if (!s->runs)
            continue;
        tgl_log("hwtri: swrast: powody %05lx, %s%s (jednostka %lu: %lx %lx %lx): przebiegów %lu,"
                " wierzchołków %lu, %lu ms", (DWORD)s->r, w < W_N ? why_name[w] : "?",
                s->r == ~0u ? "inne" : "", s->why >> 8, s->a, s->b, s->c, s->runs, s->verts,
                cms ? (DWORD)(s->cyc / cms) : 0);
    }
}

void hwtri_destroy(struct hwtri *h)
{
    if (!h)
        return;
    if (tgl_cfg.zskip >= 4) {
        zb_forget(&zb);
    }
    tgl_list_take();
    if (bgq.owner == h) {
        hwtri_bg_flush(1);
        bgq.owner = NULL;
        if (tgl_cfg.bgdefer)
            bg_log();
    }
    if (tgl_cfg.frontsort && fq.owner == h) {
        hwtri_front_flush();
        fq.owner = NULL;
        tgl_log("hwtri: frontsort: grup %lu, przesuniętych %lu", fq.groups, fq.moved);
        fq.groups = fq.moved = 0;
    }
    if (tgl_list.owner == h)
        tgl_list.owner = NULL;
#ifdef TGL_WORLD_PROBE
#ifdef TGL_WORLD_SCAN
    world_report(h);
#endif
    tgl_log("worldprobe=%lu states=%lu mod=%lu mip0=%lu mip1=%lu",
            h->world_mode, h->world_states, h->world_mod, h->world_mip[0], h->world_mip[1]);
#endif
    if (tgl_cfg.cmdreuse)
        tgl_log("hwtri: cmdreuse=1 full=%lu single=%lu saved_dw=%lu",
                h->run.full, h->run.single, h->run.full + h->run.single);
    tgl_log("hwtri: trójkątów %lu, odrzuconych %lu, linii i punktów przez swrast %lu, przełączeń %lu,"
            " Clear przez układ %lu, przez swrast %lu, bloków tekstur %lu, z jednym nowym"
            " wierzchołkiem %lu", h->tris, h->culled,
            h->swprims, h->switches, h->clears, h->swclears, h->texblocks, h->reused);
    tgl_log("hwtri: linii %lu, punktów %lu (czworokąty w liście), Clear czworokątem %lu",
            h->lines, h->points, h->qclears);
    if (tgl_n2d_after || tgl_n2d_alone || tgl_n2d_stale)
        tgl_log("hwtri: sync2d=%d: operacji 2D prosto za trójkątem %lu, pojedynczych trójkątów po operacjach 2D"
                " tuż przed zmianą stanu %lu, podmian tekstury bez zmiany jej rejestrów %lu", tgl_cfg.sync2d,
                tgl_n2d_after, tgl_n2d_alone, tgl_n2d_stale);
    tgl_n2d_after = tgl_n2d_alone = tgl_n2d_stale = 0;
    if (tgl_cfg.alphaclip == 3)
        tgl_log("alphaband: test=%lu hit=%lu parts=%lu cut_kpx=%lu",
                h->ab_test, h->ab_hit, h->ab_parts, (DWORD)(h->ab_cut / 1000));
    if (tgl_cfg.alphaclip == 2 || tgl_cfg.alphaclip == 3)
        tgl_log("hwtri: alphaclip=%d: zawężonych nożyczek %lu, pominiętych %lu, pole poza nożyczkami"
                " %lu tys. px", tgl_cfg.alphaclip, h->asc_tris, h->asc_dropped, (DWORD)(h->asc_saved / 1000));
    else if (tgl_cfg.alphaclip)
        tgl_log("hwtri: alphaclip: obciętych %lu, pominiętych %lu, dodatkowych %lu",
                h->alpha_clipped, h->alpha_dropped, h->alpha_extra);
    if (tgl_cfg.alphacut)
        tgl_log("hwtri: alphacut %d: pominiętych trójkątów %lu", tgl_cfg.alphacut, h->ac_dropped);
    if (tgl_cfg.texstrip)
        tgl_log("hwtri: texstrip=%d: trójkątów %lu, pasów %lu, %lu tys. px, przewidywany zysk %lu ms;"
                " sprawdzonych dużych %lu, w tym pełną regułą %lu",
                tgl_cfg.texstrip, h->ts_tris, h->ts_parts, (DWORD)(h->ts_area / 1000), (DWORD)(h->ts_ns / 1e6),
                h->ts_seen, h->ts_full);
    if (tgl_cfg.sqclip)
        tgl_log("hwtri: sqclip: obciętych %lu, pominiętych %lu, dodatkowych trójkątów %lu,"
                " EQUAL z dowodem %lu, bez %lu",
                h->sq_clipped, h->sq_dropped, h->sq_extra, own.hits, own.misses);
    if (tgl_cfg.zslice)
        tgl_log("hwtri: zslice=%d: pominiętych czyszczeń Z %lu, dorównań do 1 %lu%s", tgl_cfg.zslice,
                zm.skips, zm.settles, zm.stop ? ", wyłączone w trakcie" : "");
    if (tgl_cfg.guard)
        tgl_log("hwtri: guard: trójkątów w pasie ochronnym %lu, poza nim (obcina Mesa) %lu",
                h->guarded, h->guard_far);
    fb_log(h);
    hwtex_log_stats();
    if (tgl_cfg.cpuprof)
        cpuprof_log();                      /* przed tgl_prof_log, które zeruje licznik klatek */
    tgl_prof_log();
    if (tgl_cfg.grid)
        tgl_grid_dump();
    free(h);
}

static void update(GLcontext *ctx);

void hwtri_update(GLcontext *ctx)
{
    unsigned long long t0;

    tgl_list_take();
    t0 = tgl_tsc();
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
    h->asc_on = 0;                          /* eval_buffers ustawia nożyczki i test Z od nowa */
    h->asc_shift = 0;
    {
        CPX_BEGIN(t0);
        eval_buffers(h);
        CPX_END(t0, CPX_BUF);
    }
    h->why = h->wa = h->wb = h->wc = 0;
    {
        CPX_BEGIN(t0);
        r = eval_reasons(h);
        CPX_END(t0, CPX_REASONS);
    }
    if (!r) {
        CPX_BEGIN(t0);
        r |= eval_blend(h);
        CPX_END(t0, CPX_BLEND);
    }
    if (!r) {
        CPX_BEGIN(t0);
        r |= eval_tex(h);
        CPX_END(t0, CPX_TEX);
    }
    h->sqclip = 0;
    if (!r) {
        CPX_BEGIN(t0);
        eval_regs(h);
        CPX_END(t0, CPX_REGS);
    }
    if (!r) {
        CPX_BEGIN(t0);
        eval_viewport(h);
        CPX_END(t0, CPX_VIEW);
    }
    if (!r) {
        CPX_BEGIN(t0);
        h->zskipping = 0;
        h->zcand = tgl_cfg.zskip && h->zrb
                   && (h->regs[S2C04] & (EN_ZTEST | EN_ZWRITE)) == EN_ZTEST
                   && (ctx->Depth.Func == GL_LESS || ctx->Depth.Func == GL_LEQUAL)
                   && !(h->regs[S2C00] & C00_STENCIL) && !ctx->Polygon.OffsetFill;
        h->zedge = tgl_cfg.zslice && (h->regs[S2C04] & EN_ZTEST) && h->zfmt == 3
                   && (ctx->Depth.Func == GL_LESS || ctx->Depth.Func == GL_EQUAL
                       || ctx->Depth.Func == GL_GEQUAL || ctx->Depth.Func == GL_NOTEQUAL);
        h->sqclip = sqclip_ok(h);
        h->sqband = h->ownput = 0;
        if (top_fixed(h)) {
            h->sqband = h->sqclip;
            own_state(h);
        }
        h->z24 = h->zedge || h->ownput;
        h->guard = guard_ok(h);
        h->tstrip = !h->units || h->units > tgl_cfg.texstrip || !h->ts_big || h->unfilled
                    || ctx->Polygon.OffsetFill ? TS_NEVER : h->units == 2 ? TS_LARGE2 : TS_LARGE1;
        bg_eval(h);
        h->light = h->sqclip && tgl_cfg.sqclip == 2 ? hwtex_light_bounds(h->tobj[0]) : NULL;
        /* EN_ATEST bez testu aplikacji oznacza bezpieczną ścieżkę alphazero. */
        if (!(h->regs[S2C04] & EN_ATEST) || ctx->Color.AlphaEnabled
            || ctx->Polygon.OffsetFill || ctx->Light.ShadeModel == GL_FLAT || h->sqclip)
            h->alpha = NULL;
        CPX_END(t0, CPX_REST);
    } else {
        h->units = 0;
        h->tobj[0] = h->tobj[1] = NULL;
        h->ntb = 0;
        h->bgsafe = h->bgsky = 0;
    }
    h->swrites = ctx->Stencil._Enabled && (ctx->Stencil.WriteMask[0] & 0xFF)
                 && (ctx->Stencil.FailFunc[0] != GL_KEEP || ctx->Stencil.ZFailFunc[0] != GL_KEEP
                     || ctx->Stencil.ZPassFunc[0] != GL_KEEP || ctx->Stencil._TestTwoSide);
    if (h->swrites && h->zrb && h->zfmt == 3)
        *tgl_vrb_stencil(h->zrb) = -1;
    h->opaque = !ctx->Color.BlendEnabled && ctx->Color.ColorMask[0][0] && ctx->Color.ColorMask[0][1]
                && ctx->Color.ColorMask[0][2] && (ctx->Color.ColorMask[0][3] || !h->dalpha);
    h->dirty = 1;
    if (r != h->reasons && h->logs < 40) {
        h->logs++;
        tgl_log("hwtri: %s (powody %05lx)", r ? "swrast" : "układ", (DWORD)r);
    }
    h->reasons = r;
    h->fbcur = r && tgl_cfg.log ? fb_find(h, r) : -1;
    install(h, r == 0);
}

/*
 * Wypełnienie prostokąta silnikiem 2D wprost w liście ICD, bez Blt HAL-a (G5). Tak robi
 * Clear oryginał w D3D (zapis list D3DBENCH, test clear): cel 0x2150 (offset/16, pitch/16
 * od bitu 22), kolor 0x2158, 0x215C = ~0, pozycja 0x2138, rozmiar 0x2140, 0x2128 = 0x4004,
 * komenda 0x2124 (ROP 0xF0, format, wypełnienie), a po nim dwa razy wypełnienie 1×1 w tym
 * samym miejscu; powtarzamy je jak oryginał (prawdopodobnie domykają pracę 2D przed
 * następnym 3D). v to cały piksel w formacie bufora: 16 albo 32 bity (Z24S8: Z << 8 | S,
 * jak Clear D3D oryginału). 1: zapisane do listy.
 */
static int list_fill(struct gl_renderbuffer *rb, int x, int y, int w, int h, DWORD v)
{
    DWORD off, pitch, cmd, *p;
    int cpp;

    if (!tgl_list.ok || !tgl_vrb_hw(rb, &off, &pitch) || (off & 15) || (pitch & 15)
        || pitch > 0x3FF0 || x < 0 || y < 0 || x + w > 0x7FFF || y + h > 0x7FFF)
        return 0;
    if (tgl_list_room_2d(24) != TGL_HW_OK || !tgl_list.ok)
        return 0;
    cpp = tgl_vrb_cpp(rb);
    cmd = 0xF0000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(cpp) | 2u;
    p = tgl_list.p;
    *p++ = REG(0x2150); *p++ = off >> 4 | pitch >> 4 << 22;
    *p++ = REG(0x2158); *p++ = cpp == 2 ? v & 0xFFFF : v;
    *p++ = REG(0x215C); *p++ = 0xFFFFFFFFu;
    *p++ = REG(0x2138); *p++ = (DWORD)x << 16 | (DWORD)y;
    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = REG(0x2128); *p++ = 0x4004u;
    *p++ = REG(0x2124); *p++ = cmd;
    *p++ = REG(0x2140); *p++ = 0x00010001u;
    *p++ = REG(0x2124); *p++ = cmd;
    *p++ = REG(0x2140); *p++ = 0x00010001u;
    *p++ = REG(0x2124); *p++ = cmd;
    tgl_list.p = tgl_list.p2d = p;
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

/*
 * Wypełnienie czworokątem silnika 3D: kolor z maską, Z (zfunc i Z w jednostkach bufora) oraz
 * szablon (ALWAYS i REPLACE wartością Clear z maską zapisu). Rejestry na ten czas idą jako
 * różnice względem wysłanych, potem emit_state odtwarza stan rysowania (h->dirty).
 */
static int quad_fill(struct hwtri *h, int x, int y, int w, int hh, int color, int depth,
                     int stencil, GLenum zfunc, GLfloat z)
{
    GLcontext *ctx = h->ctx;
    DWORD r[NSTATE], en = EN_BASE, c00 = 0x10, fmt, *p;
    GLfloat q[4][10], x0 = x - 0.5f, x1 = x + w - 0.5f, y0 = y - 0.5f, y1 = y + hh - 0.5f;
    GLubyte c[4];
    int i, n;

    if (!tgl_list.ok || !h->crb || (!color && !depth && !stencil))
        return 0;
    asc_restore(h);
    memcpy(r, h->regs, sizeof r);
    r[S2C3C] = 0x41000000u;
    r[S2C94] = color ? color_mask(h, ctx->Color.ColorMask[0], &en, &r[S2C3C]) : 0;
    if (depth) {
        en |= EN_ZTEST | EN_ZWRITE;
        r[S2C28] = (r[S2C28] & 0x1FFFFFFFu) | (DWORD)(zfunc - GL_NEVER) << 29;
    }
    r[S2C34] = 0xE0000000u;
    r[S2C80] = 0x8000u | (h->H & 0x7FFF);   /* cały bufor: prostokąt wyznaczają wierzchołki */
    r[S2C84] = h->x84 | (h->W & 0xFFFF);
    if (stencil) {
        c00 |= C00_STENCIL;
        r[S2C60] = ctx->Stencil.WriteMask[0] & 0xFF;
        r[S2C64] = 0xFF;
        r[S2C68] = ctx->Stencil.Clear & 0xFF;
        r[S2C6C] = r[S2C24];
        r[S2C70] = (DWORD)(GL_ALWAYS - GL_NEVER) << 25 | 2u << 22 | 2u << 19 | 2u << 16
                 | (r[S2C28] & 0x1FFF);
        h->opt = 1;
    }
    r[S2C00] = c00;
    r[S2C04] = en;
    /* Dwa trójkąty w jednym stanie: po operacjach 2D drugi czeka na pierwszy, bez trójkąta poza ekranem. */
    tgl_list.fresh &= ~TGL_LIST_2D;
    p = reserve(h, 2 * NSTATE + 1 + 2 + 4 * 5);
    n = h->opt ? NSTATE : NBASE;
    for (i = 0; i < n; i++)
        if (h->sent[i] != r[i]) {
            *p++ = REG(st_reg[i]);
            *p++ = r[i];
            h->sent[i] = r[i];
        }
    fmt = FMT_BASE | FMT_Z | FMT_RHW | FMT_COLOR | FMT_TRIS;
    if (h->sent_fmt != fmt) {
        *p++ = fmt;
        h->sent_fmt = fmt;
    }
    UNCLAMPED_FLOAT_TO_UBYTE(c[0], ctx->Color.ClearColor[0]);
    UNCLAMPED_FLOAT_TO_UBYTE(c[1], ctx->Color.ClearColor[1]);
    UNCLAMPED_FLOAT_TO_UBYTE(c[2], ctx->Color.ClearColor[2]);
    UNCLAMPED_FLOAT_TO_UBYTE(c[3], ctx->Color.ClearColor[3]);
    for (i = 0; i < 4; i++) {
        DWORD argb = (DWORD)c[3] << 24 | (DWORD)c[0] << 16 | (DWORD)c[1] << 8 | c[2];
        q[i][0] = (i == 0 || i == 3) ? x0 : x1;
        q[i][1] = i < 2 ? y0 : y1;
        q[i][2] = z;
        q[i][3] = 1.0f;
        memcpy(&q[i][4], &argb, sizeof argb);
    }
    p[0] = CMD_TRI;
    for (i = 0; i < 3; i++)
        memcpy(p + 1 + 5 * i, q[i], 5 * sizeof(DWORD));
    p += 16;
    p[0] = (CMD_TRI & ~CMD_SLOTS) | CMD_FAN;
    memcpy(p + 1, q[3], 5 * sizeof(DWORD));
    tgl_list.p = p + 6;
    tgl_list.p2d = NULL;
    tgl_list.tri_cmd = CMD_TRI;
    tgl_list.tri_vw = 5;
    tgl_list.tri_w = (int)h->W;
    h->dirty = 1;
    h->sv_p = NULL;
    return 1;
}

/* Clear czworokątem: kolor z maską oraz Z albo szablon bufora 24+8, gdy druga składowa ma zostać,
 * a nie znamy jej wartości (wypełnienie 2D pisze całe słowo). */
static int quad_clear(struct hwtri *h, int x, int y, int w, int hh, int color, int depth,
                      int stencil)
{
    GLfloat z = depth ? h->zbase + (GLfloat)h->ctx->Depth.Clear * h->zinv : 0.0f;

    if (!quad_fill(h, x, y, w, hh, color, depth, stencil, GL_ALWAYS, z))
        return 0;
    h->qclears++;
    return 1;
}

/* Plastry Z: rysowanie na samym Z = 1 z testem, który odróżnia 1 od "dalej niż plaster" (LESS,
 * EQUAL, GEQUAL, NOTEQUAL). Raz na klatkę zapisujemy dokładnie 1 tam, gdzie od Clear nic nie
 * narysowano; bufor ma wtedy to samo, co po prawdziwym czyszczeniu. Tło gier idzie z LEQUAL
 * i tu nie trafia. Program, który robi to stale, dostaje zwykłe czyszczenie. */
static void zmap_settle(struct hwtri *h)
{
    struct tgl_zmap *m = tgl_vrb_zmap(h->zrb);

    if (m->exact)
        return;
    m->exact = 1;
    if (quad_fill(h, 0, 0, (int)h->W, (int)h->H, 0, 1, 0, GL_LESS, h->ztop) && ++zm.settles == 16) {
        zm.stop = 1;
        tgl_log("hwtri: zslice wyłączone: program rysuje na Z = 1 z testem innym niż LEQUAL");
    }
}

/* Pełny Clear Z24S8. top: do 1; keep: szablon już jest taki, jaki ma być. 1: bufora nie trzeba
 * czyścić. 0: trzeba, a odwzorowanie jest już takie jak po czyszczeniu. */
static int zmap_clear(struct hwtri *h, int top, int keep)
{
    struct tgl_zmap *m = tgl_vrb_zmap(h->zrb);
    int k = 0, skip = 0;

    if (top && !zm.stop)
        while (1 << k < tgl_cfg.zslice)
            k++;
    if (k && keep && m->k == k && m->n + 1 < 1 << k && m->lost == tgl_lost_n) {
        m->n++;
        m->exact = 0;
        zm.skips++;
        skip = 1;
    } else {
        m->k = k;
        m->n = 0;
        m->exact = 1;
        m->lost = tgl_lost_n;
    }
    if (zmap_sync(h))
        eval_viewport(h);
    return skip;
}

/* Po Clear szablonu (albo Clear słowem Z24S8 z szablonem s): co wiemy o całym buforze. */
static void stencil_cleared(struct hwtri *h, int s, int full)
{
    int *su = tgl_vrb_stencil(h->zrb);

    if (h->swrites || (!full && *su != s))
        *su = -1;                           /* rysowanie bez zmiany stanu może go zaraz zmienić */
    else
        *su = s;
}

/* Z okna na wartość bufora o danej liczbie bitów, tak jak zamienia ją układ przy rysowaniu
 * (część całkowita Z * 2^bity, PIPETEST z), dla wypełnienia 2D. */
static DWORD z_fill_value(const struct hwtri *h, GLclampd z, int bits)
{
    double one = (double)(1u << bits), v = (h->zbase + z * h->zinv) * one;

    return v >= one - 1 ? (1u << bits) - 1 : (DWORD)v;
}

/* Bajt szablonu, który ma zostać w Z24S8 po Clear Z (i szablonu, gdy jest w masce); -1: nie
 * jest wspólny dla całego bufora i trzeba czyścić samo Z (quad_clear). */
static int clear_stencil_byte(const struct hwtri *h, GLbitfield mask)
{
    const GLcontext *ctx = h->ctx;
    int su = tgl_vrb_stencil(h->zrb)[0], wm = ctx->Stencil.WriteMask[0] & 0xFF;

    if (!ctx->DrawBuffer->Attachment[BUFFER_STENCIL].Renderbuffer)
        return 0;                           /* format bez szablonu */
    if (!(mask & BUFFER_BIT_STENCIL) || !wm)
        return su;
    if (wm == 0xFF)
        return ctx->Stencil.Clear & 0xFF;
    return su < 0 ? -1 : (su & ~wm) | (ctx->Stencil.Clear & wm);
}

GLbitfield hwtri_clear(GLcontext *ctx, GLbitfield mask)
{
    struct hwtri *h = H_(ctx);
    struct gl_framebuffer *fb = ctx->DrawBuffer;
    int x, y, w, hh, did = 0, flushed = 0, qc = 0, qd = 0, qs = 0, zfull = 0, full;
    const GLubyte *cm = ctx->Color.ColorMask[0];
    int call = cm[0] && cm[1] && cm[2] && (cm[3] || !(h && h->dalpha));
    GLbitfield cbit;

    tgl_list_take();
    if (!h || (h->reasons & F_BUFMASK))
        return mask;
    tgl_prof_mark();
    /* Odroczone tło przed Clear. Clear koloru albo szablonu odroczenia nie kończy:
     * piksele z Z = 0xFFFF nadal mają kolor sprzed tła. Clear Z zaczyna je od nowa. */
    hwtri_bg_flush(!!(mask & BUFFER_BIT_DEPTH));
    if (mask & BUFFER_BIT_DEPTH)
        own.gen++;
    x = fb->_Xmin;
    w = fb->_Xmax - fb->_Xmin;
    hh = fb->_Ymax - fb->_Ymin;
    y = (int)fb->Height - fb->_Ymax;
    if (w <= 0 || hh <= 0)
        return mask & ~(BUFFER_BITS_COLOR | BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL);
    /* Bufory zamaskowane w całości: nic do zrobienia, także przez swrast. */
    if (!cm[0] && !cm[1] && !cm[2] && !(cm[3] && h->dalpha))
        mask &= ~BUFFER_BITS_COLOR;
    if (!ctx->Depth.Mask)
        mask &= ~BUFFER_BIT_DEPTH;
    if (h->zfmt == 3 && !(ctx->Stencil.WriteMask[0] & 0xFF))
        mask &= ~BUFFER_BIT_STENCIL;
    full = !x && !y && (GLuint)w == h->W && (GLuint)hh == h->H;
    cbit = 1u << fb->_ColorDrawBufferIndexes[0];
    /* Gdy Clear Z nie pójdzie przez układ, swrast i tak wyzeruje granice (span_start). */
    if (tgl_cfg.zskip && (mask & BUFFER_BIT_DEPTH) && h->zrb && ctx->Depth.Mask) {
        GLfloat zc = (GLfloat)ctx->Depth.Clear;
        zb_sync(&zb, h->zrb, h->W, h->H, tgl_surf_lost_gen);
        zb_clear(&zb, x, y, w, hh, zc <= 0 ? 0 : zc >= 1 ? 65535 : (unsigned)(zc * 65535.0f));
    }
    if (tgl_cfg.coverage == 3)
        od_clear(&od_grid, &od_current, x, y, w, hh, !!(mask & cbit),
                 (mask & BUFFER_BIT_DEPTH) && h->zrb && ctx->Depth.Mask,
                 (unsigned)(ctx->Depth.Clear * 65535));
    /* Z24S8: całe słowo naraz (Z << 8 | szablon) wypełnieniem 2D, gdy wiadomo, jaki szablon ma
     * zostać: format bez szablonu, Clear obu albo szablon wszędzie ten sam (docs/42). */
    if ((mask & BUFFER_BIT_DEPTH) && h->zrb && h->zfmt == 3) {
        int s = clear_stencil_byte(h, mask), su = *tgl_vrb_stencil(h->zrb);
        int top = ctx->Depth.Clear >= 1.0;

        zfull = top && full;
        if (zmap_sync(h))
            eval_viewport(h);
        if (full && zmap_clear(h, top, !(mask & BUFFER_BIT_STENCIL) || (s >= 0 && s == su))) {
            mask &= ~(BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL);
        } else if (s >= 0 && hw_fill(h->zrb, x, y, w, hh,
                                     z_fill_value(h, ctx->Depth.Clear, 24) << 8 | (DWORD)s, &flushed)) {
            did++;
            mask &= ~(BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL);
            stencil_cleared(h, s, full);
        }
    }
    /* Kolor z maską, samo Z 24 bit albo sam szablon: czworokąt 3D (quad_clear). */
    if ((mask & cbit) && !call)
        qc = 1;
    if ((mask & BUFFER_BIT_DEPTH) && h->zrb && h->zfmt == 3 && ctx->Depth.Mask)
        qd = 1;
    if ((mask & BUFFER_BIT_STENCIL) && h->zrb && h->zfmt == 3
        && (ctx->Stencil.WriteMask[0] & 0xFF))
        qs = 1;
    if ((qc || qd || qs) && quad_clear(h, x, y, w, hh, qc, qd, qs)) {
        did++;
        if (qc)
            mask &= ~cbit;
        if (qd)
            mask &= ~BUFFER_BIT_DEPTH;
        if (qs) {
            int wm = ctx->Stencil.WriteMask[0] & 0xFF, su = *tgl_vrb_stencil(h->zrb);
            mask &= ~BUFFER_BIT_STENCIL;
            if (wm != 0xFF && su < 0)
                stencil_cleared(h, -1, full);
            else
                stencil_cleared(h, (wm == 0xFF ? 0 : su & ~wm) | (ctx->Stencil.Clear & wm), full);
        }
    }
    if ((mask & cbit) && call) {
        GLubyte c[4];
        DWORD v;
        UNCLAMPED_FLOAT_TO_UBYTE(c[0], ctx->Color.ClearColor[0]);
        UNCLAMPED_FLOAT_TO_UBYTE(c[1], ctx->Color.ClearColor[1]);
        UNCLAMPED_FLOAT_TO_UBYTE(c[2], ctx->Color.ClearColor[2]);
        UNCLAMPED_FLOAT_TO_UBYTE(c[3], ctx->Color.ClearColor[3]);
        v = h->cpp == 2 ? (DWORD)(((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | (c[2] >> 3))
                        : (DWORD)c[3] << 24 | (DWORD)c[0] << 16 | (DWORD)c[1] << 8 | c[2];
        did++;
        if (hw_fill(h->crb, x, y, w, hh, v, &flushed))
            mask &= ~cbit;
    }
    if ((mask & BUFFER_BIT_DEPTH) && h->zrb && h->zfmt == 0 && ctx->Depth.Mask) {
        DWORD zv = z_fill_value(h, ctx->Depth.Clear, 16);
        did++;
        if (hw_fill(h->zrb, x, y, w, hh, zv, &flushed)) {
            mask &= ~BUFFER_BIT_DEPTH;
            zfull = zv == 0xFFFFu && full;
        }
    }
    if (did)
        h->clears++;
    if (tgl_cfg.earlyclear && did && !flushed && !(qc || qd || qs) && full)
        tgl_list_after_clear();
    if (mask & (BUFFER_BITS_COLOR | BUFFER_BIT_DEPTH | BUFFER_BIT_STENCIL))
        h->swclears++;
    else if (tgl_cfg.bgdefer && zfull && h->crb)
        bg_open(h);                         /* po tgl_list_after_clear, które kończy odroczenie */
    return mask;
}

void hwtri_flush(GLcontext *ctx, int api)
{
    (void)ctx;
    tgl_list_take();
    if (tgl_cfg.lazyfinish) {
        /* glFlush wymaga tylko, żeby polecenia kiedyś się wykonały: zajęty układ dostanie
         * resztę z następną listą, albo z wątku po SwapBuffers. Także
         * glFlush przed glFinish i SwapBuffers czekał na układ (G5: 2,4 ms na klatkę).
         * Przy glFlush wołanym przez program resztę przejmuje wątek: postęp także wtedy, gdy
         * program już nic nie wyśle (docs/13 §6). Finish i SwapBuffers mają własne drogi. */
        tgl_list_kick_idle();
        if (api)
            tgl_list_handoff();
        return;
    }
    if (tgl_list.ok)
        tgl_list_flush();
}

void hwtri_finish(GLcontext *ctx)
{
    (void)ctx;
    tgl_list_take();
    if (tgl_cfg.lazyfinish) {
        /* Odstępstwo od specyfikacji (opcja): bez czekania na koniec pracy układu. */
        tgl_list_kick_idle();
        return;
    }
    if (tgl_list.ok) {
        unsigned long long t0;
        tgl_list_flush();
        t0 = tgl_tsc();
        tgl_list_idle(1000);
        TP_ADD(TP_FINISH, t0);
    }
}
