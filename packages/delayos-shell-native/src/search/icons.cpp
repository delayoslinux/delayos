// 하는 일: 팝업용 선 아이콘(DelayShell/icons.js 와 같은 모양: 선, 채움, 45% 흐린 부분)을 크기/굵기별로 한 번만 그려 캐시해요.
//          바의 아이콘(glyphs.js)은 gfx/glyphs 가 맡고, 여기 없는 이름은 그쪽으로 넘겨요.
// 부르는 곳: search/kit.cpp (kit::glyph).
#include "search/icons.h"
#include "gfx/glyphs.h"
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace ds::kit {
namespace {
struct Entry { const char *name, *s, *f, *fs, *ff; };
const Entry table[] = {
#include "search/icons.inc"
};
const Entry *find(std::string_view n) {
    size_t lo = 0, hi = sizeof table / sizeof *table;   // the generator sorts by name
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        int c = n.compare(table[m].name);
        if (c == 0) return &table[m];
        if (c < 0) hi = m; else lo = m + 1;
    }
    return nullptr;
}
std::unordered_map<std::string, pixman_image_t *> g_cache;
NSVGrasterizer *g_rast;

void path(std::string &svg, const char *d, bool stroke, float sw, float op) {
    if (!*d) return;
    char b[200];
    svg += "<path d='";
    svg += d;
    if (stroke)
        snprintf(b, sizeof b, "' fill='none' stroke='#fff' stroke-opacity='%.2f' stroke-width='%.3f' stroke-linecap='round' stroke-linejoin='round'/>", double(op), double(sw));
    else
        snprintf(b, sizeof b, "' fill='#fff' fill-opacity='%.2f'/>", double(op));
    svg += b;
}
}

pixman_image_t *icon_mask(std::string_view name, int px, float stroke) {
    if (px <= 0) return nullptr;
    const Entry *e = find(name);
    if (!e) return glyph::mask(name, px, stroke * 24.f / float(px));
    char key[96];
    snprintf(key, sizeof key, "%.*s@%d/%.2f", int(name.size()), name.data(), px, double(stroke));
    auto it = g_cache.find(key);
    if (it != g_cache.end()) return it->second;
    // Glyph.qml: strokeWidth = stroke * 24 / size in the 24 grid (the line stays `stroke` px wide on screen)
    float sw = stroke * 24.f / float(px);
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'>";
    path(svg, e->s, true, sw, 1.f);
    path(svg, e->f, false, sw, 1.f);
    path(svg, e->fs, true, sw, .45f);
    path(svg, e->ff, false, sw, .45f);
    svg += "</svg>";
    NSVGimage *im = nsvgParse(svg.data(), "px", 96);
    if (!im) return nullptr;
    if (!g_rast) g_rast = nsvgCreateRasterizer();
    std::vector<uint8_t> rgba(size_t(px) * px * 4);
    nsvgRasterize(g_rast, im, 0, 0, float(px) / 24.f, rgba.data(), px, px, px * 4);
    nsvgDelete(im);
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, px, px, nullptr, 0);
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int st = pixman_image_get_stride(m);
    for (int y = 0; y < px; y++)
        for (int x = 0; x < px; x++) d[y * st + x] = rgba[(size_t(y) * px + x) * 4 + 3];
    g_cache.emplace(key, m);
    return m;
}

void icon_trim() {
    for (auto &kv : g_cache) pixman_image_unref(kv.second);
    g_cache.clear();
    if (g_rast) { nsvgDeleteRasterizer(g_rast); g_rast = nullptr; }
}
}
