// W3.0 (docs/27): model offline tła Z=1 ze śladu Z35DATA (work/order/tri.bin).
// Tło: trójkąty stanu 115 z trzema Z równymi 1. Liczy piksele tła sprawdzane
// testem Z, zapisane i później zakryte nieprzezroczystym zapisem, w kolejności
// gry, po frontsort (gl/front.h) i przy odroczeniu tła (bgdefer, W3.1).
// Rasteryzacja przybliżona jak w visibility.cpp.
//   c++ -std=c++17 -O2 tools/tecra/q3/skyz1.cpp -o skyz1 && ./skyz1 work/order/tri.bin
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "../../../gl/front.h"

namespace {
constexpr int W = 1024, H = 768;
struct Record {
    uint32_t frame, draw, state, tex, light, sx, sy;
    float v[3][3];
};
static_assert(sizeof(Record) == 64, "Z35DATA");
int depth[H][W];
unsigned char sky[H][W];
struct Stat { double tested, passed, covered, other, otherSky, frames, skyFrames, near1, steep; } st;
bool deferred;          // tło jako EQUAL na Clear, bez zapisu Z


bool isSky(const Record &r)
{
    return r.state == 115 && r.v[0][2] == 1 && r.v[1][2] == 1 && r.v[2][2] == 1;
}

void raster(const Record &r)
{
    int left = (r.sx >> 16) & 8191, top = (r.sy >> 16) & 8191;
    int right = r.sx & 8191, bottom = r.sy & 8191;
    if (r.state == 256) {
        for (int y = top; y < bottom; ++y) {
            std::fill(depth[y]+left, depth[y]+right, (int)r.tex);
            std::fill(sky[y]+left, sky[y]+right, 0);
        }
        return;
    }
    int func = (r.state >> 5) & 7;     // 2 EQUAL, 3 LEQUAL, 7 bez testu
    bool zwrite = r.state & 2, blend = r.state & 4, bg = isSky(r);
    const float *a = r.v[0], *b = r.v[1], *c = r.v[2];
    float det = (a[0]-c[0])*(b[1]-c[1]) - (a[1]-c[1])*(b[0]-c[0]);
    if (!det) return;
    auto lo = [&](int k) { return int(std::ceil(std::min({a[k],b[k],c[k]}))); };
    auto hi = [&](int k) { return 1+int(std::floor(std::max({a[k],b[k],c[k]}))); };
    left = std::max(left, lo(0));
    top = std::max(top, lo(1));
    right = std::min(right, hi(0));
    bottom = std::min(bottom, hi(1));
    for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
        float u = ((x-c[0])*(b[1]-c[1])-(y-c[1])*(b[0]-c[0]))/det;
        float v = ((y-c[1])*(a[0]-c[0])-(x-c[0])*(a[1]-c[1]))/det;
        if (u < 0 || v < 0 || u+v > 1) continue;
        int z = int((u*a[2]+v*b[2]+(1-u-v)*c[2])*65535+0.5f);
        if (bg) ++st.tested;
        if (bg && deferred) func = 2;
        if (func == 3 && z > depth[y][x]) continue;
        if (func == 2 && z != depth[y][x]) continue;
        if (bg) {
            ++st.passed;
            sky[y][x] = 1;
        } else if (!blend) {
            ++st.other;
            if (sky[y][x]) { ++st.covered; sky[y][x] = 0; }
        }
        if (zwrite && !(bg && deferred)) depth[y][x] = z;
    }
}

