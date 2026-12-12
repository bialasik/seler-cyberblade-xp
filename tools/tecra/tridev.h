/*
 * Pierścień zdarzeń HAL-a w pamięci współdzielonej (docs/05-testy-na-tecrze.md).
 *
 * Tworzy go agent (tools/tecra/agent) jako nazwane odwzorowanie pliku stronicowania
 * o nazwie TRIDEV_NAME; w Windows 9x leży ono we wspólnym obszarze, więc HAL widzi je
 * w każdym procesie. HAL tylko dopisuje rekordy, agent je czyta i wysyła po UDP.
 *
 * Zapis (HAL): numer = atomowe head++ (LOCK XADD), rekord w rec[numer % TRIDEV_COUNT],
 * na końcu rec.seq = numer + 1, co zatwierdza rekord. Czytelnik bierze rekordy po kolei
 * i czeka, aż seq się zgodzi; gdy zostanie w tyle o więcej niż TRIDEV_COUNT, liczy
 * brakujące jako zgubione.
 *
 * Ten sam układ bajtów czyta tools/tecra/tecractl.py (little-endian, same 32-bitowe pola).
 */
#ifndef TRIDEV_H
#define TRIDEV_H

#define TRIDEV_NAME    "TridHalEvents"
#define TRIDEV_MAGIC   0x56454454u      /* "TDEV" */
#define TRIDEV_VERSION 1u
#define TRIDEV_COUNT   4096u            /* potęga dwójki */

typedef struct TRIDEV_REC {
    unsigned int seq;                   /* numer zdarzenia + 1, zapisywany na końcu */
    unsigned int type;                  /* TRIDEV_T_* */
    unsigned int tsc_lo, tsc_hi;        /* RDTSC w chwili zdarzenia */
    unsigned int a, b, c, d;            /* znaczenie zależy od typu */
} TRIDEV_REC;                           /* 32 B */

typedef struct TRIDEV_RING {
    unsigned int magic, version, count;
    volatile unsigned int head;         /* liczba przydzielonych numerów */
    unsigned int reserved[12];
    TRIDEV_REC rec[TRIDEV_COUNT];
} TRIDEV_RING;

/* Typy zdarzeń. Znaczenie a..d ustali HAL; tu tylko to, co już wiadomo. */
#define TRIDEV_T_MARK       1u          /* znacznik z programu testowego: a = numer */
#define TRIDEV_T_DRIVERINIT 2u          /* a = kontekst 16:16, b = wynik, c = tryb HAL-a */
#define TRIDEV_T_ENTER      3u          /* wejście do callbacku: a = identyfikator */
#define TRIDEV_T_LEAVE      4u          /* wyjście: a = identyfikator, b = wynik */
#define TRIDEV_T_TIMEOUT    5u          /* przekroczony limit czekania: a = 0x2120, b = 0x2370, c = 0x2800 */

/* Datagramy UDP agenta (little-endian):
 *   "TDHB" bootid uptime_ms ring_head child_running child_elapsed_ms stream lost_total
 *   "TDEV" bootid n lost, potem n rekordów TRIDEV_REC */
#define TRIDEV_UDP_HB   0x42484454u     /* "TDHB" */
#define TRIDEV_UDP_EV   0x56454454u     /* "TDEV" */
#define TRIDEV_UDP_MAX  40u             /* rekordów w jednym datagramie (1296 B) */

#endif
