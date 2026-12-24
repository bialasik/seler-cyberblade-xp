/*
 * tridgl.dll, etap G3 (docs/07-opengl.md): bufory okien jako powierzchnie DirectDraw.
 *
 * Kolor i Z każdego okna leżą w pamięci karty, w powierzchniach DirectDraw przydzielonych
 * przez nasz HAL (sterty oryginału). Mesa widzi je jako renderbuffery: funkcje wierszy
 * niżej czytają i piszą pamięć karty wprost (wiersz 0 w GL to dół, w pamięci góra).
 * SwapBuffers kopiuje bufor koloru do okna przez Blt na powierzchnię główną z obcinaczem
 * okna. W G4 te same powierzchnie dostanie układ: cel rysowania i bufor Z.
 *
 * Gdy w karcie brak miejsca, powierzchnia idzie do pamięci systemowej (DDSCAPS_SYSTEMMEMORY)
 * i wszystko działa dalej, tylko bez układu. Każda powierzchnia i obcinacz trzymają
 * odwołanie do obiektu DirectDraw procesu (w DX7 zwolnienie obiektu niszczy powierzchnie).
 *
 * Kod własny.
 */
#include "tgl.h"
#include <ddraw.h>
#include <ddrawi.h>
#include <d3d.h>

#include "main/glheader.h"
#include "main/mtypes.h"
#include "main/renderbuffer.h"
#include "main/formats.h"
#include "surf.h"

typedef HRESULT (WINAPI *PFN_DDCREATEEX)(GUID *, void **, REFIID, IUnknown *);

DWORD tgl_surf_lost_gen;
static DWORD dd_gen = 1;            /* rośnie po zwolnieniu obiektu DirectDraw */

static struct {
    CRITICAL_SECTION cs;
    LONG refs;
    HMODULE lib;
    LPDIRECTDRAW7 dd;
    LPDIRECTDRAWSURFACE7 primary;
    DDPIXELFORMAT ppf;              /* format pulpitu */
    DDPIXELFORMAT zpf[2];           /* 0: Z16, 1: Z24S8 (z EnumZBufferFormats) */
    int have_z[2];
} g;

void tgl_surf_init(void)
{
    InitializeCriticalSection(&g.cs);
}

/* ------------------------------------------------------- obiekt DirectDraw */

static HRESULT WINAPI zbuf_cb(LPDDPIXELFORMAT pf, LPVOID ctx)
{
    (void)ctx;
    tgl_log("surf: format Z: %lu bit, szablon %lu bit, maska Z %08lx, szablonu %08lx",
            pf->dwZBufferBitDepth, pf->dwStencilBitDepth, pf->dwZBitMask, pf->dwStencilBitMask);
    if (!(pf->dwFlags & DDPF_ZBUFFER))
        return D3DENUMRET_OK;
    if (!g.have_z[0] && pf->dwZBufferBitDepth == 16 && !(pf->dwFlags & DDPF_STENCILBUFFER)) {
        g.zpf[0] = *pf;
        g.have_z[0] = 1;
    }
    if (!g.have_z[1] && pf->dwZBufferBitDepth == 32 && (pf->dwFlags & DDPF_STENCILBUFFER)
        && pf->dwStencilBitDepth == 8) {
        g.zpf[1] = *pf;
        g.have_z[1] = 1;
    }
    return D3DENUMRET_OK;
}

static void dd_open(void)
{
    PFN_DDCREATEEX create;
    DDSURFACEDESC2 d;
    LPDIRECT3D7 d3d;
    HRESULT r;

    if (!g.lib)
        g.lib = LoadLibraryA("DDRAW.DLL");
    create = g.lib ? (PFN_DDCREATEEX)(void (*)(void))GetProcAddress(g.lib, "DirectDrawCreateEx")
                   : NULL;
    if (!create) {
        tgl_log("surf: brak DirectDrawCreateEx");
        return;
    }
    r = create(NULL, (void **)&g.dd, &IID_IDirectDraw7, NULL);
    if (r != DD_OK) {
        tgl_log("surf: DirectDrawCreateEx = %08lx", (DWORD)r);
        g.dd = NULL;
        return;
    }
    r = IDirectDraw7_SetCooperativeLevel(g.dd, NULL, DDSCL_NORMAL);
    if (r != DD_OK)
        tgl_log("surf: SetCooperativeLevel = %08lx", (DWORD)r);
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    r = IDirectDraw7_CreateSurface(g.dd, &d, &g.primary, NULL);
    if (r != DD_OK) {
        tgl_log("surf: powierzchnia główna = %08lx", (DWORD)r);
        g.primary = NULL;
    } else {
        g.ppf.dwSize = sizeof g.ppf;
        IDirectDrawSurface7_GetPixelFormat(g.primary, &g.ppf);
    }
    if (IDirectDraw7_QueryInterface(g.dd, &IID_IDirect3D7, (void **)&d3d) == DD_OK) {
        IDirect3D7_EnumZBufferFormats(d3d, &IID_IDirect3DHALDevice, zbuf_cb, NULL);
        IDirect3D7_Release(d3d);
    }
    tgl_log("surf: DirectDraw: pulpit %lu bpp (R %08lx G %08lx B %08lx), Z16 %d, Z24S8 %d",
            g.ppf.dwRGBBitCount, g.ppf.dwRBitMask, g.ppf.dwGBitMask, g.ppf.dwBBitMask,
            g.have_z[0], g.have_z[1]);
}

int tgl_dd_acquire(void)
{
    int ok;

    EnterCriticalSection(&g.cs);
    if (g.refs++ == 0)
        dd_open();
    ok = g.dd != NULL;
    LeaveCriticalSection(&g.cs);
    return ok;
}

void tgl_dd_release(void)
{
    EnterCriticalSection(&g.cs);
    if (g.refs > 0 && --g.refs == 0) {
        if (g.primary)
            IDirectDrawSurface7_Release(g.primary);
        if (g.dd)
            IDirectDraw7_Release(g.dd);
        g.primary = NULL;
        g.dd = NULL;
        g.have_z[0] = g.have_z[1] = 0;
        dd_gen++;                   /* powierzchnie tekstur zginęły razem z obiektem */
        tgl_surf_lost_gen++;
    }
    LeaveCriticalSection(&g.cs);
}

int tgl_vrb_color_kind(int alpha_bits)
{
    if (!g.primary || !(g.ppf.dwFlags & DDPF_RGB))
        return -1;
    if (g.ppf.dwRGBBitCount == 16 && g.ppf.dwGBitMask == 0x07E0)
        return alpha_bits ? -1 : TGL_VRB_RGB565;
    if (g.ppf.dwRGBBitCount == 32 && g.ppf.dwRBitMask == 0x00FF0000)
        return alpha_bits ? TGL_VRB_ARGB8888 : TGL_VRB_XRGB8888;
    return -1;
}

/* ------------------------------------------------------- renderbuffer */

#define VRB_CLASS 0x54474C56u       /* "TGLV" */

struct tgl_vrb {
    struct gl_renderbuffer base;
    enum tgl_vrb_kind kind;
    LPDIRECTDRAWSURFACE7 surf;
    BYTE *mem;                      /* wiersz pamięci 0 = górny wiersz bufora */
    LONG pitch;
    int cpp;
    int stencil;                    /* Z24S8: wspólna wartość szablonu, -1 nieznana (surf.h) */
    struct tgl_zmap zmap;           /* Z24S8: plaster zakresu Z (zslice, surf.h) */
    int sysmem;                     /* powierzchnia w pamięci systemowej */
    int hwok;                       /* hwoff sprawdzony: układ może tu rysować (G4) */
    DWORD hwoff;                    /* przesunięcie celu rysowania w pamięci karty w bajtach */
    DWORD surf_off;                 /* przesunięcie samej powierzchni (różne od hwoff przy Flipie) */
};

static inline struct tgl_vrb *vrb(struct gl_renderbuffer *rb)
{
    return (struct tgl_vrb *)rb;
}

