/*
 * tridgl.dll: warstwa ICD (Installable Client Driver) dla opengl32.dll z Windows 98.
 *
 * opengl32 znajduje nas przez escape OPENGL_GETINFO (0x1101) sterownika ekranu
 * (nazwa "TRID9910") i wpis w HKLM\Software\Microsoft\Windows\CurrentVersion\
 * OpenGLdrivers. Potem woła eksporty Drv*; DrvSetContext oddaje tablicę 336
 * funkcji OpenGL 1.1, przez którą opengl32 przekazuje wywołania gl* aplikacji.
 *
 * Funkcje w tablicy to punkty wejścia Mesy (przestrzeń nazw mgl*, które skaczą
 * przez bieżącą tablicę dyspozycji Mesy), więc zmiana stanu w Mesie nie wymaga
 * przebudowy tablicy ICD.
 */
#include <stdarg.h>
#include "tgl.h"
#include "cpuprof.h"

/* Nie dołączamy GL/gl.h: prototypy mgl* niżej są celowo bez typów. */
typedef void (*tgl_proc)(void);
extern tgl_proc _glapi_get_proc_address(const char *name);

struct tgl_cfg tgl_cfg;

void tgl_run_atexit(void);      /* crt9x.c */

/* ---------------------------------------------------------------- log */

static CRITICAL_SECTION g_log_cs;

void tgl_log(const char *fmt, ...)
{
    char buf[1024 + 32];            /* wvsprintfA pisze najwyżej 1024 bajty */
    va_list ap;
    HANDLE f;
    DWORD n;
    int len;

    if (!tgl_cfg.log)
        return;
    len = wsprintfA(buf, "%08lu ", GetTickCount());
    va_start(ap, fmt);
    len += wvsprintfA(buf + len, fmt, ap);
    va_end(ap);
    if (len > (int)sizeof(buf) - 3)
        len = sizeof(buf) - 3;
    buf[len++] = '\r';
    buf[len++] = '\n';

    EnterCriticalSection(&g_log_cs);
    f = CreateFileA(TGL_LOG, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        SetFilePointer(f, 0, NULL, FILE_END);
        WriteFile(f, buf, len, &n, NULL);
        CloseHandle(f);
    }
    LeaveCriticalSection(&g_log_cs);
}

/* ------------------------------------------------------- tablica ICD */

#define ICD_TABLE_SIZE 336

typedef struct {
    DWORD size;
    PROC table[ICD_TABLE_SIZE];
} ICDTABLE;

typedef void (APIENTRY *PFN_SETPROCTABLE)(const ICDTABLE *);

/* Prototypy punktów wejścia Mesy w przestrzeni nazw mgl*. Typ nie ma znaczenia,
 * do tablicy trafia tylko adres. */
#define ICD_ENTRY(func) extern void APIENTRY mgl##func(void);
#include "drivers/windows/icd/icdlist.h"
#undef ICD_ENTRY

static ICDTABLE g_icd_table = { ICD_TABLE_SIZE, {
#define ICD_ENTRY(func) (PROC)mgl##func,
#include "drivers/windows/icd/icdlist.h"
#undef ICD_ENTRY
} };

/* ---------------------------------------------------- formaty pikseli */

/*
 * Formaty zależą od głębi pulpitu (kolor bufora = kolor ekranu, żeby kopia na
 * ekran nie przeliczała pikseli). Wszystkie są przyspieszone z punktu widzenia
 * aplikacji: bez PFD_GENERIC_FORMAT, bo Quake 3 odrzuca formaty programowe.
 */
static const struct tgl_pf g_pf16[] = {
    /* color alpha depth stencil db */
    { 16, 0, 16, 0, 1 },
    { 16, 0, 24, 8, 1 },        /* układ ma szablon tylko przy Z 24+8 (docs/08) */
    { 16, 0, 16, 0, 0 },
};

