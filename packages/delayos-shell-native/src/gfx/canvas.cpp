// 하는 일: canvas.h 구현. 둥근 모서리는 반지름별로 한 번 만든 마스크를 재사용해요 (매 프레임 할당 없음).
#include "gfx/canvas.h"
#include "gfx/text.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ds {

namespace {
// one corner mask (top-left quadrant) per (radius, border width); the other corners use a
// pixman flip transform. Coverage = analytic distance to the arc, which is enough for AA.
struct CornerKey { int r, bw; bool operator==(const CornerKey &o) const { return r == o.r && bw == o.bw; } };
struct CornerHash { size_t operator()(const CornerKey &k) const { return size_t(k.r) * 131 + size_t(k.bw); } };
struct Corner { pixman_image_t *img[4]; };   // tl, tr, bl, br

pixman_image_t *make_corner(int r, int bw) {
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, r, r, nullptr, 0);
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int st = pixman_image_get_stride(m);
    float ri = float(r - bw);
    for (int y = 0; y < r; y++)
        for (int x = 0; x < r; x++) {
            float dx = float(r) - (x + .5f), dy = float(r) - (y + .5f);
            float dist = std::sqrt(dx * dx + dy * dy);
            float out = std::fmin(1.f, std::fmax(0.f, float(r) - dist + .5f));
            float in = bw > 0 ? std::fmin(1.f, std::fmax(0.f, ri - dist + .5f)) : 0.f;
            d[y * st + x] = uint8_t((out - in) * 255.f + .5f);
        }
    return m;
}

pixman_image_t *flip(pixman_image_t *src, bool fx, bool fy) {
    int w = pixman_image_get_width(src), h = pixman_image_get_height(src);
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, w, h, nullptr, 0);
    auto *s = reinterpret_cast<uint8_t *>(pixman_image_get_data(src));
    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int ss = pixman_image_get_stride(src), ds_ = pixman_image_get_stride(m);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) d[y * ds_ + x] = s[(fy ? h - 1 - y : y) * ss + (fx ? w - 1 - x : x)];
    return m;
}

const Corner &corner(int r, int bw) {
    static std::unordered_map<CornerKey, Corner, CornerHash> cache;
    auto it = cache.find({r, bw});
    if (it != cache.end()) return it->second;
    Corner c;
    c.img[0] = make_corner(r, bw);
    c.img[1] = flip(c.img[0], true, false);
    c.img[2] = flip(c.img[0], false, true);
    c.img[3] = flip(c.img[0], true, true);
    return cache.emplace(CornerKey{r, bw}, c).first->second;
}

pixman_image_t *solid(Color c) {
    // tiny cache: the shell uses a handful of colours; avoids an allocation per draw call
    static struct { uint32_t key; pixman_image_t *img; } cache[32];
    static unsigned next;
    uint32_t key = uint32_t(c.r) << 24 | uint32_t(c.g) << 16 | uint32_t(c.b) << 8 | c.a;
    for (auto &e : cache) if (e.img && e.key == key) return e.img;
    auto &e = cache[next++ % 32];
    if (e.img) pixman_image_unref(e.img);
    pixman_color_t pc = c.px();
    e.img = pixman_image_create_solid_fill(&pc);
    e.key = key;
    return e.img;
}
} // namespace

void Canvas::clear(const Rect &r) {
    pixman_color_t z{0, 0, 0, 0};
    pixman_box32_t b{px(r.x), px(r.y), px(r.x + r.w), px(r.y + r.h)};
    pixman_image_fill_boxes(PIXMAN_OP_SRC, img_, &z, 1, &b);
}

void Canvas::fill(const Rect &r, Color c) {
    if (!c.a) return;
    int x0 = px(r.x), y0 = px(r.y), x1 = px(r.x + r.w), y1 = px(r.y + r.h);
    pixman_image_composite32(PIXMAN_OP_OVER, solid(c), nullptr, img_, 0, 0, 0, 0, x0, y0, x1 - x0, y1 - y0);
}

void Canvas::fill_src(const Rect &r, Color c) {
    pixman_color_t pc = c.px();
    pixman_box32_t b{px(r.x), px(r.y), px(r.x + r.w), px(r.y + r.h)};
    pixman_image_fill_boxes(PIXMAN_OP_SRC, img_, &pc, 1, &b);
}

void Canvas::corners(int x, int y, int w, int h, int r, int bw, Color c) {
    const Corner &k = corner(r, bw);
    pixman_image_t *s = solid(c);
    pixman_image_composite32(PIXMAN_OP_OVER, s, k.img[0], img_, 0, 0, 0, 0, x, y, r, r);
    pixman_image_composite32(PIXMAN_OP_OVER, s, k.img[1], img_, 0, 0, 0, 0, x + w - r, y, r, r);
    pixman_image_composite32(PIXMAN_OP_OVER, s, k.img[2], img_, 0, 0, 0, 0, x, y + h - r, r, r);
    pixman_image_composite32(PIXMAN_OP_OVER, s, k.img[3], img_, 0, 0, 0, 0, x + w - r, y + h - r, r, r);
}

