/* Wspólna obsługa list AGP dla testów na HAL 6046. */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define ORIG_BASE      0xB00B0000u
#define ORIG_TIMESTAMP 0x3A778660u
#define ORIG_IMAGESIZE 0x00069000u
#define RVA_WRITEPTR   0x5C910u             /* wskaźnik zapisu listy oryginału */
#define RVA_CURBUF     0x5C88Cu             /* opis bufora, do którego pisze */
#define RVA_KICKBUF    0x5CA80u             /* opis następnego bufora do uruchomienia */
#define RVA_NBUF       0x5C884u
#define RVA_BUFSIZE    0x5C880u
#define RVA_BUFTAB     0x5CAA0u             /* opisy po 0x18 B: +0 AGP, +4 początek, +8 koniec */
#define RVA_P          0x5CB88u             /* P (dane DirectDraw sterownika), adres płaski */

#define R_ENGINE  0x2800
#define R_LSTAT   0x2370
#define F56_MMIO  0x40000u                  /* G+0x56 bit 18: oryginał bez list (AGPCmdListOff) */

#define NOP       0xFF800000u
#define REG(r)    (0x7F88000Fu | (((r) - 0x2000u) / 4u) << 4)
#define BURST(r, n) (0x7FB00000u | (DWORD)(n) << 10 | ((r) - 0x2000u) / 4u)

#ifndef MAX_BYTES
#define MAX_BYTES (1u << 20)
#endif

#ifdef PROBE_SIDE                           /* powierzchnia testu: kwadrat albo PROBE_W x PROBE_H */
#ifndef PROBE_W
#define PROBE_W PROBE_SIDE
#define PROBE_H PROBE_SIDE
#endif
#endif

static volatile BYTE *M;
static unsigned long long g_cyc_us;
static int g_stuck;
static DWORD *g_buf;                        /* adres liniowy pożyczonego bufora */
static DWORD g_agp, g_start_mode;
static DWORD g_save[MAX_BYTES / 4];
static DWORD g_poll_gap_us;                 /* przerwa między odczytami stanu, gdy lista trwa */

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static inline DWORD R(DWORD r) { return *(volatile DWORD *)(M + r); }
static inline void W(DWORD r, DWORD v) { *(volatile DWORD *)(M + r) = v; }

static int list_idle(void)
{
    return !(R(R_LSTAT) & 0x100) && (R(R_ENGINE) & 0x80000001u) == 0x80000001u;
}

/* Czeka na koniec listy: pięć odczytów „gotowe” z rzędu, najwyżej 200 ms. */
static int wait_done(void)
{
    unsigned long long t0 = rdtsc();
    int ok = 0;

    while (ok < 5) {
        ok = list_idle() ? ok + 1 : 0;
        if (!ok && g_poll_gap_us) {
            /* Odczekanie bez dostępu do karty (sam licznik TSC). */
            unsigned long long t1 = rdtsc();
            while (rdtsc() - t1 < g_cyc_us * g_poll_gap_us)
                ;
        }
        if (rdtsc() - t0 > g_cyc_us * 200000) {
            g_stuck = 1;
            return -1;
        }
    }
    return 0;
}

/* Uruchamia n słów z początku bufora (dopełnia NOP-ami do 16 B) i zwraca czas w cyklach
 * od uruchomienia do końca, albo 0 przy przekroczeniu limitu. */
static unsigned long long run_list(DWORD n)
{
    unsigned long long t0;
    DWORD bytes;

    while (n & 3)
        g_buf[n++] = NOP;
    bytes = n * 4;
    if (wait_done())
        return 0;
    /* Bufor AGP jest zapisywany z łączeniem zapisów: operacja z LOCK opróżnia bufory WC. */
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    t0 = rdtsc();
    W(0x236C, 0x10000000u);
    W(0x234C, ((bytes >> 3) - 1) << 13);
    W(0x2350, g_agp);
    W(0x2354, 0);
    W(0x2368, g_start_mode);
    if (wait_done())
        return 0;
    return rdtsc() - t0;
}

/* Bufor oryginału, którego nie używa: ani bieżący do zapisu, ani do uruchomienia,
 * ani następny po nich. 0 = OK. */
static int borrow(char *why, int whylen)
{
    BYTE *b = (BYTE *)ORIG_BASE;
    IMAGE_NT_HEADERS *nt;
    DWORD n, size, cur, kick, wptr, i, e = 0;
    BYTE *p;

    if (IsBadReadPtr(b, 0x1000)) {
        wsprintfA(why, "oryginal nie lezy pod %08lx", ORIG_BASE);
        return -1;
    }
    nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != ORIG_TIMESTAMP || nt->OptionalHeader.SizeOfImage != ORIG_IMAGESIZE) {
        wsprintfA(why, "inna wersja oryginalu");
        return -1;
    }
    n = *(DWORD *)(b + RVA_NBUF);
    size = *(DWORD *)(b + RVA_BUFSIZE);
    cur = *(DWORD *)(b + RVA_CURBUF);
    kick = *(DWORD *)(b + RVA_KICKBUF);
    wptr = *(DWORD *)(b + RVA_WRITEPTR);
    p = *(BYTE **)(b + RVA_P);
    if (n < 3 || n > 8 || size < MAX_BYTES || !p) {
        wsprintfA(why, "ring oryginalu: %lu buforow po %lu B", n, size);
        return -1;
    }
    if (cur != kick || wptr != *(DWORD *)(cur + 4)) {
        wsprintfA(why, "ring oryginalu nie jest pusty");
        return -1;
    }
    for (i = 0; i < n; i++) {
        e = ORIG_BASE + RVA_BUFTAB + i * 0x18;
        if (e != cur && e != *(DWORD *)(cur + 0x14))
            break;
    }
    if (i == n)
        return -1;
    g_agp = *(DWORD *)e;
    g_buf = *(DWORD **)(e + 4);
    g_start_mode = (p[0x543] & 2) ? 0xA0001u : 0xA0000u;
    wsprintfA(why, "%lu buforow po %lu KB, pozyczony nr %lu: liniowy %08lx, AGP %08lx, start %05lx",
              n, size >> 10, i, (DWORD)g_buf, g_agp, g_start_mode);
    (void)whylen;
    return 0;
}

