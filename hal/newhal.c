/*
 * Tryb new pośrednika: nasze implementacje callbacków, które sterują układem
 * (docs/06-new-hal-mode.md). Oryginał zostaje przy DriverInit, stertach i powierzchniach.
 *
 * Etap N0: kontrola wersji oryginału, przełączniki z HAL.INI, liczenie kontekstów D3D
 * oryginału (kto jest właścicielem silnika), czekanie na rejestr z limitem czasu.
 * Etap N1a: poza D3D oryginał pracuje przez MMIO (bit 18 G+0x56), a Blt (wypełnienie,
 * kopia), Lock i GetBltStatus robi nasz kod: operacja 2D idzie przez MMIO i callback wraca
 * bez czekania na jej koniec; czekamy dopiero przed następną operacją, przed dostępem CPU
 * do tej samej powierzchni i przed każdym callbackiem oryginału.
 * Etap N1b: Flip (zapis początku obrazu do 0x216C, NOVSYNC przez bit 2 CR51) i
 * GetFlipStatus; zakończenie Flipa pokazuje 0x2120 bit 2.
 * Etap G2 (docs/07): blok TRIDICD dla ICD OpenGL (hal/tridicd.h): adresy układu, liczba
 * kontekstów D3D oryginału, wolne bufory list i protokół owner; na wejściu każdego callbacku
 * czekamy na listy ICD (new_yield_icd).
 * Poprawka G4 (docs/07): przed ponownym DriverInit gasimy bit 18 G+0x56 (inaczej oryginał
 * pomija przydział AGP i ustawienie liczby buforów, a i tak zmniejsza ją o jeden), a przydział
 * AGP list z mini-VDD zostaje ten sam przez całą sesję (zachowany wynik IOCTL 0x8002).
 *
 * Kod własny, bez kodu Tridenta. Rejestry i pola G opisują docs/03 i docs/06, zachowanie
 * silnika 2D sprawdził ENGTEST (docs/05).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include <ddrawi.h>
#include <d3dhal.h>
#include <stddef.h>
#include "tridev.h"
#include "dp2.h"
#include "empty.h"
#include "texblt.h"
#include "texalpha.h"
#include "kick.h"
#include "measure.h"
#include "newhal.h"
#include "tridicd.h"
#include "w16lock.h"

#define MODE_FILE "C:\\TRIDTEST\\HAL.INI"

/* Oryginał, dla którego opisane są pola G i zachowanie: HAL 6.50.6046 z pakietu Toshiby. */
#define ORIG_TIMESTAMP  0x3A778660u
#define ORIG_IMAGESIZE  0x00069000u

/* Pola G (docs/03). */
#define G_FB      0x20                      /* liniowy adres framebuffera */
#define G_MMIO    0x4C                      /* liniowy adres MMIO */
#define G_FLAGS56 0x56                      /* bit 0: Windows w tle, bit 10: pamięć VGA u DOS-a,
                                               bit 18: oryginał bez list komend */
#define G_FLAGS5A 0x5A                      /* bit 6: kontekst D3D przy kolejce zapisów (niżej) */
#define G_FLAGS5E 0x5E                      /* bity 2 i 4: bity 17 i 16 słowa komendy 2D */
#define G_FLAGS62 0x62                      /* bity 2-3: inna ścieżka Flipa; bit 26: CRTC w MMIO */
#define G_BUSY    0x88                      /* bajt „silnik zajęty” (flaga dla VDD) */

#define F56_BACKGROUND 0x00000001u
/* G+0x5A bity 6 i 28: oryginał zapala je w ContextCreate (bit 6 przy włączonej kolejce zapisów,
 * bit 28 dla gier LithTech), a gasi oba tylko w ContextDestroy, gdy jego tablica kontekstów jest
 * pusta. Przy bicie 6 .drv przy każdej zmianie trybu wyłącza tablicę DAC w hi-color (SR99 bit 0),
 * więc rampa SetDeviceGammaRamp nie działa (docs/09). */
#define F5A_D3D_CTX    0x00000040u
#define F5A_LITHTECH   0x10000000u
#define F56_VGA_DOS    0x00000400u
#define F56_NOVSYNC    0x00004000u
#define F56_NO_CMDLIST 0x00040000u

/* Rejestry (docs/03, docs/06). */
#define R_STATUS  0x2120                    /* bit 2: brak oczekującej zmiany początku obrazu */
#define R_CMD     0x2124
#define R_FLAGS   0x2128
#define R_DSTXY   0x2138
#define R_SRCXY   0x213C
#define R_SIZE    0x2140
#define R_SKEY    0x2130                    /* klucz źródła (16 bpp: wartość w obu połówkach) */
#define R_DKEY    0x2134                    /* klucz celu */
#define R_DST     0x2150
#define R_SRC     0x2154
#define R_FG      0x2158
#define R_BG      0x215C
#define R_START   0x216C                    /* początek obrazu: offset (bity 2-24) | 0x06000000 */
#define R_LIST    0x2370                    /* bit 8: transfer listy w toku */
#define R_ENGINE  0x2800                    /* bit 31: silnik 2D bezczynny */
#define R_3DEN    0x2C04                    /* bit 22: kolejka zapisów w pamięci karty */
#define R_QADDR   0x2F00                    /* kolejka: adres obszaru / 16 */
#define R_QSIZE   0x2F04                    /* kolejka: rozmiar / 16 - 1 */
#define R_QCFG    0x2F08                    /* kolejka: konfiguracja (jak w .drv) */

#define ENG_2D_IDLE  0x80000000u
#define ENG_ALL_IDLE 0x80000001u            /* 0x2800: bit 31 silnik 2D, bit 0 3D i listy bezczynne */
#define LIST_BUSY    0x00000100u
#define ST_FLIP_DONE 0x00000004u
#define ST_QUEUED    0x00000020u            /* 0x2120 bit 5: w kolejce czekają zapisy */
#define ST_2D_BUSY   0x00000080u            /* 0x2120 bit 7: silnik 2D pracuje */
#define Q_EN         0x00400000u
#define Q_SIZE       0x40000u               /* 256 KB, jak w .drv */
/* Limit pracy w kolejce, w „pikselach wypełnienia” (ok. 2,3 ns każdy przy 16 bpp): 6 M to ok.
 * 14 ms pracy układu. Pilnuje, żeby Lock i Flip nie czekały dłużej; przy 4 M procesor w Tibii
 * 7.6 czekał ok. 1,5 ms na klatkę zaraz po kopii klatki na ekran (docs/11). Koszt operacji (op_cost)
 * według SCLTEST i ENGTEST s (docs/11): kopia 3 na piksel, każdy wiersz ok. 70 ns (wąskie
 * kolumny skalowania to głównie wiersze), każda operacja ok. 1,4 µs, powtórzenie 1×1 przy
 * kontekście D3D ok. 1 µs. Wcześniej stałe 2600 (+2600 przy D3D) na operację bez kosztu
 * wiersza przeszacowywały sprite 32×32 ok. 2× (procesor czekał w Tibii 7.6 ok. 3 ms na klatkę),
 * a niedoszacowywały kolumny 2×352 ok. 3×. Najmniejszy koszt operacji (limit / Q_OPS_MAX)
 * ogranicza bajty w pierścieniu 256 KB: najwyżej 1250 operacji po 13 zapisów po 8 B, czyli ok.
 * 130 KB. HAL.INI [new]: qmax= limit w tysiącach (domyślnie 6000), qold=1 stary model kosztu
 * (do porównań), czytane przy DriverInit i przy pierwszym kontekście D3D. */
#define Q_MAX_COST   6000000u
#define Q_OP_COST    600u
#define Q_ROW_COST   30u
#define Q_REP_COST   450u
#define Q_OPS_MAX    1250u              /* Q_MIN_COST = limit / Q_OPS_MAX */
#define DGROUP_G     0x652A                 /* G leży w DGROUP .drv pod tym offsetem */
#define DGROUP_QAREA 0x2D55                 /* DGROUP: początek obszaru kolejki w pamięci karty */
#define CTX_FULLSCREEN 0x284               /* kontekst D3D oryginału: 1 = cel ma rozmiar ekranu */
#define F56_PCI_LIST_OFF 0x20000u           /* G+0x56 bit 17: PCICmdListOff, .drv bez kolejki */
#define NBUSY        8

#define FB_SIZE   (16u << 20)               /* pamięć karty Tecry */

/* Pierścień list oryginału 6.50.6046 (docs/06, N2; te same adresy w LISTTEST): */
#define RVA_BUFSIZE  0x5C880u               /* rozmiar bufora */
#define RVA_NBUF     0x5C884u               /* liczba buforów */
#define RVA_CURBUF   0x5C88Cu               /* opis bufora, do którego pisze */
#define RVA_WRITEPTR 0x5C910u               /* wskaźnik zapisu */
#define RVA_KICKBUF  0x5CA80u               /* opis następnego bufora do uruchomienia */
#define RVA_BUFTAB   0x5CAA0u               /* opisy po 0x18 B: +0 AGP, +4 początek, +0x14 następny */
#define RVA_P        0x5CB88u               /* P (dane DirectDraw sterownika), adres płaski */
#define RVA_CTX      0x5D0E8u               /* bieżący kontekst D3D albo 0 */
#define RVA_LISTS    0x5D0F4u               /* != 0: oryginał pisze do list, 0: przez MMIO */
#define RVA_KICKNEXT 0x0E9A4u               /* funkcja bez argumentów: gdy bufor pod RVA_KICKBUF jest
                                               zamknięty (+0xC), czeka na bezczynność układu, uruchamia
                                               go i przechodzi do następnego */
#define RVA_CLOSE    0x0E8D0u               /* funkcja bez argumentów: zamyka bieżący bufor, jeśli coś w nim jest,
                                               i przechodzi do następnego; czeka tylko, gdy wolnych już nie ma */
#define SRCCOPY_ROP 0x00CC0020u

/* Stan we wspólnej sekcji: callbacki przychodzą z różnych procesów, a silnik jest jeden. */
static BYTE *g_G;

/* Bity 16 i 17 słowa komendy 2D z G+0x5E, czytane przy każdej komendzie jak w oryginale
 * (bit 17 = tryb 0x2126 bit 1; zmiana flagi w G w trakcie pracy, docs/33). */
static DWORD cmd_extra(void)
{
    DWORD x = *(volatile DWORD *)(g_G + G_FLAGS5E);
    return (x & 4 ? 0x20000u : 0) | (x & 0x10 ? 0 : 0x10000u);
}
static volatile BYTE *g_mmio;
static DWORD g_fb;                          /* liniowy adres framebuffera */
static DWORD g_groups;                      /* NEW_*, z HAL.INI */
static int g_cmdlist_ok;                    /* oryginał może używać list (bit 18 nie od niego) */
static volatile LONG g_contexts;            /* żywe konteksty D3D oryginału */
static unsigned long long g_cyc_ms;         /* cykle RDTSC na milisekundę */
static volatile int g_pending;              /* nasze operacje 2D mogą jeszcze trwać */
static volatile DWORD g_busy[NBUSY];        /* fpVidMem powierzchni tych operacji */
static volatile int g_nbusy, g_busy_all;    /* g_busy_all: zbiór przepełniony, każda zajęta */
static volatile DWORD g_q_cost;             /* praca zlecona od ostatniej bezczynności (Q_MAX_COST) */
static volatile int g_q_d3d;                /* kolejkę włączyliśmy przy kontekście D3D (win2d) */
static int g_win2d = 1;                     /* [new] win2d=, czytane przy pierwszym kontekście D3D */
static DWORD g_maxq;                        /* [new] maxq=, domyślnie 2 (docs/44 p. 3a), czytane przy pierwszym kontekście D3D */
static int g_crtc_mmio;                     /* CRTC przez lustro portów VGA w MMIO */
static volatile int g_flip_pending;         /* nasz Flip mógł jeszcze nie wejść na ekran */
static volatile DWORD g_flip_old;           /* fpVidMem schodzącego z ekranu (nowy tylny bufor) */
static BYTE *g_orig;                        /* baza oryginału */
static TRIDICD *g_icd;                      /* blok dla ICD (G2), NULL: brak */
static HANDLE g_icd_map;                    /* uchwyt w DDHELP.EXE, trzyma blok do końca sesji */

/* Przydział AGP list oryginału (IOCTL 0x8002 mini-VDD, docs/03): pięć dwordów {MB żądane,
 * zmniejszono, MB przydzielone, adres liniowy, adres AGP}. Mini-VDD przy każdym wywołaniu
 * zwalnia poprzedni obszar i rezerwuje nowy, a zamknięcie uchwytu niczego nie zwalnia. */
#define IOCTL_AGPALLOC 0x8002u
typedef BOOL (WINAPI *DIOC)(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
static DIOC g_dioc;                         /* DeviceIoControl kernel32 */
static int g_hooked;                        /* podpięte w tablicy importów oryginału */
static DWORD g_agp[5];                      /* zachowany wynik pierwszego przydziału */
static int g_agp_have;
static volatile DWORD g_agp_ioctls, g_agp_reuses;   /* do bloku TRIDICD (agp_*) */

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD rd(DWORD reg)
{
    return *(volatile DWORD *)(g_mmio + reg);
}

static DWORD g_wr_count;                    /* zapisy rejestrów (historia kolejki, q_note) */

static inline void wr(DWORD reg, DWORD v)
{
    *(volatile DWORD *)(g_mmio + reg) = v;
    g_wr_count++;
}

static inline DWORD g56(void)
{
    return *(volatile DWORD *)(g_G + G_FLAGS56);
}

/* ---------- silnik: dostęp, czekanie ---------- */

/* Bajt G+0x88 na czas zapisu rejestrów: VDD nie przełączy wtedy ekranu (docs/03, mini-VDD). */
static inline void eng_enter(void)
{
    *(volatile BYTE *)(g_G + G_BUSY) = 0xFF;
}

static inline void eng_leave(void)
{
    *(volatile BYTE *)(g_G + G_BUSY) = 0;
}

/* Czeka, aż (rejestr & mask) == want, najwyżej ms milisekund. 0: spełnione, -1: limit
 * (zdarzenie TRIDEV_T_TIMEOUT z rejestrami stanu). */
static int eng_wait(DWORD reg, DWORD mask, DWORD want, DWORD ms)
{
    unsigned long long t0, limit;

    if ((rd(reg) & mask) == want)
        return 0;
    t0 = rdtsc();
    limit = g_cyc_ms * ms;
    while ((rd(reg) & mask) != want)
        if (rdtsc() - t0 > limit) {
            measure_event(TRIDEV_T_TIMEOUT, rd(R_STATUS), rd(R_LIST), rd(R_ENGINE), reg);
            return -1;
        }
    return 0;
}

/* Historia operacji w kolejce od ostatniej bezczynności: bajty zapisów i koszt każdej. Razem
 * z zapełnieniem kolejki (0x2F00) daje pracę, która jeszcze czeka (q_remaining). */
#define QH_N 2048u                          /* potęga dwójki */
typedef struct QOP { DWORD bytes, cost; } QOP;
static QOP g_qh[QH_N];
static DWORD g_qh_i, g_qh_n;                /* następny wpis, liczba wpisów (najwyżej QH_N) */

static void busy_clear(void)
{
    g_nbusy = 0;
    g_busy_all = 0;
    g_q_cost = 0;
    g_qh_n = 0;
    g_pending = 0;
}

static void q_note(DWORD writes, DWORD cost)
{
    g_qh[g_qh_i++ % QH_N] = (QOP){ writes * 8, cost };
    if (g_qh_n < QH_N)
        g_qh_n++;
}

static void busy_add(DWORD v)
{
    int i;

    for (i = 0; i < g_nbusy; i++)
        if (g_busy[i] == v)
            return;
    if (g_nbusy < NBUSY)
        g_busy[g_nbusy++] = v;
    else
        g_busy_all = 1;
}

/* Wszystko skończone: kolejka pusta i silnik 2D bezczynny. Bit 7 rejestru 0x2120 gaśnie
 * ok. 1 µs przed bitem 31 rejestru 0x2800, więc rozstrzyga ten drugi (ENGTEST q). */
static int eng_idle(void)
{
    return !(rd(R_STATUS) & (ST_QUEUED | ST_2D_BUSY)) && (rd(R_ENGINE) & ENG_2D_IDLE);
}

/* Czeka na opróżnienie kolejki i bezczynność silnika 2D. 0: OK. */
static int eng_drain(void)
{
    if (eng_wait(R_STATUS, ST_QUEUED, 0, 200) || eng_wait(R_ENGINE, ENG_2D_IDLE, ENG_2D_IDLE, 100))
        return -1;
    busy_clear();
    return 0;
}

/* Silnik 2D wolny, kolejka pusta i żadna lista nie jest w transferze: można programować
 * rejestry bez kolejki. */
static int eng_ready(void)
{
    if (eng_wait(R_LIST, LIST_BUSY, 0, 100))
        return -1;
    return eng_drain();
}

/* Szacowana praca układu dla operacji w x h z kosztem px_cost na piksel; rep: dwa powtórzenia
 * 1×1 przy kontekście D3D (d3d_repeat). */
static DWORD g_q_max = Q_MAX_COST, g_q_min = Q_MAX_COST / Q_OPS_MAX;
static int g_q_old;

static void q_params(void)
{
    DWORD k = GetPrivateProfileIntA("new", "qmax", Q_MAX_COST / 1000, MODE_FILE);

    g_q_old = GetPrivateProfileIntA("new", "qold", 0, MODE_FILE) != 0;
    g_q_max = (k < 500 ? 500 : k > 12000 ? 12000 : k) * 1000u;
    if (g_q_old && g_q_max > 6000000u)      /* stary model: operacja od 2600, pierścień 256 KB */
        g_q_max = 6000000u;
    g_q_min = g_q_max / Q_OPS_MAX;
    /* scale3d też tu: zmiana działa od następnego uruchomienia gry, bez restartu Windows. */
    if (GetPrivateProfileIntA("new", "scale3d", 0, MODE_FILE))
        g_groups |= NEW_SCALE3D;
    else
        g_groups &= ~NEW_SCALE3D;
}

static DWORD op_cost(DWORD w, DWORD h, DWORD px_cost, int rep)
{
    DWORD c;

    if (g_q_old)
        return w * h * px_cost + 2600u + (rep ? 2600u : 0);
    c = w * h * px_cost + h * Q_ROW_COST + Q_OP_COST + (rep ? 2 * Q_REP_COST : 0);
    return c < g_q_min ? g_q_min : c;
}

/* Praca w kolejce, której układ jeszcze nie pobrał. 0x2F00 czytany w trakcie pracy podaje
 * zapełnienie kolejki w jednostkach 16 B (przy zapisie: adres obszaru/16; ENGTEST p: spada
 * o 3,5 na wypełnienie z siedmioma zapisami po 8 B, przy bezczynności 0). Zapisy już pobrane
 * do układu (ok. 24, ENGTEST p) i bieżąca operacja: Q_FIFO_SLACK. Liczymy koszt najnowszych
 * operacji, których bajty mieszczą się w tym zapełnieniu; gdy historia się kończy, zostaje
 * g_q_cost (cała praca od bezczynności). */
#define Q_FIFO_SLACK 256u

static DWORD q_remaining(void)
{
    DWORD pend = (rd(R_QADDR) & 0x7FFF) * 16 + Q_FIFO_SLACK, b = 0, c = 0, k;

    for (k = 0; k < g_qh_n && b < pend; k++) {
        const QOP *o = &g_qh[(g_qh_i - 1 - k) % QH_N];
        b += o->bytes;
        c += o->cost;
    }
    if (b < pend && g_qh_n == QH_N)
        return g_q_cost;
    return c < g_q_cost ? c : g_q_cost;
}

/* Przed dopisaniem operacji o koszcie cost, gdy limit Q_MAX_COST jest przekroczony: czeka, aż
 * w kolejce zostanie najwyżej Q_MAX_COST - cost pracy, zamiast na pełną bezczynność (wtedy
 * układ stał, aż CPU znowu dopisze polecenia; w Tibii 7.6 był zajęty 63% czasu, docs/11).
 * Limit bajtów w pierścieniu wynika z kosztu jak dotąd. Przy bezczynności czyści stan. */
static void q_room(DWORD cost)
{
    unsigned long long t0 = rdtsc(), limit = g_cyc_ms * 200;
    DWORD r;

    for (;;) {
        if (eng_idle()) {
            busy_clear();
            return;
        }
        r = q_remaining();
        if (r + cost <= g_q_max) {
            g_q_cost = r;
            return;
        }
        if (rdtsc() - t0 > limit)
            return;
    }
}

/* Czeka na koniec naszych operacji, zanim silnik dostanie oryginał albo CPU. 0: skończone,
 * -1: limit (g_pending zostaje, następne wywołanie czeka znowu; zdarzenie z eng_wait). */
static int new_quiesce(void)
{
    return g_pending ? eng_drain() : 0;
}

/* ---------- kolejka zapisów w pamięci karty ---------- */

/* Układ ma kolejkę zapisów rejestrów w pamięci karty (opis „Command List Control Unit”
 * w datasheecie CyberBlade i1, odpowiedniki rejestrów w XP z .drv i ENGTEST q): gdy silnik
 * pracuje, zapisy trafiają do pierścienia 256 KB i układ wykonuje je sam. .drv włącza ją
 * bez DirectDraw, a przy obiekcie DirectDraw wyłącza; włączamy ją z powrotem, gdy silnik
 * jest nasz (brak kontekstu D3D). Obszar rezerwuje .drv (DGROUP:0x2D55, przed stertą
 * DirectDraw). Zwraca 1, gdy kolejka jest włączona. */
/* Stan kolejki pamiętany zamiast odczytu 0x2C04 przy każdym Blt: odczyt z karty kosztuje ok.
 * 0,8 µs (docs/33), a Tibia 7.6 robi ok. 1400 Blt na klatkę (docs/11). Bit zmieniają tylko
 * oryginał (stan 3D z list), ICD, .drv przy obiekcie sterownika i zmianie trybu oraz my, więc
 * zapominamy go przy każdym oddaniu układu (orig_handoff, new_yield_icd), przy DriverInit
 * i po wyłączeniu kolejki. Na wypadek zmiany, której nie widzimy (np. powrót z DOS-u), stan
 * jest ważny najwyżej Q_LIVE_MS od ostatniego odczytu albo naszego włączenia. */
#define Q_LIVE_MS 4u
static volatile int g_q_live;
static unsigned long long g_q_live_t;

static int q_on(void)
{
    if (!(g_groups & NEW_QUEUE))
        return 0;
    if (g_q_live && rdtsc() - g_q_live_t < g_cyc_ms * Q_LIVE_MS)
        return 1;
    g_q_live = (rd(R_3DEN) & Q_EN) != 0;
    g_q_live_t = rdtsc();
    return g_q_live;
}

/* Włącza kolejkę tak jak .drv; tylko przy bezczynnym silniku i bez kontekstu D3D. Obszar
 * .drv wycina z wolnej pamięci karty przy każdym ustawieniu trybu (przesuwa G+0x38 o 256 KB),
 * a gdy miejsca brak, zapala PCICmdListOff; 0x2F04 i 0x2F08 dostają wtedy wartości startowe,
 * więc ustawiamy je sami, jak .drv przy włączaniu. */
static int pool_taken(void);                /* w obszarze kolejki mieszkają teraz tekstury (texblt) */

static void q_enable(LPDDRAWI_DIRECTDRAW_GBL dd, int win2d)
{
    DWORD area;

    if (!(g_groups & NEW_QUEUE) || (g_contexts && !win2d) || (g56() & F56_PCI_LIST_OFF) || !dd || pool_taken())
        return;
    area = *(volatile DWORD *)(g_G - DGROUP_G + DGROUP_QAREA);
    if (!area || (area & 15) || area + Q_SIZE > FB_SIZE
        || area < (DWORD)dd->vmiData.lDisplayPitch * dd->vmiData.dwDisplayHeight)
        return;                             /* obszar nachodziłby na obraz ekranu */
    eng_enter();
    wr(R_QADDR, area >> 4);
    wr(R_QSIZE, Q_SIZE / 16 - 1);
    wr(R_QCFG, 0x880000u | Q_SIZE / 32);
    wr(R_3DEN, rd(R_3DEN) | Q_EN);
    eng_leave();
    g_q_live = 1;
    g_q_live_t = rdtsc();
    if (g_contexts)
        g_q_d3d = 1;
}

/* Opróżnia i wyłącza kolejkę przed oddaniem silnika oryginałowi z listami (D3D). */
static void q_disable(void)
{
    g_q_live = 0;
    if (!(rd(R_3DEN) & Q_EN))
        return;
    eng_drain();
    eng_enter();
    wr(R_3DEN, rd(R_3DEN) & ~Q_EN);
    eng_leave();
}

/* Przed każdym callbackiem oryginału: nasze operacje skończone, a przy kontekście D3D
 * kolejka wyłączona, bo oryginał pracuje wtedy listami (bez kolejki, docs/06; ICD robi to samo
 * przed swoimi listami, docs/07). Przy kontekście kolejkę włącza tylko win2d (docs/11). */
static void orig_handoff(void)
{
    g_q_live = 0;                           /* oryginał może zmienić 0x2C04 (q_on) */
    if (g_pending)
        new_quiesce();
    if (g_q_d3d) {
        q_disable();
        g_q_d3d = 0;
    }
}

void new_before_orig(void)
{
    if (g_G)
        orig_handoff();
}

/* ---------- G2: ICD OpenGL (hal/tridicd.h) ---------- */

/* Bufory list oryginału, których teraz nie używa: wszystkie poza bieżącym i następnym,
 * i tylko przy pustym pierścieniu (wskaźnik zapisu na początku bieżącego, nic do
 * uruchomienia). Wołane pod Win16Mutex: przy DriverInit i po ostatnim ContextDestroy. */
static void icd_lists(void)
{
    DWORD n, size, cur, kick, wptr, i, mask = 0;
    BYTE *p;

    if (!g_icd)
        return;
    n = *(DWORD *)(g_orig + RVA_NBUF);
    size = *(DWORD *)(g_orig + RVA_BUFSIZE);
    cur = *(DWORD *)(g_orig + RVA_CURBUF);
    kick = *(DWORD *)(g_orig + RVA_KICKBUF);
    wptr = *(DWORD *)(g_orig + RVA_WRITEPTR);
    p = *(BYTE **)(g_orig + RVA_P);
    if (n < 3 || n > TRIDICD_LISTS || !size || !cur || !p || cur != kick
        || wptr != *(DWORD *)(cur + 4)) {
        g_icd->list_free = 0;
        g_icd->flags &= ~TRIDICD_F_LISTS;
        g_icd->list_gen++;
        return;
    }
    for (i = 0; i < n; i++) {
        DWORD e = (DWORD)g_orig + RVA_BUFTAB + i * 0x18;
        g_icd->list_agp[i] = *(DWORD *)e;
        g_icd->list_lin[i] = *(DWORD *)(e + 4);
        if (e != cur && e != *(DWORD *)(cur + 0x14))
            mask |= 1u << i;
    }
    g_icd->list_n = n;
    g_icd->list_size = size;
    g_icd->list_start = (p[0x543] & 2) ? 0xA0001u : 0xA0000u;
    g_icd->list_free = mask;
    g_icd->flags |= TRIDICD_F_LISTS;
    g_icd->list_gen++;
}

/* Blok TRIDICD przy każdym DriverInit (pierwszy tworzy odwzorowanie). */
static void icd_publish(void)
{
    if (!g_icd) {
        if (!g_icd_map)
            g_icd_map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                           sizeof(TRIDICD), TRIDICD_NAME);
        if (!g_icd_map)
            return;
        g_icd = (TRIDICD *)MapViewOfFile(g_icd_map, FILE_MAP_WRITE, 0, 0, 0);
        if (!g_icd)
            return;
        g_icd->magic = 0;                   /* ICD nie czyta bloku w trakcie wypełniania */
        g_icd->version = TRIDICD_VERSION;
        g_icd->size = sizeof(TRIDICD);
        g_icd->owner = TRIDICD_OWNER_HAL;
    }
    g_icd->g_flat = (DWORD)g_G;
    g_icd->mmio = (DWORD)g_mmio;
    g_icd->fb = g_fb;
    g_icd->fb_size = FB_SIZE;
    g_icd->d3d_contexts = g_contexts;
    g_icd->inits++;
    g_icd->agp_ioctls = g_agp_ioctls;
    g_icd->agp_reuses = g_agp_reuses;
    g_icd->agp_mb = g_agp_have ? g_agp[2] : 0;
    if (!g_contexts)
        icd_lists();
    g_icd->flags |= TRIDICD_F_NEW;
    g_icd->magic = TRIDICD_MAGIC;
}

