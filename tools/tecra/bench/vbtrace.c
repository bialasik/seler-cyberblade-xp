/* VBTRACE plik tryb. Tylko 9910 rev. 63h, HAL 6046 new. Ryzyko zastoju.
 * docs/23. Lista badana i VB osobno, bez I/O pod blokadą powierzchni. */
#include "geotarget.h"

#define F7 0xffc3ec20u
#define F8 0xffc3fc20u
#define BG 0x1234
#define LEN(a) (sizeof(a)/sizeof((a)[0]))

/* D, E i G różnią się tylko opisem, formatem synchronizacji i liczbą
 * trójek. Sufiks r zmienia rekord początkowy, b wykonuje B1 w jednej rezerwacji. */
struct variant {
    const char *name;
    DWORD sync;
    unsigned extended, triples, stride;
};
static const struct variant variants[] = {
    {"K", FMT,0,0,5}, {"K8",F8,0,0,8}, {"KY",FMT,0,0,5}, {"KM",FMT,0,0,5},
    /* Od 7FD0 do końca musi zmieścić się pełna trójka także wtedy,
     * gdy układ przyjmuje zwykłe dane. D7 i D8 mają identyczne listy. */
    {"D1",FMT,0,2,5}, {"D7",F7,0,4,5}, {"D8",F8,0,4,5},
    {"E8",F8,1,1,5}, {"G",F8,1,1,8}
};
static const struct variant *test;
static unsigned seed = 2, rounds = 1;
static int failure;
static const char *phase = "start";
static struct sample {
    const char *name;
    DWORD sync, raw, n, list[64], words, vb[48], pre[48], post[48], cycles;
    WORD image[64*64];
    unsigned pixels, diff, scaled, shifted;
} rows[20];
static unsigned used;

static void state(DWORD *p)
{
    *p++ = R(R_LSTAT);
    *p++ = R(R_ENGINE);
    *p++ = R(0x2818);
    *p++ = R(0x281c);
    for (unsigned r = 0x2a00; r <= 0x2aac; r += 4)
        *p++ = R(r);
}

static int sync_format(DWORD fmt)
{
    for (unsigned i = 0; i < 32; i++)
        g_buf[i] = fmt;
    if (!run_list(32) || (R(0x2818) & 0x3ffff) != (fmt & 0x3ffff)) {
        failure = 12;
        return 0;
    }
    return 1;
}

static int send_sample(struct sample *s, DWORD *end, DWORD pad)
{
    unsigned i;
    s->raw = s->n = end - s->list;
    while (s->n & 3)
        s->list[s->n++] = pad;
    phase = "sync";
    if (!sync_format(s->sync))
        return 0;
    phase = "prepare";
    if (s->words)
        CopyMemory(g_buf + VB/4, s->vb, s->words*4);
    CopyMemory(g_buf, s->list, s->n*4);
    for (i = 0; i < 4096; i++)
        line(i/64)[i%64] = BG;
    __asm__ __volatile__("lock; addl $0, (%%esp)" ::: "memory");
    for (i = 0; i < 4096; i++)
        if (line(i/64)[i%64] != BG) {
            failure = 13;
            return 0;
        }
    state(s->pre);
    phase = "list";
    s->cycles = (DWORD)run_list(s->n);
    if (g_stuck)
        return 0;
    phase = "verify";
    state(s->post);
    for (i = 0; i < 4096; i++) {
        unsigned x = i%64, y = i/64;
        WORD c = s->image[i] = line(y)[x];
        s->pixels += c != BG;
        s->diff += c != (x >= 8 && y >= 8 && x+y < 56 ? 0x7e0 : BG);
        s->scaled += c != (x >= 16 && y >= 8 && x+2*y < 112 ? 0x7e0 : BG);
        s->shifted += c != (x >= 16 && y >= 12 && x+y < 68 ? 0x7e0 : BG);
    }
    for (i = 0; i < s->n; i++)
        if (((volatile DWORD *)g_buf)[i] != s->list[i])
            failure = 14;
    for (i = 0; i < s->words; i++)
        if (((volatile DWORD *)g_buf)[VB/4+i] != s->vb[i])
            failure = 14;
    return !failure;
}

static DWORD *record(DWORD *p, unsigned i, unsigned stride, int twice, int shift)
{
    *p++ = bits((i == 1 ? 48 : 8) * (twice ? 2 : 1) + shift*8);
    *p++ = bits((i == 2 ? 48 : 8) + shift*4);
    *p++ = bits(0.25f);
    *p++ = bits(1);
    *p++ = GREEN;
    if (stride == 8) {
        *p++ = 0;
        *p++ = bits(0.5f);
        *p++ = bits(0.5f);
    }
    return p;
}

