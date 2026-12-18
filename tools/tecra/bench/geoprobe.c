/* GEOPROBE plik tryb. Opis prób i ograniczeń w docs/12-tnl.md.
 * c kontrola, i format, t geometria i czas, m macierz XP4.
 * a/d/n/g eksperymentalne 7FDx (ryzyko zastoju), f/w wymagają poprawnego a.
 * Wyłącznie Tecra 8200, Win98 6046, pulpit 565.
 * Oddzielny cel w VRAM. Lista i trzy wierzchołki w pożyczonym AGP. */
#include "geotarget.h"

static struct result {
    const char *name;
    DWORD count, diff, bad, scaled, fmt, ns, center, slot[3][5];
} rows[20];
static WORD reference[PROBE_SIDE][PROBE_SIDE];
static unsigned used;
static int ok, sync_error, neutral, clip, normal;
static unsigned batch = 1, scale = 1, full;
static unsigned stride = 5, copies = 1, reverse = 1;

/* Mapa od najmłodszego półbajtu, indeksy DWORD w rekordzie. */
static void draw(const char *name, DWORD fmt, DWORD map, unsigned n, float w)
{
    static const DWORD fields[] = {0, 4, 8, 28, 32};
    DWORD *p, *v = g_buf + VB/4;
    DWORD addr = g_agp + VB;
    struct result *r;
    unsigned i, j, x, y;
    unsigned long long dt;
    if (g_stuck || sync_error)
        return;
    if (used >= sizeof rows / sizeof *rows) {
        sync_error = 1;
        return;
    }
    r = &rows[used++];
    r->name = name;
    /* Wyprowadź parser z częściowo przyjętego rekordu przed stanem 3D. */
    for (i = 0; i < 32; i++)
        g_buf[i] = FMT;
    if (!run_list(32) || (R(0x2818) & 0x3ffff) != (FMT & 0x3ffff)) {
        sync_error = 1;
        return;
    }
    for (y = 0; y < PROBE_SIDE; y++)
        for (x = 0; x < PROBE_SIDE; x++)
            line(y)[x] = 0x1234;
    p = setup(g_buf);
    for (i = 0; i < 3 * stride; i++)
        v[i] = 0;
    for (i = 0; i < 3; i++) {
        v[stride*i] = bits(scale * (i == 1 ? 48 : 8));
        v[stride*i+1] = bits(i == 2 ? 48 : 8);
        v[stride*i+2] = bits(0.25f);
        v[stride*i+3] = bits(w);
        v[stride*i+4] = GREEN;
        if (full) {
            v[stride*i+5] = 0;
            v[stride*i+6] = v[stride*i+7] = bits(0.5f);
        }
        if (clip && i == 1) {
            if (clip == 1) v[stride*i+3] = bits(-1);
            if (clip == 2) v[stride*i+2] = bits(-1);
            if (clip == 3) v[stride*i+2] = bits(2);
            if (clip == 4) v[stride*i+3] = bits(2);
        }
    }
    if (map) {
        if (neutral)
            *p++ = NOP;
        *p++ = 0x7fd00001 | (stride << 11) | 0x400 | (n << 1);
        *p++ = 0x7fd10000 | (addr & 65535);
        *p++ = 0x7fd20000 | (addr >> 16);
        *p++ = 0x7fd30000 | (map & 65535);
        *p++ = 0x7fd40000 | (map >> 16);
        *p++ = 0x7fd50000;
        *p++ = reverse ? fmt : TRI;
        *p++ = reverse ? TRI : fmt;
        for (i = 0; i < copies; i++) {
            *p++ = 0;
            *p++ = 1;
            *p++ = 2;
        }
        *p++ = 0x7fd04210;
    } else {
        *p++ = fmt;
        for (unsigned k = 0; k < batch; k++) {
            *p++ = TRI;
            for (i = 0; i < 3; i++) {
                if (normal) {
                    for (j = 0; j < 3; j++)
                        *p++ = v[stride*i+j];
                    /* XYZ + 3 floaty w miejscach RHW, diffuse, specular. */
                    *p++ = bits(1);
                    *p++ = bits(0);
                    *p++ = bits(normal == 1 ? 1 : -1);
                } else {
                    for (j = 0; j < 5; j++)
                        if (fmt & (0x20000u >> j))
                            *p++ = v[stride*i+j];
                }
            }
        }
    }
    while ((p-g_buf) & 3)
        *p++ = fmt;
    dt = run_list(p-g_buf);
    if (!dt)
        return;
    r->ns = (DWORD)(dt * 1000 / g_cyc_us);
    r->fmt = R(0x2818);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 5; j++)
            r->slot[i][j] = R(0x2a00 + i*64 + fields[j]);
    for (y = 0; y < PROBE_SIDE; y++)
        for (x = 0; x < PROBE_SIDE; x++) {
            WORD c = line(y)[x];
            WORD expected = x >= 8 && y >= 8 && x+y < 56 ? 0x7e0 : 0x1234;
            if (used == 1)
                reference[y][x] = c;
            WORD doubled = x >= 16 && y >= 8 && x+2*y < 112 ? 0x7e0 : 0x1234;
            if (x == 20 && y == 20)
                r->center = c;
            r->scaled += c != doubled;
            r->count += c != 0x1234;
            r->diff += c != reference[y][x];
            r->bad += c != expected;
        }
}

