/*
 * Tryb measure pośrednika: opakowuje callbacki oryginalnego HAL-a i mierzy je.
 *
 * Po oryginalnym DriverInit tabele callbacków leżą w danych DirectDraw (P, adres 16:16
 * w G+0x72), a DDHALINFO wskazuje na nie (docs/03-win98-driver-analysis.md). Każdy
 * wskaźnik do kodu oryginału zamieniamy na opakowanie z własnym numerem slotu; tabele
 * zwracane przez GetDriverInfo (m.in. DrawPrimitives2) podmieniamy w jego opakowaniu.
 * Opakowanie mierzy czas RDTSC i dopisuje liczniki do pamięci współdzielonej
 * (tools/tecra/tridev.h), a gdy agent włączy zdarzenia, także rekord TRIDEV_T_CALL.
 *
 * Kod własny. Układ struktur DDI z nagłówków mingw-w64 (pochodzą z Wine), offsety
 * sprawdzone statycznie z wartościami zapisywanymi przez oryginał.
 */
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <ddrawi.h>
#include <d3dhal.h>
#include <stddef.h>
#include "tridev.h"
#include "measure.h"
#include "newhal.h"
#include "capture.h"
#include "w16lock.h"

#define A(x, v) _Static_assert((x) == (v), #x)
A(sizeof(DDHALINFO), 0x1CC);
A(offsetof(DDHALINFO, GetDriverInfo), 0x1A0);
A(offsetof(DDHALINFO, lpD3DHALCallbacks), 0x1C4);
A(offsetof(DDHALINFO, lpD3DGlobalDriverData), 0x1C0);
A(sizeof(D3DHAL_GLOBALDRIVERDATA), 0xC0);
A(offsetof(D3DHAL_GLOBALDRIVERDATA, hwCaps.dwDeviceZBufferBitDepth), 0xA4);
A(sizeof(DDHAL_DDCALLBACKS), 0x30);
A(sizeof(DDHAL_DDSURFACECALLBACKS), 0x40);
A(sizeof(DDHAL_DDPALETTECALLBACKS), 0x10);
A(sizeof(DDHAL_DDEXEBUFCALLBACKS), 0x1C);
A(sizeof(D3DHAL_CALLBACKS), 0x8C);
A(offsetof(D3DHAL_CALLBACKS3, DrawPrimitives2), 0x14);
A(sizeof(TRIDEV_STAT), 32);
A(offsetof(TRIDEV_RING, stat), 0x40);
A(offsetof(TRIDEV_RING, rec), 0x840);
A(TRIDEV_STATS_BYTES, 0x840);

/* Gdzie oryginał trzyma DDHALINFO: P + k * 0x1CC + 0x18 (k = indeks urządzenia, 0 albo 1). */
#define P_HALINFO(p, k) ((DDHALINFO *)((BYTE *)(p) + (k) * 0x1CC + 0x18))
#define G_P16           0x72                /* G: wskaźnik 16:16 na P */

enum { K_PLAIN, K_GDI, K_DP2, K_LOCK, K_BLT, K_FLIP };

typedef struct SLOT {
    CB1 fn;                                 /* funkcja oryginału */
    IMPL impl;                              /* tryb new: nasza funkcja albo NULL */
    DWORD id;                               /* TRIDEV_ID */
    short rval;                             /* offset ddRVal w danych wywołania albo -1 */
    short flags;                            /* offset dwFlags albo -1 */
    int kind;
} SLOT;

/* Wszystko w sekcjach współdzielonych (pe9x.py fixup): callbacki wołane są w kontekście
 * różnych procesów, a DriverInit w DDHELP.EXE. */
static SLOT g_slot[TRIDEV_SLOTS];
static volatile LONG g_nslots;
static volatile LONG g_lock;
static TRIDEV_RING *g_ring;
static HANDLE g_map;
static DWORD g_text_lo, g_text_hi;          /* zakres kodu oryginału */
static BYTE *g_G;                           /* G (struktura sterownika) jako adres płaski */
static W16LOCK g_w16;                       /* blokada Win16: pomiar, czy callback ją trzyma */
static int g_w16_ok;

#define G_FB      0x20                      /* adres liniowy framebuffera */
#define G_FLAGS56 0x56                      /* bit 0: Windows w tle, bit 10: VGA u DOS-a */
#define G_MMIO    0x4C                      /* adres liniowy MMIO */
#define G_AGP     0x10D                     /* adres liniowy początku obszaru AGP */

