/*
 * glide2x.dll: zawieszony układ. Gdy lista nie kończy się w sekundę, ten plik zapisuje ją razem ze
 * stanem rejestrów do C:\TRIDTEST\GLHANG.BIN (tests/hangdec.py) i resetuje silnik, żeby gra i pulpit
 * nie czekały na niego bez końca. Kolejność i wartości resetu opisuje docs/03 (synchronizacja, reset).
 */
#include "g2.h"
#include "../hal/tridicd.h"

#define DUMP_BYTES 0x10000u             /* z każdego odcinka listy */
#define MAX_RESETS 3
#define NOP 0xFF800000u

static int hangs, replaying, rep_k;
static struct { DWORD magic, frame, tris, base, p, seg_n, seg_agp[TRIDICD_LISTS], surf[8], reg[64]; } hd;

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

static int reset(const TRIDICD *s)
{
    static const DWORD par[5] = { 1, 0x00830097u, 0x0087009Fu, 0x00BF0003u, 0xF00B6C1Bu };  /* 0x2F40–0x2F50 */
    BYTE bus = *(volatile BYTE *)(s->mmio + 0x2126);
    int locked = tgl_hw_enter() == TGL_HW_OK, i;
    unsigned long long t0, lim = tgl_cyc_ms() * 200;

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
        i = (tgl_hw_rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE
            && !(tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) ? i + 1 : 0;
    if (locked)
        tgl_hw_leave();
    return i == 3;
}

void g2_hang(void)
{
    const TRIDICD *s = blk();
    int ok;

    if (!s || !s->mmio || (hangs >= MAX_RESETS && !replaying))
        return;
    if (!hangs++ && !replaying)
        dump(s);
    ok = reset(s);
    tgl_log("hang: klatka %lu, powtórzenie %d, reset silnika %d: %s, 2370 %08lx 2800 %08lx 281c %08lx", g2.frame, rep_k, hangs,
            ok ? "układ wolny" : "bez skutku", tgl_hw_rd(TRIDICD_R_LIST), tgl_hw_rd(TRIDICD_R_ENGINE), tgl_hw_rd(0x281C));
    tgl_list.fresh = 1;                         /* następny trójkąt wysyła cały stan */
    tgl_list.owner = NULL;
}

/*
 * Odtwarzanie listy z C:\\TRIDTEST\\GLPLAY.BIN (kopia GLHANG.BIN): replay=N razy przy pierwszej zamianie
 * buforów, w oknie o tych samych adresach powierzchni. rmode wyłącza części listy: 1 kopie tekstur,
 * 2 mieszanie, 4 klucz koloru, 8 palety, 16 test Z, 32 powtórzone kopie 1x1; 64: procesor pisze
 * w tym czasie do pamięci karty, 128: tworzy i zwalnia powierzchnię, 256: Lock i Unlock,
 * 512: bez drugiej kopii 1x1, 1024: lista cięta przy każdej kopii (2048 tylko
 * przed nią, 3072 tylko po niej), bity od 12: szerokość kopii 1x1.
 */
static DWORD sum(const struct g2_surf *s)
{
    DWORD a = 1, x, y;

    for (y = 0; y < (DWORD)g2.h; y++)
        for (x = 0; x < (DWORD)g2.w / 2; x++)
            a = (a << 5 | a >> 27) ^ ((const DWORD *)(s->mem + y * s->pitch))[x];
    return a;
}

void g2_replay(int count, int mode)
{
    static DWORD w[DUMP_BYTES / 4];
    HANDLE f = CreateFileA(TGL_DIR "\\GLPLAY.BIN", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    static WORD cuts[2048];
    DWORD n = 0, i, k, got, copies = 0, small = 0, wide = (DWORD)mode >> 12, ncut = 0;
    unsigned long long t0;

    if (f == INVALID_HANDLE_VALUE)
        return;
    ReadFile(f, &hd, sizeof hd, &got, NULL);
    for (k = 0; k < hd.seg_n && k < TRIDICD_LISTS && hd.seg_agp[k] != hd.reg[24 + 4]; k++)
        ;
    SetFilePointer(f, (LONG)(sizeof hd + k * DUMP_BYTES), NULL, FILE_BEGIN);
    ReadFile(f, w, DUMP_BYTES, &got, NULL);
    CloseHandle(f);
    n = ((hd.reg[24 + 3] >> 13) + 1) * 2;
    if (k >= hd.seg_n || n > DUMP_BYTES / 4 || hd.surf[3] != g2.z.off || hd.surf[4] != g2.tm[0].off) {
        tgl_log("replay: zapis nie pasuje (odcinek %lu, słów %lu, Z %06lx i %06lx)", k, n, hd.surf[3], g2.z.off);
        return;
    }
    for (i = 0; i + 1 < n;) {
        DWORD v = w[i], r = 0x2000 + (v >> 4 & 0xFFF) * 4;

        if (v == NOP || v >> 20 == 0xFFC) {
            i++;
        } else if (v >> 16 == 0x7FB0) {
            if (mode & 8)
                for (k = 0; k < 17; k++)
                    w[i + k] = NOP;
            i += 17;
        } else if (v == 0xFFE88081u) {
            i += 22;                            /* 7 słów na wierzchołek (jedna tekstura) */
        } else {
            if (r == 0x2140) {
                small = w[i + 1] == 0x00010001u ? small + 1 : 0;
                if (small && wide)
                    w[i + 1] = wide << 16 | 1u;
                if (!small && ncut < 2047)      /* przed kopią (początek bloku rejestrów 2D) */
                    cuts[ncut++] = (WORD)i;
            }
            if (r == 0x2124) {
                copies++;
                if (small == 2 && ncut < 2047)
                    cuts[ncut++] = (WORD)(i + 2);
                if ((mode & 1) || ((mode & 32) && small) || ((mode & 512) && small == 2))
                    w[i] = w[i + 1] = NOP;
            }
            if (r == 0x2C04)
                w[i + 1] &= ~((mode & 2 ? 0x2u : 0) | (mode & 4 ? 0x20u : 0) | (mode & 16 ? 0x180000u : 0));
            i += 2;
        }
    }
    replaying = 1;
    hangs = 0;
    g2_sync();
    for (i = 0; i < 0x20000; i++)               /* źródło kopii: miejsce bufora pośredniego z zapisu */
        ((volatile DWORD *)(g2.tm[0].mem + (hd.surf[6] - hd.surf[4])))[i] = i * 0x9E3779B9u;
    t0 = tgl_tsc();
    for (k = 0; k < (DWORD)count && hangs < 20; k++) {
        rep_k = (int)k;
        g2_cb_clear(0, 0, g2.w, g2.h, 0, 0, 1, 0xFFFF);     /* inaczej LESS odrzuca piksele od drugiego razu */
        tgl_list_flush();
        if (mode & 3072) {                      /* wzorzec: przy każdej kopii koniec listy i czekanie */
            DWORD a = 0, c;

            for (c = 0; c <= ncut; c++) {
                DWORD e = c < ncut ? cuts[c] : n;

                if ((mode & 3072) == 2048 && c < ncut && (c & 1))
                    continue;                   /* tylko przed kopią */
                if ((mode & 3072) == 3072 && c < ncut && !(c & 1))
                    continue;                   /* tylko po kopii */

                if (tgl_list_room_big(e - a + 8) != TGL_HW_OK || !tgl_list.ok)
                    break;
                CopyMemory(tgl_list.p, w + a, (e - a) * 4);
                tgl_list.p += e - a;
                a = e;
                tgl_list_flush();
                if (mode & 64)
                    for (i = 0; i < 0x4000; i++)
                        ((volatile DWORD *)g2.tm[1].mem)[i] = i;
                tgl_list_idle(1000);
            }
            continue;
        }
        if (tgl_list_room_big(n + 8) != TGL_HW_OK || !tgl_list.ok)
            break;
        CopyMemory(tgl_list.p, w, n * 4);
        tgl_list.p += n;
        tgl_list.fresh = 0;
        tgl_list.owner = NULL;
        tgl_list_flush();
        if (mode & 64)                          /* 512 KB do TMU 1, której lista nie czyta */
            for (i = 0; i < 0x20000; i++)
                ((volatile DWORD *)g2.tm[1].mem)[i] = i;
        if (mode & 384)
            g2_win_poke(!!(mode & 128));
    }
    tgl_list_idle(1000);
    t0 = tgl_tsc() - t0;
    tgl_log("replay: tryb %d, powtórzeń %lu, słów %lu, kopii %lu, zawieszeń %d, %lu ms, obraz %08lx, Z %08lx", mode, k, n,
            copies, hangs, (DWORD)(t0 / tgl_cyc_ms()), sum(&g2.cb[0]) ^ sum(&g2.cb[1]), sum(&g2.z));
    replaying = 0;
    hangs = 0;
    g2_cb_reset();
}