/* XP4, jak w TLPROBE. Oceniany jest obraz po rasteryzacji. */
static void constants(const char *name, unsigned first, DWORD sx, DWORD fmt)
{
    if (g_stuck || sync_error)
        return;
    W(0x2810, 0x09004410 + first * 4);
    for (unsigned i = 0; i < first*4; i++)
        W(0x2810, 0x40000000);
    for (unsigned i = 0; i < 16; i++)
        W(0x2810, i == 0 ? sx : i % 5 == 0 ? 0 : 0x40000000);
    if (!wait_done())
        draw(name, fmt, 0, 5, 1);
}

static int fetch_mode(char mode)
{
    return mode == 'a' || mode == 'd' || mode == 'n' || mode == 'f' || mode == 'w';
}

static void execute(const char *tests)
{
    if (wait_done())
        return;
    DWORD old = R(0x2818);
    mark(*tests);
    draw("inline", FMT, 0, 5, 1);
    ok = !g_stuck && rows[0].count == 820 && !rows[0].bad;
    if (ok && *tests == 'm') {
        scale = 2;
        draw("CPU x2", FMT, 0, 5, 1);
        scale = 1;
        if (rows[1].scaled || !rows[1].diff)
            ok = 0;
        if (ok) {
            for (unsigned first = 0; first <= 8; first += 8) {
                constants(first ? "identity c0" : "identity", first, 0, FMT);
                constants("x2", first, 0x800000, FMT);
                constants("x2 no22", first, 0x800000, FMT ^ 0x400000);
                constants("x2 noRHW", first, 0x800000, FMT ^ 0x4000);
                constants("restore", first, 0, FMT);
            }
            ok = !rows[used-1].diff;
        }
    }
    if (ok && *tests == 'g') {
        stride = 8;
        full = 1;
        reverse = 0;
        draw("XYZRHW DS UV", 0xffc3fc20, 0x76543210, 8, 1);
        ok = rows[1].ns && !rows[1].diff;
        full = 0;
        stride = 5;
        draw("restore", FMT, 0, 5, 1);
    }
    if (ok && *tests == 'i') {
        draw("w=2", FMT, 0, 5, 2);
        draw("w=0.5", FMT, 0, 5, 0.5f);
        draw("xyz color", FMT ^ 0x4000, 0, 4, 1);
        draw("xyz", FMT ^ 0x6000, 0, 3, 1);
        draw("baseline", FMT, 0, 5, 1);
        draw("no22", FMT ^ 0x400000, 0, 5, 1);
        draw("no22 w2", FMT ^ 0x400000, 0, 5, 2);
        draw("baseline", FMT, 0, 5, 1);
        draw("no16", FMT ^ 0x10000, 0, 4, 1);
        draw("no17", FMT ^ 0x20000, 0, 4, 1);
        draw("restore", FMT, 0, 5, 1);
        ok = !sync_error && !rows[used-1].diff;
    }
    if (ok && *tests == 't') {
        clip = 1;
        draw("one rhw -1", FMT, 0, 5, 1);
        clip = 2;
        draw("one z -1", FMT, 0, 5, 1);
        clip = 3;
        draw("one z 2", FMT, 0, 5, 1);
        clip = 4;
        draw("one rhw 2", FMT, 0, 5, 1);
        clip = 0;
        normal = 1;
        draw("xyz 1 0 1", FMT | 0x1000, 0, 6, 1);
        normal = 2;
        draw("xyz 1 0 -1", FMT | 0x1000, 0, 6, 1);
        normal = 0;
        batch = 64;
        for (int k = 0; k < 3; k++) {
            draw("64 normal", FMT, 0, 5, 1);
            draw("64 no22", FMT ^ 0x400000, 0, 5, 1);
            draw("64 noRHW", FMT ^ 0x4000, 0, 4, 1);
        }
        batch = 1;
        draw("restore", FMT, 0, 5, 1);
        ok = !sync_error && !rows[used-1].diff;
    }
    if (*tests == 'n') {
        neutral = 1;
        reverse = 0;
    }
    if (ok && fetch_mode(*tests)) {
        draw("fetch", FMT, 0x43210, 5, 1);
        ok = !g_stuck && !sync_error && rows[1].ns && !rows[1].diff;
    }
    if (*tests == 'd' && used >= 2 && !g_stuck) {
        copies = 2;
        draw("twice", FMT, 0x43210, 5, 1);
        stride = 8;
        draw("32 bytes", FMT, 0x43210, 5, 1);
        reverse = 0;
        draw("command first", FMT, 0x43210, 5, 1);
        stride = 5;
        draw("20 bytes", FMT, 0x43210, 5, 1);
        draw("inline end", FMT, 0, 5, 1);
    }
    if (ok && *tests == 'f') {
        draw("no22", FMT ^ 0x400000, 0x43210, 5, 1);
        draw("no16", FMT ^ 0x10000, 0x4320, 4, 1);
        draw("no17", FMT ^ 0x20000, 0x4321, 4, 1);
        draw("restore", FMT, 0x43210, 5, 1);
    }
    if (ok && *tests == 'w') {
        draw("w=2", FMT, 0x43210, 5, 2);
        draw("w=0.5", FMT, 0x43210, 5, 0.5f);
        draw("xyz color", FMT ^ 0x4000, 0x4210, 4, 1);
        draw("xyz", FMT ^ 0x6000, 0x210, 3, 1);
        draw("restore", FMT, 0x43210, 5, 1);
    }
    if (ok && used > 1 && rows[used-1].diff)
        ok = 0;
    if (!g_stuck) {
        for (unsigned i = 0; i < 32; i++)
            g_buf[i] = FMT;
        if (!run_list(32))
            return;
        W(0x2818, old);
        wait_done();
    }
}

static void report(void)
{
    out("target=%08lx pitch=%ld AGP=%08lx\r\n", target_off, target.lPitch, g_agp+VB);
    for (unsigned i = 0; i < used; i++) {
        struct result *r = &rows[i];
        out("%s pixels=%lu diff=%lu cpu=%lu fmt=%08lx ns=%lu x2diff=%lu center=%04lx\r\n",
            r->name, r->count, r->diff, r->bad, r->fmt, r->ns, r->scaled, r->center);
        for (unsigned j = 0; j < 3; j++) {
            DWORD *s = r->slot[j];
            out(" %08lx %08lx %08lx %08lx %08lx\r\n",s[0],s[1],s[2],s[3],s[4]);
        }
    }
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args), *mode = next_arg(&args);
    int code;
    if (!path || !mode || !*mode || mode[1] ||
        (!fetch_mode(*mode) && *mode != 'c' && *mode != 'g' && *mode != 'm'
         && *mode != 't' && *mode != 'i'))
        ExitProcess(254);
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("GEOPROBE %s\r\n", mode);
    code = run(mode);
    if (!code && sync_error)
        code = 12;
    if (!code && !ok)
        code = 11;
    out("code=%d\r\n", code);
    bench_close();
    ExitProcess(code);
}
