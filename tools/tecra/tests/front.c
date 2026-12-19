/* Na hoście: cc -std=c99 tools/tecra/tests/front.c -o /tmp/front && /tmp/front */
#include <assert.h>
#include "../../../gl/front.h"

static unsigned seed = 42;

static unsigned sample(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 24;
}

int main(void)
{
    struct front_box b[FRONT_MAX] = {
        {{0, 0, .7f}, {64, 64, .9f}, 0, 1},
        {{0, 0, .5f}, {64, 64, .6f}, 1, 2},
        {{0, 0, .4f}, {64, 64, .50001f}, 2, 3}
    };
    unsigned out[FRONT_MAX], n, j, k;

    assert(!front_disjoint(&b[1], &b[2]));
    assert(front_disjoint(&b[0], &b[2]));
    assert(front_order(b, 3, out) == 2);
    assert(out[0] == 1 && out[1] == 2 && out[2] == 0);
    b[2].lo[0] = 67;
    b[2].hi[0] = 68;
    assert(front_order(b, 3, out) == 2);
    assert(out[0] == 2 && out[1] == 1 && out[2] == 0);

    for (n = 0; n <= FRONT_MAX; n++) {
        unsigned seen[FRONT_MAX] = {0};
        for (j = 0; j < n; j++) {
            for (k = 0; k < 3; k++) {
                float scale = k == 2 ? .002f : 1;
                b[j].lo[k] = sample() * scale;
                b[j].hi[k] = b[j].lo[k] + sample() * .5f * scale;
            }
        }
        front_order(b, n, out);
        for (j = 0; j < n; j++) {
            assert(out[j] < n && !seen[out[j]]);
            seen[out[j]] = 1;
            for (k = 0; k < j; k++)
                if (out[k] > out[j])
                    assert(front_disjoint(&b[out[k]], &b[out[j]]));
        }
    }
    return 0;
}
