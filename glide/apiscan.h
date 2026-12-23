/*
 * Szukanie śladów Direct3D i OpenGL w plikach gry (docs-pl/43, sekcja 3). Bez Windows, żeby dało się
 * sprawdzić na Macu.
 */
#ifndef APISCAN_H
#define APISCAN_H

#include <string.h>

#define SCAN_OVERLAP 16                 /* tyle bajtów trzeba powtórzyć między kawałkami pliku */

enum { API_NONE, API_D3D, API_OPENGL };

/* Identyfikatory interfejsów z publicznego d3d.h: IDirect3D, 2, 3, 7 i urządzenie HAL. */
static const unsigned char k_iid[][16] = {
    { 0x80,0x00,0xBA,0x3B, 0x21,0x24, 0xCF,0x11, 0xA3,0x1A,0x00,0xAA,0x00,0xB9,0x33,0x56 },
    { 0xC1,0x1E,0xAE,0x6A, 0x2A,0x66, 0xD0,0x11, 0x88,0x9D,0x00,0xAA,0x00,0xBB,0xB7,0x6A },
    { 0x40,0x32,0x22,0xBB, 0x2B,0xE7, 0xD0,0x11, 0xA9,0xB4,0x00,0xAA,0x00,0xC0,0x99,0x3E },
    { 0x77,0x9E,0x04,0xF5, 0x61,0x48, 0xD2,0x11, 0xA4,0x07,0x00,0xA0,0xC9,0x06,0x29,0xA8 },
    { 0xE0,0x3D,0xE6,0x84, 0xAA,0x46, 0xCF,0x11, 0x81,0x6F,0x00,0x00,0xC0,0x20,0x15,0x6E },
};

static int scan_nocase(const unsigned char *p, const char *lower, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if ((p[i] | 0x20) != (lower[i] | 0x20))
            return 0;
    return 1;
}

/* Ślad w n bajtach od p. Napis i identyfikator mają najwyżej 16 bajtów. */
static int api_scan(const unsigned char *p, unsigned n)
{
    unsigned i, k;

    for (i = 0; i + 12 <= n; i++) {
        switch (p[i]) {
        case 'o': case 'O':
            if (scan_nocase(p + i, "opengl32", 8))      /* Quake 2 ma nazwę bez .dll */
                return API_OPENGL;
            break;
        case 'd': case 'D':             /* d3d8.dll i d3d9.dll nie mają identyfikatorów w grze */
            if (scan_nocase(p + i, "d3d8.dll", 8) || scan_nocase(p + i, "d3d9.dll", 8))
                return API_D3D;
            break;
        case 0x80: case 0xC1: case 0x40: case 0x77: case 0xE0:
            if (i + 16 > n)             /* 0x77 to także 'w' */
                break;
            if (!memcmp(p + i, "wglCreateContext", 16))
                return API_OPENGL;
            for (k = 0; k < sizeof k_iid / sizeof k_iid[0]; k++)
                if (!memcmp(p + i, k_iid[k], 16))
                    return API_D3D;
            break;
        }
    }
    return API_NONE;
}

/*
 * Pliki, których ślad nic nie mówi o grze: sterowniki 3dfx (także MiniGL), biblioteki systemu
 * i instalator DirectX leżące obok gry. Nazwa małymi literami.
 */
static int api_scan_skip(const char *name)
{
    static const char *const prefix[] = { "glide", "3dfx", "opengl32.", "glu32.", "ddraw.", "ddhelp.", "dsetup",
        "dxsetup", "directx", "dxmedia", "d3dim", "d3dramp", "d3drg", "d3dhal", "d3dmmx", "d3drm",
        "d3dxof", "d3dpmesh", "d3dref", "dplay", "setup", "unins", "unwise", "isuninst", "_isdel" };
    unsigned i, k;

    for (i = 0; i < sizeof prefix / sizeof prefix[0]; i++) {
        for (k = 0; prefix[i][k] && prefix[i][k] == name[k]; k++)
            ;
        if (!prefix[i][k])
            return 1;
    }
    return 0;
}

#endif