static inline unsigned long long rdtsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("rdtsc" : "=A"(t));
    return t;
}

static void ring_put(DWORD type, unsigned long long tsc, DWORD a, DWORD b, DWORD c, DWORD d)
{
    DWORD n = __atomic_fetch_add(&g_ring->head, 1, __ATOMIC_RELAXED);
    TRIDEV_REC *r = &g_ring->rec[n & (TRIDEV_COUNT - 1)];
    r->type = type;
    r->tsc_lo = (DWORD)tsc;
    r->tsc_hi = (DWORD)(tsc >> 32);
    r->a = a;
    r->b = b;
    r->c = c;
    r->d = d;
    __atomic_store_n(&r->seq, n + 1, __ATOMIC_RELEASE);
}

/* ---------- opis znanych callbacków ---------- */

typedef struct KNOWN {
    DWORD id;
    short rval, flags;
    int kind;
} KNOWN;

/* Offset ddRVal liczbą tam, gdzie nagłówek Wine nie ma pełnej struktury; układ pól wg DDK:
 * WAITFORVERTICALBLANK {lpDD, dwFlags, bIsInVB, hEvent, ddRVal}, GETSCANLINE {lpDD, dwScanLine,
 * ddRVal}, SETCOLORKEY {lpDD, lpDDSurface, dwFlags, ckNew (8 B), ddRVal}, GETBLTSTATUS
 * i GETFLIPSTATUS {lpDD, lpDDSurface, dwFlags, ddRVal}, VALIDATETEXTURESTAGESTATE {dwhContext,
 * dwFlags, dwReserved, dwNumPasses, ddrval}, CREATESURFACEEX {dwFlags, lpDDLcl, lpDDSLcl, ddRVal},
 * GETDRIVERSTATE {dwFlags, dwhContext, lpdwStates, dwLength, ddRVal}, DESTROYDDLOCAL {dwFlags,
 * pDDLcl, ddRVal}. */
#define F(type, member) ((short)(offsetof(type, member) / 4))
#define O(type, member) ((short)offsetof(type, member))

static const KNOWN k_known[] = {
    { TRIDEV_ID(TRIDEV_TAB_DD, F(DDHAL_DDCALLBACKS, CreateSurface)), O(DDHAL_CREATESURFACEDATA, ddRVal), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_DD, F(DDHAL_DDCALLBACKS, CanCreateSurface)), O(DDHAL_CANCREATESURFACEDATA, ddRVal), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_DD, F(DDHAL_DDCALLBACKS, WaitForVerticalBlank)), 0x10, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_DD, F(DDHAL_DDCALLBACKS, GetScanLine)), 0x08, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, DestroySurface)), O(DDHAL_DESTROYSURFACEDATA, ddRVal), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, Flip)), O(DDHAL_FLIPDATA, ddRVal), O(DDHAL_FLIPDATA, dwFlags), K_FLIP },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, Lock)), O(DDHAL_LOCKDATA, ddRVal), O(DDHAL_LOCKDATA, dwFlags), K_LOCK },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, Unlock)), O(DDHAL_UNLOCKDATA, ddRVal), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, Blt)), O(DDHAL_BLTDATA, ddRVal), O(DDHAL_BLTDATA, dwFlags), K_BLT },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, SetColorKey)), 0x14, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, GetBltStatus)), 0x0C, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_SURF, F(DDHAL_DDSURFACECALLBACKS, GetFlipStatus)), 0x0C, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_HALINFO, F(DDHALINFO, GetDriverInfo)), O(DDHAL_GETDRIVERINFODATA, ddRVal), -1, K_GDI },
    { TRIDEV_ID(TRIDEV_TAB_D3D, F(D3DHAL_CALLBACKS, ContextCreate)), O(D3DHAL_CONTEXTCREATEDATA, ddrval), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_D3D, F(D3DHAL_CALLBACKS, ContextDestroy)), O(D3DHAL_CONTEXTDESTROYDATA, ddrval), -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_D3D3, F(D3DHAL_CALLBACKS3, DrawPrimitives2)), O(D3DHAL_DRAWPRIMITIVES2DATA, ddrval), -1, K_DP2 },
    { TRIDEV_ID(TRIDEV_TAB_D3D3, F(D3DHAL_CALLBACKS3, ValidateTextureStageState)), 0x10, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_MISC2, F(DDHAL_DDMISCELLANEOUS2CALLBACKS, CreateSurfaceEx)), 0x0C, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_MISC2, F(DDHAL_DDMISCELLANEOUS2CALLBACKS, GetDriverState)), 0x10, -1, K_PLAIN },
    { TRIDEV_ID(TRIDEV_TAB_MISC2, F(DDHAL_DDMISCELLANEOUS2CALLBACKS, DestroyDDLocal)), 0x08, -1, K_PLAIN },
};

