/*
 * glide2x.ovl: funkcje Win32 i C, których używają wspólne pliki Glide, na DPMI (INT 31h) i DOS-ie (INT 21h).
 * Wspólny kod woła je przez __imp__Nazwa@N, jak w Windows; te symbole wskazują tu na nasze funkcje.
 */
#include "dos.h"
#include <stdarg.h>

#define IMP(name, n) __asm__(".data\n\t.globl __imp__" #name "@" #n "\n\t.p2align 2\n__imp__" #name "@" #n \
                             ": .long _d_" #name "@" #n "\n\t.text")

/* --------------------------------------------------------- C bez biblioteki */

void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    size_t w = n >> 2;

    __asm__ __volatile__("cld; rep movsl; movl %3, %%ecx; andl $3, %%ecx; rep movsb"
                         : "+D"(d), "+S"(s), "+c"(w) : "r"(n) : "memory", "cc");
    return r;
}

void *memmove(void *d, const void *s, size_t n)
{
    char *a = d;
    const char *b = s;

    if (a <= b || a >= b + n)
        return memcpy(d, s, n);
    a += n - 1;
    b += n - 1;
    __asm__ __volatile__("std; rep movsb; cld" : "+D"(a), "+S"(b), "+c"(n) : : "memory", "cc");
    return d;
}

void *memset(void *d, int v, size_t n)
{
    void *r = d;
    size_t w = n >> 2;

    __asm__ __volatile__("cld; rep stosl; movl %2, %%ecx; andl $3, %%ecx; rep stosb"
                         : "+D"(d), "+c"(w) : "r"(n), "a"((v & 0xFF) * 0x01010101u) : "memory", "cc");
    return r;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;

    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}

int strcmp(const char *a, const char *b)
{
    for (; *a && *a == *b; a++, b++)
        ;
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n && *a && *a == *b; a++, b++, n--)
        ;
    return n ? (unsigned char)*a - (unsigned char)*b : 0;
}

/* 2 do potęgi x: część całkowita przez fscale, reszta przez f2xm1. */
static double exp2x(double x)
{
    double r;

    __asm__("fld %%st(0); frndint; fsubr %%st, %%st(1); fxch; f2xm1; fld1; faddp; fscale; fstp %%st(1)"
            : "=t"(r) : "0"(x) : "st(1)", "st(2)");
    return r;
}

double exp(double x)
{
    return exp2x(x * 1.4426950408889634);
}

double pow(double a, double b)
{
    double l;

    if (a <= 0)
        return b ? 0 : 1;
    __asm__("fyl2x" : "=t"(l) : "0"(a), "u"(1.0) : "st(1)");
    return exp2x(b * l);
}

double atof(const char *s)
{
    double v = 0, k = 1;
    int neg = 0;

    while (*s == ' ')
        s++;
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (*s - '0');
    if (*s == '.')
        for (s++; *s >= '0' && *s <= '9'; s++)
            v += (*s - '0') * (k /= 10);
    return neg ? -v : v;
}

/* -------------------------------------------------------------- DPMI i DOS */

int dos_dpmi(struct dos_r *r)
{
    BYTE cf;

    __asm__ __volatile__("pushl %%es; pushl %%ds; popl %%es; int $0x31; popl %%es; setc %0"
                         : "=m"(cf), "+a"(r->a), "+b"(r->b), "+c"(r->c), "+d"(r->d), "+S"(r->si), "+D"(r->di)
                         : : "memory", "cc");
    return cf;
}

int dos_int(int nr, struct dos_rm *rm)
{
    struct dos_r r = { 0x0300, (DWORD)nr & 0xFF, 0, 0, 0, (DWORD)rm };

    rm->zero = 0;
    rm->fl = 0x200;
    rm->ip = rm->cs = rm->sp = rm->ss = 0;      /* stos daje DPMI */
    return dos_dpmi(&r);
}

#define ALLOCS 32
static struct { DWORD lin, handle; } al[ALLOCS];

void *dos_alloc(DWORD bytes)
{
    DWORD n = (bytes + 8191) & ~4095u, a;
    struct dos_r r = { 0x0501, n >> 16, n & 0xFFFF, 0, 0, 0 };
    int i;

    for (i = 0; i < ALLOCS && al[i].lin; i++)
        ;
    if (i == ALLOCS || dos_dpmi(&r))
        return NULL;
    a = ((r.b << 16 | (r.c & 0xFFFF)) + 4095) & ~4095u;
    al[i].lin = a;
    al[i].handle = r.si << 16 | (r.di & 0xFFFF);
    memset((void *)a, 0, bytes);
    return (void *)a;
}

