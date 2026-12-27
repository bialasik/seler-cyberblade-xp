/*
 * Pamięć współdzielona HAL-a: liczniki callbacków i pierścień zdarzeń
 * (docs/05-testing-on-the-tecra.md).
 *
 * Nazwane odwzorowanie pliku stronicowania TRIDEV_NAME. Tworzy je ten, kto pierwszy
 * zdąży: agent (tools/tecra/agent) albo pośrednik HAL-a (hal/). W Windows 9x leży we
 * wspólnym obszarze, więc HAL widzi je w każdym procesie pod tym samym adresem.
 * Kto zastanie pusty blok (brak magic), wypełnia nagłówek.
 *
 * Liczniki: slot i opisuje jedną opakowaną funkcję oryginału (id, adres). HAL dodaje
 * atomowo liczbę wywołań, sumę i maksimum cykli; agent może je wyzerować (STATS z resetem).
 *
 * Pierścień: numer = atomowe head++ (LOCK XADD), rekord w rec[numer % TRIDEV_COUNT],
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
#define TRIDEV_VERSION 2u
#define TRIDEV_COUNT   4096u            /* potęga dwójki */
#define TRIDEV_SLOTS   64u

typedef struct TRIDEV_REC {
    unsigned int seq;                   /* numer zdarzenia + 1, zapisywany na końcu */
    unsigned int type;                  /* TRIDEV_T_* */
    unsigned int tsc_lo, tsc_hi;        /* RDTSC w chwili zdarzenia */
    unsigned int a, b, c, d;            /* znaczenie zależy od typu */
} TRIDEV_REC;                           /* 32 B */

typedef struct TRIDEV_STAT {
    unsigned int id;                    /* TRIDEV_ID(tabela, pole); 0 = wolny slot */
    unsigned int orig;                  /* adres opakowanej funkcji oryginału */
    volatile unsigned int calls;
    volatile unsigned int errors;       /* ddRVal != DD_OK (gdy znamy pole ddRVal) */
    volatile unsigned int busy;         /* ddRVal == DDERR_WASSTILLDRAWING */
    volatile unsigned int max;          /* najdłuższe wywołanie, cykle (nasycone do 2^32-1) */
    volatile unsigned int cyc_lo, cyc_hi; /* suma cykli */
} TRIDEV_STAT;                          /* 32 B */

typedef struct TRIDEV_RING {
    unsigned int magic, version, count;
    volatile unsigned int head;         /* liczba przydzielonych numerów zdarzeń */
    volatile unsigned int hal_mode;     /* tryb pośrednika: TRIDEV_MODE_* */
    volatile unsigned int hal_inits;    /* liczba wywołań DriverInit */
    volatile unsigned int hal_slots;    /* zajęte sloty liczników */
    volatile unsigned int events;       /* != 0: zdarzenie TRIDEV_T_CALL przy każdym wywołaniu */
    /* Od wersji z trybem new (dawne pola zarezerwowane, zera u starszego pośrednika): */
    volatile unsigned int g_flat;       /* G jako adres płaski (tryby measure i new) */
    volatile unsigned int mmio;         /* adres liniowy MMIO (G+0x4C) */
    volatile unsigned int fb;           /* adres liniowy framebuffera (G+0x20) */
    volatile unsigned int agp;          /* adres liniowy obszaru AGP (G+0x10D) */
    volatile unsigned int new_groups;   /* tryb new: włączone grupy podmian (NEW_* w newhal.h) */
    volatile unsigned int last_mark;    /* numer ostatniego znacznika TRIDEV_T_MARK (zapis list, tridcap.h) */
    volatile unsigned int w16_held;     /* wywołania callbacków, przy których wątek trzymał Win16Mutex */
    volatile unsigned int w16_free;     /* i przy których nie trzymał (hal/w16lock.h) */
    TRIDEV_STAT stat[TRIDEV_SLOTS];     /* od offsetu 0x40 */
    TRIDEV_REC rec[TRIDEV_COUNT];       /* od offsetu 0x840 */
} TRIDEV_RING;

#define TRIDEV_STATS_BYTES  (16u * 4u + TRIDEV_SLOTS * 32u)   /* nagłówek + liczniki */

#define TRIDEV_MODE_NONE    0u          /* pośrednik jeszcze nie ruszył */
#define TRIDEV_MODE_ORIG    1u
#define TRIDEV_MODE_MEASURE 2u
#define TRIDEV_MODE_NEW     3u

