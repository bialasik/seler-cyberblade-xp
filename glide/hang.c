/*
 * glide2x.dll: zawieszony układ. Gdy lista nie kończy się w sekundę, ten plik zapisuje ją razem ze
 * stanem rejestrów do C:\TRIDTEST\GLHANG.BIN (tests/hangdec.py) i resetuje silnik, żeby gra i pulpit
 * nie czekały na niego bez końca. Kolejność i wartości resetu opisuje docs/03 (synchronizacja, reset).
 *
 * Zwykle zauważa to wątek gry po limicie czasu (chipglue.c). Sam może jednak stać: przy istniejącym obiekcie
 * DirectDraw operacja GDI czeka na bezczynny układ bez limitu i trzyma Win16Mutex (docs/03), więc każde
 * wywołanie USER z gry czeka razem z nią. Dlatego pilnuje też osobny wątek, a reset nie bierze tej blokady.
 */
#include "cb.h"
#include "hang.h"

#define MAX_FAILED 3                    /* tyle resetów bez skutku z rzędu, potem dajemy spokój */
#define WATCH_MS 250
#define WATCH_N 8                       /* tyle razy z rzędu ta sama lista w toku */

struct g2_hs g2_hs;
static int failed;
static volatile LONG working;           /* jeden wątek naraz zapisuje i resetuje */
static HANDLE w_thr, w_ev;
static struct g2_dump hd;

static TRIDICD *blk(void)
{
    static TRIDICD *s;
    HANDLE h;

    if (!s && (h = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME))) {
        s = (TRIDICD *)MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(h);
    }
    return s;
}

