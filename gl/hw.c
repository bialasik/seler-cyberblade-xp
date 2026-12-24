/*
 * tridgl.dll: dostęp do układu (etap G2, docs/07-opengl.md, „G2: dostęp ICD do układu”).
 *
 * Adresy układu i stan silnika daje nasz HAL w bloku TRIDICD (hal/tridicd.h). Każdy
 * dostęp do układu odbywa się pod Win16Mutex (hal/w16lock.h), tak jak GDI i callbacki
 * HAL-a: tgl_hw_enter bierze blokadę, sprawdza, czy silnik może być nasz (brak kontekstu
 * D3D oryginału, Windows na pierwszym planie, pamięć VGA nie u DOS-a), przejmuje go od
 * HAL-a według protokołu owner i zapala bajt G+0x88 (VDD nie przełączy wtedy ekranu);
 * tgl_hw_leave gasi bajt i oddaje blokadę. Blokadę trzymamy krótko: listy budujemy bez
 * niej, a przy czekaniu na układ oddajemy ją między odczytami.
 *
 * Blok powstaje przy DriverInit HAL-a, czyli przy pierwszym obiekcie DirectDraw w systemie.
 * Gdy go nie ma, tgl_hw_open bierze obiekt DirectDraw procesu (surf.c, ten sam, który daje
 * powierzchnie buforów) i trzyma go do ostatniego tgl_hw_close.
 *
 * Kod własny; pola G i rejestry według docs/03 i docs/06.
 */
#include "tgl.h"
#include "../hal/w16lock.h"
#include "../hal/tridicd.h"
#include "cpuprof.h"

/* Reset układu (hang.c) jest tylko w ICD. Glide kompiluje ten sam plik bez niego: ma własny (glide/hang.c), a o limicie
 * czekania dowiaduje się z tgl_log. */
#ifndef TGL_ICD
#define tgl_hang() 0
#define tgl_hang_busy 0
#define tgl_hang_watch(on) ((void)0)
#define tgl_lists_lost(epoch) ((void)0)
#endif

static struct {
    CRITICAL_SECTION cs;
    LONG refs;
    HANDLE map;
    TRIDICD *sh;
    W16LOCK w16;
    int w16_ok;
    int dd_ref;                     /* odwołanie do obiektu DirectDraw (tgl_dd_acquire) */
    HANDLE own_map;                 /* TGL_OWNER_NAME: proces, który ma bufory list ICD */
    volatile LONG *own_pid;
    volatile BYTE *mmio;
    BYTE *g;
    unsigned long long cyc_ms;      /* cykle RDTSC na milisekundę, do limitów czekania */
} hw;

unsigned long long tgl_cyc_ms(void)
{
    return hw.cyc_ms;
}

static inline unsigned long long rdtsc(void)
{
    unsigned int lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (unsigned long long)hi << 32 | lo;
}

DWORD tgl_hw_rd(DWORD reg)
{
    return *(volatile DWORD *)(hw.mmio + reg);
}

void tgl_hw_wr(DWORD reg, DWORD v)
{
    *(volatile DWORD *)(hw.mmio + reg) = v;
}

/* Czeka, aż (rejestr & mask) == want, najwyżej ms milisekund. 0: spełnione. */
static int hw_wait(DWORD reg, DWORD mask, DWORD want, DWORD ms)
{
    unsigned long long t0, limit;

    if ((tgl_hw_rd(reg) & mask) == want)
        return 0;
    t0 = rdtsc();
    limit = hw.cyc_ms * ms;
    while ((tgl_hw_rd(reg) & mask) != want)
        if (rdtsc() - t0 > limit) {
            __atomic_add_fetch(&hw.sh->timeouts, 1, __ATOMIC_RELAXED);
            tgl_log("hw: limit czekania na %04lx & %08lx = %08lx: 2120 %08lx 2370 %08lx 2800 %08lx",
                    reg, mask, want, tgl_hw_rd(TRIDICD_R_STATUS), tgl_hw_rd(TRIDICD_R_LIST),
                    tgl_hw_rd(TRIDICD_R_ENGINE));
            return -1;
        }
    return 0;
}

static unsigned long long calibrate(void)
{
    LARGE_INTEGER f, a, b;
    unsigned long long t0, t1;

    if (!QueryPerformanceFrequency(&f) || !f.QuadPart)
        return 1000000;
    QueryPerformanceCounter(&a);
    t0 = rdtsc();
    do
        QueryPerformanceCounter(&b);
    while ((b.QuadPart - a.QuadPart) * 500 < f.QuadPart);
    t1 = rdtsc();
    return (t1 - t0) * (unsigned long long)f.QuadPart / ((b.QuadPart - a.QuadPart) * 1000);
}

/* ------------------------------------------------------------ blok HAL-a */

static int map_open(void)
{
    TRIDICD *s;

    if (hw.sh)
        return 1;
    hw.map = OpenFileMappingA(FILE_MAP_WRITE, FALSE, TRIDICD_NAME);
    if (!hw.map)
        return 0;
    s = (TRIDICD *)MapViewOfFile(hw.map, FILE_MAP_WRITE, 0, 0, 0);
    if (!s || s->magic != TRIDICD_MAGIC || s->version != TRIDICD_VERSION
        || s->size < sizeof(TRIDICD) || !s->mmio || !s->g_flat) {
        tgl_log("hw: blok %s nieważny (magic %08lx, wersja %lu)", TRIDICD_NAME,
                s ? (DWORD)s->magic : 0, s ? (DWORD)s->version : 0);
        if (s)
            UnmapViewOfFile(s);
        CloseHandle(hw.map);
        hw.map = NULL;
        return 0;
    }
    hw.sh = s;
    hw.mmio = (volatile BYTE *)s->mmio;
    hw.g = (BYTE *)s->g_flat;
    return 1;
}

static void map_close(void)
{
    if (hw.sh)
        UnmapViewOfFile(hw.sh);
    if (hw.map)
        CloseHandle(hw.map);
    hw.sh = NULL;
    hw.map = NULL;
    hw.mmio = NULL;
    hw.g = NULL;
}

/* ------------------------------------------------------------ silnik */

int tgl_hw_enter(void)
{
    TRIDICD *s = hw.sh;
    int r;

    if (!s || !hw.w16_ok)
        return TGL_HW_NONE;
    hw.w16.enter(hw.w16.lock);
    if (s->magic != TRIDICD_MAGIC || !(s->flags & TRIDICD_F_NEW)) {
        r = TGL_HW_NONE;
        goto fail;
    }
    if (s->d3d_contexts > 0) {
        r = TGL_HW_D3D;
        goto fail;
    }
    if (*(volatile DWORD *)(hw.g + TRIDICD_G_FLAGS56) & TRIDICD_F56_LOST) {
        r = TGL_HW_LOST;
        goto fail;
    }
    *(volatile BYTE *)(hw.g + TRIDICD_G_BUSY) = 0xFF;
    /* Kolejkę zapisów w pamięci karty włącza nie tylko HAL: .drv włącza ją sam, gdy znika
     * ostatni obiekt DirectDraw (G3, docs/07). Listy działają bez niej (oryginał wyłącza ją
     * przed listami, docs/06), więc sprawdzamy ją przy każdym wejściu: jeden odczyt. */
    if (s->owner != TRIDICD_OWNER_ICD || (tgl_hw_rd(TRIDICD_R_3DEN) & TRIDICD_Q_EN)) {
        /* HAL albo GDI mogły zostawić operacje 2D, także w kolejce. */
        if (hw_wait(TRIDICD_R_STATUS, TRIDICD_ST_QUEUED, 0, 200)
            || hw_wait(TRIDICD_R_ENGINE, 0x80000000u, 0x80000000u, 100)) {
            *(volatile BYTE *)(hw.g + TRIDICD_G_BUSY) = 0;
            r = TGL_HW_TIMEOUT;
            goto fail;
        }
        if (tgl_hw_rd(TRIDICD_R_3DEN) & TRIDICD_Q_EN)
            tgl_hw_wr(TRIDICD_R_3DEN, tgl_hw_rd(TRIDICD_R_3DEN) & ~TRIDICD_Q_EN);
        if (s->owner != TRIDICD_OWNER_ICD) {
            s->owner = TRIDICD_OWNER_ICD;
            __atomic_add_fetch(&s->icd_takes, 1, __ATOMIC_RELAXED);
        }
    }
    return TGL_HW_OK;
fail:
    hw.w16.leave(hw.w16.lock);
    return r;
}

