#include <assert.h>
#include "../../../gl/overdraw.h"
int main(void) {
    struct od_grid g;
    struct od_stats s={0};
    float a[]={-1,-1,.75f,1,0,.5f,.5f},b[]={32,-1,.75f,1,0,.5f,.5f},c[]={-1,32,.75f,1,0,.5f,.5f};
    unsigned short t[4]={0};
    struct od_alpha alpha={t,2,2,2};
    od_reset(&g,0);
    od_clear(&g,&s,0,0,32,32,0,1,65535);
    od_clear(&g,&s,0,0,16,16,0,1,65535);
    assert(s.again==1 && s.depth==1280);
#define TRI(z,world,blend) do { \
    a[2] = b[2] = c[2] = z; \
    od_triangle(&g,&s,a,b,c,1089,0,0,32,32,3,world,world,blend,0,&alpha); \
} while (0)
    TRI(.75f,1,0);
    TRI(.25f,1,0);
    TRI(.5f,1,0);
    TRI(.25f,1,0);
    assert(s.world==12 && s.rejected==3 && s.replaced==3 && s.ties==3);
    TRI(.5f,0,1);
    TRI(.1f,0,1);
    assert(s.blend==6 && s.hidden==3 && s.checked==3 && s.empty==3);
    od_clear(&g,&s,0,0,2048,2048,1,1,65535);
    od_clear(&g,&s,0,0,2049,2048,1,1,65535);
    assert(s.outside==1);
    return 0;
}
