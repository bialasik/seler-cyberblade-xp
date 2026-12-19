/* W4.0 (docs/27): profil CPU ścieżki tablic wierzchołków, opcja cpuprof=1 (wymaga log=1).
 *
 * Mierzy, bez zmiany obrazu:
 *  - glDrawElements całe (walidacja stanu Mesy, vbo) i w nim draw_prims tnl,
 *  - czas każdego etapu potoku tnl, w etapie render osobno budowę wierzchołków (emisja),
 *  - blokady LockArraysEXT: rysowań na blokadę, wierzchołków przeliczanych przez TNL
 *    i ile z nich miało już tę samą pozycję i macierz w tej samej blokadzie (zadanie 05),
 *  - przesunięcia bazy (min_index != 0, vbo_rebase_prims kopiuje indeksy) i podziały,
 *  - wybrany wariant emisji t_vertex (ogólna, gotowa albo wygenerowana).
 *
 * Kod własny.
 */
#include <string.h>
#include "tgl.h"

#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/context.h"
#include "vbo/vbo.h"
#include "tnl/tnl.h"
#include "tnl/t_context.h"
#include "tnl/t_vertex.h"
#include "cpuprof.h"

/* Łatka Mesy 0004 (t_draw.c): liczniki czasu w _tnl_draw_prims. */
extern int _tnl_prof_on;
extern unsigned long long _tnl_prof_t[8];
extern unsigned _tnl_prof_n[8];

#define CP_STAGES 12
#define CP_EMITS 6
#define CP_BITS 8192

enum { C_DRAWEL, C_PRIMS, C_PIPE, C_BUILD, C_RCLIP, C_RNOCLIP, C_INTERP, C_CPOLY, C_N };

static struct {
    unsigned long long t[C_N], st[CP_STAGES];
    DWORD n[C_N], sn[CP_STAGES];
    const char *sname[CP_STAGES];
    GLboolean (*srun[CP_STAGES])(GLcontext *, struct tnl_pipeline_stage *);
    void (*build)(GLcontext *, GLuint, GLuint, GLuint);
    tnl_interp_func interp;
    void (*cpoly)(GLcontext *, const GLuint *, GLuint);
    int render;                             /* indeks etapu render */
    DWORD cpoly_verts;
    vbo_draw_func draw;
    void (APIENTRY *lock)(GLint, GLsizei);
    void (APIENTRY *unlock)(void);
    void (APIENTRY *drawel)(GLenum, GLsizei, GLenum, const GLvoid *);
    void *emit[CP_EMITS];
    DWORD emitn[CP_EMITS], emitother;
    /* blokady */
    DWORD gen, locks, draws_locked, draws_unlocked, rebase, split;
    unsigned long long verts, verts_locked, verts_repeat, idx;
    /* klucz bieżącej blokady: pozycja i macierz */
    DWORD kgen;
    const void *kptr;
    GLint kstride, ksize;
    GLfloat kmat[16];
    DWORD bits[CP_BITS / 32];
    int installed;
    DWORD f0;                               /* klatka zerowania liczników (bez wczytywania) */
} cp;

#define CP_SKIP 100

/* Po CP_SKIP klatkach liczniki od zera: wczytywanie mapy i tekstur nie wchodzi do średnich. */
static void cp_skip(void)
{
    if (cp.f0 || tgl_prof.frames < CP_SKIP)
        return;
    cp.f0 = tgl_prof.frames;
    memset(cp.t, 0, sizeof cp.t);
    memset(cp.n, 0, sizeof cp.n);
    memset(cp.st, 0, sizeof cp.st);
    memset(cp.sn, 0, sizeof cp.sn);
    memset(cp.emitn, 0, sizeof cp.emitn);
    cp.emitother = cp.locks = cp.draws_locked = cp.draws_unlocked = cp.rebase = cp.split = 0;
    cp.verts = cp.verts_locked = cp.verts_repeat = cp.idx = 0;
    cp.cpoly_verts = 0;
    memset(cpx_t, 0, sizeof cpx_t);
    memset(cpx_n, 0, sizeof cpx_n);
    memset(_tnl_prof_t, 0, sizeof _tnl_prof_t);
    memset(_tnl_prof_n, 0, sizeof _tnl_prof_n);
}

