/*
 * tridgl.dll, etap G4: trójkąty rysowane przez układ (hwtri.c).
 */
#ifndef HWTRI_H
#define HWTRI_H

#include "main/mtypes.h"

struct hwtri;

struct hwtri *hwtri_create(GLcontext *ctx);         /* po utworzeniu modułów Mesy */
void hwtri_destroy(struct hwtri *h);
void hwtri_run_pipeline(GLcontext *ctx);             /* RunPipeline tnl z licznikiem swrast */
void hwtri_update(GLcontext *ctx);                   /* po każdej zmianie stanu i buforów */
GLbitfield hwtri_clear(GLcontext *ctx, GLbitfield mask);  /* zwraca to, czego nie wyczyścił */
void hwtri_flush(GLcontext *ctx, int api);           /* lista do układu; api: glFlush programu */
void hwtri_finish(GLcontext *ctx);                   /* lista do układu i czekanie na koniec */

/* swctx.c: stan G4 kontekstu */
struct hwtri *tgl_ctx_hwtri(GLcontext *ctx);

#endif