static void calibrate(void)
{
    LONGLONG a = now(), b;
    unsigned long long t0 = rdtsc();

    do
        b = now();
    while (us(b - a) < 20000);
    g_cyc_us = (rdtsc() - t0) / us(b - a);
    if (!g_cyc_us)
        g_cyc_us = 1;
}

static void execute(const char *tests);
static void report(void);

#ifdef PROBE_SIDE
static DDSURFACEDESC target;
static DWORD target_off;
#endif

static int run(const char *tests)
{
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    DDSURFACEDESC d;
    char why[160];
    int code = 0;
    DWORD g56;

    calibrate();
    /* Nasz HAL przestawia oryginał na MMIO przy DriverInit, czyli przy tworzeniu obiektu
     * DirectDraw: bit 18 sprawdzamy dopiero potem. */
    if (DirectDrawCreate(NULL, &dd, NULL) != DD_OK)
        return 3;
    if (!ring || ring->hal_mode != TRIDEV_MODE_NEW || !ring->mmio || !ring->g_flat) {
        out("brak adresow w pamieci wspoldzielonej (potrzebny posrednik w trybie new)\r\n");
        code = 1;
        goto done;
    }
    M = (volatile BYTE *)ring->mmio;
    g56 = *(DWORD *)(ring->g_flat + 0x56);
    out("MMIO %08lx, G+0x56 %08lx, zegar %lu MHz\r\n", ring->mmio, g56, (DWORD)g_cyc_us);
    if (!(g56 & F56_MMIO)) {
        out("oryginal pracuje na listach (G+0x56 bit 18 = 0): istnieje kontekst D3D albo nie tryb new\r\n");
        code = 2;
        goto done;
    }
    if (IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL) != DD_OK) {
        code = 4;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
#ifdef PROBE_SIDE
    d.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = PROBE_W;
    d.dwHeight = PROBE_H;
    d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
#else
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
#endif
    if (IDirectDraw_CreateSurface(dd, &d, &prim, NULL) != DD_OK) {
        code = 5;
        goto done;
    }
    ZeroMemory(&d, sizeof d);
    d.dwSize = sizeof d;
    /* Blokada ekranu = Win16Mutex: GDI ani inny program nie ruszy układu w trakcie. */
    if (IDirectDrawSurface_Lock(prim, NULL, &d, DDLOCK_WAIT, NULL) != DD_OK) {
        code = 6;
        goto done;
    }
#ifdef PROBE_SIDE
    target = d;
    target_off = (DWORD)d.lpSurface - ring->fb;
    if (!ring->fb || !d.lpSurface || !target_off || (target_off & 15)
        || d.lPitch < 2 * PROBE_W || d.lPitch > 4096 || (d.lPitch & 15)
        || target_off > (16u << 20) - PROBE_H * d.lPitch
        || d.ddpfPixelFormat.dwRGBBitCount != 16 || d.ddpfPixelFormat.dwGBitMask != 0x7e0) {
        IDirectDrawSurface_Unlock(prim, NULL);
        code = 8;
        goto done;
    }
#endif
    if (borrow(why, sizeof why) < 0) {
        IDirectDrawSurface_Unlock(prim, NULL);
        out("bufor: %s\r\n", why);
        code = 7;
        goto done;
    }
    if (!g_agp || !g_buf || (g_agp & 15) || g_agp > 0xffffffffu - MAX_BYTES
        || IsBadWritePtr(g_buf, MAX_BYTES) || wait_done()) {
        IDirectDrawSurface_Unlock(prim, NULL);
        code = g_stuck ? 10 : 9;
        goto done;
    }
    CopyMemory(g_save, g_buf, MAX_BYTES);
    execute(tests);
    if (!g_stuck)
        CopyMemory(g_buf, g_save, MAX_BYTES);
    IDirectDrawSurface_Unlock(prim, NULL);

    out("bufor: %s\r\n\r\n", why);
    report();
    if (g_stuck) {
        out("uklad nie skonczyl listy w 200 ms: 0x2370 %08lx, 0x2800 %08lx\r\n", R(R_LSTAT), R(R_ENGINE));
        code = 10;
    }
done:
    if (prim)
        IDirectDrawSurface_Release(prim);
    if (dd)
        IDirectDraw_Release(dd);
    return code;
}