unsigned long long cpx_t[CPX_N];
DWORD cpx_n[CPX_N];

static GLboolean stage_run(GLcontext *ctx, struct tnl_pipeline_stage *s)
{
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    unsigned i = (unsigned)(s - tnl->pipeline.stages);
    unsigned long long t0 = tgl_tsc();
    int clip = (int)i == cp.render && tnl->vb.ClipOrMask;
    GLboolean r = cp.srun[i](ctx, s);
    unsigned long long d = tgl_tsc() - t0;
    cp.st[i] += d;
    cp.sn[i]++;
    if ((int)i == cp.render) {
        cp.t[clip ? C_RCLIP : C_RNOCLIP] += d;
        cp.n[clip ? C_RCLIP : C_RNOCLIP]++;
    }
    return r;
}

static void build_wrap(GLcontext *ctx, GLuint start, GLuint end, GLuint newinputs)
{
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    unsigned long long t0 = tgl_tsc();
    void *e;
    int i;
    cp.build(ctx, start, end, newinputs);
    cp.t[C_BUILD] += tgl_tsc() - t0;
    cp.n[C_BUILD]++;
    e = (void *)tnl->clipspace.emit;
    for (i = 0; i < CP_EMITS && cp.emit[i] && cp.emit[i] != e; i++)
        ;
    if (i == CP_EMITS) {
        cp.emitother++;
        return;
    }
    cp.emit[i] = e;
    cp.emitn[i]++;
}

static void interp_wrap(GLcontext *ctx, GLfloat t, GLuint dst, GLuint out, GLuint in,
                        GLboolean force_boundary)
{
    unsigned long long t0 = tgl_tsc();
    cp.interp(ctx, t, dst, out, in, force_boundary);
    cp.t[C_INTERP] += tgl_tsc() - t0;
    cp.n[C_INTERP]++;
}

static void cpoly_wrap(GLcontext *ctx, const GLuint *elts, GLuint n)
{
    unsigned long long t0 = tgl_tsc();
    cp.cpoly(ctx, elts, n);
    cp.t[C_CPOLY] += tgl_tsc() - t0;
    cp.n[C_CPOLY]++;
    cp.cpoly_verts += n;
}

/* Wołane przed każdym RunPipeline: install() w hwtri.c przywraca BuildVertices. */
void cpuprof_pipeline(GLcontext *ctx)
{
    TNLcontext *tnl = TNL_CONTEXT(ctx);
    unsigned i;
    cp_skip();
    if (tnl->Driver.Render.BuildVertices != build_wrap) {
        cp.build = tnl->Driver.Render.BuildVertices;
        tnl->Driver.Render.BuildVertices = build_wrap;
    }
    if (tnl->Driver.Render.Interp != interp_wrap) {
        cp.interp = tnl->Driver.Render.Interp;
        tnl->Driver.Render.Interp = interp_wrap;
    }
    if (tnl->Driver.Render.ClippedPolygon != cpoly_wrap) {
        cp.cpoly = tnl->Driver.Render.ClippedPolygon;
        tnl->Driver.Render.ClippedPolygon = cpoly_wrap;
    }
    for (i = 0; i < tnl->pipeline.nr_stages && i < CP_STAGES; i++)
        if (tnl->pipeline.stages[i].run != stage_run) {
            cp.srun[i] = tnl->pipeline.stages[i].run;
            cp.sname[i] = tnl->pipeline.stages[i].name;
            if (cp.sname[i] && !strcmp(cp.sname[i], "render"))
                cp.render = (int)i;
            tnl->pipeline.stages[i].run = stage_run;
        }
}

