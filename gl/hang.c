/*
 * tridgl.dll: układ, który stanął na liście komend (docs/07, „Reset układu po zawieszeniu”).
 *
 * Zatrzymany układ blokuje cały Windows: GDI czeka na niego bez limitu i trzyma przy tym Win16Mutex (docs/03).
 * Ten plik rozpoznaje postój i resetuje silnik (kolejność z docs/03, ta sama co w glide/hang.c), więc gra i pulpit
 * idą dalej. Postój zauważa wątek, który czeka na listę (hw.c: list_idle, xfer_wait). Gdy sam stoi w GDI albo USER,
 * robi to osobny wątek. Reset nie bierze Win16Mutex i nie woła nic, co jej potrzebuje.
 *
 * Postój a długa praca: dopóki układ pracuje, bity TRIDICD_ENG_WORK rejestru 0x2800 albo 0x2120 się zmieniają, a stają
 * razem z nim (hal/tridicd.h). Długa lista nie jest więc błędem i czekamy na nią.
 *
 * Kod własny.
 */
#include "tgl.h"
#include "../hal/tridicd.h"

#define WATCH_MS    100
#define WATCH_N     2               /* tyle razy z rzędu ta sama lista w toku, zanim wątek sprawdzi, czy układ stoi */
#define STUCK_MS    100             /* tyle trwa dokładne sprawdzenie, */
#define STUCK_N     20000           /* i co najmniej tyle odczytów (normalnie ok. 70 tys.), gdyby wątek stracił procesor, */
#define WORK_CHG    4               /* a od tylu zmian układ pracuje (zdrowy ma ich w tym czasie co najmniej 196) */
#define LONGEST_MS  10000           /* żadna lista nie pracuje dłużej: na wypadek postoju, w którym 0x2800 się zmienia */
#define MAX_FAILED  3               /* tyle resetów bez skutku z rzędu, potem dajemy spokój */
#define SNAP_BYTES  0x100000u       /* najwyżej tyle listy idzie do zrzutu */

int tgl_hang_on = 1;
volatile LONG tgl_hang_busy;

static HANDLE map, w_thr, w_ev;
static const TRIDICD *sh;
static volatile LONG working;       /* jeden wątek naraz sprawdza i resetuje */
static int resets, failed;
static DWORD reads;                 /* odczytów w ostatnim sprawdzeniu, do logu */

static DWORD rd(DWORD reg)
{
    return *(volatile DWORD *)(sh->mmio + reg);
}

static void wr(DWORD reg, DWORD v)
{
    *(volatile DWORD *)(sh->mmio + reg) = v;
}

