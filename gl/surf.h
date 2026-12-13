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

#endif