void cpuprof_pipe_time(unsigned long long t)
{
    cp.t[C_PIPE] += t;
    cp.n[C_PIPE]++;
}

static unsigned mark(GLuint lo, GLuint hi)
{
    unsigned rep = 0, i;
    if (hi >= CP_BITS)
        hi = CP_BITS - 1;
    for (i = lo; i <= hi; i++) {
        DWORD m = 1u << (i & 31);
        if (cp.bits[i >> 5] & m)
            rep++;
        else
            cp.bits[i >> 5] |= m;
    }
    return rep;
}

static void draw_wrap(GLcontext *ctx, const struct gl_client_array **arrays,
                      const struct _mesa_prim *prim, GLuint nr_prims,
                      const struct _mesa_index_buffer *ib, GLboolean valid,
                      GLuint min_index, GLuint max_index)
{
    unsigned long long t0 = tgl_tsc();
    GLuint i, n;

    if (!valid) {
        vbo_get_minmax_index(ctx, prim, ib, &min_index, &max_index);
        valid = GL_TRUE;
    }
    n = max_index + 1;                      /* tnl przelicza od 0 albo przesuwa bazę */
    cp.verts += n - min_index;
    for (i = 0; i < nr_prims; i++)
        cp.idx += prim[i].count;
    if (min_index)
        cp.rebase++;
    if ((GLint)max_index > (GLint)TNL_CONTEXT(ctx)->vb.Size - MAX_CLIPPED_VERTICES)
        cp.split++;
    if (ctx->Array.LockCount) {
        const struct gl_client_array *p = arrays[VERT_ATTRIB_POS];
        const GLfloat *m = ctx->_ModelProjectMatrix.m;
        cp.draws_locked++;
        cp.verts_locked += n - min_index;
        if (cp.kgen != cp.gen || cp.kptr != p->Ptr || cp.kstride != p->StrideB
            || cp.ksize != p->Size || memcmp(cp.kmat, m, sizeof cp.kmat)) {
            cp.kgen = cp.gen;
            cp.kptr = p->Ptr;
            cp.kstride = p->StrideB;
            cp.ksize = p->Size;
            memcpy(cp.kmat, m, sizeof cp.kmat);
            memset(cp.bits, 0, sizeof cp.bits);
        }
        cp.verts_repeat += mark(min_index, max_index);
    } else {
        cp.draws_unlocked++;
    }
    cp.draw(ctx, arrays, prim, nr_prims, ib, valid, min_index, max_index);
    cp.t[C_PRIMS] += tgl_tsc() - t0;
    cp.n[C_PRIMS]++;
}

static void APIENTRY lock_wrap(GLint first, GLsizei count)
{
    cp.gen++;
    cp.locks++;
    cp.lock(first, count);
}

static void APIENTRY unlock_wrap(void)
{
    cp.gen++;
    cp.unlock();
}

static void APIENTRY drawel_wrap(GLenum mode, GLsizei count, GLenum type, const GLvoid *idx)
{
    unsigned long long t0 = tgl_tsc();
    cp.drawel(mode, count, type, idx);
    cp.t[C_DRAWEL] += tgl_tsc() - t0;
    cp.n[C_DRAWEL]++;
}

void cpuprof_context(GLcontext *ctx)
{
    vbo_set_draw_func(ctx, draw_wrap);
}

void cpuprof_init(PROC *table, int n, PROC drawel)
{
    int i;
    cp.draw = _tnl_vbo_draw_prims;
    cp.render = -1;
    _tnl_prof_on = 1;
    for (i = 0; i < n; i++)
        if (table[i] == drawel) {
            cp.drawel = (void (APIENTRY *)(GLenum, GLsizei, GLenum, const GLvoid *))drawel;
            table[i] = (PROC)drawel_wrap;
            break;
        }
    cp.installed = 1;
}

