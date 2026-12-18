/* TLPROBE plik c|x|p|v|m. v granica wierzchołka, m macierz przez port. Tylko Tecra 8200, 9910, HAL 6046.
 * c kalibracja, x lista XP4, p port XP4. Ryzyko zawieszenia GPU.
 * Znaczniki są słowami formatu 9910 bez polecenia rysowania. */
#include "agplist.h"

#define A 0xFFC3E020u
#define B 0xFFC3EC20u
#define C 0xFFC3F020u
#define PORT 0x2810
#define FORMAT 0x2818

static struct sample {
    const char *name;
    DWORD fmt, cmd, port, engine, vertex[12];
} logbuf[24];
static unsigned used;
static int calibrated;

static DWORD sample(const char *name)
{
    struct sample *s = &logbuf[used++];
    s->name = name;
    s->fmt = R(FORMAT);
    s->cmd = R(0x281C);
    s->port = R(PORT);
    s->engine = R(R_ENGINE);
    for (unsigned i = 0; i < 12; i++)
        s->vertex[i] = R(0x2A00 + i * 4);
    return s->fmt;
}

/* Dokładnie 4+n słów, bez dopełnienia mogącego zmienić format. */
static DWORD packet(const char *name, DWORD first, DWORD header, DWORD data, DWORD n)
{
    DWORD i;
    if (g_stuck)
        return ~0u;
    g_buf[0] = g_buf[1] = g_buf[2] = first;
    g_buf[3] = header;
    for (i = 0; i < n; i++)
        g_buf[4+i] = data;
    run_list(4+n);
    return sample(name);
}

/* Po czterech danych dwa znaczniki. W formacie B trafią na miejsce UV. */
static void vertex(const char *name, DWORD fmt, DWORD x, DWORD marker)
{
    if (g_stuck)
        return;
    g_buf[0] = fmt;
    g_buf[1] = x;
    g_buf[2] = 0x3FC00000; /* y = 1,5 */
    g_buf[3] = 0x3E800000; /* z = 0,25 */
    g_buf[4] = 0x3F800000; /* rhw = 1 */
    g_buf[5] = 0xFF123456;
    g_buf[6] = g_buf[7] = marker;
    /* Odczyt 2A00 może jeszcze pokazywać poprzedni wierzchołek. */
    if (run_list(8) && run_list(8))
        sample(name);
}

/* Kodowanie stałych XP4, zera i jedynki mają przesunięty wykładnik. */
static void matrix(const char *name, DWORD scale, unsigned first)
{
    if (g_stuck)
        return;
    W(PORT, 0x09004410 + first * 4);
    for (unsigned i = 0; i < first * 4; i++)
        W(PORT, 0x40000000);
    for (unsigned i = 0; i < 16; i++)
        W(PORT, i == 0 ? scale : i % 5 == 0 ? 0 : 0x40000000);
    if (!wait_done())
        vertex(name, A, 0x40000000, B);
}

static void execute(const char *tests)
{
    DWORD old, a, b, i;
    if (wait_done())
        return;
    old = sample("start");
    a = packet("A", A, A, A, 0);
    b = packet("A + B", A, A, B, 16);
    if ((a & 0xFFFF) == (A & 0xFFFF) && (b & 0xFFFF) == (B & 0xFFFF)
        && packet("B + A", B, B, A, 4) == a
        && packet("A + palette B", A, BURST(0x2CC0u,16), B, 16) == a && !g_stuck) {
        calibrated = 1;
        mark(*tests);
        if (*tests == 'x') {
            packet("A + XP4 B4", A, 0x09004404, B, 4);
            packet("B + XP4 A4", B, 0x09004404, A, 4);
            packet("A + XP4 B16", A, 0x09004410, B, 16);
            packet("B + XP4 A16", B, 0x09004410, A, 16);
        }
        if (*tests == 'v') {
            vertex("A x=2", A, 0x40000000, B);
            vertex("A XP4 n4", A, 0x09004404, C);
            vertex("B XP4 n4", B, 0x09004404, C);
            vertex("B x=2", B, 0x40000000, A);
            vertex("A x=0", A, 0, B);
        }
        if (*tests == 'm') {
            vertex("control x=4", A, 0x40800000, B);
            vertex("before", A, 0x40000000, B);
            matrix("identity", 0, 0);
            matrix("scale x2", 0x00800000, 0);
            matrix("identity again", 0, 0);
            /* Stała c0 D3D zaczyna się na pozycji 8 w buforze XP4. */
            matrix("c0 identity", 0, 8);
            matrix("c0 scale x2", 0x00800000, 8);
            matrix("c0 identity end", 0, 8);
        }
        if (*tests == 'p') {
            W(PORT, B);
            if (!wait_done()) {
                sample("port B");
                W(PORT, 0x09004404);
                for (i = 0; i < 4; i++)
                    W(PORT, A);
                if (!wait_done())
                    sample("port XP4 A4");
            }
        }
    }
    if (!g_stuck) {
        W(FORMAT, old);
        wait_done();
        sample("restore");
    }
}

static void report(void)
{
    unsigned i;
    out("Second row: 2A04..2A2C\r\n");
    out("case              2818     281C     2810     2800     2A00\r\n");
    for (i = 0; i < used; i++) {
        struct sample *s = &logbuf[i];
        out("%-16s %08lx %08lx %08lx %08lx %08lx\r\n",
            s->name, s->fmt, s->cmd, s->port, s->engine, s->vertex[0]);
        for (unsigned j = 1; j < 12; j++)
            out(" %08lx", s->vertex[j]);
        out("\r\n");
    }
    out("calibration=%d\r\n", calibrated);
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args), *mode = next_arg(&args);
    int code;
    if (!path || !mode || !*mode || mode[1] || (*mode != 'c' && *mode != 'x' && *mode != 'p' && *mode != 'v' && *mode != 'm'))
        ExitProcess(254);
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("TLPROBE %s\r\n", mode);
    code = run(mode);
    if (!code && !calibrated)
        code = 11;
    out("code=%d\r\n", code);
    bench_close();
    ExitProcess(code);
}