void Canvas::round(const Rect &rr, float radius, Color c) {
    if (!c.a) return;
    int x = px(rr.x), y = px(rr.y), w = px(rr.x + rr.w) - x, h = px(rr.y + rr.h) - y;
    int r = int(radius * s_ + .5f);
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r <= 0) { fill(rr, c); return; }
    pixman_image_t *s = solid(c);
    // three boxes (middle column full height, left/right strips without the corners) + 4 corners
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x + r, y, w - 2 * r, h);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x, y + r, r, h - 2 * r);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x + w - r, y + r, r, h - 2 * r);
    corners(x, y, w, h, r, 0, c);
}

void Canvas::border(const Rect &rr, float radius, float width, Color c) {
    if (!c.a) return;
    int x = px(rr.x), y = px(rr.y), w = px(rr.x + rr.w) - x, h = px(rr.y + rr.h) - y;
    int bw = int(width * s_ + .5f);
    if (bw < 1) bw = 1;
    int r = int(radius * s_ + .5f);
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r < bw) r = bw;
    pixman_image_t *s = solid(c);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x + r, y, w - 2 * r, bw);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x + r, y + h - bw, w - 2 * r, bw);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x, y + r, bw, h - 2 * r);
    pixman_image_composite32(PIXMAN_OP_OVER, s, nullptr, img_, 0, 0, 0, 0, x + w - bw, y + r, bw, h - 2 * r);
    corners(x, y, w, h, r, bw, c);
}

void Canvas::image(pixman_image_t *src, float x, float y, float alpha) {
    if (!src) return;
    int w = pixman_image_get_width(src), h = pixman_image_get_height(src);
    pixman_image_t *m = alpha < 1.f ? solid(Color::black(alpha)) : nullptr;
    pixman_image_composite32(PIXMAN_OP_OVER, src, m, img_, 0, 0, 0, 0, px(x), px(y), w, h);
}

void Canvas::image_scaled(pixman_image_t *src, const Rect &d, float alpha) {
    if (!src) return;
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    int x = px(d.x), y = px(d.y), w = px(d.x + d.w) - x, h = px(d.y + d.h) - y;
    if (w <= 0 || h <= 0) return;
    if (sw == w && sh == h) { image(src, d.x, d.y, alpha); return; }
    pixman_transform_t t;
    pixman_transform_init_scale(&t, pixman_double_to_fixed(double(sw) / w), pixman_double_to_fixed(double(sh) / h));
    pixman_image_set_transform(src, &t);
    pixman_image_set_filter(src, PIXMAN_FILTER_GOOD, nullptr, 0);
    pixman_image_t *m = alpha < 1.f ? solid(Color::black(alpha)) : nullptr;
    pixman_image_composite32(PIXMAN_OP_OVER, src, m, img_, 0, 0, 0, 0, x, y, w, h);
    pixman_image_set_transform(src, nullptr);
    pixman_image_set_filter(src, PIXMAN_FILTER_NEAREST, nullptr, 0);
}

void Canvas::mask(pixman_image_t *a8, int dx, int dy, Color c) {
    pixman_image_composite32(PIXMAN_OP_OVER, solid(c), a8, img_, 0, 0, 0, 0, dx, dy,
                             pixman_image_get_width(a8), pixman_image_get_height(a8));
}

float Canvas::text(const TextLayout &t, float x, float baseline, Color c) {
    t.draw(*this, x, baseline, c);
    return x + t.width();
}

} // namespace ds

namespace ds {
Canvas::~Canvas() {
    if (cur_init_) pixman_region32_fini(&cur_);
}

void Canvas::push_clip(const Rect &r) { clips_.push_back(r); apply_clip(); }
void Canvas::pop_clip() { if (!clips_.empty()) clips_.pop_back(); apply_clip(); }

void Canvas::apply_clip() {
    if (clips_.empty()) { pixman_image_set_clip_region32(img_, base_); return; }
    if (!cur_init_) { pixman_region32_init(&cur_); cur_init_ = true; }
    if (base_) pixman_region32_copy(&cur_, base_);
    else { pixman_region32_fini(&cur_); pixman_region32_init_rect(&cur_, 0, 0, unsigned(pixman_image_get_width(img_)), unsigned(pixman_image_get_height(img_))); }
    for (auto &r : clips_) {
        int x0 = px(r.x), y0 = px(r.y), x1 = px(r.x + r.w), y1 = px(r.y + r.h);
        pixman_region32_t q;
        pixman_region32_init_rect(&q, x0, y0, unsigned(std::max(0, x1 - x0)), unsigned(std::max(0, y1 - y0)));
        pixman_region32_intersect(&cur_, &cur_, &q);
        pixman_region32_fini(&q);
    }
    pixman_image_set_clip_region32(img_, &cur_);
}
}