static void flip_leave(struct tgl_vrb *v, const char *why, int cur);

static inline BYTE *row(struct tgl_vrb *v, GLint y)
{
    return v->mem + (v->base.Height - 1 - y) * v->pitch;
}

static void *get_pointer(GLcontext *ctx, struct gl_renderbuffer *rb, GLint x, GLint y)
{
    struct tgl_vrb *v = vrb(rb);
    (void)ctx;
    /* Bufor Z tylko przez funkcje wierszy i wartości. Gdy jest wskaźnik, swrast zakłada układ
     * własnych buforów: depth_test_pixels (linie, punkty) liczy adres od rb->Data, u nas NULL,
     * i do 23.12.2026 czytał i zapisywał przez to pamięć DOS-u (GLBENCH B, linia z wzorkiem). */
    if (!v->mem || v->kind == TGL_VRB_Z16 || v->kind == TGL_VRB_Z24S8)
        return NULL;
    return row(v, y) + x * v->cpp;
}

/* --- kolor 5-6-5 --- */

static inline GLushort pack565(const GLubyte *c)
{
    return (GLushort)(((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | (c[2] >> 3));
}

static inline void unpack565(GLushort p, GLubyte *c)
{
    GLuint r = p >> 11, gg = (p >> 5) & 0x3F, b = p & 0x1F;
    c[0] = (GLubyte)(r << 3 | r >> 2);
    c[1] = (GLubyte)(gg << 2 | gg >> 4);
    c[2] = (GLubyte)(b << 3 | b >> 2);
    c[3] = 255;
}

static void get_row_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x, GLint y,
                        void *values)
{
    const GLushort *s = (const GLushort *)row(vrb(rb), y) + x;
    GLubyte (*d)[4] = values;
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        unpack565(s[i], d[i]);
}

static void get_values_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                           const GLint x[], const GLint y[], void *values)
{
    struct tgl_vrb *v = vrb(rb);
    GLubyte (*d)[4] = values;
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        unpack565(((const GLushort *)row(v, y[i]))[x[i]], d[i]);
}

static void put_row_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x, GLint y,
                        const void *values, const GLubyte *mask)
{
    GLushort *d = (GLushort *)row(vrb(rb), y) + x;
    const GLubyte (*s)[4] = values;
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = pack565(s[i]);
}

static void put_row_rgb_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,
                            GLint y, const void *values, const GLubyte *mask)
{
    GLushort *d = (GLushort *)row(vrb(rb), y) + x;
    const GLubyte (*s)[3] = values;
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = pack565(s[i]);
}

static void put_mono_row_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,
                             GLint y, const void *value, const GLubyte *mask)
{
    GLushort *d = (GLushort *)row(vrb(rb), y) + x, p = pack565(value);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = p;
}

static void put_values_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                           const GLint x[], const GLint y[], const void *values,
                           const GLubyte *mask)
{
    struct tgl_vrb *v = vrb(rb);
    const GLubyte (*s)[4] = values;
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            ((GLushort *)row(v, y[i]))[x[i]] = pack565(s[i]);
}

static void put_mono_values_565(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                                const GLint x[], const GLint y[], const void *value,
                                const GLubyte *mask)
{
    struct tgl_vrb *v = vrb(rb);
    GLushort p = pack565(value);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            ((GLushort *)row(v, y[i]))[x[i]] = p;
}

/* --- kolor 8-8-8-8 (bajty B, G, R, A) --- */

static inline GLuint pack8888(const GLubyte *c, int alpha)
{
    return (GLuint)c[2] | (GLuint)c[1] << 8 | (GLuint)c[0] << 16 | (alpha ? (GLuint)c[3] << 24 : 0);
}

static inline void unpack8888(GLuint p, GLubyte *c, int alpha)
{
    c[0] = (GLubyte)(p >> 16);
    c[1] = (GLubyte)(p >> 8);
    c[2] = (GLubyte)p;
    c[3] = alpha ? (GLubyte)(p >> 24) : 255;
}

#define ALPHA(rb) (vrb(rb)->kind == TGL_VRB_ARGB8888)

static void get_row_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x, GLint y,
                         void *values)
{
    const GLuint *s = (const GLuint *)row(vrb(rb), y) + x;
    GLubyte (*d)[4] = values;
    int a = ALPHA(rb);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        unpack8888(s[i], d[i], a);
}

static void get_values_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                            const GLint x[], const GLint y[], void *values)
{
    struct tgl_vrb *v = vrb(rb);
    GLubyte (*d)[4] = values;
    int a = ALPHA(rb);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        unpack8888(((const GLuint *)row(v, y[i]))[x[i]], d[i], a);
}

static void put_row_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x, GLint y,
                         const void *values, const GLubyte *mask)
{
    GLuint *d = (GLuint *)row(vrb(rb), y) + x;
    const GLubyte (*s)[4] = values;
    int a = ALPHA(rb);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = pack8888(s[i], a);
}

static void put_row_rgb_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,
                             GLint y, const void *values, const GLubyte *mask)
{
    GLuint *d = (GLuint *)row(vrb(rb), y) + x;
    const GLubyte (*s)[3] = values;
    GLuint i, a = ALPHA(rb) ? 0xFF000000u : 0;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = (GLuint)s[i][2] | (GLuint)s[i][1] << 8 | (GLuint)s[i][0] << 16 | a;
}

static void put_mono_row_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,
                              GLint y, const void *value, const GLubyte *mask)
{
    GLuint *d = (GLuint *)row(vrb(rb), y) + x, p = pack8888(value, ALPHA(rb));
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            d[i] = p;
}

static void put_values_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                            const GLint x[], const GLint y[], const void *values,
                            const GLubyte *mask)
{
    struct tgl_vrb *v = vrb(rb);
    const GLubyte (*s)[4] = values;
    int a = ALPHA(rb);
    GLuint i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            ((GLuint *)row(v, y[i]))[x[i]] = pack8888(s[i], a);
}

static void put_mono_values_8888(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,
                                 const GLint x[], const GLint y[], const void *value,
                                 const GLubyte *mask)
{
    struct tgl_vrb *v = vrb(rb);
    GLuint p = pack8888(value, ALPHA(rb)), i;
    (void)ctx;
    for (i = 0; i < n; i++)
        if (!mask || mask[i])
            ((GLuint *)row(v, y[i]))[x[i]] = p;
}

/* --- Z16 (GLushort) i Z24S8 (GLuint, Z << 8 | S): kopie słów --- */

/* Słowo Z24S8 z bufora na wartość okna i odwrotnie (plastry, surf.h). Odczyt i zapis tej samej
 * wartości nie zmienia Z w plastrze, a dalsze zamienia na 1: przy zapisie samego szablonu Mesa
 * przepisuje całe słowo. */
static inline GLuint zmap_get(const struct tgl_vrb *v, GLuint w)
{
    GLuint k = (GLuint)v->zmap.k, part, base, z;

    if (!k)
        return w;
    part = 1u << (24 - k);
    base = ((1u << k) - 1 - (GLuint)v->zmap.n) * part + part / TGL_ZGAP;
    z = w >> 8;
    if (z == 0xFFFFFFu)                     /* Clear do 1 i Z okna 1 w najdalszym plastrze */
        return w;
    z = z < base ? 0 : z - base;
    z = z >= part - part / TGL_ZGAP ? 0xFFFFFFu
        : ((z << k) * TGL_ZGAP + (TGL_ZGAP - 2)) / (TGL_ZGAP - 1);
    return z << 8 | (w & 0xFF);
}

static inline GLuint zmap_put(const struct tgl_vrb *v, GLuint w)
{
    GLuint k = (GLuint)v->zmap.k, part, end, z = w >> 8;

    if (!k)
        return w;
    part = 1u << (24 - k);
    end = ((1u << k) - (GLuint)v->zmap.n) * part;           /* za końcem plastra: Z okna 1 */
    if (z == 0xFFFFFFu)
        z = v->zmap.n ? end : z;
    else
        z = end - part + part / TGL_ZGAP + (z * (TGL_ZGAP - 1) / TGL_ZGAP >> k);
    return z << 8 | (w & 0xFF);
}

