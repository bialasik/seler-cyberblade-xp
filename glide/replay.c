/*
 * glide2x.dll, diagnostyka zawieszeń układu: odtwarzanie zapisanej listy i pomiar przejścia 2D -> 3D.
 *
 * Odtwarzanie listy z C:\TRIDTEST\GLPLAY.BIN (kopia GLHANG.BIN): replay=N razy przy pierwszej zamianie
 * buforów, w oknie o tych samych adresach powierzchni. rmode wyłącza części listy: 1 kopie tekstur,
 * 2 mieszanie, 4 klucz koloru, 8 palety, 16 test Z, 32 powtórzone kopie 1x1; 64: procesor pisze
 * w tym czasie do pamięci karty, 128: tworzy i zwalnia powierzchnię, 256: Lock i Unlock,
 * 512: bez drugiej kopii 1x1, 1024: lista cięta przy każdej kopii (2048 tylko
 * przed nią, 3072 tylko po niej), 4096: wątek gry rysuje przez GDI, więc przy zawieszeniu staje i pomóc może
 * tylko strażnik, 8192: jedno cięcie po ostatniej kopii, bity od 16: szerokość kopii 1x1.
 * rtris: maska zostawionych trójkątów; rscan=K: po kolei ostatnich rfrom, rfrom + K... do rto operacji 2D
 * z listy, najwyżej rmax zawieszeń na każdą liczbę; rgap: tyle pustych słów po ostatniej z nich;
 * rgaps=G: bez cięcia listy, tylko G pustych słów po każdej grupie kopii (porównanie z rmode 1024).
 * rfix=1: bez cięcia listy i przerw, za to przed pierwszym trójkątem po kopiach ten sam trójkąt poza ekranem.
 * rend=A, rstep=B, rends=C: kolejno lista ucięta do A, A + B... C słów, z sumą kontrolną bufora 2 po
 * jednym czystym przebiegu (wzór w buforze 0, tło w buforze 2).
 */
#include "cb.h"
#include "hang.h"

#define NOP 0xFF800000u
#define REG(r) TGL_REG(r)

static struct g2_dump hd;

static int ini(const char *key, int def)
{
    return (int)GetPrivateProfileIntA("glide", key, def, TGL_DIR "\\GLIDE.INI");
}

static DWORD sum(const struct g2_surf *s);

static int spin(const DWORD *w, DWORD n, DWORD at, int cut, int count, int max)
{
    int k, h0 = g2_hs.hangs;
    DWORD gap = (DWORD)ini("rgap", 0);
    int load = ini("rmode", 0) & 64;

    for (k = 0; k < count && g2_hs.hangs - h0 < max; k++) {
        DWORD a = 0, e;

        g2_hs.k = k;
        g2_cb_clear(0, 0, g2.w, g2.h, 0, 0, 1, 0xFFFF);
        tgl_list_flush();
        for (; a < n; a = e) {
            e = !a && at < n ? at : n;
            if (tgl_list_room_big(e - a + (e < n ? gap + n : 0) + 8) != TGL_HW_OK || !tgl_list.ok)
                return -1;
            CopyMemory(tgl_list.p, w + a, (e - a) * 4);
            tgl_list.p += e - a;
            if (e < n && !cut) {
                DWORD i;

                for (i = 0; i < gap; i++)
                    *tgl_list.p++ = NOP;
                continue;
            }
            tgl_list.fresh = 0;
            tgl_list.owner = NULL;
            tgl_list_flush();
            if (load) {
                DWORD i;

                for (i = 0; i < 0x20000; i++)
                    ((volatile DWORD *)g2.tm[1].mem)[i] = i;
            }
        }
    }
    tgl_list_idle(1000);
    return g2_hs.hangs - h0;
}

static DWORD sum(const struct g2_surf *s)
{
    DWORD a = 1, x, y;

    for (y = 0; y < (DWORD)g2.h; y++)
        for (x = 0; x < (DWORD)g2.w / 2; x++)
            a = (a << 5 | a >> 27) ^ ((const DWORD *)(s->mem + y * s->pitch))[x];
    return a;
}

