/* Wcześniejszy start układu przy Direct3D ([new] kick=, domyślnie włączone, docs/46 etap 1). Oryginał zamyka listę poleceń dopiero przy Flipie,
 * Blt, Lock albo po zapełnieniu bufora, więc układ stoi, gdy procesor buduje klatkę, a pierwsza synchronizacja czeka na całą
 * jego pracę. Tutaj jest reguła, kiedy zamknąć i uruchomić listę w trakcie klatki; robią to funkcje oryginału.
 *
 * Bramka: starty w trakcie klatki pomagają tylko grze, która w trakcie klatki czeka na układ. Innej (GTA III) szkodzą, bo Flip z
 * maxq=1 czeka wtedy na zaczętą listę. Dlatego opcja śpi, dopóki w połowie klatek okna nie zdarzy się prawdziwe czekanie, a
 * zasypia, gdy gra przestaje synchronizować się z układem. Bez Windows, żeby dało się ją sprawdzić na Macu (tests/kicktest.c). */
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
} KICK;

typedef struct KICKOPS {
    int (*allowed)(void);           /* stan z pamięci: listy włączone, nikt nie trzyma powierzchni itd. */
    int (*ready)(void);             /* rejestry: układ i transfer bezczynne, zmiana obrazu przyjęta */
    void (*ring)(KICKRING *r);
    void (*close)(void);            /* zamyka bieżącą listę */
    void (*start)(void);            /* uruchamia pierwszą zamkniętą */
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

#endif
