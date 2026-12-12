// 하는 일: glyphs.h 구현. 경로를 작은 SVG 로 감싸 nanosvg 로 래스터화해요 (같은 크기는 한 번만).
#include "gfx/glyphs.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace ds::glyph {
namespace {
struct Entry { const char *name; bool filled; const char *d; };
const Entry table[] = {
#include "glyph-table.inc"
};
const Entry *find(std::string_view n) {
    for (auto &e : table) if (n == e.name) return &e;
    return nullptr;
}
std::unordered_map<std::string, pixman_image_t *> cache;
NSVGrasterizer *rast;
}

bool has(std::string_view name) { return find(name) != nullptr; }

pixman_image_t *mask(std::string_view name, int px, float stroke) {
    if (px <= 0) return nullptr;
    char key[96];
    snprintf(key, sizeof key, "%.*s@%d/%.2f", int(name.size()), name.data(), px, double(stroke));
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    const Entry *e = find(name);
    if (!e) return nullptr;
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'><path d='";
    svg += e->d;
    if (e->filled) svg += "' fill='#fff' fill-rule='evenodd'/></svg>";
    else {
        char tail[160];
        snprintf(tail, sizeof tail, "' fill='none' stroke='#fff' stroke-width='%.2f' stroke-linecap='round' stroke-linejoin='round'/></svg>", double(stroke));
        svg += tail;
    }
    NSVGimage *im = nsvgParse(svg.data(), "px", 96);   // nsvgParse edits the string in place
    if (!im) return nullptr;
    if (!rast) rast = nsvgCreateRasterizer();
    std::vector<uint8_t> rgba(size_t(px) * px * 4);
    nsvgRasterize(rast, im, 0, 0, float(px) / 24.f, rgba.data(), px, px, px * 4);
    nsvgDelete(im);
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, px, px, nullptr, 0);
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int st = pixman_image_get_stride(m);
    for (int y = 0; y < px; y++)
        for (int x = 0; x < px; x++) d[y * st + x] = rgba[(size_t(y) * px + x) * 4 + 3];
    cache.emplace(key, m);
    return m;
}
}