void new_yield_icd(void)
{
    if (!g_icd)
        return;
    if (g_icd->owner == TRIDICD_OWNER_ICD) {
        g_q_live = 0;                       /* ICD wyłącza kolejkę przed swoimi listami (q_on) */
        /* Listy ICD: koniec transferu, potem 3D i 2D bezczynne (jak czeka oryginał). Po
         * limicie silnik zostaje przy ICD: następny callback czeka jeszcze raz, zamiast
         * uznać niedokończoną pracę ICD za skończoną (docs/27, W1). */
        if (eng_wait(R_LIST, LIST_BUSY, 0, 200)
            || eng_wait(R_ENGINE, TRIDICD_ENG_IDLE, TRIDICD_ENG_IDLE, 1000)) {
            __atomic_add_fetch(&g_icd->timeouts, 1, __ATOMIC_RELAXED);
            return;
        }
        __atomic_add_fetch(&g_icd->hal_yields, 1, __ATOMIC_RELAXED);
    }
    g_icd->owner = TRIDICD_OWNER_HAL;
}

static volatile DWORD g_orig_calls;         /* wywołania oryginału przez call_orig (zdarzenie BLT) */

static DWORD call_orig(CB1 orig, void *data)
{
    if (!orig)                              /* prywatny bufor scale_keyed */
        return DDHAL_DRIVER_NOTHANDLED;
    g_orig_calls++;
    orig_handoff();
    return orig(data);
}

/* Bit 18 G+0x56: oryginał bez list komend (docs/06, „Jeden właściciel silnika”). Zapalony,
 * gdy nie ma kontekstu D3D; operacje atomowe, bo inne bity tego słowa zmieniają .drv i VDD. */
static void orig_mmio(int on)
{
    if (!g_cmdlist_ok)
        return;
    if (on)
        __atomic_fetch_or((volatile DWORD *)(g_G + G_FLAGS56), F56_NO_CMDLIST, __ATOMIC_SEQ_CST);
    else
        __atomic_fetch_and((volatile DWORD *)(g_G + G_FLAGS56), ~F56_NO_CMDLIST, __ATOMIC_SEQ_CST);
}

/* Czy zmiana początku obrazu weszła już na ekran (0x2120 bit 2); gasi g_flip_pending. */
static int flip_done(void)
{
    if (!(rd(R_STATUS) & ST_FLIP_DONE))
        return 0;
    g_flip_pending = 0;
    return 1;
}

/* ---------- konteksty D3D: kto jest właścicielem silnika ---------- */

/* Grupowanie blitów przy jednym kontekście D3D w oknie bieżącego procesu
 * (pole +0x284 kontekstu oryginału, ustawiane tylko na czas jednego Blt):
 * kopie części przy skalowaniu i każdy Blt między powierzchniami poza
 * ekranem. ContextCreate, Destroy i Blt trzymają Win16Mutex. Po drugim
 * kontekście rezygnujemy do końca sesji D3D. */
static DWORD *g_window_flag;
static DWORD g_window_pid;

/* D3D w oknie, 2D przez MMIO (docs/11): przy jednym kontekście D3D w oknie bieżącego
 * procesu nasz Blt może iść przez MMIO i kolejkę w pamięci karty, zamiast przez listy
 * oryginału, które w oknie czekają po każdym blicie na bezczynność układu. Warunki stałe. */
static int win2d_allowed(void)
{
    return g_win2d && g_contexts == 1 && g_window_flag && g_window_pid == GetCurrentProcessId()
        && (g_groups & NEW_QUEUE) && !(g56() & F56_PCI_LIST_OFF);
}

/* Oryginał nie ma nic w listach: bieżący bufor pusty, nic zamkniętego do uruchomienia
 * (bufor uruchamiania = bieżący, jak w icd_lists), transfer i oba silniki bezczynne. Od naszej
 * pierwszej operacji do następnego callbacku oryginału tak zostaje, bo każdy callback oryginału
 * najpierw kończy nasze operacje (orig_handoff), więc przy g_pending nie sprawdzamy ponownie. */
static int orig_ring_empty(void)
{
    DWORD cur = *(volatile DWORD *)(g_orig + RVA_CURBUF);
    DWORD kick = *(volatile DWORD *)(g_orig + RVA_KICKBUF);
    DWORD wptr = *(volatile DWORD *)(g_orig + RVA_WRITEPTR);

    return cur && cur == kick && wptr == *(volatile DWORD *)(cur + 4);
}

static int win2d_ready(void)
{
    if (g_pending)
        return 1;
    if (!orig_ring_empty())
        return 0;
    return !eng_wait(R_LIST, LIST_BUSY, 0, 100)
        && !eng_wait(R_ENGINE, ENG_ALL_IDLE, ENG_ALL_IDLE, 100);
}

/* Przy kontekście D3D oryginał po każdej kopii i wypełnieniu powtarza komendę dwa razy
 * w rozmiarze 1×1 (docs/06, prawdopodobnie obejście błędu potoku przy 3D). Robimy to samo;
 * powtórzenia nie zmieniają wyniku także dla ROP (trzy razy XOR i pozostałe dają wynik
 * jednego zastosowania). Próba z powtórzeniami tylko przy oddaniu układu oryginałowi
 * zawiesiła system w Tibii 7.6 (docs/11). */
static void d3d_repeat(DWORD cmd)
{
    wr(R_SIZE, 0x10001);
    wr(R_CMD, cmd);
    wr(R_SIZE, 0x10001);
    wr(R_CMD, cmd);
}

/* Dopóki istnieje kontekst D3D oryginału, silnikiem rządzi oryginał, z listami komend.
 * Konteksty liczymy we własnych opakowaniach, nie ze zmiennej oryginału. */
/* Konteksty z obiektem DirectDraw, z którego powstały. Proces zabity albo zawieszony
 * (TerminateProcess) nie woła ContextDestroy; Win98 sprząta po nim DestroyDDLocal, a oryginał
 * zwalnia w nim tylko tablicę uchwytów powierzchni (impl_destroy_ddlocal). Bez tej tablicy
 * licznik g_contexts zostawał za duży do restartu Windows: bez win2d i scale3d, D3D w oknie
 * w każdym następnym procesie przez oryginał (W2DTEST pod GDISTRES 106 ms na klatkę zamiast
 * 56 ms, docs/11). */
#define NCTX 16
static struct { ULONG_PTR h; void *lcl; } g_ctx[NCTX];

static void ctx_note(ULONG_PTR h, void *lcl)
{
    int i;

    for (i = 0; i < NCTX; i++)
        if (!g_ctx[i].h) {
            g_ctx[i].h = h;
            g_ctx[i].lcl = lcl;
            return;
        }
}

static void ctx_forget(ULONG_PTR h)
{
    int i;

    for (i = 0; i < NCTX; i++)
        if (g_ctx[i].h == h)
            g_ctx[i].h = 0;
}

/* ---------- opaque, alphazero i texopaque: Direct3D bez zbędnego mieszania (dp2.h, docs/44, krok 3, docs/46, etapy 3 i 4) ---------- */

/* Kontekst oryginału 6.50.6046 (FUN_b00c41f0, FUN_b00c5a30, FUN_b00c0cc0): stan, który naprawdę
 * obowiązuje. Czytamy go przy każdym wywołaniu, więc nie śledzimy bloków stanów ani błędów. */
#define CTX_RS(n)    (0x48u + (n) * 4)      /* zapamiętane D3DRENDERSTATE */
#define CTX_TSS0(n)  (0x2A8u + (n) * 4)     /* zapamiętane D3DTSS stopnia 0 */
#define CTX_TSS(n, k) (CTX_TSS0(k) + (n) * CTX_TSS_SIZE)
#define CTX_TSS_SIZE 0x64u                  /* bajty stanów jednego stopnia */
#define CTX_TEX0     0x434u                 /* tekstura stopnia 0 albo 0 */
#define CTX_ADDR0    0x3ECu                 /* adresowanie stopnia 0; bity 14 i 15: ramka V i U */
#define CTX_APPFLAGS 0x2A4u                 /* wyjątki oryginału dla poszczególnych gier; bit 5: próg testu alfa o 1 mniejszy */
#define CTX_3DEN     0x4F4u                 /* przyszłe 0x2C04; bit 0 dithering, 1 mieszanie, 15 test alfa, 19 zapis Z */
#define CTX_STEN     0x4F0u                 /* przyszłe 0x2C00; bit 8 szablon */
#define CTX_ATEST    0x520u                 /* przyszłe 0x2C34: funkcja testu alfa w bitach 29-31, próg w 16-23 */
#define CTX_RECORD   0x5ECu                 /* trwa nagrywanie bloku stanów */
#define DP2_BUF      0x10000u

static BYTE g_dp2_buf[DP2_BUF];             /* wspólny: DrawPrimitives2 trzyma Win16Mutex */
static volatile LONG g_dp2_lock;            /* a gdyby ktoś nie trzymał, idzie bez zmian */
/* Od pierwszego kontekstu: wywołania, zmienione, bez zmian z powodu stanu wejścia, nieznanego
 * polecenia albo braku miejsca; polecenia i trójkąty bez mieszania, wstawki. */
#define NEW_BLEND (NEW_OPAQUE | NEW_ALPHAZERO | NEW_TEXOPAQUE)
static DP2GATE g_dp2_gate;                  /* te opcje same się wyłączają w grach, w których się nie opłacają */
static DWORD g_dp2_n, g_dp2_changed, g_dp2_skipped, g_dp2_unknown, g_dp2_prims, g_dp2_tris, g_dp2_ins;
static DWORD g_gate_busy;                   /* przy którejś próbie pokazania tej klatki układ jeszcze pracował */
static DWORD g_gate_behind;                 /* a rysował wtedy jeszcze poprzednią */
static unsigned long long g_gate_t0;        /* pierwsza próba pokazania tej klatki (TSC); 0: nie mierzymy */
static DWORD g_dp2_gated;                   /* 0 ([new] gate=0, do prób): sprawdzać zawsze */
static DWORD g_dp2_zcalls, g_dp2_zprims;    /* alphazero: wywołania i polecenia rysowania z dołożonym testem alfa */
static DWORD g_dp2_tprims;                  /* texopaque: polecenia rysowania z teksturą bez mieszania */
static BYTE g_fix_buf[DP2_BUF];             /* blendfix po dp2_guard: g_dp2_buf jest już zajęty */
static BYTE g_edge_buf[DP2_BUF];            /* edgefix: kopia wierzchołków leżących w pamięci gry */
static DWORD g_edge_calls, g_edge_n, g_edge_failed;     /* edgefix: wywołania i wierzchołki dosunięte do krawędzi, nieudane */
static BYTE g_empty_buf[DP2_BUF];           /* dropempty: polecenia bez pustych trójkątów */
static DP2GATE g_empty_gate;                /* dropempty usypia osobno od opaque */
static DWORD g_empty_calls, g_empty_seen, g_empty_tris;     /* dropempty: skrócone wywołania, sprawdzone i usunięte trójkąty */
static DWORD g_fix_calls, g_fix_prims, g_fix_failed;    /* blendfix: wywołania i polecenia z zamienioną parą, nieudane */
/* guard: wywołania z czymś poza zakresem, przycięte trójkąty i odcinki, wywołania, których nie dało się poprawić. */
static DWORD g_guard_calls, g_guard_tris, g_guard_failed, g_guard_seen;

static void texup_params(void);
static void ta_params(void);
static void ta_event(void);

static void opaque_params(void)
{
    TRIDEV_RING *ring = measure_ring();

    texup_params();
    ta_params();
    g_groups &= ~(NEW_OPAQUE | NEW_GUARD | NEW_ALPHAZERO | NEW_BLENDFIX | NEW_EDGEFIX | NEW_DROPEMPTY);
    if (GetPrivateProfileIntA("new", "dropempty", 1, MODE_FILE))
        g_groups |= NEW_DROPEMPTY;
    g_empty_gate = (DP2GATE){ 0 };
    g_empty_calls = g_empty_seen = g_empty_tris = 0;
    if (GetPrivateProfileIntA("new", "edgefix", 1, MODE_FILE))
        g_groups |= NEW_EDGEFIX;
    g_edge_calls = g_edge_n = g_edge_failed = 0;
    if (GetPrivateProfileIntA("new", "blendfix", 1, MODE_FILE))
        g_groups |= NEW_BLENDFIX;
    g_fix_calls = g_fix_prims = g_fix_failed = 0;
    if (GetPrivateProfileIntA("new", "opaque", 1, MODE_FILE))
        g_groups |= NEW_OPAQUE;
    if (GetPrivateProfileIntA("new", "alphazero", 1, MODE_FILE))
        g_groups |= NEW_ALPHAZERO;
    g_dp2_gate = (DP2GATE){ 0 };
    g_gate_busy = g_gate_behind = 0;
    g_gate_t0 = 0;
    g_dp2_gated = GetPrivateProfileIntA("new", "gate", 1, MODE_FILE);
    if (GetPrivateProfileIntA("new", "guard", 1, MODE_FILE))
        g_groups |= NEW_GUARD;
    g_guard_calls = g_guard_tris = g_guard_failed = g_guard_seen = 0;
    if (ring)
        ring->new_groups = new_groups();
    g_dp2_lock = 0;
    g_dp2_n = g_dp2_changed = g_dp2_skipped = g_dp2_unknown = 0;
    g_dp2_prims = g_dp2_tris = g_dp2_ins = g_dp2_zcalls = g_dp2_zprims = g_dp2_tprims = 0;
}

static void opaque_event(void)
{
    if (g_guard_calls != g_guard_seen) {
        g_guard_seen = g_guard_calls;
        measure_event(TRIDEV_T_GUARD, g_dp2_n, g_guard_calls, g_guard_tris, g_guard_failed);
    }
    if ((g_groups & NEW_BLENDFIX) && g_fix_calls + g_fix_failed)
        measure_event(TRIDEV_T_BLENDFIX, g_dp2_n, g_fix_calls, g_fix_prims, g_fix_failed);
    if ((g_groups & NEW_EDGEFIX) && g_edge_calls + g_edge_failed)
        measure_event(TRIDEV_T_EDGEFIX, g_dp2_n, g_edge_calls, g_edge_n, g_edge_failed);
    if ((g_groups & NEW_DROPEMPTY) && g_empty_seen)
        measure_event(TRIDEV_T_DROPEMPTY, g_empty_calls, g_empty_seen, g_empty_tris, g_empty_gate.naps << 1 | g_empty_gate.asleep);
    if ((g_groups & NEW_BLEND) && g_dp2_n) {
        measure_event(TRIDEV_T_OPAQUE, g_dp2_n, g_dp2_changed,
                      (g_dp2_skipped > 0xFFFF ? 0xFFFF : g_dp2_skipped) << 16
                      | (g_dp2_unknown > 0xFFFF ? 0xFFFF : g_dp2_unknown), g_dp2_tris);
        measure_event(TRIDEV_T_GATE, g_dp2_gate.asleep | g_dp2_gate.flips << 8 | g_dp2_gate.busy << 16, g_dp2_gate.naps,
                      g_dp2_gate.calls, g_dp2_gate.px);
        if (g_groups & NEW_ALPHAZERO)
            measure_event(TRIDEV_T_ALPHAZERO, g_dp2_n, g_dp2_zcalls, g_dp2_zprims, g_dp2_ins);
        if (g_groups & NEW_TEXOPAQUE)
            ta_event();
    }
}

static DWORD ctx_dw(ULONG_PTR ctx, DWORD off)
{
    return *(volatile DWORD *)(ctx + off);
}

/* Krok wierzchołka XYZRHW bez wag i normalnych, tak jak liczy go oryginał (dwVertexSize to to samo pole co ddrval, więc
 * przy ponowieniu wywołania nie zawiera już kroku); 0: inny format. */
static DWORD vertex_stride(DWORD fvf)
{
    if ((fvf & (D3DFVF_POSITION_MASK | D3DFVF_RESERVED0 | D3DFVF_NORMAL | D3DFVF_RESERVED1)) != D3DFVF_XYZRHW)
        return 0;
    return 0x10 + (fvf & D3DFVF_DIFFUSE ? 4 : 0) + (fvf & D3DFVF_SPECULAR ? 4 : 0)
           + (fvf >> 8 & 15) * (fvf & 0x30000 ? 12 : 8);
}

/* ---------- kick: układ rusza w trakcie klatki (kick.h, docs/46 etap 1) ---------- */

#define CTX_FSAA     0x294u                 /* antyaliasing całej sceny: lista ma czekać do końca sceny */
#define CTX_FULL     0x284u                 /* 0: w oknie; oryginał synchronizuje wtedy każdy Blt sam */
#define F5E_NOSTART  0x40u                  /* G+0x5E bit 6: start oryginału w pełnym ekranie nic wtedy nie uruchamia */

static KICK g_kick;
static volatile LONG g_locked;              /* powierzchnie zablokowane przy kontekście D3D: program może pisać do pamięci karty */

static int kick_allowed(void)
{
    DWORD c = *(volatile DWORD *)(g_orig + RVA_CTX), nbuf = *(volatile DWORD *)(g_orig + RVA_NBUF);

    return !g_locked && !(g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_NO_CMDLIST))
        && *(volatile DWORD *)(g_orig + RVA_LISTS) && nbuf >= 3 && nbuf <= TRIDICD_LISTS
        && !(*(volatile DWORD *)(g_G + G_FLAGS5E) & F5E_NOSTART)
        && c && !ctx_dw(c, CTX_FSAA) && !ctx_dw(c, CTX_RECORD);
}

/* Start oryginału czeka na przyjęcie zmiany obrazu, czasem aż do odświeżenia, więc pytamy o nią z góry. */
static int kick_ready(void)
{
    return !(rd(R_LIST) & LIST_BUSY) && (rd(R_ENGINE) & ENG_ALL_IDLE) == ENG_ALL_IDLE && (rd(R_STATUS) & ST_FLIP_DONE);
}

static void kick_ring(KICKRING *r)
{
    r->cur = *(volatile DWORD *)(g_orig + RVA_CURBUF);
    r->first = *(volatile DWORD *)(g_orig + RVA_KICKBUF);
    r->at = *(volatile DWORD *)(g_orig + RVA_WRITEPTR);
    r->begin = r->cur ? *(volatile DWORD *)(r->cur + 4) : ~0u;
    r->end = r->begin + *(volatile DWORD *)(g_orig + RVA_BUFSIZE);
}

static void kick_close(void)
{
    ((void (*)(void))(g_orig + RVA_CLOSE))();
}

static void kick_start(void)
{
    ((void (*)(void))(g_orig + RVA_KICKNEXT))();
}

/* Listy od opisu e do bieżącego, bez niego; ~0u: nie ten pierścień. */
static uint32_t kick_lists(uint32_t e)
{
    DWORD nbuf = *(volatile DWORD *)(g_orig + RVA_NBUF), cur = *(volatile DWORD *)(g_orig + RVA_CURBUF), n;

    if (!cur || !e || nbuf > TRIDICD_LISTS)
        return ~0u;
    for (n = 0; e && e != cur && n < nbuf; n++)
        e = *(volatile DWORD *)(e + 0x14);
    return e == cur ? n : ~0u;
}

static const KICKOPS k_kick = { kick_allowed, kick_ready, kick_ring, kick_close, kick_start, kick_lists };

/* Zamknięte, a jeszcze nieuruchomione. */
static uint32_t kick_closed(void)
{
    return kick_lists(*(volatile DWORD *)(g_orig + RVA_KICKBUF));
}

