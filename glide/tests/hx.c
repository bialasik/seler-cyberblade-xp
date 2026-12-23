/*
 * CONFORM.EXE: testy zgodności RetroGPU (MIT) uruchamiane w Windows 98 na bibliotece Glide.
 *
 *   CONFORM.EXE tNN... [--glide=PLIK] [--out=KATALOG]
 *
 * Wynik: KATALOG\CT.LOG i wszystkie obrazy w jednym pliku KATALOG\CT.IMG (RGB565, pakowane; czyta
 * go imgcmp.py). Wszystkie testy w jednym procesie, okno Glide otwierane w każdym od nowa. Program
 * sam ustawia 640x480x16 na cały przebieg, więc biblioteka nie przełącza trybu w każdym teście
 * (3 s); --modes zostawia przełączanie bibliotece. Bez startu CRT, jak pozostałe programy.
 */
#include "hx.h"
#include "ct.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

hx_args_t hx_args = { 60, -1, 0, 0, 0, 0, "C:\\TRIDTEST\\GLIDE\\GLIDE2X.DLL", "C:\\TRIDTEST\\GLIDE", 0 };
glapi_t gl;
static int failures;

static void out(const char *s)
{
    char p[MAX_PATH];
    HANDLE f;
    DWORD n;

    wsprintfA(p, "%s\\CT.LOG", hx_args.out);
    f = CreateFileA(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return;
    SetFilePointer(f, 0, NULL, FILE_END);
    WriteFile(f, s, (DWORD)strlen(s), &n, NULL);
    WriteFile(f, "\r\n", 2, &n, NULL);
    CloseHandle(f);
}

#define VFMT(buf, at) do { va_list ap; va_start(ap, fmt); \
    _vsnprintf(buf + (at), sizeof buf - 1 - (at), fmt, ap); va_end(ap); buf[sizeof buf - 1] = 0; } while (0)

void hx_log(const char *fmt, ...)
{
    char b[600] = "";
    VFMT(b, 0);
    out(b);
}

void hx_stat(const char *fmt, ...)
{
    char b[600] = "HX-STAT ";
    VFMT(b, 8);
    out(b);
}

void hx_test(const char *name, int pass, const char *fmt, ...)
{
    char b[600];
    int n = _snprintf(b, 200, "HX-TEST %s %s ", name, pass ? "PASS" : "FAIL");
    VFMT(b, n);
    out(b);
    failures += !pass;
}

int hx_failures(void) { return failures; }

void hx_done(int code)
{
    if (!code && failures)
        code = HX_FAIL;
    hx_log("HX-DONE %d", code);
    ExitProcess((UINT)code);
}

/* Obraz do CT.IMG: "IM", numer testu (8 bajtów), klatka, szerokość, wysokość, bajtów danych; dane
 * słowami: 0x8000 | n i jeden piksel (powtórzenie) albo n i n pikseli. */
static HANDLE img = INVALID_HANDLE_VALUE;
static int frame;

int hx_save_ppm(const char *name, int w, int h, const uint8_t *rgb)
{
    static WORD px[640 * 480], pk[640 * 480 * 2];
    struct { WORD m; char test[8]; WORD frame, w, h; DWORD bytes; } __attribute__((packed)) hd;
    int n = w * h, i, k = 0;
    DWORD got;

    if (n > 640 * 480 || img == INVALID_HANDLE_VALUE)
        return -1;
    for (i = 0; i < n; i++, rgb += 3)
        px[i] = (WORD)((rgb[0] >> 3) << 11 | (rgb[1] >> 2) << 5 | rgb[2] >> 3);
    for (i = 0; i < n;) {
        int j = i + 1, at;

        while (j < n && j - i < 0x7FFF && px[j] == px[i]) j++;
        if (j - i > 2) {
            pk[k++] = (WORD)(0x8000 | (j - i));
            pk[k++] = px[i];
            i = j;
            continue;
        }
        at = k++;
        while (i < n && k - at - 1 < 0x7FFF && !(i + 2 < n && px[i] == px[i + 1] && px[i] == px[i + 2]))
            pk[k++] = px[i++];
        pk[at] = (WORD)(k - at - 1);
    }
    ZeroMemory(&hd, sizeof hd);
    hd.m = 0x4D49;
    lstrcpynA(hd.test, ct_name, sizeof hd.test);
    hd.frame = (WORD)frame;
    hd.w = (WORD)w;
    hd.h = (WORD)h;
    hd.bytes = (DWORD)k * 2;
    WriteFile(img, &hd, sizeof hd, &got, NULL);
    WriteFile(img, pk, hd.bytes, &got, NULL);
    hx_log("HX-IMG %s_%d %dx%d", ct_name, frame++, w, h);
    return 0;
}

/* Obraz z ekranu: bufor przedni przez rampę, którą GDI zapisało do DAC. */
int hx_snap_screen(const char *name)
{
    static WORD fb[640 * 480], ramp[3][256];
    static uint8_t rgb[640 * 480 * 3];
    HDC dc = GetDC(NULL);
    int i, ok = GetDeviceGammaRamp(dc, ramp);

    ReleaseDC(NULL, dc);
    if (!ok || !gl.grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 640, 480, 1280, fb)) {
        hx_test("snap", 0, "%s: rampa %d", name, ok);
        return -1;
    }
    for (i = 0; i < 640 * 480; i++) {
        int r = fb[i] >> 11, g = fb[i] >> 5 & 63, b = fb[i] & 31;

        rgb[3 * i] = (uint8_t)(ramp[0][r << 3 | r >> 2] >> 8);
        rgb[3 * i + 1] = (uint8_t)(ramp[1][g << 2 | g >> 4] >> 8);
        rgb[3 * i + 2] = (uint8_t)(ramp[2][b << 3 | b >> 2] >> 8);
    }
    i = name[strlen(name) - 1];
    frame = i >= '0' && i <= '9' ? i - '0' : 99;        /* 99: imgcmp.py daje „d” */
    return hx_save_ppm(name, 640, 480, rgb);
}