/*
 * rsyn=N: K kopii W×H słów z bufora pośredniego do pamięci TMU (K < 0: wypełnienia bufora 2 i Z), przerwa
 * z pustych słów, trójkąt, który czyta skopiowane miejsce, i od razu po nim adres innej tekstury. Najwyżej N powtórzeń i rmax zawieszeń na każdą przerwę; w logu
 * przerwa:zawieszenia/powtórzenia i liczba złych pikseli. Przerwa -1: lista kończy się po kopiach.
 * rmode 1: bez kopii 1x1. rwhat: 1 zamiast tego trójkąt przepisujący cały bufor obrazu 0 do 2 (jak g2_cb_carry),
 * 2 czyszczenie Z w osobnej liście tuż przed, 4 cel kopii w środku TMU 1 (jak w zapisie z Opposing Force),
 * 8 procesor pisze w tym czasie do pamięci karty, 16 dwie kopie 1x1 tylko po ostatniej kopii, 32 przed kopiami
 * w tej samej liście trójkąt, który czyta jeszcze stare teksele (złe oznacza wtedy kopię przed jego końcem),
 * 64 przed właściwym trójkątem jeden mały z tym samym stanem, 128 trzy małe; rdum: 0 w rogu obrazu,
 * 1 na lewo i powyżej ekranu, 2 za prawą krawędzią, 3 o zerowym polu. Przy K < 0: 32 trójkąt do bufora 2 przed
 * jego wypełnieniem (złe: piksel trójkąta przetrwał), 256 wypełniany jest bufor, do którego rysuje trójkąt po nim.
 */
static DWORD *copy1(DWORD *p, DWORD dst, DWORD src, DWORD at, int y, int w, int h, int bare)
{
    DWORD cmd = 0xCC000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(2) | 1u;
    int i;

    *p++ = REG(0x2150); *p++ = dst;
    *p++ = REG(0x2154); *p++ = src;
    *p++ = REG(0x2138); *p++ = at + (DWORD)y;
    *p++ = REG(0x213C); *p++ = (DWORD)y;
    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
    *p++ = REG(0x2128); *p++ = 4u;
    *p++ = REG(0x2124); *p++ = cmd;
    for (i = bare ? 2 : 0; i < 2; i++) {
        *p++ = REG(0x2140); *p++ = 0x00010001u;
        *p++ = REG(0x2124); *p++ = cmd;
    }
    return p;
}