/* Identyfikator opakowanej funkcji: tabela << 8 | numer pola (offset w strukturze / 4). */
#define TRIDEV_ID(tab, field) (((tab) << 8) | (field))
#define TRIDEV_ID_NEW         0x80000000u   /* w TRIDEV_STAT.id: callback obsługuje nasz kod (tryb new) */
#define TRIDEV_ID_NOW16       0x40000000u   /* w TRIDEV_STAT.id: choć raz wołany bez Win16Mutex */
#define TRIDEV_ID_W16         0x20000000u   /* w TRIDEV_STAT.id: choć raz wołany pod Win16Mutex */
#define TRIDEV_TAB_DD         1u        /* DDHAL_DDCALLBACKS */
#define TRIDEV_TAB_SURF       2u        /* DDHAL_DDSURFACECALLBACKS */
#define TRIDEV_TAB_PAL        3u        /* DDHAL_DDPALETTECALLBACKS */
#define TRIDEV_TAB_EXEBUF     4u        /* DDHAL_DDEXEBUFCALLBACKS */
#define TRIDEV_TAB_D3D        5u        /* D3DHAL_CALLBACKS */
#define TRIDEV_TAB_HALINFO    6u        /* DDHALINFO; pole 0x68 = GetDriverInfo */
#define TRIDEV_TAB_D3D3       7u        /* D3DHAL_CALLBACKS3 (z GetDriverInfo) */
#define TRIDEV_TAB_MISC2      8u        /* DDHAL_DDMISCELLANEOUS2CALLBACKS */
#define TRIDEV_TAB_MISC       9u        /* DDHAL_DDMISCELLANEOUSCALLBACKS */
#define TRIDEV_TAB_D3D2       10u       /* D3DHAL_CALLBACKS2 */
#define TRIDEV_TAB_COLORCTL   11u       /* DDHAL_DDCOLORCONTROLCALLBACKS */
#define TRIDEV_TAB_KERNEL     12u       /* DDHAL_DDKERNELCALLBACKS */
#define TRIDEV_TAB_VIDEOPORT  13u       /* DDHAL_DDVIDEOPORTCALLBACKS */
#define TRIDEV_TAB_MOTIONCOMP 14u       /* DDHAL_DDMOTIONCOMPCALLBACKS */

/* Typy zdarzeń. */
#define TRIDEV_T_MARK       1u          /* znacznik z programu testowego: a = numer */
#define TRIDEV_T_DRIVERINIT 2u          /* a = kontekst 16:16, b = wynik, c = tryb, d = opakowane funkcje */
#define TRIDEV_T_ENTER      3u          /* zarezerwowane */
#define TRIDEV_T_LEAVE      4u          /* zarezerwowane */
#define TRIDEV_T_TIMEOUT    5u          /* przekroczony limit czekania: a = 0x2120, b = 0x2370, c = 0x2800, d = czekany rejestr */
#define TRIDEV_T_CALL       6u          /* wywołanie callbacku; tsc = początek;
                                           a = id | wynik << 16, b = cykle,
                                           c, d: DrawPrimitives2: c = 0x80000000 | (dwFlags & 0xFF) << 23
                                           | dwCommandLength (23 bity), d = dwVertexLength;
                                           Lock, Blt, Flip: dwFlags, ddRVal;
                                           pozostałe: 0, ddRVal (0, gdy nieznane) */
#define TRIDEV_T_REGS       7u          /* rejestry stanu przy Lock i Flip (tylko przy zdarzeniach CALL):
                                           a = id | faza << 16 (0 wejście, 1 wyjście),
                                           b = [0x2120], c = [0x2370], d = [0x2800] */
#define TRIDEV_T_BLT        8u          /* Blt trybu new (tylko przy zdarzeniach CALL), po wywołaniu,
                                           dla celu >= 4096 pikseli albo z IsClipped:
                                           a = IsClipped | skalowanie << 1 | kontekst D3D << 2
                                           | nasze operacje w toku << 3 | wywołania oryginału << 8
                                           | dwRectCnt << 16, b = cel szer. << 16 | wys.,
                                           c = źródło szer. << 16 | wys., d = dwCaps celu */
#define TRIDEV_T_QSTAT      9u          /* stan kolejki trybu new (tylko przy zdarzeniach CALL):
                                           a = miejsce (0 po GetBltStatus, 1 przed Blt z IsClipped,
                                           2 po Blt ze skalowaniem) | nasze operacje w toku << 8,
                                           b = [0x2120] & 0xFF | zapełnienie 0x2F00 (16 B) << 16,
                                           c = [0x2800], d = szacowana praca w kolejce (q_remaining) */

#define TRIDEV_T_OPAQUE     10u         /* opcja opaque przy ContextDestroy, a przy zdarzeniach CALL także
                                           po Flipie; liczby od pierwszego kontekstu D3D:
                                           a = wywołania DrawPrimitives2, b = zmienione,
                                           c = pominięte przez stan wejścia << 16 | nieznane polecenie
                                           albo brak miejsca, d = trójkąty bez mieszania */