void tgl_hw_leave(void)
{
    *(volatile BYTE *)(hw.g + TRIDICD_G_BUSY) = 0;
    hw.w16.leave(hw.w16.lock);
}

/* ------------------------------------------------------------ listy (G4) */

/*
 * Listy ICD idą w wolne bufory AGP oryginału (maska list_free z bloku HAL-a). Dzielimy je
 * na dwa odcinki: w jednym CPU pisze następną listę, gdy układ wykonuje listę z drugiego.
 * Każda lista zaczyna się na początku odcinka. Przed uruchomieniem listy czekamy na koniec
 * poprzedniej (oryginał też zawsze czeka na bezczynność, pytanie 1 w docs/06 otwarte), więc
 * odcinek, do którego wracamy, jest już wolny. Uruchomienie jak w LISTTEST (docs/05):
 * 0x236C, 0x234C (długość), 0x2350 (adres AGP), 0x2354, 0x2368 (tryb startu z bloku).
 */
#define LIST_NOP   0xFF800000u
#define LIST_SEGS  2
#define LIST_SLACK 64u                      /* słów zapasu za tgl_list.end */

struct tgl_list tgl_list;
DWORD tgl_list_epoch, tgl_done_epoch;
volatile int tgl_flip_wait;
/* Buforów Flipu (surf.c). Przy trzech następna klatka rysuje do bufora zdjętego z ekranu klatkę
 * wcześniej: zamiast czekać na przyjęcie zmiany przed następną listą (tgl_flip_wait) sprawdzamy
 * przyjęcie poprzedniej zmiany przed zapisem kolejnej (flip_acc). */
int tgl_flip_bufs = 2;
static int flip_acc;
struct tgl_prof tgl_prof;

/* Flip przez CPU (surf.c present_flip): flip_next = adres | 1 dla listy, którą zamyka
 * tgl_list_cut_flip; po jej uruchomieniu przechodzi do flip_pend, a flip_commit wpisuje
 * 0x216C przez MMIO, gdy układ stoi (list_idle przed następną listą albo wątek lazyfinish). */
static DWORD flip_next;
static volatile DWORD flip_pend;
static volatile LONG flip_busy;

static void flip_commit(void)
{
    DWORD v = __atomic_exchange_n(&flip_pend, 0, __ATOMIC_SEQ_CST);

    if (v) {
        unsigned long long t1 = tgl_tsc();
        /* Sam zapis, bez czekania na przyjęcie zmiany (0x2120 bit 2): czeka na nie dopiero
         * list_idle przed następną listą (tgl_flip_wait), zwykle już po fakcie. Czekanie
         * tutaj, w wątku list o najwyższym priorytecie, zabierało grze ok. 0,4 ms na klatkę. */
        __atomic_store_n(&flip_busy, 1, __ATOMIC_SEQ_CST);
        if (tgl_flip_bufs >= 3 && flip_acc && hw.mmio)
            hw_wait(TRIDICD_R_STATUS, 4u, 4u, 50);  /* zwykle przyjęta klatkę temu */
        if (hw.mmio && tgl_hw_enter() == TGL_HW_OK) {
            tgl_hw_wr(0x216C, (v & 0x01FFFFFCu) | 0x06000000u);
            tgl_hw_leave();
            if (tgl_flip_bufs >= 3)
                flip_acc = 1;
            else
                tgl_flip_wait = 1;
        }
        __atomic_store_n(&flip_busy, 0, __ATOMIC_SEQ_CST);
        TP_ADD(TP_FLIPWAIT, t1);
    } else {
        while (__atomic_load_n(&flip_busy, __ATOMIC_SEQ_CST))
            Sleep(0);
    }
}

static int list_flush(void);

void tgl_list_flip_after(DWORD off)
{
    flip_next = (off & 0x01FFFFFCu) | 1u;
    tgl_list_cut_flip();
    if (tgl_list.ok && tgl_list.p == tgl_list.base)
        list_flush();                       /* pusta lista: Flip od razu oczekujący */
}

static struct {
    int n;
    DWORD *lin[LIST_SEGS];
    DWORD agp[LIST_SEGS];
    DWORD words;                    /* pojemność odcinka w słowach */
    DWORD gen;
    int cur;
    int busy[LIST_SEGS];            /* uruchomiony, koniec niepotwierdzony */
    int cut;                        /* lista zamknięta (Flip): bez przedłużania, następny zapis
                                     * dopiero po jej uruchomieniu */
    int flip_in;                    /* w zapisywanej liście jest zapis 0x216C */
    DWORD kicks, timeouts;
} ls;

static inline void wc_flush(void)
{
    /* Bufor AGP jest zapisywany z łączeniem zapisów: operacja z LOCK opróżnia bufory WC. */
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
}

