/* Własna pętla trójkątów listy indeksowanej (docs/46, p. 3i: próba, nie weszła do sterownika): z wierzchołków XYZRHW i indeksów robi słowa listy
 * komend. Format słów i gniazda wierzchołków: docs/08. Bez Windows i bez dostępu do układu: tools/tecra/tests/tritest.c sprawdza ją
 * na Macu, a tribench.c mierzy na Tecrze obok oryginału.
 *
 * Kolejność trójkątów, odrzucanie tylnych ścianek i wybór nowych wierzchołków są takie jak w oryginale, więc lista wychodzi
 * ta sama słowo w słowo i obraz nie może się zmienić. */
#ifndef TRI_H
#define TRI_H

#include <stdint.h>

#define TRI_Z     0x8000u           /* bity formatu 0x2818: słowa wierzchołka po x i y */
#define TRI_RHW   0x4000u
#define TRI_DIFF  0x2000u
#define TRI_SPEC  0x1000u
#define TRI_UV0   0x0C00u
#define TRI_UV1   0x0300u
#define TRI_WORDS 10u               /* najdłuższy wierzchołek */
#define TRI_MAX   (1u + 3u * TRI_WORDS)     /* najdłuższy trójkąt w słowach listy */

#define TRI_NONE (-1)               /* składowej nie ma w wierzchołku: układ dostaje stałą */

typedef struct TRIFMT {
    uint32_t fmt, cmd;              /* słowa 0x2818 i 0x281C z kontekstu */
    int32_t rhw, diff, spec, uv0, uv1;      /* przesunięcia w bajtach albo TRI_NONE; x, y, z zawsze pod 0, 4, 8 */
} TRIFMT;

typedef struct TRI {
    const uint8_t *vtx;             /* wierzchołek o indeksie 0 */
    uint32_t stride;
    uint32_t cull;                  /* D3DCULL: 1 bez, 2 zgodne z zegarem, 3 przeciwne */
    float eps;                      /* o tyle pole (podwojone) musi przekroczyć zero */
    /* Wypełnia tri_setup: */
    uint32_t cmd;                   /* gotowe słowo komendy bez bitów gniazd */
    uint32_t words;                 /* słów na wierzchołek */
    uint32_t straight;              /* wierzchołek listy to pierwsze words słów wierzchołka gry */
    struct { int32_t off; uint32_t and, or; } w[TRI_WORDS];
} TRI;

/* 0: formatu nie obsługujemy (zostaje oryginał). */
int tri_setup(TRI *t, const TRIFMT *f);

/* n trójkątów po trzy indeksy; zwraca koniec zapisanych słów. Miejsce: n * TRI_MAX słów. Słowa formatu nie pisze. */
uint32_t *tri_list(uint32_t *out, const TRI *t, const uint16_t *idx, uint32_t n);

#endif
