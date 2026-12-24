/*
 * Interfejs HAL -> ICD OpenGL (etap G2, docs/07-opengl.md, „G2: dostęp ICD do układu”).
 *
 * Nazwane odwzorowanie pliku stronicowania TRIDICD_NAME. Tworzy je nasz HAL przy
 * DriverInit (proces DDHELP.EXE, żyje do końca sesji) i wypełnia adresami układu oraz
 * stanem silnika; ICD (gl/hw.c) otwiera je u siebie. W Windows 9x widok leży we wspólnym
 * obszarze, więc adresy w środku (G, MMIO, pamięć karty, bufory list) są ważne w każdym
 * procesie.
 *
 * Zasady (pewne co do blokady: callbacki HAL-a i GDI działają pod Win16Mutex, docs/07):
 *  - Kto pisze do układu albo czyta jego stan poza callbackiem HAL-a, trzyma Win16Mutex
 *    (hal/w16lock.h). Pola tego bloku zmienia się tylko pod tą blokadą, poza polami
 *    diagnostycznymi.
 *  - owner mówi, kto mógł zostawić w układzie niedokończoną pracę. HAL na wejściu każdego
 *    callbacku: jeśli owner == ICD, czeka na koniec list i bezczynność, potem owner = HAL.
 *    ICD przy wejściu: jeśli owner != ICD, czeka na opróżnienie kolejki zapisów i bezczynność
 *    silnika 2D, wyłącza kolejkę (listy działają bez niej, jak u oryginału), owner = ICD.
 *  - Dopóki istnieje kontekst D3D oryginału (d3d_contexts > 0), silnikiem rządzi oryginał
 *    ze swoim pierścieniem list; ICD wtedy układu nie dotyka.
 *  - Bufory list: ICD bierze tylko bufory z maską list_free (pierścień oryginału jest poza D3D
 *    pusty; maskę HAL liczy przy DriverInit i po ostatnim ContextDestroy, wtedy list_gen++).
 *    Przed każdym ponownym DriverInit HAL czeka na listy ICD i gasi TRIDICD_F_LISTS. Obszar
 *    AGP list nie zmienia położenia przez całą sesję: pierwszy przydział mini-VDD (IOCTL
 *    0x8002) HAL zachowuje i oddaje oryginałowi przy kolejnych DriverInit (agp_*).
 *
 * Kod własny; pola G, rejestry i pierścień oryginału opisują docs/03 i docs/06.
 */
#ifndef TRIDICD_H
#define TRIDICD_H

#define TRIDICD_NAME    "TridHalIcd"
#define TRIDICD_MAGIC   0x44434954u     /* "TICD" */
#define TRIDICD_VERSION 1u
#define TRIDICD_LISTS   8u

/* flags */
#define TRIDICD_F_NEW   0x01u           /* nasz HAL w trybie new: protokół owner działa */
#define TRIDICD_F_LISTS 0x02u           /* opisane bufory list (znana wersja oryginału) */

/* owner */
#define TRIDICD_OWNER_NONE 0u
#define TRIDICD_OWNER_HAL  1u           /* HAL: operacje 2D przez MMIO i kolejkę, callbacki oryginału */
#define TRIDICD_OWNER_ICD  2u           /* ICD: listy komend */

typedef struct TRIDICD {
    unsigned int magic, version, size;
    volatile unsigned int flags;        /* TRIDICD_F_* */
    volatile unsigned int inits;        /* liczba DriverInit od startu (zmiana trybu ekranu) */
    unsigned int g_flat;                /* G (DGROUP .drv), adres płaski */
    unsigned int mmio;                  /* MMIO, adres liniowy (G+0x4C) */
    unsigned int fb;                    /* pamięć karty, adres liniowy (G+0x20) */
    unsigned int fb_size;               /* jej rozmiar w bajtach */
    volatile long d3d_contexts;         /* żywe konteksty D3D oryginału */
    volatile unsigned int owner;        /* TRIDICD_OWNER_* */
    volatile unsigned int list_gen;     /* zmienia się przy każdym przeliczeniu buforów */
    unsigned int list_n;                /* liczba buforów list oryginału (0: brak) */
    unsigned int list_size;             /* rozmiar jednego bufora w bajtach */
    unsigned int list_start;            /* wartość do 0x2368 przy uruchomieniu listy */
    volatile unsigned int list_free;    /* bity: bufory, których oryginał teraz nie używa */
    unsigned int list_lin[TRIDICD_LISTS];   /* początek bufora, adres liniowy */
    unsigned int list_agp[TRIDICD_LISTS];   /* ten sam bufor, adres dla 0x2350 */
    /* Diagnostyka (bez blokady, atomowo): */
    volatile long icd_contexts;         /* procesy, w których ICD otworzył ten blok */
    volatile unsigned int hal_yields;   /* ile razy HAL czekał na listy ICD */
    volatile unsigned int icd_takes;    /* ile razy ICD przejął silnik od HAL-a */
    volatile unsigned int timeouts;     /* przekroczone limity czekania po obu stronach */
    volatile unsigned int agp_ioctls;   /* przydziały AGP list, które doszły do mini-VDD (1) */
    volatile unsigned int agp_reuses;   /* przydziały oddane z zachowanego (ponowny DriverInit) */
    volatile unsigned int agp_mb;       /* wielkość zachowanego przydziału w MB */
} TRIDICD;

/* Pola G i rejestry, których potrzebują obie strony protokołu (docs/03, docs/06). */
#define TRIDICD_G_FLAGS56   0x56        /* bit 0: Windows w tle, bit 10: pamięć VGA u DOS-a */
#define TRIDICD_G_FLAGS5E   0x5E        /* bity 2 i 4: bity 17 i 16 słowa komendy 2D (0x2124) */
#define TRIDICD_G_BUSY      0x88        /* bajt „silnik zajęty” dla VDD (blokuje przełączenie ekranu) */
#define TRIDICD_F56_LOST    0x00000401u
#define TRIDICD_R_STATUS    0x2120      /* bit 5: w kolejce czekają zapisy, bit 7: silnik 2D pracuje */
#define TRIDICD_R_LIST      0x2370      /* bit 8: transfer listy w toku */
#define TRIDICD_R_ENGINE    0x2800      /* bit 31: silnik 2D bezczynny, bit 0: 3D i listy bezczynne */
#define TRIDICD_R_3DEN      0x2C04      /* bit 22: kolejka zapisów w pamięci karty włączona */
#define TRIDICD_ST_QUEUED   0x00000020u
#define TRIDICD_ST_2D_BUSY  0x00000080u
#define TRIDICD_LIST_BUSY   0x00000100u
#define TRIDICD_ENG_IDLE    0x80000001u
/* Bity 0x2800, które zmieniają się, dopóki układ pracuje, a stoją, gdy lista stanęła. Bity 0, 1 i 17 migają wtedy dalej,
 * jeśli stanął silnik 2D. Przy samych wypełnieniach 2D zmiana trwa kilka us na koniec operacji i widzi ją tylko ciągły
 * odczyt: w 100 ms co najmniej 196 zmian tych bitów i 0x2120, a przy postoju żadnej (pomiar z 24.12.2026, docs/07).
 * Same jedynki to nie praca ani postój: układ nie odpowiada na czas zmiany trybu ekranu. */
#define TRIDICD_ENG_WORK 0xC1FD77FCu
#define TRIDICD_ENG_OFF  0xFFFFFFFFu
#define TRIDICD_Q_EN        0x00400000u

#endif