static int engine_idle(void)
{
    return !tgl_hang_busy && !(tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY)
        && !(tgl_hw_rd(TRIDICD_R_STATUS) & TRIDICD_ST_QUEUED)
        && (tgl_hw_rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE;
}

/* Bez blokady: same odczyty stanu. Trzy odczyty „bezczynny” z rzędu, jak w LISTTEST. */
static int list_idle(DWORD ms)
{
    unsigned long long t0, limit;
    int ok = 0;

    if (!hw.mmio || tgl_cfg.nokick)
        return 0;
    t0 = rdtsc();
    limit = hw.cyc_ms * ms;
    while (ok < 3) {
        ok = engine_idle() ? ok + 1 : 0;
        if (ok < 3 && rdtsc() - t0 > limit) {
            if (tgl_hang()) {               /* układ pracuje dalej albo jest już po resecie */
                t0 = rdtsc();
                continue;
            }
            ls.timeouts++;
            if (hw.sh)
                __atomic_add_fetch(&hw.sh->timeouts, 1, __ATOMIC_RELAXED);
            tgl_log("hw: lista nie skończyła się w %lu ms: 2120 %08lx 2370 %08lx 2800 %08lx",
                    ms, tgl_hw_rd(TRIDICD_R_STATUS), tgl_hw_rd(TRIDICD_R_LIST),
                    tgl_hw_rd(TRIDICD_R_ENGINE));
            return -1;
        }
    }
    for (ok = 0; ok < LIST_SEGS; ok++)
        ls.busy[ok] = 0;
    /* Skończone są listy już uruchomione, nie ta, którą właśnie zapisujemy: list_flush
     * czeka tu przed jej uruchomieniem, a jej tekstury są już oznaczone. */
    tgl_done_epoch = tgl_list_epoch;
    /* Układ stoi: klatka z poprzedniej listy cała narysowana, teraz zmiana początku obrazu.
     * Bufor schodzący z ekranu wolny dopiero po przyjęciu zmiany (bez synchronizacji
     * pionowej ok. 0,1 ms, docs/06). */
    flip_commit();
    if (tgl_flip_wait) {
        unsigned long long t1 = tgl_tsc();
        hw_wait(TRIDICD_R_STATUS, 4u, 4u, 50);
        tgl_flip_wait = 0;
        TP_ADD(TP_FLIPWAIT, t1);
    }
    return 0;
}

int tgl_list_idle(DWORD ms)
{
    tgl_list_take();
    return list_idle(ms);
}

/* Koniec pobierania listy przez układ (0x2370 bit 8 = 0, trzy odczyty z rzędu), bez
 * czekania na koniec rysowania. Bez blokady. 0 = pobrana. */
static int xfer_wait(DWORD ms)
{
    unsigned long long t0, limit;
    int ok = 0;

    t0 = rdtsc();
    limit = hw.cyc_ms * ms;
    while (ok < 3) {
        ok = !tgl_hang_busy && !(tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) ? ok + 1 : 0;
        if (ok < 3 && rdtsc() - t0 > limit) {
            if (tgl_hang()) {
                t0 = rdtsc();
                continue;
            }
            ls.timeouts++;
            if (hw.sh)
                __atomic_add_fetch(&hw.sh->timeouts, 1, __ATOMIC_RELAXED);
            tgl_log("hw: lista nie została pobrana w %lu ms: 2120 %08lx 2370 %08lx 2800 %08lx",
                    ms, tgl_hw_rd(TRIDICD_R_STATUS), tgl_hw_rd(TRIDICD_R_LIST),
                    tgl_hw_rd(TRIDICD_R_ENGINE));
            return -1;
        }
    }
    return 0;
}

static void seg_begin(void)
{
    DWORD cap = ls.words - LIST_SLACK, lim = (DWORD)tgl_cfg.listkb * 256u;

    if (ls.busy[ls.cur]) {
        unsigned long long t0 = tgl_tsc();
        list_idle(1000);
        TP_ADD(TP_SEGWAIT, t0);
    }
    tgl_list.base = tgl_list.p = ls.lin[ls.cur];
    tgl_list.end = tgl_list.base + (lim < cap ? lim : cap);
    tgl_list.cap = tgl_list.base + cap;
    tgl_list.fresh = TGL_LIST_NEW;
    tgl_list.owner = NULL;
    tgl_list.p2d = NULL;
    tgl_list.serial++;
    ls.cut = 0;
}

/* Diagnostyka: prędkość zapisu procesora do bufora list AGP (drugi odcinek, jeszcze nie
 * uruchomiony) i do zwykłej pamięci, słowami jak przy budowie listy. Pokazuje typ pamięci
 * odwzorowania (łączenie zapisów albo bez pamięci podręcznej). */
static void list_speed(void)
{
    enum { NMAX = 16384 };                  /* 64 KB */
    static DWORD ram[NMAX];
    volatile DWORD *dst[2];
    unsigned long long t[2];
    int k, i, rep;
    int N = ls.words < NMAX ? (int)ls.words : NMAX;    /* nie poza odcinek (docs/13 §2) */

    dst[0] = (volatile DWORD *)ls.lin[1];
    dst[1] = ram;
    for (k = 0; k < 2; k++) {
        unsigned long long best = ~0ull;
        for (rep = 0; rep < 3; rep++) {
            unsigned long long t0 = rdtsc();
            for (i = 0; i < N; i++)
                dst[k][i] = LIST_NOP;
            wc_flush();
            t0 = rdtsc() - t0;
            if (t0 < best)
                best = t0;
        }
        t[k] = best;
    }
    {
        unsigned long long t0 = rdtsc();
        volatile DWORD sum = 0;
        for (i = 0; i < 4096; i++)
            sum += dst[0][i];
        t0 = rdtsc() - t0;
        tgl_log("hw: zapis %d KB: lista AGP %lu us (%lu MB/s), pamięć %lu us; odczyt 16 KB listy %lu us",
                N >> 8, (DWORD)(t[0] * 1000 / hw.cyc_ms),
                (DWORD)(4ull * N * hw.cyc_ms / 1000 / (t[0] ? t[0] : 1)),
                (DWORD)(t[1] * 1000 / hw.cyc_ms), (DWORD)(t0 * 1000 / hw.cyc_ms));
    }
}

/*
 * Jeden autor list ICD na urządzenie (docs/13 §2, docs/27 W1). Bufory list i stan rejestrów
 * w układzie są wspólne, a protokół owner nie odróżnia dwóch procesów ICD: drugi proces
 * wszedłby do silnika bez czekania na listy pierwszego i zakładałby, że rejestry mają jego
 * stan. Właściciela trzyma nazwany blok (wspólny obszar Windows 9x) z PID-em. Drugi proces
 * dostaje odmowę i rysuje bez list, jak przy braku buforów. Właściciel, którego proces już
 * nie istnieje (awaria), nie blokuje następnych.
 */
#define TGL_OWNER_NAME "TridGlListOwner"

static int pid_alive(DWORD pid)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    DWORD code = 0;
    int alive;

    if (!h)
        return 0;
    alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

/* Pod Win16Mutex (tgl_hw_enter), więc bez wyścigu z innym procesem ICD. 1: listy nasze. */
static int owner_claim(void)
{
    DWORD me = GetCurrentProcessId(), cur;

    if (!hw.own_pid) {
        if (!hw.own_map)
            hw.own_map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096,
                                            TGL_OWNER_NAME);
        if (hw.own_map)
            hw.own_pid = (volatile LONG *)MapViewOfFile(hw.own_map, FILE_MAP_WRITE, 0, 0, 0);
        if (!hw.own_pid)
            return 1;                       /* bez bloku jak dotąd: jeden proces OpenGL */
    }
    cur = (DWORD)*hw.own_pid;
    if (cur && cur != me && pid_alive(cur))
        return 0;
    if (cur && cur != me)
        tgl_log("hw: listy ICD po zakończonym procesie %lx", cur);
    *hw.own_pid = (LONG)me;
    return 1;
}

static void owner_release(void)
{
    if (hw.own_pid && (DWORD)*hw.own_pid == GetCurrentProcessId())
        __sync_bool_compare_and_swap(hw.own_pid, (LONG)GetCurrentProcessId(), 0);
}