/* Tabele oddawane przez GetDriverInfo, które opakowujemy. */
static const struct { const GUID *guid; DWORD tab; } k_gdi[] = {
    { &GUID_D3DCallbacks3, TRIDEV_TAB_D3D3 },
    { &GUID_D3DCallbacks2, TRIDEV_TAB_D3D2 },
    { &GUID_MiscellaneousCallbacks, TRIDEV_TAB_MISC },
    { &GUID_Miscellaneous2Callbacks, TRIDEV_TAB_MISC2 },
};

/* ---------- opakowania ---------- */

static void gdi_post(DDHAL_GETDRIVERINFODATA *g);

/* Rejestry stanu układu w zdarzeniu TRIDEV_T_REGS. Tylko odczyt rejestrów, które oryginał
 * sam odpytuje w pętlach; pomijamy, gdy pamięć karty należy do DOS-a albo Windows jest
 * w tle (wtedy oryginał też nie dotyka układu albo przełącza GR06). */
static void regs_event(DWORD id, DWORD phase)
{
    const volatile BYTE *m;

    if (!g_G || (*(volatile DWORD *)(g_G + G_FLAGS56) & 0x401))
        return;
    m = *(BYTE *volatile *)(g_G + G_MMIO);
    if (!m)
        return;
    ring_put(TRIDEV_T_REGS, rdtsc(), id | phase << 16, *(const volatile DWORD *)(m + 0x2120),
             *(const volatile DWORD *)(m + 0x2370), *(const volatile DWORD *)(m + 0x2800));
}

