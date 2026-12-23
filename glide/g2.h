/*
 * glide2x.dll: wspólne deklaracje (docs-pl/43-plan-glide.md).
 *
 * Biblioteka rysuje wprost listami komend układu, bez OpenGL. Dostęp do układu i listy to ten sam
 * plik co w ICD (gl/hw.c), reszta jest osobna:
 *   chipglue.c  funkcje, których hw.c oczekuje od biblioteki (log, opcje)
 *   win.c       tryb ekranu, bufory w pamięci karty, zamiana buforów
 *   cb.c        zaplecze: stan Glide na rejestry CyberBlade XP, trójkąty, czyszczenie
 *   comb.c      kombinery Voodoo na stopnie układu
 *   tex.c       pamięć tekstur TMU 1:1 w pamięci karty, palety
 *   api.c, draw.c, lfb.c, guutil.c, texfmt.c   funkcje Glide
 */
#ifndef G2_H
#define G2_H

#include <windows.h>
#include "glide2.h"
#include "../gl/tgl.h"

#define FX_ENTRY(ret) ret GLIDE_API

#define G2_INI TGL_DIR "\\GLIDE.INI"
#define G2_LOG TGL_DIR "\\GLIDE.LOG"

#define G2_BUFS 3
#define G2_TMUS 2
#define G2_TMU_BYTES (2u << 20)

/* Powierzchnia w pamięci karty. */
struct g2_surf {
    void *dd;                   /* LPDIRECTDRAWSURFACE7 */
    BYTE *mem;                  /* adres dla procesora */
    DWORD off;                  /* przesunięcie w pamięci karty dla układu */
    DWORD pitch;                /* bajtów na wiersz */
};

/* Kombiner: funkcja, współczynnik, local, other, odwrócenie (kody Glide). */
struct g2_comb {
    int func, factor, local, other, invert;
};

/* Stan Glide, który zapisuje grGlideGetState. */
struct g2_state {
    struct g2_comb cc, ac;
    DWORD konst;                /* grConstantColorValue, w formacie koloru gry */
    DWORD delta0_argb;          /* grConstantColorValue4 */
    BYTE delta0, alpha_itrgb;
    BYTE bsrc, bdst;            /* mieszanie RGB (alfa celu nie istnieje przy 565) */
    BYTE atest, aref;
    BYTE zmode, zfunc, zmask;
    BYTE cull, dither, rgbmask, amask, origin;
    BYTE chroma;
    BYTE stwhint;
    WORD fogmode;
    short zbias;
    DWORD chromaval, fogcolor;
    short cx0, cy0, cx1, cy1;   /* okno obcinania */
    BYTE fog[GR_FOG_TABLE_SIZE];
};

/* Stan jednej jednostki tekstur (TMU). */
struct g2_tmu {
    DWORD addr;                 /* adres początku tekstury w pamięci TMU */
    BYTE lsmall, llarge, aspect, fmt, evenodd;
    BYTE valid;                 /* było grTexSource */
    BYTE minf, magf, cs, ct, mip, lodblend;
    BYTE ncc;                   /* wybrana tablica NCC */
    BYTE rf, rfac, af, afac, rinv, ainv;    /* grTexCombine */
    BYTE iter;                  /* kombiner używa tekstury: gra podaje współrzędne */
    float bias;
};

struct g2_ctx {
    int inited, open;
    int w, h;                   /* rozdzielczość gry */
    int nbuf, has_aux;
    int front, back;            /* indeksy cb[] */
    int spare;                  /* trzeci bufor dołożony grze, która chciała dwóch (opcja bufs) */
    int carry;                  /* 1 + bufor, którego obraz back ma dostać przed użyciem; 0: nic (cb.c) */
    int target;                 /* bufor, do którego rysujemy: indeks cb[] */
    int target_front;           /* grRenderBuffer(FRONT) */
    GrColorFormat_t cfmt;
    struct g2_surf cb[G2_BUFS], z, tm[G2_TMUS];
    struct g2_surf stage, xc;   /* na żądanie: bufor pośredni tekstur, kopie 8888 */
    struct g2_state s;
    struct g2_tmu t[G2_TMUS + 1];   /* ostatni pusty: stopień układu bez tekstury */
    int zrep;                   /* zapis bufora głębi: 1 odwrócony kod W, 0 zwykły Z (g2_wbuf) */
    int zclean;                 /* w buforze głębi jest tylko wynik pełnego czyszczenia wartością zraw */
    WORD zraw;
    int dirty;                  /* stan do przeliczenia przed następnym trójkątem */
    float gamma;                /* 0: rampa Windows nietknięta */
    DWORD frame, tris, tris_in;
    DWORD t0;                   /* GetTickCount pierwszej klatki */
    GrErrorCallbackFnc_t errcb;
};
extern struct g2_ctx g2;