int tgl_list_open(void)
{
    TRIDICD *s = hw.sh;
    DWORD i, k = 0, idx[TRIDICD_LISTS];

    tgl_list_take();
    if (tgl_list.ok)
        return 1;
    if (!s || !(s->flags & TRIDICD_F_LISTS) || (i = (DWORD)tgl_hw_enter()) != TGL_HW_OK) {
        static int logged;
        if (logged++ < 4)
            tgl_log("hw: listy niedostępne: blok %s, flagi %lx, wejście %ld, 2120 %08lx 2800 %08lx"
                    " G+56 %08lx", s ? "jest" : "brak", s ? (DWORD)s->flags : 0,
                    s && (s->flags & TRIDICD_F_LISTS) ? (long)i : -99L,
                    hw.mmio ? tgl_hw_rd(TRIDICD_R_STATUS) : 0, hw.mmio ? tgl_hw_rd(TRIDICD_R_ENGINE) : 0,
                    hw.g ? *(volatile DWORD *)(hw.g + TRIDICD_G_FLAGS56) : 0);
        return 0;
    }
    if (!owner_claim()) {
        static int logged;
        tgl_hw_leave();
        if (logged++ < 2)
            tgl_log("hw: listy ICD ma inny proces (%lx), rysowanie bez list",
                    hw.own_pid ? (DWORD)*hw.own_pid : 0);
        return 0;
    }
    ls.gen = s->list_gen;
    for (i = 0; i < s->list_n && i < TRIDICD_LISTS; i++)
        if (s->list_free >> i & 1)
            idx[k++] = i;
    if (k >= 2) {
        ls.n = 2;
        ls.words = s->list_size / 4;
        for (i = 0; i < 2; i++) {
            ls.lin[i] = (DWORD *)s->list_lin[idx[i]];
            ls.agp[i] = s->list_agp[idx[i]];
        }
    } else if (k == 1) {
        ls.n = 2;
        ls.words = s->list_size / 8 & ~1023u;
        ls.lin[0] = (DWORD *)s->list_lin[idx[0]];
        ls.agp[0] = s->list_agp[idx[0]];
        ls.lin[1] = ls.lin[0] + ls.words;
        ls.agp[1] = ls.agp[0] + ls.words * 4;
    } else {
        ls.n = 0;
    }
    if (!ls.n || ls.words < 4096) {
        owner_release();
        tgl_hw_leave();
        tgl_log("hw: brak wolnych buforów list (maska %02lx)", (DWORD)s->list_free);
        return 0;
    }
    tgl_hw_leave();
    ls.cur = 0;
    ls.busy[0] = ls.busy[1] = 0;
    if (tgl_cfg.log)
        list_speed();
    tgl_list.ok = 1;
    seg_begin();
    tgl_log("hw: listy ICD: 2 odcinki po %lu KB (AGP %08lx, %08lx), pokolenie %lu, uruchomienie co %d KB",
            ls.words >> 8, ls.agp[0], ls.agp[1], ls.gen, tgl_cfg.listkb);
    tgl_hang_watch(1);
    return 1;
}

static void kq_stop(void);

#ifdef TGL_LISTCHECK
#include "lcheck.h"
#endif

void tgl_list_close(void)
{
    tgl_list_take();
    kq_stop();
    owner_release();
    if (!tgl_list.ok) {
        tgl_hang_watch(0);
        return;
    }
    tgl_list_flush();
    tgl_list_idle(1000);
    tgl_hang_watch(0);
#ifdef TGL_LISTCHECK
    lcheck_report();
#endif
    tgl_log("hw: listy ICD: uruchomień %lu, przekroczonych limitów %lu", ls.kicks, ls.timeouts);
    ZeroMemory(&tgl_list, sizeof tgl_list);
}

static int list_flush(void);

/* HAL odebrał bufory list (kontekst D3D oryginału albo ponowny DriverInit): od tej chwili
 * nie piszemy już do odcinków. Odczyt bez blokady, przed każdym przedłużeniem listy, nowym
 * odcinkiem i uzupełnieniem listy NOP-ami, żeby okno zapisu do cudzego bufora było krótkie
 * (najwyżej jedno przedłużenie, docs/13 §2). Pełna wyłączność wymagałaby list w RAM. */
/* Po utracie buforów wołający mogą jeszcze dopisać zarezerwowaną część (reserve w hwtri.c
 * nie sprawdza wyniku tgl_list_room): kierujemy ją do bufora w RAM, nigdy do AGP. Kolejne
 * rysowanie widzi tgl_list.ok = 0 i otwiera listy od nowa (seg_begin ustawia odcinek). */
#define SINK_WORDS 65536u
static DWORD list_sink_buf[SINK_WORDS];

static void list_sink(void)
{
    if (tgl_cfg.frontsort)
        hwtri_front_discard();
    tgl_lists_lost(tgl_list_epoch);
    tgl_list.base = tgl_list.p = list_sink_buf;
    tgl_list.cap = tgl_list.end = list_sink_buf + SINK_WORDS - LIST_SLACK;
    tgl_list.fresh = TGL_LIST_NEW;
    tgl_list.owner = NULL;
    tgl_list.p2d = NULL;
    tgl_list.ok = 0;
    ls.cut = 0;
    ls.flip_in = 0;
}

static int list_revoked(void)
{
    TRIDICD *s = hw.sh;

    if (!s || s->list_gen == ls.gen)
        return 0;
    if (tgl_list.ok)
        tgl_log("hw: HAL zabrał bufory list (pokolenie %lu, było %lu)", (DWORD)s->list_gen, ls.gen);
    list_sink();
    return 1;
}

/* Profil: kto wymusza uruchomienie listy (adres powrotu) i ile wtedy czeka. */
#define WHY_N 12
static struct { void *ra; DWORD n; unsigned long long t; } why[WHY_N];

static void why_add(void *ra, unsigned long long t)
{
    int i;
    for (i = 0; i < WHY_N && why[i].ra && why[i].ra != ra; i++)
        ;
    if (i == WHY_N)
        i = WHY_N - 1;
    why[i].ra = ra;
    why[i].n++;
    why[i].t += t;
}

/* Zamiast czekać na pierwsze listkb danych 3D, pozwól układowi zacząć
 * duże wypełnienie już podczas przygotowywania wierzchołków przez CPU.
 * Zajęty układ zostawiamy w spokoju. Flush sprawdzi bezczynność ponownie. */
void tgl_list_after_clear(void)
{
    tgl_list_take();
    if (tgl_list.ok && tgl_list.p != tgl_list.base && engine_idle()) {
        if (tgl_list_flush() == TGL_HW_OK)
            tgl_prof.early++;
    }
}

static int flush_why(void *ra)
{
    unsigned long long t0;
    int r;

    tgl_list_take();
    t0 = tgl_tsc();
    r = list_flush();
    TP_ADD(TP_FLUSH, t0);
    why_add(ra, tgl_tsc() - t0);
    return r;
}

/* Każde jawne uruchomienie listy (Finish, kopia na ekran, dostęp swrast, tekstury) kończy
 * odroczenie tła (bgdefer, hwtri.c): tło trafia do listy przed resztą. Tylko brak miejsca
 * w trakcie rysowania (tgl_list_room) uruchamia listę bez tego. */
int tgl_list_flush(void)
{
    tgl_list_take();
    hwtri_bg_flush(1);
    return flush_why(__builtin_return_address(0));
}