/* Koniec klatki dla bramek opaque z alphazero i dropempty. gate_before: zanim oryginał ją wyśle, czy układ ma jeszcze co robić, czyli to on
 * jest hamulcem. Flip i Blt bywają ponawiane (WASSTILLDRAWING), a układ mógł skończyć między próbami, więc liczy się każda.
 *
 * Samo „ma co robić” nie wystarcza dropempty, bo sprawdza ono wszystkie trójkąty: z opcją kick układ rusza w trakcie klatki i na jej
 * końcu prawie zawsze jeszcze pracuje, także w GTA III w mieście, gdzie nikt na niego nie czeka i filtr tylko zabierał czas procesora
 * (docs/48). Tu układ musi rysować jeszcze poprzednią klatkę (kick_behind) albo od pierwszej próby pokazania do udanej musi minąć
 * GATE_WAIT: w oknie nie wiadomo, od której listy zaczyna się klatka, ale oryginał czeka tam przy każdym Blt. Samo czekanie nie
 * wystarcza, bo przy maxq=2 procesor czeka na wolny bufor w DrawPrimitives2, a nie przy Flipie (Helicopter High). Gdy układ jest o
 * klatkę z tyłu mimo czynnego filtra, klatka trwa tyle, ile jego praca, i koszt filtra jej nie wydłuża.
 * whole: to pokazanie kończy klatkę, której listy liczy kick_end. */
#define GATE_WAIT 300000u                   /* takty: 0,3-0,5 ms; Flip bez czekania trwa ok. 0,03 ms */

static void gate_before(int whole)
{
    int empty = (g_groups & NEW_DROPEMPTY) && !g_empty_gate.asleep, behind;

    if (!g_contexts || !(empty || ((g_groups & NEW_BLEND) && !g_dp2_gate.asleep)))
        return;
    if (empty && !g_gate_t0)
        g_gate_t0 = rdtsc();
    behind = empty && whole && !g_gate_behind && kick_behind(&g_kick, &k_kick);
    if ((!g_gate_busy || behind) && ((rd(R_LIST) & LIST_BUSY) || (rd(R_ENGINE) & ENG_ALL_IDLE) != ENG_ALL_IDLE)) {
        g_gate_busy = 1;
        g_gate_behind |= (DWORD)behind;
    }
}

static void gate_after(void)
{
    TRIDEV_RING *ring;

    if (g_contexts && (g_groups & NEW_BLEND))
        dp2_gate_flip(&g_dp2_gate, (int)g_gate_busy);
    if (g_contexts && (g_groups & NEW_DROPEMPTY))
        dp2_gate_flip(&g_empty_gate, g_gate_behind || (g_gate_busy && g_gate_t0 && rdtsc() - g_gate_t0 > GATE_WAIT));
    g_gate_busy = g_gate_behind = 0;
    g_gate_t0 = 0;
    if (g_contexts && (g_groups & (NEW_BLEND | NEW_GUARD | NEW_BLENDFIX | NEW_EDGEFIX | NEW_DROPEMPTY)) && (ring = measure_ring()) && ring->events)
        opaque_event();
}

static void kick_params(void)
{
    DWORD on = GetPrivateProfileIntA("new", "kick", 1, MODE_FILE) != 0 && g_orig && (g_groups & NEW_LOCK);
    DWORD us = (DWORD)(g_cyc_ms / 1000);

    g_groups = (g_groups & ~NEW_KICK) | (on ? NEW_KICK : 0);
    g_locked = 0;
    kick_reset(&g_kick, on, GetPrivateProfileIntA("new", "kickb", 256, MODE_FILE),
               GetPrivateProfileIntA("new", "kickus", 500, MODE_FILE) * us, 100 * us, 300 * us);
}

/* Przed DrawPrimitives2, Clear, Lock i Blt oryginału: 1, gdy w pierścieniu coś jest. */
static int kick_before(DWORD *t0)
{
    KICKRING r;

    if (!g_kick.on || !g_contexts)
        return 0;
    *t0 = (DWORD)rdtsc();
    kick_ring(&r);
    return !kick_empty(&r);
}

static void kick_after(int kind, int had, DWORD t0)
{
    KICKRING r;

    if (!g_kick.on || !g_contexts)
        return;
    kick_ring(&r);
    kick_note(&g_kick, &r, kind, had, (DWORD)rdtsc() - t0);
}

static void kick(int closed)
{
    TRIDEV_RING *ring;
    DWORD t0, bytes;

    if (!g_kick.on || !g_contexts)
        return;
    t0 = (DWORD)rdtsc();
    bytes = kick_try(&g_kick, &k_kick, closed, t0);
    if (bytes && (ring = measure_ring()) && ring->events)
        measure_event(TRIDEV_T_KICK, bytes, (DWORD)rdtsc() - t0, g_kick.started, g_kick.busy);
}

/* ---------- texup: tekstury z TEXBLT bez zamykania listy (texup.h, docs/45 p. 4) ---------- */

/* Wpis powierzchni oryginału (FUN_b00be11e, FUN_b00c01f0), w dwordach: 2 dwCaps, 3 dwCaps2, 4 szerokość, 5 wysokość,
 * 6 pitch, 8 flagi formatu, 15 bity na piksel, 16 adres, 17 opis tekstury albo 0. Opis: 3 liczba poziomów, od 0x1B
 * pitch, od 0x27 szerokość, od 0x33 wysokość (bity 0-11, wyżej log2), 0x40 uchwyt palety, od 0x44 adresy poziomów. */
#define CTX_HANDLES  0x5E8u                 /* -> tablica wpisów: [0] liczba, [uchwyt] wpis */

static TEXUP g_tu;
static DWORD g_tu_cur;                      /* CURBUF przy ostatnim tu_ring */
static ULONG_PTR g_tu_ctx;                  /* kontekst ostatniego strumienia */
static DWORD g_tu_wait, g_tu_copy;          /* cykle czekania i kopiowania w tym wywołaniu */
static int g_tu_ok;                         /* cel kontekstu to nie tekstura */
static int g_tu_keep;                       /* w tym kontekście był TEXBLT */
static DWORD g_tb_stamp;                    /* lista przy ostatnim wgraniu przez Blt */
#define TB_QUIET 512u
static volatile int g_tu_lost;              /* do list trafiło coś poza texup_before */

static uintptr_t tup_entry(void *u, uint32_t h)
{
    DWORD **pt = *(DWORD ***)((ULONG_PTR)u + CTX_HANDLES), *t = pt ? *pt : NULL;

    return t && h && h < t[0] ? t[h] : 0;
}

/* Wskaźnik w kontekście może być po zniszczonej teksturze, więc liczy się tylko zgodny z tablicą. */
static uint32_t tup_bound(void *u, uint32_t i)
{
    ULONG_PTR c = (ULONG_PTR)u;
    DWORD e = ctx_dw(c, CTX_TEX0 + i * 4), h = ctx_dw(c, CTX_TSS0(D3DTSS_TEXTUREMAP) + i * CTX_TSS_SIZE);

    return e && tup_entry(u, h) == e ? h : 0;
}

static int tup_describe(void *u, uintptr_t e, TUSURF *s)
{
    const DWORD *q = (const DWORD *)e, *t = (const DWORD *)q[17];
    DWORD i, n = 1, cube = q[3] & DDSCAPS2_CUBEMAP, fourcc = q[8] & DDPF_FOURCC;

    (void)u;
    s->video = (q[2] & (DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM)) != 0;
    s->bpp = q[15];
    s->plain = 0;
    if (!t) {
        s->w[0] = q[4];
        s->h[0] = q[5];
        s->pitch[0] = q[6];
        s->bits[0] = (BYTE *)q[16];
    } else {
        n = t[3] ? t[3] : 1;
        if (n > TU_LEVELS)
            return 0;
        s->plain = !cube && !(q[8] & (DDPF_FOURCC | DDPF_BUMPDUDV | DDPF_BUMPLUMINANCE | DDPF_ZBUFFER))
                 && (s->bpp == 8 || s->bpp == 16 || s->bpp == 32);
        for (i = 0; i < n; i++) {
            s->w[i] = cube ? 1u << (t[0x27 + i] >> 12) : t[0x27 + i] & 0xFFF;
            s->h[i] = cube ? 1u << (t[0x33 + i] >> 12) : t[0x33 + i] & 0xFFF;
            s->pitch[i] = t[0x1B + i];
            s->bits[i] = (BYTE *)t[0x44 + i];
            if (fourcc && s->pitch[i] > s->w[i] * 4)
                s->h[i] = 1;                /* DXT: rozmiar całego poziomu zamiast pitch */
        }
    }
    s->levels = n;
    for (i = 0; i < n; i++)
        if (!s->bits[i] || s->pitch[i] > 1u << 24 || s->h[i] > 4096)
            return 0;
    return 1;
}

static int tup_idle(void *u)
{
    int i;

    (void)u;
    for (i = 0; i < 5; i++)                 /* jak oryginał: kilka odczytów pod rząd */
        if ((rd(R_LIST) & LIST_BUSY) || (rd(R_ENGINE) & ENG_ALL_IDLE) != ENG_ALL_IDLE)
            return 0;
    return 1;
}

static int tup_wait(void *u)
{
    unsigned long long t0 = rdtsc(), limit = g_cyc_ms * 300;
    int ok;

    while (!(ok = tup_idle(u)) && rdtsc() - t0 < limit)
        ;
    g_tu_wait += (DWORD)(rdtsc() - t0);
    return ok;
}

static void tup_copy(void *u, uint8_t *d, uint32_t dp, const uint8_t *s, uint32_t sp, uint32_t bytes, uint32_t rows)
{
    unsigned long long t0 = rdtsc();

    (void)u;
    if (bytes == dp && bytes == sp) {
        bytes *= rows;
        rows = 1;
    }
    for (; rows--; d += dp, s += sp) {
        uint8_t *a = d;
        const uint8_t *b = s;
        DWORD n = bytes >> 2;
        __asm__ __volatile__("cld; rep movsl" : "+D"(a), "+S"(b), "+c"(n) : : "memory");
        n = bytes & 3;
        __asm__ __volatile__("rep movsb" : "+D"(a), "+S"(b), "+c"(n) : : "memory");
    }
    g_tu_copy += (DWORD)(rdtsc() - t0);
}

static void tup_link(void *u, uintptr_t dst, uintptr_t src)
{
    DWORD *d = (DWORD *)((DWORD *)dst)[17];

    (void)u;
    d[0x40] = ((DWORD *)((DWORD *)src)[17])[0x40];
}

static TEXBLT g_tb;                         /* tekstury z Blt, które mieszkają w puli (niżej) */

static void tup_touch(void *u, uintptr_t dst)
{
    (void)u;
    tb_touch(&g_tb, dst);
}

/* ---------- texopaque: nieprzezroczyste tekstury (texalpha.h, docs/46 etap 4) ---------- */

#define TA_RATE 8192                        /* najwyżej tyle bajtów na ms czyta sprawdzanie alfy: ok. 1% procesora */
#define TA_SAVE (16 << 20)                  /* zapas na ładowanie poziomu */

static TEXALPHA g_ta;
static DWORD g_ta_stream;                   /* numer wywołania DrawPrimitives2, nigdy nie zerowany */
static unsigned long long g_ta_time;        /* do tej chwili uzupełniony jest g_ta.credit */

static void ta_refill(void)
{
    unsigned long long now = rdtsc(), dt = now - g_ta_time, ms;

    if (dt < g_cyc_ms)
        return;
    ms = dt / g_cyc_ms;
    g_ta_time = ms > TA_SAVE / TA_RATE ? now : g_ta_time + ms * g_cyc_ms;
    if (ms > TA_SAVE / TA_RATE)
        ms = TA_SAVE / TA_RATE;
    g_ta.credit += (int32_t)ms * TA_RATE;
    if (g_ta.credit > TA_SAVE)
        g_ta.credit = TA_SAVE;
}

/* Bity alfy formatu powtórzone do 32 bitów. 0: bez alfy albo format, którego nie sprawdzamy (paleta, DXT). */
static DWORD ta_mask(DWORD flags, DWORD bpp, DWORD a)
{
    if (!(flags & DDPF_RGB) || !(flags & DDPF_ALPHAPIXELS)
        || (flags & (DDPF_FOURCC | DDPF_PALETTEINDEXED4 | DDPF_PALETTEINDEXED8 | DDPF_ZBUFFER)))
        return 0;
    return bpp == 16 && (a == 0x8000 || a == 0xF000) ? a | a << 16 : bpp == 32 && a == 0xFF000000u ? a : 0;
}

/* Tekstura w pamięci karty, której treść się zmieni: jej adres, inaczej 0. */
static DWORD ta_surf(LPDDRAWI_DDRAWSURFACE_LCL l)
{
    return (g_groups & NEW_TEXOPAQUE) && l && (l->ddsCaps.dwCaps & DDSCAPS_TEXTURE)
           && !(l->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) && l->lpGbl ? (DWORD)l->lpGbl->fpVidMem : 0;
}

/* Adres poziomu l z wpisu q (z opisem t) taki, jaki zna DirectDraw: tekstura z puli texblt ma we wpisie inny. */
static DWORD ta_home(const DWORD *q, const DWORD *t, DWORD l)
{
    DWORD at = t[0x44 + l], i;

    if (!l && g_tb.nres && at - (DWORD)g_tb.pool < TB_PAGES * TB_PAGE)
        for (i = 0; i < TB_RES; i++)
            if (g_tb.res[i].entry == (uintptr_t)q)
                return (DWORD)g_tb.res[i].home;
    return at;
}

/* TEXBLT w strumieniu; dst i src: wpisy tekstur. */
static void tup_wrote(void *u, uintptr_t dst, uintptr_t src, uint32_t level, const uint8_t *p, uint32_t sp, uint32_t bytes,
                      uint32_t rows, int whole)
{
    const DWORD *d = (const DWORD *)dst, *s = (const DWORD *)src, *t = (const DWORD *)d[17];
    DWORD i, n, m;

    (void)u;
    if (!(g_groups & NEW_TEXOPAQUE) || !t)
        return;
    if (!s) {
        n = t[3] ? t[3] : 1;
        for (i = 0; i < n && i < TU_LEVELS; i++)
            ta_lose(&g_ta, ta_home(d, t, i));
        return;
    }
    m = ta_mask(d[8], d[10], d[14]);
    if (m && m != ta_mask(s[8], s[10], s[14]))
        m = 0;
    if (m)
        ta_refill();
    ta_put(&g_ta, ta_home(d, t, level), m, p, sp, bytes, rows, whole, g_ta_stream);
}

/* DP2IN.full: tekstura bez alfy albo z samą pełną we wszystkich poziomach. Kody formatu układu, docs/08. */
static int ta_full(void *u, uint32_t h)
{
    const DWORD *q = (const DWORD *)tup_entry(u, h), *t = q ? (const DWORD *)q[17] : NULL;
    DWORD i, n, fmt;
    int full = 1;

    if (!t || t[8] || t[10] || !(q[2] & (DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM)))
        return 0;                           /* klucz koloru, mapa sześcienna */
    fmt = t[0x0B] & 0x3F;
    if (fmt == 0x20 || fmt == 0x21 || fmt == 0x24)
        return 1;                           /* X1R5G5B5, R5G6B5, X8R8G8B8 */
    n = t[3] ? t[3] : 1;
    if ((fmt != 0x22 && fmt != 0x23 && fmt != 0x25) || (q[2] & DDSCAPS_3DDEVICE) || n > TU_LEVELS)
        return 0;                           /* po teksturze z 3DDEVICE gra może rysować */
    for (i = 0; i < n; i++)                 /* bez przerywania: ta_opaque zapamiętuje, że poziom jest potrzebny */
        full &= ta_opaque(&g_ta, ta_home(q, t, i), g_ta_stream);
    return full;
}

/* Strumień, którego texup nie przejrzało: czy zmienia tekstury (TEXBLT)? Wtedy nic już nie wiadomo. */
static void ta_unseen(const D3DHAL_DRAWPRIMITIVES2DATA *d)
{
    static DP2WALK w;
    LPDDRAWI_DDRAWSURFACE_LCL cs = d->lpDDCommands;
    const BYTE *p;
    DWORD i;

    if (!cs || !cs->lpGbl || !cs->lpGbl->fpVidMem || (d->dwFlags & D3DHALDP2_EXECUTEBUFFER))
        goto lost;
    p = (const BYTE *)cs->lpGbl->fpVidMem + d->dwCommandOffset;
    if (!dp2_walk(p, d->dwCommandLength, vertex_stride(d->dwVertexType), &w) || w.nstate > DP2_MAXSTATE)
        goto lost;
    for (i = 0; i < w.nstate; i++)
        if (p[w.state[i] & ~DP2_DREW] == D3DDP2OP_TEXBLT)
            goto lost;
    return;
lost:
    ta_reset(&g_ta);
}

static void ta_event(void)
{
    measure_event(TRIDEV_T_TEXOPAQUE, g_dp2_tprims, g_ta.n[TA_FULL], g_ta.n[TA_ALPHA],
                  (g_ta.n[TA_SKIPPED] > 0xFFFF ? 0xFFFF : g_ta.n[TA_SKIPPED]) << 16 | (g_ta.n[TA_BYTES] >> 20 & 0xFFFF));
}

/* Przy pierwszym DriverInit i przy pierwszym kontekście: gra może wgrać tekstury, zanim go utworzy. */
static void ta_params(void)
{
    int on = g_orig && (g_groups & NEW_LOCK) && (g_groups & NEW_BLT) && GetPrivateProfileIntA("new", "texup", 2, MODE_FILE)
             && GetPrivateProfileIntA("new", "texopaque", 0, MODE_FILE);

    if (on && !(g_groups & NEW_TEXOPAQUE)) {
        ta_reset(&g_ta);
        g_ta.credit = TA_SAVE;
        g_ta_time = rdtsc();
    }
    g_groups = (g_groups & ~NEW_TEXOPAQUE) | (on ? NEW_TEXOPAQUE : 0);
}

static const TUOPS k_tup = { tup_entry, tup_bound, tup_describe, tup_idle, tup_wait, tup_copy, tup_link, tup_touch, tup_wrote };

/* Numer listy, do której pisze oryginał, i ostatniej uruchomionej, z jego pierścienia. 0: pierścień inny niż oczekiwany. */
static DWORD tup_ring(DWORD *running)
{
    DWORD cur = *(volatile DWORD *)(g_orig + RVA_CURBUF), kick = *(volatile DWORD *)(g_orig + RVA_KICKBUF), e, n, k;
    DWORD nbuf = *(volatile DWORD *)(g_orig + RVA_NBUF);

    if (!cur || !kick || nbuf < 2 || nbuf > TRIDICD_LISTS)
        return 0;
    for (n = 0, e = g_tu_cur ? g_tu_cur : cur; e != cur && e && n <= nbuf; n++)
        e = *(volatile DWORD *)(e + 0x14);
    for (k = 0; kick != cur && kick && k <= nbuf; k++)
        kick = *(volatile DWORD *)(kick + 0x14);
    if (e != cur || kick != cur)
        return 0;
    g_tu_cur = cur;
    *running = g_tu.list + n - k - 1;
    return g_tu.list + n;                   /* po pełnym obrocie bez nas wyjdzie mniej: tylko ostrożniej */
}

/* Numer listy i ostatniej uruchomionej do g_tu; 0: nie wiadomo, więc następny strumień zacznie od nowa. */
static int texup_sync(void)
{
    DWORD running, list = tup_ring(&running);

    if (!list) {
        g_tu_lost = 1;
        return 0;
    }
    tu_lists(&g_tu, list, g_tu_lost);
    g_tu.running = running;
    g_tu_lost = 0;
    return 1;
}

/* Strumień cmd (od gry albo już po dp2_guard); walk: jego przegląd albo NULL. 1: przeszedł przez tu_stream i po oryginale
 * trzeba zawołać texup_after. */
static int texup_before(const D3DHAL_DRAWPRIMITIVES2DATA *d, BYTE *cmd, DWORD len, DP2WALK *walk)
{
    static DP2WALK own;
    ULONG_PTR c = d->dwhContext;
    TRIDEV_RING *ring = measure_ring();
    DWORD n0[TU_NCOUNT], b0 = g_tu.bytes;
    int i, n, events = ring && ring->events;

    for (i = 0; i < NCTX && g_ctx[i].h != c; i++)
        ;
    if (!c || i == NCTX || g_contexts != 1 || !g_tu_ok
        || (d->dwFlags & D3DHALDP2_EXECUTEBUFFER) || ctx_dw(c, CTX_RECORD) || !*(volatile DWORD *)(g_orig + RVA_LISTS)
        || (g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_NO_CMDLIST)) || !texup_sync()) {
        g_tu_lost = 1;
        return 0;
    }
    g_tu_ctx = c;
    if (events)
        for (i = 0; i < TU_NCOUNT; i++)
            n0[i] = g_tu.n[i];
    g_tu_wait = g_tu_copy = 0;
    i = (int)vertex_stride(d->dwVertexType);
    if (!walk)
        dp2_walk(cmd, len, (DWORD)i, walk = &own);
    n = tu_stream(&g_tu, &k_tup, (void *)c, cmd, len, (DWORD)i, walk);
    if (n > 0)
        g_tu_keep = 1;
    else if (!g_tu_keep && g_tu.list - g_tb_stamp > TB_QUIET)
        g_tu.active = 0;                    /* gra dawno nic nie wgrała przez Blt: nie śledzić tekstur do następnego razu */
    if (n > 0 && events) {
#define TUN(k) ((g_tu.n[k] - n0[k]) & 0xFF)
        DWORD us = (DWORD)(g_cyc_ms / 1000), w = g_tu_wait / us, k = g_tu_copy / us;
        measure_event(TRIDEV_T_TEXUP, (n > 255 ? 255 : (DWORD)n) | TUN(TU_COPIED) << 8 | TUN(TU_WAITED) << 16 | TUN(TU_DIRECT) << 24,
                      g_tu.bytes - b0, (w > 0xFFFF ? 0xFFFF : w) << 16 | (k > 0xFFFF ? 0xFFFF : k),
                      TUN(TU_BUSY) | TUN(TU_FORMAT) << 8 | ((TUN(TU_MANY) + TUN(TU_PALETTE)) & 0xFF) << 16 | TUN(TU_TIMEOUT) << 24);
    }
    return 1;
}

static void texup_after(void)
{
    DWORD running, list = tup_ring(&running);

    if (!list)
        g_tu_lost = 1;
    tu_done(&g_tu, list ? list : g_tu.list);
}

/* Cel rysowania z ContextCreate albo SetRenderTarget: do tekstury, po której rysujemy, nie kopiujemy sami. */
static void texup_target(const DDRAWI_DDRAWSURFACE_LCL *s)
{
    g_tu_ok = s && !(s->ddsCaps.dwCaps & DDSCAPS_TEXTURE);
    g_tu_lost = 1;
}

static void texblt_params(DWORD texup);

static void texup_params(void)
{
    DWORD mode = GetPrivateProfileIntA("new", "texup", 2, MODE_FILE);

    g_groups &= ~NEW_TEXUP;
    if (mode)
        g_groups |= NEW_TEXUP;
    tu_reset(&g_tu, mode);
    g_tu_cur = 0;
    g_tu_ctx = 0;
    g_tu_lost = 1;
    g_tu_keep = 0;
    g_tb_stamp = 0;
    texblt_params(mode);
}

/* ---------- texblt: tekstury wgrywane przez Blt bez zatrzymywania układu (texblt.h, docs/46 etap 2) ---------- */

/* Pula to obszar kolejki .drv (256 KB): przy kontekście D3D kolejka jest wyłączona, a DirectDraw o tym obszarze nie wie.
 * Wyjątkiem jest win2d, które włącza kolejkę przy kontekście w oknie, więc nigdy nie działają naraz (q_enable, tb_area). */
#define CTX_CHANGED   0x268u                /* != 0: przed następnym prymitywem oryginał wysyła zmieniony stan */
#define CTX_CHANGED_T 0x44u                 /* co się zmieniło w teksturach: bity 0-2 stopień, 3 zestaw */

