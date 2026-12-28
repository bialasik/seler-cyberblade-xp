/* Wcześniejszy start układu przy Direct3D ([new] kick=, domyślnie włączone, docs/46 etap 1). Oryginał zamyka listę poleceń dopiero przy Flipie,
 * Blt, Lock albo po zapełnieniu bufora, więc układ stoi, gdy procesor buduje klatkę, a pierwsza synchronizacja czeka na całą
 * jego pracę. Tutaj jest reguła, kiedy zamknąć i uruchomić listę w trakcie klatki; robią to funkcje oryginału.
 *
 * Bramka: starty w trakcie klatki pomagają tylko grze, która w trakcie klatki czeka na układ. Innej (GTA III) szkodzą, bo Flip z
 * maxq=1 czeka wtedy na zaczętą listę. Dlatego opcja śpi, dopóki w połowie klatek okna nie zdarzy się prawdziwe czekanie, a
 * zasypia, gdy gra przestaje synchronizować się z układem. Bez Windows, żeby dało się ją sprawdzić na Macu (tests/kicktest.c).
 *
 * kick_trim ([new] maxq=, docs/44 p. 3 i docs/46 p. 3h): układ ma mieć naraz najwyżej maxq klatek razem z tą, którą rysuje. Klatka to nie
 * lista: długą klatkę oryginał dzieli, gdy w buforze zostaje mniej niż 512 KB, a przy kick dzielimy ją sami. Dlatego po końcu klatki
 * ruszają starsze listy, aż ruszy pierwsza lista najstarszej dozwolonej klatki. Liczenie list kazało procesorowi czekać, aż układ
 * narysuje prawie całą klatkę, którą dopiero co dostał (GTA III w mieście: 13,8 zamiast 20,7 fps).
 *
 * kick_present (docs/46 etap 5): koniec klatki w grze, która pokazuje ją przez Blt na ekran. Oryginał zamyka listę przed
 * taką kopią, więc sama kopia trafia na początek listy następnej klatki i obraz czeka, aż gra ją zbuduje, a w pierścieniu mieszczą
 * się jeszcze trzy klatki. Dlatego kolejkę skracamy jak po Flipie, a lista z kopią i początkiem
 * następnej klatki rusza, gdy tylko układ jest wolny, także przy śpiącej bramce. Osobna lista dla kopii byłaby gorsza: oryginał rusza
 * gotową listę po samym transferze poprzedniej, a potem czeka procesorem, aż układ dorysuje resztę (do 1,5 ms w BLTLAG). */
#ifndef KICK_H
#define KICK_H

#include <stdint.h>

/* Pierścień list: bufor, do którego pisze oryginał, pierwszy nieuruchomiony, początek bieżącego, miejsce zapisu i koniec. */
typedef struct KICKRING {
    uint32_t cur, first, begin, at, end;
} KICKRING;

typedef struct KICK {
    uint32_t on;
    uint32_t min;                   /* tyle bajtów musi być w liście: sam stan nie jest wart startu */
    uint32_t gap, poll;             /* cykle od startu do następnego i od zastania układu przy pracy do następnego pytania */
    uint32_t t, wait;               /* nie pytać układu, dopóki od t nie minie wait */
    uint32_t started, busy;         /* do pomiarów: starty i pytania, na które układ był zajęty */
    uint32_t worth;                 /* tyle cykli musi trwać synchronizacja, żeby obudzić opcję */
    uint32_t awake, frames, syncs;  /* bramka: stan, klatki okna i ile z nich miało synchronizację */
    uint32_t drawn, sync;           /* od ostatniej synchronizacji coś narysowano; ta klatka już ją miała */
    uint32_t show;                  /* w bieżącej liście czeka kopia klatki na ekran */
    uint32_t from;                  /* lista, od której zaczyna się bieżąca klatka; 0: nie wiadomo */
    uint32_t parts[4];              /* na ile list podzielone były ostatnie klatki, od najnowszej */
} KICK;

typedef struct KICKOPS {
    int (*allowed)(void);           /* stan z pamięci: listy włączone, nikt nie trzyma powierzchni itd. */
    int (*ready)(void);             /* rejestry: układ i transfer bezczynne, zmiana obrazu przyjęta */
    void (*ring)(KICKRING *r);
    void (*close)(void);            /* zamyka bieżącą listę */
    void (*start)(void);            /* uruchamia pierwszą zamkniętą; czeka na bezczynny układ */
    uint32_t (*lists)(uint32_t from);   /* ile list jest od from do bieżącej, bez niej; ~0u: pierścień inny niż oczekiwany */
} KICKOPS;

#define KICK_WINDOW 8u              /* klatek w oknie bramki; budzi i utrzymuje połowa */

enum { KICK_DRAW, KICK_2D };

void kick_reset(KICK *k, uint32_t on, uint32_t min, uint32_t gap, uint32_t poll, uint32_t worth);

/* Po wywołaniu oryginału, przed kick_try: KICK_DRAW po DrawPrimitives2 i Clear, KICK_2D po Lock i Blt. had: przed wywołaniem w
 * pierścieniu coś było. Pusty pierścień po wywołaniu znaczy, że oryginał zaczekał na układ. */
void kick_note(KICK *k, const KICKRING *r, int kind, int had, uint32_t cycles);
void kick_frame(KICK *k);           /* koniec klatki: Flip albo Blt na ekran */

static inline int kick_empty(const KICKRING *r)
{
    return r->first == r->cur && r->at == r->begin;
}

/* closed: 1, gdy uruchomić także listę zamkniętą wcześniej (po Flipie i Blt; w DrawPrimitives2 oryginał robi to sam); to działa
 * też przy śpiącej bramce, bo gotowa lista i tak czeka tylko na wolny układ.
 * now: młodsze słowo licznika cykli. Zwraca bajty uruchomionej listy, 1 dla zamkniętej wcześniej albo 0. */
uint32_t kick_try(KICK *k, const KICKOPS *ops, int closed, uint32_t now);

/* Po każdym udanym pokazaniu klatki, gdy jej lista jest już zamknięta: liczy listy klatki. */
void kick_end(KICK *k, const KICKOPS *ops);

/* Zanim klatka zostanie pokazana: 1, gdy układ nie zaczął jeszcze żadnej jej listy. Jeśli przy tym pracuje, to rysuje poprzednią, czyli
 * procesor go wyprzedza o całą klatkę i hamuje układ. Działa przy każdym maxq i niezależnie od tego, w którym wywołaniu procesor czeka.
 * 0 także wtedy, gdy nie wiadomo, od której listy zaczyna się klatka; gdy ma ona tyle list, ile pierścień, albo więcej, wynik bywa zły. */
int kick_behind(const KICK *k, const KICKOPS *ops);

/* Po kick_end. maxq: ile klatek naraz może mieć układ razem z tą, którą rysuje; 0: jak oryginał. */
void kick_trim(KICK *k, const KICKOPS *ops, uint32_t maxq);

/* Po udanym Blt klatki na ekran: kick_end i kick_trim, a lista z kopią ma ruszyć przy pierwszej okazji. */
void kick_present(KICK *k, const KICKOPS *ops, uint32_t maxq);

#endif