static int list_flush(void)
{
    TRIDICD *s = hw.sh;
    DWORD n, *base;
    unsigned long long t0;
    int r;

    if (!tgl_list.ok)
        return TGL_HW_NONE;
    if (list_revoked())
        return TGL_HW_D3D;
    if (tgl_cfg.frontsort)
        hwtri_front_flush();
    base = tgl_list.base;
    n = (DWORD)(tgl_list.p - base);
    if (!n) {
        /* Pusta lista w miejscu Flipu: cała klatka jest już w uruchomionych listach (Finish,
         * wątek list). Zmiana ekranu czeka wtedy od razu na bezczynność układu, przed
         * pierwszą listą następnej klatki. Bez tego Flip przechodził na listę następnej
         * klatki, a jej początek rysował do bufora jeszcze pokazywanego (mruganie w Serious
         * Samie przy postaci i logo). */
        if (ls.flip_in) {
            ls.flip_in = 0;
            if (flip_next) {
                tgl_flip_wait = tgl_flip_bufs < 3;
                __atomic_store_n(&flip_pend, flip_next, __ATOMIC_SEQ_CST);
                flip_next = 0;
            }
        }
        if (ls.cut) {
            DWORD cap = ls.words - LIST_SLACK, lim = (DWORD)tgl_cfg.listkb * 256u;
            ls.cut = 0;
            tgl_list.end = base + (lim < cap ? lim : cap);
        }
        return TGL_HW_OK;
    }
    if (tgl_cfg.nokick) {
        /* Diagnostyka: cała praca CPU bez układu (obraz czarny). */
        tgl_prof.kick_idle++;
        tgl_list.p = base;
        tgl_list.end = base + (DWORD)tgl_cfg.listkb * 256u;
        ls.cut = 0;
        ls.flip_in = 0;
        tgl_list.fresh = TGL_LIST_NEW;
        tgl_list.owner = NULL;
        tgl_list.p2d = NULL;
        tgl_list_epoch++;
        return TGL_HW_OK;
    }
    while (n & 3)
        base[n++] = LIST_NOP;
    wc_flush();
#ifdef TGL_LISTCHECK
    lcheck(base, n);
#endif
    /* Poprzednia lista: czekamy bez blokady, potem pod blokadą już tylko uruchomienie. */
    if (engine_idle())
        tgl_prof.kick_idle++;
    else
        tgl_prof.kick_busy++;
    t0 = tgl_tsc();
    if (xfer_wait(1000)) {
        r = TGL_HW_TIMEOUT;
        goto drop;
    }
    TP_ADD(TP_XFERWAIT, t0);
    /* Pobrana lista: jej odcinek można zapisywać od nowa. */
    ls.busy[(ls.cur + ls.n - 1) % ls.n] = 0;
    /* Następna lista dopiero po bezczynności, jak u oryginału: koniec pobierania wypada
     * prawie razem z końcem rysowania (G5: 9,5 z 9,8 ms czekania), więc wcześniejsze
     * uruchomienie dałoby mało. */
    if (list_idle(1000)) {
        r = TGL_HW_TIMEOUT;
        goto drop;
    }
    TP_ADD(TP_KICKWAIT, t0);
    t0 = tgl_tsc();
    r = tgl_hw_enter();
    TP_ADD(TP_ENTER, t0);
    if (r != TGL_HW_OK)
        goto drop;
    if (s->list_gen != ls.gen) {
        tgl_hw_leave();
        tgl_log("hw: HAL zabrał bufory list (kontekst D3D)");
        list_sink();
        return TGL_HW_D3D;
    }
    tgl_hw_wr(0x236C, 0x10000000u);
    tgl_hw_wr(0x234C, ((n * 4 >> 3) - 1) << 13);
    tgl_hw_wr(0x2350, ls.agp[ls.cur]);
    tgl_hw_wr(0x2354, 0);
    tgl_hw_wr(0x2368, s->list_start);
    tgl_hw_leave();
    ls.kicks++;
    tgl_list_epoch++;
    if (ls.flip_in) {
        tgl_flip_wait = tgl_flip_bufs < 3;  /* przy dwóch buforach następna lista po przyjęciu */
        ls.flip_in = 0;
        if (flip_next) {
            __atomic_store_n(&flip_pend, flip_next, __ATOMIC_SEQ_CST);
            flip_next = 0;
        }
    }
    ls.busy[ls.cur] = 1;
    ls.cur = (ls.cur + 1) % ls.n;
    seg_begin();
    return TGL_HW_OK;
drop:
    /* Lista przepada (układ niedostępny): zaczynamy ją od nowa w tym samym odcinku, chyba że
     * bufory przeszły do oryginału. */
    if (list_revoked())
        return r;
    if (r == TGL_HW_D3D) {
        list_sink();
        return r;
    }
    tgl_lists_lost(tgl_list_epoch);
    ls.flip_in = 0;
    ls.cut = 0;
    tgl_list.p = base;
    tgl_list.fresh = TGL_LIST_NEW;
    tgl_list.owner = NULL;
    tgl_list.p2d = NULL;
    return r;
}

/*
 * sync2d (docs/43, „Zawieszenia układu i ich przyczyna”). Pierwszy trójkąt po operacji 2D układ wstrzymuje, dopóki
 * silnik 2D nie skończy, ale zapisów rejestrów za tym trójkątem już nie: rysuje się więc ze stanem następnych, a
 * przy zmianie liczby jednostek tekstur układ potrafi stanąć. TGL_LIST_2D każe następnemu emit_state (hwtri.c)
 * wysłać zaraz za stanem trójkąt poza ekranem: wstrzymany jest on, a właściwy czeka już na niego. Operacja 2D prosto
 * za trójkątem też potrafi zatrzymać układ, gdy procesor pisze w tym czasie do pamięci karty, więc między nie idzie
 * drugi taki trójkąt, w stanie ostatniego narysowanego.
 */
DWORD tgl_n2d_after, tgl_n2d_alone, tgl_n2d_stale, tgl_tex_copies;

int tgl_list_room_2d(DWORD words)
{
    int r;

    tgl_list_take();
    if (tgl_cfg.sync2d && tgl_list.p != tgl_list.base && tgl_list.p != tgl_list.p2d)
        words += TGL_OFF_MAX;
    r = tgl_list_room(words);
    if (r != TGL_HW_OK || !tgl_list.ok)
        return r;
    if (tgl_list.p != tgl_list.base && tgl_list.p != tgl_list.p2d) {
        tgl_n2d_after++;
        if (tgl_list.p2d && tgl_list.p == tgl_list.p2d + 1 + 3 * tgl_list.tri_vw)
            tgl_list.lone = 1;
        if (tgl_cfg.sync2d)
            tgl_list.p = tgl_off_tri(tgl_list.p, tgl_list.tri_cmd, tgl_list.tri_vw, tgl_list.tri_w);
    }
    if (tgl_cfg.sync2d)
        tgl_list.fresh |= TGL_LIST_2D;
    return r;
}

/* Jak kopia przez MMIO w naszym HAL-u (0x2154 źródło, 0x213C jego pozycja, 0x2128 = 4,
 * komenda ROP 0xCC, format, kopia), z dwiema operacjami 1×1 na końcu, jak oryginał robi
 * po wypełnieniu w liście (hwtri.c, list_fill). */
int tgl_list_copy2d(DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h, int cpp)
{
    DWORD cmd, *p;

    if (w <= 0 || h <= 0 || dx < 0 || dy < 0 || sx < 0 || sy < 0
        || dx + w > 0x7FFF || dy + h > 0x7FFF || sx + w > 0x7FFF || sy + h > 0x7FFF)
        return 0;
    hwtri_bg_flush(1);
    if (!tgl_list.ok || tgl_list_room_2d(24) != TGL_HW_OK || !tgl_list.ok)
        return 0;
    cmd = 0xCC000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(cpp) | 1u;
    p = tgl_list.p;
    *p++ = TGL_REG(0x2150); *p++ = dst;
    *p++ = TGL_REG(0x2154); *p++ = src;
    *p++ = TGL_REG(0x2138); *p++ = (DWORD)dx << 16 | (DWORD)dy;
    *p++ = TGL_REG(0x213C); *p++ = (DWORD)sx << 16 | (DWORD)sy;
    *p++ = TGL_REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = TGL_REG(0x2128); *p++ = 0x0004u;
    *p++ = TGL_REG(0x2124); *p++ = cmd;
    *p++ = TGL_REG(0x2140); *p++ = 0x00010001u;
    *p++ = TGL_REG(0x2124); *p++ = cmd;
    *p++ = TGL_REG(0x2140); *p++ = 0x00010001u;
    *p++ = TGL_REG(0x2124); *p++ = cmd;
    tgl_list.p = tgl_list.p2d = p;
    return 1;
}

