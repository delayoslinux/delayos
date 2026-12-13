// 하는 일: CPU 그리기(pixman). 사각형, 둥근 사각형, 테두리, 이미지, 글자를 그려요.
//          좌표는 논리 픽셀(배율 적용 전)이고, 배율(HiDPI, 분수 배율)은 Canvas 가 곱해요.
// 부르는 곳: ui/surface.cpp (그릴 때 만들어서 위젯의 paint() 에 넘겨요), 모든 모듈의 paint().
#pragma once
#include <cstdint>
#include <pixman.h>
#include <vector>

namespace ds {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 0;
    static constexpr Color rgb(uint32_t v, float alpha = 1.f) {
        return {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v), uint8_t(alpha * 255.f + .5f)};
    }
    static constexpr Color white(float alpha) { return {255, 255, 255, uint8_t(alpha * 255.f + .5f)}; }
    static constexpr Color black(float alpha) { return {0, 0, 0, uint8_t(alpha * 255.f + .5f)}; }
    Color with_alpha(float k) const { return {r, g, b, uint8_t(a * k + .5f)}; }
    bool operator==(const Color &o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
    pixman_color_t px() const {   // pixman wants premultiplied 16-bit
        return {uint16_t(r * a / 255 * 257), uint16_t(g * a / 255 * 257), uint16_t(b * a / 255 * 257), uint16_t(a * 257)};
    }
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    bool empty() const { return w <= 0 || h <= 0; }
};

class TextLayout;

struct Pt { float x = 0, y = 0; };
enum class Blend { Over, Multiply, Src };       // Multiply: a highlighter (Snip ink)
enum class Cap { Butt, Round, Square };

class Canvas {
public:
    Canvas(pixman_image_t *target, float scale) : img_(target), s_(scale) {}
    Canvas(const Canvas &) = delete;
    Canvas &operator=(const Canvas &) = delete;
    float scale() const { return s_; }
    pixman_image_t *image() const { return img_; }
    // logical -> device pixels (the same rounding everywhere, so edges meet without seams)
    int px(float v) const { return int(v * s_ + (v >= 0 ? .5f : -.5f)); }

    void clear(const Rect &r);                                     // transparent
    void fill(const Rect &r, Color c);                             // OVER
    void fill_src(const Rect &r, Color c);                         // SRC (replaces)
    void round(const Rect &r, float radius, Color c);              // anti-aliased rounded rectangle
    void border(const Rect &r, float radius, float width, Color c); // ring inside r
    void image(pixman_image_t *src, float x, float y, float alpha = 1.f); // src is in device pixels
    void image_scaled(pixman_image_t *src, const Rect &dst, float alpha = 1.f);
    // text at baseline y (logical); returns the logical x after the text
    float text(const TextLayout &t, float x, float baseline, Color c);
    // a mask (a8) drawn in colour c, device-pixel position
    void mask(pixman_image_t *a8, int dx, int dy, Color c);

    // paths (logical coords, anti-aliased, non-zero fill): a filled polygon; a polyline of width w with caps and
    // round joins (a pen stroke); an image drawn only inside a polygon (lasso crop). Blend applies to the colour.
    void polygon(const std::vector<Pt> &pts, Color c, Blend b = Blend::Over);
    void stroke(const std::vector<Pt> &pts, float width, Color c, Cap cap = Cap::Round, Blend b = Blend::Over);
    void image_in_polygon(pixman_image_t *src, float x, float y, const std::vector<Pt> &poly, float alpha = 1.f);
    // an image with rounded corners (radius >= half the size: a circle, e.g. a user avatar); x, y logical
    void image_round(pixman_image_t *src, float x, float y, float radius, float alpha = 1.f);
    // an a8 coverage mask of the polygon(s) in device pixels (w x h, origin 0,0): export a lasso crop
    static pixman_image_t *polygon_mask(const std::vector<std::vector<Pt>> &polys, int w, int h);

    // clip to a device-pixel region (the damaged area of this frame); nullptr = none. Set by Surface.
    void clip(pixman_region32_t *r) { base_ = r; apply_clip(); }
    pixman_region32_t *clip_region() const { return base_; }
    // narrow the clip to a logical rectangle (scroll lists, cards) until the matching pop_clip();
    // nests (each push intersects with the one before)
    void push_clip(const Rect &r);
    void pop_clip();
    ~Canvas();

private:
    pixman_image_t *img_;
    float s_;
    pixman_region32_t *base_ = nullptr;
    std::vector<Rect> clips_;
    pixman_region32_t cur_;
    bool cur_init_ = false;
    void apply_clip();
    void corners(int x, int y, int w, int h, int r, int bw, Color c);
    void paint_coverage(const std::vector<std::vector<Pt>> &polys, float x0, float y0, float x1, float y1, Color c, Blend b);
};

} // namespace ds
