/*
 * D3DHANG.EXE wynik zapis sekundy
 *
 * Obserwator postojów układu w grze Direct3D na oryginalnym HAL-u 6.50.6046 (docs/45). Tylko odczyt, niczego nie
 * resetuje: robi to sam oryginał po ok. 5 s. Postój: przez 100 ms ciągłego odczytu układ ani razu nie był wolny i nic
 * się w nim nie zmieniło (gpu_stuck w gpureset.h). Wtedy kopiuje do pamięci rejestry i całą listę, na której układ stanął,
 * a po końcu postoju dopisuje je do pliku zapis i podaje czas trwania. Najwyżej MAXH list w pliku.
 * Zapis: "D3DH", początek (ms od startu), czas trwania, 0x2350, liczba słów listy, 64 rejestry (REGS), słowa listy.
 * Odczyt: tools/tecra/nfs3/hanglist.py. Kod własny.
 */
#include "bench.h"
#include "gpureset.h"

#define ORIG_BASE 0xB00B0000u
#define ORIG_TIME 0x3A778660u
#define MAXH      6
#define MAXW      (3u << 18)            /* 3 MB listy */

static const WORD g_from[3] = { 0x2120, 0x2340, 0x2800 }, g_cnt[3] = { 24, 16, 24 };

static DWORD num(const char *s)
{
    DWORD v = 0;

    for (; s && *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (DWORD)(*s - '0');
    return v;
}

static int orig_present(void)
{
    const BYTE *b = (const BYTE *)ORIG_BASE;

    if (IsBadReadPtr(b, 0x1000) || *(const WORD *)b != 0x5A4D || IsBadReadPtr(b + 0x5C000, 0x2000))
        return 0;
    return *(const DWORD *)(b + *(const DWORD *)(b + 0x3C) + 8) == ORIG_TIME;
}

/* Adres liniowy listy o adresie AGP a (bufory oryginału: opisy po 0x18 B, +0 AGP, +4 początek). */
static const DWORD *list_ptr(DWORD a, DWORD *left)
{
    DWORD n, size, i;

    if (!orig_present())
        return NULL;
    n = *(volatile DWORD *)(ORIG_BASE + 0x5C884);
    size = *(volatile DWORD *)(ORIG_BASE + 0x5C880);
    for (i = 0; i < n && i < 8; i++) {
        DWORD e = ORIG_BASE + 0x5CAA0 + i * 0x18, agp = *(volatile DWORD *)e & ~7u;

        if (a >= agp && a - agp < size) {
            *left = (size - (a - agp)) / 4;
            return (const DWORD *)(*(volatile DWORD *)(e + 4) + (a - agp));
        }
    }
    return NULL;
}

static int watch(void)
{
    char *a = bench_args();
    const char *file = next_arg(&a), *bin = next_arg(&a), *s = next_arg(&a);
    DWORD secs = num(s), t0, w, k, i, j, hangs = 0, total = 0, *buf, *head;
    HANDLE f;

    if (!file || !bin || !secs)
        return 2;
    if (bench_open(file) < 0)
        return 3;
    f = CreateFileA(bin, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    head = (DWORD *)VirtualAlloc(NULL, (MAXW + 128) * 4, MEM_COMMIT, PAGE_READWRITE);
    if (f == INVALID_HANDLE_VALUE || !head)
        return 4;
    buf = head + 69;
    for (i = 0; i < MAXW + 128; i += 1024)
        head[i] = 0;                    /* strony gotowe przed grą */
    SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (t0 = GetTickCount(); GetTickCount() - t0 < secs * 1000;) {
        const DWORD *src;
        DWORD at, addr, len, left = 0, n = 0, wr;

        Sleep(30);
        if (!gpu && !gpu_open())
            continue;
        for (i = 0; i < 20 && !gpu_idle(); i++)
            ;
        if (i < 20 || gpu_lost())
            continue;
        addr = gpu_rd(0x2350);
        len = gpu_rd(0x234C);
        w = gpu_rd(0x2800) & TRIDICD_ENG_WORK;
        k = gpu_rd(0x2120);
        Sleep(30);                      /* większość odczytów kończy się tu, bez 100 ms ciągłego czytania */
        if (gpu_rd(0x2350) != addr || gpu_rd(0x234C) != len || (gpu_rd(0x2800) & TRIDICD_ENG_WORK) != w
            || gpu_rd(0x2120) != k || !gpu_stuck())
            continue;
        at = GetTickCount() - t0;
        for (i = 0, k = 5; i < 3; i++)
            for (j = 0; j < g_cnt[i]; j++)
                head[k++] = gpu_rd(g_from[i] + 4 * j);
        src = hangs < MAXH ? list_ptr(addr & ~7u, &left) : NULL;
        if (src) {
            n = ((len >> 13) + 1) * 2;
            if (n > left)
                n = left;
            if (n > MAXW)
                n = MAXW;
            for (i = 0; i < n; i++)
                buf[i] = src[i];
        }
        while (GetTickCount() - t0 - at < 15000 && gpu_rd(0x2350) == addr && gpu_rd(0x234C) == len && !gpu_idle())
            Sleep(20);
        k = GetTickCount() - t0 - at;
        head[0] = 0x48443344;           /* D3DH */
        head[1] = at;
        head[2] = k;
        head[3] = addr;
        head[4] = n;
        SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
        if (hangs < MAXH)
            WriteFile(f, head, (69 + n) * 4, &wr, NULL);
        out("%lu ms: postoj %lu ms, 2120 %08lx 2370 %08lx 2800 %08lx 281c %08lx, lista %08lx dlugosc %08lx, slow %lu\r\n",
            at, k, head[5], head[5 + 24 + 12], head[5 + 40], head[5 + 40 + 7], addr, len, n);
        SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
        hangs++;
        total += k;
    }
    out("koniec: %lu s, postojow %lu, razem %lu ms\r\n", (GetTickCount() - t0) / 1000, hangs, total);
    CloseHandle(f);
    bench_close();
    return 0;
}

void WinMainCRTStartup(void)
{
    ExitProcess((UINT)watch());
}