/* demo001 ma 1346 klatek. Bez zapisu do pliku w trakcie rysowania. */
static DWORD frame_us[FRAME_SAMPLES];
static DWORD nsamples;

void tgl_prof_frame(void)
{
    unsigned long long t = tgl_tsc();

    if (!tgl_prof.frames++)
        tgl_prof.first = t;
    else if (hw.cyc_ms) {
        static const DWORD edge[5] = { 20, 30, 40, 60, 100 };
        unsigned long long d = t - tgl_prof.last;
        DWORD ms = (DWORD)(d / hw.cyc_ms), b = 0;
        while (b < 5 && ms >= edge[b])
            b++;
        if (tgl_cfg.frametimes && nsamples < FRAME_SAMPLES)
            frame_us[nsamples++] = (DWORD)(d * 1000 / hw.cyc_ms);
        tgl_prof.hist[b]++;
        tgl_prof.hist_t[b] += d;
        if (d > tgl_prof.max)
            tgl_prof.max = d;
    }
    tgl_prof.last = t;
    tgl_prof.gap_t0 = t;
    tgl_prof.gap_max = hw.cyc_ms * 100;
    tgl_prof.gap_open = 1;
    if (tgl_cfg.coverage)
        coverage_frame(hw.cyc_ms);
    if (tgl_cfg.zskip && tgl_cfg.log)
        hwtri_zskip_frame();
}

/* Średnio na klatkę, w µs (cyc_ms z kalibracji przy otwarciu). */
void tgl_prof_log(void)
{
    static const char *const name[TP_N] = {
        "swap", "present", "preswait", "clear", "fill", "flush", "kickwait", "xferwait", "enter",
        "segwait", "sync", "update", "texload", "finish", "frontend", "flipwait"
    };
    DWORD f = tgl_prof.frames > 1 ? tgl_prof.frames - 1 : 0, i;
    unsigned long long per = hw.cyc_ms ? hw.cyc_ms / 1000 : 0;

    if (tgl_cfg.coverage)
        coverage_log();
    if (tgl_cfg.zskip && tgl_cfg.log)
        hwtri_zskip_log();
    if (!f || !per)
        return;
    tgl_log("prof: list po pełnym Clear %lu", tgl_prof.early);
    if (tgl_cfg.lazyfinish)
        tgl_log("prof: lazyfinish=%d: wstrzymań o klatkę %lu, przekazań do wątku %lu, uruchomień"
                " w wątku %lu, zabranych z powrotem %lu, odpytań %lu, czekań na wątek %lu",
                tgl_cfg.lazyfinish, tgl_prof.lf_throttle, tgl_prof.kq_hand, tgl_prof.kq_kicks,
                tgl_prof.kq_back, tgl_prof.kq_polls, tgl_prof.kq_spin);
    tgl_log("prof: klatek %lu, średnio %lu us na klatkę; uruchomień list: układ bezczynny %lu,"
            " pracował %lu; przedłużeń listy %lu", f,
            (DWORD)((tgl_prof.last - tgl_prof.first) / f / per),
            tgl_prof.kick_idle, tgl_prof.kick_busy, tgl_prof.extend);
    tgl_log("prof: klatki <20 ms %lu (%lu ms), 20-30 %lu (%lu ms), 30-40 %lu (%lu ms), 40-60 %lu"
            " (%lu ms), 60-100 %lu (%lu ms), >=100 %lu (%lu ms); najdłuższa %lu ms",
            tgl_prof.hist[0], (DWORD)(tgl_prof.hist_t[0] / hw.cyc_ms), tgl_prof.hist[1],
            (DWORD)(tgl_prof.hist_t[1] / hw.cyc_ms), tgl_prof.hist[2],
            (DWORD)(tgl_prof.hist_t[2] / hw.cyc_ms), tgl_prof.hist[3],
            (DWORD)(tgl_prof.hist_t[3] / hw.cyc_ms), tgl_prof.hist[4],
            (DWORD)(tgl_prof.hist_t[4] / hw.cyc_ms), tgl_prof.hist[5],
            (DWORD)(tgl_prof.hist_t[5] / hw.cyc_ms), (DWORD)(tgl_prof.max / hw.cyc_ms));
    for (i = 0; i < TP_N; i++)
        if (tgl_prof.n[i])
            tgl_log("prof:   %-9s %6lu us/klatkę, %5lu wywołań/klatkę", name[i],
                    (DWORD)(tgl_prof.t[i] / f / per), tgl_prof.n[i] / f);
    if (tgl_prof.n[TP_GAP])
        tgl_log("prof: przerwa po SwapBuffers (bez wczytywania): %lu us średnio w %lu klatkach",
                (DWORD)(tgl_prof.t[TP_GAP] / tgl_prof.n[TP_GAP] / per), tgl_prof.n[TP_GAP]);
    for (i = 0; i < WHY_N && why[i].ra; i++)
        tgl_log("prof:   uruchomienie z %08lx: %5lu na klatkę x10, %6lu us/klatkę",
                (DWORD)why[i].ra, why[i].n * 10 / f, (DWORD)(why[i].t / f / per));
    for (i = 0; i < nsamples; i += 16) {
        char buf[16 * 11 + 1];  /* spacja i do 10 cyfr na DWORD */
        DWORD j, n = 0;
        for (j = i; j < i + 16 && j < nsamples; j++)
            n += wsprintfA(buf + n, " %lu", frame_us[j]);
        tgl_log("times %lu%s", i, buf);
    }
    nsamples = 0;
    ZeroMemory(why, sizeof why);
    ZeroMemory(&tgl_prof, sizeof tgl_prof);
}

/* Co listkb sprawdzenie: układ bezczynny, to uruchamiamy zapisane; pracuje (lazy), to lista
 * rośnie dalej bez czekania, do końca odcinka. Wtedy układ nie stoi, gdy CPU wolniej pisze
 * listę, niż układ ją wykonuje, a CPU nie czeka, gdy jest odwrotnie. */
static int list_room_in(DWORD words);

int tgl_list_room(DWORD words)
{
    CPX_BEGIN(t0);
    int r = list_room_in(words);
    CPX_END(t0, CPX_ROOM);
    return r;
}

static int list_room_in(DWORD words)
{
    tgl_list_take();
    if (tgl_list.p + words <= tgl_list.end)
        return TGL_HW_OK;
    if (tgl_list.ok && list_revoked())
        return TGL_HW_D3D;
    if (tgl_cfg.lazy && tgl_list.ok && !ls.cut && tgl_list.end < tgl_list.cap && !engine_idle()) {
        DWORD step = (DWORD)tgl_cfg.listkb * 256u;
        tgl_list.end = (DWORD)(tgl_list.cap - tgl_list.end) > step ? tgl_list.end + step
                                                                   : tgl_list.cap;
        tgl_prof.extend++;
        if (tgl_list.p + words <= tgl_list.end)
            return TGL_HW_OK;
    }
    return flush_why(__builtin_return_address(0));
}

