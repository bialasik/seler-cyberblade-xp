/* glide2x.ovl: czego wspólne pliki oczekują jeszcze od biblioteki, a w DOS-ie nie ma sensu. */
#include "dos.h"
#include "../hang.h"

int g2_visible(int fixed) { (void)fixed; return 1; }        /* wybór silnika należy do gry i jej plików */
void g2_replay(int count, int mode) { (void)count; (void)mode; }

/* ../hang.c: strażnikiem jest osobny wątek, którego tu nie ma; zawieszenie zauważa samo czekanie w hw.c. */
#define STUB(ret, name, n, args) ret WINAPI d_##name args; \
    __asm__(".data\n\t.globl __imp__" #name "@" #n "\n\t.p2align 2\n__imp__" #name "@" #n ": .long _d_" #name "@" #n "\n\t.text")
STUB(LPVOID, MapViewOfFile, 20, (HANDLE, DWORD, DWORD, DWORD, SIZE_T));
STUB(HANDLE, CreateEventA, 16, (LPSECURITY_ATTRIBUTES, WINBOOL, WINBOOL, LPCSTR));
STUB(HANDLE, CreateThread, 24, (LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD));
STUB(WINBOOL, SetThreadPriority, 8, (HANDLE, int));
STUB(WINBOOL, SetEvent, 4, (HANDLE));
STUB(DWORD, WaitForSingleObject, 8, (HANDLE, DWORD));
STUB(void, Sleep, 4, (DWORD));

HANDLE WINAPI d_CreateEventA(LPSECURITY_ATTRIBUTES a, WINBOOL m, WINBOOL s, LPCSTR n)
{
    (void)a; (void)m; (void)s; (void)n;
    return NULL;
}
HANDLE WINAPI d_CreateThread(LPSECURITY_ATTRIBUTES a, SIZE_T n, LPTHREAD_START_ROUTINE f, LPVOID p, DWORD fl, LPDWORD id)
{
    (void)a; (void)n; (void)f; (void)p; (void)fl; (void)id;
    return NULL;
}
WINBOOL WINAPI d_SetThreadPriority(HANDLE h, int p) { (void)h; (void)p; return FALSE; }
WINBOOL WINAPI d_SetEvent(HANDLE h) { (void)h; return FALSE; }
DWORD WINAPI d_WaitForSingleObject(HANDLE h, DWORD ms) { (void)h; (void)ms; return WAIT_FAILED; }
void WINAPI d_Sleep(DWORD ms)
{
    unsigned long long t0 = tgl_tsc(), lim = tgl_cyc_ms() * ms;

    while (tgl_tsc() - t0 < lim)
        ;
}