static void syn(int count, int mode)
{
    static const short shape[][3] = { { 1, 2, 1 }, { 2, 2, 1 }, { 4, 2, 1 }, { 12, 2, 1 }, { 12, 64, 1 }, { 4, 1024, 1 },
                                      { 12, 1024, 1 }, { 2, 1024, 16 }, { 1, 1024, 64 }, { 3, 1024, 64 },
                                      { -1, 640, 480 }, { -2, 640, 480 }, { -2, 64, 64 }, { -2, 8, 8 } };
    static const short gap[] = { 0, 8, 16, 32, 64, 128, 256, 1024, -1 };
    DWORD dst = TGL_SURF2D(g2.tm[0].off, 2048), src, seed = 1;
    int only = ini("rshape", -1), a, b, max = ini("rmax", 2), what = ini("rwhat", 0);
    DWORD at = what & 4 ? 0x009002DFu : 0;

    if (what & 4)
        dst = TGL_SURF2D(g2.tm[1].off, 2048);

    if (!g2.stage.dd && !g2_win_extra(&g2.stage, 1024, 256, "bufor pośredni"))
        return;
    src = TGL_SURF2D(g2.stage.off, 2048);
    for (a = 0; a < (int)(sizeof shape / sizeof shape[0]); a++) {
        int kn = shape[a][0], w = shape[a][1], h = shape[a][2], rows = kn > 0 ? kn * h : 64, vis = w < g2.w ? w : g2.w;
        char line[300], *q = line;

        if (only >= 0 && a != only)
            continue;
        *line = 0;
        for (b = 0; b < (int)(sizeof gap / sizeof gap[0]); b++) {
            int k, i, y, bad = 0, sick = 0, old = 0, h0 = g2_hs.hangs;
            unsigned long long t0 = tgl_tsc();

            for (k = 0; k < count && g2_hs.hangs - h0 < max; k++) {
                volatile WORD *d;

                g2_hs.k = k;
                seed = seed * 69069u + 1;
                for (y = 0; y < rows; y++)
                    for (i = 0; i < (w + 1) / 2; i++)
                        ((volatile DWORD *)(g2.stage.mem + y * 2048))[i] = (seed ^ (DWORD)(y * 7 + i)) * 0x9E3779B9u;
                __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
                if (what & 2) {
                    g2_cb_clear(0, 0, g2.w, g2.h, 0, 0, 1, 0xFFFF);
                    tgl_list_flush();
                }
                if (tgl_list_room_big((DWORD)(kn < 0 ? -kn : kn) * 24 + 1400) != TGL_HW_OK || !tgl_list.ok)
                    return;
                if (kn < 0 && what & 32)
                    g2_cb_stretch(&g2.cb[2], g2.w, g2.h, &g2.cb[0], g2.w, g2.h, 0);
                for (i = 0; i < -kn; i++) {     /* jak fill() w cb.c */
                    const struct g2_surf *f = i ? &g2.z : &g2.cb[what & 256 ? g2.back : 2];
                    DWORD *p = tgl_list.p, cmd = 0xF0000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(2) | 2u, j;

                    *p++ = REG(0x2150); *p++ = TGL_SURF2D(f->off, f->pitch);
                    *p++ = REG(0x2158); *p++ = seed & 0xFFFF;
                    *p++ = REG(0x215C); *p++ = 0xFFFFFFFFu;
                    *p++ = REG(0x2138); *p++ = 0;
                    *p++ = REG(0x2140); *p++ = (DWORD)w << 16 | (DWORD)h;
                    *p++ = REG(0x2128); *p++ = 0x4004u;
                    *p++ = REG(0x2124); *p++ = cmd;
                    for (j = mode & 1 ? 2 : 0; j < 2; j++) {
                        *p++ = REG(0x2140); *p++ = 0x00010001u;
                        *p++ = REG(0x2124); *p++ = cmd;
                    }
                    tgl_list.p = p;
                }
                if (kn < 0)                     /* źródło trójkąta zapisuje wtedy procesor */
                    for (y = 0; y < rows; y++)
                        for (i = 0; i < (vis + 1) / 2; i++)
                            ((volatile DWORD *)(g2.tm[0].mem + y * 2048))[i] = ((volatile DWORD *)(g2.stage.mem + y * 2048))[i];
                if (kn > 0 && what & 32) {
                    for (y = 0; y < rows; y++)
                        for (i = 0; i < (w + 1) / 2; i++)
                            ((volatile DWORD *)(g2.tm[0].mem + y * 2048))[i] = ~seed * (DWORD)(y * 1024 + i + 1);
                    g2_cb_stretch(&g2.cb[2], g2.w, rows < 2 ? 2 : rows, &g2.tm[0], g2.w, rows < 2 ? 2 : rows, 0);
                }
                for (i = 0; i < kn; i++)
                    tgl_list.p = copy1(tgl_list.p, dst, src, at, i * h, w, h, mode & 1 || (what & 16 && i < kn - 1));
                for (i = 0; i < gap[b]; i++)
                    *tgl_list.p++ = NOP;
                if (gap[b] < 0) {
                    tgl_list.fresh = 0;
                    tgl_list_flush();
                }
                if (what & 1)
                    g2_cb_stretch(&g2.cb[2], g2.w, g2.h, &g2.cb[0], g2.w, g2.h, 0);
                else
                    g2_cb_stretch(&g2.cb[g2.back], g2.w, rows < 2 ? 2 : rows, &g2.tm[0], g2.w, rows < 2 ? 2 : rows, 0);
                for (i = 0; i < (what & 128 ? 3 : what & 64 ? 1 : 0); i++) {
                    DWORD *t = tgl_list.p - 22;

                    static const float at[4][2] = { { -0.5f, -0.5f }, { -8.f, -8.f }, { 0, 0 }, { 4.f, 4.f } };
                    int dum = ini("rdum", 0) & 3, j;

                    CopyMemory(tgl_list.p, t, 88);
                    for (j = 0; j < 3; j++) {
                        ((float *)t)[1 + 7 * j] = (dum == 2 ? (float)g2.w + 8.f : at[dum][0]) + (j == 1 && dum < 3 ? 2.f : 0);
                        ((float *)t)[2 + 7 * j] = at[dum][1] + (j == 2 && dum < 3 ? 2.f : 0);
                    }
                    tgl_list.p += 22;
                }
                *tgl_list.p++ = REG(0x2D50);
                *tgl_list.p++ = g2.tm[1].off;
                tgl_list_flush();
                if (what & 8)
                    for (i = 0; i < 0x2000; i++)
                        ((volatile DWORD *)g2.tm[1].mem)[0x40000 + i] = seed;
                tgl_list_idle(1000);
                for (y = 0; y < h && kn < 0 && what & 32; y += h > 8 ? h / 8 - 1 : 1) {
                    d = (volatile WORD *)(g2.cb[2].mem + y * g2.cb[2].pitch);
                    for (i = 0; i < w; i += w > 8 ? w / 8 - 1 : 1)
                        old += d[i] != (WORD)seed;
                }
                for (y = 0; y < rows && kn > 0 && what & 32; y += rows - 1 ? rows - 1 : 1) {
                    d = (volatile WORD *)(g2.cb[2].mem + y * g2.cb[2].pitch);
                    for (i = 0; i < (vis & ~1); i += vis > 2 ? vis - 2 : 2)
                        old += *(volatile DWORD *)(d + i) != ~seed * (DWORD)(y * 1024 + i / 2 + 1);
                }
                for (y = 0; y < rows && !(what & 5); y += rows - 1 ? rows - 1 : 1) {
                    d = (volatile WORD *)(g2.cb[g2.back].mem + y * g2.cb[g2.back].pitch);
                    for (i = 0; i < vis; i += vis - 1 ? vis - 1 : 1)
                        bad += d[i] != ((volatile WORD *)(g2.stage.mem + y * 2048))[i];
                }
                sick += bad != 0;
                bad = 0;
            }
            q += wsprintfA(q, " %d:%d/%d", gap[b], g2_hs.hangs - h0, k);
            if (sick)
                q += wsprintfA(q, "(zle %d)", sick);
            if (old)
                q += wsprintfA(q, "(za wczesnie %d)", old);
            if (b == 0 || gap[b] < 0)
                q += wsprintfA(q, "[%lu us]", (DWORD)((tgl_tsc() - t0) * 1000 / tgl_cyc_ms() / (DWORD)(k ? k : 1)));
        }
        tgl_log("replay: %d kopii %dx%d:%s", kn, w, h, line);
    }
}

