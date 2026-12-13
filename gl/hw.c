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
 * Gdy go nie ma, tgl_hw_open tworzy obiekt DirectDraw (ddraw.dll ładowany dopiero wtedy)
 * i trzyma go do ostatniego tgl_hw_close; w G3 ten sam obiekt da powierzchnie buforów.
 *
 * Kod własny; pola G i rejestry według docs/03 i docs/06.
 */
#include "tgl.h"
#include <ddraw.h>
#include "../hal/w16lock.h"
#include "../hal/tridicd.h"

typedef HRESULT (WINAPI *PFN_DDCREATE)(GUID *, LPDIRECTDRAW *, IUnknown *);

static struct {
    CRITICAL_SECTION cs;
    LONG refs;
    HANDLE map;
    TRIDICD *sh;
    W16LOCK w16;
    int w16_ok;
    HMODULE ddraw;
    LPDIRECTDRAW dd;
    volatile BYTE *mmio;
    BYTE *g;
    unsigned long long cyc_ms;      /* cykle RDTSC na milisekundę, do limitów czekania */
} hw;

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

/* Obiekt DirectDraw: wywołuje DriverInit HAL-a, jeśli w systemie jeszcze go nie było. */
static void dd_create(void)
{
    PFN_DDCREATE create;
    HRESULT r;

    if (hw.dd)
        return;
    if (!hw.ddraw)
        hw.ddraw = LoadLibraryA("DDRAW.DLL");
    create = hw.ddraw ? (PFN_DDCREATE)(void (*)(void))GetProcAddress(hw.ddraw, "DirectDrawCreate")
                      : NULL;
    if (!create) {
        tgl_log("hw: brak DirectDrawCreate");
        return;
    }
    r = create(NULL, &hw.dd, NULL);
    if (r != DD_OK) {
        tgl_log("hw: DirectDrawCreate = %08lx", (DWORD)r);
        hw.dd = NULL;
        return;
    }
    r = IDirectDraw_SetCooperativeLevel(hw.dd, NULL, DDSCL_NORMAL);
    if (r != DD_OK)
        tgl_log("hw: SetCooperativeLevel = %08lx", (DWORD)r);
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
    if (s->owner != TRIDICD_OWNER_ICD) {
        /* HAL mógł zostawić operacje 2D, także w kolejce zapisów w pamięci karty. Listy
         * działają bez kolejki (oryginał wyłącza ją przed listami, docs/06). */
        if (hw_wait(TRIDICD_R_STATUS, TRIDICD_ST_QUEUED, 0, 200)
            || hw_wait(TRIDICD_R_ENGINE, 0x80000000u, 0x80000000u, 100)) {
            *(volatile BYTE *)(hw.g + TRIDICD_G_BUSY) = 0;
            r = TGL_HW_TIMEOUT;
            goto fail;
        }
        if (tgl_hw_rd(TRIDICD_R_3DEN) & TRIDICD_Q_EN)
            tgl_hw_wr(TRIDICD_R_3DEN, tgl_hw_rd(TRIDICD_R_3DEN) & ~TRIDICD_Q_EN);
        s->owner = TRIDICD_OWNER_ICD;
        __atomic_add_fetch(&s->icd_takes, 1, __ATOMIC_RELAXED);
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
            dd_create();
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
        if (hw.dd) {
            IDirectDraw_Release(hw.dd);     /* callbacki HAL-a: tu HAL przejmuje silnik z powrotem */
            hw.dd = NULL;
        }
        if (hw.sh) {
            __atomic_sub_fetch(&hw.sh->icd_contexts, 1, __ATOMIC_RELAXED);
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