void dos_free(void *p)
{
    int i;

    for (i = 0; p && i < ALLOCS; i++)
        if (al[i].lin == (DWORD)p) {
            struct dos_r r = { 0x0502, 0, 0, 0, al[i].handle >> 16, al[i].handle & 0xFFFF };

            dos_dpmi(&r);
            al[i].lin = 0;
        }
}

void *dos_map(DWORD phys, DWORD size)
{
    struct dos_r r = { 0x0800, phys >> 16, phys & 0xFFFF, 0, size >> 16, size & 0xFFFF };

    return dos_dpmi(&r) ? NULL : (void *)(r.b << 16 | (r.c & 0xFFFF));
}

void *dos_low(DWORD bytes, WORD *seg)
{
    struct dos_r r = { 0x0100, (bytes + 15) >> 4, 0, 0, 0, 0 };

    if (dos_dpmi(&r))
        return NULL;
    *seg = (WORD)r.a;
    return (void *)((r.a & 0xFFFF) << 4);
}

static DWORD sel_base(DWORD sel)
{
    struct dos_r r = { 0x0006, sel & 0xFFFF, 0, 0, 0, 0 };

    return dos_dpmi(&r) ? 0 : r.c << 16 | (r.d & 0xFFFF);
}

static DWORD psp_base(void)
{
    DWORD psp = 0;

    __asm__ __volatile__("movb $0x62, %%ah; int $0x21" : "=b"(psp) : : "eax", "cc", "memory");
    return sel_base(psp);
}

/* Reszta wiersza poleceń, bez nazwy programu, jeśli uruchomił go DOS4GW.EXE. */
const char *dos_cmdline(void)
{
    static char b[128];
    const BYTE *s = (const BYTE *)psp_base();
    int i;

    for (i = 0; s && i < s[0x80] && i < 127; i++)
        b[i] = (char)s[0x81 + i];
    b[i] = 0;
    return b;
}

/* Środowisko programu: PSP (INT 21h, 62h) ma je pod 2Ch jako selektor. */
const char *dos_env(const char *name)
{
    static const char *env;
    const char *p;

    if (!env) {
        DWORD psp = psp_base();

        env = psp ? (const char *)sel_base(*(WORD *)(psp + 0x2C)) : NULL;
        if (!env)
            env = "\0";
    }
    for (p = env; *p; p++) {
        const char *n = name;

        while (*n && *p == *n)
            p++, n++;
        if (!*n && *p == '=')
            return p + 1;
        while (*p)
            p++;
    }
    return NULL;
}

int dos_windows(void)
{
    struct dos_rm r;

    ZeroMemory(&r, sizeof r);
    r.eax = 0x1600;
    dos_int(0x2F, &r);
    return (BYTE)r.eax && (BYTE)r.eax != 0x80;
}

/* INT 21h na plikach; -1: błąd. DOS/4GW przyjmuje DS:EDX i ECX w całości. */
static int dosfile(DWORD ax, DWORD bx, DWORD cx, DWORD dx, DWORD *dx_out)
{
    BYTE cf;

    __asm__ __volatile__("int $0x21; setc %0" : "=m"(cf), "+a"(ax), "+b"(bx), "+c"(cx), "+d"(dx) : : "memory", "cc");
    if (dx_out)
        *dx_out = dx;
    return cf ? -1 : (int)ax;
}

/* ------------------------------------------------------------------- Win32 */

HANDLE WINAPI d_CreateFileA(LPCSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD fl, HANDLE t)
{
    int h = -1;

    (void)share; (void)sa; (void)fl; (void)t;
    if (how != CREATE_ALWAYS)
        h = dosfile(0x3D00 | (acc & GENERIC_WRITE ? 2 : 0), 0, 0, (DWORD)name, NULL);
    if (h < 0 && (how == CREATE_ALWAYS || how == OPEN_ALWAYS))
        h = dosfile(0x3C00, 0, 0, (DWORD)name, NULL);
    return h < 0 ? INVALID_HANDLE_VALUE : (HANDLE)(h & 0xFFFF);
}
IMP(CreateFileA, 28);

