/*
 * tridgl.dll, etap G4b: tekstury w pamięci karty (hwtex.c).
 */
#ifndef HWTEX_H
#define HWTEX_H

#include "main/mtypes.h"
#include "corners.h"

#define HWTEX_MAXLEV 12

/* Tekstura gotowa dla układu: poziomy od BaseLevel w pamięci karty. */
struct hwtex_info {
    DWORD code;                     /* kod formatu układu (docs/08) */
    int nlev;                       /* poziomy w karcie, od BaseLevel */
    DWORD off[HWTEX_MAXLEV];        /* adresy w pamięci karty */
    DWORD pitch[HWTEX_MAXLEV];
    GLuint w[HWTEX_MAXLEV], h[HWTEX_MAXLEV];
    GLuint lw, lh;                  /* log2 rozmiaru poziomu bazowego */
};

/* Kopia pbuffer -> tekstura, bez konwersji przy odtwarzaniu identycznego obrazu. */
void hwtex_track_pb(struct gl_renderbuffer *rb);
void hwtex_changed(struct gl_renderbuffer *rb);
int hwtex_mirrored(struct gl_renderbuffer *rb, struct gl_texture_object *obj);

/* Funkcje tekstur w dd_function_table (wywołać po _mesa_init_driver_functions). */
void hwtex_init_functions(struct dd_function_table *f);

/* Tekstura obiektu w karcie, aktualna (ładuje zmienione poziomy; keep: tekstura drugiej
 * jednostki, której nie wolno usunąć z karty). 1: gotowa, *info wypełnione. */
int hwtex_validate(GLcontext *ctx, struct gl_texture_object *obj,
                   struct gl_texture_object *keep, struct hwtex_info *info);

/* 1: brzeg wszystkich poziomów, z których układ może próbkować, ma RGB = 0 (sqclip). */
int hwtex_black_edges(struct gl_texture_object *obj);

/* Obrys przezroczystych narożników dla coverage=2 lub NULL. */
const struct corners *hwtex_corners(struct gl_texture_object *obj);

/* Tekstura trafia do listy komend (do sprawdzania, czy układ może ją jeszcze czytać). */
void hwtex_used(struct gl_texture_object *obj);

/* Koniec klatki (SwapBuffers): wiek tekstur dla usuwania z karty. */
void hwtex_frame(void);

/* Statystyka do logu przy zamykaniu kontekstu. */
void hwtex_log_stats(void);

#endif
