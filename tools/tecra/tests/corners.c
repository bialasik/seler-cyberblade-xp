/* Test na hoście: cc -std=c99 tools/tecra/tests/corners.c -o /tmp/corners && /tmp/corners */
#include <assert.h>
#include <math.h>
#include "../../../gl/corners.h"

int main(void)
{
    struct corners m;
    unsigned short src[32][36];
    float a[7] = {0, 0, 0, 1, 0, 0, 0};
    float b[7] = {128, 0, 0, 1, 0, 1, 0};
    float c[7] = {0, 128, 0, 1, 0, 0, 1};
    int x, y;

    assert(corners_fraction(0, 0, 0) == 0);
    assert(corners_fraction(1, 1, 1) == 1);
    assert(corners_fraction(-1, -1, 1) == 0.25f);
    assert(corners_fraction(1, -1, 1) == 0.75f);
    assert(corners_fraction(0, 1, -1) == 0.5f);
    /* Kwadrat przycięty przy x+y=10. Wypełniony padding sprawdza krok wiersza. */
    for (y = 0; y < 32; y++)
        for (x = 0; x < 36; x++) {
            int dx = x < 16 ? x : 31-x;
            int dy = y < 16 ? y : 31-y;
            src[y][x] = x >= 32 || dx + dy >= 10 ? 0x1000 : 0x0fff;
        }
    corners_scan(&m, 32, 36, src[0]);
    assert(m.border);
    for (x = 0; x < 4; x++)
        assert(m.cut[x] == 0.25f);
    /* Kwadrat bez czterech trójkątów o przyprostokątnych 1/4. */
    assert(fabsf(corners_estimate(&m, a, b, c, 16384) - 0.125f) < 1e-6f);
    assert(fabsf(corners_estimate(&m, b, a, c, -16384) - 0.125f) < 1e-6f);
    a[3] = 2;
    assert(corners_estimate(&m, a, b, c, 16384) < 0);
    a[3] = 1;
    b[5] = 1.01f;
    assert(corners_estimate(&m, a, b, c, 16384) < 0);
    b[5] = 1;
    b[0] = 32;
    assert(corners_estimate(&m, a, b, c, 4096) < 0);
    src[0][0] = 0x1000;
    corners_scan(&m, 32, 36, src[0]);
    assert(m.cut[0] == 0);
    return 0;
}
