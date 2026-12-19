#include <assert.h>
#include "../../../gl/texlayout.h"

int main(void)
{
    struct hwtex_info t;
    unsigned x, y, i;
    for (x = 0; x < HWTEX_MAXLEV; x++) {
        for (y = 0; y < HWTEX_MAXLEV; y++) {
            for (i = 0; i < HWTEX_MAXLEV; i++) {
                unsigned lx = x > i ? x-i : 0, ly = y > i ? y-i : 0;
                unsigned w = 1u << lx, h = 1u << ly;
                tex_set_level(&t, i, 128*i, 4*w, w, h);
                assert(t.wd[i] == ((lx << 12) | w));
                assert(t.ht[i] == ((ly << 12) | h));
                assert(t.off[i] == 128*i && t.pitch[i] == (4*w & 8191u));
                assert(t.lw == x && t.lh == y);
                assert(t.scale == (((x ? 4096u >> x : 1024u) << 16) | (y ? 4096u >> y : 4u)));
            }
        }
    }
    tex_set_level(&t, 0, 0x123400, 256, 64, 32);
    assert(t.off[0] == 0x123400 && t.pitch[0] == 256 && t.scale == 0x400080);
    return 0;
}
