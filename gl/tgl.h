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
    int hw;         /* 1 = dostęp do układu przez HAL (G2: na razie tylko test przy otwarciu) */
    int vram;       /* 1 = bufory okien jako powierzchnie DirectDraw w pamięci karty (G3) */
    int tri;        /* 1 = trójkąty rysuje układ przez listy komend (G4) */
    int dither;     /* 1 = dithering w układzie, gdy GL_DITHER (domyślnie włączony w GL) */
    int listkb;     /* po ilu KB lista idzie do układu, zanim się zapełni */
    int tex;        /* 1 = tekstury w pamięci karty i teksturowanie w układzie (G4b) */
    int tex32;      /* 1 = tekstury bez rozmiaru (GL_RGB, GL_RGBA) w 32 bitach, 0 = w 16 */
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

/* surf.c: obiekt DirectDraw procesu (IDirectDraw7, DDSCL_NORMAL) z licznikiem odwołań;
 * pierwsze utworzenie w systemie wywołuje DriverInit HAL-a. tgl_dd_acquire zwiększa licznik
 * zawsze (także przy błędzie, wtedy zwraca 0), więc każde wywołanie wymaga tgl_dd_release. */
void  tgl_surf_init(void);                  /* DllMain */
int   tgl_dd_acquire(void);
void  tgl_dd_release(void);

/* hw.c: dostęp do układu przez blok TRIDICD naszego HAL-a (hal/tridicd.h) */
#define TGL_HW_OK       0
#define TGL_HW_NONE     (-1)    /* brak bloku albo HAL nie w trybie new */
#define TGL_HW_D3D      (-2)    /* silnik u kontekstu D3D oryginału */
#define TGL_HW_LOST     (-3)    /* Windows w tle albo pamięć VGA u DOS-a */
#define TGL_HW_TIMEOUT  (-4)    /* układ nie wrócił do bezczynności */
void  tgl_hw_init(void);                    /* DllMain */
int   tgl_hw_open(void);                    /* 1: układ dostępny */
void  tgl_hw_close(void);
int   tgl_hw_enter(void);                   /* TGL_HW_OK: Win16Mutex wzięty, silnik nasz */
void  tgl_hw_leave(void);
DWORD tgl_hw_rd(DWORD reg);
void  tgl_hw_wr(DWORD reg, DWORD v);
int   tgl_hw_fb(DWORD *base, DWORD *size);  /* adres liniowy i rozmiar pamięci karty */

/* hw.c: listy komend ICD w buforach AGP oryginału (G4, docs/07). Lista jest jedna na proces:
 * tgl_list.p to miejsce następnego słowa, tgl_list.end granica (z zapasem). Kto zaczyna
 * pisać do świeżej listy (tgl_list.fresh), wysyła najpierw pełny stan. */
struct tgl_list {
    DWORD *p, *end;
    DWORD *base;
    int fresh;                  /* lista pusta od ostatniego uruchomienia: stan od nowa */
    void *owner;                /* kontekst, którego stan jest w tej liście */
    int ok;                     /* bufory przydzielone */
};
extern struct tgl_list tgl_list;
/* Rośnie przy każdym potwierdzonym końcu pracy układu (tgl_list_idle): tekstura użyta przy
 * tej samej wartości może być jeszcze czytana przez układ. */
extern DWORD tgl_idle_count;
int   tgl_list_open(void);                  /* 1: są bufory list */
void  tgl_list_close(void);
int   tgl_list_flush(void);                 /* uruchamia zapisaną część; TGL_HW_* */
int   tgl_list_idle(DWORD ms);              /* czeka na koniec list, 2D i kolejki; 0 = bezczynny */
int   tgl_list_room(DWORD words);           /* miejsce na words słów, w razie potrzeby flush */

#endif