static BYTE g_tb_ram[TB_PAGES * TB_PAGE] __attribute__((aligned(16)));
static DWORD g_tb_area;                     /* początek puli w pamięci karty albo 0 */
static void *g_tb_last;                     /* powierzchnia ostatnio wgrana procesorem: jej Blt jest skończony */

/* Jedyny kontekst D3D albo 0. */
static ULONG_PTR tb_ctx(void **lcl)
{
    int i;

    for (i = 0; i < NCTX && !g_ctx[i].h; i++)
        ;
    if (g_contexts < 1 || i == NCTX)
        return 0;
    *lcl = g_ctx[i].lcl;
    return g_ctx[i].h;
}

static DWORD tb_area(void)
{
    DWORD a = *(volatile DWORD *)(g_G - DGROUP_G + DGROUP_QAREA);

    if (!a || (a & 255) || a + Q_SIZE > FB_SIZE || g_q_d3d || (g56() & F56_PCI_LIST_OFF))
        return 0;
    return a;
}

static int tb_next(void *u)
{
    if (!tup_wait(u) || *(volatile DWORD *)(g_orig + RVA_KICKBUF) == *(volatile DWORD *)(g_orig + RVA_CURBUF))
        return 0;
    kick_start();
    return texup_sync();
}

static int tb_drain(void *u)
{
    DWORD n;

    if (*(volatile DWORD *)(g_orig + RVA_LISTS)) {
        kick_close();
        for (n = 0; n <= TRIDICD_LISTS && tb_next(u); n++)
            ;
    }
    return texup_sync() && g_tu.running + 1 == g_tu.list && tup_wait(u);
}

static void tb_move(void *u, uintptr_t e, uint8_t *bits)
{
    DWORD *q = (DWORD *)e, *t = (DWORD *)q[17];
    ULONG_PTR c = (ULONG_PTR)u;
    DWORD i;

    q[16] = t[0x44] = (DWORD)bits;
    t[0x0F] = (DWORD)bits - g_fb;
    for (i = 0; i < 3; i++)
        if (ctx_dw(c, CTX_TEX0 + i * 4) == e) {     /* ustawiona teraz: tak samo zaznacza to SetTexture oryginału */
            *(volatile DWORD *)(c + CTX_CHANGED) = 1;
            *(volatile DWORD *)(c + CTX_CHANGED_T) |= 1u << i | 8u;
        }
}

/* key zostaje ważny do DestroySurface, które woła tb_gone. */
static int tb_alive(void *u, uintptr_t e, void *key, uint8_t *home)
{
    const DDRAWI_DDRAWSURFACE_LCL *l = key;

    return l->lpGbl && (BYTE *)l->lpGbl->fpVidMem == home && !(l->dwFlags & DDRAWISURF_INVALID) && l->lpSurfMore
        && tup_entry(u, l->lpSurfMore->dwSurfaceHandle) == e;
}

static int pool_taken(void)
{
    return g_contexts && g_tb.nres;
}

static const TBOPS k_tb = { tb_next, tb_drain, tb_move, tb_alive };

static void tb_gone(void *key);

/* Przed wszystkim, co poza układem dotyka pamięci tekstury albo jej wpisu; NULL: wszystkie. */
static void tb_send_home(void *key)
{
    void *lcl;
    ULONG_PTR c;

    if (key && key == g_tb_last)
        g_tb_last = NULL;
    if (!g_tb.nres || (key && !tb_find(&g_tb, key)) || !(c = tb_ctx(&lcl)))
        return;
    if (g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_NO_CMDLIST)) {
        tb_gone(NULL);                      /* na ekranie DOS: układu nie ruszać, a powierzchnie i tak straciły treść */
        return;
    }
    texup_sync();
    tb_home(&g_tb, &g_tu, &k_tup, &k_tb, (void *)c, key);
}

/* Powierzchnia znika (NULL: wszystkie straciły pamięć): nic nie kopiować. */
static void tb_gone(void *key)
{
    void *lcl;
    ULONG_PTR c;

    if (!key || key == g_tb_last)
        g_tb_last = NULL;
    if (!g_tb.nres || (key && !tb_find(&g_tb, key)) || !(c = tb_ctx(&lcl)))
        return;
    if (texup_sync())
        tu_settle(&g_tu, &k_tup, (void *)c);
    tb_forget(&g_tb, &g_tu, &k_tb, (void *)c, key);
}

static void tb_open(void)
{
    g_tb_area = tb_area();
    tb_reset(&g_tb, g_tb_area ? (BYTE *)(g_fb + g_tb_area) : NULL, g_tb_ram, TB_PAGES, g_tu.list);
}

static void texblt_params(DWORD texup)
{
    int on = texup && g_orig && (g_groups & NEW_LOCK) && (g_groups & NEW_BLT)
             && GetPrivateProfileIntA("new", "texblt", 1, MODE_FILE);

    g_groups = (g_groups & ~NEW_TEXBLT) | (on ? NEW_TEXBLT : 0);
    g_tb_last = NULL;
    tb_open();
}

/* 1: same polecenia, które wolno czytać. */
static int dp2_commands(const D3DHAL_DRAWPRIMITIVES2DATA *d, DP2IN *in)
{
    ULONG_PTR c = d->dwhContext;
    LPDDRAWI_DDRAWSURFACE_LCL cs = d->lpDDCommands;
    int i;

    for (i = 0; i < NCTX && g_ctx[i].h != c; i++)
        ;
    if (!c || i == NCTX || !cs || !cs->lpGbl || !cs->lpGbl->fpVidMem || (d->dwFlags & D3DHALDP2_EXECUTEBUFFER)
        || ctx_dw(c, CTX_RECORD))
        return 0;
    in->stride = vertex_stride(d->dwVertexType);
    in->cmd = (const BYTE *)cs->lpGbl->fpVidMem + d->dwCommandOffset;
    in->len = d->dwCommandLength;
    in->vtx = NULL;
    in->nvtx = 0;
    return 1;
}

/* 1: po dp2_commands także wierzchołki przekształcone (XYZRHW), które wolno czytać. */
static int dp2_input(const D3DHAL_DRAWPRIMITIVES2DATA *d, DP2IN *in)
{
    LPDDRAWI_DDRAWSURFACE_LCL vs = d->lpDDVertex;

    if (!vs || !in->stride)
        return 0;
    if (d->dwFlags & D3DHALDP2_USERMEMVERTICES) {
        in->vtx = (const BYTE *)d->lpVertices + d->dwVertexOffset;
    } else {
        /* Odczyt procesorem z pamięci karty albo AGP kosztowałby więcej niż mieszanie. */
        if (!vs->lpGbl || !vs->lpGbl->fpVidMem
            || (vs->ddsCaps.dwCaps & (DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM)))
            return 0;
        in->vtx = (const BYTE *)vs->lpGbl->fpVidMem + d->dwVertexOffset;
    }
    in->nvtx = d->dwVertexLength;
    return 1;
}

static void blend_state(ULONG_PTR c, DP2STATE *s)
{
    s->tex = ctx_dw(c, CTX_TEX0) != 0;
    s->tss_tex = ctx_dw(c, CTX_TSS0(D3DTSS_TEXTUREMAP));
    s->colorop = ctx_dw(c, CTX_TSS0(D3DTSS_COLOROP));
    s->rs_tex = ctx_dw(c, CTX_RS(D3DRENDERSTATE_TEXTUREHANDLE));
    s->mapblend = ctx_dw(c, CTX_RS(D3DRENDERSTATE_TEXTUREMAPBLEND));
    s->blend = ctx_dw(c, CTX_RS(D3DRENDERSTATE_ALPHABLENDENABLE));
    s->dither = ctx_dw(c, CTX_RS(D3DRENDERSTATE_DITHERENABLE));
    s->src = ctx_dw(c, CTX_RS(D3DRENDERSTATE_SRCBLEND));
    s->dst = ctx_dw(c, CTX_RS(D3DRENDERSTATE_DESTBLEND));
    s->edge = ctx_dw(c, CTX_RS(D3DRENDERSTATE_EDGEANTIALIAS));
    s->zwrite = ctx_dw(c, CTX_RS(D3DRENDERSTATE_ZWRITEENABLE));
    s->stencil = ctx_dw(c, CTX_RS(D3DRENDERSTATE_STENCILENABLE));
    s->atest = ctx_dw(c, CTX_RS(D3DRENDERSTATE_ALPHATESTENABLE));
    s->aref = ctx_dw(c, CTX_RS(D3DRENDERSTATE_ALPHAREF));
    s->afunc = ctx_dw(c, CTX_RS(D3DRENDERSTATE_ALPHAFUNC));
}

/* Które z poprawek what (DP2_OPAQUE, DP2_ZERO, DP2_TEX) stan kontekstu (s: po blend_state) dopuszcza. Zapamiętane stany muszą
 * zgadzać się z tym, co oryginał wpisze do układu: przywracamy je z pamięci, więc inaczej wyszedłby inny stan niż przed wstawką. */
static uint32_t blend_input(const D3DHAL_DRAWPRIMITIVES2DATA *d, DP2IN *in, DP2STATE *s, uint32_t what)
{
    ULONG_PTR c = d->dwhContext;
    DWORD en = ctx_dw(c, CTX_3DEN), at = ctx_dw(c, CTX_ATEST);

    if (what & DP2_TEX) {
        s->handle = tup_bound((void *)c, 0);
        s->alphaop = ctx_dw(c, CTX_TSS(0, D3DTSS_ALPHAOP));
        s->aarg1 = ctx_dw(c, CTX_TSS(0, D3DTSS_ALPHAARG1));
        s->aarg2 = ctx_dw(c, CTX_TSS(0, D3DTSS_ALPHAARG2));
        s->next = ctx_dw(c, CTX_TSS(1, D3DTSS_COLOROP));
        s->border = ctx_dw(c, CTX_ADDR0) & 0xC000;
        s->known = s->mixed = 0;
        in->full = ta_full;
        in->u = (void *)c;
    }
    if ((en & 3) != ((s->dither != 0) | (DWORD)(s->blend != 0) << 1))
        return 0;
    if (!(d->dwVertexType & D3DFVF_DIFFUSE))
        what &= ~(DP2_OPAQUE | DP2_TEX);
    if ((ctx_dw(c, CTX_APPFLAGS) & 0x20) || ctx_dw(c, CTX_FSAA)
        || (en & 0x88000) != ((DWORD)(s->atest != 0) << 15 | (DWORD)(s->zwrite != 0) << 19)
        || (ctx_dw(c, CTX_STEN) >> 8 & 1) != (s->stencil != 0)
        || at >> 29 != ((s->afunc - 1) & 7) || (at >> 16 & 0xFF) != s->aref)
        what &= ~DP2_ZERO;
    return what;
}

/* Czy w tym wywołaniu może być para współczynników dla blendfix. seen: przegląd strumienia z dp2_guard, o ile się udał. */
static int fix_wanted(ULONG_PTR c, const DP2IN *in, const DP2WALK *seen)
{
    static DP2WALK own;

    if (seen->flags == ~0u && !dp2_walk(in->cmd, in->len, in->stride, &own))
        return 0;
    return dp2_screen(in->cmd, seen->flags == ~0u ? &own : seen, ctx_dw(c, CTX_RS(D3DRENDERSTATE_SRCBLEND)),
                      ctx_dw(c, CTX_RS(D3DRENDERSTATE_DESTBLEND)));
}

/* Wynik k przejścia z DP2_SCREEN. 1: strumień zmieniony. */
static int fix_count(int k, const DP2OUT *o)
{
    g_fix_failed += k < 0;
    if (k != DP2_CHANGED)
        return 0;
    g_fix_calls += o->sprims != 0;
    g_fix_prims += o->sprims;
    return 1;
}

/* Wynik dp2_guard dla wywołania, w którym dp2_scan znalazł coś poza zakresem albo strumienia nie zrozumiał. */
static int guard_input(const D3DHAL_DRAWPRIMITIVES2DATA *d, const DP2IN *in, int seen, DP2OUT *out)
{
    DWORD fvf = d->dwVertexType;
    int k = seen;

    if (k > 0)
        k = dp2_guard(in, (fvf & D3DFVF_DIFFUSE ? 1 : 0) + (fvf & D3DFVF_SPECULAR ? 1 : 0),
                      ctx_dw(d->dwhContext, CTX_RS(D3DRENDERSTATE_SHADEMODE)) == D3DSHADE_FLAT, g_dp2_buf, DP2_BUF, out);
    g_guard_calls++;
    if (k == DP2_CHANGED)
        g_guard_tris += out->tris;
    else
        g_guard_failed++;
    return k;
}

/* Wierzchołki tuż za lewą i górną krawędzią ekranu trafiają w nią (dp2_edge). Bufory runtime'u i bufory wierzchołków zmieniamy na
 * miejscu, bo gra i tak nie odróżni zera od ułamka piksela. Zwykła pamięć gry może być tylko do odczytu, więc oryginał dostaje
 * kopię. 1: d wskazuje kopię i po oryginale trzeba przywrócić lpVertices i dwVertexOffset. */
static int edge_fix(D3DHAL_DRAWPRIMITIVES2DATA *d, DP2IN *in)
{
    int copy = (d->dwFlags & D3DHALDP2_USERMEMVERTICES) != 0;

    if (copy) {
        if (in->nvtx > DP2_BUF / in->stride) {
            g_edge_failed++;
            return 0;
        }
        memcpy(g_edge_buf, in->vtx, in->nvtx * in->stride);
        in->vtx = g_edge_buf;
        d->lpVertices = g_edge_buf;
        d->dwVertexOffset = 0;
    }
    g_edge_n += dp2_edge(in);
    g_edge_calls++;
    return copy;
}

/* 1: w tym kontekście wolno usuwać puste trójkąty (empty.h). Granicą jest rozmiar powierzchni celu: poza nią nic nie widać bez
 * względu na widok. Przy antyaliasingu sceny układ rysuje w innych współrzędnych. */
#define CTX_TARGET   0xCu                   /* -> wpis powierzchni celu: szerokość w dwordzie 4, wysokość w 5 */

static int empty_input(ULONG_PTR c, EMPTYIN *e)
{
    DWORD t = ctx_dw(c, CTX_TARGET);

    if (!t || ctx_dw(c, CTX_FSAA) || ctx_dw(c, CTX_RS(D3DRENDERSTATE_ANTIALIAS)) || ctx_dw(c, CTX_RS(D3DRENDERSTATE_EDGEANTIALIAS))
        || ctx_dw(c, CTX_RS(D3DRENDERSTATE_FILLMODE)) != D3DFILL_SOLID)
        return 0;
    e->w = ((const DWORD *)t)[4];
    e->h = ((const DWORD *)t)[5];
    e->solid = 1;
    return 1;
}

/* Oryginał dostaje poprawioną kopię poleceń: samo przesunięcie względem ich powierzchni. Po
 * powrocie pola są jak przed wywołaniem, a dwErrorOffset wskazuje polecenie w strumieniu gry. */
static DWORD dp2_body(void *data, CB1 orig)
{
    D3DHAL_DRAWPRIMITIVES2DATA *d = data;
    static DP2OUT out, again;               /* again: blendfix na strumieniu z dp2_guard */
    const DP2OUT *last = &out;
    DP2STATE s;
    DP2IN in, whole;
    EMPTYIN screen;
    EMPTYOUT thin = { 0 };                  /* cmd != 0: strumień whole bez pustych trójkątów */
    const BYTE *cmd;
    DWORD r, off, len, at, n;
    uint32_t what = (g_groups & NEW_OPAQUE ? DP2_OPAQUE : 0) | (g_groups & NEW_ALPHAZERO ? DP2_ZERO : 0)
                    | (g_groups & NEW_TEXOPAQUE ? DP2_TEX : 0);
    int k = DP2_SAME, commands, input, fix, cut, up = 0, moved = 0, seen = DP2_UNKNOWN, drop;
    LPVOID verts = d->lpVertices;
    DWORD vofs = d->dwVertexOffset;

    new_before_orig();
    if (!(g_groups & (NEW_BLEND | NEW_GUARD | NEW_TEXUP | NEW_BLENDFIX | NEW_EDGEFIX | NEW_DROPEMPTY)))
        return orig(data);
    if (InterlockedExchange((LONG *)&g_dp2_lock, 1)) {
        g_tu_lost = 1;
        ta_reset(&g_ta);
        return orig(data);
    }
    g_dp2_n++;
    g_ta_stream++;
    if (what && g_dp2_gated && !dp2_gate_call(&g_dp2_gate))
        what = 0;
    drop = (g_groups & NEW_DROPEMPTY) && (!g_dp2_gated || dp2_gate_call(&g_empty_gate));
    commands = (what || drop || (g_groups & (NEW_GUARD | NEW_BLENDFIX | NEW_EDGEFIX))) && dp2_commands(d, &in);
    input = commands && (what || drop || (g_groups & (NEW_GUARD | NEW_EDGEFIX))) && dp2_input(d, &in);
    out.w.flags = ~0u;
    if (input && (drop || (g_groups & (NEW_GUARD | NEW_EDGEFIX)))) {
        seen = dp2_scan(&in, &out.w);
        if (seen > 0 && (seen & DP2_EDGE) && (g_groups & NEW_EDGEFIX))
            moved = edge_fix(d, &in);
        if (seen != DP2_SAME && seen != DP2_EDGE && (g_groups & NEW_GUARD))
            k = guard_input(d, &in, seen, &out);
    }
    if ((cut = k) != DP2_SAME)
        what = 0;
    fix = commands && (g_groups & NEW_BLENDFIX) && fix_wanted(d->dwhContext, &in, &out.w);
    /* Dopóki gra nie dogrywa tekstur, wystarcza przegląd z dp2_guard. Bez niego (~0) trzeba zrobić własny. */
    if ((g_groups & NEW_TEXUP) && (g_tu.active || (out.w.flags & DP2_COPY))) {
        LPDDRAWI_DDRAWSURFACE_LCL cs = d->lpDDCommands;
        if (cut == DP2_CHANGED)
            up = texup_before(d, out.cmd, out.len, NULL);
        else if (cs && cs->lpGbl && cs->lpGbl->fpVidMem)
            up = texup_before(d, (BYTE *)cs->lpGbl->fpVidMem + d->dwCommandOffset, d->dwCommandLength,
                              out.w.flags == ~0u ? NULL : &out.w);
        else
            g_tu_lost = 1;
    }
    if (!up && (g_groups & NEW_TEXOPAQUE) && (out.w.flags & DP2_COPY))
        ta_unseen(d);
    /* Po texup, który patrzy na strumień gry, i przed zmianami stanu, bo krótszy strumień to mniej pracy. */
    if (drop && cut == DP2_SAME && seen >= 0 && !(seen & DP2_OFF) && empty_input(d->dwhContext, &screen)) {
        if (empty_drop(&in, &screen, &out.w, g_empty_buf, DP2_BUF, &thin) == DP2_CHANGED) {
            whole = in;
            in.cmd = thin.cmd;
            in.len = thin.len;
            g_empty_calls++;
            g_empty_tris += thin.tris;
        } else {
            thin.cmd = NULL;
        }
        g_empty_seen += thin.seen;
        dp2_gate_px(&g_empty_gate, empty_worth(&thin), 0);
    }
    /* Przycięte wywołanie (rzadkie) nie jest odchudzane z mieszania. */
    if (cut != DP2_CHANGED && (what || fix)) {
        if (input || fix)
            blend_state(d->dwhContext, &s);
        if (what && !(input && (what = blend_input(d, &in, &s, what)))) {
            g_dp2_skipped++;
            what = 0;
        }
        if (what || fix) {
            k = dp2_blend(&in, &s, what | (fix ? DP2_SCREEN : 0), g_dp2_buf, DP2_BUF, &out);
            if (k < 0 && what) {
                g_dp2_unknown++;
                if (fix)                    /* zbyt gęste zmiany dla oszczędzania nie mogą zepsuć poprawki obrazu */
                    k = dp2_blend(&in, &s, DP2_SCREEN, g_dp2_buf, DP2_BUF, &out);
            }
            if (fix)
                fix_count(k, &out);
            if (k == DP2_CHANGED) {
                g_dp2_changed++;
                g_dp2_prims += out.prims;
                g_dp2_tprims += out.tprims;
                g_dp2_tris += out.tris;
                g_dp2_ins += out.nins;
                g_dp2_zcalls += out.zprims != 0;
                g_dp2_zprims += out.zprims;
                dp2_gate_px(&g_dp2_gate, out.px, out.zpx);
            }
        }
    }
    if (cut == DP2_CHANGED && fix) {
        in.cmd = out.cmd;
        in.len = out.len;
        blend_state(d->dwhContext, &s);
        if (fix_count(dp2_blend(&in, &s, DP2_SCREEN, g_fix_buf, DP2_BUF, &again), &again))
            last = &again;
    }
    if (k != DP2_CHANGED && !thin.cmd) {
        r = orig(data);
        if (up)
            texup_after();
        if (moved) {
            d->lpVertices = verts;
            d->dwVertexOffset = vofs;
        }
        InterlockedExchange((LONG *)&g_dp2_lock, 0);
        return r;
    }
    off = d->dwCommandOffset;
    len = d->dwCommandLength;
    cmd = k == DP2_CHANGED ? last->cmd : thin.cmd;
    n = k == DP2_CHANGED ? last->len : thin.len;
    d->dwCommandOffset = (DWORD)cmd - (DWORD)d->lpDDCommands->lpGbl->fpVidMem;
    d->dwCommandLength = n;
    r = orig(data);
    if (up)
        texup_after();
    at = d->dwErrorOffset - d->dwCommandOffset;
    if (d->ddrval != DD_OK && at < n) {
        if (k == DP2_CHANGED && last == &again)
            at = dp2_src_offset(&again, at);
        if (k == DP2_CHANGED)
            at = dp2_src_offset(&out, at);
        if (thin.cmd)
            at = empty_src_offset(&whole, &screen, &out.w, g_empty_buf, DP2_BUF, at);
        d->dwErrorOffset = off + (at < len ? at : len);     /* po guard strumień bywa dłuższy niż u gry */
    }
    d->dwCommandOffset = off;
    d->dwCommandLength = len;
    if (moved) {
        d->lpVertices = verts;
        d->dwVertexOffset = vofs;
    }
    InterlockedExchange((LONG *)&g_dp2_lock, 0);
    return r;
}

static DWORD impl_dp2(void *data, CB1 orig)
{
    DWORD t0 = 0, r;
    int had = kick_before(&t0);

    r = dp2_body(data, orig);
    kick_after(KICK_DRAW, had, t0);
    kick(0);                                /* po texup_after: dziennik texup zna już numer listy */
    return r;
}

/* Clear, Clear2 poza strumieniem: silnik 2D w tej samej liście co rysowanie. */
static DWORD impl_clear(void *data, CB1 orig)
{
    DWORD t0 = 0, r;
    int had = kick_before(&t0);

    new_before_orig();
    if ((g_groups & NEW_TEXUP) && g_tu.active && !g_tu_lost && texup_sync())
        tu_2d(&g_tu);
    r = orig(data);
    kick_after(KICK_DRAW, had, t0);
    kick(0);
    return r;
}

static DWORD impl_set_target(void *data, CB1 orig)
{
    D3DHAL_SETRENDERTARGETDATA *d = data;

    new_before_orig();
    tb_send_home(d->lpDDSLcl);
    texup_target(d->lpDDSLcl);
    return orig(data);
}

/* Układ wg DDK; nagłówek Wine nie ma pełnej struktury. */
typedef struct CSEXDATA {
    DWORD dwFlags;
    void *lpDDLcl;
    LPDDRAWI_DDRAWSURFACE_LCL lpDDSLcl;
    HRESULT ddRVal;
} CSEXDATA;