#define PLAIN(v, w) ((void)(v), (w))

#define ZFUNCS(T, sfx, GET, PUT)                                                               \
static void get_row_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,       \
                          GLint y, void *values)                                              \
{                                                                                             \
    const T *s = (const T *)row(vrb(rb), y) + x;                                              \
    T *d = values;                                                                            \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    for (i = 0; i < n; i++)                                                                   \
        d[i] = GET(vrb(rb), s[i]);                                                            \
}                                                                                             \
static void get_values_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,             \
                             const GLint x[], const GLint y[], void *values)                  \
{                                                                                             \
    struct tgl_vrb *v = vrb(rb);                                                              \
    T *d = values;                                                                            \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    for (i = 0; i < n; i++)                                                                   \
        d[i] = GET(v, ((const T *)row(v, y[i]))[x[i]]);                                       \
}                                                                                             \
static void put_row_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,       \
                          GLint y, const void *values, const GLubyte *mask)                   \
{                                                                                             \
    T *d = (T *)row(vrb(rb), y) + x;                                                          \
    const T *s = values;                                                                      \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    vrb(rb)->stencil = -1;                                                                    \
    for (i = 0; i < n; i++)                                                                   \
        if (!mask || mask[i])                                                                 \
            d[i] = PUT(vrb(rb), s[i]);                                                        \
}                                                                                             \
static void put_mono_row_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n, GLint x,  \
                               GLint y, const void *value, const GLubyte *mask)               \
{                                                                                             \
    T *d = (T *)row(vrb(rb), y) + x, p = PUT(vrb(rb), *(const T *)value);                     \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    vrb(rb)->stencil = -1;                                                                    \
    for (i = 0; i < n; i++)                                                                   \
        if (!mask || mask[i])                                                                 \
            d[i] = p;                                                                         \
}                                                                                             \
static void put_values_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,             \
                             const GLint x[], const GLint y[], const void *values,            \
                             const GLubyte *mask)                                             \
{                                                                                             \
    struct tgl_vrb *v = vrb(rb);                                                              \
    const T *s = values;                                                                      \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    v->stencil = -1;                                                                          \
    for (i = 0; i < n; i++)                                                                   \
        if (!mask || mask[i])                                                                 \
            ((T *)row(v, y[i]))[x[i]] = PUT(v, s[i]);                                         \
}                                                                                             \
static void put_mono_values_##sfx(GLcontext *ctx, struct gl_renderbuffer *rb, GLuint n,        \
                                  const GLint x[], const GLint y[], const void *value,        \
                                  const GLubyte *mask)                                        \
{                                                                                             \
    struct tgl_vrb *v = vrb(rb);                                                              \
    T p = PUT(v, *(const T *)value);                                                          \
    GLuint i;                                                                                 \
    (void)ctx;                                                                                \
    v->stencil = -1;                                                                          \
    for (i = 0; i < n; i++)                                                                   \
        if (!mask || mask[i])                                                                 \
            ((T *)row(v, y[i]))[x[i]] = p;                                                    \
}

ZFUNCS(GLushort, z16, PLAIN, PLAIN)
ZFUNCS(GLuint, z24s8, zmap_get, zmap_put)

/* --- przydział --- */

static void surf_free(struct tgl_vrb *v)
{
    if (v->surf && tgl_cfg.lazyfinish)
        tgl_list_sync();                    /* lista może jeszcze kopiować z tego bufora */
    if (v->surf)
        IDirectDrawSurface7_Release(v->surf);
    v->surf = NULL;
    v->mem = NULL;
    v->pitch = 0;
}

/* Adres i pitch powierzchni. W Windows 9x adres pamięci karty jest liniowy we wspólnym
 * obszarze i nie zmienia się po Unlock, dopóki powierzchnia żyje i nie jest utracona. */
static int surf_addr(struct tgl_vrb *v)
{
    DDSURFACEDESC2 d;
    HRESULT r;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    r = IDirectDrawSurface7_Lock(v->surf, NULL, &d, DDLOCK_WAIT | DDLOCK_NOSYSLOCK, NULL);
    if (r != DD_OK) {
        tgl_log("surf: Lock = %08lx", (DWORD)r);
        return 0;
    }
    v->mem = d.lpSurface;
    v->pitch = d.lPitch;
    IDirectDrawSurface7_Unlock(v->surf, NULL);
    return v->mem != NULL;
}

static HRESULT surf_create(struct tgl_vrb *v, GLuint w, GLuint h, int sysmem)
{
    DDSURFACEDESC2 d;
    HRESULT r;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = w;
    d.dwHeight = h;
    if (v->kind == TGL_VRB_Z16 || v->kind == TGL_VRB_Z24S8) {
        d.dwFlags |= DDSD_PIXELFORMAT;
        d.ddsCaps.dwCaps = DDSCAPS_ZBUFFER;
        d.ddpfPixelFormat = g.zpf[v->kind == TGL_VRB_Z24S8];
    } else {
        d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    }
    d.ddsCaps.dwCaps |= sysmem ? DDSCAPS_SYSTEMMEMORY : DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM;
    r = IDirectDraw7_CreateSurface(g.dd, &d, &v->surf, NULL);
    if (r != DD_OK)
        v->surf = NULL;
    return r;
}

static void hw_locate(struct tgl_vrb *v);

static GLboolean vrb_storage(GLcontext *ctx, struct gl_renderbuffer *rb, GLenum ifmt,
                             GLuint w, GLuint h)
{
    struct tgl_vrb *v = vrb(rb);
    HRESULT r;
    (void)ctx; (void)ifmt;

    flip_leave(v, "zmiana rozmiaru", 0);
    surf_free(v);
    if (!w)
        w = 1;
    if (!h)
        h = 1;
    v->sysmem = 0;
    r = surf_create(v, w, h, 0);
    if (r != DD_OK) {
        tgl_log("surf: bufor %d %ux%u w pamięci karty = %08lx, biorę pamięć systemową",
                v->kind, w, h, (DWORD)r);
        v->sysmem = 1;
        r = surf_create(v, w, h, 1);
    }
    if (r != DD_OK || !surf_addr(v)) {
        tgl_log("surf: bufor %d %ux%u = %08lx", v->kind, w, h, (DWORD)r);
        surf_free(v);
        rb->Width = rb->Height = 0;
        return GL_FALSE;
    }
    rb->Width = w;
    rb->Height = h;
    v->stencil = 0;                         /* zawartość nieokreślona: przyjmujemy 0 */
    v->zmap.k = v->zmap.n = 0;
    hw_locate(v);
    tgl_log("surf: bufor %d %ux%u: %08lx, pitch %ld%s, w karcie %s%06lx", v->kind, w, h,
            (DWORD)v->mem, (long)v->pitch, v->sysmem ? " (pamięć systemowa)" : "",
            v->hwok ? "+" : "?", v->hwoff);
    return GL_TRUE;
}

/* Położenie powierzchni w pamięci karty dla układu (G4). Adres z Lock to alias DirectDraw,
 * więc bierzemy fpVidMem z opisu powierzchni (ten sam, który dostaje HAL) minus początek
 * pamięci karty z bloku HAL-a, i sprawdzamy go jednym słowem zapisanym przez alias. */
static int vid_offset(LPDIRECTDRAWSURFACE7 surf, BYTE *mem, DWORD *off, const char *what)
{
    DWORD fb, size, vm, save, magic;
    volatile DWORD *a, *b;
    int same;

    if (!surf || !mem || !tgl_hw_fb(&fb, &size))
        return 0;
    vm = (DWORD)((LPDDRAWI_DDRAWSURFACE_INT)surf)->lpLcl->lpGbl->fpVidMem;
    if (vm < fb || vm - fb >= size || ((vm - fb) & 15) || IsBadReadPtr((void *)vm, 4)) {
        tgl_log("surf: %s: fpVidMem %08lx poza pamięcią karty %08lx+%lx", what, vm, fb, size);
        return 0;
    }
    a = (volatile DWORD *)mem;
    b = (volatile DWORD *)vm;
    magic = 0x5A17C3E1u ^ vm;
    save = *a;
    *a = magic;
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    same = *b == magic;
    *a = save;
    if (!same) {
        tgl_log("surf: %s: fpVidMem %08lx nie pokrywa się z aliasem %08lx", what, vm, (DWORD)mem);
        return 0;
    }
    *off = vm - fb;
    return 1;
}

