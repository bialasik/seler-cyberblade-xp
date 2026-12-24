/*
 * Układ z osobnego wątku albo procesu, gdy lista komend stanęła: stan i reset silnika (kolejność z docs/03, jak
 * glide/hang.c). Bez Win16Mutex, USER i GDI, bo zatrzymany program może tę blokadę trzymać. Dla gltexcp.c i gpuwd.c.
 */
#ifndef GPURESET_H
#define GPURESET_H

#include "../../../hal/tridicd.h"

static const TRIDICD *gpu;              /* blok naszego HAL-a: adresy MMIO i struktury sterownika */

/* 0: blok jeszcze nie istnieje (HAL zakłada go przy pierwszym użyciu DirectDraw po starcie Windows). */
static int gpu_open(void)
{
    HANDLE m = OpenFileMappingA(FILE_MAP_READ, FALSE, TRIDICD_NAME);

    if (!m)
        return 0;
    gpu = (const TRIDICD *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m);
    if (gpu && gpu->magic == TRIDICD_MAGIC && gpu->mmio && gpu->g_flat)
        return 1;
    if (gpu)
        UnmapViewOfFile((LPCVOID)gpu);
    gpu = NULL;
    return 0;
}

static DWORD gpu_rd(DWORD reg)
{
    return *(volatile DWORD *)(gpu->mmio + reg);
}

static void gpu_wr(DWORD reg, DWORD v)
{
    *(volatile DWORD *)(gpu->mmio + reg) = v;
}

static int gpu_idle(void)
{
    return !(gpu_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY) && !(gpu_rd(TRIDICD_R_STATUS) & TRIDICD_ST_QUEUED)
        && (gpu_rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE;
}

/* 1: przez 100 ms ciągłego odczytu układ ani razu nie był wolny i nic się w nim nie zmieniło, czyli stoi. Reguła jak
 * stuck() w gl/hang.c; pracujący układ kończy sprawdzenie po najwyżej kilku ms. */
static __inline__ int gpu_stuck(void)
{
    DWORD v = gpu_rd(TRIDICD_R_ENGINE), q = gpu_rd(TRIDICD_R_STATUS), t0 = GetTickCount(), n = 0;
    int chg = 0;

    do {
        DWORD w = gpu_rd(TRIDICD_R_ENGINE), z = gpu_rd(TRIDICD_R_STATUS);

        chg += ((w ^ v) & TRIDICD_ENG_WORK) || z != q;
        if (w == TRIDICD_ENG_OFF || chg >= 4 || gpu_idle())
            return 0;
        v = w;
        q = z;
    } while (++n < 20000 || GetTickCount() - t0 < 100);
    return 1;
}

/* Windows w tle albo pamięć VGA u DOS-a: układu nie ruszać. */
static int gpu_lost(void)
{
    return (*(volatile DWORD *)(gpu->g_flat + TRIDICD_G_FLAGS56) & TRIDICD_F56_LOST) != 0;
}

static void gpu_crtc(BYTE idx, BYTE v)
{
    if (*(volatile DWORD *)(gpu->g_flat + 0x62) & 0x04000000u) {   /* lustro portów VGA w MMIO */
        *(volatile BYTE *)(gpu->mmio + 0x3D4) = idx;
        *(volatile BYTE *)(gpu->mmio + 0x3D5) = v;
        return;
    }
    __asm__ __volatile__("outb %0, %1" : : "a"(idx), "Nd"((WORD)0x3D4));
    __asm__ __volatile__("outb %0, %1" : : "a"(v), "Nd"((WORD)0x3D5));
}

/* Jeden reset. 1: układ wolny. Wołać dwa razy z przerwą 2 ms: po jednym resztka starej listy potrafi
 * zatrzymać układ jeszcze raz (docs/43). */
static int gpu_reset(void)
{
    static const DWORD par[5] = { 1, 0x00830097u, 0x0087009Fu, 0x00BF0003u, 0xF00B6C1Bu };  /* 0x2F40–0x2F50 */
    volatile BYTE *busy = (volatile BYTE *)(gpu->g_flat + TRIDICD_G_BUSY);
    BYTE bus = *(volatile BYTE *)(gpu->mmio + 0x2126), held = *busy;
    int i, ok;
    LONGLONG t0;

    if (!held)
        *busy = 0xFF;
    gpu_crtc(0x3A, 0x34);
    gpu_crtc(0x3A, 0x30);
    gpu_crtc(0x36, 0x98);
    gpu_crtc(0x36, 0x98);
    gpu_crtc(0x3A, 0x34);
    gpu_crtc(0x3A, 0x30);
    for (i = 0; i < 5; i++) {
        gpu_wr(0x2FFC, 0x46455858u);    /* klucz rejestrów ukrytych, przed każdym zapisem */
        gpu_wr(0x2FFC, 0x41584998u);
        gpu_wr(0x2F40 + 4 * (DWORD)i, par[i]);
    }
    *(volatile BYTE *)(gpu->mmio + 0x2126) = bus;
    for (t0 = now(), ok = 0; ok < 3 && us(now() - t0) < 200000;)
        ok = gpu_idle() ? ok + 1 : 0;
    if (!held)
        *busy = 0;
    return ok == 3;
}

#endif