/* Jedyne miejsce, w którym oryginał tworzy, zmienia i usuwa wpisy tekstur (poza DestroyDDLocal). */
static DWORD impl_create_surface_ex(void *data, CB1 orig)
{
    CSEXDATA *d = data;
    DWORD r;
    int i;

    new_before_orig();
    tb_send_home(d->lpDDSLcl);              /* oryginał zbuduje wpis od nowa z adresu powierzchni */
    if ((g_groups & NEW_TEXUP) && g_tu.active && !g_tu_lost) {
        for (i = 0; i < NCTX && g_ctx[i].h != g_tu_ctx; i++)
            ;
        if (i == NCTX || g_contexts != 1)
            g_tu_lost = 1;
        else if (d->lpDDLcl == g_ctx[i].lcl && texup_sync())    /* inny obiekt DirectDraw ma osobną tablicę */
            tu_settle(&g_tu, &k_tup, (void *)g_tu_ctx);
    }
    r = orig(data);
    g_tu.gen++;
    return r;
}

static DWORD impl_context_create(void *data, CB1 orig)
{
    D3DHAL_CONTEXTCREATEDATA *d = data;
    DWORD r;

    orig_handoff();
    tb_send_home(NULL);                     /* przy dwóch kontekstach texblt nie działa */
    if (!g_contexts) {
        g_win2d = GetPrivateProfileIntA("new", "win2d", 1, MODE_FILE) != 0;
        g_maxq = GetPrivateProfileIntA("new", "maxq", 2, MODE_FILE);
        kick_params();
        opaque_params();
        if (!g_pending)
            q_params();
    }
    if (g_flip_pending && !flip_done())
        eng_wait(R_STATUS, ST_FLIP_DONE, ST_FLIP_DONE, 50);
    if (!g_contexts) {
        q_disable();                        /* listy oryginału bez naszej kolejki */
        orig_mmio(0);                       /* ContextCreate oryginału sam sprawdza ten bit */
    }
    r = orig(data);
    if (r == DDHAL_DRIVER_HANDLED && d->ddrval == DD_OK) {
        __atomic_add_fetch(&g_contexts, 1, __ATOMIC_RELAXED);
        ctx_note(d->dwhContext, d->lpDDLcl);
        texup_target(d->lpDDSLcl);
        if (g_icd) {
            g_icd->d3d_contexts = g_contexts;
            g_icd->list_free = 0;           /* pierścień należy teraz do oryginału */
            g_icd->list_gen++;
        }
        /* E1: oryginał uznaje kontekst za pełnoekranowy (pole +0x284 jego kontekstu, uchwyt
         * w dwhContext), gdy cel ma rozmiar ekranu; wtedy Clear, EndScene i Blt na ekran nie
         * opróżniają list. W oknie Blt na ekran trafia do tej samej listy co rysowanie, a Lock
         * i GDI i tak czekają na koniec list, więc kolejność zostaje (docs/06). */
        g_window_flag = NULL;
        if (d->dwhContext && !*(DWORD *)(d->dwhContext + CTX_FULLSCREEN)) {
            if (g_groups & NEW_E1)
                *(DWORD *)(d->dwhContext + CTX_FULLSCREEN) = 1;
            else if (g_contexts == 1) {
                g_window_pid = GetCurrentProcessId();
                g_window_flag = (DWORD *)(d->dwhContext + CTX_FULLSCREEN);
            }
        }
    } else if (!g_contexts)
        orig_mmio(1);
    return r;
}

/* Oryginał opróżnia w ContextDestroy cały swój pierścień list (docs/06), więc po ostatnim
 * kontekście wolno go przełączyć z powrotem na MMIO. */
static DWORD impl_context_destroy(void *data, CB1 orig)
{
    D3DHAL_CONTEXTDESTROYDATA *d = data;
    DWORD r;

    orig_handoff();                         /* oryginał opróżnia w nim swoje listy */
    tb_send_home(NULL);
    opaque_event();
    g_window_flag = NULL;
    r = orig(data);
    if (r == DDHAL_DRIVER_HANDLED && d->ddrval == DD_OK)
        ctx_forget(d->dwhContext);
    if (r == DDHAL_DRIVER_HANDLED && d->ddrval == DD_OK && g_contexts > 0
        && !__atomic_sub_fetch(&g_contexts, 1, __ATOMIC_RELAXED)) {
        orig_mmio(1);
        icd_lists();                        /* pierścień oryginału znowu pusty */
    }
    if (g_icd)
        g_icd->d3d_contexts = g_contexts;
    return r;
}

/* W ddrawi.h z mingw-w64 tylko deklaracja; pola według DDK DirectX 7. */
typedef struct TridDestroyDDLocal {
    DWORD dwFlags;
    LPDDRAWI_DIRECTDRAW_LCL pDDLcl;
    HRESULT ddRVal;
} TridDestroyDDLocal;

/* Sprzątanie po procesie: konteksty tego obiektu DirectDraw, których nikt nie zniszczył,
 * zdejmujemy z licznika. Oryginał w tym callbacku zwalnia tylko tablicę uchwytów powierzchni;
 * kontekstów nie niszczy i nie gasi bitów 6 i 28 G+0x5A, co robi wyłącznie ContextDestroy.
 * Gdy to były ostatnie konteksty:
 *  - oryginał wraca na MMIO tylko przy pustym pierścieniu list, jak po ContextDestroy;
 *  - gasimy G+0x5A bity 6 i 28, jak ContextDestroy oryginału przy pustej tablicy. Bez tego po
 *    zabitym procesie z D3D (Tibia, przerwany test) bit 6 zostawał do restartu Windows, a Quake 3
 *    w pełnym ekranie 16 bpp był o połowę za ciemny: przy r_overBrightBits 1 rysuje ciemniej
 *    i rozjaśnia rampą gammy, której .drv przy tym bicie nie włącza (docs/09).
 * Pamięć osieroconych kontekstów oryginału zostaje (ContextDestroy sięgałby do tablic
 * powierzchni, które DirectDraw już zwolnił). */
static DWORD impl_destroy_ddlocal(void *data, CB1 orig)
{
    TridDestroyDDLocal *d = data;
    DWORD r;
    LONG n = 0;
    int i;

    orig_handoff();
    /* Zabity proces: powierzchni może już nie być, a tablicę wpisów zwolni zaraz oryginał. */
    for (i = 0; i < NCTX; i++)
        if (g_tb.nres && g_ctx[i].h && g_ctx[i].lcl == d->pDDLcl) {
            texup_sync();
            tb_open();
            g_tb_last = NULL;
        }
    r = orig(data);
    for (i = 0; i < NCTX; i++)
        if (g_ctx[i].h && g_ctx[i].lcl == d->pDDLcl) {
            if (g_window_flag == (DWORD *)(g_ctx[i].h + CTX_FULLSCREEN))
                g_window_flag = NULL;
            g_ctx[i].h = 0;
            n++;
        }
    if (n) {
        g_contexts = g_contexts > n ? g_contexts - n : 0;
        if (!g_contexts) {
            if (orig_ring_empty())
                orig_mmio(1);
            icd_lists();
            *(volatile DWORD *)(g_G + G_FLAGS5A) &= ~(F5A_D3D_CTX | F5A_LITHTECH);
        }
        if (g_icd)
            g_icd->d3d_contexts = g_contexts;
    }
    return r;
}

/* ---------- powierzchnie ---------- */

/* Kod 0x2124[15:8] odczytany po Blt oryginału (DDACCEL). Tylko
 * powierzchnie w formacie ekranu. Nie konwertujemy palet ani masek. */
static int display_format(const DDPIXELFORMAT *pf)
{
    if (pf->dwFlags & (DDPF_FOURCC | DDPF_ZBUFFER | DDPF_ALPHAPIXELS | DDPF_YUV))
        return -1;
    if (pf->dwRGBBitCount == 8 && (pf->dwFlags & DDPF_PALETTEINDEXED8))
        return 0;
    if (!(pf->dwFlags & DDPF_RGB))
        return -1;
    return pf->dwRGBBitCount == 16 ? 1 : pf->dwRGBBitCount == 32 ? 2 : -1;
}

static int surf_reg(LPDDRAWI_DIRECTDRAW_GBL dd, LPDDRAWI_DDRAWSURFACE_LCL l, DWORD *reg)
{
    LPDDRAWI_DDRAWSURFACE_GBL g;
    DWORD caps, off;
    LONG pitch;

    if (!dd || !l || !(g = l->lpGbl))
        return 0;
    caps = l->ddsCaps.dwCaps;
    if (caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_NONLOCALVIDMEM | DDSCAPS_TEXTURE
                | DDSCAPS_ZBUFFER | DDSCAPS_OVERLAY | DDSCAPS_EXECUTEBUFFER))
        return 0;
    const DDPIXELFORMAT *screen = &dd->vmiData.ddpfDisplay;
    int fmt = display_format(screen);
    if (fmt < 0)
        return 0;
    if (l->dwFlags & DDRAWISURF_HASPIXELFORMAT) {
        const DDPIXELFORMAT *pf = &g->ddpfSurface;
        if (display_format(pf) != fmt || (fmt && (pf->dwRBitMask != screen->dwRBitMask
            || pf->dwGBitMask != screen->dwGBitMask || pf->dwBBitMask != screen->dwBBitMask)))
            return 0;
    }
    off = (DWORD)g->fpVidMem - g_fb;
    pitch = g->lPitch;
    if (off >= FB_SIZE || (off & 15) || pitch <= 0 || (pitch & 15) || pitch > 0x3FF0)
        return 0;
    *reg = off >> 4 | (DWORD)pitch >> 4 << 22;
    return 1;
}

static int rect_ok(const RECTL *r, DWORD *w, DWORD *h)
{
    if (r->left < 0 || r->top < 0 || r->right <= r->left || r->bottom <= r->top
        || r->right > 0x7FFF || r->bottom > 0x7FFF)
        return 0;
    *w = (DWORD)(r->right - r->left);
    *h = (DWORD)(r->bottom - r->top);
    return 1;
}

static DWORD vid(LPDDRAWI_DDRAWSURFACE_LCL l)
{
    return (DWORD)l->lpGbl->fpVidMem;
}

/* Nakładka albo FourCC (m.in. powierzchnie kompensacji ruchu): zostają w oryginale. */
static int special(LPDDRAWI_DDRAWSURFACE_LCL l)
{
    return (l->ddsCaps.dwCaps & DDSCAPS_OVERLAY)
        || ((l->dwFlags & DDRAWISURF_HASPIXELFORMAT)
            && (l->lpGbl->ddpfSurface.dwFlags & DDPF_FOURCC));
}

/* Powierzchnia z łańcucha Flip albo ekran: jej dostęp może zależeć od oczekującego Flipa. */
static int flippable(LPDDRAWI_DDRAWSURFACE_LCL l)
{
    return (l->ddsCaps.dwCaps & (DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER
                                 | DDSCAPS_BACKBUFFER)) != 0;
}

/* ---------- N1a: Blt, Lock, GetBltStatus ---------- */

#define BLT_FILL_FLAGS (DDBLT_COLORFILL | DDBLT_WAIT | DDBLT_ASYNC)
#define BLT_COPY_FLAGS (DDBLT_ROP | DDBLT_WAIT | DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE \
                        | DDBLT_KEYDESTOVERRIDE)
#define FL_COPY   0x0004u                   /* 0x2128: kopia */
#define FL_SKEY   0x1000u                   /* 0x2128: pomiń piksele źródła równe kluczowi */
#define FL_FILL   0x4000u                   /* 0x2128: wypełnienie */
#define FL_DKEY   0x10000u                  /* 0x2128: pisz tylko tam, gdzie cel równy kluczowi */

/* ROP3 bez pędzla. Na wejściu pełna wartość Win32, do układu
 * trafia bajt z bitów 16–23. */
static const DWORD extra_rops[] = {
    SRCAND, SRCPAINT, SRCINVERT, NOTSRCCOPY, MERGEPAINT, SRCERASE, NOTSRCERASE
};

static int copy_rop(DWORD rop)
{
    if (rop == SRCCOPY_ROP)
        return 1;
    for (unsigned i = 0; i < sizeof extra_rops / sizeof extra_rops[0]; i++)
        if (rop == extra_rops[i])
            return 1;
    return 0;
}

static DWORD key_reg(DWORD key, DWORD fmt)
{
    if (!fmt)
        return (key & 255) * 0x01010101u;
    if (fmt == 1)
        return (key & 65535) * 0x10001u;
    return key;
}

static DWORD blt_native(void *data, CB1 orig, DWORD *repeat)
{
    DDHAL_BLTDATA *b = data;
    DWORD f = b->dwFlags, dst, src = 0, w, h, sw, sh, cost;
    int fill;

    int win2d = 0;

    if (b->IsClipped)
        return call_orig(orig, data);
    if (g_contexts) {
        /* Pierścień oryginału niepusty: ten Blt robi oryginał (w oknie opróżnia wtedy
         * listy do końca), następne już nasz kod. */
        if (!win2d_allowed() || !win2d_ready())
            return call_orig(orig, data);
        win2d = 1;
    }
    if (g56() & (F56_BACKGROUND | F56_VGA_DOS)) {
        b->ddRVal = DD_OK;                  /* jak oryginał: bez dostępu do układu nic nie robi */
        return DDHAL_DRIVER_HANDLED;
    }
    if (!surf_reg(b->lpDD, b->lpDDDestSurface, &dst) || !rect_ok(&b->rDest, &w, &h))
        return call_orig(orig, data);
    if ((f & DDBLT_COLORFILL) && !(f & ~BLT_FILL_FLAGS)) {
        fill = 1;
    } else if ((f & DDBLT_ROP) && !(f & ~BLT_COPY_FLAGS) && copy_rop(b->bltFX.dwROP)
               && surf_reg(b->lpDD, b->lpDDSrcSurface, &src) && rect_ok(&b->rSrc, &sw, &sh)
               && sw == w && sh == h) {
        fill = 0;
    } else {
        return call_orig(orig, data);
    }
    /* Cel to bufor, który Flip właśnie zdejmuje z ekranu: rysować dopiero, gdy zejdzie. Przy
     * naszym Flipie wiemy który; przy Flipie oryginału (grupa flip wyłączona) czeka każdy
     * bufor łańcucha, póki zmiana początku obrazu nie weszła. */
    if ((g_flip_pending ? vid(b->lpDDDestSurface) == g_flip_old
                        : !(g_groups & NEW_FLIP) && flippable(b->lpDDDestSurface))
        && !flip_done()) {
        if (!(f & DDBLT_WAIT)) {
            b->ddRVal = DDERR_WASSTILLDRAWING;
            return DDHAL_DRIVER_HANDLED;
        }
        eng_wait(R_STATUS, ST_FLIP_DONE, ST_FLIP_DONE, 50);
    }
    /* Z kolejką zapisujemy od razu (do Q_MAX_COST pracy); bez niej najpierw bezczynność
     * i przy okazji próba włączenia kolejki na następne operacje. */
    DWORD fmt = display_format(&b->lpDD->vmiData.ddpfDisplay);
    DWORD mask = 0xffffffffu >> (32 - (8u << fmt));
    cost = op_cost(w, h, (fill ? 1 : 3) * (fmt == 2 ? 2 : 1), win2d);
    if (g_pending && g_q_cost + cost > g_q_max && q_on())
        q_room(cost);
    if (g_pending && g_q_cost + cost <= g_q_max && q_on()) {
        ;
    } else {
        if (eng_ready()) {
            /* Silnik nie wrócił do bezczynności: bez DDBLT_WAIT wraca to do wywołującego,
             * z WAIT czeka i obsługuje oryginał (ma własny limit i reset silnika). */
            if (!(f & DDBLT_WAIT)) {
                b->ddRVal = DDERR_WASSTILLDRAWING;
                return DDHAL_DRIVER_HANDLED;
            }
            return call_orig(orig, data);
        }
        if (!q_on())
            q_enable(b->lpDD, win2d);
    }
    DWORD w0 = g_wr_count;
    eng_enter();
    DWORD cmd = cmd_extra() | fmt << 8;
    wr(R_DST, dst);
    wr(R_DSTXY, (DWORD)b->rDest.left << 16 | (DWORD)b->rDest.top);
    wr(R_SIZE, w << 16 | h);
    if (fill) {
        wr(R_FG, b->bltFX.dwFillColor & mask);
        wr(R_BG, mask);
        wr(R_FLAGS, FL_FILL);
        wr(R_CMD, 0xF0000000u | cmd | 2u);
        if (win2d)
            d3d_repeat(0xF0000000u | cmd | 2u);
    } else {
        DWORD fl = FL_COPY;
        wr(R_SRC, src);
        wr(R_SRCXY, (DWORD)b->rSrc.left << 16 | (DWORD)b->rSrc.top);
        /* Klucze: liczy się dolna granica zakresu, jak w oryginale (górnej układ nie bierze). */
        if (f & DDBLT_KEYSRCOVERRIDE) {
            wr(R_SKEY, key_reg(b->bltFX.ddckSrcColorkey.dwColorSpaceLowValue, fmt));
            fl |= FL_SKEY;
        }
        if (f & DDBLT_KEYDESTOVERRIDE) {
            wr(R_DKEY, key_reg(b->bltFX.ddckDestColorkey.dwColorSpaceLowValue, fmt));
            fl |= FL_DKEY;
        }
        wr(R_FLAGS, fl);
        cmd |= ((b->bltFX.dwROP & 0xff0000u) << 8) | 1u;
        wr(R_CMD, cmd);
        if (win2d)
            d3d_repeat(cmd);
        if (repeat && q_on())
            *repeat = cmd;
    }
    eng_leave();
    q_note(g_wr_count - w0, cost);
    busy_add(vid(b->lpDDDestSurface));
    if (!fill)
        busy_add(vid(b->lpDDSrcSurface));
    g_q_cost += cost;
    g_pending = 1;
    b->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

/* DirectDraw emuluje zmianę rozmiaru przez Lock obu powierzchni. Odczyt
 * VRAM na CPU jest bardzo wolny. Przy skalowaniu kopiujemy
 * silnikiem 2D całe pasy o takim samym przesunięciu próbek. */
static LPDDHALSURFCB_BLT g_hel_blt;
static W16LOCK g_blt_lock;

static int can_scale(DDHAL_BLTDATA *b)
{
    DWORD w, h, sw, sh, reg;

    DWORD keys = b->dwFlags & (DDBLT_KEYSRCOVERRIDE | DDBLT_KEYDESTOVERRIDE);
    if (keys) {
        const DDCOLORKEY *key = keys == DDBLT_KEYSRCOVERRIDE ?
            &b->bltFX.ddckSrcColorkey : &b->bltFX.ddckDestColorkey;
        if (keys == (DDBLT_KEYSRCOVERRIDE | DDBLT_KEYDESTOVERRIDE)
            || key->dwColorSpaceLowValue != key->dwColorSpaceHighValue)
            return 0;
    }
    return !b->IsClipped && (b->dwFlags & ~keys) == (DDBLT_ROP | DDBLT_WAIT)
        && b->bltFX.dwROP == SRCCOPY_ROP
        && rect_ok(&b->rSrc, &sw, &sh) && rect_ok(&b->rDest, &w, &h)
        && (sw != w || sh != h)
        && surf_reg(b->lpDD, b->lpDDSrcSurface, &reg)
        && surf_reg(b->lpDD, b->lpDDDestSurface, &reg)
        && (vid(b->lpDDSrcSurface) != vid(b->lpDDDestSurface)
            || (b->lpDDSrcSurface->lpGbl == b->lpDDDestSurface->lpGbl
                && (b->rSrc.right <= b->rDest.left || b->rDest.right <= b->rSrc.left
                    || b->rSrc.bottom <= b->rDest.top || b->rDest.bottom <= b->rSrc.top)));
}

/* HEL odpowiada za pozostałe formaty i efekty. Ustawienie BLTSTRETCH
 * globalnie zabiera mu te operacje (Win98 po NOTHANDLED zwraca aplikacji
 * E_NOTIMPL). Do callbacku HAL przekazujemy jedynie sprawdzony przypadek. */
static DWORD WINAPI hel_blt(DDHAL_BLTDATA *b)
{
    ta_lose(&g_ta, ta_surf(b->lpDDDestSurface));
    if (can_scale(b)) {
        DDHAL_BLTDATA copy = *b;
        DWORD result = DDHAL_DRIVER_NOTHANDLED;
        g_blt_lock.enter(g_blt_lock.lock);
        LPDDHAL_CALLBACKS cb = b->lpDD->lpDDCBtmp;
        if (cb && cb->HALDDSurface.Blt && cb->HELDDSurface.Blt == hel_blt) {
            copy.Blt = cb->HALDDSurface.Blt;
            result = copy.Blt(&copy);
        }
        g_blt_lock.leave(g_blt_lock.lock);
        if (result == DDHAL_DRIVER_HANDLED) {
            b->ddRVal = copy.ddRVal;
            return result;
        }
    }
    return g_hel_blt(b);
}

/* SetColorKey zmienia metadane. Dla zwykłego Blt klucz jest częścią
 * każdej już zakolejkowanej komendy (0x2130/34). Oryginał nadal sprawdza
 * żądanie. Nakładki, specjalne powierzchnie i D3D zachowują synchronizację. */
typedef struct BltKeyData {
    LPDDRAWI_DIRECTDRAW_GBL dd;
    LPDDRAWI_DDRAWSURFACE_LCL surf;
    DWORD flags;
} BltKeyData;

static DWORD impl_set_key(void *data, CB1 orig)
{
    BltKeyData *k = data;
    DWORD reg;

    /* SetColorKey oryginału dotyka stanu D3D tylko dla tekstur w pamięci karty (poza nimi
     * zwraca DD_OK bez dostępu do układu), a surf_reg odrzuca tekstury: także przy kontekście
     * D3D nie trzeba czekać na nasze operacje. */
    if ((k->flags == DDCKEY_SRCBLT || k->flags == DDCKEY_DESTBLT)
        && surf_reg(k->dd, k->surf, &reg))
        return orig(data);
    tb_send_home(k->surf);                  /* wpis tekstury powstanie od nowa z adresu powierzchni */
    return call_orig(orig, data);
}

static DWORD impl_destroy_surface(void *data, CB1 orig)
{
    DDHAL_DESTROYSURFACEDATA *d = data;

    new_before_orig();
    ta_free(&g_ta, ta_surf(d->lpDDSurface));
    tb_gone(d->lpDDSurface);
    return orig(data);
}

/* Bez DDCAPS2_NOPAGELOCKREQUIRED w opisie karty DDRAW.DLL przed każdym Blt i BltFast z pamięci systemowej (albo do niej)
 * blokuje jej strony w sterowniku VxD, a po nim odblokowuje: 125-245 us, w Unreal Tournament ok. 2 ms na wywołanie. Blokada
 * jest dla kart, które same czytają pamięć systemową po adresach fizycznych. Tu zawsze kopiuje procesor: ani nasz kod, ani
 * oryginał nie używają tablicy stron (dwPhysicalPageTable, pPageTable). Jawne PageLock gry działa jak dotąd.
 * Bit ustawiamy przy CreateSurface, bo .drv kończy opis po DriverInit, a DirectDraw wypełnia go od nowa po zmianie trybu;
 * bez powierzchni w pamięci karty nie ma takiego Blt. */
static void no_page_lock(LPDDRAWI_DIRECTDRAW_GBL dd)
{
    static DWORD ours;                      /* bit jest od nas: po wyłączeniu opcji trzeba go zgasić */

    if (!dd)
        return;
    if (g_groups & NEW_NOPAGELOCK) {
        if (!(dd->ddCaps.dwCaps2 & DDCAPS2_NOPAGELOCKREQUIRED)) {
            dd->ddCaps.dwCaps2 |= DDCAPS2_NOPAGELOCKREQUIRED;
            ours = 1;
        }
    } else if (ours) {
        dd->ddCaps.dwCaps2 &= ~DDCAPS2_NOPAGELOCKREQUIRED;
        ours = 0;
    }
}

static DWORD impl_create_surface(void *data, CB1 orig)
{
    DDHAL_CREATESURFACEDATA *d = data;
    LPDDHAL_CALLBACKS cb = d->lpDD ? d->lpDD->lpDDCBtmp : NULL;

    no_page_lock(d->lpDD);
    if (!(g_groups & NEW_BLT) || !cb || display_format(&d->lpDD->vmiData.ddpfDisplay) < 0)
        return call_orig(orig, data);
    /* .drv kończy budowę DDHALINFO po DriverInit. Dopisujemy bity
     * wyłącznie w tabeli lokalnych kopii wideo -> wideo. */
    for (unsigned i = 0; i < sizeof extra_rops / sizeof extra_rops[0]; i++) {
        DWORD rop = (extra_rops[i] >> 16) & 255;
        d->lpDD->ddCaps.dwRops[rop / 32] |= 1u << (rop % 32);
    }
    if (cb->HELDDSurface.dwSize == sizeof cb->HELDDSurface
        && cb->HELDDSurface.Blt && cb->HELDDSurface.Blt != hel_blt
        && (!g_hel_blt || g_hel_blt == cb->HELDDSurface.Blt)
        && (g_hel_blt || !w16_init(&g_blt_lock))) {
        g_hel_blt = cb->HELDDSurface.Blt;
        cb->HELDDSurface.Blt = hel_blt;
    }
    return call_orig(orig, data);
}

/* Odtwarzamy wybór próbek HEL. Przy powiększaniu granica dwóch
 * pikseli należy do lewego na osi X, do dolnego na osi Y.
 * Przy zmniejszaniu HEL zaczyna w połowie całkowitego kroku
 * i zaokrągla przesunięcie do najbliższego piksela. */
typedef struct ScaleAxis {
    DWORD src, dst, bias;
} ScaleAxis;

static ScaleAxis scale_axis(DWORD src, DWORD dst, int vertical)
{
    ScaleAxis a = { src, dst, src > dst ? src / (2 * dst) * dst + dst / 2
                                       : (src - !vertical) / 2 };
    return a;
}

static DWORD sample_at(ScaleAxis a, DWORD pos)
{
    return (pos * a.src + a.bias) / a.dst;
}

/* Najdłuższy odcinek od pos, który można skopiować bez skalowania. */
static DWORD run_length(ScaleAxis a, DWORD pos)
{
    DWORD n = a.dst - pos, rem = (pos * a.src + a.bias) % a.dst;
    if (a.src != a.dst) {
        DWORD len = a.src > a.dst ? (a.dst - 1 - rem) / (a.src - a.dst) + 1
                                  : rem / (a.dst - a.src) + 1;
        if (len < n)
            n = len;
    }
    return n;
}

typedef struct ScaleCopy {
    DDHAL_BLTDATA part;
    CB1 orig;
    DWORD *flag;
    int offscreen;              /* także ostatnia kopia bez opróżniania (cel poza ekranem) */
    DWORD result;
    DWORD repeat;               /* komenda już ustawiona w kolejce, tylko w tym Blt */
    DWORD pixel_cost;
} ScaleCopy;

static int copy_rect(ScaleCopy *c, DDHAL_BLTDATA *b, int within, DWORD x, DWORD y,
                     DWORD sx, DWORD sy, DWORD w, DWORD h, int last)
{
    DDHAL_BLTDATA *p = &c->part;
    RECTL *src = within ? &b->rDest : &b->rSrc;
    LPDDRAWI_DDRAWSURFACE_LCL surface = within ? b->lpDDDestSurface : b->lpDDSrcSurface;
    DWORD cost = op_cost(w, h, c->pixel_cost, g_contexts != 0);

    /* W obrębie jednego Blt trzymamy Win16Mutex. Po pierwszej kopii
     * w kolejce adresy, format, ROP i klucz są gotowe. Zmiana źródła
     * lub pełna kolejka wymaga ponownego przejścia przez blt_native. */
    if (c->repeat && p->lpDDSrcSurface == surface && g_pending && g_q_cost + cost > g_q_max)
        q_room(cost);                       /* przy bezczynności zeruje g_pending: pełna ścieżka */
    if (c->repeat && p->lpDDSrcSurface == surface && g_pending && g_q_cost + cost <= g_q_max) {
        DWORD w0 = g_wr_count;
        eng_enter();
        wr(R_DSTXY, (b->rDest.left + x) << 16 | (b->rDest.top + y));
        wr(R_SRCXY, (src->left + sx) << 16 | (src->top + sy));
        wr(R_SIZE, w << 16 | h);
        wr(R_CMD, c->repeat);
        if (g_contexts)                      /* c->repeat jest tylko po kopii przez win2d */
            d3d_repeat(c->repeat);
        eng_leave();
        q_note(g_wr_count - w0, cost);
        g_q_cost += cost;
        return 1;
    }
    c->repeat = 0;
    p->lpDDSrcSurface = surface;
    p->rSrc.left = src->left + sx;
    p->rSrc.top = src->top + sy;
    p->rSrc.right = p->rSrc.left + w;
    p->rSrc.bottom = p->rSrc.top + h;
    p->rDest.left = b->rDest.left + x;
    p->rDest.top = b->rDest.top + y;
    p->rDest.right = p->rDest.left + w;
    p->rDest.bottom = p->rDest.top + h;
    /* Ostatnia kopia na ekran kończy listę jak zwykły Blt w oknie. */
    int group = c->flag && (!last || c->offscreen);
    if (group)
        *c->flag = 1;
    c->result = blt_native(p, c->orig, &c->repeat);
    if (group)
        *c->flag = 0;
    b->ddRVal = p->ddRVal;
    return c->result == DDHAL_DRIVER_HANDLED && p->ddRVal == DD_OK;
}

static int scale_columns(ScaleCopy *c, DDHAL_BLTDATA *b, ScaleAxis ax,
                         DWORD y, DWORD sy, DWORD h, int last)
{
    for (DWORD x = 0; x < ax.dst; ) {
        DWORD dx = run_length(ax, x);
        if (!copy_rect(c, b, 0, x, y, sample_at(ax, x), sy, dx, h, last && x + dx == ax.dst))
            return 0;
        x += dx;
    }
    return 1;
}

/* Skalowanie z kluczem bez naruszania tła. DDHAL32 zwraca przydział
 * ze sterty DirectDraw pod Win16Mutex. Opis tymczasowej powierzchni
 * istnieje tylko w tym wywołaniu i nigdy nie trafia do oryginału.
 * Wynik 0 oznacza, że nie rozpoczęto rysowania do celu. */
static int scale_keyed(DDHAL_BLTDATA *b, ScaleAxis ax, ScaleAxis ay)
{
    LPDDRAWI_DIRECTDRAW_GBL dd = b->lpDD;
    VIDMEMINFO *vi = &dd->vmiData;
    DWORD pitch = (ax.dst * (vi->ddpfDisplay.dwRGBBitCount / 8) + 15) & ~15u;
    DWORD size = pitch * ay.src;
    DWORD heap, reg;
    FLATPTR mem = 0;
    HMODULE mod;
    LPDDHAL_VIDMEMALLOC alloc;
    LPDDHAL_VIDMEMFREE release;

    if (g_contexts || !(g_groups & NEW_QUEUE) || !vi->pvmList || pitch > 0x3ff0
        || size > FB_SIZE || (g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_PCI_LIST_OFF)))
        return 0;
    mod = GetModuleHandleA("DDRAW.DLL");
    if (!mod)
        return 0;
    alloc = (LPDDHAL_VIDMEMALLOC)(void *)GetProcAddress(mod, "DDHAL32_VidMemAlloc");
    release = (LPDDHAL_VIDMEMFREE)(void *)GetProcAddress(mod, "DDHAL32_VidMemFree");
    if (!alloc || !release)
        return 0;
    for (heap = 0; heap < vi->dwNumHeaps; heap++) {
        VIDMEM *v = vi->pvmList + heap;
        if ((v->dwFlags & (VIDMEM_ISLINEAR | VIDMEM_ISNONLOCAL | VIDMEM_HEAPDISABLED))
            != VIDMEM_ISLINEAR || !v->lpHeap || v->fpStart - g_fb >= FB_SIZE
            || v->fpEnd - g_fb >= FB_SIZE)
            continue;
        mem = alloc(dd, heap, size, 1);
        if (mem)
            break;
    }
    if (!mem)
        return 0;
    DDRAWI_DDRAWSURFACE_GBL g = {0};
    DDRAWI_DDRAWSURFACE_LCL tmp = {0};
    tmp.lpGbl = &g;
    tmp.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    g.fpVidMem = mem;
    g.lPitch = pitch;
    g.wWidth = ax.dst;
    g.wHeight = ay.src;
    if (mem - g_fb > FB_SIZE - size || !surf_reg(dd, &tmp, &reg)) {
        release(dd, heap, mem);
        return 0;
    }

    /* Oś X bez klucza. Oś Y nakłada klucz tylko przy zapisie na tło. */
    DDHAL_BLTDATA job = *b;
    ScaleCopy c = {0};
    c.pixel_cost = vi->ddpfDisplay.dwRGBBitCount == 32 ? 6 : 3;
    job.dwFlags = DDBLT_WAIT | DDBLT_ROP;
    job.lpDDDestSurface = &tmp;
    job.rDest = (RECTL){0, 0, ax.dst, ay.src};
    c.part = job;
    int ok = scale_columns(&c, &job, ax, 0, 0, ay.src, 1);
    if (ok) {
        job = *b;
        job.lpDDSrcSurface = &tmp;
        job.rSrc = (RECTL){0, 0, ax.dst, ay.src};
        c.part = job;
        c.repeat = 0;
        for (DWORD y = 0; y < ay.dst; ) {
            DWORD dy = run_length(ay, y);
            if (!copy_rect(&c, &job, 0, 0, y, 0, sample_at(ay, y), ax.dst, dy, 1)) {
                ok = 0;
                break;
            }
            y += dy;
        }
    }
    /* Po błędzie silnika nie oddajemy bloku, do którego nadal może
     * trwać zapis. Pozostaje zarezerwowany do odtworzenia sterty. */
    if (new_quiesce()) {
        b->ddRVal = DDERR_WASSTILLDRAWING;
        return 1;
    }
    release(dd, heap, mem);
    b->ddRVal = ok ? DD_OK : DDERR_GENERIC;
    return 1;
}