/* Tekstura w pamięci AGP: układ dostaje adres fizyczny AGP z opisu powierzchni (tak robi
 * oryginalny HAL: rejestr adresu poziomu = fpPhysicalVidMem, flaga pamięci 2, docs/09). */
static int agp_address(LPDIRECTDRAWSURFACE7 surf, BYTE *mem, DWORD *off)
{
    LPDDRAWI_DDRAWSURFACE_GBL gbl = ((LPDDRAWI_DDRAWSURFACE_INT)surf)->lpLcl->lpGbl;
    LPDDRAWI_DDRAWSURFACE_GBL_MORE more = GET_LPDDRAWSURFACE_GBL_MORE(gbl);
    DWORD vm = (DWORD)gbl->fpVidMem, pa, save, magic;
    volatile DWORD *a = (volatile DWORD *)mem, *b = (volatile DWORD *)vm;
    int same = 0;
    static int logged;

    if (!more || IsBadReadPtr(more, 8))
        return 0;
    pa = (DWORD)more->fpPhysicalVidMem;
    /* Lock daje alias sterty (jak w pamięci karty); sprawdzamy, że to ta sama pamięć. */
    if (pa && !(pa & 15) && vm && !IsBadReadPtr((void *)vm, 4)) {
        magic = 0x3C5AA5C3u ^ pa;
        save = *a;
        *a = magic;
        __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
        same = *b == magic;
        *a = save;
        __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    }
    if (!same || logged < 1) {
        logged++;
        tgl_log("surf: tekstura w AGP: fpVidMem %08lx, alias %08lx, adres AGP %08lx%s", vm,
                (DWORD)mem, pa, same ? "" : ": alias nie pokrywa się, bez AGP");
    }
    if (!same)
        return 0;
    *off = pa;
    return 1;
}

static void hw_locate(struct tgl_vrb *v)
{
    char what[16];

    v->hwok = 0;
    if (v->sysmem)
        return;
    wsprintfA(what, "bufor %d", v->kind);
    v->hwok = vid_offset(v->surf, v->mem, &v->hwoff, what);
    v->surf_off = v->hwoff;
}

int tgl_vrb_hw(struct gl_renderbuffer *rb, DWORD *off, DWORD *pitch)
{
    struct tgl_vrb *v;

    if (!tgl_vrb_is(rb))
        return 0;
    v = vrb(rb);
    if (!v->hwok || !v->surf)
        return 0;
    *off = v->hwoff;
    *pitch = (DWORD)v->pitch;
    return 1;
}

int tgl_vrb_cpp(const struct gl_renderbuffer *rb)
{
    return ((const struct tgl_vrb *)rb)->cpp;
}

int *tgl_vrb_stencil(struct gl_renderbuffer *rb)
{
    return &vrb(rb)->stencil;
}

struct tgl_zmap *tgl_vrb_zmap(struct gl_renderbuffer *rb)
{
    return &vrb(rb)->zmap;
}

/* Bufor koloru w formacie ekranu, do pokazania kopią 2D albo Flipem. */
static int vrb_shown(const struct tgl_vrb *v)
{
    return v->hwok && g.ppf.dwRGBBitCount == (DWORD)v->cpp * 8
        && (v->kind == TGL_VRB_RGB565 || v->kind == TGL_VRB_XRGB8888 || v->kind == TGL_VRB_ARGB8888);
}

/* Wypełnienie prostokąta (współrzędne od góry) przez Blt naszego HAL-a: kolor (COLORFILL)
 * albo Z (DEPTHFILL). Zwraca 1, gdy Blt przyjęty; koniec pracy układu sprawdza wołający. */
int tgl_vrb_fill(struct gl_renderbuffer *rb, int x, int y, int w, int h, DWORD value)
{
    struct tgl_vrb *v = vrb(rb);
    DDBLTFX fx;
    RECT r;
    HRESULT hr;
    DWORD flags;

    if (!tgl_vrb_is(rb) || !v->surf || w <= 0 || h <= 0)
        return 0;
    if (v->surf_off != v->hwoff)
        return 0;                           /* Flip: rysujemy do pamięci ekranu, nie do v->surf */
    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    if (v->kind == TGL_VRB_Z16 || v->kind == TGL_VRB_Z24S8) {
        flags = DDBLT_DEPTHFILL;
        fx.dwFillDepth = value;
    } else {
        flags = DDBLT_COLORFILL;
        fx.dwFillColor = value;
    }
    SetRect(&r, x, y, x + w, y + h);
    {
        unsigned long long t0 = tgl_tsc();
        hr = IDirectDrawSurface7_Blt(v->surf, &r, NULL, NULL, flags | DDBLT_WAIT, &fx);
        TP_ADD(TP_FILL, t0);
    }
    if (hr != DD_OK) {
        static int logged;
        if (logged++ < 8)
            tgl_log("surf: wypełnienie bufora %d = %08lx", v->kind, (DWORD)hr);
        return 0;
    }
    return 1;
}

static void vrb_delete(struct gl_renderbuffer *rb)
{
    flip_leave(vrb(rb), "usunięcie bufora", 0);
    surf_free(vrb(rb));
    free(rb);
    tgl_dd_release();
}

struct gl_renderbuffer *tgl_vrb_new(GLcontext *ctx, enum tgl_vrb_kind kind)
{
    struct tgl_vrb *v;
    struct gl_renderbuffer *rb;
    (void)ctx;

    if (!tgl_dd_acquire()) {
        tgl_dd_release();
        return NULL;
    }
    if ((kind == TGL_VRB_Z16 && !g.have_z[0]) || (kind == TGL_VRB_Z24S8 && !g.have_z[1])) {
        tgl_dd_release();
        return NULL;
    }
    v = calloc(1, sizeof(*v));
    if (!v) {
        tgl_dd_release();
        return NULL;
    }
    rb = &v->base;
    _mesa_init_renderbuffer(rb, 0);
    rb->ClassID = VRB_CLASS;
    rb->Delete = vrb_delete;
    rb->AllocStorage = vrb_storage;
    rb->GetPointer = get_pointer;
    v->kind = kind;
    switch (kind) {
    case TGL_VRB_RGB565:
        v->cpp = 2;
        rb->InternalFormat = GL_RGB5;
        rb->_BaseFormat = GL_RGB;
        rb->Format = MESA_FORMAT_RGB565;
        rb->DataType = GL_UNSIGNED_BYTE;
        rb->GetRow = get_row_565;
        rb->GetValues = get_values_565;
        rb->PutRow = put_row_565;
        rb->PutRowRGB = put_row_rgb_565;
        rb->PutMonoRow = put_mono_row_565;
        rb->PutValues = put_values_565;
        rb->PutMonoValues = put_mono_values_565;
        break;
    case TGL_VRB_XRGB8888:
    case TGL_VRB_ARGB8888:
        v->cpp = 4;
        rb->InternalFormat = kind == TGL_VRB_ARGB8888 ? GL_RGBA8 : GL_RGB8;
        rb->_BaseFormat = kind == TGL_VRB_ARGB8888 ? GL_RGBA : GL_RGB;
        rb->Format = MESA_FORMAT_ARGB8888;
        rb->DataType = GL_UNSIGNED_BYTE;
        rb->GetRow = get_row_8888;
        rb->GetValues = get_values_8888;
        rb->PutRow = put_row_8888;
        rb->PutRowRGB = put_row_rgb_8888;
        rb->PutMonoRow = put_mono_row_8888;
        rb->PutValues = put_values_8888;
        rb->PutMonoValues = put_mono_values_8888;
        break;
    case TGL_VRB_Z16:
        v->cpp = 2;
        rb->InternalFormat = GL_DEPTH_COMPONENT16;
        rb->_BaseFormat = GL_DEPTH_COMPONENT;
        rb->Format = MESA_FORMAT_Z16;
        rb->DataType = GL_UNSIGNED_SHORT;
        rb->GetRow = get_row_z16;
        rb->GetValues = get_values_z16;
        rb->PutRow = put_row_z16;
        rb->PutMonoRow = put_mono_row_z16;
        rb->PutValues = put_values_z16;
        rb->PutMonoValues = put_mono_values_z16;
        break;
    case TGL_VRB_Z24S8:
        v->cpp = 4;
        rb->InternalFormat = GL_DEPTH24_STENCIL8_EXT;
        rb->_BaseFormat = GL_DEPTH_STENCIL_EXT;
        rb->Format = MESA_FORMAT_Z24_S8;
        rb->DataType = GL_UNSIGNED_INT_24_8_EXT;
        rb->GetRow = get_row_z24s8;
        rb->GetValues = get_values_z24s8;
        rb->PutRow = put_row_z24s8;
        rb->PutMonoRow = put_mono_row_z24s8;
        rb->PutValues = put_values_z24s8;
        rb->PutMonoValues = put_mono_values_z24s8;
        break;
    }
    return rb;
}