void run(const std::vector<Record> &data, bool sort)
{
    st = Stat{};
    bool frameSky = false;
    for (size_t i = 0; i < data.size();) {
        const auto &r = data[i];
        if (!i || data[i-1].frame != r.frame) {
            ++st.frames;
            for (auto &row : depth) std::fill(row, row+W, 65535);
            for (auto &row : sky) std::fill(row, row+W, 0);
            frameSky = false;
        }
        if (r.state != 115) {
            raster(r);
            ++i;
            continue;
        }
        front_box boxes[FRONT_MAX];
        unsigned order[FRONT_MAX], n = 0;
        while (i < data.size() && data[i].frame == r.frame &&
               data[i].state == 115 && n < FRONT_MAX) {
            auto &box = boxes[n];
            box.begin = i;
            for (int k = 0; k < 3; ++k) box.lo[k] = box.hi[k] = data[i].v[0][k];
            do {
                for (auto &v : data[i].v) front_extend(&box,v);
                ++i;
            } while (i < data.size() && data[i].frame == r.frame &&
                     data[i].state == 115 && data[i].draw == data[box.begin].draw);
            box.end = i;
            ++n;
        }
        front_order(boxes,n,order);
        for (unsigned j = 0; j < n; ++j) {
            auto &box = boxes[sort ? order[j] : j];
            for (unsigned k = box.begin; k < box.end; ++k) {
                if (isSky(data[k]) && !frameSky) { frameSky = true; ++st.skyFrames; }
                raster(data[k]);
            }
        }
    }
    double f = st.frames;
    std::printf("%s klatki=%.0f z_tlem=%.0f tlo_test=%.0f tlo_zapis=%.0f tlo_zakryte=%.0f nieprzezr_zapis=%.0f (px/klatkę)\n",
                sort ? "frontsort" : "gra      ", f, st.skyFrames, st.tested/f, st.passed/f, st.covered/f, st.other/f);
}
}

// Odroczenie: tło po pełnym Clear do 65535 zbieramy, inne rekordy idą dalej, dopóki
// rekord niedozwolony nie każe dorysować tła (test na 65535, bez zapisu Z). Tryb 1:
// dozwolone 115 i 76, 2: także 106, 3: jak 2, ale rekord z wierzchołkiem bliżej 1
// niż 4 kroki Z16 też kończy odroczenie.
void runDeferred(const std::vector<Record> &data, int mode)
{
    st = Stat{};
    deferred = true;
    std::vector<const Record *> held;
    bool open = false;
    auto flush = [&]() {
        for (auto *r : held) raster(*r);
        held.clear();
        open = false;
    };
    for (size_t i = 0; i < data.size(); ++i) {
        const auto &r = data[i];
        if (!i || data[i-1].frame != r.frame) {
            flush();
            ++st.frames;
            for (auto &row : depth) std::fill(row, row+W, 65535);
            for (auto &row : sky) std::fill(row, row+W, 0);
        }
        if (r.state == 256) {
            flush();
            raster(r);
            bool full = !(r.sx >> 16) && !(r.sy >> 16) && (r.sx & 8191) == W && (r.sy & 8191) == H;
            open = full && r.tex == 65535;
            continue;
        }
        if (open && isSky(r)) {
            if (held.empty()) ++st.skyFrames;
            held.push_back(&r);
            continue;
        }
        float zmax = std::max({r.v[0][2], r.v[1][2], r.v[2][2]});
        bool near1 = zmax * 65535 > 65535 - 4;
        bool ok = r.state == 115 || r.state == 76 || (mode >= 2 && r.state == 106);
        if (mode == 4 && ok && held.size()) {      // jak bgdefer: stromy albo zdegenerowany kończy
            const float *a = r.v[0], *b = r.v[1], *c = r.v[2];
            float ex = a[0]-c[0], ey = a[1]-c[1], ez = a[2]-c[2];
            float fx = b[0]-c[0], fy = b[1]-c[1], fz = b[2]-c[2];
            float cc = ex*fy - ey*fx;
            if (!(std::fabs(cc) >= 1)) { ok = false; ++st.steep; }
            else {
                float A = (ez*fy - ey*fz)/cc, B = (ex*fz - ez*fx)/cc;
                if ((std::fabs(A)+std::fabs(B))*65535 >= 262144) { ok = false; ++st.steep; }
            }
        }
        if (held.size() && near1) ++st.near1;
        if (!ok || (mode == 3 && near1)) flush();
        raster(r);
    }
    flush();
    deferred = false;
    double f = st.frames;
    std::printf("odrocz. %d klatki=%.0f z_tlem=%.0f tlo_test=%.0f tlo_zapis=%.0f bliskie_1=%.0f strome=%.0f (px/klatkę; bliskie, strome: trójkąty)\n",
                mode, f, st.skyFrames, st.tested/f, st.passed/f, st.near1, st.steep);
}

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    FILE *file = std::fopen(argv[1],"rb");
    if (!file) return 1;
    std::vector<Record> data;
    Record r;
    while (std::fread(&r,1,sizeof r,file) == sizeof r) data.push_back(r);
    std::fclose(file);
    if (data.empty()) return 2;
    run(data,false);
    run(data,true);
    runDeferred(data,1);
    runDeferred(data,2);
    runDeferred(data,3);
    runDeferred(data,4);
}
