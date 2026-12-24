/*
 * CONFORM.EXE dla DOS-u: te same sceny co w Windows (../tests, RetroGPU), wkompilowane razem z biblioteką w jeden
 * program (uruchamia go DOS/32A). Wynik w C:\TRIDTEST\GLIDE: CT.LOG i CT.IMG, porównuje je ../tests/imgcmp.py.
 *
 *   DOS32A.EXE CONFORM.EXE tNN...       bez argumentów: spis z pliku CT.CMD (wiersz poleceń ma 126 znaków);
 *                                       „exit” zamiast testu: koniec programu z otwartym oknem Glide
 */
#include "dos.h"
#include "../tests/hx.h"
#include "../tests/glbind.h"
#include "ct.h"
#include <stdarg.h>
#undef lstrcpynA
#define lstrcpynA lcpyn
static void lcpyn(char *d, const char *s, int n) { while (--n > 0 && *s) *d++ = *s++; *d = 0; }
#include "../tests/imgpack.h"

#define DIR "C:\\TRIDTEST\\GLIDE\\"

hx_args_t hx_args = { 60, -1, 0, 0, 0, 0, "", "", 0, 0 };
glapi_t gl;
static int failures, frame;
static HANDLE lf, img;

/* ----------------------------------------------- to, czego testy chcą od C */

int _vsnprintf(char *o, size_t max, const char *f, va_list ap)
{
    char *p = o, *e = o + max - 1, one[16], b[80];

    while (*f && p < e) {
        int n = 0, prec = 6;

        if (*f != '%') {
            *p++ = *f++;
            continue;
        }
        do
            one[n++] = *f++;
        while (*f && n < 14 && !(*f >= 'a' && *f <= 'z' && *f != 'l' && *f != 'h') && *f != '%' && *f != 'X');
        one[n++] = *f;
        one[n] = 0;
        if (*f == 'f' || *f == 'g' || *f == 'e') {
            double v = va_arg(ap, double);
            DWORD k = 1, i;
            char *q = one;

            while (*q && *q != '.') q++;
            if (*q == '.') prec = q[1] - '0';
            for (i = 0; (int)i < prec; i++) k *= 10;
            if (v < 0) *p++ = '-', v = -v;
            v += 0.5 / k;
            wsprintfA(b, "%lu.%0*lu", (DWORD)v, 1, (DWORD)((v - (DWORD)v) * k));
        } else {
            if (*f == 's') {
                const char *s = va_arg(ap, const char *);
                for (; s && *s && p < e; s++) *p++ = *s;
                f++;
                continue;
            }
            wvsprintfA(b, one, ap);
            if (*f != '%') (void)va_arg(ap, DWORD);
        }
        for (n = 0; b[n] && p < e; n++) *p++ = b[n];
        if (*f) f++;
    }
    *p = 0;
    return (int)(p - o);
}
#undef wsprintfA
int WINAPIV wsprintfA(LPSTR o, LPCSTR f, ...)
{
    va_list ap;
    int n;

    va_start(ap, f);
    if (f[0] == '%' && f[1] == 'l' && f[3] == '.') {        /* tylko dla ułamka powyżej */
        DWORD a = va_arg(ap, DWORD), b;

        (void)va_arg(ap, int);
        b = va_arg(ap, DWORD);
        n = _vsnprintf(o, 40, "%lu", (va_list)&a);
        o[n++] = '.';
        n += _vsnprintf(o + n, 40, "%lu", (va_list)&b);
    } else {
        n = wvsprintfA(o, f, ap);
    }
    va_end(ap);
    return n;
}
__asm__(".data\n\t.globl __imp__wsprintfA\n__imp__wsprintfA: .long _wsprintfA\n\t.text");

int _snprintf(char *o, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = _vsnprintf(o, n, f, a); va_end(a); return r; }
int snprintf(char *o, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = _vsnprintf(o, n, f, a); va_end(a); return r; }
int sprintf(char *o, const char *f, ...) { va_list a; int r; va_start(a, f); r = _vsnprintf(o, 500, f, a); va_end(a); return r; }
int __ms_vsnprintf(char *o, size_t n, const char *f, va_list a) { return _vsnprintf(o, n, f, a); }
void exit(int code) { ExitProcess((UINT)code); }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int atoi(const char *s) { int v = 0, k = 1; if (*s == '-') k = -1, s++; for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + *s - '0'; return v * k; }
double sin(double x) { __asm__("fsin" : "+t"(x)); return x; }
double cos(double x) { __asm__("fcos" : "+t"(x)); return x; }
char *getenv(const char *n) { return (char *)dos_env(n); }

/* ------------------------------------------------------------ wpisy, obrazy */

static void out(char *b)
{
    DWORD n = (DWORD)strlen(b);

    b[n++] = '\r';
    b[n++] = '\n';
    WriteFile(lf, b, n, &n, NULL);
}
#define VFMT(buf, at) do { va_list ap; va_start(ap, fmt); \
    _vsnprintf(buf + (at), sizeof buf - 3 - (at), fmt, ap); va_end(ap); } while (0)
