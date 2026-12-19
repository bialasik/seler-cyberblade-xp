#include <assert.h>
#include "../../../gl/alphaclip.h"

int main(void)
{
    struct alpha_bounds mask = {{0,0,0,0,.25f,.25f,.25f,.25f},16,0};
    float p[2][SQ_MAXV][SQ_N] = {
        {{0,0,0,1,0,0}, {1,0,0,1,1,0}, {1,1,0,1,1,1}, {0,1,0,1,0,1}}
    };
    const float *o[2][SQ_MAXV] = {{p[0][0],p[0][1],p[0][2],p[0][3]}};
    int i, cur = 0, n = 4;
    float area = 0;
    for (i = 0; i < 8; i++) {
        n = tex_clip_plane(i,&mask,n,p[cur],o[cur],p[!cur],o[!cur]);
        assert(n == (i < 4 ? 4 : i+1));
        cur = !cur;
    }
    for (i = 0; i < n; i++) {
        const float *a = p[cur][i], *b = p[cur][(i+1)%n];
        assert(!o[cur][i]);
        area += a[0]*b[1] - a[1]*b[0];
    }
    assert(area == 1.75f);
    /* Ta sama krawędź z obu stron. Trzeci wierzchołek na linii cięcia. */
    {
        float a[][SQ_N] = {{133.7f,25,0,.81f,-.2f,.3f},{-84,45,0,1.3f,.33f,.2f},{0,0,0,1,0,0}};
        float b[SQ_MAXV][SQ_N];
        const float *in[] = {a[0],a[1],a[2]}, *out[SQ_MAXV];
        assert(tex_clip_plane(0,NULL,3,a,in,b,out) == 3);
        assert(!out[0] && out[1] == a[1] && out[2] == a[2]);
        memcpy(p[0][0],a[1],sizeof a[0]);
        memcpy(p[0][1],a[0],sizeof a[0]);
        memcpy(p[0][2],a[2],sizeof a[0]);
        assert(tex_clip_plane(0,NULL,3,p[0],in,p[1],out) == 3);
        assert(!memcmp(b[0],p[1][1],sizeof b[0]));
    }
    return 0;
}
