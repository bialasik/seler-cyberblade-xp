/*
 * glide3.h: typy i stałe interfejsu Glide 3.x, których nie ma w Glide 2.x albo mają inne wartości.
 * Reszta jak w glide2.h. Wartości według podręcznika Glide 3.0 i nagłówka sterownika tdfx w Mesie 7.8.2
 * (tdfx_glide.h, licencja MIT). Przedrostek G3_ zamiast GR_, bo oba nagłówki idą do tych samych plików.
 */
#ifndef GLIDE3_H
#define GLIDE3_H
#include "glide2.h"

typedef FxU32 GrContext_t;

/* Poziomy i proporcje jako logarytmy: 256 to 8, 1 to 0; 8x1 to 3, 1x1 to 0, 1x8 to -3. */
typedef struct {
    GrLOD_t           smallLodLog2, largeLodLog2;
    GrAspectRatio_t   aspectRatioLog2;
    GrTextureFormat_t format;
    void             *data;
} G3TexInfo;

typedef struct {
    GrScreenResolution_t resolution;
    GrScreenRefresh_t    refresh;
    int                  numColorBuffers, numAuxBuffers;
} G3Resolution;
#define G3_QUERY_ANY 0xFFFFFFFFu

enum { G3_WINDOW_COORDS, G3_CLIP_COORDS };

/* grVertexLayout */
enum {
    G3_PARAM_XY = 0x01, G3_PARAM_Z, G3_PARAM_W, G3_PARAM_Q, G3_PARAM_FOG_EXT,
    G3_PARAM_A = 0x10, G3_PARAM_RGB = 0x20, G3_PARAM_PARGB = 0x30,
    G3_PARAM_ST0 = 0x40, G3_PARAM_ST1, G3_PARAM_Q0 = 0x50, G3_PARAM_Q1
};

/* grDrawVertexArray */
enum {
    G3_POINTS, G3_LINE_STRIP, G3_LINES, G3_POLYGON, G3_TRIANGLE_STRIP, G3_TRIANGLE_FAN, G3_TRIANGLES,
    G3_TRIANGLE_STRIP_CONTINUE, G3_TRIANGLE_FAN_CONTINUE
};

/* grFogMode: numery inne niż w 2.x */
enum { G3_FOG_DISABLE, G3_FOG_WITH_TABLE_ON_FOGCOORD, G3_FOG_WITH_TABLE_ON_Q, G3_FOG_WITH_ITERATED_Z,
       G3_FOG_WITH_ITERATED_ALPHA };

/* grGet i grReset */
enum {
    G3_BITS_DEPTH = 0x01, G3_BITS_RGBA, G3_FIFO_FULLNESS, G3_FOG_TABLE_ENTRIES, G3_GAMMA_TABLE_ENTRIES,
    G3_GLIDE_STATE_SIZE, G3_GLIDE_VERTEXLAYOUT_SIZE, G3_IS_BUSY, G3_LFB_PIXEL_PIPE, G3_MAX_TEXTURE_SIZE,
    G3_MAX_TEXTURE_ASPECT_RATIO, G3_MEMORY_FB, G3_MEMORY_TMU, G3_MEMORY_UMA, G3_NUM_BOARDS,
    G3_NON_POWER_OF_TWO_TEXTURES, G3_NUM_FB, G3_NUM_SWAP_HISTORY_BUFFER, G3_NUM_TMU, G3_PENDING_BUFFERSWAPS,
    G3_REVISION_FB, G3_REVISION_TMU, G3_STATS_LINES, G3_STATS_PIXELS_AFUNC_FAIL, G3_STATS_PIXELS_CHROMA_FAIL,
    G3_STATS_PIXELS_DEPTHFUNC_FAIL, G3_STATS_PIXELS_IN, G3_STATS_PIXELS_OUT, G3_STATS_PIXELS, G3_STATS_POINTS,
    G3_STATS_TRIANGLES_IN, G3_STATS_TRIANGLES_OUT, G3_STATS_TRIANGLES, G3_SWAP_HISTORY, G3_SUPPORTS_PASSTHRU,
    G3_TEXTURE_ALIGN, G3_VIDEO_POSITION, G3_VIEWPORT, G3_WDEPTH_MIN_MAX, G3_ZDEPTH_MIN_MAX, G3_VERTEX_PARAMETER,
    G3_BITS_GAMMA
};

/* grGetString */
enum { G3_EXTENSION = 0xA0, G3_HARDWARE, G3_RENDERER, G3_VENDOR, G3_VERSION };

/* grEnable */
enum { G3_AA_ORDERED = 1, G3_ALLOW_MIPMAP_DITHER, G3_PASSTHRU, G3_SHAMELESS_PLUG, G3_VIDEO_SMOOTHING };

#endif
