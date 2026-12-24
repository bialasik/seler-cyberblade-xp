/*
 * To, czego gl/hw.c oczekuje od biblioteki, do której jest dołączony.
 *
 * gl/hw.c (dostęp do układu, listy, właściciel silnika) kompilujemy bez zmian. Bufor list ma jeden
 * właściciel na cały system (blok "TridGlListOwner"), wspólny z ICD OpenGL.
 */
#include "g2.h"
#include <stdarg.h>
#include "../gl/cpuprof.h"

struct tgl_cfg tgl_cfg;
unsigned long long cpx_t[CPX_N];
DWORD cpx_n[CPX_N];

/* Odroczone tło, sortowanie grup, liczniki pokrycia: tylko w ICD. */
void hwtri_bg_flush(int close) { (void)close; }
void hwtri_front_flush(void) {}
void hwtri_front_discard(void) {}
void hwtri_zskip_frame(void) {}
void hwtri_zskip_log(void) {}
void coverage_frame(DWORD c) { (void)c; }
void coverage_log(void) {}

/* Okno otwiera tryb ekranu przed układem, więc sterownik już działa. */
int  tgl_dd_acquire(void) { return 1; }
void tgl_dd_release(void) {}
void tgl_surf_flip_off(void) {}         /* początek obrazu przywraca g2_win_close */

static HANDLE logf = INVALID_HANDLE_VALUE;

void g2_log_open(void)
{
    if (!g2_cfg.log || logf != INVALID_HANDLE_VALUE)
        return;
    logf = CreateFileA(G2_LOG, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (logf == INVALID_HANDLE_VALUE)   /* gra ma w pamięci obie biblioteki, 2.x i 3.x */
        logf = CreateFileA(G2_LOG2, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
}

void g2_log_close(void)
{
    if (logf != INVALID_HANDLE_VALUE)
        CloseHandle(logf);
    logf = INVALID_HANDLE_VALUE;
}

static void vlog(const char *fmt, va_list ap)
{
    G2_BIG char b[1040];                       /* wvsprintf pisze najwyżej 1024 znaki */
    DWORD n;

    if (logf == INVALID_HANDLE_VALUE)
        return;
    n = (DWORD)wvsprintfA(b, fmt, ap);
    b[n++] = '\r';
    b[n++] = '\n';
    WriteFile(logf, b, n, &n, NULL);
}

void tgl_log(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vlog(fmt, ap);
    va_end(ap);
    /* gl/hw.c zostaje bez zmian: o przekroczonym limicie listy mówi tylko tym komunikatem */
    if (lstrlenA(fmt) > 13 && !memcmp(fmt, "hw: lista nie", 13)) {
        g2_hang();
        if (logf != INVALID_HANDLE_VALUE)
            FlushFileBuffers(logf);     /* przetrwa wyłączenie komputera */
    }
}

void g2_once(int id, const char *fmt, ...)
{
    static BYTE seen[64];
    va_list ap;

    if (seen[id & 63])
        return;
    seen[id & 63] = 1;
    va_start(ap, fmt);
    vlog(fmt, ap);
    va_end(ap);
}