static const struct tgl_pf g_pf32[] = {
    /* Bez alfy najpierw: program, który o nią nie prosi, dostaje bufor, w którym układ może
     * pominąć więcej pracy (sqclip, hwtri.c). Z 16 bit to mniej pracy pamięci niż 24+8. */
    { 32, 0, 24, 8, 1 },
    { 32, 0, 16, 0, 1 },
    { 32, 8, 24, 8, 1 },
    { 32, 8, 16, 0, 1 },
    { 32, 0, 24, 8, 0 },
    { 32, 8, 24, 8, 0 },
};

/* z16=1: Z 16 bit zamiast 24+8, czyli połowa ruchu do bufora Z. Mniejsza dokładność i brak
 * szablonu, więc tylko na życzenie. */
static const struct tgl_pf g_pf32z16[] = {
    { 32, 0, 16, 0, 1 },
    { 32, 8, 16, 0, 1 },
    { 32, 0, 16, 0, 0 },
    { 32, 8, 16, 0, 0 },
};

static const struct tgl_pf *pf_table(HDC hdc, int *count)
{
    int bpp = GetDeviceCaps(hdc, BITSPIXEL) * GetDeviceCaps(hdc, PLANES);

    if (bpp == 16 || bpp == 15) {
        *count = sizeof(g_pf16) / sizeof(g_pf16[0]);
        return g_pf16;
    }
    if ((bpp == 32 || bpp == 24) && tgl_cfg.z16) {
        *count = sizeof(g_pf32z16) / sizeof(g_pf32z16[0]);
        return g_pf32z16;
    }
    if (bpp == 32 || bpp == 24) {
        *count = sizeof(g_pf32) / sizeof(g_pf32[0]);
        return g_pf32;
    }
    *count = 0;     /* 8 bpp z paletą: nie obsługujemy */
    return NULL;
}

int tgl_pf_count(HDC hdc)
{
    int n;
    pf_table(hdc, &n);
    return n;
}

int tgl_pf_get(HDC hdc, int index, struct tgl_pf *out)
{
    int n;
    const struct tgl_pf *t = pf_table(hdc, &n);

    if (!t || index < 1 || index > n)
        return 0;
    *out = t[index - 1];
    return 1;
}

static void fill_pfd(const struct tgl_pf *pf, PIXELFORMATDESCRIPTOR *d)
{
    ZeroMemory(d, sizeof(*d));
    d->nSize = sizeof(*d);
    d->nVersion = 1;
    d->dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
    if (pf->db)
        d->dwFlags |= PFD_DOUBLEBUFFER | PFD_SWAP_COPY;
    d->iPixelType = PFD_TYPE_RGBA;
    d->iLayerType = PFD_MAIN_PLANE;
    if (pf->color == 16) {
        d->cColorBits = 16;
        d->cRedBits = 5;   d->cRedShift = 11;
        d->cGreenBits = 6; d->cGreenShift = 5;
        d->cBlueBits = 5;  d->cBlueShift = 0;
    } else {
        d->cColorBits = 32;
        d->cRedBits = 8;   d->cRedShift = 16;
        d->cGreenBits = 8; d->cGreenShift = 8;
        d->cBlueBits = 8;  d->cBlueShift = 0;
        if (pf->alpha) {
            d->cAlphaBits = 8;
            d->cAlphaShift = 24;
        }
    }
    d->cDepthBits = pf->depth;
    d->cStencilBits = pf->stencil;
}

/* Format ustawiony oknu przez DrvSetPixelFormat. Win98 nie trzyma go za nas
 * w GDI, a jedno okno może mieć format tylko raz, więc wystarczy mała tablica. */
#define MAX_WINDOWS 32

static struct { HWND hwnd; int pf; } g_win[MAX_WINDOWS];
static CRITICAL_SECTION g_cs;

int tgl_window_pf(HDC hdc)
{
    HWND w = WindowFromDC(hdc);
    int i, pf = 0;

    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAX_WINDOWS; i++) {
        if (g_win[i].hwnd && g_win[i].hwnd == w) {
            if (!IsWindow(w)) {
                g_win[i].hwnd = NULL;       /* okno zniknęło, uchwyt wolny */
                continue;
            }
            pf = g_win[i].pf;
            break;
        }
    }
    LeaveCriticalSection(&g_cs);
    return pf;
}

