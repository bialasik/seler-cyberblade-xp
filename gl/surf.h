/*
 * tridgl.dll: powierzchnie DirectDraw jako bufory okien (etap G3, docs/07-opengl.md).
 * Dołączać po nagłówkach Mesy.
 */
#ifndef TGL_SURF_H
#define TGL_SURF_H

/* Rodzaje buforów w pamięci karty. */
enum tgl_vrb_kind {
    TGL_VRB_RGB565,         /* kolor 16 bpp, pulpit 5-6-5 */
    TGL_VRB_XRGB8888,       /* kolor 32 bpp bez alfy (bajty B, G, R, X) */
    TGL_VRB_ARGB8888,       /* kolor 32 bpp z alfą */
    TGL_VRB_Z16,            /* Z 16 bitów */
    TGL_VRB_Z24S8,          /* Z 24 bity w bitach 31-8, szablon w bitach 7-0 */
};

/* Rodzaj bufora koloru dla pulpitu (bpp, alfa w formacie pikseli); -1: nieobsługiwany. */
int tgl_vrb_color_kind(int alpha_bits);

/* Nowy renderbuffer Mesy na powierzchni DirectDraw; pamięć dostaje przy AllocStorage
 * (zmiana rozmiaru framebuffera). Gdy w karcie brak miejsca, bierze pamięć systemową
 * (też powierzchnię DirectDraw). NULL: brak DirectDraw albo formatu. */
struct gl_renderbuffer *tgl_vrb_new(GLcontext *ctx, enum tgl_vrb_kind kind);

/* 1: renderbuffer jest nasz (powierzchnia DirectDraw). */
int tgl_vrb_is(const struct gl_renderbuffer *rb);

/* Sprawdza utratę powierzchni (zmiana trybu ekranu, DOS) i odtwarza ją; zawartość wtedy
 * przepada. 0: bufor gotowy do rysowania. */
int tgl_vrb_validate(struct gl_renderbuffer *rb);

/* Kopia bufora koloru do obszaru klienta okna przez Blt na powierzchnię główną z obcinaniem
 * do okna; czeka, aż kopia się skończy (CPU zaraz rysuje w ten bufor). *clipper: obcinacz
 * okna, tworzony przy pierwszym wywołaniu. 1: OK. */
int tgl_vrb_present(struct gl_renderbuffer *rb, HWND hwnd, void **clipper);
void tgl_clipper_free(void *clipper);
/* G4: położenie w pamięci karty dla układu (0: układ nie może tu rysować) i wypełnienie
 * prostokąta przez Blt (COLORFILL dla koloru, DEPTHFILL dla Z; y od góry). */
int tgl_vrb_hw(struct gl_renderbuffer *rb, DWORD *off, DWORD *pitch);
/* Bajty na piksel (tylko dla naszych: tgl_vrb_is). */
int tgl_vrb_cpp(const struct gl_renderbuffer *rb);
/* Z24S8: wartość szablonu wspólna dla całego bufora, -1 gdy nieznana. Wtedy Clear samego Z
 * jest jednym wypełnieniem 32-bitowym (hwtri_clear). Zapis przez procesor gasi ją w surf.c,
 * rysowanie z szablonem w hwtri.c. Nowy bufor ma szablon nieokreślony, więc dowolny (0). */
int *tgl_vrb_stencil(struct gl_renderbuffer *rb);
/* Z24S8 przy zslice (docs/42): Z okna [0, 1] leży w buforze w plastrze n z 2^k równych, licząc od
 * najdalszego. Każda wartość dalej niż plaster (z poprzednich klatek) znaczy "wyczyszczone do 1",
 * więc pełny Clear Z do 1 to zwykle samo przejście do bliższego plastra. k = 0: zwykły bufor.
 * Najbliższa 1/64 plastra zostaje pusta, żeby Z bliskie 0 z zaokrągleniem układu nie weszło
 * w zakres następnej klatki. Funkcje wierszy (swrast) przeliczają Z same. Układ zapisuje
 * część całkowitą Z * 2^24 (PIPETEST z), więc Z okna 1 to dokładnie koniec plastra.
 * exact: piksele nietknięte od Clear mają dokładnie Z = 1, a nie "dalej" (hwtri.c, zmap_settle).
 * lost: tgl_lost_n przy ostatnim prawdziwym czyszczeniu; po utracie list może ono być niewykonane. */
struct tgl_zmap {
    int k, n, exact;
    DWORD lost;
};
#define TGL_ZGAP 64
struct tgl_zmap *tgl_vrb_zmap(struct gl_renderbuffer *rb);
int tgl_vrb_fill(struct gl_renderbuffer *rb, int x, int y, int w, int h, DWORD value);
void tgl_vrb_grid(struct gl_renderbuffer *rb);   /* grid=1: próbki tylnego bufora */
void tgl_grid_dump(void);

/* Licznik utraty powierzchni (zmiana trybu, DOS): rośnie przy każdym odtworzeniu bufora okna;
 * tekstury w karcie sprawdzają wtedy swoje powierzchnie i ładują się od nowa. */
extern DWORD tgl_surf_lost_gen;

/* G4b: poziom tekstury jako powierzchnia DirectDraw w pamięci karty. */
enum { TGL_TF_565, TGL_TF_1555, TGL_TF_4444, TGL_TF_8888, TGL_TF_L8, TGL_TF_A8L8 };
struct tgl_tsurf {
    void *s;                        /* LPDIRECTDRAWSURFACE7 */
    BYTE *mem;                      /* alias do zapisu procesorem */
    LONG pitch;
    DWORD off;                      /* przesunięcie w pamięci karty dla układu; w AGP adres
                                     * fizyczny AGP (fpPhysicalVidMem) */
    DWORD gen;                      /* pokolenie obiektu DirectDraw */
    int agp;                        /* 1: powierzchnia w pamięci AGP (sterta nielokalna) */
};
/* 0: OK, 1: brak pamięci karty, -1: inny błąd */
int  tgl_tsurf_create(struct tgl_tsurf *t, int w, int h, int fmt);
/* Głębia pulpitu w bitach (0: nieznana). */
int tgl_surf_desktop_bpp(void);

/* To samo w pamięci AGP (agptex, docs/09): 1 = brak miejsca w stercie AGP. */
int  tgl_tsurf_create_agp(struct tgl_tsurf *t, int w, int h, int fmt);
void tgl_tsurf_free(struct tgl_tsurf *t);
/* 1: powierzchnia istnieje (obiekt DirectDraw, który ją utworzył, wciąż żyje) */
int  tgl_tsurf_alive(const struct tgl_tsurf *t);
/* 0: bez zmian, 1: była utracona i jest odtworzona (zawartość przepadła), -1: błąd */
int  tgl_tsurf_restore(struct tgl_tsurf *t);

#endif
