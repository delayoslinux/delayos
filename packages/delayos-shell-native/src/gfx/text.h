// 하는 일: 글자 그리기. HarfBuzz 셰이핑 + fontconfig 대체 글꼴 + FriBidi(아랍어/히브리어 RTL) +
//          컬러 이모지. 글리프는 한 번 래스터화해서 캐시해요 (매 프레임 할당 없음).
// 부르는 곳: 모든 모듈 (TextLayout 을 만들어 두고 Canvas::text 로 그려요).
//
// Use: keep the TextLayout in the widget and rebuild it only when the string, size, weight
// or scale changes:   TextLayout t; t.set("설정 Settings", 13, Weight::Normal, scale);
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <pixman.h>

namespace ds {

class Canvas;
struct Color;
struct Face;

enum class Weight { Normal = 400, Medium = 500, SemiBold = 600, Bold = 700 };
// italic(Weight::Normal): the italic face of that weight (fontconfig picks Inter Italic; a font without one stays upright)
constexpr Weight italic(Weight w) { return Weight(int(w) | 0x10000); }
constexpr bool is_italic(Weight w) { return int(w) & 0x10000; }

class TextLayout {
public:
    // text: UTF-8. size: logical px (Theme.fs*). max_width: logical px, 0 = no limit;
    // longer text is cut with "…" at the end (the visual end for right-to-left text).
    void set(std::string_view text, float size, Weight w, float scale, float max_width = 0);
    bool same(std::string_view text, float size, Weight w, float scale, float max_width = 0) const {
        return text == text_ && size == size_ && w == w_ && scale == scale_ && max_width == maxw_;
    }
    float width() const { return width_ / scale_; }      // logical
    float ascent() const { return ascent_ / scale_; }
    float descent() const { return descent_ / scale_; }
    float height() const { return (ascent_ + descent_) / scale_; }
    bool rtl() const { return rtl_; }                    // paragraph direction
    bool elided() const { return elided_; }
    const std::string &str() const { return text_; }
    // logical x offset of the caret before byte index i (search fields)
    float caret_x(size_t byte_index) const;
    size_t hit(float x) const;                           // byte index of the caret position nearest to logical x
    void draw(Canvas &c, float x, float baseline, const Color &col) const;
    void warm() const;   // rasterize every glyph now (prewarm)

private:
    struct G { Face *face; uint32_t gid; float x, y; uint32_t cluster; };
    std::vector<G> g_;
    std::string text_;
    float size_ = 0, scale_ = 1, maxw_ = 0, width_ = 0, ascent_ = 0, descent_ = 0;
    Weight w_ = Weight::Normal;
    bool rtl_ = false, elided_ = false;
};

// Several lines: greedy wrap at spaces (and between CJK characters; inside a word only when the word
// alone is too wide), at most max_lines lines, the last one cut with "…". Clipboard cards, notification
// bodies. Build it only when the text changes (it shapes O(lines · log n) candidates).
class TextBlock {
public:
    void set(std::string_view text, float size, Weight w, float scale, float max_width, int max_lines = 0);
    const std::vector<TextLayout> &lines() const { return lines_; }
    float line_height() const { return lh_; }
    float height() const { return lh_ * float(lines_.size()); }
    float width() const;                                  // widest line
    bool elided() const { return !lines_.empty() && lines_.back().elided(); }
    // top-left at (x, top); right-to-left lines are right-aligned in max_width
    void draw(Canvas &c, float x, float top, const Color &col) const;

private:
    std::vector<TextLayout> lines_;
    float lh_ = 0, maxw_ = 0;
};

namespace text {
// read the fontconfig rules on a helper thread; call once at program start (ui/app.cpp, core/main.cpp).
// Optional: without it the first text call reads them itself.
void init_async();
// UI font family (Theme.font = "Inter"); call again when Settings change the font.
void set_family(const char *family);
// drop cached glyphs (memory pressure, low tier after popups close); faces stay
void trim();
// rasterize the glyphs of s once, in the background of startup, so the first popup open
// does not pay for it (core/main.cpp calls it after the bar is up)
void prewarm(std::string_view s, float size, Weight w, float scale);
}

} // namespace ds