void tgl_drop_window(HWND w)
{
    int i;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAX_WINDOWS; i++)
        if (g_win[i].hwnd == w)
            g_win[i].hwnd = NULL;
    tgl_forget_window(w);
    LeaveCriticalSection(&g_cs);
}

static int set_window_pf(HDC hdc, int pf)
{
    HWND w = WindowFromDC(hdc);
    int i, free_slot = -1, ok = 0;

    if (!w)
        return 0;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAX_WINDOWS; i++) {
        if (g_win[i].hwnd && !IsWindow(g_win[i].hwnd)) {
            tgl_forget_window(g_win[i].hwnd);
            g_win[i].hwnd = NULL;
        }
        if (g_win[i].hwnd == w) {
            ok = (g_win[i].pf == pf);       /* drugi raz tylko ten sam format */
            goto out;
        }
        if (!g_win[i].hwnd && free_slot < 0)
            free_slot = i;
    }
    if (free_slot >= 0) {
        g_win[free_slot].hwnd = w;
        g_win[free_slot].pf = pf;
        ok = 1;
    }
out:
    LeaveCriticalSection(&g_cs);
    return ok;
}

/* -------------------------------------------------------- eksporty Drv */

BOOL APIENTRY DrvValidateVersion(ULONG version)
{
    tgl_log("DrvValidateVersion(%lu)", version);
    return TRUE;
}

int APIENTRY DrvDescribePixelFormat(HDC hdc, int index, UINT bytes,
                                    LPPIXELFORMATDESCRIPTOR pfd)
{
    struct tgl_pf pf;
    int n = tgl_pf_count(hdc);

    if (pfd && bytes >= sizeof(PIXELFORMATDESCRIPTOR) && tgl_pf_get(hdc, index, &pf))
        fill_pfd(&pf, pfd);
    else if (pfd && index != 0)
        tgl_log("DrvDescribePixelFormat(%d, %u): zły indeks albo rozmiar", index, bytes);
    return n;
}

BOOL APIENTRY DrvSetPixelFormat(HDC hdc, LONG index)
{
    struct tgl_pf pf;
    BOOL ok = tgl_pf_get(hdc, index, &pf) && set_window_pf(hdc, index);

    tgl_log("DrvSetPixelFormat(hwnd %08lx, %ld) = %d",
            (DWORD)WindowFromDC(hdc), index, ok);
    return ok;
}

HGLRC APIENTRY DrvCreateLayerContext(HDC hdc, int layer)
{
    struct tgl_pf pf;
    struct tgl_ctx *c = NULL;
    int index;

    if (layer != 0) {
        tgl_log("DrvCreateLayerContext: warstwa %d nieobsługiwana", layer);
        return NULL;
    }
    index = tgl_window_pf(hdc);
    if (!index || !tgl_pf_get(hdc, index, &pf)) {
        tgl_log("DrvCreateContext: okno %08lx bez formatu pikseli",
                (DWORD)WindowFromDC(hdc));
        SetLastError(ERROR_INVALID_PIXEL_FORMAT);
        return NULL;
    }
    tgl_pb_format(WindowFromDC(hdc), &pf);
    c = tgl_ctx_create(hdc, &pf);
    tgl_log("DrvCreateContext(hwnd %08lx, pf %d: %d/%d/%d/%d db %d) = %08lx",
            (DWORD)WindowFromDC(hdc), index, pf.color, pf.alpha, pf.depth,
            pf.stencil, pf.db, (DWORD)c);
    return (HGLRC)c;
}

HGLRC APIENTRY DrvCreateContext(HDC hdc)
{
    return DrvCreateLayerContext(hdc, 0);
}

/* Program skończył się bez usunięcia kontekstu: opengl32 usuwa go sam, ale dopiero gdy nasza biblioteka i msvcrt z jej
 * pamięcią są już po DLL_PROCESS_DETACH. Nie ma wtedy czego zwalniać. */
static int gone;

BOOL APIENTRY DrvDeleteContext(HGLRC h)
{
    if (gone)
        return TRUE;
    tgl_log("DrvDeleteContext(%08lx)", (DWORD)h);
    if (!h)
        return FALSE;
    tgl_ctx_destroy((struct tgl_ctx *)h);
    return TRUE;
}