/* Miejsce na większy blok niż próg listkb (odroczone tło, do 128 KB): przesuwa próg,
 * a gdy odcinek się kończy albo jest ucięty przed Flipem, uruchamia listę i bierze nowy. */
int tgl_list_room_big(DWORD words)
{
    int r;

    tgl_list_take();
    if (tgl_list.ok && list_revoked())
        return TGL_HW_D3D;
    if (!tgl_list.ok || ls.cut || tgl_list.p + words > tgl_list.cap) {
        r = flush_why(__builtin_return_address(0));
        if (r != TGL_HW_OK)
            return r;
        if (!tgl_list.ok || ls.cut || tgl_list.p + words > tgl_list.cap)
            return TGL_HW_NONE;
    }
    if (tgl_list.p + words > tgl_list.end)
        tgl_list.end = tgl_list.p + words;
    return TGL_HW_OK;
}

void tgl_list_cut_flip(void)
{
    hwtri_bg_flush(1);
    ls.flip_in = 1;
    ls.cut = 1;
    tgl_list.end = tgl_list.p;
}

int tgl_list_kick_idle(void)
{
    tgl_list_take();
    hwtri_bg_flush(1);
    if (tgl_list.ok && tgl_list.p != tgl_list.base && engine_idle())
        return tgl_list_flush();
    return TGL_HW_OK;
}

void tgl_list_sync(void)
{
    tgl_list_take();
    hwtri_bg_flush(1);
    if (tgl_list.ok) {
        unsigned long long t0 = tgl_tsc();
        list_flush();
        list_idle(1000);
        TP_ADD(TP_SYNC, t0);
    }
}

/* lazyfinish: wątek, który uruchamia listę zostawioną po SwapBuffers, gdy tylko układ
 * stanie, a gra liczy następną klatkę (przerwa TP_GAP, docs/09). Własność listy przechodzi
 * przez tgl_kq: 0 wątek gry, 1 wątek uruchamiający może ją wziąć, 2 właśnie ją uruchamia.
 * Wątek gry zabiera listę z powrotem (1 -> 0) przy pierwszym dostępie (tgl_list_take). */
volatile LONG tgl_kq;
static HANDLE kq_ev, kq_thr;
static volatile LONG kq_quit;

static DWORD WINAPI kq_main(LPVOID arg)
{
    (void)arg;
    for (;;) {
        WaitForSingleObject(kq_ev, INFINITE);
        if (kq_quit)
            return 0;
        while (tgl_kq == 1 && !kq_quit) {
            if (engine_idle()) {
                if (__sync_bool_compare_and_swap(&tgl_kq, 1, 2)) {
                    list_flush();
                    tgl_prof.kq_kicks++;
                    __atomic_store_n(&tgl_kq, 0, __ATOMIC_RELEASE);
                }
                break;
            }
            tgl_prof.kq_polls++;
            Sleep(1);
        }
        /* Flip po klatce: gdy układ skończy, zmiana początku obrazu, nawet jeśli gra nie
         * uruchomi zaraz następnej listy (ekran wczytywania). */
        while (__atomic_load_n(&flip_pend, __ATOMIC_SEQ_CST) && !kq_quit && tgl_kq != 1) {
            if (engine_idle() && engine_idle() && engine_idle()) {
                flip_commit();
                break;
            }
            /* Sleep(1), nie Sleep(0): wątek ma najwyższy priorytet, a w Windows 98 Sleep(0)
             * oddaje procesor tylko wątkom o tym samym priorytecie, więc gra stała do końca
             * klatki w układzie (Quake 3 640x480: 54 zamiast 60 fps). Następną listę gry
             * i tak poprzedza flip_commit w list_idle. */
            Sleep(1);
        }
    }
}

void tgl_list_take_slow(void)
{
    if (__sync_bool_compare_and_swap(&tgl_kq, 1, 0)) {
        tgl_prof.kq_back++;
        return;
    }
    while (tgl_kq) {
        tgl_prof.kq_spin++;
        Sleep(0);
    }
}

static int kq_start(void)
{
    if (!kq_thr) {
        DWORD id;
        kq_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
        kq_thr = kq_ev ? CreateThread(NULL, 16384, kq_main, NULL, 0, &id) : NULL;
        if (!kq_thr) {
            tgl_log("hw: lazyfinish: brak wątku uruchamiającego (%lu)", GetLastError());
            if (kq_ev)
                CloseHandle(kq_ev);
            kq_ev = NULL;
            tgl_cfg.lazyfinish = 0;         /* bez wątku: z powrotem jak w specyfikacji */
            return 0;
        }
        SetThreadPriority(kq_thr, THREAD_PRIORITY_HIGHEST);
        tgl_log("hw: lazyfinish: wątek uruchamiający %lx", id);
    }
    return kq_thr != NULL;
}

void tgl_flip_watch(void)
{
    if (__atomic_load_n(&flip_pend, __ATOMIC_SEQ_CST) && kq_start())
        SetEvent(kq_ev);
}

void tgl_list_handoff(void)
{
    hwtri_bg_flush(1);
    if (!tgl_cfg.lazyfinish || tgl_cfg.nokick || !tgl_list.ok || tgl_list.p == tgl_list.base)
        return;
    if (!kq_start())
        return;
    tgl_prof.kq_hand++;
    __atomic_store_n(&tgl_kq, 1, __ATOMIC_RELEASE);
    SetEvent(kq_ev);
}

static void kq_stop(void)
{
    if (!kq_thr)
        return;
    kq_quit = 1;
    SetEvent(kq_ev);
    WaitForSingleObject(kq_thr, 500);
    CloseHandle(kq_thr);
    CloseHandle(kq_ev);
    kq_thr = kq_ev = NULL;
    kq_quit = 0;

}

/* CRTC: lustro portów VGA w MMIO, gdy G+0x62 bit 26 (jak w HAL-u), inaczej porty.
 * Para indeks/dane pod Win16Mutex, jak GDI i HAL. */