int tgl_vrb_is(const struct gl_renderbuffer *rb)
{
    return rb && rb->ClassID == VRB_CLASS;
}

int tgl_vrb_validate(struct gl_renderbuffer *rb)
{
    struct tgl_vrb *v = vrb(rb);

    if (!v->surf)
        return -1;
    if (IDirectDrawSurface7_IsLost(v->surf) != DDERR_SURFACELOST)
        return 0;
    tgl_log("surf: bufor %d utracony, odtwarzam", v->kind);
    flip_leave(v, "utrata powierzchni", 0);
    tgl_surf_lost_gen++;
    v->mem = NULL;
    v->zmap.k = v->zmap.n = 0;
    if (IDirectDrawSurface7_Restore(v->surf) != DD_OK || !surf_addr(v))
        return -1;
    hw_locate(v);
    return 0;
}

/* ------------------------------------------------------- grid (diagnostyka) */

/*
 * grid=1 (W2, docs/27): przed każdą prezentacją 32 × 32 próbki RGB565 tylnego bufora na
 * siatce ze zmienną fazą, w RAM; na końcu do C:\TRIDTEST\GRID.BIN. Służy do porównania
 * obrazu gry między wersjami ICD (tools/tecra/q3/gridcmp.py). Układ musi już stać.
 * Rekord: numer, szerokość, wysokość, faza x, faza y (DWORD), potem 1024 słowa.
 * W 32 bpp tylko pełne zrzuty wskazanych klatek (fullshot).
 */
#define GRID_N      32
#define GRID_FRAMES 1600
struct grid_rec { DWORD frame, w, h, px, py; WORD s[GRID_N * GRID_N]; };
static struct grid_rec *grid;
static DWORD grid_count, grid_frame;

void tgl_vrb_grid(struct gl_renderbuffer *rb)
{
    struct tgl_vrb *v = vrb(rb);
    struct grid_rec *r;
    DWORD sx, sy, i, j;

    grid_frame++;
    if (!tgl_vrb_is(rb) || !v->mem || rb->Width < GRID_N || rb->Height < GRID_N)
        return;
    for (i = 0; i < (DWORD)tgl_cfg.nfullshot; i++)
        if (tgl_cfg.fullshot[i] == grid_frame) {
            char name[32];
            HANDLE f;
            DWORD n;
            wsprintfA(name, "C:\\TRIDTEST\\F%05lu.RAW", grid_frame);
            f = CreateFileA(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                for (j = 0; j < rb->Height; j++)
                    WriteFile(f, v->mem + j * v->pitch, rb->Width * v->cpp, &n, NULL);
                CloseHandle(f);
            }
        }
    if (v->cpp != 2)
        return;
    if (!grid)
        grid = calloc(GRID_FRAMES, sizeof *grid);
    if (!grid || grid_count >= GRID_FRAMES)
        return;
    r = &grid[grid_count++];
    sx = rb->Width / GRID_N;
    sy = rb->Height / GRID_N;
    r->frame = grid_frame;
    r->w = rb->Width;
    r->h = rb->Height;
    r->px = (grid_frame * 7) % sx;
    r->py = (grid_frame * 11 + grid_frame / sx) % sy;
    for (j = 0; j < GRID_N; j++) {
        const WORD *line = (const WORD *)(v->mem + (r->py + j * sy) * v->pitch);
        for (i = 0; i < GRID_N; i++)
            r->s[j * GRID_N + i] = line[r->px + i * sx];
    }
}

void tgl_grid_dump(void)
{
    HANDLE f;
    DWORD n;

    if (!grid)
        return;
    f = CreateFileA("C:\\TRIDTEST\\GRID.BIN", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, grid, grid_count * sizeof *grid, &n, NULL);
        CloseHandle(f);
    }
    tgl_log("grid: %lu klatek w GRID.BIN", grid_count);
    free(grid);
    grid = NULL;
    grid_count = grid_frame = 0;
}

/* ------------------------------------------------------- wyświetlanie */

/* lazyfinish: kopia poprzedniej klatki na ekran jeszcze nieuruchomiona (od niej nie było nowej
 * listy), to czekamy na układ, żeby ICD był najwyżej klatkę przed nim. Wspólne dla kopii do
 * okna (present_list) i klatek dorysowywanych przy Flipie (present_flip). Bez tego w klatkach
 * dorysowywanych procesor dopisywał do jednej listy dziesiątki klatek, do końca odcinka: menu
 * Serious Sama (ok. 1 ms procesora, 15 ms układu na klatkę) miało ponad sekundę zaległości,
 * limity xfer_wait i utracone listy (docs/09). */
static DWORD present_serial = ~0u;

static void present_throttle(void)
{
    tgl_list_take();
    if (tgl_cfg.lazyfinish && tgl_list.serial == present_serial && tgl_list.p != tgl_list.base) {
        tgl_prof.lf_throttle++;
        tgl_list_flush();
    }
}

/* Koniec kopii na ekran przy lazyfinish: resztę uruchomi wątek (tgl_list_handoff). */
static void present_kick(void)
{
    present_serial = tgl_list.serial;
    tgl_list_kick_idle();
}

/*
 * Kopia na ekran w liście ICD (G5): prostokąty obcinania okna z obcinacza DirectDraw, każdy
 * kopiowany silnikiem 2D z bufora koloru do pamięci ekranu. SwapBuffers nie czeka wtedy
 * na układ. GDI przy istniejącym obiekcie DirectDraw czeka na koniec list (docs/03), więc
 * nie pisze do ekranu w trakcie kopii. 1: kopia w liście, 0: trzeba zwykłego Blt.
 */