/* Blt bez udziału ekranu: cel i źródło (jeśli jest) to zwykłe powierzchnie
 * w pamięci karty. Tylko takie Blt grupujemy przy kontekście w oknie. Blt na
 * ekran nadal zamyka listę i czeka, więc GDI i okno widzą skończoną klatkę. */
/* ---------- skalowanie silnikiem 3D ([new] scale3d=1, docs/11) ---------- */

/* Skalowanie bez klucza jednym trójkątem silnika 3D zamiast setek kopii 2D (Tibia 7.6:
 * 480x352 -> 788x577 w ok. 2,65 ms zamiast 13,3 ms, TEXSCALE). Tekstura to sama powierzchnia
 * źródła (gniazdo 0 z jej pitchem, bez kopiowania), próbkowanie najbliższe, kolor i alfa
 * z tekstury, bez Z, mieszania, mgły i ditheringu (rejestry: docs/08). Trójkąt (xa,ya),
 * (xa+2w,ya), (xa,ya+2h) ma pionową lewą i poziomą górną krawędź i obejmuje wszystkie środki
 * pikseli celu (środki w liczbach całkowitych, jak w D3D); resztę obcina prostokąt obcinania
 * układu (0x2C80/0x2C84). Układ liczy u na początku wiersza wzdłuż lewej krawędzi: przy
 * krawędzi ukośnej (zwykły prostokąt z dwóch trójkątów) myli się o ok. 1/400 teksela i dwie
 * kolumny Tibii różniły się od HEL; przy pionowej obraz zgadza się co do piksela.
 * Współrzędne tekstury dają te same próbki co scale_axis/sample_at, z przesunięciem w środku
 * przedziału, który je zachowuje.
 * Stan 3D zmieniamy tylko, gdy silnik jest nasz: kontekst D3D w oknie (pole +0x284 = 0) i tak
 * wysyła przy następnym BeginScene i DrawPrimitives2 cały stan od nowa (docs/06), a otwarty
 * ICD (który swojego stanu nie odtwarza) wyklucza tę ścieżkę. Na razie synchronicznie: przed
 * rysowaniem kolejka pusta, listy i układ bezczynne, po rysowaniu czekamy na bezczynność. */
typedef struct S3dCache { DWORD src, dst, bias; float delta; } S3dCache;
static S3dCache g_s3d_c[2];

static float s3d_delta(ScaleAxis a, int k)
{
    DWORD p, r, rmin = a.dst, rmax = 0;
    S3dCache *c = &g_s3d_c[k];

    if (c->src == a.src && c->dst == a.dst && c->bias == a.bias)
        return c->delta;
    for (p = 0; p < a.dst; p++) {
        r = (p * a.src + a.bias) % a.dst;
        if (r < rmin)
            rmin = r;
        if (r > rmax)
            rmax = r;
    }
    c->src = a.src;
    c->dst = a.dst;
    c->bias = a.bias;
    c->delta = ((float)a.dst - (float)rmax - (float)rmin) * 0.5f;
    return c->delta;
}

static DWORD log2up(DWORD n)
{
    DWORD l = 0;

    while ((1u << l) < n)
        l++;
    return l;
}

static inline void wrf(DWORD reg, float f)
{
    union { float f; DWORD d; } u;

    u.f = f;
    wr(reg, u.d);
}

static void s3d_vertex(float x, float y, float u, float v)
{
    wrf(0x2820, x);
    wrf(0x2824, y);
    wr(0x2828, 0);                          /* z */
    wrf(0x282C, 1.0f);                      /* 1/w */
    wrf(0x2830, u);
    wrf(0x2834, v);
}

/* 1: skalowanie zrobione; 0: przypadek nie dla tej ścieżki, nic nie narysowano. */
static int scale3d(DDHAL_BLTDATA *b, ScaleAxis ax, ScaleAxis ay)
{
    LPDDRAWI_DDRAWSURFACE_LCL s = b->lpDDSrcSurface, d = b->lpDDDestSurface;
    const DDPIXELFORMAT *pf = &b->lpDD->vmiData.ddpfDisplay;
    DWORD x0 = (DWORD)b->rDest.left, y0 = (DWORD)b->rDest.top, w = ax.dst, h = ay.dst;
    DWORD lw = log2up((DWORD)b->rSrc.right), lh = log2up((DWORD)b->rSrc.bottom);
    DWORD spitch = (DWORD)s->lpGbl->lPitch, dpitch = (DWORD)d->lpGbl->lPitch;
    DWORD c00, c04;
    float tw, th, dx, dy, u0, v0, u1, v1, xa, ya;

    if (!(g_groups & NEW_SCALE3D) || pf->dwRGBBitCount != 16 || pf->dwGBitMask != 0x07E0
        || flippable(s) || flippable(d) || special(s) || special(d) || vid(s) == vid(d)
        || (g_icd && g_icd->icd_contexts > 0) || lw < 1 || lh < 1 || lw > 11 || lh > 11
        || x0 + 2 * w > 2048 || y0 + 2 * h > 2048 || spitch > 0x1FFF || dpitch > 0x1FFF)
        return 0;
    if (g_contexts && !win2d_ready())
        return 0;
    eng_enter();
    if (eng_ready() || eng_wait(R_ENGINE, ENG_ALL_IDLE, ENG_ALL_IDLE, 100)) {
        eng_leave();
        return 0;
    }
    /* 0x2C00 i 0x2C04 (z kolejką) jako jedyne dają się odczytać: po rysowaniu wracają do
     * poprzednich wartości, a z nimi stan kolejki (g_q_d3d bez zmian). */
    c00 = rd(0x2C00);
    c04 = rd(R_3DEN);
    if (c04 & Q_EN)
        wr(R_3DEN, c04 & ~Q_EN);            /* zapisy niżej idą prosto do układu */
    g_q_live = 0;

    tw = (float)(1u << lw);
    th = (float)(1u << lh);
    dx = s3d_delta(ax, 0);
    dy = s3d_delta(ay, 1);
    /* U(p) = (p*src + bias + delta) / dst + lewa krawędź źródła, w tekselach, w środku piksela p
     * celu; w rogu (xa, ya) = środek pierwszego piksela - 0,5. */
    u0 = ((float)ax.bias + dx - 0.5f * (float)ax.src) / (float)ax.dst + (float)b->rSrc.left;
    v0 = ((float)ay.bias + dy - 0.5f * (float)ay.src) / (float)ay.dst + (float)b->rSrc.top;
    u1 = u0 + 2.0f * (float)ax.src;         /* w (xa + 2w, ...) */
    v1 = v0 + 2.0f * (float)ay.src;
    xa = (float)x0 - 0.5f;
    ya = (float)y0 - 0.5f;

    wr(0x2C00, 0x10);
    wr(0x2C04, 0x028405C0u);                /* bity stałe 6, 7, 8, 18, 23, 25 i tekstura 0 */
    wr(0x2C28, 0xE0000000u);
    wr(0x2C50, vid(d) - g_fb);
    wr(0x2C54, 0x0C110000u | dpitch);       /* COPY, R5G6B5 */
    wr(0x2C80, (y0 + h) | y0 << 16 | 0x8000u);
    wr(0x2C84, (x0 + w) | x0 << 16 | 0x20000000u);
    wr(0x2C94, 0xFFFFFFFFu);
    wr(0x2D00, 0x1Bu | 0x21u << 10 | 0x800u << 18);    /* obcięcie U i V, R5G6B5, alfa = arg 2 */
    wr(0x2D04, 0x0C000000u | 2u << 8 | 2u << 1);       /* kolor i alfa = arg 2 = tekstura */
    wr(0x2D0C, 0x30000000u);                /* tekstura w pamięci karty */
    wr(0x2D10, 0xC0000400u);
    wr(0x2D38, 0);
    wr(0x2D50, vid(s) - g_fb);
    wr(0x2D80, (spitch | 0x2000u) << 16 | 0x2000u);
    wr(0x2D98, (lw << 12 | 1u << lw) << 16);
    wr(0x2DB0, (lh << 12 | 1u << lh) << 16);
    wr(0x2DC8, lw << 28 | lh << 20 | 0xFFu);
    wr(0x2DD4, (4096u >> lw) << 16 | 4096u >> lh);
    wr(0x2D30, 0);                          /* jedno gniazdo, filtry najbliższe */
    wr(0x2818, 0x3CC20u);                   /* x, y, z, 1/w, u0, v0 */
    wr(0x281C, 0x8001u);                    /* trójkąt z trzech nowych wierzchołków */
    s3d_vertex(xa, ya, u0 / tw, v0 / th);
    s3d_vertex(xa + 2.0f * (float)w, ya, u1 / tw, v0 / th);
    s3d_vertex(xa, ya + 2.0f * (float)h, u0 / tw, v1 / th);
    if (eng_wait(R_ENGINE, ENG_ALL_IDLE, ENG_ALL_IDLE, 200)) {
        g_pending = 1;                      /* następny dostęp czeka jeszcze raz */
        g_busy_all = 1;
        wr(0x2C00, c00);
        wr(R_3DEN, c04 & ~Q_EN);            /* kolejki nie włączamy przy zajętym układzie */
    } else {
        busy_clear();
        wr(0x2C00, c00);
        wr(R_3DEN, c04);
    }
    eng_leave();
    b->ddRVal = DD_OK;
    return 1;
}

static int offscreen_blt(const DDHAL_BLTDATA *b)
{
    LPDDRAWI_DDRAWSURFACE_LCL s = b->lpDDSrcSurface;
    const DWORD mem = DDSCAPS_SYSTEMMEMORY | DDSCAPS_NONLOCALVIDMEM;
    return b->lpDDDestSurface && !flippable(b->lpDDDestSurface) && !special(b->lpDDDestSurface)
        && !(b->lpDDDestSurface->ddsCaps.dwCaps & mem)
        && (!(b->dwFlags & DDBLT_ROP) || !s || (!flippable(s) && !special(s)
                                                && !(s->ddsCaps.dwCaps & mem)));
}

static DWORD blt_body(DDHAL_BLTDATA *b, CB1 orig);

/* Diagnostyka (docs/11): stan kolejki i silnika (zdarzenie QSTAT, tylko przy zdarzeniach CALL). */
static void qstat_event(DWORD where)
{
    DWORD st = rd(R_STATUS), fill = rd(R_QADDR) & 0x7FFF, eng = rd(R_ENGINE);

    measure_event(TRIDEV_T_QSTAT, where | (g_pending ? 0x100u : 0u), (st & 0xFFu) | fill << 16,
                  eng, g_pending ? q_remaining() : 0);
}

/* Diagnostyka (docs/11): przy zdarzeniach CALL także zdarzenie BLT dla dużych i przycinanych Blt. */
/* Czy to Blt pokazuje gotową klatkę: kopia w pamięci karty na co najmniej pół ekranu, z kontekstem w pełnym ekranie. Mniejsze (kursor,
 * okienka gry, brudne prostokąty) końcem klatki nie są. Przy Clipperze DirectDraw przed kopią na ekran czeka, aż układ skończy to, co
 * już dostał: kolejka i tak się wtedy nie wydłuża, a część klatki oddana wcześniej wydłużałaby to czekanie (BLTLAG c: 25,5 -> 37 ms). */
static int blt_presents(const DDHAL_BLTDATA *b)
{
    LPDDRAWI_DDRAWSURFACE_LCL d = b->lpDDDestSurface, s = b->lpDDSrcSurface;
    DWORD c = *(volatile DWORD *)(g_orig + RVA_CTX);

    return c && ctx_dw(c, CTX_FULL) && !b->IsClipped && s && d->lpGbl && !(b->dwFlags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL))
        && !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY)
        && (DWORD)(b->rDest.right - b->rDest.left) * (DWORD)(b->rDest.bottom - b->rDest.top) * 2
           >= (DWORD)d->lpGbl->wWidth * d->lpGbl->wHeight;
}

static void present(void)
{
    TRIDEV_RING *ring = measure_ring();
    int events = ring && ring->events;
    DWORD t0 = events ? (DWORD)rdtsc() : 0;
    DWORD n = events ? kick_closed() : 0;

    kick_present(&g_kick, &k_kick, g_maxq);
    if (events) {
        t0 = (DWORD)rdtsc() - t0;
        measure_event(TRIDEV_T_PRESENT, n, kick_closed(), g_kick.parts[0] > 1 && n < g_kick.parts[0], t0);
    }
}

/* Blt przy D3D bywa synchronizacją (wgranie tekstury z pamięci systemowej), a na ekran także końcem klatki. */
static DWORD blt_kick(DDHAL_BLTDATA *b, CB1 orig)
{
    DWORD t0 = 0, r;
    int had = kick_before(&t0);
    int shown = g_contexts && b->lpDDDestSurface && (b->lpDDDestSurface->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE);

    if (shown)
        gate_before(blt_presents(b));
    r = blt_body(b, orig);
    kick_after(KICK_2D, had, t0);
    if (shown) {
        kick_frame(&g_kick);
        if (r == DDHAL_DRIVER_HANDLED && b->ddRVal == DD_OK) {
            if (blt_presents(b))
                present();
            gate_after();                   /* po present(): skracanie kolejki to też czekanie na układ */
        }
    }
    kick(1);
    return r;
}

/* Format powierzchni albo ekranu, gdy nie ma własnego. */
static const DDPIXELFORMAT *surf_format(LPDDRAWI_DIRECTDRAW_GBL dd, LPDDRAWI_DDRAWSURFACE_LCL l)
{
    return l->dwFlags & DDRAWISURF_HASPIXELFORMAT ? &l->lpGbl->ddpfSurface : &dd->vmiData.ddpfDisplay;
}

/* Lista przycinania, która nic nie obcina. DirectDraw daje taką starszym grom do każdego Blt (Half-Life: jeden prostokąt,
 * ten sam co rDest). */
static int clip_whole(const DDHAL_BLTDATA *b)
{
    const RECT *c = b->prDestRects;

    return !b->IsClipped || !b->dwRectCnt
        || (b->dwRectCnt == 1 && c && c->left <= b->rDest.left && c->top <= b->rDest.top
            && c->right >= b->rDest.right && c->bottom >= b->rDest.bottom);
}

/* Dlaczego tb_blt oddało wgranie tekstury oryginałowi, do zdarzenia TEXBLT; 0: Blt, który nie jest wgraniem tekstury. */
enum { TBW_NONE, TBW_BLT, TBW_FORMAT, TBW_STATE, TBW_LISTS, TBW_ENTRY, TBW_UPLOAD };
static DWORD g_tb_why;