const ICDTABLE *APIENTRY DrvSetContext(HDC hdc, HGLRC h, PFN_SETPROCTABLE cb)
{
    (void)cb;
    if (gone)
        return NULL;
    if (!tgl_ctx_make_current((struct tgl_ctx *)h, hdc)) {
        tgl_log("DrvSetContext(hwnd %08lx, %08lx): błąd",
                (DWORD)WindowFromDC(hdc), (DWORD)h);
        return NULL;
    }
    tgl_log("DrvSetContext(hwnd %08lx, %08lx)", (DWORD)WindowFromDC(hdc), (DWORD)h);
    if (tgl_cfg.cpuprof) {
        static int once;
        if (!once++)
            cpuprof_init(g_icd_table.table, ICD_TABLE_SIZE, (PROC)mglDrawElements);
    }
    return &g_icd_table;
}

BOOL APIENTRY DrvReleaseContext(HGLRC h)
{
    if (gone)
        return TRUE;
    (void)h;
    tgl_ctx_make_current(NULL, NULL);
    return TRUE;
}

BOOL APIENTRY DrvShareLists(HGLRC from, HGLRC to)
{
    BOOL ok = tgl_ctx_share((struct tgl_ctx *)from, (struct tgl_ctx *)to);
    tgl_log("DrvShareLists(%08lx, %08lx) = %d", (DWORD)from, (DWORD)to, ok);
    return ok;
}

BOOL APIENTRY DrvCopyContext(HGLRC src, HGLRC dst, UINT mask)
{
    return tgl_ctx_copy((struct tgl_ctx *)src, (struct tgl_ctx *)dst, mask);
}

BOOL APIENTRY DrvSwapBuffers(HDC hdc)
{
    return tgl_swap(hdc);
}

BOOL APIENTRY DrvSwapLayerBuffers(HDC hdc, UINT planes)
{
    if (planes & WGL_SWAP_MAIN_PLANE)
        return tgl_swap(hdc);
    return FALSE;
}

/*
 * GL_SGIS_multitexture (Quake 2 3.14, GLQuake, gry na silniku Quake 2): poprzednik
 * GL_ARB_multitexture. Wybór jednostki dotyczy stanu tekstur i tablic współrzędnych naraz.
 * Wyliczenia jednostek jak w tych grach (TEXTURE0_SGIS 0x835E, TEXTURE1_SGIS 0x835F);
 * wartości ARB przechodzą bez zmian. Funkcje to wrappery na wejścia ARB Mesy.
 */
typedef void (APIENTRY *PFN_ACT)(unsigned);
typedef void (APIENTRY *PFN_MTC2F)(unsigned, float, float);
typedef void (APIENTRY *PFN_MTC2FV)(unsigned, const float *);
static PFN_ACT sg_active, sg_client;
static PFN_MTC2F sg_mtc2f;
static PFN_MTC2FV sg_mtc2fv;

static unsigned sgis_unit(unsigned t)
{
    if (t >= 0x835E && t < 0x835E + 2)
        return 0x84C0u /* GL_TEXTURE0_ARB */ + (t - 0x835E);
    return t;
}

static void APIENTRY sgis_select(unsigned t)
{
    sg_active(sgis_unit(t));
    sg_client(sgis_unit(t));
}

static void APIENTRY sgis_select_coord(unsigned t)
{
    sg_client(sgis_unit(t));
}

static void APIENTRY sgis_mtc2f(unsigned t, float s, float r)
{
    sg_mtc2f(sgis_unit(t), s, r);
}

static void APIENTRY sgis_mtc2fv(unsigned t, const float *v)
{
    sg_mtc2fv(sgis_unit(t), v);
}

