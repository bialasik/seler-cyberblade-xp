/* Trójkąty, które nie zakrywają żadnego piksela (opcja dropempty, docs/48). Układ i tak je pobiera i przygotowuje, a w 3DMarku i
 * GTA III jest ich 15-40%. Sama logika, bez Windows i bez układu: hal/tests/emptytest.c sprawdza ją na Macu.
 *
 * Trójkąt jest pusty, gdy w poziomie albo w pionie wszystkie trzy wierzchołki leżą
 *   - przed pierwszym pikselem celu albo za ostatnim, albo
 *   - między dwoma sąsiednimi środkami pikseli (środek piksela to liczba całkowita).
 * Układ nie zaokrągla współrzędnych (docs/47), ale zostawiamy margines: wierzchołek bliżej środka piksela niż EMPTY_MARGIN/256
 * liczy się, jakby na nim leżał, a za ekranem zaczyna się dopiero cały piksel dalej niż ostatni. */
#ifndef EMPTY_H
#define EMPTY_H

#include "dp2.h"

#define EMPTY_MARGIN 2u             /* potęga dwójki; 2/256 piksela */
#define EMPTY_MINTRIS 4u            /* w krótszych poleceniach nie szukamy */

typedef struct EMPTYIN {
    uint32_t w, h;                  /* rozmiar celu rysowania w pikselach, 1-2047 */
    int solid;                      /* wypełnianie pełne, bez wygładzania krawędzi: inaczej linie zakrywają inne piksele */
} EMPTYIN;

typedef struct EMPTYOUT {
    uint8_t *cmd;                   /* nowy strumień */
    uint32_t len;
    uint32_t tris, seen;            /* trójkąty usunięte i sprawdzone */
} EMPTYOUT;

/* Przepisuje strumień do buf bez pustych trójkątów z list indeksowanych; reszta poleceń bez zmian. in: po dp2_scan bez DP2_OFF i
 * DP2_UNKNOWN (w: jego przegląd), więc współrzędne są skończone i w zakresie układu. Zwraca DP2_SAME, DP2_CHANGED albo DP2_FULL. */
int empty_drop(const DP2IN *in, const EMPTYIN *e, const DP2WALK *w, uint8_t *buf, uint32_t cap, EMPTYOUT *out);

/* Ile warte jest to dla bramki (DP2GATE): w tych samych jednostkach co dp2_gate_px, ok. 3 ns układu. Usunięty trójkąt oszczędza układowi
 * 0,35-0,55 µs (docs/48). Sprawdzenie kosztuje procesor ok. 0,09 µs, ale bramka i tak działa tylko, gdy hamuje układ, więc liczy się
 * za ułamek: usypia dopiero poniżej ok. 6% pustych. */
static inline uint32_t empty_worth(const EMPTYOUT *o)
{
    return o->tris * 144u > o->seen * 8u ? o->tris * 144u - o->seen * 8u : 0;
}

/* Przesunięcie w nowym strumieniu -> w strumieniu in, z tymi samymi argumentami co empty_drop (dla dwErrorOffset); wewnątrz listy
 * indeksowanej: jej początek. */
uint32_t empty_src_offset(const DP2IN *in, const EMPTYIN *e, const DP2WALK *w, uint8_t *buf, uint32_t cap, uint32_t off);

#endif