/* Opcje z GLIDE.INI, sekcja [glide]. */
struct g2_cfg {
    int log;
    int dither;                 /* 1: rozpraszanie według grDitherMode, 0 (domyślnie): bez */
    int vsync;                  /* 1 (domyślnie): według grBufferSwap, 0: nigdy nie czeka */
    int gamma;                  /* początkowa gamma razy 100; sterownik Voodoo 3 ma 1,3 */
    int shot;                   /* N > 0: co N-ta klatka do C:\\TRIDTEST\\GLSHOT.IMG (najwyżej 12) */
    int trace;                  /* N > 0: klatka N do GLTRACE.BIN (trace.c) */
    int replay, rmode;          /* N > 0: zapisana lista N razy przy pierwszej zamianie (replay.c) */
    int stop;                   /* N > 0: pomiar klatek 100..N, wynik do logu i koniec gry */
    int from;                   /* pierwsza klatka pomiaru (stop), domyślnie 100 */
    int listmax;                /* największy krok listy w KB (cb.c, step_room), domyślnie 16 */
    int bufs;                   /* 3 (domyślnie): trzeci bufor koloru także wtedy, gdy gra chce dwóch */
    int scale;                  /* 1: małe tryby zawsze rozciągane do 640x480 (domyślnie: tryb .drv) */
    int tmus;                   /* zgłaszana liczba TMU: 2 (domyślnie) albo 1 */
};
extern struct g2_cfg g2_cfg;

/* chipglue.c */
void g2_log_open(void);
void g2_log_close(void);
void g2_once(int id, const char *fmt, ...);     /* log, najwyżej raz na id (0-63) */

/* hang.c */
void g2_hang(void);                             /* lista stoi: zapis do pliku i reset silnika */
void g2_watch(int on);                          /* wątek, który to zauważa, gdy gra sama stoi */
/* replay.c */
void g2_replay(int count, int mode);            /* diagnostyka: odtwarzanie zapisanej listy */

/* Zapis klatki trace=N (trace.c); rekordy tylko przy g2_tracing. */
extern int g2_tracing;
void g2_trace_frame(void);
void g2_trace_end(void);
void g2_trace_state(void);
void g2_trace_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c);
void g2_trace_clear(int x0, int y0, int x1, int y1, int color, DWORD c565, int depth, DWORD zval);
void g2_trace_tex(int t, DWORD off, const void *src, DWORD n);
void g2_trace_pal(int t, int which, const DWORD *c);
void g2_trace_lfb(void);

/* rules.c */
int  g2_visible(int fixed);                     /* 0: gra ma Direct3D albo OpenGL, ukryj Glide */

/* win.c */
int  g2_win_open(HWND hwnd, int w, int h, int nbuf, int naux);
void g2_win_close(void);
void g2_win_show(void);
void g2_win_swap(int interval, int bufs);       /* bufs: ile buforów krąży, 2 albo 3 */
void g2_win_gamma(float gamma);                 /* rampa DAC */
void g2_win_detach(void);                       /* DLL_PROCESS_DETACH bez grSstWinClose */
int  g2_win_extra(struct g2_surf *s, int w, int h, const char *what);
void g2_win_poke(int create);                   /* diagnostyka: DirectDraw w trakcie listy */
int  g2_win_vblank(void);
DWORD g2_win_line(void);

/* cb.c */
void g2_cb_reset(void);                         /* nowe okno: rejestry nieznane */
void g2_cb_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c);
void g2_cb_clear(int x0, int y0, int x1, int y1, int color, DWORD c565, int depth, DWORD zval);
int  g2_cb_copy(DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h);    /* kopia 2D w liście */
void g2_cb_carry(void);                         /* poprzednia klatka gry do tylnego bufora (g2.carry) */
void g2_cb_stretch(const struct g2_surf *d, int dw, int dh, const struct g2_surf *s, int sw, int sh, int smooth);
void g2_sync(void);                             /* wszystko narysowane, procesor może pisać */
void g2_cb_post(void);                          /* zaległe drugie przejście (cb.c) */
WORD g2_depth_code(FxU16 v);                    /* wartość głębi Glide -> nasz bufor i z powrotem */

/* guutil.c: mgła i kody bufora W (z RetroGPU) */
DWORD g2_fog_vertex(const GrVertex *v, int source);     /* 0 bez mgły .. 255 sam kolor mgły */
void g2_fog_knots(void);                        /* granice odcinków dla tablicy g2.s.fog */
int  g2_fog_seg(float oow);                     /* odcinek, w którym mgła jest liniowa względem 1/w */
float g2_fog_knot(int seg);                     /* 1/w na granicy odcinków seg i seg + 1 */
float g2_oow_bias(float oow, int bias);   /* 1/w po przesunięciu kodu bufora W */

/* api.c */
void g2_state_defaults(void);
DWORD g2_argb(GrColor_t c);                     /* kolor w formacie gry -> ARGB */
GrColor_t g2_from_argb(DWORD argb);
static inline WORD g2_565(DWORD c)
{
    return (WORD)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
}
static inline int g2_wbuf(void)
{
    if (g2.s.zmode == GR_DEPTHBUFFER_DISABLE)   /* np. czyszczenie przed wyborem trybu: jak ostatnio */
        return g2.zrep;
    return g2.s.zmode == GR_DEPTHBUFFER_WBUFFER || g2.s.zmode == GR_DEPTHBUFFER_WBUFFER_COMPARE_TO_BIAS;
}
static inline DWORD g2_fbits(float f)
{
    union { float f; DWORD d; } u;
    u.f = f;
    return u.d;
}
#define G2_DIRTY() (g2.dirty = 1)

#endif