static DWORD slot_call(unsigned i, void *data)
{
    const SLOT *s = &g_slot[i];
    unsigned long long t0, dt;
    DWORD r, dt32;
    CAPPOS cp;
    int regs = g_ring && g_ring->events && (s->kind == K_LOCK || s->kind == K_FLIP);

    if (regs)
        regs_event(s->id, 0);
    if (g_w16_ok && g_ring) {
        int held = g_w16.confirm_w16() != 0;
        __atomic_or_fetch(&g_ring->stat[i].id, held ? TRIDEV_ID_W16 : TRIDEV_ID_NOW16, __ATOMIC_RELAXED);
        __atomic_add_fetch(held ? &g_ring->w16_held : &g_ring->w16_free, 1, __ATOMIC_RELAXED);
    }
    new_yield_icd();
    cap_before(&cp);
    t0 = rdtsc();
    if (s->impl) {
        r = s->impl(data, s->fn);
    } else {
        new_before_orig();
        r = s->fn(data);
    }
    dt = rdtsc() - t0;
    if (cp.ptr)
        cap_after(&cp, s->id, s->kind == K_DP2
                  ? ((D3DHAL_DRAWPRIMITIVES2DATA *)data)->dwCommandLength : 0);
    if (regs)
        regs_event(s->id, 1);
    if (s->kind == K_GDI)
        gdi_post((DDHAL_GETDRIVERINFODATA *)data);
    if (g_ring) {
        TRIDEV_STAT *st = &g_ring->stat[i];
        HRESULT rv = (s->rval >= 0 && r == DDHAL_DRIVER_HANDLED)
                     ? *(HRESULT *)((BYTE *)data + s->rval) : DD_OK;
        DWORD m;

        dt32 = dt > 0xFFFFFFFFull ? 0xFFFFFFFFu : (DWORD)dt;
        __atomic_add_fetch(&st->calls, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch((volatile unsigned long long *)&st->cyc_lo, dt, __ATOMIC_RELAXED);
        m = st->max;
        while (dt32 > m && !__atomic_compare_exchange_n(&st->max, &m, dt32, 1,
                                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            ;
        if (rv != DD_OK) {
            __atomic_add_fetch(&st->errors, 1, __ATOMIC_RELAXED);
            if (rv == DDERR_WASSTILLDRAWING)
                __atomic_add_fetch(&st->busy, 1, __ATOMIC_RELAXED);
        }
        if (g_ring->events) {
            DWORD c = 0, d = (DWORD)rv;
            if (s->kind == K_DP2) {
                D3DHAL_DRAWPRIMITIVES2DATA *p = data;
                /* bit 31: flagi obecne, bity 23-30: dwFlags & 0xFF, bity 0-22: długość komend */
                c = 0x80000000u | (p->dwFlags & 0xFFu) << 23 | (p->dwCommandLength & 0x7FFFFFu);
                d = p->dwVertexLength;
            } else if (s->flags >= 0) {
                c = *(DWORD *)((BYTE *)data + s->flags);
            }
            ring_put(TRIDEV_T_CALL, t0, s->id | (r << 16), dt32, c, d);
        }
    }
    return r;
}

#define W(x) static DWORD WINAPI wrap_##x(void *d) { return slot_call(0##x, d); }
#define W8(h) W(h##0) W(h##1) W(h##2) W(h##3) W(h##4) W(h##5) W(h##6) W(h##7)
W8(0) W8(1) W8(2) W8(3) W8(4) W8(5) W8(6) W8(7)
#define P(x) wrap_##x,
#define P8(h) P(h##0) P(h##1) P(h##2) P(h##3) P(h##4) P(h##5) P(h##6) P(h##7)
static const CB1 k_wrap[TRIDEV_SLOTS] = { P8(0) P8(1) P8(2) P8(3) P8(4) P8(5) P8(6) P8(7) };

static int in_text(DWORD v)
{
    return v >= g_text_lo && v < g_text_hi;
}

/* Slot dla funkcji oryginału: ten sam adres dostaje ten sam slot. -1: brak miejsca. */
static int slot_for(DWORD fn, DWORD id)
{
    int i, n;
    unsigned k;

    while (InterlockedExchange((LONG *)&g_lock, 1))
        Sleep(0);
    n = g_nslots;
    for (i = 0; i < n; i++)
        if ((DWORD)g_slot[i].fn == fn)
            goto out;
    if (n >= (int)TRIDEV_SLOTS) {
        i = -1;
        goto out;
    }
    g_slot[n].fn = (CB1)fn;
    g_slot[n].id = id;
    g_slot[n].rval = -1;
    g_slot[n].flags = -1;
    g_slot[n].kind = K_PLAIN;
    g_slot[n].impl = new_impl_for(id);
    for (k = 0; k < sizeof k_known / sizeof k_known[0]; k++)
        if (k_known[k].id == id) {
            g_slot[n].rval = k_known[k].rval;
            g_slot[n].flags = k_known[k].flags;
            g_slot[n].kind = k_known[k].kind;
        }
    if (g_ring) {
        TRIDEV_STAT *st = &g_ring->stat[n];
        st->calls = st->errors = st->busy = st->max = st->cyc_lo = st->cyc_hi = 0;
        st->orig = fn;
        st->id = id | (g_slot[n].impl ? TRIDEV_ID_NEW : 0);
        g_ring->hal_slots = n + 1;
    }
    g_nslots = n + 1;
    i = n;
out:
    InterlockedExchange((LONG *)&g_lock, 0);
    return i;
}

/* Podmienia wskaźniki do kodu oryginału w polach [first, end) tabeli. Zwraca liczbę podmian.
 * Wolno to robić tylko w tabelach samych callbacków: oryginał nie ma sekcji stałych, więc
 * wskaźnik do danych tylko do odczytu też może wskazywać do sekcji kodu. */
static int patch_table(void *tab, DWORD first, DWORD end, DWORD table)
{
    DWORD *p = tab, f;
    int n = 0;

    for (f = first; f < end; f++) {
        int i;
        if (!in_text(p[f]))
            continue;
        i = slot_for(p[f], TRIDEV_ID(table, f));
        if (i < 0)
            continue;
        p[f] = (DWORD)k_wrap[i];
        n++;
    }
    return n;
}

static int guid_eq(const GUID *a, const GUID *b)
{
    const BYTE *x = (const BYTE *)a, *y = (const BYTE *)b;
    int i;
    for (i = 0; i < 16; i++)
        if (x[i] != y[i])
            return 0;
    return 1;
}

static void gdi_post(DDHAL_GETDRIVERINFODATA *g)
{
    unsigned k;
    DWORD n;

    if (g->ddRVal != DD_OK || !g->lpvData)
        return;
    n = g->dwActualSize < g->dwExpectedSize ? g->dwActualSize : g->dwExpectedSize;
    for (k = 0; k < sizeof k_gdi / sizeof k_gdi[0]; k++)
        if (guid_eq(&g->guidInfo, k_gdi[k].guid))
            patch_table(g->lpvData, 2, n / 4, k_gdi[k].tab);  /* po dwSize i dwFlags */
}

/* ---------- inicjalizacja ---------- */

TRIDEV_RING *measure_ring(void)
{
    if (g_ring)
        return g_ring;
    if (!g_map)
        g_map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                   sizeof(TRIDEV_RING), TRIDEV_NAME);
    if (g_map) {
        TRIDEV_RING *r = (TRIDEV_RING *)MapViewOfFile(g_map, FILE_MAP_WRITE, 0, 0, 0);
        if (r && r->magic != TRIDEV_MAGIC) {
            r->version = TRIDEV_VERSION;
            r->count = TRIDEV_COUNT;
            r->head = 0;
            r->magic = TRIDEV_MAGIC;
        }
        /* Blok starszej wersji (np. od starego agenta) może być mniejszy: nie używamy go. */
        if (r && r->version == TRIDEV_VERSION && r->count == TRIDEV_COUNT)
            g_ring = r;
    }
    return g_ring;
}

void measure_event(DWORD type, DWORD a, DWORD b, DWORD c, DWORD d)
{
    if (measure_ring())
        ring_put(type, rdtsc(), a, b, c, d);
}

static void text_range(HMODULE m)
{
    BYTE *base = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    WORD i;

    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
        if (s->Characteristics & IMAGE_SCN_CNT_CODE) {
            g_text_lo = (DWORD)base + s->VirtualAddress;
            g_text_hi = g_text_lo + s->Misc.VirtualSize;
            return;
        }
}

void *hal_mapsl(DWORD p16)
{
    typedef void *(WINAPI *MAPSL)(DWORD);
    static MAPSL mapsl;

    if (!mapsl)
        mapsl = (MAPSL)(void (*)(void))GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "MapSL");
    return mapsl && p16 ? mapsl(p16) : NULL;
}

int measure_patch(HMODULE original, DWORD context)
{
    BYTE *g, *p;
    int k, n = 0;

    if (!g_text_lo)
        text_range(original);
    if (!g_text_lo)
        return -1;
    measure_ring();
    cap_init(original);
    if (!g_w16_ok)
        g_w16_ok = w16_init(&g_w16) == 0;
    g = hal_mapsl(context);
    if (!g)
        return -1;
    g_G = g;
    if (g_ring) {
        /* Adresy dla agenta i programów testowych (np. eksperymenty z rejestrami). */
        g_ring->g_flat = (DWORD)g;
        g_ring->mmio = *(DWORD *)(g + G_MMIO);
        g_ring->fb = *(DWORD *)(g + G_FB);
        g_ring->agp = *(DWORD *)(g + G_AGP);
    }
    p = hal_mapsl(*(DWORD *)(g + G_P16));
    if (!p)
        return -1;
    for (k = 0; k < 2; k++) {
        DDHALINFO *hi = P_HALINFO(p, k);
        if (hi->dwSize != sizeof(DDHALINFO) || !in_text((DWORD)hi->GetDriverInfo))
            continue;
        new_z16((void *)hi->lpD3DGlobalDriverData);
#define TAB(ptr, type, first, id) \
        if ((ptr) && ((type *)(ptr))->dwSize == sizeof(type)) \
            n += patch_table((void *)(ptr), (first), sizeof(type) / 4, (id))
        TAB(hi->lpDDCallbacks, DDHAL_DDCALLBACKS, 2, TRIDEV_TAB_DD);
        TAB(hi->lpDDSurfaceCallbacks, DDHAL_DDSURFACECALLBACKS, 2, TRIDEV_TAB_SURF);
        TAB(hi->lpDDPaletteCallbacks, DDHAL_DDPALETTECALLBACKS, 2, TRIDEV_TAB_PAL);
        TAB(hi->lpDDExeBufCallbacks, DDHAL_DDEXEBUFCALLBACKS, 2, TRIDEV_TAB_EXEBUF);
        TAB(hi->lpD3DHALCallbacks, D3DHAL_CALLBACKS, 1, TRIDEV_TAB_D3D);   /* bez dwFlags */
#undef TAB
        n += patch_table(hi, offsetof(DDHALINFO, GetDriverInfo) / 4,
                         offsetof(DDHALINFO, GetDriverInfo) / 4 + 1, TRIDEV_TAB_HALINFO);
    }
    if (g_ring)
        g_ring->new_groups = new_groups();  /* po new_z16: NEW_Z16_ON */
    return n;
}
