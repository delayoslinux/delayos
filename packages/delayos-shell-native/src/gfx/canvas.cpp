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

// ---------------------------------------------------------------- paths (libdelayui: Snip pen, highlighter, lasso)
namespace ds {
namespace {
struct Edge { float x0, y0, x1, y1; int dir; };

// non-zero coverage of the polygons (device px) in the box (ox, oy, w, h): 4 sub-scanlines, exact along x
pixman_image_t *raster(const std::vector<std::vector<Pt>> &polys, int ox, int oy, int w, int h, float alpha = 1.f) {
    if (w <= 0 || h <= 0) return nullptr;
    std::vector<Edge> edges;
    for (auto &p : polys) {
        size_t n = p.size();
        if (n < 3) continue;
        for (size_t i = 0; i < n; i++) {
            Pt a = p[i], b = p[(i + 1) % n];
            if (a.y == b.y) continue;
            if (a.y < b.y) edges.push_back({a.x, a.y, b.x, b.y, 1});
            else edges.push_back({b.x, b.y, a.x, a.y, -1});
        }
    }
    pixman_image_t *m = pixman_image_create_bits(PIXMAN_a8, w, h, nullptr, 0);
    if (!m || edges.empty()) return m;
    std::sort(edges.begin(), edges.end(), [](const Edge &a, const Edge &b) { return a.y0 < b.y0; });
    std::vector<uint16_t> acc(size_t(w), 0);
    std::vector<const Edge *> active;
    std::vector<std::pair<float, int>> xs;
    size_t next = 0;
    auto *data = reinterpret_cast<uint8_t *>(pixman_image_get_data(m));
    int stride = pixman_image_get_stride(m);
    const int S = 4;
    const float unit = 256.f / S;
    for (int row = 0; row < h; row++) {
        std::fill(acc.begin(), acc.end(), 0);
        bool any = false;
        for (int s = 0; s < S; s++) {
            float yc = float(oy + row) + (float(s) + .5f) / S;
            while (next < edges.size() && edges[next].y0 <= yc) active.push_back(&edges[next++]);
            active.erase(std::remove_if(active.begin(), active.end(), [yc](const Edge *e) { return e->y1 <= yc; }), active.end());
            xs.clear();
            for (const Edge *e : active)
                if (yc >= e->y0) xs.push_back({e->x0 + (yc - e->y0) * (e->x1 - e->x0) / (e->y1 - e->y0), e->dir});
            if (xs.size() < 2) continue;
            std::sort(xs.begin(), xs.end());
            int wind = 0;
            float start = 0;
            for (auto &x : xs) {
                int before = wind;
                wind += x.second;
                if (before == 0 && wind != 0) start = x.first;
                else if (before != 0 && wind == 0) {
                    float a = std::clamp(start - float(ox), 0.f, float(w)), b = std::clamp(x.first - float(ox), 0.f, float(w));
                    if (b <= a) continue;
                    any = true;
                    int ia = int(a), ib = int(b);
                    if (ia == ib) { acc[size_t(ia)] += uint16_t((b - a) * unit + .5f); continue; }
                    acc[size_t(ia)] += uint16_t((float(ia + 1) - a) * unit + .5f);
                    for (int i = ia + 1; i < ib; i++) acc[size_t(i)] += uint16_t(unit);
                    if (ib < w) acc[size_t(ib)] += uint16_t((b - float(ib)) * unit + .5f);
                }
            }
        }
        if (!any) continue;
        uint8_t *line = data + size_t(row) * size_t(stride);
        for (int i = 0; i < w; i++) line[i] = uint8_t(std::min(255.f, float(acc[size_t(i)]) * alpha));
    }
    return m;
}

float area(const std::vector<Pt> &p) {
    float a = 0;
    for (size_t i = 0; i < p.size(); i++) { const Pt &u = p[i], &v = p[(i + 1) % p.size()]; a += u.x * v.y - v.x * u.y; }
    return a / 2;
}
// all pieces of a stroke wound the same way: the non-zero rule then gives their union (no double alpha)
void push_oriented(std::vector<std::vector<Pt>> &out, std::vector<Pt> p) {
    if (area(p) < 0) std::reverse(p.begin(), p.end());
    out.push_back(std::move(p));
}
std::vector<Pt> circle(Pt c, float r) {
    int n = std::clamp(int(r * 1.6f), 8, 64);
    std::vector<Pt> p(static_cast<size_t>(n), Pt{});
    for (int i = 0; i < n; i++) {
        float a = float(i) * 6.2831853f / float(n);
        p[size_t(i)] = {c.x + r * std::cos(a), c.y + r * std::sin(a)};
    }
    return p;
}
} // namespace

void Canvas::polygon(const std::vector<Pt> &pts, Color c, Blend b) {
    if (pts.size() < 3 || !c.a) return;
    std::vector<Pt> d(pts.size());
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t i = 0; i < pts.size(); i++) {
        d[i] = {pts[i].x * s_, pts[i].y * s_};
        x0 = std::min(x0, d[i].x); y0 = std::min(y0, d[i].y); x1 = std::max(x1, d[i].x); y1 = std::max(y1, d[i].y);
    }
    paint_coverage({std::move(d)}, x0, y0, x1, y1, c, b);
}