void hx_init(int argc, char **argv, const char *prog)
{
    int i;

    for (i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "--glide=", 8)) hx_args.glide = argv[i] + 8;
        else if (!strncmp(argv[i], "--out=", 6)) hx_args.out = argv[i] + 6;
        else if (!strncmp(argv[i], "--frames=", 9)) hx_args.frames = atoi(argv[i] + 9);
        else if (!strcmp(argv[i], "--modes")) hx_args.hang = 1;      /* pole bez innego użycia */
        else if (!strcmp(argv[i], "--bench")) hx_args.bench = 1;
    }
    {
        char p[MAX_PATH];

        wsprintfA(p, "%s\\CT.LOG", hx_args.out);
        DeleteFileA(p);
        wsprintfA(p, "%s\\CT.IMG", hx_args.out);
        img = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    hx_log("HX-START %s dll=%s", prog, hx_args.glide);
}

/* Wyjątek w teście: wpis z adresem, potem zwykły koniec procesu (jak awaria gry). */
static LONG WINAPI fault(EXCEPTION_POINTERS *e)
{
    MEMORY_BASIC_INFORMATION mi;
    char mod[MAX_PATH] = "?";

    if (VirtualQuery(e->ExceptionRecord->ExceptionAddress, &mi, sizeof mi))
        GetModuleFileNameA((HMODULE)mi.AllocationBase, mod, sizeof mod);
    hx_log("HX-EXC %08lx pod %08lx w %s (baza %08lx)", e->ExceptionRecord->ExceptionCode,
           (DWORD)e->ExceptionRecord->ExceptionAddress, mod, (DWORD)mi.AllocationBase);
    ExitProcess(HX_EXCEPTION);
}

/* x01: awaria z otwartym oknem Glide */
void ct_bad_selector(void) { *(volatile int *)16 = 1; }

le_module *glbind_load(const char *path, int *missing, char *err, size_t errlen)
{
    HMODULE m = LoadLibraryA(path);
    FARPROC p;

    *missing = 0;
    if (!m) {
        _snprintf(err, errlen - 1, "LoadLibrary: %lu", GetLastError());
        return NULL;
    }
#define F(name, bytes) p = GetProcAddress(m, "_" #name "@" #bytes); *(FARPROC *)&gl.name = p; \
    if (!p) { hx_log("HX-MISSING " #name); ++*missing; }
#include "glapi.inc"
#undef F
    return (le_module *)m;
}

extern const ct_test ct_tmu_tests[];             /* t_tmu.c */

static const ct_test *find(const char *name)
{
    static const ct_test *const suites[] = { ct_tests, ct_tex_tests, ct_alpha_tests, ct_fog_tests, ct_lfb_tests,
                                             ct_combine_tests, ct_bench_tests, ct_tmu_tests };
    unsigned i;
    const ct_test *t;

    for (i = 0; i < sizeof suites / sizeof suites[0]; i++)
        for (t = suites[i]; t->name; t++)
            if (!strcmp(t->name, name))
                return t;
    return NULL;
}

static int run(int argc, char **argv)
{
    char err[128] = "";
    int missing, i;

    hx_init(argc, argv, "conform");
    if (!glbind_load(hx_args.glide, &missing, err, sizeof err)) {
        hx_test("load", 0, "%s: %s", hx_args.glide, err);
        hx_done(HX_INIT_FAILED);
    }
    if (!hx_args.hang) {
        DEVMODEA dm;

        ZeroMemory(&dm, sizeof dm);
        dm.dmSize = sizeof dm;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        dm.dmPelsWidth = 640;
        dm.dmPelsHeight = 480;
        dm.dmBitsPerPel = 16;
        hx_log("HX-MODE %ld", ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN));
    }
    for (i = 1; i < argc; i++) {
        const ct_test *t;
        DWORD ms;

        if (argv[i][0] == '-')
            continue;
        t = find(argv[i]);
        if (!t) {
            hx_test("name", 0, "nieznany test %s", argv[i]);
            continue;
        }
        ct_name = t->name;
        frame = 0;
        hx_log("HX-BEGIN %s \"%s\"", t->name, t->what);
        ms = GetTickCount();
        t->fn();
        hx_log("HX-END %s %lu ms", t->name, GetTickCount() - ms);
    }
    if (!hx_args.hang)
        ChangeDisplaySettingsA(NULL, 0);
    hx_done(0);
    return 0;
}

void WINAPI WinMainCRTStartup(void)
{
    static char line[600];
    char *argv[48], *p = line;
    int argc = 0;

    SetUnhandledExceptionFilter(fault);
    lstrcpynA(line, GetCommandLineA(), sizeof line);
    while (*p && argc < 47) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (*p == '"') {
            argv[argc++] = ++p;
            while (*p && *p != '"') p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ') p++;
        }
        if (*p) *p++ = 0;
    }
    argv[argc] = NULL;
    ExitProcess((UINT)run(argc, argv));
}