/* Zwykłe wgranie tekstury z pamięci systemowej: ten sam format i rozmiar, bez klucza koloru. Zwraca bajty na piksel i opisuje
 * je w q (bez entry), 0: coś innego. */
static DWORD tex_copy(const DDHAL_BLTDATA *b, TBUP *q)
{
    LPDDRAWI_DDRAWSURFACE_LCL d = b->lpDDDestSurface, s = b->lpDDSrcSurface;
    const DWORD card = DDSCAPS_VIDEOMEMORY | DDSCAPS_LOCALVIDMEM | DDSCAPS_NONLOCALVIDMEM;
    const DWORD bad = DDSCAPS_SYSTEMMEMORY | DDSCAPS_3DDEVICE | DDSCAPS_ZBUFFER | DDSCAPS_OVERLAY | DDSCAPS_EXECUTEBUFFER
                      | DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER;
    const DDPIXELFORMAT *df, *sf;
    DDRAWI_DDRAWSURFACE_GBL *dg, *sg;
    DWORD w, h, sw, sh, cpp;

    g_tb_why = TBW_NONE;
    if (!d || !s || !(d->ddsCaps.dwCaps & DDSCAPS_TEXTURE) || !(d->ddsCaps.dwCaps & card) || (d->ddsCaps.dwCaps & bad)
        || !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || !(dg = d->lpGbl) || !(sg = s->lpGbl))
        return 0;
    g_tb_why = TBW_BLT;
    if (!(b->dwFlags & DDBLT_ROP) || (b->dwFlags & ~(DDBLT_ROP | DDBLT_WAIT | DDBLT_ASYNC | DDBLT_DONOTWAIT))
        || b->bltFX.dwROP != SRCCOPY_ROP || !clip_whole(b)
        || !rect_ok(&b->rDest, &w, &h) || !rect_ok(&b->rSrc, &sw, &sh) || w != sw || h != sh
        || (DWORD)b->rDest.right > dg->wWidth || (DWORD)b->rDest.bottom > dg->wHeight
        || (DWORD)b->rSrc.right > sg->wWidth || (DWORD)b->rSrc.bottom > sg->wHeight
        || !dg->fpVidMem || !sg->fpVidMem || dg->lPitch <= 0 || sg->lPitch <= 0 || dg->lPitch > 0x4000)
        return 0;
    g_tb_why = TBW_FORMAT;
    df = surf_format(b->lpDD, d);
    sf = surf_format(b->lpDD, s);
    cpp = df->dwRGBBitCount / 8;
    if ((df->dwFlags & (DDPF_FOURCC | DDPF_ZBUFFER)) || df->dwFlags != sf->dwFlags || df->dwRGBBitCount != sf->dwRGBBitCount
        || (cpp != 1 && cpp != 2 && cpp != 4) || df->dwRBitMask != sf->dwRBitMask || df->dwGBitMask != sf->dwGBitMask
        || df->dwBBitMask != sf->dwBBitMask || df->dwRGBAlphaBitMask != sf->dwRGBAlphaBitMask
        || (DWORD)dg->lPitch < dg->wWidth * cpp || (DWORD)sg->lPitch < sg->wWidth * cpp)
        return 0;
    q->entry = 0;
    q->key = d;
    q->bits = (BYTE *)dg->fpVidMem;
    q->pitch = (DWORD)dg->lPitch;
    q->width = dg->wWidth * cpp;
    q->height = dg->wHeight;
    q->at = (DWORD)b->rDest.top * q->pitch + (DWORD)b->rDest.left * cpp;
    q->bytes = w * cpp;
    q->rows = h;
    q->src = (const BYTE *)sg->fpVidMem + b->rSrc.top * sg->lPitch + b->rSrc.left * (LONG)cpp;
    q->sp = (DWORD)sg->lPitch;
    return cpp;
}

/* Wgranie opisane przez tex_copy. 1: zrobione tutaj; wszystko inne, także rzadkie przypadki, zostaje oryginałowi. */
static int tb_blt(DDHAL_BLTDATA *b, TBUP *q, DWORD cpp)
{
    LPDDRAWI_DDRAWSURFACE_LCL d = b->lpDDDestSurface;
    DWORD area, n0[TB_NCOUNT], i;
    TRIDEV_RING *ring;
    ULONG_PTR c;
    TBRES *home;
    void *lcl;
    int r;

    if (!cpp)
        return 0;
    g_tb_why = TBW_STATE;
    c = tb_ctx(&lcl);
    if (!c || !d->lpSurfMore || d->lpSurfMore->lpDD_lcl != lcl || g_contexts != 1 || !g_tu_ok || g_pending || g_q_d3d
        || !*(volatile DWORD *)(g_orig + RVA_LISTS)
        || ctx_dw(c, CTX_FSAA) || (*(volatile DWORD *)(g_G + G_FLAGS5E) & F5E_NOSTART)
        || (g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_NO_CMDLIST)))
        return 0;
    if (InterlockedExchange((LONG *)&g_dp2_lock, 1))
        return 0;
    area = tb_area();
    if (area != g_tb_area) {                /* inny tryb ekranu: pula przeniosła się, a powierzchnie i tak straciły treść */
        tb_gone(NULL);
        tb_open();
    }
    g_tb_why = TBW_LISTS;
    r = texup_sync();
    if (!r)
        goto out;
    tu_start(&g_tu);
    home = tb_find(&g_tb, d);
    /* Przenosić wolno tylko teksturę z jednym poziomem w pamięci karty, której wpis zgadza się z powierzchnią. */
    if (!(d->ddsCaps.dwCaps & (DDSCAPS_NONLOCALVIDMEM | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX))) {
        uintptr_t e = tup_entry((void *)c, d->lpSurfMore->dwSurfaceHandle);
        const DWORD *t = e ? (const DWORD *)((const DWORD *)e)[17] : NULL;
        TUSURF ts;
        if (t && !(t[0x0E] & 3) && tup_describe((void *)c, e, &ts) && ts.plain && ts.video && ts.levels == 1
            && ts.bits[0] == (home ? g_tb.pool + home->page * TB_PAGE : q->bits) && ts.pitch[0] == q->pitch
            && ts.w[0] * cpp == q->width && ts.h[0] == q->height)
            q->entry = e;
    }
    if (home && home->entry != q->entry) {   /* wpis zmienił się bez naszej wiedzy: nic nie zakładać */
        g_tb_why = TBW_ENTRY;
        r = 0;
        goto out;
    }
    ring = measure_ring();
    if (!ring || !ring->events)
        ring = NULL;
    for (i = 0; ring && i < TB_NCOUNT; i++)
        n0[i] = g_tb.n[i];
    area = g_tu.list - g_tu.running;
    g_tu_wait = g_tu_copy = 0;
    r = tb_upload(&g_tb, &g_tu, &k_tup, &k_tb, (void *)c, q);
    g_tb_why = r ? TBW_NONE : TBW_UPLOAD;
    g_tb_stamp = g_tu.list;
    if (r) {
        g_tb_last = d;
        b->ddRVal = DD_OK;
    }
    if (ring) {
        DWORD us = (DWORD)(g_cyc_ms / 1000), wait = g_tu_wait / us, copy = g_tu_copy / us;
#define TBN(k, s) ((g_tb.n[k] - n0[k] ? 1u : 0u) << (s))
        measure_event(TRIDEV_T_TEXBLT, (r ? 1u : 0u) | TBN(TB_MOVED, 1) | TBN(TB_WAITED, 2) | TBN(TB_EVICTED, 3)
                      | (q->entry ? 16u : 0u) | g_tb_why << 5 | (area & 0xFFu) << 8 | g_tb.nres << 16,
                      q->bytes * q->rows, (wait > 0xFFFF ? 0xFFFF : wait) << 16 | (copy > 0xFFFF ? 0xFFFF : copy),
                      q->bytes / cpp << 16 | q->rows);
    }
out:
    InterlockedExchange((LONG *)&g_dp2_lock, 0);
    return r;
}

/* Po Blt oryginału w liście D3D: jego powierzchni używa bieżąca lista. */
static void tb_note(LPDDRAWI_DDRAWSURFACE_LCL l)
{
    if (l && l->lpGbl && !(l->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) && l->lpGbl->lPitch > 0
        && (DWORD)l->lpGbl->lPitch * l->lpGbl->wHeight <= FB_SIZE)
        tu_range(&g_tu, (const BYTE *)l->lpGbl->fpVidMem, (DWORD)l->lpGbl->lPitch * l->lpGbl->wHeight, g_tu.list);
}

static DWORD blt_all(void *data, CB1 orig, TBUP *q, DWORD cpp)
{
    DDHAL_BLTDATA *b = data;
    TRIDEV_RING *ring = measure_ring();
    DWORD n0, list = 0, r;
    int track = 0;

    if (g_contexts) {
        if (g_groups & NEW_TEXBLT) {
            if (tb_blt(b, q, cpp))
                return DDHAL_DRIVER_HANDLED;
            if (g_tb_why && g_tb_why != TBW_UPLOAD && ring && ring->events)     /* TBW_UPLOAD zapisało już tb_blt */
                measure_event(TRIDEV_T_TEXBLT, g_tb_why << 5, b->dwFlags, b->dwRectCnt << 16 | (b->IsClipped ? 1u : 0u),
                              (DWORD)(b->rDest.right - b->rDest.left) << 16
                              | ((DWORD)(b->rDest.bottom - b->rDest.top) & 0xFFFFu));
        }
        tb_send_home(b->lpDDDestSurface);
        if (b->lpDDSrcSurface)
            tb_send_home(b->lpDDSrcSurface);
        /* Oryginał zamyka na wejściu bieżącą listę i zaczyna Blt w następnej. */
        track = (g_groups & NEW_TEXBLT) && g_tu.active && !g_tu_lost && texup_sync();
        list = g_tu.list;
        if (!track)
            g_tu_lost = 1;                  /* kopia w liście D3D: nie wiadomo, na czym i z czego */
    }
    n0 = g_orig_calls;
    if (!ring || !ring->events) {
        r = blt_kick(b, orig);
    } else {
        DWORD w = (DWORD)(b->rDest.right - b->rDest.left), h = (DWORD)(b->rDest.bottom - b->rDest.top);
        DWORD sw = (DWORD)(b->rSrc.right - b->rSrc.left), sh = (DWORD)(b->rSrc.bottom - b->rSrc.top);
        DWORD a = (b->IsClipped ? 1u : 0u) | (can_scale(b) ? 2u : 0u) | (g_contexts ? 4u : 0u)
                  | (g_pending ? 8u : 0u) | (b->dwRectCnt & 0xffffu) << 16;
        if (b->IsClipped)
            qstat_event(1);
        r = blt_kick(b, orig);
        if (a & 2u)
            qstat_event(2);
        if (w * h >= 4096 || b->IsClipped)
            measure_event(TRIDEV_T_BLT, a | ((g_orig_calls - n0) & 0xffu) << 8,
                          w << 16 | (h & 0xffffu), sw << 16 | (sh & 0xffffu),
                          b->lpDDDestSurface ? b->lpDDDestSurface->ddsCaps.dwCaps : 0);
    }
    if (track) {
        if (g_orig_calls == n0 + 1 && !g_pending && texup_sync()) {
            if (g_tu.list == list)
                tu_2d(&g_tu);
            tb_note(b->lpDDDestSurface);
            tb_note(b->lpDDSrcSurface);
        } else {
            g_tu_lost = 1;
        }
    }
    return r;
}

static DWORD impl_blt(void *data, CB1 orig)
{
    DDHAL_BLTDATA *b = data;
    DWORD at = ta_surf(b->lpDDDestSurface), cpp = 0, r;
    const DDPIXELFORMAT *f;
    TBUP q;

    if (at || (g_contexts && (g_groups & NEW_TEXBLT)))
        cpp = tex_copy(b, &q);
    r = blt_all(data, orig, &q, cpp);
    if (!at)
        return r;
    /* Źródło jest w pamięci systemowej, więc każdy, kto zrobił to Blt, skopiował je procesorem, zanim wrócił. */
    if (cpp && r == DDHAL_DRIVER_HANDLED && b->ddRVal == DD_OK) {
        f = surf_format(b->lpDD, b->lpDDDestSurface);
        ta_refill();
        ta_put(&g_ta, at, ta_mask(f->dwFlags, f->dwRGBBitCount, f->dwRGBAlphaBitMask), q.src, q.sp, q.bytes, q.rows,
               !q.at && q.bytes == q.width && q.rows == q.height, g_ta_stream);
    } else {
        ta_lose(&g_ta, at);
    }
    return r;
}

/* Blt przycinany (Tibia 7.6: kopia klatki 1020×717 na ekran w oknie, jeden prostokąt;
 * w oryginale czekała do końca, 5 ms na klatkę, docs/11). Oryginał pól przycinania nie czyta
 * i rysuje rDest. Rysujemy każdy prostokąt listy w granicach rDest osobno, bez skalowania;
 * przesunięcie źródła daje para rDest/rSrc. Kilka prostokątów tylko z DDBLT_WAIT (bez częściowo
 * wykonanego Blt zwróconego jako WASSTILLDRAWING) i bez nakładania źródła na cel (kolejność). */