static BYTE crtc_rd(BYTE idx)
{
    BYTE v;

    if (*(volatile DWORD *)(hw.g + 0x62) & 0x04000000u) {
        *(volatile BYTE *)(hw.mmio + 0x3D4) = idx;
        return *(volatile BYTE *)(hw.mmio + 0x3D5);
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("inb %1, %0" : "=a"(v) : "Nd"((WORD)0x3D5));
    return v;
}

static void crtc_wr(BYTE idx, BYTE v)
{
    if (*(volatile DWORD *)(hw.g + 0x62) & 0x04000000u) {
        *(volatile BYTE *)(hw.mmio + 0x3D4) = idx;
        *(volatile BYTE *)(hw.mmio + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

/* NOVSYNC (CR51 bit 2, docs/06): nowy początek obrazu od razu, nie przy odświeżeniu.
 * Kopia na ekran też nie czeka na odświeżenie, więc obraz zachowuje się tak samo. */
static int cr51_saved = -1;

int tgl_hw_novsync(int on)
{
    BYTE cr;

    if (!hw.mmio || !hw.g || tgl_hw_enter() != TGL_HW_OK)
        return 0;
    cr = crtc_rd(0x51);
    if (on) {
        if (cr51_saved < 0)
            cr51_saved = cr;
        if (!(cr & 4))
            crtc_wr(0x51, (BYTE)(cr | 4));
    } else if (cr51_saved >= 0) {
        if (cr != (BYTE)cr51_saved)
            crtc_wr(0x51, (BYTE)cr51_saved);
        cr51_saved = -1;
    }
    tgl_hw_leave();
    return 1;
}

/* Początek obrazu przez MMIO (wartość jak w Flipie HAL-a: offset | bity 25 i 26) i czekanie
 * na przyjęcie. Wołający zapewnia, że listy ICD się skończyły. */
int tgl_hw_set_start(DWORD off)
{
    int r;

    if (!hw.mmio || tgl_hw_enter() != TGL_HW_OK)
        return 0;
    tgl_hw_wr(0x216C, (off & 0x01FFFFFCu) | 0x06000000u);
    r = hw_wait(TRIDICD_R_STATUS, 4u, 4u, 50) == 0;
    tgl_hw_leave();
    tgl_flip_wait = 0;
    return r;
}

DWORD tgl_hw_cmd2d_extra(void)
{
    DWORD x;

    if (!hw.g)
        return 0x10000u;
    x = *(volatile DWORD *)(hw.g + TRIDICD_G_FLAGS5E);
    return (x & 4 ? 0x20000u : 0) | (x & 0x10 ? 0 : 0x10000u);
}

int tgl_hw_fb(DWORD *base, DWORD *size)
{
    if (!hw.sh || !hw.sh->fb)
        return 0;
    *base = hw.sh->fb;
    *size = hw.sh->fb_size;
    return 1;
}

/* ------------------------------------------------------------ test G2 */

static const char *hw_err(int r)
{
    switch (r) {
    case TGL_HW_OK: return "ok";
    case TGL_HW_D3D: return "silnik u kontekstu D3D oryginału";
    case TGL_HW_LOST: return "Windows w tle albo pamięć VGA u DOS-a";
    case TGL_HW_TIMEOUT: return "układ nie wrócił do bezczynności";
    default: return "brak sprzętu";
    }
}

/* Raz na proces, przy pierwszym otwarciu: adresy, bufory list, stan układu pod blokadą
 * i koszt pary enter/leave (pierwsze przejęcie od HAL-a osobno). */
static void selftest(void)
{
    TRIDICD *s = hw.sh;
    unsigned long long t0, t1;
    DWORD st, ls, en, q, i, n = 2000;
    int r;

    tgl_log("hw: blok %s: flagi %lx, DriverInit %lu, G %08lx, MMIO %08lx, karta %08lx (%lu KB),"
            " konteksty D3D %ld, ICD %ld, owner %lu", TRIDICD_NAME, (DWORD)s->flags, (DWORD)s->inits,
            (DWORD)s->g_flat, (DWORD)s->mmio, (DWORD)s->fb, (DWORD)s->fb_size >> 10,
            (long)s->d3d_contexts, (long)s->icd_contexts, (DWORD)s->owner);
    tgl_log("hw: listy: %lu po %lu KB, start %05lx, wolne %02lx (pokolenie %lu)",
            (DWORD)s->list_n, (DWORD)s->list_size >> 10, (DWORD)s->list_start,
            (DWORD)s->list_free, (DWORD)s->list_gen);
    if (s->size >= sizeof(TRIDICD))
        tgl_log("hw: przydział AGP list: %lu MB, do mini-VDD %lu, zachowany %lu",
                (DWORD)s->agp_mb, (DWORD)s->agp_ioctls, (DWORD)s->agp_reuses);
    for (i = 0; i < s->list_n && i < TRIDICD_LISTS; i++)
        tgl_log("hw:   bufor %lu: liniowy %08lx, AGP %08lx%s", i, (DWORD)s->list_lin[i],
                (DWORD)s->list_agp[i], (s->list_free >> i) & 1 ? "" : " (oryginał)");
    t0 = rdtsc();
    r = tgl_hw_enter();
    t1 = rdtsc();
    if (r != TGL_HW_OK) {
        tgl_log("hw: wejście do silnika: %s", hw_err(r));
        return;
    }
    st = tgl_hw_rd(TRIDICD_R_STATUS);
    ls = tgl_hw_rd(TRIDICD_R_LIST);
    en = tgl_hw_rd(TRIDICD_R_ENGINE);
    q = tgl_hw_rd(TRIDICD_R_3DEN);
    tgl_hw_leave();
    tgl_log("hw: pierwsze wejście %lu ns (przejęć od HAL-a %lu), 2120 %08lx 2370 %08lx 2800 %08lx"
            " 2C04 %08lx, Win16Mutex po wyjściu %lu", (DWORD)((t1 - t0) * 1000000 / hw.cyc_ms),
            (DWORD)s->icd_takes, st, ls, en, q, (DWORD)hw.w16.confirm_w16());
    t0 = rdtsc();
    for (i = 0; i < n; i++) {
        if (tgl_hw_enter() != TGL_HW_OK)
            break;
        tgl_hw_leave();
    }
    t1 = rdtsc();
    tgl_log("hw: %lu par enter/leave, %lu ns na parę", i,
            i ? (DWORD)((t1 - t0) * 1000000 / hw.cyc_ms / i) : 0);
}

/* ------------------------------------------------------------ otwarcie */

int tgl_hw_open(void)
{
    int ok;

    EnterCriticalSection(&hw.cs);
    if (hw.refs++ == 0) {
        if (!hw.cyc_ms)
            hw.cyc_ms = calibrate();
        if (!hw.w16_ok)
            hw.w16_ok = w16_init(&hw.w16) == 0;
        if (!hw.w16_ok)
            tgl_log("hw: brak funkcji Win16Mutex w KERNEL32");
        if (!map_open()) {
            /* Obiekt DirectDraw wywołuje DriverInit HAL-a, jeśli w systemie jeszcze go nie było. */
            tgl_dd_acquire();
            hw.dd_ref = 1;
            if (!map_open())
                tgl_log("hw: brak bloku %s (HAL nie w trybie new?)", TRIDICD_NAME);
        }
        if (hw.sh) {
            __atomic_add_fetch(&hw.sh->icd_contexts, 1, __ATOMIC_RELAXED);
            if (hw.w16_ok)
                selftest();
        }
    }
    ok = hw.sh && hw.w16_ok && (hw.sh->flags & TRIDICD_F_NEW);
    LeaveCriticalSection(&hw.cs);
    return ok;
}

void tgl_hw_close(void)
{
    EnterCriticalSection(&hw.cs);
    if (hw.refs > 0 && --hw.refs == 0) {
        /* Bufor okna może przeżyć ostatni kontekst. Przy DLL_PROCESS_DETACH
         * map_close już odłączyło MMIO i nie da się przywrócić pulpitu. */
        tgl_surf_flip_off();
        if (hw.dd_ref) {
            tgl_dd_release();
            hw.dd_ref = 0;
        }
        if (hw.sh) {
            __atomic_sub_fetch(&hw.sh->icd_contexts, 1, __ATOMIC_RELAXED);
            tgl_list_close();
            tgl_log("hw: zamknięcie: przejęć przez ICD %lu, ustąpień HAL-a %lu, limitów %lu, owner %lu,"
                    " konteksty D3D %ld", (DWORD)hw.sh->icd_takes, (DWORD)hw.sh->hal_yields,
                    (DWORD)hw.sh->timeouts, (DWORD)hw.sh->owner, (long)hw.sh->d3d_contexts);
        }
        map_close();
    }
    LeaveCriticalSection(&hw.cs);
}

void tgl_hw_init(void)
{
    InitializeCriticalSection(&hw.cs);
}