static void dump(const TRIDICD *s)
{
    static const WORD range[3][2] = { { 0x2120, 0x2180 }, { 0x2340, 0x2378 }, { 0x2800, 0x2820 } };
    HANDLE f = CreateFileA(TGL_DIR "\\GLHANG.BIN", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    DWORD i, r, k = 0, n;

    if (f == INVALID_HANDLE_VALUE)
        return;
    ZeroMemory(&hd, sizeof hd);
    hd.magic = 0x474E4148u;                     /* "HANG" */
    hd.frame = g2.frame;
    hd.tris = g2.tris;
    hd.base = (DWORD)tgl_list.base;
    hd.p = (DWORD)tgl_list.p;
    hd.surf[0] = g2.cb[0].off;
    hd.surf[1] = g2.cb[1].off;
    hd.surf[2] = g2.cb[2].off;
    hd.surf[3] = g2.z.off;
    hd.surf[4] = g2.tm[0].off;
    hd.surf[5] = g2.tm[1].off;
    hd.surf[6] = g2.stage.off;
    hd.surf[7] = g2.xc.off;
    for (i = 0; i < 3; i++)
        for (r = range[i][0]; r < range[i][1]; r += 4)
            hd.reg[k++] = tgl_hw_rd(r);
    for (i = 0; i < s->list_n && i < TRIDICD_LISTS; i++)
        hd.seg_agp[i] = s->list_agp[i];
    hd.seg_n = s->list_n;
    WriteFile(f, &hd, sizeof hd, &n, NULL);
    for (i = 0; i < s->list_n && i < TRIDICD_LISTS; i++) {
        static BYTE buf[DUMP_BYTES];

        CopyMemory(buf, (const void *)s->list_lin[i], DUMP_BYTES);
        WriteFile(f, buf, DUMP_BYTES, &n, NULL);
    }
    CloseHandle(f);
}

static void crtc(const TRIDICD *s, BYTE idx, BYTE v)
{
    if (*(volatile DWORD *)(s->g_flat + 0x62) & 0x04000000u) {  /* lustro portów VGA w MMIO */
        *(volatile BYTE *)(s->mmio + 0x3D4) = idx;
        *(volatile BYTE *)(s->mmio + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

static void agp_pulse(const TRIDICD *s)
{
    crtc(s, 0x3A, 0x34);
    crtc(s, 0x3A, 0x30);
}

static int idle(void)
{
    return (tgl_hw_rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE
        && !(tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) && !(tgl_hw_rd(TRIDICD_R_STATUS) & TRIDICD_ST_QUEUED);
}

/* Próby w replay.c: bity a rejestru CR na wartość v; zwraca poprzednią zawartość. */
int g2_crtc(int idx, int a, int v)
{
    const TRIDICD *s = blk();
    int old;

    if (!s || !s->mmio)
        return -1;
    *(volatile BYTE *)(s->mmio + 0x3D4) = (BYTE)idx;
    old = *(volatile BYTE *)(s->mmio + 0x3D5);
    if (a)
        *(volatile BYTE *)(s->mmio + 0x3D5) = (BYTE)((old & ~a) | (v & a));
    return old;
}

/* Bez Win16Mutex: kto ją teraz trzyma, najwyżej odpytuje stojący układ, więc rejestrów nie zapisuje. */
static int reset(const TRIDICD *s)
{
    static const DWORD par[5] = { 1, 0x00830097u, 0x0087009Fu, 0x00BF0003u, 0xF00B6C1Bu };  /* 0x2F40–0x2F50 */
    volatile BYTE *busy = (volatile BYTE *)(s->g_flat + TRIDICD_G_BUSY);
    BYTE bus = *(volatile BYTE *)(s->mmio + 0x2126), held = *busy;
    int i;
    unsigned long long t0, lim = tgl_cyc_ms() * 200;

    if (!held)                                  /* bez przełączania ekranu w tym czasie */
        *busy = 0xFF;
    agp_pulse(s);
    crtc(s, 0x36, 0x98);
    crtc(s, 0x36, 0x98);
    agp_pulse(s);
    for (i = 0; i < 5; i++) {
        tgl_hw_wr(0x2FFC, 0x46455858u);         /* klucz rejestrów ukrytych, przed każdym zapisem */
        tgl_hw_wr(0x2FFC, 0x41584998u);
        tgl_hw_wr(0x2F40 + 4 * (DWORD)i, par[i]);
    }
    *(volatile BYTE *)(s->mmio + 0x2126) = bus;
    for (t0 = tgl_tsc(), i = 0; i < 3 && tgl_tsc() - t0 < lim;)
        i = idle() ? i + 1 : 0;
    if (!held)
        *busy = 0;
    return i == 3;
}

void g2_hang(void)
{
    const TRIDICD *s = blk();
    int ok;

    if (!s || !s->mmio || (failed >= MAX_FAILED && !g2_hs.replaying))
        return;
    while (InterlockedExchange((LONG *)&working, 1))
        Sleep(1);
    if (!idle()) {                              /* inaczej zrobił to już drugi wątek */
        if (!g2_hs.hangs++ && !g2_hs.replaying)
            dump(s);
        tgl_log("hang: 2120 %08lx 2370 %08lx 2800 %08lx, 2D: %08lx %08lx", tgl_hw_rd(0x2120), tgl_hw_rd(TRIDICD_R_LIST),
                tgl_hw_rd(TRIDICD_R_ENGINE), tgl_hw_rd(0x2138), tgl_hw_rd(0x2140));
        reset(s);                               /* po jednym resecie resztka starej listy zatrzymywała układ jeszcze */
        Sleep(2);                               /* raz przy następnej (11 razy na 15), po dwóch ani razu na 44 */
        ok = reset(s);
        failed = ok ? 0 : failed + 1;
        g2_tex_banks_lost();                    /* resztę stanu każda lista wysyła od nowa */
        tgl_log("hang: klatka %lu, powtórzenie %d, reset silnika %d: %s, 2370 %08lx 2800 %08lx 281c %08lx", g2.frame,
                g2_hs.k, g2_hs.hangs, ok ? "układ wolny" : "bez skutku", tgl_hw_rd(TRIDICD_R_LIST),
                tgl_hw_rd(TRIDICD_R_ENGINE), tgl_hw_rd(0x281C));
    }
    InterlockedExchange((LONG *)&working, 0);
}

/* We wszystkich zapisanych zawieszeniach trwa transfer listy albo praca silnika 3D. Silnikiem 3D rządzą tylko
 * nasze listy i konteksty Direct3D, więc praca innego programu nie wygląda tak samo. */
static DWORD WINAPI watch(LPVOID arg)
{
    const TRIDICD *s = arg;
    DWORD epoch = 0;
    int n = 0;

    while (WaitForSingleObject(w_ev, WATCH_MS) == WAIT_TIMEOUT) {
        int run = !s->d3d_contexts && !(*(volatile DWORD *)(s->g_flat + TRIDICD_G_FLAGS56) & TRIDICD_F56_LOST)
               && ((tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) || !(tgl_hw_rd(TRIDICD_R_ENGINE) & 1));

        n = run && tgl_list_epoch == epoch ? n + 1 : 0;
        epoch = tgl_list_epoch;
        if (n == WATCH_N) {
            tgl_log("hang: strażnik: lista %lu trwa od %d ms, wątek gry stoi", epoch, WATCH_N * WATCH_MS);
            g2_hang();
            n = 0;
        }
    }
    return 0;
}

void g2_watch(int on)
{
    DWORD id;

    if (on && !w_thr && blk() && blk()->mmio) {
        failed = 0;
        w_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
        w_thr = w_ev ? CreateThread(NULL, 16384, watch, blk(), 0, &id) : NULL;
        if (w_thr)
            SetThreadPriority(w_thr, THREAD_PRIORITY_HIGHEST);
    } else if (!on && w_thr) {
        SetEvent(w_ev);
        WaitForSingleObject(w_thr, 500);        /* przy końcu procesu wątku już nie ma */
        CloseHandle(w_thr);
        CloseHandle(w_ev);
        w_thr = w_ev = NULL;
    }
}
