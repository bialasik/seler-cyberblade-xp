/* Obrazy testów w jednym pliku (CT.IMG, czyta go imgcmp.py): "IM", nazwa testu (8 bajtów), klatka, szerokość,
 * wysokość, bajtów danych; dane słowami: 0x8000 | n i jeden piksel (powtórzenie) albo n i n pikseli. */
#ifndef IMGPACK_H
#define IMGPACK_H
#include <windows.h>

/* pk: miejsce na 2 * w * h słów */
static void img_write(HANDLE f, const char *name, int frame, int w, int h, const WORD *px, WORD *pk)
{
    struct { WORD m; char test[8]; WORD frame, w, h; DWORD bytes; } __attribute__((packed)) hd;
    int n = w * h, i, k = 0;
    DWORD got;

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
    lstrcpynA(hd.test, name, sizeof hd.test);
    hd.frame = (WORD)frame;
    hd.w = (WORD)w;
    hd.h = (WORD)h;
    hd.bytes = (DWORD)k * 2;
    WriteFile(f, &hd, sizeof hd, &got, NULL);
    WriteFile(f, pk, hd.bytes, &got, NULL);
}
#endif
