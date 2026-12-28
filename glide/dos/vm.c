/*
 * glide2x.ovl w oknie DOS pod Windows 9x: to, czego nie wolno albo nie da się zrobić jak w trybie MS-DOS.
 *
 * Program działa w pierścieniu 3 i ma stronicowaną pamięć. Listy dla układu muszą leżeć pod znanym adresem
 * fizycznym, a taki podaje VDS (INT 4Bh, w Windows obsługuje go VDMAD), ten sam, z którego korzystają sterowniki
 * dźwięku dla DOS-u. Kartą rządzi wtedy ten, kto ma cały ekran: tryb graficzny ustawiony przez grę daje go oknu.
 */
#include "dos.h"

#define REGIONS 128

struct edds {                                   /* opis obszaru dla VDS, funkcje 8105h i 8106h */
    DWORD size, off;
    WORD seg, res, avail, used;
    struct { DWORD phys, size; } r[REGIONS];
} __attribute__((packed));

static struct edds *dds;
static WORD dds_seg;

/* 0 albo kod błędu VDS, 0x100: brak usługi. */
static int vds(DWORD ax, DWORD dx)
{
    struct dos_rm r;

    ZeroMemory(&r, sizeof r);
    r.eax = ax;
    r.edx = dx;
    r.es = dds_seg;
    dos_int(0x4B, &r);
    return r.fl & 1 ? (BYTE)r.eax ? (BYTE)r.eax : 0x100 : 0;
}

static BYTE bda_flags(void)
{
    volatile BYTE *p;

    __asm__("movl $0x47B, %0" : "=r"(p));
    return *p;
}

int vm_vds(void)
{
    return (bda_flags() & 0x20) && (dds || (dds = dos_low(sizeof *dds, &dds_seg)) != NULL);
}

/* Adres fizyczny każdej strony obszaru, z przypięciem jej w RAM-ie; 0: nie udało się. */
static int lock(BYTE *p, DWORD pages, DWORD *phys)
{
    DWORD at = 0, n;
    int i, e;

    while (at < pages) {                        /* opis mieści REGIONS kawałków */
        n = pages - at > REGIONS ? REGIONS : pages - at;
        ZeroMemory(dds, sizeof *dds);
        dds->size = n * 4096;
        dds->off = (DWORD)p + at * 4096;
        dds->avail = REGIONS;
        if ((e = vds(0x8105, 0)) != 0) {
            tgl_log("vm: VDS nie przypiął %lu KB: błąd %x", n * 4, e);
            return 0;
        }
        for (i = 0; i < dds->used && i < REGIONS; i++) {
            DWORD a = dds->r[i].phys, k = dds->r[i].size;

            for (; k >= 4096 && at < pages; k -= 4096, a += 4096)
                phys[at++] = a;
        }
        if (dds->used > REGIONS || !dds->used)
            return 0;
    }
    return 1;
}

#define POOL 512u                               /* 2 MB */
static BYTE *pool;

void vm_lists_free(void)
{
    DWORD at;

    if (!pool)
        return;
    for (at = 0; at < POOL; at += REGIONS) {
        ZeroMemory(dds, sizeof *dds);
        dds->size = REGIONS * 4096;
        dds->off = (DWORD)pool + at * 4096;
        vds(0x8106, 0);
    }
    dos_free(pool);
    pool = NULL;
}

/* Z puli stron układa n buforów po najwyżej max stron, każdy ciągły w pamięci fizycznej: układ widzi go jako jeden
 * kawałek, a procesor pisze do niego strona po stronie, bo adresy liniowe idą w dowolnej kolejności. Wynik: ile stron
 * ma każdy bufor (0: nie udało się), page[bufor * max + strona] i phys[bufor]. */
DWORD vm_lists(int n, DWORD max, BYTE **page, DWORD *phys)
{
    static DWORD ph[POOL];
    static WORD ord[POOL];
    DWORD len, i, j, got = 0;
    BYTE *m;

    vm_lists_free();
    if (!vm_vds() || !(m = pool = dos_alloc(POOL * 4096)))
        return 0;
    if (!lock(m, POOL, ph)) {
        vm_lists_free();
        return 0;
    }
    for (i = 0; i < POOL; i++) {                /* strony według adresu fizycznego */
        for (j = i; j && ph[ord[j - 1]] > ph[i]; j--)
            ord[j] = ord[j - 1];
        ord[j] = (WORD)i;
    }
    for (len = max; len && !got; len--) {
        DWORD run = 1;
        int k = 0;

        for (i = 1; i <= POOL && k < n; i++) {
            if (run == len) {
                for (j = 0; j < len; j++)
                    page[(DWORD)k * max + j] = m + ord[i - len + j] * 4096u;
                phys[k++] = ph[ord[i - len]];
                run = 0;
            }
            run = i < POOL && run && ph[ord[i]] == ph[ord[i - 1]] + 4096 ? run + 1 : 1;
        }
        if (k == n)
            got = len;
    }
    if (got < 2)                                /* lista z wierzchołkami jednego zestawu stanów musi się zmieścić */
        vm_lists_free();
    return got < 2 ? 0 : got;
}

/* Rejestr PCI przez BIOS: portami rządzi Windows. */
DWORD vm_pci(int bus, int dev, int fn, int reg)
{
    struct dos_rm r;

    ZeroMemory(&r, sizeof r);
    r.eax = 0xB10A;
    r.ebx = (DWORD)(bus << 8 | dev << 3 | fn);
    r.edi = (DWORD)reg;
    dos_int(0x1A, &r);
    return r.fl & 1 || (r.eax >> 8 & 0xFF) ? 0xFFFFFFFFu : r.ecx;
}