void Canvas::stroke(const std::vector<Pt> &pts, float width, Color c, Cap cap, Blend b) {
    if (pts.empty() || width <= 0 || !c.a) return;
    float r = width * s_ / 2;
    std::vector<Pt> d;
    for (auto &p : pts) {
        Pt q{p.x * s_, p.y * s_};
        if (d.empty() || std::hypot(q.x - d.back().x, q.y - d.back().y) > .05f) d.push_back(q);
    }
    std::vector<std::vector<Pt>> polys;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (auto &p : d) { x0 = std::min(x0, p.x - r); y0 = std::min(y0, p.y - r); x1 = std::max(x1, p.x + r); y1 = std::max(y1, p.y + r); }
    if (d.size() == 1) {
        if (cap == Cap::Square) push_oriented(polys, {{d[0].x - r, d[0].y - r}, {d[0].x + r, d[0].y - r}, {d[0].x + r, d[0].y + r}, {d[0].x - r, d[0].y + r}});
        else push_oriented(polys, circle(d[0], r));
    } else {
        for (size_t i = 0; i + 1 < d.size(); i++) {
            Pt a = d[i], e = d[i + 1];
            float dx = e.x - a.x, dy = e.y - a.y, len = std::hypot(dx, dy);
            float ux = dx / len, uy = dy / len, nx = -uy * r, ny = ux * r;
            if (cap == Cap::Square) {   // the ends of the whole line reach r further
                if (i == 0) { a.x -= ux * r; a.y -= uy * r; }
                if (i + 2 == d.size()) { e.x += ux * r; e.y += uy * r; }
            }
            push_oriented(polys, {{a.x + nx, a.y + ny}, {e.x + nx, e.y + ny}, {e.x - nx, e.y - ny}, {a.x - nx, a.y - ny}});
            // round joins between segments; round caps at the ends
            if (i + 2 < d.size() || cap == Cap::Round) push_oriented(polys, circle(d[i + 1], r));
        }
        if (cap == Cap::Round) push_oriented(polys, circle(d[0], r));
        if (cap == Cap::Square) { x0 -= r; y0 -= r; x1 += r; y1 += r; }
    }
    paint_coverage(polys, x0, y0, x1, y1, c, b);
}

void Canvas::paint_coverage(const std::vector<std::vector<Pt>> &polys, float x0, float y0, float x1, float y1, Color c, Blend b) {
    int iw = pixman_image_get_width(img_), ih = pixman_image_get_height(img_);
    int bx = std::max(0, int(std::floor(x0)) - 1), by = std::max(0, int(std::floor(y0)) - 1);
    int ex = std::min(iw, int(std::ceil(x1)) + 1), ey = std::min(ih, int(std::ceil(y1)) + 1);
    if (ex <= bx || ey <= by) return;
    pixman_image_t *m = raster(polys, bx, by, ex - bx, ey - by);
    if (!m) return;
    if (b == Blend::Src) {   // replace inside the shape: clear by the coverage, then add the colour through it
        pixman_image_composite32(PIXMAN_OP_OUT_REVERSE, solid(Color::black(1)), m, img_, 0, 0, 0, 0, bx, by, ex - bx, ey - by);
        pixman_image_composite32(PIXMAN_OP_ADD, solid(c), m, img_, 0, 0, 0, 0, bx, by, ex - bx, ey - by);
    } else {
        pixman_image_composite32(b == Blend::Multiply ? PIXMAN_OP_MULTIPLY : PIXMAN_OP_OVER, solid(c), m, img_, 0, 0, 0, 0,
                                 bx, by, ex - bx, ey - by);
    }
    pixman_image_unref(m);
}

void Canvas::image_in_polygon(pixman_image_t *src, float x, float y, const std::vector<Pt> &poly, float alpha) {
    if (!src || poly.size() < 3) return;
    int w = pixman_image_get_width(src), h = pixman_image_get_height(src), dx = px(x), dy = px(y);
    std::vector<Pt> d(poly.size());
    for (size_t i = 0; i < poly.size(); i++) d[i] = {poly[i].x * s_, poly[i].y * s_};
    pixman_image_t *m = raster({d}, dx, dy, w, h, std::clamp(alpha, 0.f, 1.f));
    if (!m) return;
    pixman_image_composite32(PIXMAN_OP_OVER, src, m, img_, 0, 0, 0, 0, dx, dy, w, h);
    pixman_image_unref(m);
}

pixman_image_t *Canvas::polygon_mask(const std::vector<std::vector<Pt>> &polys, int w, int h) { return raster(polys, 0, 0, w, h); }
} // namespace ds

namespace ds {
void Canvas::image_round(pixman_image_t *src, float x, float y, float radius, float alpha) {
    if (!src) return;
    float w = float(pixman_image_get_width(src)) / s_, h = float(pixman_image_get_height(src)) / s_;
    float r = std::clamp(radius, 0.f, std::min(w, h) / 2);
    std::vector<Pt> p;
    if (r <= 0) p = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    else {
        // each corner a quarter circle; segments ~2 device px long
        int seg = std::max(4, int(std::ceil(r * s_ * 1.5708f / 2)));
        const float cx[4] = {x + w - r, x + w - r, x + r, x + r}, cy[4] = {y + r, y + h - r, y + h - r, y + r};
        for (int k = 0; k < 4; k++)
            for (int i = 0; i <= seg; i++) {
                float a = (float(k) - 1 + float(i) / float(seg)) * 1.5707963f;   // -90..0, 0..90, 90..180, 180..270 deg
                p.push_back({cx[k] + r * std::cos(a), cy[k] + r * std::sin(a)});
            }
    }
    image_in_polygon(src, x, y, p, alpha);
}
} // namespace ds