static int control(unsigned stride, int twice)
{
    struct sample *s = &rows[used++];
    DWORD *p = setup(s->list);
    s->name = twice ? "K1" : stride == 8 ? "K8" : "K0";
    *p++ = s->sync = stride == 8 ? F8 : FMT;
    *p++ = TRI;
    for (unsigned i = 0; i < 3; i++)
        p = record(p, i, stride, twice, 0);
    if (!send_sample(s, p, s->sync))
        return 0;
    if (twice ? (s->scaled || s->pixels != 1368 || s->diff != 1132)
              : (s->diff || s->pixels != 820))
        failure = 11;
    return !failure;
}

/* Cały trójkąt jest konieczny. Po TRI samotny rekord zostawiał
 * niedokończony prymityw, nawet przy prawidłowym odczycie 2818h. */
static int calibrate_vertex(DWORD fmt, unsigned i)
{
    const DWORD color[] = {0xffff0000, GREEN, 0xff0000ff};
    const WORD rgb[] = {0xf800, 0x07e0, 0x001f};
    unsigned x = 8 + i*16, y = 12 + i*8;
    for (unsigned j = 0; j < 2; j++) {
        struct sample *s = &rows[used++];
        DWORD *p = setup(s->list);
        s->name = fmt == FMT ? "K2F5" : "K2F7";
        *p++ = s->sync = fmt;
        *p++ = TRI;
        for (unsigned k = 0; k < 3; k++) {
            *p++ = bits(x + (k == 1 ? 8 : 0));
            *p++ = bits(y + (k == 2 ? 8 : 0));
            *p++ = bits((1u << i)*0.125f);
            *p++ = bits(1);
            *p++ = color[i];
            if (fmt == F7) {
                *p++ = bits(0.25f);
                *p++ = bits(0.75f);
            }
        }
        if (!send_sample(s, p, fmt))
            return 0;
        if ((s->post[2] & 0x3ffff) != (fmt & 0x3ffff)) {
            failure = 12;
            return 0;
        }
        for (unsigned k = 0; k < 4096; k++) {
            unsigned dx = k%64 - x, dy = k/64 - y;
            WORD want = dx < 8 && dy < 8 && dx+dy < 8 ? rgb[i] : BG;
            if (s->image[k] != want) {
                failure = 11;
                return 0;
            }
        }
        if (s->post[4] != bits(x) || s->post[5] != bits(y)
            || s->post[6] != bits((1u << i)*0.125f)) {
            failure = 16;
            return 0;
        }
    }
    return 1;
}

/* Zwykłe F5. Najpierw różne Y, potem płaska góra, na koniec dwa
 * kwadraty z 4600h. Zachowane S2 ma w drugim z nich najmniejsze Y. */
