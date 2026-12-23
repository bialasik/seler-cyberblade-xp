/*
 * glide.dll: interfejs Glide 2.1.1 dla najstarszych gier na Voodoo 1 (docs-pl/43, etap V6).
 *
 * Od Glide 2.4 różni go dziesięć funkcji: otwieranie ekranu, przełącznik obrazu między kartą graficzną a Voodoo
 * i dostęp do obrazu przez stały wskaźnik. Struktury i stałe są te same, więc resztę glide1.def bierze z plików 2.x.
 * Według podręczników Glide 2.1.1.
 */
#include "g2.h"
#include <string.h>

/* Wiersz ma zawsze 1024 piksele, w zapisie 16- albo 32-bitowym. Wskaźnik do zapisu jest jeden na cały czas:
 * wskazuje bufor z lfb.c, który trafia na ekran przy grLfbEnd. Do odczytu służy osobna kopia. */
static struct {
    GrLfbWriteMode_t mode;
    GrOriginLocation_t origin;
    GrBuffer_t wbuf, rbuf;
    BYTE bypass, begun, locked;
    BYTE keep_w, keep_r;                /* wskaźnik wzięty przed grLfbBegin: każde Begin otwiera go od nowa */
    void *wptr;
    BYTE *rd;
} l1;

static void unlock(void)
{
    if (l1.locked)
        grLfbUnlock(GR_LFB_WRITE_ONLY, l1.wbuf);
    l1.locked = 0;
}

static void *lockw(void)
{
    GrLfbInfo_t i;

    unlock();
    i.size = sizeof i;
    if (grLfbLock(GR_LFB_WRITE_ONLY, l1.wbuf, l1.mode, l1.origin, !l1.bypass, &i)) {
        l1.locked = 1;
        l1.wptr = i.lfbPtr;
    }
    return l1.wptr;
}

static void relock(void)
{
    if (l1.locked)
        lockw();
}

static void *readback(void)
{
    BYTE org = g2.s.origin;

    if (!l1.rd)
        l1.rd = VirtualAlloc(NULL, 2048 * 1024, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (l1.rd && g2.open) {
        g2.s.origin = (BYTE)l1.origin;
        grLfbReadRegion(l1.rbuf, 0, 0, (FxU32)g2.w, (FxU32)g2.h, 2048, l1.rd);
        g2.s.origin = org;
    }
    return l1.rd;
}

FX_ENTRY(FxBool) g1_SstOpen(GrScreenResolution_t res, GrScreenRefresh_t refresh, GrColorFormat_t cfmt,
                            GrOriginLocation_t origin, FxI32 smoothing, int ncol)
{
    BYTE *rd = l1.rd;

    (void)smoothing;
    ZeroMemory(&l1, sizeof l1);
    l1.rd = rd;
    l1.origin = GR_ORIGIN_UPPER_LEFT;
    l1.wbuf = l1.rbuf = GR_BUFFER_BACKBUFFER;
    g2.v1 = 1;
    if (!grSstWinOpen(0, res, refresh, cfmt, origin, ncol, 1))
        return FXFALSE;
    grLfbWriteColorFormat(cfmt);
    return FXTRUE;
}

/* 0: obraz karty graficznej, 1: obraz Voodoo. Gry pokazują tak swoje menu i okna Windows. */
FX_ENTRY(void) g1_SstPassthruMode(FxI32 mode) { g2_win_passthru(mode != 0); }

FX_ENTRY(void) g1_LfbBegin(void)
{
    l1.begun = 1;
    if (l1.keep_r)
        readback();
    if (l1.keep_w)
        lockw();
}

FX_ENTRY(void) g1_LfbEnd(void)
{
    unlock();
    l1.begun = 0;
}

FX_ENTRY(void *) g1_LfbGetWritePtr(GrBuffer_t buffer)
{
    if (l1.locked && l1.wbuf == buffer)
        return l1.wptr;
    unlock();
    l1.wbuf = buffer;
    lockw();
    if (!l1.begun) {
        unlock();
        l1.keep_w = 1;
    }
    return l1.wptr;
}

FX_ENTRY(const FxU32 *) g1_LfbGetReadPtr(GrBuffer_t buffer)
{
    l1.rbuf = buffer;
    if (!l1.begun)
        l1.keep_r = 1;
    return readback();
}

FX_ENTRY(void) g1_LfbWriteMode(GrLfbWriteMode_t mode)
{
    if (l1.mode == mode)
        return;
    unlock();
    l1.mode = mode;
    if (l1.begun && l1.wptr)
        lockw();
}

FX_ENTRY(void) g1_LfbBypassMode(FxI32 mode)
{
    BYTE on = mode != 0;

    if (l1.bypass == on)
        return;
    l1.bypass = on;
    relock();
}

FX_ENTRY(void) g1_LfbOrigin(GrOriginLocation_t origin)
{
    if (l1.origin == origin)
        return;
    l1.origin = origin;
    relock();
}

/* Bufor, format i początek z ostatnich ustawień LFB. */
FX_ENTRY(FxBool) g1_FbWriteRegion(int x, int y, int w, int h, const void *src, const int stride)
{
    int was = l1.locked;
    FxBool r;

    unlock();
    r = g2_lfb_region(l1.wbuf, (FxU32)x, (FxU32)y, l1.mode, l1.origin, (FxU32)w, (FxU32)h, !l1.bypass, stride, src);
    if (was)
        lockw();
    return r;
}

FX_ENTRY(FxBool) g1_FbReadRegion(int x, int y, int w, int h, void *dst, const int stride)
{
    BYTE org = g2.s.origin;
    FxBool r;

    g2.s.origin = (BYTE)l1.origin;
    r = grLfbReadRegion(l1.rbuf, (FxU32)x, (FxU32)y, (FxU32)w, (FxU32)h, (FxU32)stride, dst);
    g2.s.origin = org;
    return r;
}

FX_ENTRY(void) g1_Splash(void) {}
FX_ENTRY(void) g1_GlideGetVersion(char version[80]) { lstrcpyA(version, "Glide Version 2.1.1"); }
