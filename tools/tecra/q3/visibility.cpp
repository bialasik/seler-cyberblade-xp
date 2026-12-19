// Model offline dla śladu Z35DATA z docs/09. Liczy tylko fragmenty,
// które przeszły Z, ale zostały nadpisane w tej samej serii stanu 115.
// Nie używać wyników do odrzucania geometrii w sterowniku.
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
int depth[H][W], winner[H][W];
struct Sample { int x, y, id; };
std::vector<Sample> passed;
long long tested, writes, hidden, whole, byTile, touched;
int frames;

void raster(const Record &r, int id)
{
    int left = (r.sx >> 16) & 8191, top = (r.sy >> 16) & 8191;
    int right = r.sx & 8191, bottom = r.sy & 8191;
    if (r.state == 256) {
        for (int y = top; y < bottom; ++y)
            std::fill(depth[y]+left, depth[y]+right, r.tex);
        return;
    }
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
        if (r.state == 115) ++tested;
        if (z > depth[y][x]) continue; // LEQUAL, stany 106 i 115
        depth[y][x] = z;
        if (r.state == 115) {
            winner[y][x] = id;
            passed.push_back({x,y,id});
        }
    }
}

// Próbki jednego trójkąta są kolejne. Znajomość ostatniego zapisu
// pozwala ocenić idealne odrzucanie całych trójkątów i ich części.
void count()
{
    constexpr int cols = W/32;
    int seen[cols*(H/32)] = {}, visible[cols*(H/32)] = {};
    auto tile = [](Sample s) { return (s.y/32)*cols + s.x/32; };
    writes += passed.size();
    int tag = 0;
    for (size_t i = 0, j; i < passed.size(); i = j) {
        ++tag;
        bool any = false;
        for (j = i; j < passed.size() && passed[j].id == passed[i].id; ++j) {
            Sample s = passed[j];
            int t = tile(s);
            if (seen[t] != tag) ++touched;
            seen[t] = tag;
            if (winner[s.y][s.x] == s.id) {
                visible[t] = tag;
                any = true;
            } else ++hidden;
        }
        if (!any) whole += j-i;
        for (size_t k = i; k < j; ++k)
            if (visible[tile(passed[k])] != tag) ++byTile;
    }
    passed.clear();
}

void run(const std::vector<Record> &data, bool sort)
{
    tested = writes = hidden = whole = byTile = touched = frames = 0;
    for (size_t i = 0; i < data.size();) {
        const auto &r = data[i];
        if (!i || data[i-1].frame != r.frame) {
            ++frames;
            for (auto &row : depth) std::fill(row, row+W, 65535);
        }
        if (r.state != 115) {
            if (r.state == 106 || r.state == 256) raster(r, i);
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
            for (unsigned k = box.begin; k < box.end; ++k) raster(data[k],k);
        }
        count();
    }
    double f = frames;
    std::printf("%s frames=%d tested=%.0f writes=%.0f hidden=%.0f whole=%.0f tile32=%.0f pairs=%.0f\n",
                sort ? "front" : "input", frames, tested/f, writes/f, hidden/f, whole/f, byTile/f, touched/f);
}
}

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    FILE *file = std::fopen(argv[1],"rb");
    if (!file) return 1;
    std::vector<Record> data;
    Record r;
    size_t bytes;
    while ((bytes = std::fread(&r,1,sizeof r,file)) == sizeof r) {
        if ((r.sx & 8191) > W || (r.sy & 8191) > H ||
            ((r.sx >> 16) & 8191) > (r.sx & 8191) ||
            ((r.sy >> 16) & 8191) > (r.sy & 8191) ||
            ((r.state & 2) && r.state != 115 && r.state != 106)) return 2;
        for (auto &v : r.v) for (float x : v)
            if (!std::isfinite(x) || std::abs(x) > 65536) return 2;
        data.push_back(r);
    }
    if (bytes || std::ferror(file) || data.empty()) return 2;
    std::fclose(file);
    run(data,false);
    run(data,true);
}