void hx_log(const char *fmt, ...) { char b[600] = ""; VFMT(b, 0); out(b); }
void hx_stat(const char *fmt, ...) { char b[600] = "HX-STAT "; VFMT(b, 8); out(b); }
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
    CloseHandle(lf);
    CloseHandle(img);
    ExitProcess((UINT)code);
}
void hx_init(int argc, char **argv, const char *prog) { (void)argc; (void)argv; (void)prog; }

int hx_save_ppm(const char *name, int w, int h, const uint8_t *rgb)
{
    static WORD px[640 * 480], pk[640 * 480 * 2];
    int n = w * h, i;

    (void)name;
    if (n > 640 * 480 || img == INVALID_HANDLE_VALUE)
        return -1;
    for (i = 0; i < n; i++, rgb += 3)
        px[i] = (WORD)((rgb[0] >> 3) << 11 | (rgb[1] >> 2) << 5 | rgb[2] >> 3);
    img_write(img, ct_name, frame, w, h, px, pk);
    hx_log("HX-IMG %s_%d %dx%d", ct_name, frame++, w, h);
    return 0;
}

/* Obraz z ekranu: bufor przedni przez tablicę DAC. */
int hx_snap_screen(const char *name)
{
    static WORD fb[640 * 480];
    static uint8_t rgb[640 * 480 * 3], ramp[256][3];
    volatile BYTE *m = dos_mmio();
    int i;

    if (!grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 640, 480, 1280, fb)) {
        hx_test("snap", 0, "%s", name);
        return -1;
    }
    m[0x3C7] = 0;
    for (i = 0; i < 768; i++)
        ramp[i / 3][i % 3] = m[0x3C9];
    for (i = 0; i < 640 * 480; i++) {
        int r = fb[i] >> 11, g = fb[i] >> 5 & 63, b = fb[i] & 31;

        rgb[3 * i] = ramp[r << 3 | r >> 2][0];
        rgb[3 * i + 1] = ramp[g << 2 | g >> 4][1];
        rgb[3 * i + 2] = ramp[b << 3 | b >> 2][2];
    }
    i = name[strlen(name) - 1];
    frame = i >= '0' && i <= '9' ? i - '0' : 99;
    return hx_save_ppm(name, 640, 480, rgb);
}
void ct_bad_selector(void) {}
le_module *glbind_load(const char *path, int *missing, char *err, size_t n) { (void)path; (void)missing; (void)err; (void)n; return NULL; }

/* -------------------------------------------------------------------- start */

extern const ct_test ct_tmu_tests[];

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

__asm__(".text\n\t.globl _exe_entry\n_exe_entry:\tpushl %ds\n\tpopl %es\n\tcall _ovl_clear\n\tjmp _exe_main");

static const char *next(const char *p, char *tok)
{
    int n = 0;

    while (*p && *p <= ' ') p++;
    while (*p > ' ' && n < 60) tok[n++] = *p++;
    tok[n] = 0;
    return p;
}

void exe_main(void)
{
    static char cmd[4096];
    const char *p = dos_cmdline();
    char tok[64];
    int k = 0;

    for (; *p && k < 200; )
        cmd[k++] = *p++;
    for (p = cmd; *p && *p <= ' '; p++)
        ;
    if (!*p) {
        HANDLE f = CreateFileA(DIR "CT.CMD", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        DWORD n = 0;

        if (f != INVALID_HANDLE_VALUE) {
            ReadFile(f, cmd, sizeof cmd - 1, &n, NULL);
            CloseHandle(f);
        }
        cmd[n] = 0;
        p = cmd;
    }
    lf = CreateFileA(DIR "CT.LOG", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    img = CreateFileA(DIR "CT.IMG", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
#define F(name, bytes) gl.name = name;
#include "glapi.inc"
#undef F
    gl.grGlideInit = dosGlideInit;
    if (!strncmp(p, "win", 3)) {                        /* tylko pytanie o okno DOS w Windows, bez dotykania układu */
        hx_log("HX-WIN %d", dos_windows());
        CloseHandle(lf);
        ExitProcess(0);
    }
    dos_probe();                                        /* zegar */
    hx_log("HX-START conform dos: %s", p);
    while (*(p = next(p, tok)) || tok[0]) {
        const ct_test *t;
        DWORD ms;

        if (!strncmp(tok, "--mix=", 6))
            hx_args.mix = atoi(tok + 6);
        if (!strncmp(tok, "--frames=", 9))
            hx_args.frames = atoi(tok + 9);
        if (!strcmp(tok, "exit")) {                      /* koniec programu z otwartym oknem Glide */
            hx_log("HX-EXIT otwarcie %d", ct_open(2, 1));
            CloseHandle(lf);
            ExitProcess(7);
        }
        if (tok[0] == '-' || !tok[0])
            continue;
        if (!(t = find(tok))) {
            hx_test("name", 0, "nieznany test %s", tok);
            continue;
        }
        ct_name = t->name;
        frame = 0;
        hx_log("HX-BEGIN %s \"%s\"", t->name, t->what);
        FlushFileBuffers(lf);
        ms = GetTickCount();
        t->fn();
        hx_log("HX-END %s %lu ms", t->name, GetTickCount() - ms);
    }
    hx_done(0);
}
