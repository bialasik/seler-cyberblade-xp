/* Wspólny stan celu 64x64 RGB565 dla GEOPROBE i VBTRACE. */
#define PROBE_SIDE 64
#include "agplist.h"

#define FMT 0xffc3e020u
#define TRI 0xffe88081u
#define VB 0x10000u
#define GREEN 0xff00ff00u

static DWORD bits(float value)
{
    union { DWORD u; float f; } v;
    v.f = value;
    return v.u;
}

static volatile WORD *line(unsigned y)
{
    return (volatile WORD *)((BYTE *)target.lpSurface + target.lPitch * y);
}

static DWORD *setup(DWORD *p)
{
#define SET(r,v) do { *p++ = REG(r); *p++ = (v); } while (0)
    SET(0x2c00, 0x10);
    SET(0x2c04, 0x028401c0);
    SET(0x2c2c, 0x70000000);
    SET(0x2c30, 0);
    SET(0x2c34, 0xe0000000);
    SET(0x2c38, 0);
    SET(0x2c3c, 0x41000000);
    SET(0x2c50, target_off);
    SET(0x2c54, 0x0c110000 | target.lPitch);
    SET(0x2c80, 0x8000 | PROBE_SIDE);
    SET(0x2c84, 0x20000000 | PROBE_SIDE);
    SET(0x2c94, 0xffffffff);
#undef SET
    return p;
}
