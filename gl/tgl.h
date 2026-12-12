/*
 * tridgl.dll: wspólne deklaracje warstwy ICD i kontekstu Mesy.
 *
 * Etap G0 (docs/07-opengl.md): rysowanie programowe Mesy (swrast) do pamięci,
 * wyświetlanie przez GDI. Tryb "null" pomija rasteryzację i Clear, żeby zmierzyć
 * koszt rdzenia (API, vbo, tnl, budowa wierzchołków) bez kosztu pikseli.
 */
#ifndef TGL_H
#define TGL_H

#include <windows.h>

#define TGL_INI "C:\\TRIDTEST\\TRIDGL.INI"
#define TGL_LOG "C:\\TRIDTEST\\TRIDGL.LOG"

/* Opis formatu pikseli widziany przez opengl32 i przez nasz kontekst. */
struct tgl_pf {
    int color;      /* bity koloru: 16 albo 32 */
    int alpha;      /* bity alfa w buforze koloru */
    int depth;      /* bity Z */
    int stencil;    /* bity szablonu */
    int db;         /* podwójne buforowanie */
};

struct tgl_cfg {
    int log;        /* 1 = log wywołań Drv* do TGL_LOG */
    int null;       /* 1 = bez rasteryzacji, bez Clear i bez wyświetlania */
};

extern struct tgl_cfg tgl_cfg;

void tgl_log(const char *fmt, ...);

/* icd.c */
int  tgl_pf_count(HDC hdc);
int  tgl_pf_get(HDC hdc, int index, struct tgl_pf *out);   /* index od 1 */
int  tgl_window_pf(HDC hdc);                               /* 0 = nieustawiony */

/* swctx.c: kontekst jest nieprzezroczysty dla icd.c */
struct tgl_ctx;
struct tgl_ctx *tgl_ctx_create(HDC hdc, const struct tgl_pf *pf);
void tgl_ctx_destroy(struct tgl_ctx *c);
int  tgl_ctx_make_current(struct tgl_ctx *c, HDC hdc);     /* c == NULL: odłącz */
int  tgl_ctx_share(struct tgl_ctx *from, struct tgl_ctx *to);
int  tgl_ctx_copy(struct tgl_ctx *src, struct tgl_ctx *dst, UINT mask);
int  tgl_swap(HDC hdc);
void tgl_forget_window(HWND hwnd);

#endif
