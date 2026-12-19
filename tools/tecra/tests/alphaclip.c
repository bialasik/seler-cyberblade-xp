#include <assert.h>
#include "../../../gl/alphaclip.h"

int main(void)
{
    struct alpha_bounds b;
    unsigned short src[64][70] = {{0}};
    float a[] = {0, 0, .5f, 1, 0, 0, 0};
    float c[] = {0, 256, .5f, 1, 0, 0, 1};
    float d[] = {256, 0, .5f, 1, 0, 1, 0};
    int i, j;
    alpha_scan(&b, 64, 70, src[0]);
    assert(!b.side);
    src[28][26] = 0x1000;
    alpha_scan(&b, 64, 70, src[0]);
    assert(b.side == 64 && !b.border && alpha_out(&b,a) > 0);
    for (i = 0; i <= 16; i++) {
        for (j = 0; j <= 16; j++) {
            a[5] = (25.5f + i/8.f)/64;
            a[6] = (27.5f + j/8.f)/64;
            assert(!alpha_out(&b, a));
        }
    }
    a[5] = -1;
    assert(alpha_out(&b, a) == -1);
    a[5] = a[6] = 0;
    assert(alpha_base(a,d,c,65536,64));
    d[3] = 1.1f;
    assert(alpha_base(a,d,c,65536,64));
    d[3] = 4;
    assert(!alpha_base(a,d,c,65536,64));
    d[3] = 1;
    d[0] = 8;
    assert(!alpha_base(a,d,c,2048,64));
    src[0][31] = 0xffff;
    alpha_scan(&b,64,70,src[0]);
    assert(b.border);
    /* Nawet najmniejsza niezerowa składowa RGB musi pozostać widoczna.
     * Czarna ramka z pełną alfą w ARGB4444 nie powiększa obrysu. */
    {
        unsigned short light[16][16] = {{0}};
        int x, y;
        light[0][0] = 0xf000;
        for (y = 1; y < 15; y++) for (x = 1; x < 15; x++) {
            if ((2*x-15)*(2*x-15)+(2*y-15)*(2*y-15) < 169)
                light[y][x] = 1;
        }
        tex_bounds_scan(&b,16,16,light[0],0x0fff);
        assert(b.side == 16 && !b.border);
        a[5] = a[6] = 0;
        assert(bounds_out(&b,a) & 16);
        a[5] = -1;
        assert(bounds_out(&b,a) & 1);
        for (y = 1; y < 15; y++) for (x = 1; x < 15; x++) {
            if (!light[y][x]) continue;
            for (i = -1; i <= 1; i+=2) for (j = -1; j <= 1; j+=2) {
                a[5] = (x+.5f+i)/16;
                a[6] = (y+.5f+j)/16;
                assert(!bounds_out(&b,a));
            }
        }
        tex_bounds_scan(&b,16,16,light[0],0xffff);
        assert(b.border);
    }
    return 0;
}
