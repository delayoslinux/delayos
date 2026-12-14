// 하는 일: glyphs.h 구현. 경로를 작은 SVG 로 감싸 nanosvg 로 래스터화해요 (같은 크기는 한 번만).
#include "gfx/glyphs.h"
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <unistd.h>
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
struct IconEntry { const char *name, *s, *f, *fs, *ff; };
const IconEntry icons[] = {
#include "icon-table.inc"
};
const Entry *find(std::string_view n) {
    for (auto &e : table) if (n == e.name) return &e;
    return nullptr;
}
const Entry ui_table[] = {
#include "ui-icon-table.inc"
};
const Entry *find_ui(std::string_view n) {
    for (auto &e : ui_table) if (n == e.name) return &e;
    return nullptr;
}
const IconEntry *find_icon(std::string_view n) {
    for (auto &e : icons) if (n == e.name) return &e;
    return nullptr;
}
std::unordered_map<std::string, pixman_image_t *> cache;
NSVGrasterizer *rast;
// DelaySys glyph files (syskit: font, lang, web, apk ...): 24 px line SVGs, used when no table has the name
std::string sys_file(std::string_view n) {
    if (n.empty() || n.find('/') != std::string_view::npos || n[0] == '.') return {};
    std::string p = "/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/";
    p.append(n.data(), n.size());
    p += ".svg";
    return access(p.c_str(), R_OK) == 0 ? p : std::string();
}

void stroked(std::string &svg, const char *d, float stroke, const char *op) {
    char tail[200];
    svg += "<path d='";
    svg += d;
    snprintf(tail, sizeof tail, "' fill='none' stroke='#fff' stroke-opacity='%s' stroke-width='%.2f' stroke-linecap='round' stroke-linejoin='round'/>", op, double(stroke));
    svg += tail;
    // dots ("M5 12h.01", the ··· of "more"): nanosvg drops a near-zero segment, so each one is a filled circle
    // of the stroke width (what a round cap draws)
    for (const char *p = strstr(d, "h.01"); p; p = strstr(p + 4, "h.01")) {
        const char *m = p;
        while (m > d && *m != 'M') m--;
        float x, y;
        if (*m != 'M' || sscanf(m + 1, "%f%*[ ,]%f", &x, &y) != 2) continue;
        snprintf(tail, sizeof tail, "<circle cx='%.2f' cy='%.2f' r='%.2f' fill='#fff' fill-opacity='%s'/>", double(x), double(y), double(stroke) * .8, op);   // G27: stroke / 2 was a faint speck at 16 px ("more" looked disabled)
        svg += tail;
    }
}
void filled(std::string &svg, const char *d, const char *op) {
    svg += "<path d='";
    svg += d;
    svg += "' fill='#fff' fill-opacity='";
    svg += op;
    svg += "' fill-rule='evenodd'/>";
}
}

bool has(std::string_view name, Set set) {
    if (set == Set::UI && find_ui(name)) return true;
    if (set == Set::Glyphs) return find(name);
    if (set == Set::Icons) return find_icon(name) || find(name);
    return find(name) || find_icon(name) || !sys_file(name).empty();
}

pixman_image_t *mask(std::string_view name, int px, float stroke, Set set) {
    if (px <= 0) return nullptr;
    char key[112];
    snprintf(key, sizeof key, "%d:%.*s@%d/%.2f", int(set), int(name.size()), name.data(), px, double(stroke));
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    const Entry *e = set == Set::UI ? find_ui(name) : nullptr;
    if (set == Set::UI && !e) set = Set::Auto;
    if (!e) e = set == Set::Icons && find_icon(name) ? nullptr : find(name);
    const IconEntry *ic = e || set == Set::Glyphs ? nullptr : find_icon(name);
    if (!e && !ic) {
        std::string f = set == Set::Glyphs || set == Set::Icons ? std::string() : sys_file(name);
        NSVGimage *im = f.empty() ? nullptr : nsvgParseFromFile(f.c_str(), "px", 96);
        if (!im) return nullptr;
        if (!rast) rast = nsvgCreateRasterizer();
        float k = px / std::max(1.f, im->width > 0 ? im->width : 24.f);
        std::vector<uint8_t> rgba(size_t(px) * px * 4);
        nsvgRasterize(rast, im, 0, 0, k, rgba.data(), px, px, px * 4);
        nsvgDelete(im);
        pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, px, px, nullptr, 0);
        auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
        int st = pixman_image_get_stride(m);
        for (int y = 0; y < px; y++)
            for (int x = 0; x < px; x++) d[y * st + x] = rgba[(size_t(y) * px + x) * 4 + 3];
        cache.emplace(key, m);
        return m;
    }
    std::string svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' width='24' height='24'>";
    if (e) {
        if (e->filled) filled(svg, e->d, "1");
        else stroked(svg, e->d, stroke, "1");
    } else {
        if (ic->ff) filled(svg, ic->ff, ".45");
        if (ic->fs) stroked(svg, ic->fs, stroke, ".45");
        if (ic->f) filled(svg, ic->f, "1");
        if (ic->s) stroked(svg, ic->s, stroke, "1");
    }
    svg += "</svg>";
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