#define TRIDEV_T_GUARD      11u         /* opcja guard, tak jak OPAQUE, ale tylko gdy coś przybyło:
                                           a = wywołania DrawPrimitives2, b = z czymś poza zakresem układu,
                                           c = przycięte trójkąty i odcinki, d = wywołania, których nie
                                           udało się poprawić (nieznane polecenie albo brak miejsca) */
#define TRIDEV_T_TEXUP      12u         /* opcja texup, po DrawPrimitives2 z TEXBLT, liczby tego wywołania:
                                           a = kopie | nasze << 8 | po czekaniu << 16 | w trakcie rysowania << 24,
                                           b = skopiowane bajty, c = µs czekania << 16 | µs kopiowania,
                                           d = oddane, bo cel w użyciu | rodzaj tekstury << 8
                                           | za dużo albo paleta << 16 | koniec czasu << 24 */

#define TRIDEV_T_GATE       13u         /* bramka opcji opaque i alphazero, razem z OPAQUE: a = 1, gdy sprawdzanie śpi,
                                           | klatki tego okna << 8 | z nich z układem jeszcze przy pracy << 16,
                                           b = przerwy od pierwszego kontekstu D3D,
                                           c = wywołania w tym oknie albo przerwie, d = piksele bez
                                           mieszania w tym oknie */
#define TRIDEV_T_KICK       14u         /* opcja kick, po starcie listy w trakcie klatki: a = bajty listy
                                           (1: zamknięta wcześniej), b = cykle całej operacji,
                                           c = starty, d = pytania przy zajętym układzie */

#define TRIDEV_T_TEXBLT     15u         /* opcja texblt, po wgraniu tekstury przez Blt:
                                           a = nasze | przeniesiona << 1 | po czekaniu << 2 | inna odesłana do domu << 3
                                           | wolno ją przenosić << 4 | powód oddania oryginałowi (TBW_*) << 5
                                           | listy od uruchomionej do bieżącej << 8
                                           | tekstury w puli << 16,
                                           b = bajty, c = µs czekania << 16 | µs kopiowania, d = szer. << 16 | wys.;
                                           powód 1..5: b = flagi Blt, c = prostokąty przycinania << 16 | IsClipped */

#define TRIDEV_T_ALPHAZERO  16u         /* opcja alphazero, tak jak OPAQUE: a = wywołania DrawPrimitives2, b = z nich z dołożonym
                                           testem alfa, c = polecenia rysowania z tym testem, d = wstawki obu opcji */
#define TRIDEV_T_TEXOPAQUE  17u         /* opcja texopaque, tak jak OPAQUE: a = polecenia rysowania z teksturą bez mieszania,
                                           od startu Windows: b = wgrania tekstur z samą pełną alfą, c = z przezroczystymi
                                           tekselami, d = niesprawdzone << 16 | przeczytane MB */

#define TRIDEV_T_PRESENT    18u         /* opcja maxq po Blt klatki na ekran przy D3D: a i b = zamknięte listy przed i po, c = 1, gdy
                                           kopia poprzedniej klatki ruszyła w trakcie tej, d = cykle */

#define TRIDEV_T_BLENDFIX   19u         /* opcja blendfix, tak jak OPAQUE: a = wywołania DrawPrimitives2, b = z nich z zamienioną parą
                                           współczynników, c = polecenia rysowania z tą parą, d = wywołania, których nie
                                           udało się poprawić */
#define TRIDEV_T_EDGEFIX    20u         /* opcja edgefix, tak jak OPAQUE: a = wywołania DrawPrimitives2, b = z nich z wierzchołkami tuż za
                                           krawędzią ekranu, c = wierzchołki dosunięte do krawędzi, d = wywołania z tablicą
                                           wierzchołków za dużą na kopię */

#define TRIDEV_T_DROPEMPTY  21u         /* opcja dropempty, tak jak OPAQUE: a = wywołania DrawPrimitives2 bez części trójkątów, b = sprawdzone
                                           trójkąty, c = z nich puste, d = ile razy opcja zasnęła << 1 | czy śpi teraz */

/* Datagramy UDP agenta (little-endian):
 *   "TDHB" bootid uptime_ms ring_head child_running child_elapsed_ms stream lost_total
 *   "TDEV" bootid n lost, potem n rekordów TRIDEV_REC */
#define TRIDEV_UDP_HB   0x42484454u     /* "TDHB" */
#define TRIDEV_UDP_EV   0x56454454u     /* "TDEV" */
#define TRIDEV_UDP_MAX  40u             /* rekordów w jednym datagramie (1296 B) */

#endif
