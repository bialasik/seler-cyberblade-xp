/* Poprawki strumienia poleceń DrawPrimitives2: bez zbędnego mieszania (opcja opaque, docs/44, krok 3) i bez trójkątów,
 * na których staje układ (opcja guard, docs/45).
 * Sam parser, bez Windows i bez dostępu do układu: hal/tests/ sprawdza go na Macu. */
#ifndef DP2_H
#define DP2_H

#include <stdint.h>

/* Stan kontekstu przed pierwszym poleceniem strumienia, taki, jaki naprawdę ma oryginał. */
typedef struct DP2STATE {
    int tex;                        /* stopień 0 ma teksturę */
    uint32_t tss_tex, rs_tex;       /* zapamiętane uchwyty: D3DTSS_TEXTUREMAP, D3DRENDERSTATE_TEXTUREHANDLE */
    uint32_t colorop;               /* D3DTSS_COLOROP stopnia 0 (1 = wyłączony) */
    uint32_t mapblend;              /* D3DRENDERSTATE_TEXTUREMAPBLEND */
    uint32_t blend, dither;         /* ALPHABLENDENABLE, DITHERENABLE */
    uint32_t src, dst;              /* SRCBLEND, DESTBLEND */
    uint32_t edge;                  /* EDGEANTIALIAS */
} DP2STATE;

typedef struct DP2IN {
    const uint8_t *cmd;             /* polecenia */
    uint32_t len;                   /* ich długość w bajtach */
    const uint8_t *vtx;             /* wierzchołki przekształcone (XYZRHW); dla dp2_opaque DIFFUSE pod +0x10 */
    uint32_t nvtx, stride;
} DP2IN;

#define DP2_MAXINS 64u              /* najwięcej wstawek w jednym wywołaniu */
#define DP2_INSLEN 20u              /* bajty wstawki: jedno RENDERSTATE z dwoma stanami */

typedef struct DP2OUT {
    uint8_t *cmd;                   /* początek nowego strumienia w buforze */
    uint32_t len;
    uint32_t nins, ins[DP2_MAXINS]; /* wstawki: przesunięcia w nowym strumieniu */
    uint32_t prims;                 /* polecenia rysowania bez mieszania */
    uint32_t tris;                  /* ich trójkąty */
} DP2OUT;

#define DP2_SAME    0               /* nie ma czego zmieniać: wysłać oryginał */
#define DP2_CHANGED 1               /* nowy strumień w out */
#define DP2_UNKNOWN (-1)            /* nieznane albo niespójne polecenie: wysłać oryginał */
#define DP2_FULL    (-2)            /* nie mieści się: wysłać oryginał */

/* Kopiuje strumień do buf, a wokół trójkątów, w których mieszanie nic nie zmienia, wyłącza je
 * razem z ditheringiem. Na końcu stan jest zawsze taki, jak ustawiła gra. */
int dp2_opaque(const DP2IN *in, const DP2STATE *start, uint8_t *buf, uint32_t cap, DP2OUT *out);

/* Przycina do zakresu -2048..2047 trójkąty i odcinki, które z niego wychodzą; reszta strumienia bez zmian. Zwraca DP2_SAME,
 * gdy nie ma czego przycinać (typowo cały koszt to kilka instrukcji na wierzchołek). Wierzchołek: x, y, z, rhw, cols słów
 * koloru, współrzędne tekstur. flat: cieniowanie płaskie na wejściu. out->tris: ile trójkątów i odcinków przycięto. */
int dp2_guard(const DP2IN *in, uint32_t cols, int flat, uint8_t *buf, uint32_t cap, DP2OUT *out);

/* Przesunięcie w nowym strumieniu -> w oryginalnym (dla dwErrorOffset). */
uint32_t dp2_src_offset(const DP2OUT *out, uint32_t off);

#endif