static int idle(void)
{
    return !(rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) && !(rd(TRIDICD_R_STATUS) & TRIDICD_ST_QUEUED)
        && (rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE;
}

/* Silnik może być nasz: nie ma kontekstu D3D, a ekranu nie ma DOS ani program na innym pulpicie. */
static int ours(void)
{
    return sh->magic == TRIDICD_MAGIC && sh->d3d_contexts <= 0
        && !(*(volatile DWORD *)(sh->g_flat + TRIDICD_G_FLAGS56) & TRIDICD_F56_LOST);
}

/* Zmiana trybu ekranu: rejestry nie odpowiadają (same jedynki przez ok. 0,2 s). To nie postój. */
static int off(void)
{
    return rd(TRIDICD_R_ENGINE) == TRIDICD_ENG_OFF;
}

/* 1: układ stoi, czyli przez STUCK_MS ani razu nie był wolny, lista jest ta sama i nic się w nim nie dzieje. Odczyt bez
 * przerw, bo przy wypełnieniach zmiany są krótkie; pracujący układ kończy go po najwyżej kilku ms. Czas z GetTickCount:
 * licznik cykli staje, gdy wszystkie wątki śpią (docs/05, „Pomiary”). */
static int stuck(void)
{
    DWORD v = rd(TRIDICD_R_ENGINE), q = rd(TRIDICD_R_STATUS), epoch = tgl_list_epoch, t0 = GetTickCount();
    int chg = 0;

    reads = 0;
    do {
        DWORD w = rd(TRIDICD_R_ENGINE), z = rd(TRIDICD_R_STATUS);

        if (w == TRIDICD_ENG_OFF || tgl_list_epoch != epoch || idle())
            return 0;
        chg += ((w ^ v) & TRIDICD_ENG_WORK) || z != q;
        if (chg >= WORK_CHG)
            return 0;
        v = w;
        q = z;
    } while (++reads < STUCK_N || GetTickCount() - t0 < STUCK_MS);
    return 1;
}

static void crtc(BYTE idx, BYTE v)
{
    if (*(volatile DWORD *)(sh->g_flat + 0x62) & 0x04000000u) {     /* lustro portów VGA w MMIO */
        *(volatile BYTE *)(sh->mmio + 0x3D4) = idx;
        *(volatile BYTE *)(sh->mmio + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

/* Jeden reset. 1: układ wolny. */
static int reset(void)
{
    static const DWORD par[5] = { 1, 0x00830097u, 0x0087009Fu, 0x00BF0003u, 0xF00B6C1Bu };  /* 0x2F40–0x2F50 */
    volatile BYTE *busy = (volatile BYTE *)(sh->g_flat + TRIDICD_G_BUSY);
    BYTE bus = *(volatile BYTE *)(sh->mmio + 0x2126), held = *busy;
    unsigned long long t0, lim = tgl_cyc_ms() * 200;
    int i;

    if (!held)                      /* bez przełączania ekranu w tym czasie */
        *busy = 0xFF;
    crtc(0x3A, 0x34);
    crtc(0x3A, 0x30);
    crtc(0x36, 0x98);
    crtc(0x36, 0x98);
    crtc(0x3A, 0x34);
    crtc(0x3A, 0x30);
    for (i = 0; i < 5; i++) {
        wr(0x2FFC, 0x46455858u);    /* klucz rejestrów ukrytych, przed każdym zapisem */
        wr(0x2FFC, 0x41584998u);
        wr(0x2F40 + 4 * (DWORD)i, par[i]);
    }
    *(volatile BYTE *)(sh->mmio + 0x2126) = bus;
    for (t0 = tgl_tsc(), i = 0; i < 3 && tgl_tsc() - t0 < lim;)
        i = idle() ? i + 1 : 0;
    if (!held)
        *busy = 0;
    return i == 3;
}

/* Rejestry i lista, na której stanął układ, dla glide/tests/hangdec.py (nagłówek jak w glide/hang.h). Zbierane przed
 * resetem do pamięci, na dysk po nim, tylko przy pierwszym postoju w procesie. */
static struct {
    struct { DWORD magic, frame, tris, base, p, seg_n, seg_agp[TRIDICD_LISTS], surf[8], reg[64]; } h;
    BYTE list[SNAP_BYTES];
} *snap;
static DWORD snap_n;

static void snapshot(void)
{
    static const WORD range[3][2] = { { 0x2120, 0x2180 }, { 0x2340, 0x2378 }, { 0x2800, 0x2820 } };
    DWORD i, r, k = 0, at = rd(0x2350) & ~7u, len = ((rd(0x234C) >> 13) + 1) * 8;

    snap->h.magic = 0x474E4148u;                    /* "HANG" */
    snap->h.frame = tgl_prof.frames;
    snap->h.base = (DWORD)tgl_list.base;
    snap->h.p = (DWORD)tgl_list.p;
    snap->h.seg_n = 1;
    snap->h.seg_agp[0] = at;
    for (i = 0; i < 3; i++)
        for (r = range[i][0]; r < range[i][1]; r += 4)
            snap->h.reg[k++] = rd(r);
    snap_n = sizeof snap->h;
    for (i = 0; i < sh->list_n && i < TRIDICD_LISTS; i++)
        if (at - sh->list_agp[i] < sh->list_size) {
            k = sh->list_size - (at - sh->list_agp[i]);
            len = len < k ? len : k;
            len = len < SNAP_BYTES ? len : SNAP_BYTES;
            CopyMemory(snap->list, (const BYTE *)sh->list_lin[i] + (at - sh->list_agp[i]), len);
            snap_n += len;
        }
}

static void snapshot_save(void)
{
    HANDLE f = CreateFileA(TGL_DIR "\\GLHANG.BIN", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD n;

    if (f == INVALID_HANDLE_VALUE)
        return;
    WriteFile(f, snap, snap_n, &n, NULL);
    CloseHandle(f);
}

/* Ślad każdego resetu, także bez logu: postojów ma nie być, więc każdy trzeba wyjaśnić. */
static void note(DWORD list, const DWORD *r, int ok)
{
    char exe[MAX_PATH], b[MAX_PATH + 200];
    HANDLE f = CreateFileA(TGL_DIR "\\GLHANG.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    SYSTEMTIME t;
    DWORD n;

    if (f == INVALID_HANDLE_VALUE)
        return;
    exe[GetModuleFileNameA(NULL, exe, MAX_PATH - 1)] = 0;
    GetLocalTime(&t);
    n = (DWORD)_snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d %s frame %lu list %lu: 2120 %08lx 2370 %08lx"
                         " 2800 %08lx, reset %d %s, sync2d=%d\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                         t.wSecond, exe, tgl_prof.frames, list, r[0], r[1], r[2], resets, ok ? "ok" : "FAILED",
                         tgl_cfg.sync2d);
    SetFilePointer(f, 0, NULL, FILE_END);
    WriteFile(f, b, n < sizeof b ? n : sizeof b, &n, NULL);
    CloseHandle(f);
}

/* Układ stoi: dwa resety z przerwą 2 ms. Po jednym resztka starej listy potrafi zatrzymać go jeszcze raz (docs/43).
 * Przed resetem żadnych plików. */
static int recover(void)
{
    DWORD epoch = tgl_list_epoch - 1;               /* dopóki układ stoi, nikt nie uruchomi następnej */
    static const WORD reg[9] = { TRIDICD_R_STATUS, TRIDICD_R_LIST, TRIDICD_R_ENGINE, 0x2350, 0x234C, 0x2138, 0x2140,
                                 0x2124, 0x281C };
    DWORD r[9], t = GetTickCount();
    int i, ok, first = !resets++ && snap;

    for (i = 0; i < 9; i++)
        r[i] = rd(reg[i]);
    if (first)
        snapshot();
    tgl_hang_busy = 1;                              /* układ bywa wolny już między resetami: jeszcze bez nowej listy */
    reset();
    Sleep(2);
    ok = reset();
    failed = ok ? 0 : failed + 1;
    tgl_lists_lost(epoch);                          /* rejestry każda lista wysyła od nowa */
    tgl_hang_busy = 0;
    tgl_log("hang: układ stał na liście %lu: 2120 %08lx 2370 %08lx 2800 %08lx, adres %08lx długość %08lx, 2D %08lx"
            " %08lx %08lx, 281c %08lx, odczytów bez zmian %lu", epoch, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7],
            r[8], reads);
    tgl_log("hang: reset %d w %lu ms: %s, 2120 %08lx 2370 %08lx 2800 %08lx", resets, GetTickCount() - t,
            ok ? "układ wolny" : "bez skutku", rd(TRIDICD_R_STATUS), rd(TRIDICD_R_LIST), rd(TRIDICD_R_ENGINE));
    note(epoch, r, ok);
    if (first)
        snapshot_save();
    return ok;
}

/* Układ nie skończył pracy w czasie, który dał mu wołający (hw.c). 1: czekać od nowa, bo pracuje albo jest już po
 * resecie; 0: nic się nie da zrobić. Wołać bez Win16Mutex. */
int tgl_hang(void)
{
    static DWORD epoch, since;                      /* lista, która trwa za długo, i od kiedy to wiemy */
    static int known, logged, told;                 /* told: do logu raz na listę, najwyżej 8 razy */
    int r = 1;

    if (!sh || !tgl_hang_on || failed >= MAX_FAILED || !ours())
        return 0;
    while (InterlockedExchange((LONG *)&working, 1))
        Sleep(1);
    if (!known || epoch != tgl_list_epoch) {
        known = 1;
        epoch = tgl_list_epoch;
        since = GetTickCount();
        told = 0;
    }
    if (off()) {
        r = GetTickCount() - since <= LONGEST_MS;
    } else if (!idle()) {
        if (stuck() || (!idle() && GetTickCount() - since > LONGEST_MS))
            r = recover();
        else if (!told && logged < 8 && (told = 1, ++logged))
            tgl_log("hang: lista %lu trwa długo, układ pracuje (2800 %08lx)", epoch - 1, rd(TRIDICD_R_ENGINE));
    }
    InterlockedExchange((LONG *)&working, 0);
    return r;
}

/* Nasza lista może być w układzie, dopóki silnik ma ICD (HAL przejmuje go dopiero po jej końcu). */
static DWORD WINAPI watch(LPVOID arg)
{
    DWORD epoch = 0;
    int n = 0;

    (void)arg;
    while (WaitForSingleObject(w_ev, WATCH_MS) == WAIT_TIMEOUT) {
        int run = ours() && sh->owner == TRIDICD_OWNER_ICD && !idle() && !off();

        n = run && tgl_list_epoch == epoch ? n + 1 : 0;
        epoch = tgl_list_epoch;
        if (n >= WATCH_N) {
            n = 0;
            tgl_hang();
        }
    }
    return 0;
}

static int block_open(void)
{
    map = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME);
    sh = map ? (const TRIDICD *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : NULL;
    if (sh && sh->magic == TRIDICD_MAGIC && sh->mmio && sh->g_flat) {
        if (!snap)                  /* strony dostaje dopiero przy zapisie, czyli przy postoju */
            snap = VirtualAlloc(NULL, sizeof *snap, MEM_COMMIT, PAGE_READWRITE);
        return 1;
    }
    if (sh)
        UnmapViewOfFile((LPCVOID)sh);
    if (map)
        CloseHandle(map);
    sh = NULL;
    map = NULL;
    return 0;
}

/* Od otwarcia list do ich zamknięcia (hw.c). Bez wątku zostaje sprawdzanie po limicie czekania (tgl_hang). */
void tgl_hang_watch(int on)
{
    DWORD id;

    if (on && !w_thr && tgl_hang_on) {
        if (!sh && !block_open())
            return;
        failed = 0;
        w_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
        w_thr = w_ev ? CreateThread(NULL, 16384, watch, NULL, 0, &id) : NULL;
        if (w_thr) {
            SetThreadPriority(w_thr, THREAD_PRIORITY_HIGHEST);
        } else {
            tgl_log("hang: bez wątku pilnującego układu (%lu)", GetLastError());
            if (w_ev)
                CloseHandle(w_ev);
        }
    } else if (!on && w_thr) {
        SetEvent(w_ev);
        if (WaitForSingleObject(w_thr, 3000) == WAIT_OBJECT_0) {    /* inaczej blok jest mu jeszcze potrzebny */
            UnmapViewOfFile((LPCVOID)sh);
            CloseHandle(map);
            sh = NULL;
            map = NULL;
        }
        CloseHandle(w_thr);
        CloseHandle(w_ev);
        w_thr = NULL;
        if (resets)
            tgl_log("hang: resetów układu: %d", resets);
    }
}

/* Koniec procesu bez zamknięcia list (DllMain): ostatnia może jeszcze być w układzie, a gdyby stanęła, nikt by go już
 * nie zresetował. Pozostałych wątków już nie ma. */
void tgl_hang_exit(void)
{
    DWORD t0 = GetTickCount();

    if (!sh || !ours() || sh->owner != TRIDICD_OWNER_ICD)
        return;
    while (!idle() && !off() && GetTickCount() - t0 < LONGEST_MS)
        if (stuck() && !recover())
            break;
}
