/*
 * Zapis list komend oryginalnego HAL-a (diagnoza D1, docs/06-new-hal-mode.md).
 *
 * Nazwane odwzorowanie pliku stronicowania TRIDCAP_NAME tworzy pośrednik HAL-a, gdy
 * w C:\TRIDTEST\HAL.INI jest [hal] capture=KB (KB na jeden znacznik testu, 0 = wyłączone).
 * Po każdym callbacku pośrednik porównuje wskaźnik zapisu listy oryginału przed i po
 * wywołaniu i kopiuje dopisane słowa jako rekord. Znacznik bierze z pola last_mark
 * pamięci zdarzeń (tools/tecra/tridev.h), które ustawiają programy testowe.
 * Gdy dane jednego znacznika przekroczą budżet albo zabraknie miejsca, rekord jest
 * pomijany i liczony w dropped. CAPDUMP.EXE zapisuje odwzorowanie do pliku,
 * tools/tecra/capdec.py je rozbiera.
 *
 * Układ bajtów little-endian, same 32-bitowe pola. Kod własny.
 */
#ifndef TRIDCAP_H
#define TRIDCAP_H

#define TRIDCAP_NAME    "TridHalCapture"
#define TRIDCAP_MAGIC   0x50414354u     /* "TCAP" */
#define TRIDCAP_VERSION 1u
#define TRIDCAP_BYTES   (8u << 20)      /* razem z nagłówkiem */
#define TRIDCAP_RTAG    0x43455243u     /* "CREC" */

typedef struct TRIDCAP_HDR {
    unsigned int magic, version, size;  /* size: całość w bajtach */
    unsigned int budget;                /* bajtów danych na znacznik */
    volatile unsigned int used;         /* zajęte bajty za nagłówkiem */
    volatile unsigned int dropped;      /* pominięte bajty danych */
    volatile unsigned int records;
    volatile unsigned int mark;         /* znacznik, którego dotyczy mark_used */
    volatile unsigned int mark_used;    /* bajty danych zapisane dla tego znacznika */
    unsigned int base;                  /* adres załadowania oryginału */
    unsigned int reserved[6];
} TRIDCAP_HDR;                          /* 64 B, potem rekordy */

typedef struct TRIDCAP_REC {
    unsigned int tag;                   /* TRIDCAP_RTAG */
    unsigned int id;                    /* TRIDEV_ID callbacku; bit 31: dane z kilku buforów */
    unsigned int mark;                  /* last_mark w chwili wywołania */
    unsigned int nwords;                /* słowa danych za rekordem */
    unsigned int p0, p1;                /* wskaźnik zapisu przed i po wywołaniu */
    unsigned int tsc_lo;                /* RDTSC po wywołaniu */
    unsigned int extra;                 /* DrawPrimitives2: dwCommandLength, inaczej 0 */
} TRIDCAP_REC;                          /* 32 B */

#define TRIDCAP_MULTI   0x80000000u

#endif
