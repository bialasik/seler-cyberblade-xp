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
 * rchk=N: N powtórzeń na czystym obrazie, po każdym porównanie bufora, do którego rysuje lista, i Z z wzorcem (pierwszy
 * wynik, który wyszedł dwa razy z rzędu); w logu położenie różnic.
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

/* Ta sama lista ma dać za każdym razem ten sam obraz. */
static void check(const DWORD *w, DWORD n, int count)
{
    DWORD (*cur)[640 * 480 / 2] = VirtualAlloc(NULL, 4 * 640 * 480 * 2, MEM_COMMIT, PAGE_READWRITE), (*ref)[640 * 480 / 2] = cur + 2;
    const struct g2_surf *s[2] = { NULL, &g2.z };
    DWORD i, x, y;
    int k, b, have = 0, bad = 0, lines = 0;

    for (i = 0; i + 1 < n && !s[0]; i++)
        for (b = 0; b < 3 && w[i] == REG(0x2C50); b++)
            if (w[i + 1] == g2.cb[b].off)
                s[0] = &g2.cb[b];
    if (!cur || !s[0] || g2.w != 640 || g2.h != 480)
        return;
    for (k = 0; k < count && g2_hs.hangs < 20; k++) {
        DWORD diff[2] = { 0, 0 }, at[2] = { 0, 0 }, box[4] = { 9999, 9999, 0, 0 };

        g2_hs.k = k;
        g2_cb_clear(0, 0, g2.w, g2.h, 0, 0, 1, 0xFFFF);
        tgl_list_flush();
        tgl_list_idle(1000);
        for (y = 0; y < 480; y++)
            for (x = 0; x < 320; x++)
                ((volatile DWORD *)(s[0]->mem + y * s[0]->pitch))[x] = 0x12345678u;
        if (tgl_list_room_big(n + 8) != TGL_HW_OK || !tgl_list.ok)
            return;
        CopyMemory(tgl_list.p, w, n * 4);
        tgl_list.p += n;
        tgl_list.fresh = 0;
        tgl_list.owner = NULL;
        tgl_list_flush();
        tgl_list_idle(1000);
        for (b = 0; b < 2; b++)
            for (y = 0; y < 480; y++)
                CopyMemory(cur[b] + y * 320, s[b]->mem + y * s[b]->pitch, 1280);
        for (b = 0; b < 2; b++)
            for (i = 0; i < 640 * 480 / 2; i++)
                if (cur[b][i] != ref[b][i]) {
                    if (!diff[b]++)
                        at[b] = i;
                    x = i % 320 * 2, y = i / 320;
                    box[0] = x < box[0] ? x : box[0], box[1] = y < box[1] ? y : box[1];
                    box[2] = x > box[2] ? x : box[2], box[3] = y > box[3] ? y : box[3];
                }
        if (!diff[0] && !diff[1]) {
            have = 1;
            continue;
        }
        if (!have) {
            CopyMemory(ref, cur, 2 * sizeof *cur);
            continue;
        }
        bad++;
        if (lines++ < 24)
            tgl_log("replay: powtórzenie %d: różnic obrazu %lu (od %lu,%lu: %08lx zamiast %08lx), Z %lu (od %lu,%lu), pole %lu,%lu-%lu,%lu",
                    k, diff[0], at[0] % 320 * 2, at[0] / 320, cur[0][at[0]], ref[0][at[0]], diff[1], at[1] % 320 * 2,
                    at[1] / 320, box[0], box[1], box[2], box[3]);
    }
    tgl_log("replay: innych obrazów %d na %d, zawieszeń %d", bad, k, g2_hs.hangs);
    VirtualFree(cur, 0, MEM_RELEASE);
}

/*
 * rrace=SEKUND: trójkąty i zmiany stanu z zapisu (od słowa ra do rb, ze stanem sprzed ra) w ich kolejności, każda
 * lista inna. Po rpct procentach trójkątów (domyślnie 60) dopisana grupa kopii do pamięci TMU; na rtex procent grup
 * (domyślnie 50) kopia trafia w teksturę wybraną teraz w układzie. Warianty z maski rsep idą na zmianę po 20 list,
 * w logu listy, grupy i zawieszenia każdego z nich. Przed pierwszą kopią po trójkącie: 0 nic, 1..5 puste słowa (8, 16,
 * 32, 64, 128), 6 trójkąt poza ekranem, 7 dwa takie, 8 trójkąt poza ekranem i 32 puste słowa, 9 koniec listy, 10 kopia
 * 1x1, 11 sama ta kopia 1x1 i 32 puste słowa; 13 same kopie bez trójkątów, 14 same trójkąty, 15 same wypełnienia.
 * rcpu: procesor w tym czasie 1 pisze do bufora pośredniego i odczytuje 0x2370, 2 tylko odczytuje rejestr, 3 tylko
 * pisze (rkb KB na listę), 4 pisze do pamięci AGP (dalsza część bufora list). rclr=0: bez czyszczenia przed listą.
 * rretry: na czas próby PCI retry karty 1 włączone, 2 wyłączone (CR55 bity 6-7, CR62 bit 6, docs/33).
 */
