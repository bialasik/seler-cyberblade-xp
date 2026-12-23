/* texfmt.h: geometria tekstur Voodoo i rachunek pamięci TMU
 * Z RetroGPU (MIT, LICENSE.RetroGPU): glide/src/tex/texfmt.h. */
#ifndef G2_TEXFMT_H
#define G2_TEXFMT_H
#include "g2.h"

/* Logical dimensions of a level (what the game's data holds). */
void     tex_dims(GrLOD_t lod, GrAspectRatio_t aspect, int *w, int *h);
/* Storage dimensions in Voodoo memory (short side at least 2 texels). */
void     tex_store_dims(GrLOD_t lod, GrAspectRatio_t aspect, int *w, int *h);
int      tex_bpp(GrTextureFormat_t fmt);                 /* bytes per texel */
int      tex_valid_format(GrTextureFormat_t fmt);
/* Bytes of the game's source data for one level. */
DWORD tex_level_data_bytes(GrLOD_t lod, GrAspectRatio_t aspect, GrTextureFormat_t fmt);
/* Voodoo memory for levels large..small restricted by evenOdd (1 even
 * LOD indices, 2 odd, 3 both), rounded to 8 bytes. */
DWORD tex_mem_required(GrLOD_t small, GrLOD_t large, GrAspectRatio_t aspect,
                          GrTextureFormat_t fmt, FxU32 evenOdd);
/* Offset of level 'lod' from the chain start (levels stored large first). */
DWORD tex_level_offset(GrLOD_t lod, GrLOD_t large, GrAspectRatio_t aspect,
                          GrTextureFormat_t fmt, FxU32 evenOdd);
int      tex_level_in(GrLOD_t lod, FxU32 evenOdd);
int      tex_maxdim(GrLOD_t lod);                         /* 256 >> lod */

#endif