WINBOOL WINAPI d_CloseHandle(HANDLE h) { return dosfile(0x3E00, (DWORD)h, 0, 0, NULL) >= 0; }
IMP(CloseHandle, 4);

static WINBOOL rdwr(DWORD fn, HANDLE h, DWORD at, DWORD n, LPDWORD done)
{
    DWORD k = 0;

    while (k < n) {                             /* porcjami, jak dla DOS-a bez rozszerzeń */
        DWORD part = n - k > 0x8000 ? 0x8000 : n - k;
        int r = dosfile(fn, (DWORD)h, part, at + k, NULL);

        if (r <= 0)
            break;
        k += (DWORD)r;
        if ((DWORD)r < part)
            break;
    }
    if (done)
        *done = k;
    return fn == 0x3F00 || k == n;
}

WINBOOL WINAPI d_ReadFile(HANDLE h, LPVOID p, DWORD n, LPDWORD done, LPOVERLAPPED o)
{
    (void)o;
    return rdwr(0x3F00, h, (DWORD)p, n, done);
}
IMP(ReadFile, 20);

WINBOOL WINAPI d_WriteFile(HANDLE h, LPCVOID p, DWORD n, LPDWORD done, LPOVERLAPPED o)
{
    (void)o;
    return rdwr(0x4000, h, (DWORD)p, n, done);
}
IMP(WriteFile, 20);

DWORD WINAPI d_SetFilePointer(HANDLE h, LONG lo, PLONG hi, DWORD how)
{
    DWORD dx;
    int ax = dosfile(0x4200 | how, (DWORD)h, (DWORD)lo >> 16, (DWORD)lo & 0xFFFF, &dx);

    (void)hi;
    return ax < 0 ? INVALID_SET_FILE_POINTER : dx << 16 | (WORD)ax;
}
IMP(SetFilePointer, 16);

WINBOOL WINAPI d_FlushFileBuffers(HANDLE h) { return dosfile(0x6800, (DWORD)h, 0, 0, NULL) >= 0; }
IMP(FlushFileBuffers, 4);

/* Jeden plik INI, wczytany przy pierwszym pytaniu. */
UINT WINAPI d_GetPrivateProfileIntA(LPCSTR sec, LPCSTR key, INT def, LPCSTR file)
{
    static char ini[4097];
    static int got;
    const char *p = ini;
    int in = 0, i, v, neg;

    if (!got) {
        HANDLE h = d_CreateFileA(file, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        DWORD n = 0;

        got = 1;
        if (h != INVALID_HANDLE_VALUE) {
            d_ReadFile(h, ini, sizeof ini - 1, &n, NULL);
            d_CloseHandle(h);
        }
        ini[n] = 0;
    }
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (*p == '[') {
            for (i = 0, p++; sec[i] && (p[i] | 32) == (sec[i] | 32); i++)
                ;
            in = !sec[i] && p[i] == ']';
        } else if (in) {
            for (i = 0; key[i] && (p[i] | 32) == (key[i] | 32); i++)
                ;
            if (!key[i]) {
                for (p += i; *p == ' '; p++)
                    ;
                if (*p == '=') {
                    for (p++; *p == ' '; p++)
                        ;
                    neg = *p == '-';
                    for (v = 0, p += neg; *p >= '0' && *p <= '9'; p++)
                        v = v * 10 + (*p - '0');
                    return (UINT)(neg ? -v : v);
                }
            }
        }
        while (*p && *p != '\n')
            p++;
    }
    return (UINT)def;
}
IMP(GetPrivateProfileIntA, 16);

WINBOOL WINAPI d_WritePrivateProfileStringA(LPCSTR a, LPCSTR b, LPCSTR c, LPCSTR d)
{
    (void)a; (void)b; (void)c; (void)d;
    return FALSE;
}
IMP(WritePrivateProfileStringA, 16);

DWORD WINAPI d_GetTickCount(void)
{
    unsigned long long per = tgl_cyc_ms();

    return per ? (DWORD)(tgl_tsc() / per) : 0;
}
IMP(GetTickCount, 0);

LPVOID WINAPI d_VirtualAlloc(LPVOID at, SIZE_T n, DWORD type, DWORD prot)
{
    (void)at; (void)type; (void)prot;
    return dos_alloc(n);
}
IMP(VirtualAlloc, 16);

WINBOOL WINAPI d_VirtualFree(LPVOID p, SIZE_T n, DWORD type)
{
    (void)n; (void)type;
    dos_free(p);
    return TRUE;
}
IMP(VirtualFree, 12);

