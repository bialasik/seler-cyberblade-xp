/* Tryb measure pośrednika (measure.c). */
#ifndef MEASURE_H
#define MEASURE_H

#include "tridev.h"

/* Po oryginalnym DriverInit: opakowuje callbacki. Zwraca liczbę podmian albo -1. */
int measure_patch(HMODULE original, DWORD context);

/* Pamięć współdzielona (tworzy ją, jeśli agent jeszcze nie stworzył); NULL: niedostępna. */
TRIDEV_RING *measure_ring(void);

/* Rekord w pierścieniu, jeśli jest dostępny. */
void measure_event(DWORD type, DWORD a, DWORD b, DWORD c, DWORD d);

#endif