static PROC sgis_proc(const char *name)
{
    if (!sg_active) {
        sg_active = (PFN_ACT)_glapi_get_proc_address("mglActiveTextureARB");
        sg_client = (PFN_ACT)_glapi_get_proc_address("mglClientActiveTextureARB");
        sg_mtc2f = (PFN_MTC2F)_glapi_get_proc_address("mglMultiTexCoord2fARB");
        sg_mtc2fv = (PFN_MTC2FV)_glapi_get_proc_address("mglMultiTexCoord2fvARB");
        if (!sg_active || !sg_client || !sg_mtc2f || !sg_mtc2fv) {
            sg_active = NULL;
            return NULL;
        }
    }
    if (!strcmp(name, "glSelectTextureSGIS"))
        return (PROC)sgis_select;
    if (!strcmp(name, "glSelectTextureCoordSetSGIS"))
        return (PROC)sgis_select_coord;
    if (!strcmp(name, "glMTexCoord2fSGIS") || !strcmp(name, "glMultiTexCoord2fSGIS"))
        return (PROC)sgis_mtc2f;
    if (!strcmp(name, "glMTexCoord2fvSGIS") || !strcmp(name, "glMultiTexCoord2fvSGIS"))
        return (PROC)sgis_mtc2fv;
    return NULL;
}

PROC APIENTRY DrvGetProcAddress(LPCSTR name)
{
    char buf[128];
    PROC p = NULL;
    int i;

    /* Mesa jest zbudowana z przestrzenią nazw mgl*, aplikacje pytają o gl*. */
    if (name && name[0] == 'g' && name[1] == 'l') {
        buf[0] = 'm';
        for (i = 0; name[i] && i < (int)sizeof(buf) - 2; i++)
            buf[i + 1] = name[i];
        buf[i + 1] = 0;
        /* SGIS przed Mesą: _glapi_get_proc_address zwraca dla nieznanej nazwy pusty,
         * dynamicznie utworzony wpis tablicy zamiast NULL. */
        if (strstr(name, "SGIS"))
            p = sgis_proc(name);
        if (!p)
            p = (PROC)_glapi_get_proc_address(buf);
    }
    if (name && *name == 'w')
        p = tgl_wgl_proc(name);
    if (name && tgl_cfg.cpuprof)
        p = cpuprof_proc(name, p);
    tgl_log("DrvGetProcAddress(%s) = %08lx", name ? name : "(null)", (DWORD)p);
    return p;
}

BOOL APIENTRY DrvDescribeLayerPlane(HDC hdc, int pf, int layer, UINT bytes,
                                    LPLAYERPLANEDESCRIPTOR d)
{
    (void)hdc; (void)pf; (void)layer; (void)bytes; (void)d;
    return FALSE;
}

int APIENTRY DrvSetLayerPaletteEntries(HDC hdc, int layer, int start, int n,
                                       const COLORREF *c)
{
    (void)hdc; (void)layer; (void)start; (void)n; (void)c;
    return 0;
}

int APIENTRY DrvGetLayerPaletteEntries(HDC hdc, int layer, int start, int n,
                                       COLORREF *c)
{
    (void)hdc; (void)layer; (void)start; (void)n; (void)c;
    return 0;
}

BOOL APIENTRY DrvRealizeLayerPalette(HDC hdc, int layer, BOOL realize)
{
    (void)hdc; (void)layer; (void)realize;
    return FALSE;
}

