/* Dogrywanie tekstur (TEXBLT w strumieniu DrawPrimitives2) bez zamykania listy (opcja texup, docs/45 p. 4).
 *
 * Oryginał przed każdą kopią z pamięci systemowej zamyka bieżącą listę, czeka na poprzednią, uruchamia bieżącą, czeka i na
 * nią, a potem kopiuje procesorem. Tu kopiujemy sami i wyjmujemy polecenie ze strumienia, gdy pamięci celu nie używa żadna
 * lista, która jeszcze czeka. Sama logika, bez Windows i bez układu: hal/tests/texuptest.c sprawdza ją na Macu. */
#ifndef TEXUP_H
#define TEXUP_H

#include <stdint.h>
#include "dp2.h"

#define TU_LEVELS 12u
#define TU_PAGES  32768u            /* po 1 KB; dalsze adresy trafiają na te same pola (co najwyżej niepotrzebne czekanie) */
#ifndef TU_SEEN                     /* test zmniejsza, żeby wypychanie wpisów i nadmiar zakresów zdarzały się często */
#define TU_LOG    4096u             /* użycia tekstur jeszcze nierozliczone; potęga dwójki */
#define TU_SEEN   1024u             /* wpisy o teksturach; potęga dwójki */
#define TU_RANGES 4u                /* kawałki pamięci jednej tekstury */
#define TU_GAP    1024u             /* przerwa między poziomami, która nie zaczyna nowego kawałka */
#define TU_PALS   64u               /* najwięcej SETPALETTE w strumieniu; po nich wszystkie kopie zostają oryginałowi */
#endif
#define TU_PATCH  64u               /* najwięcej kopii wyjętych z jednego strumienia */

typedef struct TUSURF {
    int video;                      /* pamięć karty albo AGP */
    int plain;                      /* zwykła tekstura 8, 16 albo 32 bity: bez DXT, mapy sześciennej i DuDv */
    uint32_t bpp, levels;
    uint32_t w[TU_LEVELS], h[TU_LEVELS], pitch[TU_LEVELS];
    uint8_t *bits[TU_LEVELS];
} TUSURF;

typedef struct TUOPS {
    uintptr_t (*entry)(void *u, uint32_t handle);           /* wpis tekstury albo 0 */
    uint32_t (*bound)(void *u, uint32_t stage);             /* uchwyt ustawionej teraz na stopniu 0..2 albo 0 */
    int (*describe)(void *u, uintptr_t entry, TUSURF *s);   /* 0: nie da się */
    int (*idle)(void *u);                                   /* układ skończył uruchomioną listę */
    int (*wait)(void *u);                                   /* czeka na to; 0: koniec czasu */
    void (*copy)(void *u, uint8_t *d, uint32_t dp, const uint8_t *s, uint32_t sp, uint32_t bytes, uint32_t rows);
    void (*link)(void *u, uintptr_t dst, uintptr_t src);    /* paleta celu taka jak źródła, jak w oryginale */
    void (*touch)(void *u, uintptr_t dst);                  /* TEXBLT zmieni treść tej tekstury; może być NULL */
    /* Kawałek poziomu level tekstury dst dostanie w tym strumieniu treść s z tekstury src, bez względu na to, kto ją skopiuje.
     * src 0: zmieni się cała tekstura, nie wiadomo jak. whole: cały poziom. Może być NULL. */
    void (*wrote)(void *u, uintptr_t dst, uintptr_t src, uint32_t level, const uint8_t *s, uint32_t sp, uint32_t bytes,
                  uint32_t rows, int whole);
} TUOPS;

/* Liczniki: kopie nasze, w tym po czekaniu na uruchomioną listę i w trakcie rysowania; oddane oryginałowi, bo cel jest w
 * bieżącej albo czekającej liście, rodzaj tekstury, za dużo kopii naraz, paleta z tego samego strumienia, koniec czasu. */
enum { TU_COPIED, TU_WAITED, TU_DIRECT, TU_BUSY, TU_FORMAT, TU_MANY, TU_PALETTE, TU_TIMEOUT, TU_NCOUNT };

/* Ostatnie użycie tekstury i jej pamięć. Zostaje po zniszczeniu tekstury: jej miejsce może wtedy dostać następna. */
typedef struct TUREC {
    uintptr_t id;
    uint32_t gen, list, nr;
    uintptr_t lo[TU_RANGES], hi[TU_RANGES];
} TUREC;

