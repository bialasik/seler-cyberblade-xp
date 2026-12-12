/*
 * Zapis list komend oryginału (diagnoza D1, tools/tecra/tridcap.h).
 *
 * Stan listy oryginału 6.50.6046 (docs/06, „Pierścień oryginału”): wskaźnik zapisu
 * i wskaźnik opisu bieżącego bufora w danych oryginału. Opis bufora: +4 początek,
 * +8 koniec zapisanej części (ustawiany przy zamknięciu), +0x14 następny opis.
 * Przy zamknięciu wskaźnik zapisu przeskakuje na początek następnego bufora, więc
 * słowa dopisane w jednym wywołaniu mogą leżeć w kilku buforach.
 *
 * Tylko odczyt danych oryginału; adresy względem jego bazy, sprawdzona wersja.
 * Kod własny.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "tridcap.h"
#include "tridev.h"
#include "capture.h"
#include "measure.h"
#include "newhal.h"

#define MODE_FILE    "C:\\TRIDTEST\\HAL.INI"
#define RVA_WRITEPTR 0x5C910u               /* wskaźnik zapisu listy */
#define RVA_CURBUF   0x5C88Cu               /* opis bufora, do którego pisze */
#define BUF_START    0x04u
#define BUF_END      0x08u
#define BUF_NEXT     0x14u
#define MAX_PIECES   8

static HANDLE g_cmap;
static TRIDCAP_HDR *g_cap;
static volatile DWORD *g_wptr, *g_cur;

static inline DWORD rdtsc_lo(void)
{
    DWORD lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    (void)hi;
    return lo;
}

void cap_init(HMODULE original)
{
    DWORD kb;
    BYTE *base = (BYTE *)original;

    if (g_cap)
        return;
    kb = GetPrivateProfileIntA("hal", "capture", 0, MODE_FILE);
    if (!kb || !new_original_known(original))
        return;
    if (!g_cmap)
        g_cmap = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                    TRIDCAP_BYTES, TRIDCAP_NAME);
    if (!g_cmap)
        return;
    g_cap = (TRIDCAP_HDR *)MapViewOfFile(g_cmap, FILE_MAP_WRITE, 0, 0, 0);
    if (!g_cap)
        return;
    if (g_cap->magic != TRIDCAP_MAGIC) {
        ZeroMemory(g_cap, sizeof *g_cap);
        g_cap->version = TRIDCAP_VERSION;
        g_cap->size = TRIDCAP_BYTES;
        g_cap->magic = TRIDCAP_MAGIC;
    }
    g_cap->budget = kb * 1024u;
    g_cap->base = (DWORD)base;
    g_wptr = (volatile DWORD *)(base + RVA_WRITEPTR);
    g_cur = (volatile DWORD *)(base + RVA_CURBUF);
}

void cap_before(CAPPOS *p)
{
    if (g_cap) {
        p->ptr = *g_wptr;
        p->buf = *g_cur;
    } else {
        p->ptr = 0;
    }
}

static DWORD cur_mark(void)
{
    TRIDEV_RING *r = measure_ring();
    return r ? r->last_mark : 0;
}

void cap_after(const CAPPOS *p, DWORD id, DWORD extra)
{
    DWORD p1, b1, from[MAX_PIECES], to[MAX_PIECES], n = 0, words = 0, bytes, off, mark, i;
    DWORD b;
    TRIDCAP_REC *rec;
    BYTE *dst;

    if (!g_cap || !p->ptr)
        return;
    p1 = *g_wptr;
    b1 = *g_cur;
    if (p1 == p->ptr && b1 == p->buf)
        return;
    if (b1 == p->buf && p1 > p->ptr) {
        from[0] = p->ptr;
        to[0] = p1;
        n = 1;
    } else {
        /* Kilka buforów: koniec pierwszego, pełne pośrednie, początek ostatniego. */
        b = p->buf;
        from[n] = p->ptr;
        to[n++] = *(DWORD *)(b + BUF_END);
        for (b = *(DWORD *)(b + BUF_NEXT); b != b1 && n < MAX_PIECES - 1; b = *(DWORD *)(b + BUF_NEXT)) {
            from[n] = *(DWORD *)(b + BUF_START);
            to[n++] = *(DWORD *)(b + BUF_END);
        }
        if (b != b1)
            return;                         /* coś się nie zgadza, nie zgadujemy */
        from[n] = *(DWORD *)(b1 + BUF_START);
        to[n++] = p1;
    }
    for (i = 0; i < n; i++) {
        if (to[i] < from[i] || to[i] - from[i] > (4u << 20))
            return;
        words += (to[i] - from[i]) / 4;
    }
    if (!words)
        return;
    bytes = words * 4;
    mark = cur_mark();
    if (g_cap->mark != mark) {
        g_cap->mark = mark;
        g_cap->mark_used = 0;
    }
    if (g_cap->mark_used + bytes > g_cap->budget) {
        __atomic_add_fetch(&g_cap->dropped, bytes, __ATOMIC_RELAXED);
        return;
    }
    off = __atomic_fetch_add(&g_cap->used, sizeof *rec + bytes, __ATOMIC_RELAXED);
    if (sizeof *g_cap + off + sizeof *rec + bytes > g_cap->size) {
        __atomic_sub_fetch(&g_cap->used, sizeof *rec + bytes, __ATOMIC_RELAXED);
        __atomic_add_fetch(&g_cap->dropped, bytes, __ATOMIC_RELAXED);
        return;
    }
    g_cap->mark_used += bytes;
    rec = (TRIDCAP_REC *)((BYTE *)g_cap + sizeof *g_cap + off);
    rec->id = id | (n > 1 ? TRIDCAP_MULTI : 0);
    rec->mark = mark;
    rec->nwords = words;
    rec->p0 = p->ptr;
    rec->p1 = p1;
    rec->tsc_lo = rdtsc_lo();
    rec->extra = extra;
    dst = (BYTE *)(rec + 1);
    for (i = 0; i < n; i++) {
        CopyMemory(dst, (const void *)from[i], to[i] - from[i]);
        dst += to[i] - from[i];
    }
    __atomic_add_fetch(&g_cap->records, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&rec->tag, TRIDCAP_RTAG, __ATOMIC_RELEASE);
}