DWORD WINAPI d_GetEnvironmentVariableA(LPCSTR name, LPSTR b, DWORD n)
{
    const char *v = dos_env(name);
    DWORD k = 0;

    if (!v)
        return 0;
    while (v[k])
        k++;
    if (k >= n)
        return k + 1;
    memcpy(b, v, k + 1);
    return k;
}
IMP(GetEnvironmentVariableA, 12);

INT WINAPI d_lstrlenA(LPCSTR s)
{
    int n = 0;

    while (s && s[n])
        n++;
    return n;
}
IMP(lstrlenA, 4);

LPSTR WINAPI d_lstrcpyA(LPSTR d, LPCSTR s) { return memcpy(d, s, (size_t)d_lstrlenA(s) + 1); }
IMP(lstrcpyA, 8);

/* Tyle z wsprintf, ile używają nasze komunikaty: %d %i %u %x %X %s %c %p %%, szerokość, precyzja, 0, -, l, h. */
INT WINAPI d_wvsprintfA(LPSTR o, LPCSTR f, va_list ap)
{
    char *p = o, num[12];
    const char *s;

    while (*f && p - o < 1000) {
        int zero = 0, left = 0, width = 0, prec = -1, n, neg = 0;
        DWORD v;

        if (*f != '%' || *++f == '%') {
            *p++ = *f++;
            continue;
        }
        for (; *f == '0' || *f == '-'; f++)
            *f == '0' ? (zero = 1) : (left = 1);
        for (; *f >= '0' && *f <= '9'; f++)
            width = width * 10 + (*f - '0');
        if (*f == '.')
            for (prec = 0, f++; *f >= '0' && *f <= '9'; f++)
                prec = prec * 10 + (*f - '0');
        while (*f == 'l' || *f == 'h')
            f++;
        if (!*f)
            break;
        if (*f == 's') {
            s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            for (n = 0; s[n] && (prec < 0 || n < prec); n++)
                ;
        } else if (*f == 'c') {
            num[0] = (char)va_arg(ap, int);
            s = num;
            n = 1;
        } else {
            DWORD base = *f == 'x' || *f == 'X' || *f == 'p' ? 16 : 10;

            v = va_arg(ap, DWORD);
            if ((*f == 'd' || *f == 'i') && (int)v < 0) {
                neg = 1;
                v = -v;
            }
            n = 0;
            do
                num[sizeof num - ++n] = (*f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base];
            while (v /= base);
            if (neg && zero) {
                *p++ = '-';
                width--;
            } else if (neg) {
                num[sizeof num - ++n] = '-';
            }
            s = num + sizeof num - n;
        }
        f++;
        if (n > 1000 - (p - o))
            n = (int)(1000 - (p - o));
        for (width = width > 60 ? 60 : width; !left && width > n; width--)
            *p++ = zero ? '0' : ' ';
        memcpy(p, s, (size_t)n);
        p += n;
        for (; left && width > n; width--)
            *p++ = ' ';
    }
    *p = 0;
    return (INT)(p - o);
}
IMP(wvsprintfA, 12);

void WINAPI d_ExitProcess(UINT code)
{
    __asm__ __volatile__("int $0x21" : : "a"(0x4C00 | (code & 0xFF)));
    for (;;)
        ;
}
IMP(ExitProcess, 4);

WINBOOL WINAPI d_DisableThreadLibraryCalls(HMODULE m) { (void)m; return TRUE; }
IMP(DisableThreadLibraryCalls, 4);
HMODULE WINAPI d_LoadLibraryA(LPCSTR n) { (void)n; return NULL; }
IMP(LoadLibraryA, 4);
WINBOOL WINAPI d_FreeLibrary(HMODULE m) { (void)m; return TRUE; }
IMP(FreeLibrary, 4);
FARPROC WINAPI d_GetProcAddress(HMODULE m, LPCSTR n) { (void)m; (void)n; return NULL; }
IMP(GetProcAddress, 8);

/* api.c pyta tak o kartę: w Windows o blok naszego HAL-a, tu o sam układ. */
HANDLE WINAPI d_OpenFileMappingA(DWORD acc, WINBOOL inh, LPCSTR n)
{
    (void)acc; (void)inh; (void)n;
    return dos_probe() ? (HANDLE)0xFFFF : NULL;
}
IMP(OpenFileMappingA, 12);
