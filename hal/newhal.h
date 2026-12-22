/* Tryb new pośrednika (newhal.c): nasze implementacje callbacków silnika, docs/06-new-hal-mode.md. */
#ifndef NEWHAL_H
#define NEWHAL_H

#include <windows.h>

typedef DWORD (WINAPI *CB1)(void *);

/* Nasza implementacja callbacku; orig to funkcja oryginału (do oddania wywołania). */
typedef DWORD (*IMPL)(void *data, CB1 orig);

/* Po oryginalnym DriverInit, przed opakowaniem callbacków. g: G jako adres płaski.
 * 0: tryb new aktywny; < 0: niedostępny (inna wersja oryginału, brak MMIO), pracuj jak measure. */
int new_init(HMODULE original, BYTE *g);

/* Przed każdym DriverInit oryginału. Przy pierwszym podpina zachowanie przydziału AGP list
 * (IOCTL 0x8002), przy kolejnych zamyka listy ICD i gasi bit 18 G+0x56, żeby oryginał
 * ustawił swój pierścień od nowa (docs/07, G4: „Bufory list”). */
void new_pre_init(HMODULE original);

/* Nasza implementacja dla callbacku TRIDEV_ID albo NULL (oryginał). */
IMPL new_impl_for(DWORD id);

/* Przed callbackiem oryginału bez naszej implementacji: czeka na koniec naszej operacji
 * na układzie (docs/06, „Jeden właściciel silnika”). Poza trybem new nic nie robi. */
void new_before_orig(void);

/* Na wejściu każdego callbacku (oryginału i naszego): jeśli układ ma niedokończone listy
 * ICD OpenGL, czeka na ich koniec (hal/tridicd.h). Poza trybem new nic nie robi. */
void new_yield_icd(void);

/* 1: oryginał to analizowana wersja 6.50.6046 (adresy jego danych są znane). */
int new_original_known(HMODULE original);

/* Stan opcji agpwc po ostatnim DriverInit (docs/33, D7): 0 wyłączona, 1 MTRR1 przełączony na WC,
 * 2 MTRR1 już WC, 3 przywrócony UC; -1 TRIDMSR.VXD się nie załadował (val = błąd), -2 odczyt
 * nieudany, -3 inny układ MTRR1 (val = base lo), -4 zapis odrzucony. val: base lo MTRR1. */
long new_agpwc_state(DWORD *val);
/* Włączone grupy podmian (NEW_*), do pamięci współdzielonej. */
DWORD new_groups(void);

/* Grupy podmian, przełączniki w C:\TRIDTEST\HAL.INI, sekcja [new]. */
#define NEW_BLT    0x01u        /* blt=    Blt */
#define NEW_LOCK   0x02u        /* lock=   Lock, Unlock */
#define NEW_FLIP   0x04u        /* flip=   Flip */
#define NEW_STATUS 0x08u        /* status= GetBltStatus, GetFlipStatus */
#define NEW_QUEUE  0x10u        /* queue=  kolejka zapisów w pamięci karty dla Blt */
#define NEW_E1     0x20u        /* e1=     eksperyment E1: kontekst D3D w oknie bez opróżniania
                                   (docs/06); domyślnie wyłączona */
#define NEW_NOVSYNC 0x40u       /* novsync= każdy Flip bez czekania na odświeżenie (dodaje
                                   DDFLIP_NOVSYNC, także gdy Flip robi oryginał przy D3D);
                                   wymaga flip=1, domyślnie wyłączona */
#define NEW_FORCEVSYNC 0x80u    /* forcevsync= diagnoza: każdy Flip z vsync (zdejmuje
                                   DDFLIP_NOVSYNC); novsync ma pierwszeństwo, domyślnie wyłączona */
#define NEW_SCALE3D 0x100u      /* scale3d= skalowanie Blt bez klucza silnikiem 3D (jeden
                                   teksturowany trójkąt, docs/11); wymaga blt=1, domyślnie
                                   wyłączone; czytane w q_params jak qmax */

#endif