static DWORD *off_tri(DWORD *p, DWORD cmd, DWORD vw)
{
    DWORD i, k;

    *p++ = cmd;
    for (i = 0; i < 3; i++) {
        *(float *)p++ = (float)g2.w + (i == 1 ? 10.f : 8.f);
        *(float *)p++ = i == 2 ? 2.f : 0.f;
        *p++ = 0;
        *(float *)p++ = 1.f;
        for (k = 4; k < vw; k++)
            *p++ = 0;
    }
    return p;
}

static DWORD *nops(DWORD *p, DWORD n)
{
    while (n--)
        *p++ = NOP;
    return p;
}

static void race(const DWORD *w, DWORD n, int sec)
{
    static DWORD v[DUMP_BYTES / 4], cut[1024];
    static DWORD grp[16], lists[16], hung[16];
    DWORD mask = (DWORD)ini("rsep", 1), pct = (DWORD)ini("rpct", 60), rnd = (DWORD)ini("rseed", 1), var, q, ms0 = GetTickCount();
    DWORD cmd2d = 0xCC000000u | tgl_hw_cmd2d_extra() | TGL_FMT2D(2) | 1u, dst = TGL_SURF2D(g2.tm[0].off, 2048);
    DWORD src = TGL_SURF2D(hd.surf[6], 2048), tex = (DWORD)ini("rtex", 50), tb[2] = { 0, 0 };
    DWORD kb = (DWORD)ini("rkb", 512), ra = (DWORD)ini("ra", 0), rb = (DWORD)ini("rb", (int)n), sink = 0;
    int k, cpu = ini("rcpu", 0), clr = ini("rclr", 1);
    BYTE *cpu_to = cpu == 4 ? (BYTE *)tgl_list.base + 0x100000 : g2.tm[0].mem + (hd.surf[6] - hd.surf[4]) + 0x40000;

    ZeroMemory(grp, sizeof grp), ZeroMemory(lists, sizeof lists), ZeroMemory(hung, sizeof hung);
    while (GetTickCount() - ms0 < (DWORD)sec * 1000 && g2_hs.hangs < ini("rmaxh", 60))
        for (var = 0; var < 16; var++)
            for (k = 0; (mask >> var & 1) && k < 20; k++) {
                DWORD i = 0, m = 0, vw = 7, after = 0, tri0 = 0, ncut = 0, a = 0, groups = 0;
                int h0 = g2_hs.hangs;

                while (i < n && i < rb && m + 400 < DUMP_BYTES / 4) {
                    DWORD x = w[i], r = 0x2000 + (x >> 4 & 0xFFF) * 4, len = 2, tri = 0, d2 = 0, j, y;

                    if (x == NOP) {
                        i++;
                        continue;
                    }
                    if (x >> 20 == 0xFFC) {
                        vw = 5 + (x >> 12 & 1) + 2 * ((x >> 10 & 3) == 3) + 2 * ((x >> 8 & 3) == 3);
                        len = 1;
                    } else if (x >> 16 == 0x7FB0) {
                        len = 17;
                    } else if ((x & ~0x10u) == 0xFFE88081u) {
                        len = 1 + 3 * vw;
                        tri = x;
                    } else if (r >= 0x2120 && r < 0x2160) {
                        d2 = 1;
                    } else if (r == 0x2D50 || r == 0x2D54) {
                        tb[(r - 0x2D50) / 4] = w[i + 1];
                    }
                    rnd = rnd * 69069u + 1;
                    q = tri && i >= ra && var != 14 && (rnd >> 16) % 100 < pct ? 2 + (rnd >> 28 & 1) : 0;
                    if ((tri && (i < ra || var == 13 || var == 15)) || (d2 && (i < ra || var >= 13)))
                        ;
                    else {
                        if (tri && after) {
                            m = (DWORD)(off_tri(v + m, x, vw) - v);
                            after = 0;
                        }
                        if (d2 && tri0) {
                            groups++;
                            goto sep;
                        }
back:
                        if (tri)
                            tri0 = tri;
                        CopyMemory(v + m, w + i, len * 4);
                        m += len;
                        after |= d2;
                    }
                    i += len;
                    if (!q)
                        continue;
                    groups++;
sep:
                    if (var >= 1 && var <= 5)
                        m = (DWORD)(nops(v + m, 4u << var) - v);
                    else if (var >= 6 && var <= 8 && tri0) {
                        m = (DWORD)(off_tri(v + m, tri0, vw) - v);
                        if (var == 7)
                            m = (DWORD)(off_tri(v + m, tri0, vw) - v);
                        if (var == 8)
                            m = (DWORD)(nops(v + m, 32) - v);
                    } else if (var == 9 && ncut < 1024) {
                        cut[ncut++] = m;
                    } else if (var == 10 || var == 11) {
                        v[m++] = REG(0x2150), v[m++] = dst;
                        v[m++] = REG(0x2154), v[m++] = src;
                        v[m++] = REG(0x2138), v[m++] = 1023;
                        v[m++] = REG(0x213C), v[m++] = 0;
                        v[m++] = REG(0x2140), v[m++] = 0x00010001u;
                        v[m++] = REG(0x2128), v[m++] = 4u;
                        v[m++] = REG(0x2124), v[m++] = cmd2d;
                        if (var == 11)
                            m = (DWORD)(nops(v + m, 32) - v);
                    }
                    tri0 = 0;
                    if (d2)
                        goto back;
                    rnd = rnd * 69069u + 1;
                    x = tb[rnd >> 27 & 1];
                    if ((rnd >> 8) % 100 >= tex || x < g2.tm[0].off || x >= g2.tm[1].off + 0x1F0000u)
                        x = g2.tm[0].off + ((rnd >> 3) & 0xFFFF8u);
                    r = x >= g2.tm[1].off;
                    dst = TGL_SURF2D(g2.tm[r].off, 2048);
                    x = (x - g2.tm[r].off) / 2;         /* słowo w pamięci TMU: jak w staged() najpierw koniec wiersza */
                    for (j = 0; j < q; j++) {
                        DWORD cw;

                        y = x / 1024 + j;
                        rnd = rnd * 69069u + 1;
                        cw = j ? 8 + (rnd >> 16 & 511) : 1024 - x % 1024;
                        v[m++] = REG(0x2150), v[m++] = dst;
                        v[m++] = REG(0x2154), v[m++] = src;
                        v[m++] = REG(0x2138), v[m++] = (j ? 0 : (1024 - cw) << 16) | y;
                        v[m++] = REG(0x213C), v[m++] = (j ? 0 : (1024 - cw) << 16) | (y & 0x7F);
                        v[m++] = REG(0x2140), v[m++] = cw << 16 | 1;
                        if (var == 15) {
                            v[m++] = REG(0x2158), v[m++] = rnd;
                            v[m++] = REG(0x215C), v[m++] = 0xFFFFFFFFu;
                        }
                        v[m++] = REG(0x2128), v[m++] = var == 15 ? 0x4004u : 4u;
                        v[m++] = REG(0x2124), v[m++] = var == 15 ? (cmd2d & 0x00FFFF00u) | 0xF0000002u : cmd2d;
                    }
                    after = var < 13;
                }
                g2_hs.k = k;
                if (clr) {
                    g2_cb_clear(0, 0, g2.w, g2.h, 0, 0, 1, 0xFFFF);
                    tgl_list_flush();
                }
                for (i = 0; i <= ncut; i++) {
                    DWORD e = i < ncut ? cut[i] : m;

                    if (tgl_list_room_big(e - a + 8) != TGL_HW_OK || !tgl_list.ok)
                        return;
                    CopyMemory(tgl_list.p, v + a, (e - a) * 4);
                    tgl_list.p += e - a;
                    a = e;
                    tgl_list.fresh = 0;
                    tgl_list.owner = NULL;
                    tgl_list_flush();
                }
                for (i = 0; cpu && i < (cpu >= 3 ? kb : 40000) && (cpu >= 3 || (tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY)); i++) {
                    DWORD j;

                    if (cpu == 2)
                        continue;
                    rnd = rnd * 69069u + 1;
                    for (j = 0; j < 256; j++)
                        ((volatile DWORD *)(cpu_to + (rnd >> 14 & 0x1FC00u)))[j] = rnd;
                }
                __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
                sink += *(volatile DWORD *)(g2.tm[0].mem + (hd.surf[6] - hd.surf[4]) + 0x40000);    /* zapisy dotarły */
                tgl_list_idle(1000);
                grp[var] += groups;
                lists[var]++;
                hung[var] += (DWORD)(g2_hs.hangs - h0);
            }
    for (var = 0; var < 16; var++)
        if (lists[var])
            tgl_log("replay: wariant %lu: list %lu, grup kopii %lu, zawieszeń %lu", var, lists[var], grp[var], hung[var]);
    if (sink == 1)
        tgl_log("replay: %lu", sink);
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
    if (ini("rchk", 0) || ini("rrace", 0)) {
        int rt = ini("rretry", 0), c55 = g2_crtc(0x55, 0, 0), c62 = g2_crtc(0x62, 0, 0);

        if (rt) {
            g2_crtc(0x55, 0xC0, rt == 1 ? 0x80 : 0);
            g2_crtc(0x62, 0x40, rt == 1 ? 0x40 : 0);
        }
        tgl_log("replay: CR55 %02x, CR62 %02x (było %02x, %02x)", g2_crtc(0x55, 0, 0), g2_crtc(0x62, 0, 0), c55, c62);
        if (ini("rrace", 0))
            race(w, n, ini("rrace", 0));
        else
            check(w, n, ini("rchk", 0));
        g2_crtc(0x55, 0xFF, c55);
        g2_crtc(0x62, 0xFF, c62);
        g2_hs.replaying = g2_hs.hangs = 0;
        g2_cb_reset();
        return;
    }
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
