/* Które tekstury są w całości nieprzezroczyste (opcja texopaque, docs/46 etap 4).
 *
 * Alfę sprawdzamy w pamięci systemowej, przy wgrywaniu tekstury, bo odczyt pamięci karty jest wolny. Wynik zostaje pod adresem
 * poziomu tekstury w pamięci karty. Każdy inny zapis pod ten adres (Lock, Blt innego rodzaju, zniszczenie powierzchni) musi
 * zawołać ta_lose albo ta_free. Brak wpisu znaczy „nie wiadomo”, czyli rysowanie z mieszaniem, jak chce gra.
 * Sama logika, bez Windows i bez układu: hal/tests/texuptest.c sprawdza ją na Macu. */
#ifndef TEXALPHA_H
#define TEXALPHA_H

#include <stdint.h>

#ifndef TA_SETS                     /* test zmniejsza, żeby wpisy się wypychały */
#define TA_SETS 1024u               /* potęga dwójki */
#define TA_WAYS 4u
#endif
#define TA_ONCE 8u                  /* tekstury wgrywanej częściej, o którą nikt nie pytał (światła Half-Life), nie sprawdzamy */

typedef struct TAREC {
    uintptr_t at;                   /* adres poziomu; 0: wolny wpis */
    uint32_t stream;                /* strumień, przy którym go wgrano */
    uint8_t full, asked, puts;      /* cały nieprzezroczysty; pytano o niego przy rysowaniu; ile razy go wgrano */
} TAREC;

/* Wgrania nieprzezroczyste, z przezroczystymi tekselami, niesprawdzone; utracone wyniki; przeczytane bajty. */
enum { TA_FULL, TA_ALPHA, TA_SKIPPED, TA_LOST, TA_BYTES, TA_NCOUNT };

typedef struct TEXALPHA {
    TAREC rec[TA_SETS][TA_WAYS];
    int32_t credit;                 /* tyle bajtów wolno jeszcze przeczytać; uzupełnia wołający */
    uint32_t n[TA_NCOUNT];
} TEXALPHA;

void ta_reset(TEXALPHA *t);
/* Zawartość pod adresem zmieni się albo już się zmieniła, nie wiadomo jak. */
void ta_lose(TEXALPHA *t, uintptr_t at);
/* Powierzchnia znika. */
void ta_free(TEXALPHA *t, uintptr_t at);
/* Poziom dostał treść z src. mask: bity alfy w 32 bitach (dwa teksele przy 16 bitach na teksel); 0: format, którego nie
 * sprawdzamy. whole: cały poziom, inaczej kawałek. stream: numer bieżącego strumienia poleceń. */
void ta_put(TEXALPHA *t, uintptr_t at, uint32_t mask, const uint8_t *src, uint32_t sp, uint32_t bytes, uint32_t rows,
            int whole, uint32_t stream);
/* 1: wszystkie teksele poziomu są nieprzezroczyste w całym strumieniu stream. Tekstura wgrana w tym samym strumieniu
 * (TEXBLT) mogła być wcześniej inna, więc liczy się dopiero od następnego. */
int ta_opaque(TEXALPHA *t, uintptr_t at, uint32_t stream);

#endif
