/* Zapis list komend oryginału (capture.c, tools/tecra/tridcap.h). */
#ifndef CAPTURE_H
#define CAPTURE_H

#include <windows.h>

typedef struct CAPPOS {
    DWORD ptr;                  /* wskaźnik zapisu; 0 = zapis wyłączony */
    DWORD buf;                  /* opis bieżącego bufora */
} CAPPOS;

/* Przy DriverInit: włącza zapis, gdy HAL.INI ma [hal] capture=KB i wersja oryginału się zgadza. */
void cap_init(HMODULE original);

/* Wokół callbacku: stan listy przed wywołaniem i rekord z dopisanymi słowami po nim. */
void cap_before(CAPPOS *p);
void cap_after(const CAPPOS *p, DWORD id, DWORD extra);

#endif