#define CLIP_MAX 32
static int present_list(struct tgl_vrb *v, LPDIRECTDRAWCLIPPER c, POINT p, LONG w, LONG h)
{
    struct { RGNDATAHEADER h; RECT r[CLIP_MAX]; } rd;
    LPDDRAWI_DDRAWSURFACE_GBL pg;
    DWORD size = sizeof rd, fb, fbsize, poff, i, dst, src;
    RECT win;

    tgl_list_take();
    if (!tgl_cfg.lpresent || !tgl_list.ok || !vrb_shown(v) || !tgl_hw_fb(&fb, &fbsize))
        return 0;
    present_throttle();
    pg = ((LPDDRAWI_DDRAWSURFACE_INT)g.primary)->lpLcl->lpGbl;
    poff = (DWORD)pg->fpVidMem - fb;
    if (poff >= fbsize || (poff & 15) || pg->lPitch <= 0 || (pg->lPitch & 15) || pg->lPitch > 0x3FF0
        || (v->pitch & 15) || v->pitch > 0x3FF0)
        return 0;
    SetRect(&win, p.x, p.y, p.x + w, p.y + h);
    if (IDirectDrawClipper_GetClipList(c, &win, (LPRGNDATA)&rd, &size) != DD_OK
        || rd.h.iType != RDH_RECTANGLES || rd.h.nCount > CLIP_MAX)
        return 0;
    dst = TGL_SURF2D(poff, pg->lPitch);
    src = TGL_SURF2D(v->hwoff, v->pitch);
    /* Cały region sprawdzony i miejsce zarezerwowane przed pierwszą kopią: albo całe okno
     * idzie listą, albo nic i kopiuje Blt (docs/13 §6, docs/27 W1). */
    for (i = 0; i < rd.h.nCount; i++) {
        RECT *r = &rd.r[i];
        if (r->left < win.left) r->left = win.left;
        if (r->top < win.top) r->top = win.top;
        if (r->right > win.right) r->right = win.right;
        if (r->bottom > win.bottom) r->bottom = win.bottom;
        if (r->right <= r->left || r->bottom <= r->top)
            continue;
        if (r->left < 0 || r->top < 0 || r->left - p.x < 0 || r->top - p.y < 0
            || r->right > 0x7FFF || r->bottom > 0x7FFF
            || r->right - p.x > 0x7FFF || r->bottom - p.y > 0x7FFF)
            return 0;
    }
    hwtri_bg_flush(1);
    if (tgl_list_room(24 * rd.h.nCount + (tgl_cfg.sync2d ? TGL_OFF_MAX : 0)) != TGL_HW_OK || !tgl_list.ok)
        return 0;
    for (i = 0; i < rd.h.nCount; i++) {
        RECT r = rd.r[i];
        if (r.right <= r.left || r.bottom <= r.top)
            continue;
        if (!tgl_list_copy2d(dst, r.left, r.top, src, r.left - p.x, r.top - p.y,
                             r.right - r.left, r.bottom - r.top, v->cpp)) {
            /* Nie powinno się zdarzyć po sprawdzeniu wyżej; zostaje ślad w logu. */
            tgl_log("surf: kopia na ekran przerwana przy prostokącie %lu z %lu", i,
                    (DWORD)rd.h.nCount);
            return 1;
        }
    }
    if (tgl_cfg.lazyfinish)
        present_kick();
    else
        tgl_list_flush();
    return 1;
}

/*
 * Flip w pełnym ekranie (G5, docs/09). Gdy okno zajmuje cały ekran, jest na pierwszym planie
 * i nic go nie zasłania, SwapBuffers nie kopiuje obrazu: na końcu listy klatki idzie zapis
 * początku obrazu (0x216C) na bufor, do którego rysowaliśmy, a następna klatka rysuje do
 * drugiego. Dwa bufory: A = pamięć ekranu (powierzchnia główna), B = powierzchnia bufora
 * tylnego. Renderbuffer zostaje ten sam, zmienia się tylko jego cel (hwoff, mem); hwtri
 * czyta cel przy każdym przeliczeniu stanu (swap woła hwtri_update po present).
 *
 * Przed rysowaniem do bufora, który schodzi z ekranu, tgl_list_idle czeka na przyjęcie
 * zmiany (0x2120 bit 2). Działa przy NOVSYNC (CR51 bit 2), więc obraz zachowuje się jak
 * przy kopii bez synchronizacji pionowej. Przy wyjściu z trybu (okno już nie na cały
 * ekran, zmiana rozmiaru, utrata powierzchni, usunięcie bufora, koniec procesu) ekran
 * wraca na A, a CR51 do stanu sprzed Flipa.
 */
int tgl_frame_cclear;               /* glClear koloru tylnego bufora w tej klatce */
float tgl_frame_oparea;             /* pole trójkątów nieprzezroczystych w tej klatce (hwtri) */
static DWORD fl_noclr, fl_copies;

/* Flip tylko dla klatek, które przerysowują cały ekran. Format pikseli obiecuje PFD_SWAP_COPY:
 * po SwapBuffers tylny bufor ma zawartość pokazanej klatki. Programy, które w części klatek
 * tylko dorysowują (intro Serious Sama: 30-56 trójkątów logo i wygaszenia na poprzedniej
 * klatce, bez czyszczenia; ekran tytułowy: postać na półprzezroczystym tle kładzionym na
 * poprzednią klatkę), przy Flipie dostawały klatkę sprzed dwóch i mrugały. Klatka liczy się
 * jako pełna przy Clear koloru albo gdy trójkąty bez mieszania mają łącznie pole co najmniej
 * ekranu (świat gry 3D zawsze; samej liczby trójkątów nie wystarczyło);
 * Flip dopiero po FLIP_STREAK pełnych klatkach z rzędu, inaczej kopia na ekran (zawartość
 * tylnego bufora zostaje). */
#define FLIP_STREAK     3
/* Flip między własnymi buforami w pamięci karty: [0] to bufor koloru programu (B), [1] (A)
 * i [2] (C, flipbufs=3) to dodatkowe powierzchnie tego samego rozmiaru; cel przechodzi po kolei
 * przez wszystkie. Bufor ekranu Windows (primary) w trybie Flip nie jest pokazywany: GDI rysuje
 * do niego przy zmianie trybu i odświeżaniu okien, a jako jeden z buforów Flipu dawał przebłyski
 * obcego obrazu (Serious Sam na starcie). Przy trzech buforach następna klatka rysuje do bufora,
 * który zszedł z ekranu klatkę wcześniej, więc jej lista nie czeka na przyjęcie ostatniej
 * zmiany początku obrazu (hw.c, tgl_flip_bufs). */
static struct {
    struct tgl_vrb *v;              /* bufor w trybie Flip, NULL: kopia */
    int n;                          /* liczba buforów: 2 albo 3 */
    int tgt;                        /* indeks bufora celu */
    int disp;                       /* indeks bufora ostatnio wysłanego na ekran, -1: primary */
    DWORD off[3];
    BYTE *mem[3];
    LPDIRECTDRAWSURFACE7 surf[3];   /* [0] należy do programu */
    DWORD p_off;                    /* bufor ekranu Windows */
    DWORD streak;                   /* pełnych klatek z rzędu */
    int copied;                     /* poprzednia klatka pokazana kopią (albo pierwsza) */
    DWORD flips;
} fl;

static void flip_target(int i)
{
    fl.tgt = i;
    fl.v->hwoff = fl.off[i];
    fl.v->mem = fl.mem[i];
}

/* Wyjście z trybu Flip dla bufora v (NULL: dla każdego): ekran wraca na bufor Windows, cel na
 * bufor programu. cur = 1: na ekran Windows trafia klatka z bufora celu (właśnie pokazywana
 * przez present), cur = 0: klatka obecnie na ekranie. */
static void flip_leave(struct tgl_vrb *v, const char *why, int cur)
{
    int i, disp;
    DWORD src;

    if (!fl.v || (v && fl.v != v))
        return;
    disp = fl.disp;
    if (tgl_list.ok) {
        tgl_list_flush();
        tgl_list_idle(1000);
    }
    src = cur ? fl.off[fl.tgt] : disp < 0 ? fl.p_off : fl.off[disp];
    if (src != fl.p_off && tgl_list.ok && tgl_list_room(24) == TGL_HW_OK && tgl_list.ok
        && tgl_list_copy2d(TGL_SURF2D(fl.p_off, fl.v->pitch), 0, 0, TGL_SURF2D(src, fl.v->pitch),
                           0, 0, (int)fl.v->base.Width, (int)fl.v->base.Height, fl.v->cpp)) {
        tgl_list_flush();
        tgl_list_idle(1000);
    }
    if (fl.flips && !tgl_hw_set_start(fl.p_off))
        tgl_log("surf: nie udało się przywrócić początku ekranu %06lx", fl.p_off);
    flip_target(0);
    for (i = 1; i < 3; i++)
        if (fl.surf[i]) {
            IDirectDrawSurface7_Release(fl.surf[i]);
            fl.surf[i] = NULL;
        }
    tgl_flip_wait = 0;
    tgl_flip_bufs = 2;
    if (!tgl_hw_novsync(0))
        tgl_log("surf: nie udało się przywrócić CR51");
    tgl_log("surf: Flip wyłączony (%s), buforów %d, Flipów %lu, kopii (klatki dorysowywane) %lu,"
            " bez Clear koloru %lu, na ekranie był %d", why, fl.n, fl.flips, fl_copies, fl_noclr,
            disp);
    fl_noclr = fl_copies = 0;
    fl.streak = 0;
    fl.copied = 0;
    fl.v = NULL;
    fl.flips = 0;
}