static int vertex_order(int mirror)
{
    static const BYTE order[6][3] = {
        {0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,0,1}, {2,1,0}
    };
    /* KM rozdziela min X od min Y. YU przesuwa lewy górny punkt
     * o jeden ULP w dół. Nie zmieniamy Z ani polecenia. */
    for (unsigned group = 0; group < (mirror ? 2u : 3u); group++) {
        unsigned first = used;
        for (unsigned j = 0; j < (group == 2 ? 2u : 6u); j++) {
            struct sample *s = &rows[used++];
            DWORD *p = setup(s->list);
            s->name = group == 0 ? "Y3" : group == 1 ? "Y2" : "YQ";
            if (mirror)
                s->name = group == 0 ? "YM" : "YU";
            *p++ = s->sync = FMT;
            *p++ = TRI;
            for (unsigned k = 0; k < 3; k++) {
                unsigned i = order[j][k];
                p = record(p, i, 5, 0, 0);
                if (mirror && !group)
                    p[-5] = bits(i == 1 ? 8 : 48);
                if (mirror && group && i == 0)
                    p[-4]++;
                if (!group && i == 1)
                    p[-4] = bits(28);
            }
            if (group == 2) {
                *p++ = 0xffe84681;
                p = record(p, 2, 5, 0, 0);
                p[-5] = bits(48);
            }
            if (!send_sample(s, p, FMT))
                return 0;
            for (unsigned k = 0; k < 4096; k++) {
                unsigned x = k%64, y = k/64;
                WORD want = group < 2 ? rows[first].image[k] :
                    (x >= 8 && x < 48 && y >= 8 && y < 48 ? 0x7e0 : BG);
                if (s->image[k] != want || (!mirror && group == 1 && s->diff) || !s->pixels) {
                    failure = 11;
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int trial(int shift)
{
    struct sample *s = &rows[used++];
    DWORD *p = setup(s->list), *v = s->vb;
    DWORD addr = g_agp + VB;
    int full = test->stride == 8;
    s->name = shift ? "B" : "A";
    s->sync = test->sync;
    for (unsigned i = 0; i < 6; i++)
        v = record(v, i%3, test->stride, 0, i >= 3 || shift);
    s->words = v - s->vb;
    *p++ = full ? 0x7fd04411 : 0x7fd02c0b;
    *p++ = 0x7fd10000 | (addr & 65535);
    *p++ = 0x7fd20000 | (addr >> 16);
    *p++ = 0x7fd33210;
    *p++ = full ? 0x7fd47654 : 0x7fd40004;
    *p++ = test->extended ? 0x7fd50200 : 0x7fd50000;
    if (test->extended)
        for (unsigned i = 0; i < 6; i++) {
            *p++ = 0x7fd60000;
            *p++ = i < 3 ? 0x7fd63f80 : 0x7fd60000;
        }
    *p++ = TRI;
    *p++ = full ? F8 : FMT;
    for (unsigned i = 0; i < 3*test->triples; i++)
        *p++ = i%3;
    *p++ = 0x7fd04210;
    unsigned fields = s->sync == FMT ? 5 : s->sync == F7 ? 7 : 8;
    if ((((unsigned)(p - s->list) + 3) & ~3) != 24 + ((3*fields + 3) & ~3)
        || s->words != test->stride*6 || VB + 4*s->words > MAX_BYTES) {
        failure = 17;
        return 0;
    }
    return send_sample(s, p, FMT);
}

static void execute(const char *mode)
{
    DWORD old = R(0x2818);
    mark(*mode);
    if (!control(5, 0))
        return;
    if (test->sync == F8 && !control(8, 0))
        return;
    if (!test->triples && (mode[1] == 'Y' || mode[1] == 'M')) {
        if (!vertex_order(mode[1] == 'M') || !control(5, 0))
            return;
    } else if (test->triples) {
        for (unsigned i = 0; i < rounds; i++)
            if (!calibrate_vertex(FMT, seed) || !trial(i == 1) || !control(5, 0))
                return;
    } else if (test->stride == 5) {
        if (!control(5, 1) || !control(5, 0))
            return;
        for (unsigned f = 0; f < 2; f++)
            for (unsigned i = 0; i < 3; i++)
                if (!calibrate_vertex(f ? F7 : FMT, i))
                    return;
        if (!control(5, 0))
            return;
    } else if (!control(5, 0))
        return;
    phase = "restore";
    if (sync_format(FMT)) {
        W(0x2818, old);
        wait_done();
    }
}

static void dump(const char *label, DWORD *p, unsigned n)
{
    if (!n)
        return;
    out("%s", label);
    for (unsigned i = 0; i < n; i++)
        out(" %08lx", p[i]);
    out("\r\n");
}

static void report(void)
{
    out("target=%08lx pitch=%ld VB=%08lx\r\n", target_off, target.lPitch, g_agp+VB);
    for (unsigned i = 0; i < used; i++) {
        struct sample *s = rows+i;
        out("%s sync=%08lx raw=%lu n=%lu cycles=%lu pixels=%u diff=%u scaled=%u shifted=%u xyz=%08lx,%08lx,%08lx fmt=%08lx\r\n",
            s->name, s->sync, s->raw, s->n, s->cycles, s->pixels, s->diff, s->scaled,
            s->shifted, s->post[4], s->post[5], s->post[6], s->post[2]);
        dump("list", s->list, s->n);
        dump("vb", s->vb, s->words);
        dump("pre", s->pre, 48);
        if (!s->cycles)
            continue;
        dump("post", s->post, 48);
        out("rle");
        for (unsigned j = 0, k; j < 4096; j = k) {
            for (k = j+1; k < 4096 && s->image[k] == s->image[j]; k++) {}
            out(" %u*%04x", k-j, (unsigned)s->image[j]);
        }
        out("\r\n");
    }
}

static int identify(void)
{
    IDirectDraw7 *dd = NULL;
    DDDEVICEIDENTIFIER2 id = {0};
    HRESULT hr = DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL);
    if (FAILED(hr))
        return 0;
    hr = IDirectDraw7_GetDeviceIdentifier(dd, &id, 0);
    IDirectDraw7_Release(dd);
    out("device=%04lx:%04lx rev=%02lx hr=%08lx\r\n",
        id.dwVendorId, id.dwDeviceId, id.dwRevision, (DWORD)hr);
    return SUCCEEDED(hr) && id.dwVendorId == 0x1023 && id.dwDeviceId == 0x9910 && id.dwRevision == 0x63;
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args), *mode = next_arg(&args);
    if (!path || !mode || !*mode || next_arg(&args))
        ExitProcess(254);
    for (unsigned i = 0; i < LEN(variants); i++) {
        const char *suffix = mode, *p = variants[i].name;
        while (*p && *suffix == *p) {
            p++;
            suffix++;
        }
        if (*p)
            continue;
        if (*suffix) {
            if (!variants[i].triples || suffix[1] || (*suffix != 'b' && *suffix != 'r'))
                continue;
            if (*suffix == 'b') rounds = 3;
            if (*suffix == 'r') seed = 1;
        }
        test = variants+i;
        break;
    }
    if (!test)
        ExitProcess(254);
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("VBTRACE v2 %s seed=%u rounds=%u sync=32x%08lx 64x64 RGB565 HAL6046 new\r\n",
        mode, seed, rounds, test->sync);
    int code = identify() ? run(mode) : 15;
    if (!code)
        code = failure;
    out("phase=%s\r\n", phase);
    out("code=%d\r\n", code);
    bench_close();
    ExitProcess(code);
}
