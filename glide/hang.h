/* glide2x.dll: zapis zawieszonej listy (hang.c) i jej odtwarzanie (replay.c). */
#ifndef HANG_H
#define HANG_H
#include "../hal/tridicd.h"

#define DUMP_BYTES 0x10000u             /* z każdego odcinka listy */

struct g2_dump { DWORD magic, frame, tris, base, p, seg_n, seg_agp[TRIDICD_LISTS], surf[8], reg[64]; };
extern struct g2_hs {
    int hangs;                          /* zawieszenia od otwarcia okna albo od początku próby */
    int replaying, k;                   /* próba w toku i numer powtórzenia */
} g2_hs;
int g2_crtc(int idx, int a, int v);
#endif