void tgl_surf_flip_off(void)
{
    flip_leave(NULL, "zamknięcie ICD", 0);
}

int tgl_surf_desktop_bpp(void)
{
    return (int)g.ppf.dwRGBBitCount;
}

static int full_clip(LPDIRECTDRAWCLIPPER c, LONG w, LONG h)
{
    struct { RGNDATAHEADER h; RECT r[4]; } rd;
    DWORD size = sizeof rd;
    RECT win;

    SetRect(&win, 0, 0, w, h);
    if (IDirectDrawClipper_GetClipList(c, &win, (LPRGNDATA)&rd, &size) != DD_OK
        || rd.h.iType != RDH_RECTANGLES || rd.h.nCount != 1)
        return 0;
    return rd.r[0].left <= 0 && rd.r[0].top <= 0 && rd.r[0].right >= w && rd.r[0].bottom >= h;
}

/* 1: obraz pokazany Flipem (albo już na ekranie przy wyjściu z trybu), 0: trzeba kopii. */
static int present_flip(struct tgl_vrb *v, LPDIRECTDRAWCLIPPER c, HWND hwnd, POINT p, LONG w,
                        LONG h)
{
    LPDDRAWI_DDRAWSURFACE_GBL pg;
    DWORD fb, fbsize, poff = 0;
    int ok;

    ok = tgl_cfg.flip && tgl_list.ok && vrb_shown(v) && tgl_hw_fb(&fb, &fbsize)
        && p.x == 0 && p.y == 0 && w == GetSystemMetrics(SM_CXSCREEN)
        && h == GetSystemMetrics(SM_CYSCREEN)
        && (LONG)v->base.Width == w && (LONG)v->base.Height == h
        && GetForegroundWindow() == GetAncestor(hwnd, GA_ROOT);
    if (ok) {
        pg = ((LPDDRAWI_DDRAWSURFACE_INT)g.primary)->lpLcl->lpGbl;
        poff = (DWORD)pg->fpVidMem - fb;
        ok = poff < fbsize && !(poff & 15) && pg->lPitch == v->pitch
            && poff + (DWORD)pg->lPitch * (DWORD)h <= fbsize
            && (!fl.v || (fl.v == v && fl.p_off == poff)) && full_clip(c, w, h);
    }
    if (!ok) {
        if (fl.v == v) {
            flip_leave(v, "okno nie na cały ekran", 1);
            RedrawWindow(NULL, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            return 1;                       /* ta klatka skopiowana na ekran Windows */
        }
        if (fl.v)
            flip_leave(NULL, "inny bufor", 0);
        return 0;
    }
    if (!fl.v) {
        int i, want = tgl_cfg.flipbufs >= 3 ? 3 : 2;

        ZeroMemory(&fl, sizeof fl);
        for (i = 1; i < want; i++) {
            struct tgl_vrb a;
            DWORD aoff;

            ZeroMemory(&a, sizeof a);
            a.kind = v->kind;
            if (surf_create(&a, (GLuint)w, (GLuint)h, 0) != DD_OK || !surf_addr(&a)
                || a.pitch != v->pitch || !vid_offset(a.surf, a.mem, &aoff, "bufor Flipu")) {
                if (a.surf)
                    IDirectDrawSurface7_Release(a.surf);
                break;
            }
            fl.surf[i] = a.surf;
            fl.off[i] = aoff;
            fl.mem[i] = a.mem;
        }
        if (i < 2) {
            tgl_log("surf: brak drugiego bufora Flipu %ldx%ld, zostaje kopia", (long)w, (long)h);
            tgl_cfg.flip = 0;
            return 0;
        }
        if (i < want)
            tgl_log("surf: brak trzeciego bufora Flipu, zostają dwa");
        fl.n = i;
        fl.v = v;
        fl.off[0] = v->hwoff;
        fl.mem[0] = v->mem;
        fl.p_off = poff;
        fl.tgt = 0;
        fl.disp = -1;
        tgl_flip_bufs = fl.n;
        tgl_hw_novsync(1);
        tgl_log("surf: Flip włączony: buforów %d (%06lx %06lx %06lx), pitch %ld, %ldx%ld", fl.n,
                fl.off[0], fl.off[1], fl.off[2], (long)v->pitch, (long)w, (long)h);
    }
    if (tgl_frame_cclear || tgl_frame_oparea >= (float)w * (float)h) {
        if (fl.streak < FLIP_STREAK)
            fl.streak++;
    } else {
        fl.streak = 0;
    }
    if (fl.streak < FLIP_STREAK) {
        /* Klatka dorysowywana: kopia celu na bufor pokazywany, cel bez zmian. */
        DWORD d = fl.disp < 0 ? fl.p_off : fl.off[fl.disp];
        hwtri_bg_flush(1);
        present_throttle();
        if (tgl_list_room(24) != TGL_HW_OK || !tgl_list.ok
            || !tgl_list_copy2d(TGL_SURF2D(d, v->pitch), 0, 0, TGL_SURF2D(v->hwoff, v->pitch), 0, 0,
                                (int)w, (int)h, v->cpp))
            return 0;
        fl_copies++;
        fl.copied = 1;
        if (tgl_cfg.lazyfinish)
            present_kick();
        else
            tgl_list_flush();
        return 1;
    }
    hwtri_bg_flush(1);                      /* odroczone tło przed zmianą początku obrazu */
    if (fl.copied || !fl.flips) {
        /* Wejście we Flip: pozostałe bufory (następne cele) dostają tę klatkę, żeby fragmenty,
         * których program nie przerysowuje (tło ekranu tytułowego), były we wszystkich. */
        int i;
        for (i = 0; i < fl.n; i++)
            if (i != fl.tgt
                && (tgl_list_room(24) != TGL_HW_OK || !tgl_list.ok
                    || !tgl_list_copy2d(TGL_SURF2D(fl.off[i], v->pitch), 0, 0,
                                        TGL_SURF2D(v->hwoff, v->pitch), 0, 0, (int)w, (int)h,
                                        v->cpp)))
                return 0;
        fl.copied = 0;
    }
    /* Zmiana początku obrazu przez CPU (MMIO), gdy układ skończy całą klatkę, łącznie
     * z rasteryzacją, a przed uruchomieniem listy następnej klatki (hw.c, flip_commit).
     * Zapis 0x216C w liście wykonywał czytnik poleceń, zanim układ dorysował koniec klatki:
     * przy lazyfinish na ekran trafiała klatka bez ostatniego dużego czworokąta (mruganie
     * wygaszenia w Serious Samie, docs/09). */
    /* Lista kończy się na tej klatce: następna klatka (rysowana do bufora, który schodzi
     * z ekranu) idzie w nowej liście, uruchamianej po przyjęciu zmiany. */
    tgl_list_flip_after(v->hwoff);
    if (tgl_cfg.lazyfinish) {
        tgl_list_kick_idle();               /* resztę uruchomi wątek (tgl_list_handoff) */
        tgl_flip_watch();                   /* wątek zmieni początek obrazu po klatce */
    } else if (tgl_list_flush() != TGL_HW_OK || tgl_list_idle(1000))
        return 1;                           /* lista przepadła: ekran bez zmian */
    fl.disp = fl.tgt;
    flip_target((fl.tgt + 1) % fl.n);
    fl.flips++;
    fl_noclr += !tgl_frame_cclear;
    return 1;
}

int tgl_vrb_present(struct gl_renderbuffer *rb, HWND hwnd, void **clipper)
{
    struct tgl_vrb *v = vrb(rb);
    LPDIRECTDRAWCLIPPER c = *clipper;
    RECT src, dst;
    POINT p = { 0, 0 };
    LONG w, h;
    HRESULT r;

    if (!g.primary || !v->surf || !hwnd)
        return 0;
    if (!c) {
        if (IDirectDraw7_CreateClipper(g.dd, 0, &c, NULL) != DD_OK)
            return 0;
        IDirectDrawClipper_SetHWnd(c, 0, hwnd);
        tgl_dd_acquire();
        *clipper = c;
    }
    if (!GetClientRect(hwnd, &dst) || !ClientToScreen(hwnd, &p))
        return 0;
    w = dst.right < (LONG)rb->Width ? dst.right : (LONG)rb->Width;
    h = dst.bottom < (LONG)rb->Height ? dst.bottom : (LONG)rb->Height;
    if (w <= 0 || h <= 0)
        return 1;                           /* okno zminimalizowane */
    SetRect(&src, 0, 0, w, h);
    SetRect(&dst, p.x, p.y, p.x + w, p.y + h);
    if (IDirectDrawSurface7_IsLost(g.primary) == DDERR_SURFACELOST)
        IDirectDrawSurface7_Restore(g.primary);
    {
        unsigned long long t0 = tgl_tsc();
        int ok = present_flip(v, c, hwnd, p, w, h) || present_list(v, c, p, w, h);
        TP_ADD(TP_PRESENT, t0);
        tgl_frame_cclear = 0;
        tgl_frame_oparea = 0;
        if (ok)
            return 1;
    }
    IDirectDrawSurface7_SetClipper(g.primary, c);
    if (tgl_cfg.lazyfinish)
        tgl_list_sync();                    /* Blt HAL-a nie czeka na nieuruchomioną listę */
    {
        unsigned long long t0 = tgl_tsc();
        r = IDirectDrawSurface7_Blt(g.primary, &dst, v->surf, &src, DDBLT_WAIT, NULL);
        TP_ADD(TP_PRESENT, t0);
    }
    if (r != DD_OK) {
        tgl_log("surf: Blt na ekran = %08lx", (DWORD)r);
        return 0;
    }
    /* CPU zaraz zacznie następną klatkę w tym samym buforze. */
    {
        unsigned long long t0 = tgl_tsc();
        while (IDirectDrawSurface7_GetBltStatus(v->surf, DDGBS_ISBLTDONE) == DDERR_WASSTILLDRAWING)
            ;
        TP_ADD(TP_PRESWAIT, t0);
    }
    return 1;
}

void tgl_clipper_free(void *clipper)
{
    if (!clipper)
        return;
    IDirectDrawClipper_Release((LPDIRECTDRAWCLIPPER)clipper);
    tgl_dd_release();
}

/* ------------------------------------------------------- tekstury (G4b) */

#define TS(t) ((LPDIRECTDRAWSURFACE7)(t)->s)

static void tex_pf(DDPIXELFORMAT *pf, int fmt)
{
    ZeroMemory(pf, sizeof *pf);
    pf->dwSize = sizeof *pf;
    switch (fmt) {
    case TGL_TF_565:
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 16;
        pf->dwRBitMask = 0xF800; pf->dwGBitMask = 0x07E0; pf->dwBBitMask = 0x001F;
        break;
    case TGL_TF_1555:
        pf->dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
        pf->dwRGBBitCount = 16;
        pf->dwRBitMask = 0x7C00; pf->dwGBitMask = 0x03E0; pf->dwBBitMask = 0x001F;
        pf->dwRGBAlphaBitMask = 0x8000;
        break;
    case TGL_TF_4444:
        pf->dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
        pf->dwRGBBitCount = 16;
        pf->dwRBitMask = 0x0F00; pf->dwGBitMask = 0x00F0; pf->dwBBitMask = 0x000F;
        pf->dwRGBAlphaBitMask = 0xF000;
        break;
    case TGL_TF_8888:
        pf->dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
        pf->dwRGBBitCount = 32;
        pf->dwRBitMask = 0xFF0000; pf->dwGBitMask = 0xFF00; pf->dwBBitMask = 0xFF;
        pf->dwRGBAlphaBitMask = 0xFF000000u;
        break;
    case TGL_TF_L8:
        pf->dwFlags = DDPF_LUMINANCE;
        pf->dwLuminanceBitCount = 8;
        pf->dwLuminanceBitMask = 0xFF;
        break;
    case TGL_TF_A8L8:
        pf->dwFlags = DDPF_LUMINANCE | DDPF_ALPHAPIXELS;
        pf->dwLuminanceBitCount = 16;
        pf->dwLuminanceBitMask = 0xFF;
        pf->dwLuminanceAlphaBitMask = 0xFF00;
        break;
    }
}

static int tsurf_addr(struct tgl_tsurf *t)
{
    DDSURFACEDESC2 d;
    HRESULT r;

    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    r = IDirectDrawSurface7_Lock(TS(t), NULL, &d, DDLOCK_WAIT | DDLOCK_NOSYSLOCK, NULL);
    if (r != DD_OK) {
        tgl_log("surf: tekstura: Lock = %08lx", (DWORD)r);
        return 0;
    }
    t->mem = d.lpSurface;
    t->pitch = d.lPitch;
    IDirectDrawSurface7_Unlock(TS(t), NULL);
    if (t->agp)
        return t->mem && agp_address(TS(t), t->mem, &t->off);
    return t->mem && vid_offset(TS(t), t->mem, &t->off, "tekstura");
}

static int tsurf_create(struct tgl_tsurf *t, int w, int h, int fmt, int agp)
{
    DDSURFACEDESC2 d;
    HRESULT r;

    ZeroMemory(t, sizeof *t);
    if (!g.dd)
        return -1;
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = w;
    d.dwHeight = h;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY
                     | (agp ? DDSCAPS_NONLOCALVIDMEM : DDSCAPS_LOCALVIDMEM);
    t->agp = agp;
    tex_pf(&d.ddpfPixelFormat, fmt);
    r = IDirectDraw7_CreateSurface(g.dd, &d, (LPDIRECTDRAWSURFACE7 *)&t->s, NULL);
    if (r != DD_OK) {
        t->s = NULL;
        if (r == DDERR_OUTOFVIDEOMEMORY)
            return 1;
        {
            static int logged;
            if (logged++ < 8)
                tgl_log("surf: tekstura%s %dx%d format %d = %08lx", agp ? " w AGP" : "", w, h,
                        fmt, (DWORD)r);
        }
        return -1;
    }
    t->gen = dd_gen;
    if (!tsurf_addr(t)) {
        tgl_tsurf_free(t);
        return -1;
    }
    return 0;
}

int tgl_tsurf_create(struct tgl_tsurf *t, int w, int h, int fmt)
{
    return tsurf_create(t, w, h, fmt, 0);
}

int tgl_tsurf_create_agp(struct tgl_tsurf *t, int w, int h, int fmt)
{
    return tsurf_create(t, w, h, fmt, 1);
}

int tgl_tsurf_alive(const struct tgl_tsurf *t)
{
    return t->s && t->gen == dd_gen;
}

void tgl_tsurf_free(struct tgl_tsurf *t)
{
    if (tgl_tsurf_alive(t))
        IDirectDrawSurface7_Release(TS(t));
    ZeroMemory(t, sizeof *t);
}

int tgl_tsurf_restore(struct tgl_tsurf *t)
{
    if (!tgl_tsurf_alive(t))
        return -1;
    if (IDirectDrawSurface7_IsLost(TS(t)) != DDERR_SURFACELOST)
        return 0;
    if (IDirectDrawSurface7_Restore(TS(t)) != DD_OK || !tsurf_addr(t))
        return -1;
    return 1;
}