/* -------------------------------------------------------- start DLL */

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char exe[MAX_PATH];

        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_cs);
        InitializeCriticalSection(&g_log_cs);
        tgl_pb_init(inst);
        tgl_hw_init();
        tgl_surf_init();
        tgl_cfg.log = GetPrivateProfileIntA("gl", "log", 0, TGL_INI);
        tgl_cfg.null = GetPrivateProfileIntA("gl", "null", 0, TGL_INI);
        tgl_cfg.hw = GetPrivateProfileIntA("gl", "hw", 1, TGL_INI);
        tgl_cfg.vram = GetPrivateProfileIntA("gl", "vram", 1, TGL_INI);
        tgl_cfg.tri = GetPrivateProfileIntA("gl", "tri", 1, TGL_INI);
        tgl_cfg.dither = GetPrivateProfileIntA("gl", "dither", 0, TGL_INI);
        tgl_cfg.listkb = GetPrivateProfileIntA("gl", "listkb", 1, TGL_INI);
        if (tgl_cfg.listkb < 1)
            tgl_cfg.listkb = 1;
        tgl_cfg.tex = GetPrivateProfileIntA("gl", "tex", 1, TGL_INI);
        tgl_cfg.tex32 = GetPrivateProfileIntA("gl", "tex32", 0, TGL_INI);
        tgl_cfg.lclear = GetPrivateProfileIntA("gl", "lclear", 1, TGL_INI);
        tgl_cfg.lpresent = GetPrivateProfileIntA("gl", "lpresent", 1, TGL_INI);
        tgl_cfg.vreuse = GetPrivateProfileIntA("gl", "vreuse", 1, TGL_INI);
        tgl_cfg.cmdreuse = GetPrivateProfileIntA("gl", "cmdreuse", 0, TGL_INI) == 1;
        tgl_cfg.frametimes = tgl_cfg.log && GetPrivateProfileIntA("gl", "frametimes", 0, TGL_INI);
        tgl_cfg.earlyclear = GetPrivateProfileIntA("gl", "earlyclear", 1, TGL_INI);
        tgl_cfg.nokick = GetPrivateProfileIntA("gl", "nokick", 0, TGL_INI);
    tgl_cfg.lodfix = GetPrivateProfileIntA("gl", "lodfix", 1, TGL_INI);
    tgl_cfg.sqclip = GetPrivateProfileIntA("gl", "sqclip", 1, TGL_INI);
    tgl_cfg.texstrip = GetPrivateProfileIntA("gl", "texstrip", 1, TGL_INI);
    if (tgl_cfg.texstrip < 0 || tgl_cfg.texstrip > 2)
        tgl_cfg.texstrip = 0;
        tgl_cfg.coverage = tgl_cfg.log ? GetPrivateProfileIntA("gl", "coverage", 0, TGL_INI) : 0;
        if (tgl_cfg.coverage)
            tgl_cfg.frametimes = 1;
        tgl_cfg.alphazero = GetPrivateProfileIntA("gl", "alphazero", 1, TGL_INI);
        tgl_cfg.alphaclip = GetPrivateProfileIntA("gl", "alphaclip", 2, TGL_INI);
        tgl_cfg.alphacut = GetPrivateProfileIntA("gl", "alphacut", 0, TGL_INI);
        tgl_cfg.lazy = GetPrivateProfileIntA("gl", "lazy", 1, TGL_INI);
        tgl_cfg.lazyfinish = GetPrivateProfileIntA("gl", "lazyfinish", 1, TGL_INI);
        tgl_cfg.frontsort = GetPrivateProfileIntA("gl", "frontsort", 0, TGL_INI);
        tgl_cfg.bgdefer = GetPrivateProfileIntA("gl", "bgdefer", 1, TGL_INI);
        tgl_cfg.guard = GetPrivateProfileIntA("gl", "guard", 1, TGL_INI);
        tgl_cfg.guardlim = GetPrivateProfileIntA("gl", "guardlim", 2048, TGL_INI);
        tgl_cfg.texstage = GetPrivateProfileIntA("gl", "texstage", 1, TGL_INI);
        tgl_cfg.sync2d = GetPrivateProfileIntA("gl", "sync2d", 1, TGL_INI) != 0;
        tgl_hang_on = GetPrivateProfileIntA("gl", "hangreset", 1, TGL_INI) != 0;
        tgl_cfg.agptex = GetPrivateProfileIntA("gl", "agptex", 1, TGL_INI);
        tgl_cfg.sgis = GetPrivateProfileIntA("gl", "sgis", 0, TGL_INI);
        tgl_cfg.flip = GetPrivateProfileIntA("gl", "flip", 1, TGL_INI);
        tgl_cfg.flipbufs = GetPrivateProfileIntA("gl", "flipbufs", 3, TGL_INI);
        tgl_cfg.z16 = GetPrivateProfileIntA("gl", "z16", 0, TGL_INI);
        tgl_cfg.zslice = GetPrivateProfileIntA("gl", "zslice", 0, TGL_INI);
        if (tgl_cfg.zslice < 2 || tgl_cfg.zslice > 16 || (tgl_cfg.zslice & (tgl_cfg.zslice - 1)))
            tgl_cfg.zslice = 0;
        tgl_cfg.zalways = GetPrivateProfileIntA("gl", "zalways", 0, TGL_INI);
        tgl_cfg.zskip = GetPrivateProfileIntA("gl", "zskip", 0, TGL_INI);
        if (tgl_cfg.zskip < 0 || tgl_cfg.zskip > 5)
            tgl_cfg.zskip = 0;
        tgl_cfg.grid = GetPrivateProfileIntA("gl", "grid", 0, TGL_INI);
        tgl_cfg.cpuprof = tgl_cfg.log ? GetPrivateProfileIntA("gl", "cpuprof", 0, TGL_INI) : 0;
        tgl_cfg.delayus = GetPrivateProfileIntA("gl", "delayus", 0, TGL_INI);
        {
            char buf[160], *p = buf;
            GetPrivateProfileStringA("gl", "fullshot", "", buf, sizeof buf, TGL_INI);
            tgl_cfg.nfullshot = 0;
            while (*p && tgl_cfg.nfullshot < 16) {
                DWORD v = 0;
                while (*p >= '0' && *p <= '9')
                    v = v * 10 + (DWORD)(*p++ - '0');
                if (v)
                    tgl_cfg.fullshot[tgl_cfg.nfullshot++] = v;
                while (*p && (*p < '0' || *p > '9'))
                    p++;
            }
        }
        tgl_cfg.zmargin = GetPrivateProfileIntA("gl", "zmargin", 8, TGL_INI);
        if (tgl_cfg.zskip >= 4 && (tgl_cfg.zmargin < 8 || tgl_cfg.zmargin > 65535))
            tgl_cfg.zmargin = 8;
        if (tgl_cfg.zskip || tgl_cfg.coverage)      /* liczą Z w całym zakresie */
            tgl_cfg.zslice = 0;
        if (!GetModuleFileNameA(NULL, exe, sizeof(exe)))
            exe[0] = 0;
        tgl_log("start: tridgl " __DATE__ " " __TIME__ ", proces %s, null=%d hw=%d vram=%d"
                " tri=%d dither=%d listkb=%d tex=%d tex32=%d lclear=%d lpresent=%d vreuse=%d lazy=%d"
                " alphazero=%d earlyclear=%d coverage=%d nokick=%d lodfix=%d sqclip=%d alphacut=%d lazyfinish=%d flip=%d frontsort=%d alphaclip=%d zskip=%d zmargin=%d grid=%d bgdefer=%d guard=%d texstage=%d sgis=%d texstrip=%d agptex=%d flipbufs=%d z16=%d zslice=%d sync2d=%d hangreset=%d", exe, tgl_cfg.null, tgl_cfg.hw,
                tgl_cfg.vram, tgl_cfg.tri, tgl_cfg.dither, tgl_cfg.listkb, tgl_cfg.tex, tgl_cfg.tex32,
                tgl_cfg.lclear, tgl_cfg.lpresent, tgl_cfg.vreuse, tgl_cfg.lazy, tgl_cfg.alphazero,
                tgl_cfg.earlyclear, tgl_cfg.coverage, tgl_cfg.nokick, tgl_cfg.lodfix, tgl_cfg.sqclip, tgl_cfg.alphacut, tgl_cfg.lazyfinish, tgl_cfg.flip, tgl_cfg.frontsort, tgl_cfg.alphaclip, tgl_cfg.zskip, tgl_cfg.zmargin, tgl_cfg.grid, tgl_cfg.bgdefer, tgl_cfg.guard, tgl_cfg.texstage, tgl_cfg.sgis, tgl_cfg.texstrip,
                tgl_cfg.agptex, tgl_cfg.flipbufs, tgl_cfg.z16, tgl_cfg.zslice,
                tgl_cfg.sync2d, tgl_hang_on);
    } else if (reason == DLL_PROCESS_DETACH) {
        tgl_log("koniec procesu");
        tgl_hang_exit();                        /* najpierw: na układ, który stoi, czekałoby GDI z Win16Mutex */
        tgl_surf_flip_off();
        tgl_run_atexit();
        gone = 1;
    }
    return TRUE;
}