void g2_replay(int count, int mode)
{
    static DWORD w[DUMP_BYTES / 4];
    HANDLE f = CreateFileA(TGL_DIR "\\GLPLAY.BIN", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    static WORD cuts[2048], trig[2048], fix[512], fixn[512];
    DWORD nfix = 0, dirty2d = 0;
    DWORD ntri = 0, tmask = (DWORD)ini("rtris", -1), after = 0;
    DWORD n = 0, i, k, got, copies = 0, small = 0, wide = (DWORD)mode >> 16, ncut = 0, vw = 7;
    unsigned long long t0;

    if (ini("rsyn", 0)) {
        g2_hs.replaying = 1;
        g2_sync();
        syn(ini("rsyn", 0), mode);
        g2_hs.replaying = g2_hs.hangs = 0;
        g2_cb_reset();
    }
    if (f == INVALID_HANDLE_VALUE || ini("rsyn", 0))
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
            if (v != NOP)                       /* słów na wierzchołek: mgła i dwie pary współrzędnych (cb.c) */
                vw = 5 + (v >> 12 & 1) + 2 * ((v >> 10 & 3) == 3) + 2 * ((v >> 8 & 3) == 3);
            i++;
        } else if (v >> 16 == 0x7FB0) {
            if (mode & 8)
                for (k = 0; k < 17; k++)
                    w[i + k] = NOP;
            i += 17;
        } else if ((v & ~0x10u) == 0xFFE88081u) {
            if (ntri < 32 && !(tmask >> ntri & 1))
                for (k = 0; k < 1 + 3 * vw; k++)
                    w[i + k] = NOP;
            if (dirty2d && nfix < 512) {
                fix[nfix] = (WORD)i;
                fixn[nfix++] = (WORD)(1 + 3 * vw);
            }
            dirty2d = 0;
            ntri++;
            i += 1 + 3 * vw;
        } else {
            if (r == 0x2140) {
                small = w[i + 1] == 0x00010001u ? small + 1 : 0;
                if (small && wide)
                    w[i + 1] = wide << 16 | 1u;
                if (!small && ncut < 2047)      /* przed kopią (początek bloku rejestrów 2D) */
                    cuts[ncut++] = (WORD)i;
            }
            if (r == 0x2124) {
                if (copies < 2048)
                    trig[copies] = (WORD)i;
                copies++;
                after = i + 2;
                dirty2d = 1;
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
    g2_hs.replaying = 1;
    g2_hs.hangs = 0;
    g2_sync();
    for (i = 0; i < 0x20000; i++)               /* źródło kopii: miejsce bufora pośredniego z zapisu */
        ((volatile DWORD *)(g2.tm[0].mem + (hd.surf[6] - hd.surf[4])))[i] = i * 0x9E3779B9u;
    if (ini("rscan", 0) || mode & 8192) {
        static DWORD v[DUMP_BYTES / 4];
        DWORD end = (DWORD)ini("rend", 0), ends = (DWORD)ini("rends", (int)end), est = (DWORD)ini("rstep", 2);
        DWORD step = (DWORD)ini("rscan", 0), c = step ? (DWORD)ini("rfrom", 0) : copies, to = (DWORD)ini("rto", 2048);

        for (; end && end <= ends && end <= n; end += est) {
            DWORD ms, x, y;

            t0 = tgl_tsc();
            i = (DWORD)spin(w, end, after, mode & 8192, count, ini("rmax", 2));
            ms = (DWORD)((tgl_tsc() - t0) / tgl_cyc_ms());
            for (y = 0; y < (DWORD)g2.h; y++)
                for (x = 0; x < (DWORD)g2.w; x += 2) {
                    *(volatile DWORD *)(g2.cb[0].mem + y * g2.cb[0].pitch + 2 * x) = (y * 641 + x) * 0x9E3779B9u;
                    *(volatile DWORD *)(g2.cb[2].mem + y * g2.cb[2].pitch + 2 * x) = 0x12345678u;
                }
            spin(w, end, after, mode & 8192, 1, 1);
            tgl_log("replay: lista do słowa %lu: zawieszeń %d po powtórzeniu %d, %lu ms, obraz %08lx, źródło %08lx", end,
                    (int)i, g2_hs.k, ms, sum(&g2.cb[2]), sum(&g2.cb[0]));
        }
        if (ini("rfix", 0)) {
            DWORD a = 0, m = 0;

            for (i = 0; i <= nfix; i++) {
                DWORD e = i < nfix ? fix[i] : n;

                CopyMemory(v + m, w + a, (e - a) * 4);
                m += e - a;
                a = e;
                if (i == nfix)
                    break;
                CopyMemory(v + m, w + e, fixn[i] * 4u);
                for (k = 0; k < 3; k++) {
                    ((float *)v)[m + 1 + k * (fixn[i] / 3u)] = (float)g2.w + (k == 1 ? 10.f : 8.f);
                    ((float *)v)[m + 2 + k * (fixn[i] / 3u)] = k == 2 ? 2.f : 0.f;
                }
                m += fixn[i];
            }
            t0 = tgl_tsc();
            i = (DWORD)spin(v, m, m, 0, count, ini("rmax", 2));
            tgl_log("replay: %lu trójkątów poza ekranem (%lu słów): zawieszeń %d po powtórzeniu %d, %lu ms, obraz %08lx %08lx, "
                    "Z %08lx", nfix, m, (int)i, g2_hs.k, (DWORD)((tgl_tsc() - t0) / tgl_cyc_ms()),
                    sum(&g2.cb[0]) ^ sum(&g2.cb[1]), sum(&g2.cb[2]), sum(&g2.z));
            g2_hs.replaying = g2_hs.hangs = 0;
            g2_cb_reset();
            return;
        }
        if (ini("rgaps", -1) >= 0) {            /* przerwa po każdej grupie kopii, bez cięcia listy */
            DWORD g = (DWORD)ini("rgaps", 0), a = 0, m = 0, groups = 0, max = (DWORD)ini("rmax", 2);

            for (i = 0; i <= ncut; i++) {
                DWORD e = i < ncut ? cuts[i] : n;

                if (i < ncut && (!(i & 1) || (i + 1 < ncut && cuts[i + 1] <= e + 10)))
                    continue;                   /* początek kopii albo zaraz za nią następna */
                if (m + e - a + g > DUMP_BYTES / 4)
                    break;
                CopyMemory(v + m, w + a, (e - a) * 4);
                m += e - a;
                a = e;
                for (k = 0; i < ncut && k < g; k++)
                    v[m++] = NOP;
                groups += i < ncut;
            }
            t0 = tgl_tsc();
            i = (DWORD)spin(v, m, m, 0, count, (int)max);
            tgl_log("replay: przerwa %lu słów po %lu grupach kopii (%lu słów): zawieszeń %d po powtórzeniu %d, %lu ms, "
                    "obraz %08lx %08lx, Z %08lx", g, groups, m, (int)i, g2_hs.k, (DWORD)((tgl_tsc() - t0) / tgl_cyc_ms()),
                    sum(&g2.cb[0]) ^ sum(&g2.cb[1]), sum(&g2.cb[2]), sum(&g2.z));
            g2_hs.replaying = g2_hs.hangs = 0;
            g2_cb_reset();
            return;
        }
        for (; !ini("rend", 0) && c <= copies && c <= to; c += step ? step : 4096) {
            CopyMemory(v, w, n * 4);
            for (i = 0; i + c < copies; i++)
                v[trig[i]] = v[trig[i] + 1] = NOP;
            t0 = tgl_tsc();
            i = (DWORD)spin(v, n, after, mode & 8192, count, ini("rmax", 2));
            tgl_log("replay: %lu ostatnich operacji 2D: zawieszeń %d po powtórzeniu %d, %lu ms", c, (int)i, g2_hs.k,
                    (DWORD)((tgl_tsc() - t0) / tgl_cyc_ms()));
        }
        g2_hs.replaying = 0;
        g2_hs.hangs = 0;
        g2_cb_reset();
        return;
    }
    t0 = tgl_tsc();
    for (k = 0; k < (DWORD)count && g2_hs.hangs < 20; k++) {
        g2_hs.k = (int)k;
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
        if (mode & 4096) {
            HDC dc = GetDC(NULL);

            PatBlt(dc, 0, 0, 16, 16, BLACKNESS);
            ReleaseDC(NULL, dc);
        }
    }
    tgl_list_idle(1000);
    t0 = tgl_tsc() - t0;
    tgl_log("replay: tryb %d, powtórzeń %lu, słów %lu, kopii %lu, zawieszeń %d, %lu ms, obraz %08lx, Z %08lx", mode, k, n,
            copies, g2_hs.hangs, (DWORD)(t0 / tgl_cyc_ms()), sum(&g2.cb[0]) ^ sum(&g2.cb[1]), sum(&g2.z));
    g2_hs.replaying = 0;
    g2_hs.hangs = 0;
    g2_cb_reset();
}