static DWORD blt_clipped(DDHAL_BLTDATA *b, CB1 orig)
{
    DWORD w, h, sw, sh, i, n = b->dwRectCnt;
    LONG ox = 0, oy = 0;

    if (!n || n > 256 || !b->prDestRects || !b->lpDDDestSurface || !rect_ok(&b->rDest, &w, &h)
        || (n > 1 && !(b->dwFlags & DDBLT_WAIT)))
        return call_orig(orig, b);
    if (!(b->dwFlags & DDBLT_COLORFILL)) {
        if (!b->lpDDSrcSurface || !rect_ok(&b->rSrc, &sw, &sh) || sw != w || sh != h
            || (n > 1 && b->lpDDSrcSurface->lpGbl == b->lpDDDestSurface->lpGbl))
            return call_orig(orig, b);
        ox = b->rSrc.left - b->rDest.left;
        oy = b->rSrc.top - b->rDest.top;
    }
    DDHAL_BLTDATA p = *b;
    p.IsClipped = FALSE;
    p.dwRectCnt = 0;
    p.prDestRects = NULL;
    for (i = 0; i < n; i++) {
        const RECT *c = &b->prDestRects[i];
        RECTL d = { c->left > b->rDest.left ? c->left : b->rDest.left,
                    c->top > b->rDest.top ? c->top : b->rDest.top,
                    c->right < b->rDest.right ? c->right : b->rDest.right,
                    c->bottom < b->rDest.bottom ? c->bottom : b->rDest.bottom };
        if (d.left >= d.right || d.top >= d.bottom)
            continue;
        p.rDest = d;
        p.rSrc = (RECTL){ d.left + ox, d.top + oy, d.right + ox, d.bottom + oy };
        DWORD r = blt_native(&p, orig, NULL);
        b->ddRVal = p.ddRVal;
        if (r != DDHAL_DRIVER_HANDLED || p.ddRVal != DD_OK)
            return r;
    }
    b->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD blt_body(DDHAL_BLTDATA *b, CB1 orig)
{
    void *data = b;
    ScaleCopy c;
    /* Kontekst D3D w oknie tego procesu: oryginał przy polu +0x284 = 0 po
     * każdym Blt zamyka listę i czeka na bezczynność układu (docs/06). Tibia 7.6
     * rysuje tak ok. 1400 sprite'ów na klatkę (docs/11). Z polem 1, jak przy
     * pełnym ekranie, Blt tylko dopisuje polecenia, a poprzedni bufor uruchamia
     * na początku następnego. Lock, GetDC i Blt na ekran nadal opróżniają listę. */
    DWORD *flag = g_contexts && g_window_flag && g_window_pid == GetCurrentProcessId()
                  && !*g_window_flag ? g_window_flag : NULL;
    /* Z win2d Blt idzie do oryginału tylko wtedy, gdy ma on coś w listach (albo przypadek,
     * którego nie obsługujemy): bez grupowania oryginał opróżni listy i następne Blt pójdą
     * przez MMIO. */
    int native = !g_contexts || win2d_allowed();
    if (native && g_contexts)
        flag = NULL;
    if (b->IsClipped && native)
        return blt_clipped(b, orig);
    if (!can_scale(b)) {
        DWORD r;
        if (!flag || !offscreen_blt(b))
            return blt_native(data, orig, NULL);
        *flag = 1;
        r = blt_native(data, orig, NULL);
        *flag = 0;
        return r;
    }
    ScaleAxis ax = scale_axis(b->rSrc.right - b->rSrc.left, b->rDest.right - b->rDest.left, 0);
    ScaleAxis ay = scale_axis(b->rSrc.bottom - b->rSrc.top, b->rDest.bottom - b->rDest.top, 1);
    c.flag = flag;
    c.offscreen = flag && offscreen_blt(b);
    c.part = *b;
    c.orig = orig;
    c.result = DDHAL_DRIVER_NOTHANDLED;
    c.repeat = 0;
    c.pixel_cost = b->lpDD->vmiData.ddpfDisplay.dwRGBBitCount == 32 ? 6 : 3;

    /* Mało odcinków: prosto do końcowego położenia. */
    DWORD nx = (ax.src > ax.dst ? ax.src - ax.dst : ax.dst - ax.src) + 1;
    DWORD ny = (ay.src > ay.dst ? ay.src - ay.dst : ay.dst - ay.src) + 1;
    /* Klucz wymaga oryginalnego tła w każdym pikselu. Do ok. 2 tys.
     * kopii koszt przydziału i synchronizacji bufora przeważa (docs/39).
     * Bez bufora ograniczamy pracę, gdy powielenie próbek jest droższe
     * od HEL lub silnik należy do D3D. */
    int keyed = (b->dwFlags & (DDBLT_KEYSRCOVERRIDE | DDBLT_KEYDESTOVERRIDE)) != 0;
    if (keyed) {
        /* DDTEST: ~0,4 us na małą kopię w kolejce, HEL ~0,85 us
         * na różny piksel źródła. Bez kolejki koszt komendy jest
         * większy. Przy silnym powiększeniu HEL czyta próbkę raz. */
        DWORD ops = (nx < ax.dst ? nx : ax.dst) * (ny < ay.dst ? ny : ay.dst);
        DWORD samples = (ax.src < ax.dst ? ax.src : ax.dst) * (ay.src < ay.dst ? ay.src : ay.dst);
        if (ops > 2048 && nx > 1 && ny > 1 && scale_keyed(b, ax, ay))
            return DDHAL_DRIVER_HANDLED;
        if (nx > 1 && ny > 1) {
            DWORD budget = native && (g_groups & NEW_QUEUE) && !(g56() & F56_PCI_LIST_OFF)
                         ? samples + samples / 2 : samples / 4;
            if (ops > budget)
                return DDHAL_DRIVER_NOTHANDLED;
        }
    }
    if (!keyed && native && scale3d(b, ax, ay))
        return DDHAL_DRIVER_HANDLED;
    if (keyed || nx * ny <= 400 || nx == 1 || ny == 1) {
        for (DWORD y = 0; y < ay.dst; ) {
            DWORD dy = run_length(ay, y);
            if (!scale_columns(&c, b, ax, y, sample_at(ay, y), dy, y + dy == ay.dst))
                break;
            y += dy;
        }
    } else if (ay.dst > ay.src) {
        /* Najpierw przeskaluj X. Rozwiń wiersze od dołu, aby nigdy nie
         * nadpisać potrzebnej próbki. Żadna kopia nie nakłada się na siebie. */
        if (!scale_columns(&c, b, ax, 0, 0, ay.src, 0))
            return c.result;
        for (DWORD end = ay.dst; end; ) {
            DWORD sy = sample_at(ay, end - 1);
            DWORD gap = end - 1 - sy;
            if (!gap)
                break;
            DWORD rows = 1;
            while (rows < gap && sample_at(ay, end - 1 - rows) + rows == sy)
                rows++;
            end -= rows;
            if (!copy_rect(&c, b, 1, 0, end, 0, end - gap, ax.dst, rows,
                           sample_at(ay, end - 1) == end - 1))
                break;
        }
    } else {
        /* Przy redukcji Y używaj wolnej części celu jako bufora.
         * Po każdym pasie dosuń wybrane wiersze w górę. */
        for (DWORD y = 0; y < ay.dst; ) {
            DWORD first = sample_at(ay, y), end = y + 1;
            while (end < ay.dst && sample_at(ay, end) - first < ay.dst - y)
                end++;
            DWORD rows = sample_at(ay, end - 1) - first + 1;
            if (!scale_columns(&c, b, ax, y, first, rows, end == ay.dst && rows == end - y))
                return c.result;
            for (DWORD i = y + 1; i < end; ) {
                DWORD from = y + sample_at(ay, i) - first;
                DWORD len = run_length(ay, i);
                if (len > end - i)
                    len = end - i;
                if (from != i) {
                    if (len > from - i)
                        len = from - i;
                    if (!copy_rect(&c, b, 1, 0, i, 0, from, ax.dst, len, i + len == ay.dst))
                        return c.result;
                }
                i += len;
            }
            y = end;
        }
    }
    return c.result;
}

/* Czy nasze operacje mogą jeszcze dotyczyć powierzchni; przy okazji czyści zbiór, gdy
 * wszystko skończone. */
static int busy_with(DWORD v)
{
    int i;

    if (!g_pending)
        return 0;
    if (eng_idle()) {
        busy_clear();
        return 0;
    }
    if (g_busy_all)
        return 1;
    for (i = 0; i < g_nbusy; i++)
        if (g_busy[i] == v)
            return 1;
    return 0;
}

/* Lock czeka tylko na to, co dotyczy blokowanej powierzchni: naszą operację na niej albo
 * oczekujący Flip (oryginał poza D3D przełącza ekran zapisem MMIO, więc 0x2120 bit 2 jest
 * dokładny). Adres liczy DirectDraw, jak przy oryginale („nie obsłużone”). */
static DWORD impl_lock(void *data, CB1 orig)
{
    DDHAL_LOCKDATA *l = data;
    DWORD f;

    ta_lose(&g_ta, ta_surf(l->lpDDSurface));   /* co gra tam wpisze, nie wiadomo */
    if (g_contexts) {
        DWORD t0 = 0;
        int had = kick_before(&t0);
        tb_send_home(l->lpDDSurface);
        f = call_orig(orig, data);
        kick_after(KICK_2D, had, t0);
        if (f != DDHAL_DRIVER_HANDLED || l->ddRVal == DD_OK)
            __atomic_add_fetch(&g_locked, 1, __ATOMIC_RELAXED);
        return f;
    }
    if (!l->lpDDSurface)
        return call_orig(orig, data);
    f = g56();
    if (f & F56_BACKGROUND) {
        l->ddRVal = DDERR_SURFACELOST;
        return DDHAL_DRIVER_HANDLED;
    }
    if (f & F56_VGA_DOS) {
        l->ddRVal = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
    if (special(l->lpDDSurface))
        return call_orig(orig, data);
    /* DDLOCK_DONOTWAIT (DX7): zajęta powierzchnia wraca od razu do wywołującego. Bez tej
     * flagi czekamy jak oryginał; po limicie Lock przechodzi dalej jak wcześniej, a nasze
     * operacje zostają oznaczone jako niedokończone (docs/27, W1). */
    if (flippable(l->lpDDSurface) && !(rd(R_STATUS) & ST_FLIP_DONE)) {
        if (l->dwFlags & DDLOCK_DONOTWAIT) {
            l->ddRVal = DDERR_WASSTILLDRAWING;
            return DDHAL_DRIVER_HANDLED;
        }
        eng_wait(R_STATUS, ST_FLIP_DONE, ST_FLIP_DONE, 50);
    }
    if (busy_with(vid(l->lpDDSurface))) {
        if (l->dwFlags & DDLOCK_DONOTWAIT) {
            l->ddRVal = DDERR_WASSTILLDRAWING;
            return DDHAL_DRIVER_HANDLED;
        }
        new_quiesce();
    }
    return DDHAL_DRIVER_NOTHANDLED;
}

/* Unlock oryginału obsługuje tylko powierzchnie FourCC kompensacji ruchu i zeruje bajt
 * G+0x88; układu nie dotyka, także przy kontekście D3D. Dla zwykłych powierzchni nie czekamy
 * więc przed nim na naszą operację (inaczej Unlock powierzchni B czekałby na blit do A;
 * w Tibii 7.6 Unlock po skalowaniu czekał 1,2 ms na jego koniec, docs/11). */
static DWORD impl_unlock(void *data, CB1 orig)
{
    DDHAL_UNLOCKDATA *u = data;

    if (g_locked > 0)
        __atomic_sub_fetch(&g_locked, 1, __ATOMIC_RELAXED);
    if (!u->lpDDSurface || special(u->lpDDSurface))
        return call_orig(orig, data);
    return orig(data);
}

/* Układ danych GetBltStatus wg DDK (nagłówek Wine nie ma pełnej struktury). */
typedef struct GETBLTSTATUS {
    LPDDRAWI_DIRECTDRAW_GBL lpDD;
    LPDDRAWI_DDRAWSURFACE_LCL lpDDSurface;
    DWORD dwFlags;
    HRESULT ddRVal;
} GETBLTSTATUS;

static DWORD impl_get_blt_status(void *data, CB1 orig)
{
    GETBLTSTATUS *s = data;

    /* Wgrana procesorem (tb_blt): skończona, choć układ rysuje dalej. Oryginał kazałby czekać na cały układ. */
    if (g_contexts && s->lpDDSurface && s->lpDDSurface == g_tb_last) {
        s->ddRVal = DD_OK;
        return DDHAL_DRIVER_HANDLED;
    }
    /* Przy kontekście D3D (win2d) odpowiadamy sami, gdy oryginał nie ma nic w listach; jego
     * GetBltStatus najpierw kończyłby nasze operacje (w Tibii 7.6 0,5 ms na klatkę, docs/11). */
    if (!s->lpDDSurface
        || (g_contexts && (!win2d_allowed() || (!g_pending && !orig_ring_empty()))))
        return call_orig(orig, data);
    s->ddRVal = DD_OK;
    if (s->dwFlags & DDGBS_ISBLTDONE) {
        if (busy_with(vid(s->lpDDSurface))
            || (g_contexts && !g_pending && ((rd(R_LIST) & LIST_BUSY)
                                             || (rd(R_ENGINE) & ENG_ALL_IDLE) != ENG_ALL_IDLE)))
            s->ddRVal = DDERR_WASSTILLDRAWING;
    } else if (flippable(s->lpDDSurface) && !(rd(R_STATUS) & ST_FLIP_DONE)) {
        s->ddRVal = DDERR_WASSTILLDRAWING;  /* DDGBS_CANBLT przy oczekującym Flipie */
    }
    {
        TRIDEV_RING *ring = measure_ring();
        if (ring && ring->events)
            qstat_event(0);
    }
    return DDHAL_DRIVER_HANDLED;
}

/* ---------- N1b: Flip, GetFlipStatus ---------- */

static BYTE crtc_rd(BYTE idx)
{
    BYTE v;

    if (g_crtc_mmio) {
        *(volatile BYTE *)(g_mmio + 0x3D4) = idx;
        return *(volatile BYTE *)(g_mmio + 0x3D5);
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"((WORD)0x3D5));
    return v;
}

static void crtc_wr(BYTE idx, BYTE v)
{
    if (g_crtc_mmio) {
        *(volatile BYTE *)(g_mmio + 0x3D4) = idx;
        *(volatile BYTE *)(g_mmio + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

/* bus128 (diagnoza, docs/33): .drv przy każdej zmianie trybu przelicza G+0x5E bit 2 ze zworki
 * (GR B8), a oba HAL-e budują z niego bit 17 dwordu 0x2124 (bajt 0x2126 bit 1). Ustawiamy flagę
 * i bit, a potem resetujemy jednostkę AGP (dwa impulsy CR3A bit 2, jak .drv i mini-VDD): bez
 * resetu listy komend przestają działać do wyłączenia zasilania. Pierścień oryginału jest
 * po DriverInit pusty; przy zajętym silniku nic nie zmieniamy. */
static void agp_reset(void)
{
    BYTE v = crtc_rd(0x3A);
    crtc_wr(0x3A, (BYTE)(v | 4));
    crtc_wr(0x3A, (BYTE)(v & ~4));
    crtc_wr(0x3A, (BYTE)(v | 4));
    crtc_wr(0x3A, (BYTE)(v & ~4));
}

/* Cały układ bezczynny (lista, 2D, 3D): ten sam warunek co .drv przy obiekcie DirectDraw. */
static int all_idle(void)
{
    return !eng_wait(R_LIST, LIST_BUSY, 0, 100) && !eng_wait(R_ENGINE, 0xC1FF77FFu, 0x80AA02FFu, 100);
}

static int g_bus128;                        /* bus128=1 w HAL.INI przy ostatnim DriverInit */

/* .drv przelicza flagę ze zworki przy zmianie trybu, także po naszym DriverInit, więc
 * sprawdzamy ją też przy każdym Flipie. */
static void bus128_check(void)
{
    if (!g_bus128 || (g_G[G_FLAGS5E] & 4) || !all_idle())
        return;
    g_G[G_FLAGS5E] |= 4;
    g_mmio[0x2126] |= 2;
    agp_reset();
}

/* Czytane przy każdym DriverInit, żeby włączać i wyłączać bez restartu Windows. Po wyłączeniu
 * .drv sam przywraca flagę i 0x2126 ze zworki, a my dokładamy reset AGP. */
static void bus128_apply(void)
{
    int was = g_bus128;

    g_bus128 = GetPrivateProfileIntA("new", "bus128", 0, MODE_FILE) != 0;
    if (!g_bus128) {
        if (was && !(g_G[G_FLAGS5E] & 4) && !(g_mmio[0x2126] & 2) && all_idle())
            agp_reset();
        return;
    }
    bus128_check();
}

/* agpwc (docs/33, D7): MTRR1 F0000000-F1FFFFFF, dolna połowa apertury AGP ze stertą tekstur
 * DirectDraw, z UC na WC przez TRIDMSR.VXD z katalogu SYSTEM (tools/tecra/bench/tridmsr.s).
 * Zmieniamy tylko dokładnie ten układ (baza F0000000, maska FE000800, typ UC albo WC); VxD
 * sprawdza to drugi raz przed zapisem. Czytane przy każdym DriverInit; po wyłączeniu opcji
 * przywracamy UC, jeśli przełączyliśmy w tym procesie. Restart Windows i tak wraca do UC. */
#define AGPWC_VXD "\\\\.\\TRIDMSR.VXD"
static int g_agpwc_ours;
static long g_agpwc_state;                  /* new_agpwc_state() */
static DWORD g_agpwc_val;

static void agpwc_apply(void)
{
    static DWORD r[100];
    DWORD in[4], o[4] = { 0, 0, 0, 0 }, ret = 0, base, mask;
    int want = GetPrivateProfileIntA("new", "agpwc", 0, MODE_FILE) != 0;
    HANDLE h;

    if (!want && !g_agpwc_ours) {
        g_agpwc_state = 0;
        return;
    }
    h = CreateFileA(AGPWC_VXD, 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        g_agpwc_state = -1;
        g_agpwc_val = GetLastError();
        return;
    }
    if (!DeviceIoControl(h, 1, NULL, 0, r, sizeof r, &ret, NULL) || r[0] != 0x5252544Du
        || (r[2] & 0xFF) < 2) {
        g_agpwc_state = -2;
        goto out;
    }
    base = r[6 + 4];                        /* MTRR1: base lo, mask lo */
    mask = r[6 + 4 + 2];
    g_agpwc_val = base;
    if (mask != 0xFE000800u || (base & ~0xFFu) != 0xF0000000u || (base & 0xFF) > 1) {
        g_agpwc_state = -3;
        goto out;
    }
    if ((base & 0xFF) == (DWORD)want) {
        g_agpwc_state = want ? 2 : 0;
        if (!want)
            g_agpwc_ours = 0;
        goto out;
    }
    in[0] = 1;
    in[1] = base;
    in[2] = mask;
    in[3] = (DWORD)want;
    if (!DeviceIoControl(h, 2, in, sizeof in, o, sizeof o, &ret, NULL)) {
        g_agpwc_state = -4;
        goto out;
    }
    g_agpwc_val = o[3];
    g_agpwc_ours = want;
    g_agpwc_state = want ? 1 : 3;
out:
    CloseHandle(h);
}

long new_agpwc_state(DWORD *val)
{
    if (val)
        *val = g_agpwc_val;
    return g_agpwc_state;
}

/* NOVSYNC: bit 2 CR51 (nowy początek obrazu od razu, nie przy odświeżeniu; ENGTEST)
 * i bit 14 G+0x56, który czyta oryginał (przy nim nie śledzi oczekujących Flipów). */
static void set_novsync(int on)
{
    BYTE cr = crtc_rd(0x51), want = on ? (BYTE)(cr | 4) : (BYTE)(cr & ~4);

    if (want != cr)
        crtc_wr(0x51, want);
    if (on)
        __atomic_fetch_or((volatile DWORD *)(g_G + G_FLAGS56), F56_NOVSYNC, __ATOMIC_SEQ_CST);
    else
        __atomic_fetch_and((volatile DWORD *)(g_G + G_FLAGS56), ~F56_NOVSYNC, __ATOMIC_SEQ_CST);
}

/* maxq (docs/44, krok 2): oryginał po Flipie zostawia zamknięte listy w pierścieniu, więc układ
 * rysuje jedną klatkę, a do dwóch następnych czeka i obraz spóźnia się o ten czas. Uruchamiamy je
 * po kolei funkcją oryginału, która przed każdą czeka na bezczynność układu, aż układ zacznie
 * najstarszą z maxq ostatnich klatek (kick_trim). Bez Windows na ekranie (DOS w pełnym ekranie)
 * rejestrów nie ruszamy. */
static void trim_queue(void)
{
    kick_end(&g_kick, &k_kick);
    if (!(g56() & (F56_BACKGROUND | F56_VGA_DOS | F56_NO_CMDLIST)))
        kick_trim(&g_kick, &k_kick, g_maxq);
}

#define FLIP_OK_FLAGS (DDFLIP_WAIT | DDFLIP_NOVSYNC | DDFLIP_DONOTWAIT)

static DWORD impl_flip(void *data, CB1 orig)
{
    DDHAL_FLIPDATA *f = data;
    LPDDRAWI_DDRAWSURFACE_LCL cur = f->lpSurfCurr, tgt = f->lpSurfTarg;
    DWORD g, old_off, new_off, start, pan, size;

    bus128_check();
    /* novsync=1: bez vsync niezależnie od aplikacji (przed przekazaniem do oryginału, który
     * przy D3D robi Flip sam i też honoruje tę flagę). */
    if (g_groups & NEW_NOVSYNC)
        f->dwFlags |= DDFLIP_NOVSYNC;
    else if (g_groups & NEW_FORCEVSYNC)
        f->dwFlags &= ~DDFLIP_NOVSYNC;      /* diagnoza: zawsze z vsync, także gdy aplikacja nie chce */
    if (g_contexts || !cur || !tgt || special(cur) || special(tgt) || (f->dwFlags & ~FLIP_OK_FLAGS)
        || (*(volatile DWORD *)(g_G + G_FLAGS62) & 0xC)) {
        DWORD r;
        gate_before(1);
        r = call_orig(orig, data);          /* nakładki, przeplot, stereo, inna ścieżka ekranu */
        if (g_contexts && tgt && !special(tgt) && r == DDHAL_DRIVER_HANDLED && f->ddRVal == DD_OK) {
            trim_queue();
            kick_frame(&g_kick);
            kick(1);
        }
        if (r == DDHAL_DRIVER_HANDLED && f->ddRVal == DD_OK)
            gate_after();
        return r;
    }
    g = g56();
    if (g & F56_BACKGROUND) {
        f->ddRVal = DD_OK;                  /* jak oryginał */
        return DDHAL_DRIVER_HANDLED;
    }
    if (g & F56_VGA_DOS)
        return call_orig(orig, data);
    /* Poprzednia zmiana początku obrazu jeszcze czeka: runtime ponowi przy DDFLIP_WAIT. */
    if (!(rd(R_STATUS) & ST_FLIP_DONE)) {
        f->ddRVal = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
    g_flip_pending = 0;
    if (busy_with(vid(tgt))) {
        if (f->dwFlags & DDFLIP_DONOTWAIT) {
            f->ddRVal = DDERR_WASSTILLDRAWING;
            return DDHAL_DRIVER_HANDLED;
        }
        new_quiesce();                      /* nie pokazywać bufora w trakcie rysowania */
    }
    old_off = vid(cur) - g_fb;
    new_off = vid(tgt) - g_fb;
    if (old_off >= FB_SIZE || new_off >= FB_SIZE)
        return call_orig(orig, data);
    /* Przesunięcie okna (panning) zostaje takie, jakie jest: bierzemy je z bieżącego 0x216C. */
    start = rd(R_START) & 0x01FFFFFCu;
    size = (DWORD)cur->lpGbl->lPitch * cur->lpGbl->wHeight;
    pan = start - old_off;
    if (start < old_off || pan >= size)
        pan = 0;
    eng_enter();
    set_novsync((f->dwFlags & DDFLIP_NOVSYNC) != 0);
    wr(R_START, ((new_off + pan) & 0x01FFFFFCu) | 0x06000000u);
    eng_leave();
    g_flip_old = vid(cur);
    g_flip_pending = 1;
    f->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

/* Układ danych GetFlipStatus wg DDK, jak GetBltStatus. */
static DWORD impl_get_flip_status(void *data, CB1 orig)
{
    GETBLTSTATUS *s = data;

    if (g_contexts || !s->lpDDSurface)
        return call_orig(orig, data);
    s->ddRVal = DD_OK;
    if (!(rd(R_STATUS) & ST_FLIP_DONE))
        s->ddRVal = DDERR_WASSTILLDRAWING;
    else if ((s->dwFlags & DDGFS_CANFLIP) && g_pending && !eng_idle())
        s->ddRVal = DDERR_WASSTILLDRAWING;  /* jak oryginał: silnik 2D jeszcze pracuje */
    else
        g_flip_pending = 0;
    return DDHAL_DRIVER_HANDLED;
}

/* ---------- tablica podmian ---------- */

#define FIELD(type, member) (offsetof(type, member) / 4)

static const struct {
    DWORD id;
    DWORD group;                            /* 0: zawsze w trybie new */
    IMPL impl;
} k_impl[] = {
    { TRIDEV_ID(TRIDEV_TAB_DD, FIELD(DDHAL_DDCALLBACKS, CreateSurface)), 0, impl_create_surface },
    { TRIDEV_ID(TRIDEV_TAB_D3D, FIELD(D3DHAL_CALLBACKS, ContextCreate)), 0, impl_context_create },
    { TRIDEV_ID(TRIDEV_TAB_D3D, FIELD(D3DHAL_CALLBACKS, ContextDestroy)), 0, impl_context_destroy },
    { TRIDEV_ID(TRIDEV_TAB_D3D3, FIELD(D3DHAL_CALLBACKS3, DrawPrimitives2)), 0, impl_dp2 },
    { TRIDEV_ID(TRIDEV_TAB_D3D3, FIELD(D3DHAL_CALLBACKS3, Clear2)), 0, impl_clear },
    { TRIDEV_ID(TRIDEV_TAB_D3D2, FIELD(D3DHAL_CALLBACKS2, Clear)), 0, impl_clear },
    { TRIDEV_ID(TRIDEV_TAB_D3D2, FIELD(D3DHAL_CALLBACKS2, SetRenderTarget)), 0, impl_set_target },
    { TRIDEV_ID(TRIDEV_TAB_MISC2, FIELD(DDHAL_DDMISCELLANEOUS2CALLBACKS, CreateSurfaceEx)), 0,
      impl_create_surface_ex },
    { TRIDEV_ID(TRIDEV_TAB_MISC2, FIELD(DDHAL_DDMISCELLANEOUS2CALLBACKS, DestroyDDLocal)), 0,
      impl_destroy_ddlocal },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, DestroySurface)), NEW_BLT, impl_destroy_surface },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, Blt)), NEW_BLT, impl_blt },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, SetColorKey)), NEW_BLT, impl_set_key },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, Lock)), NEW_LOCK, impl_lock },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, Unlock)), NEW_LOCK, impl_unlock },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, GetBltStatus)), NEW_STATUS,
      impl_get_blt_status },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, Flip)), NEW_FLIP, impl_flip },
    { TRIDEV_ID(TRIDEV_TAB_SURF, FIELD(DDHAL_DDSURFACECALLBACKS, GetFlipStatus)), NEW_STATUS,
      impl_get_flip_status },
};

IMPL new_impl_for(DWORD id)
{
    unsigned k;

    if (!g_G)
        return NULL;
    for (k = 0; k < sizeof k_impl / sizeof k_impl[0]; k++)
        if (k_impl[k].id == id && (!k_impl[k].group || (g_groups & k_impl[k].group)))
            return k_impl[k].impl;
    return NULL;
}

void new_z16(void *gd)
{
    D3DHAL_GLOBALDRIVERDATA *d = gd;

    if (!g_G || !(g_groups & NEW_Z16) || !d || d->dwSize != sizeof *d
        || !(d->hwCaps.dwDeviceZBufferBitDepth & DDBD_16))
        return;
    d->hwCaps.dwDeviceZBufferBitDepth = DDBD_16;
    g_groups |= NEW_Z16_ON;
}

DWORD new_groups(void)
{
    return g_groups;
}

/* ---------- inicjalizacja ---------- */

/* Czy załadowany oryginał to wersja, dla której opisane jest jego zachowanie. */
static int original_known(HMODULE m)
{
    BYTE *base = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);

    return nt->FileHeader.TimeDateStamp == ORIG_TIMESTAMP
        && nt->OptionalHeader.SizeOfImage == ORIG_IMAGESIZE;
}

int new_original_known(HMODULE original)
{
    return original && original_known(original);
}

/* Cykle RDTSC na milisekundę, z licznika wydajności (2 ms czekania). Zmiana taktowania
 * (SpeedStep) przesuwa limity czekania najwyżej kilkukrotnie, co tu nie przeszkadza. */
static unsigned long long calibrate(void)
{
    LARGE_INTEGER f, a, b;
    unsigned long long t0, t1;

    if (!QueryPerformanceFrequency(&f) || !f.QuadPart)
        return 1000000;                     /* 1 GHz: limity najwyżej trochę za krótkie */
    QueryPerformanceCounter(&a);
    t0 = rdtsc();
    do
        QueryPerformanceCounter(&b);
    while ((b.QuadPart - a.QuadPart) * 500 < f.QuadPart);
    t1 = rdtsc();
    return (t1 - t0) * (unsigned long long)f.QuadPart / ((b.QuadPart - a.QuadPart) * 1000);
}

static DWORD read_groups(void)
{
    static const struct { const char *key; DWORD bit; } k[] = {
        { "blt", NEW_BLT }, { "lock", NEW_LOCK }, { "flip", NEW_FLIP }, { "status", NEW_STATUS },
        { "queue", NEW_QUEUE },
    };
    DWORD g = 0;
    unsigned i;

    for (i = 0; i < sizeof k / sizeof k[0]; i++)
        if (GetPrivateProfileIntA("new", k[i].key, 1, MODE_FILE))
            g |= k[i].bit;
    if (GetPrivateProfileIntA("new", "e1", 0, MODE_FILE))
        g |= NEW_E1;
    if (GetPrivateProfileIntA("new", "novsync", 0, MODE_FILE))
        g |= NEW_NOVSYNC;
    if (GetPrivateProfileIntA("new", "forcevsync", 0, MODE_FILE))
        g |= NEW_FORCEVSYNC;
    return g;
}

/* DeviceIoControl oryginału: przydział AGP list idzie do mini-VDD tylko raz, potem oddajemy
 * zachowany wynik (obszar zostaje przydzielony, adresy w listach ICD nie tracą ważności). */
static BOOL WINAPI agp_dioc(HANDLE h, DWORD code, LPVOID in, DWORD nin, LPVOID out, DWORD nout,
                            LPDWORD ret, LPOVERLAPPED ov)
{
    BOOL ok;

    if (code != IOCTL_AGPALLOC || !in || !out || nin < sizeof g_agp || nout < sizeof g_agp)
        return g_dioc(h, code, in, nin, out, nout, ret, ov);
    if (g_agp_have) {
        DWORD want = ((DWORD *)in)[0];
        CopyMemory(out, g_agp, sizeof g_agp);
        ((DWORD *)out)[0] = want;
        ((DWORD *)out)[1] = g_agp[2] != want;
        if (ret)
            *ret = sizeof g_agp;
        g_agp_reuses++;
        return TRUE;
    }
    ok = g_dioc(h, code, in, nin, out, nout, ret, ov);
    if (ok && ((DWORD *)out)[2] && ((DWORD *)out)[3] && ((DWORD *)out)[4]) {
        CopyMemory(g_agp, out, sizeof g_agp);
        g_agp_have = 1;
    }
    g_agp_ioctls++;
    return ok;
}

/* Podmienia DeviceIoControl w tablicy importów oryginału (jest zapisywalna, docs/04). */
static int hook_dioc(HMODULE m)
{
    BYTE *b = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d;
    FARPROC f = GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "DeviceIoControl");

    if (!f || !dd->VirtualAddress)
        return 0;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); d->Name; d++) {
        DWORD *iat;
        if (lstrcmpiA((char *)(b + d->Name), "KERNEL32.DLL") || !d->FirstThunk)
            continue;
        for (iat = (DWORD *)(b + d->FirstThunk); *iat; iat++)
            if (*iat == (DWORD)f) {
                g_dioc = (DIOC)f;
                *iat = (DWORD)agp_dioc;
                return 1;
            }
    }
    return 0;
}

void new_pre_init(HMODULE original)
{
    W16LOCK w;
    int locked = 0;

    if (!g_hooked && original_known(original))
        g_hooked = hook_dioc(original);
    if (!g_G)
        return;
    g_window_flag = NULL;
    /* Ponowny DriverInit (nowy obiekt sterownika albo zmiana trybu). */
    if (w16_init(&w) == 0) {
        w.enter(w.lock);
        locked = 1;
    }
    orig_handoff();
    new_yield_icd();
    if (g_icd) {
        g_icd->list_free = 0;
        g_icd->flags &= ~TRIDICD_F_LISTS;
        g_icd->list_gen++;
    }
    if (!g_contexts)
        orig_mmio(0);
    if (locked)
        w.leave(w.lock);
}

int new_init(HMODULE original, BYTE *g)
{
    if (!g_G) {
        if (!original_known(original) || !g)
            return -1;
        g_mmio = *(volatile BYTE **)(g + G_MMIO);
        g_fb = *(DWORD *)(g + G_FB);
        if (!g_mmio || !g_fb)
            return -2;
        g_cmdlist_ok = !(*(DWORD *)(g + G_FLAGS56) & F56_NO_CMDLIST);
        g_crtc_mmio = (*(DWORD *)(g + G_FLAGS62) & 0x04000000u) != 0;
        g_cyc_ms = calibrate();
        g_groups = read_groups();
        g_orig = (BYTE *)original;
        g_G = g;
        ta_params();
    }
    g_q_live = 0;                           /* .drv zmienia kolejkę przy obiekcie sterownika */
    if (!g_pending)
        q_params();
    /* Po każdym DriverInit (pierścień oryginału jest wtedy pusty): poza D3D oryginał na MMIO. */
    if (!g_contexts)
        orig_mmio(1);
    g_groups &= ~(NEW_Z16 | NEW_Z16_ON | NEW_NOPAGELOCK);
    if (GetPrivateProfileIntA("new", "z16", 0, MODE_FILE))
        g_groups |= NEW_Z16;
    if (GetPrivateProfileIntA("new", "nopagelock", 1, MODE_FILE))
        g_groups |= NEW_NOPAGELOCK;
    bus128_apply();
    agpwc_apply();
    icd_publish();
    return 0;
}
