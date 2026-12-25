// 하는 일: kit.h 구현.
#include "search/kit.h"
#include "core/launch.h"
#include "gfx/glyphs.h"
#include "gfx/image.h"
#include "search/clip.h"
#include <cmath>
#include <utility>
#include <algorithm>
#include <vector>

namespace ds::kit {
namespace {
Color mix(Color a, Color b, float k) {
    return {uint8_t(a.r + (b.r - a.r) * k + .5f), uint8_t(a.g + (b.g - a.g) * k + .5f), uint8_t(a.b + (b.b - a.b) * k + .5f), a.a};
}
Pal make() {
    const auto &t = theme::get();
    Pal p;
    p.dark = t.dark;
    p.accent = t.accent;
    p.accentSoft = t.accent.with_alpha(.22f);
    p.accentText = t.dark ? mix(t.accent, Color::rgb(0xFFFFFF), .32f) : t.accent;
    if (t.dark) {
        p.text1 = Color::rgb(0xF7F7F8); p.text2 = Color::rgb(0xC2C2C8); p.text3 = Color::rgb(0x8E8E95);
        p.glass = Color::rgb(0x202024); p.rim = Color::white(.05f); p.hover = Color::white(.05f);
        p.hoverStrong = Color::white(.08f); p.pressed = Color::white(.11f); p.divider = Color::white(.06f);
        p.buttonBg = Color::white(.08f); p.answerTile = Color::rgb(0x3A3A3F);
    } else {
        p.text1 = Color::rgb(0x1B1B1F); p.text2 = Color::rgb(0x5E5E66); p.text3 = Color::rgb(0x85858C);
        p.glass = Color::rgb(0xF3F3F5); p.rim = Color::black(.06f); p.hover = Color::black(.045f);
        p.hoverStrong = Color::black(.07f); p.pressed = Color::black(.10f); p.divider = Color::black(.08f);
        p.buttonBg = Color::black(.06f); p.answerTile = Color::rgb(0xE4E6EA);
    }
    if (t.lite()) p.glass.a = 255;
    return p;
}
Pal g_pal;
bool g_have = false;
}

const Pal &pal() {
    if (!g_have) {
        g_have = true;
        g_pal = make();
        theme::changed.connect([] { g_pal = make(); });
    }
    return g_pal;
}

void frame(Canvas &c, float w, float h, float radius) {
    const Pal &p = pal();
    c.clear(Rect{0, 0, w, h});
    c.round(Rect{0, 0, w, h}, radius, p.rim);
    c.round(Rect{1, 1, w - 2, h - 2}, radius - 1, p.glass);
    // Delay Light (TH-14): 1 px accent line, transparent at both ends, alpha 0.45 / 0.35 in the middle
    float inset = radius * .8f, len = w - 2 * inset;
    if (len <= 2) return;
    float peak = p.dark ? .45f : .35f;
    int n = 24;
    for (int i = 0; i < n; i++) {
        float k = (i + .5f) / n;
        float a = peak * (1.f - std::fabs(k * 2.f - 1.f));
        c.fill(Rect{inset + len * i / n, 0, len / n + .5f, 1}, p.accent.with_alpha(a));
    }
}

void glyph(Canvas &c, std::string_view name, float cx, float cy, float size, Color col, float stroke) {
    int px = c.px(size);
    // stroke: screen px (Glyph.qml) -> 24-grid units of glyph::mask; icons.js names first, then glyphs.js
    pixman_image_t *m = glyph::mask(name, px, stroke * c.scale() * 24.f / float(px > 0 ? px : 1));
    if (!m) return;
    c.mask(m, c.px(cx) - px / 2, c.px(cy) - px / 2, col);
}

void icon(Canvas &c, std::string_view name, float cx, float cy, float size, float alpha) {
    // Q6: DelayOS's own entries with a symbolic icon (Search, Task View) are white line icons: tinted with the text
    // colour, smaller, so they show in light mode too
    if (name == "search" || name.substr(0, 12) == "delayos-sym-") {
        int sp = c.px(size * .6f);
        if (pixman_image_t *m = icon::get(name, sp)) {
            c.mask(m, c.px(cx) - sp / 2, c.px(cy) - sp / 2, pal().text1.with_alpha(alpha));
            return;
        }
    }
    int px = c.px(size);
    pixman_image_t *im = name.empty() ? nullptr : icon::get(name, px);
    if (!im) im = icon::get("application-x-executable", px);
    if (!im) return;
    int iw = pixman_image_get_width(im), ih = pixman_image_get_height(im);
    c.image(im, (c.px(cx) - iw / 2) / c.scale(), (c.px(cy) - ih / 2) / c.scale(), alpha);
}

void focus_ring(Canvas &c, const Rect &r, float radius) {
    c.border(Rect{r.x - 3, r.y - 3, r.w + 6, r.h + 6}, radius + 3, 2, pal().accent);
}

void copy_text(std::string_view s) {
    if (!clip::set_text(s)) launch::run({"wl-copy", "--", std::string(s)});
}

size_t utf8_next(std::string_view s, size_t i) {
    if (i >= s.size()) return s.size();
    i++;
    while (i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80) i++;
    return i;
}
size_t utf8_prev(std::string_view s, size_t i) {
    if (i == 0) return 0;
    i--;
    while (i > 0 && (uint8_t(s[i]) & 0xC0) == 0x80) i--;
    return i;
}
std::string_view utf8_first(std::string_view s) { return s.substr(0, utf8_next(s, 0)); }

uint32_t utf8_decode(std::string_view s, size_t &i) {
    uint8_t c = uint8_t(s[i++]);
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    uint32_t cp = c & (0x3F >> n);
    while (n-- && i < s.size()) cp = (cp << 6) | (uint8_t(s[i++]) & 0x3F);
    return cp;
}
void utf8_append(std::string &o, uint32_t cp) {
    if (cp < 0x80) o += char(cp);
    else if (cp < 0x800) { o += char(0xC0 | cp >> 6); o += char(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += char(0xE0 | cp >> 12); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
    else { o += char(0xF0 | cp >> 18); o += char(0x80 | ((cp >> 12) & 0x3F)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
}

std::string fold(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        uint8_t c = uint8_t(s[i]);
        if (c < 0x80) { o += char(c >= 'A' && c <= 'Z' ? c + 32 : c); i++; continue; }
        uint32_t cp = utf8_decode(s, i);
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3AB) || (cp >= 0x410 && cp <= 0x42F)) cp += 32;
        else if (cp >= 0x400 && cp <= 0x40F) cp += 80;
        else if (cp >= 0xFF21 && cp <= 0xFF3A) cp += 32;   // full-width Latin
        utf8_append(o, cp);
    }
    return o;
}

} // namespace ds::kit

#include "ui/surface.h"
namespace ds::kit {
Size screen_of(const Surface &s) {
    Output *o = s.shown_on();   // the screen the compositor put it on (wl_surface.enter), kept across reopenings
    if (o && o->lw > 0 && o->lh > 0) return {float(o->lw), float(o->lh)};   // xdg-output
    if (!o || o->width <= 0) return {1920, 1080};
    float sc = s.scale() > 1.01f ? s.scale() : float(o->scale > 0 ? o->scale : 1);
    float w = o->width / sc, h = o->height / sc;
    if (o->transform & 1) std::swap(w, h);
    return {w, h};
}
}

namespace ds::kit {
ClipScope::ClipScope(Canvas &c, const Rect &box, const Rect &dirty) : c_(c), dirty_(dirty) {
    float x = std::max(box.x, dirty.x), y = std::max(box.y, dirty.y);
    float x2 = std::min(box.x + box.w, dirty.x + dirty.w), y2 = std::min(box.y + box.h, dirty.y + dirty.h);
    empty_ = x2 <= x || y2 <= y;
    if (!empty_) c.push_clip(box);   // nests with the damage clip and any outer scope
}
ClipScope::~ClipScope() {
    if (!empty_) c_.pop_clip();
}

void set_text_mid(TextLayout &t, std::string_view s, float size, Weight w, float scale, float max_w) {
    if (t.same(s, size, w, scale, 0) && t.width() <= max_w) return;
    t.set(s, size, w, scale);
    if (t.width() <= max_w) return;
    // keep k code points at each end, the largest k that fits
    std::vector<size_t> cps;
    for (size_t i = 0; i < s.size(); i = utf8_next(s, i)) cps.push_back(i);
    size_t n = cps.size(), lo = 1, hi = n / 2, best = 1;
    std::string tmp;
    auto make = [&](size_t k) {
        tmp.assign(s.substr(0, cps[k]));
        tmp += "…";
        tmp.append(s.substr(cps[n - k]));
    };
    while (lo <= hi) {
        size_t k = (lo + hi) / 2;
        make(k);
        t.set(tmp, size, w, scale);
        if (t.width() <= max_w) { best = k; lo = k + 1; } else hi = k - 1;
    }
    make(best);
    t.set(tmp, size, w, scale);
}
}

namespace ds::kit {
void icon_scaled(Canvas &c, std::string_view name, float cx, float cy, float size, float k, float alpha) {
    // a symbolic one (Q6) is drawn tinted, unscaled: the hover zoom of a line icon is not worth a second path
    if ((k > .999f && k < 1.001f) || name == "search" || name.substr(0, 12) == "delayos-sym-") return icon(c, name, cx, cy, size, alpha);
    int px = c.px(size);
    pixman_image_t *im = name.empty() ? nullptr : icon::get(name, px);
    if (!im) im = icon::get("application-x-executable", px);
    if (!im) return;
    float w = pixman_image_get_width(im) / c.scale() * k, h = pixman_image_get_height(im) / c.scale() * k;
    c.image_scaled(im, Rect{cx - w / 2, cy - h / 2, w, h}, alpha);
}
}