PROC cpuprof_proc(const char *name, PROC p)
{
    if (!p)
        return p;
    if (!strcmp(name, "glLockArraysEXT")) {
        cp.lock = (void (APIENTRY *)(GLint, GLsizei))p;
        return (PROC)lock_wrap;
    }
    if (!strcmp(name, "glUnlockArraysEXT")) {
        cp.unlock = (void (APIENTRY *)(void))p;
        return (PROC)unlock_wrap;
    }
    return p;
}

void cpuprof_log(void)
{
    static const char *nm[C_N] = { "glDrawElements", "draw_prims", "RunPipeline", "budowa wierzch.",
        "render z obcin.", "render bez obc.", "Interp", "ClippedPolygon" };
    DWORD f = tgl_prof.frames > cp.f0 + 1 ? tgl_prof.frames - cp.f0 : 1;
    unsigned long long cms = tgl_cyc_ms();
    unsigned i;
    if (!cp.installed || !cms)
        return;
    tgl_log("cpuprof: średnie na klatkę od klatki %lu (%lu klatek)", cp.f0, f);
#define US(t) ((DWORD)((t) * 1000ull / cms / f))
    for (i = 0; i < C_N; i++)
        tgl_log("cpuprof: %-16s %6lu us/klatkę, %5lu wywołań/klatkę", nm[i], US(cp.t[i]),
                cp.n[i] / f);
    for (i = 0; i < CP_STAGES; i++)
        if (cp.sn[i])
            tgl_log("cpuprof:   etap %-12s %6lu us/klatkę, %5lu wywołań/klatkę",
                    cp.sname[i] ? cp.sname[i] : "?", US(cp.st[i]), cp.sn[i] / f);
    {
        static const char *xn[CPX_N] = { "hw_tri", "tgl_list_room", "hw_start", "eval_buffers",
            "eval_reasons", "eval_blend", "eval_tex", "eval_regs", "eval_viewport", "update reszta",
            "hwtex_validate", "w nim sync" };
        for (i = 0; i < CPX_N; i++)
            if (cpx_n[i])
                tgl_log("cpuprof:   ICD %-14s %6lu us/klatkę, %5lu wywołań/klatkę", xn[i],
                        US(cpx_t[i]), cpx_n[i] / f);
    }
    {
        static const char *tn[7] = { "bind_inputs", "bind_indices", "unmap+free_space",
            "rebase", "w bind: konwersje", "w bind: malloc", "w free: free" };
        for (i = 0; i < 7; i++)
            if (_tnl_prof_n[i])
                tgl_log("cpuprof:   tnl %-18s %6lu us/klatkę, %5lu wywołań/klatkę", tn[i],
                        US(_tnl_prof_t[i]), _tnl_prof_n[i] / f);
    }
    tgl_log("cpuprof: blokad %lu/klatkę, rysowań z blokadą %lu, bez %lu; przesunięć bazy %lu, "
            "podziałów %lu", cp.locks / f, cp.draws_locked / f, cp.draws_unlocked / f, cp.rebase, cp.split);
    tgl_log("cpuprof: wierzchołków TNL %lu/klatkę (w blokadzie %lu), powtórzonych w tej samej "
            "blokadzie, pozycji i macierzy %lu/klatkę, indeksów %lu/klatkę",
            (DWORD)(cp.verts / f), (DWORD)(cp.verts_locked / f), (DWORD)(cp.verts_repeat / f),
            (DWORD)(cp.idx / f));
    tgl_log("cpuprof: wierzchołków wielokątów po obcięciu %lu/klatkę", cp.cpoly_verts / f);
    for (i = 0; i < CP_EMITS && cp.emit[i]; i++)
        tgl_log("cpuprof: emisja %08lx%s: %lu budów", (DWORD)cp.emit[i],
                cp.emit[i] == (void *)_tnl_generic_emit ? " (ogólna)" : "", cp.emitn[i]);
    if (cp.emitother)
        tgl_log("cpuprof: emisja inna: %lu budów", cp.emitother);
#undef US
}