/* W trakcie rysowania każde użycie tekstury to jeden zapis uchwytu do dziennika. Dziennik rozlicza się na wpisy (seen) dopiero
 * przed kopią i przed zmianą tekstur, i tylko dla list, które jeszcze mogą trwać. */
typedef struct TEXUP {
    uint32_t mode;                  /* 1: kopia tylko przy bezczynnym układzie, 2: także w trakcie rysowania */
    uint32_t active;                /* 0: w tym kontekście nie było jeszcze TEXBLT, więc tekstur nie śledzimy */
    uint32_t list;                  /* numer listy, do której teraz pisze oryginał */
    uint32_t running;               /* ostatnia uruchomiona; wcześniejsze na pewno skończone */
    uint32_t floor;                 /* do tej listy włącznie każda strona może być używana */
    uint32_t drawn;                 /* ostatnia lista z trójkątem */
    uint32_t bound, bgen;           /* lista i gen, dla których zapisane są tekstury ustawione wcześniej */
    uint32_t gen;                   /* zmienia się, gdy powstaje powierzchnia */
    uint32_t target[2];             /* cel i bufor Z z ostatniego SETRENDERTARGET, 0: takie jak na początku */
    uint32_t mixed[16];             /* listy z operacją 2D za trójkątem, pod numerem mod 16 */
    uint32_t head, done;            /* dziennik: ile zapisano i ile rozliczono od tu_reset */
    uint32_t first[16];             /* head na początku listy, pod numerem mod 16 */
    uint32_t log[TU_LOG];
    TUREC seen[TU_SEEN];
    uint32_t page[TU_PAGES];        /* ostatnia lista, która używa strony; tylko z wpisów wypchniętych z seen */
    uint32_t npatch;
    struct { uint8_t *p; uint32_t src; } patch[TU_PATCH];
    uint32_t n[TU_NCOUNT], bytes;   /* liczniki od tu_reset */
} TEXUP;

void tu_reset(TEXUP *t, uint32_t mode);
/* Przed tu_stream, tu_settle i tu_2d: oryginał pisze teraz do listy o numerze list. lost: od poprzedniego strumienia do list
 * mogło trafić coś, czego nie widzieliśmy. */
void tu_lists(TEXUP *t, uint32_t list, int lost);
/* Strumień przed oddaniem go oryginałowi. Wcześniej tu_lists i t->running. Skopiowane polecenia dostają źródło 0
 * (oryginał je pomija). w: wynik dp2_walk dla tego strumienia, może zostać nadpisany. Zwraca liczbę TEXBLT w strumieniu albo -1, gdy strumienia nie da się przejść. */
int tu_stream(TEXUP *t, const TUOPS *ops, void *u, uint8_t *cmd, uint32_t len, uint32_t stride, DP2WALK *w);
/* Po powrocie z oryginału: przywraca polecenia; list: numer listy bieżącej teraz. */
void tu_done(TEXUP *t, uint32_t list);
/* Zanim zmieni się tablica tekstur (potem gen++): uchwyty z dziennika trzeba rozliczyć na starych wpisach. */
void tu_settle(TEXUP *t, const TUOPS *ops, void *u);
/* Do bieżącej listy trafi operacja 2D spoza strumienia (Clear). */
void tu_2d(TEXUP *t);
/* Wołane z zewnątrz strumienia (texblt.c, inne Blt), zawsze po tu_lists. */
void tu_start(TEXUP *t);                                    /* zaczyna śledzić tekstury; bieżąca lista może używać wszystkiego */
uint32_t tu_last(const TEXUP *t, const uint8_t *p, uint32_t size);  /* ostatnia lista, która używa tej pamięci (po tu_settle) */
int tu_ready(const TEXUP *t, uint32_t used);                /* wolno pisać procesorem, choć układ rysuje; used z tu_last */
void tu_moved(TEXUP *t, uintptr_t entry);                   /* wpis ma od teraz inny adres (po tu_settle) */
void tu_range(TEXUP *t, const uint8_t *p, uint32_t size, uint32_t list);    /* lista list używa tej pamięci poza trójkątami */
/* Pamięć n poziomów jako najwyżej TU_RANGES zakresów (osobno tylko dla testu). */
uint32_t tu_ranges(const TUSURF *s, uint32_t n, uintptr_t *lo, uintptr_t *hi);

#endif
