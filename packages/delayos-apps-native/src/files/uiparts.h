// 하는 일: 파일 탐색기 화면이 같이 쓰는 그림 도우미예요 (S2 가 쓰고 S7 이 합쳤어요): QText(Qt 글자 높이), 썸네일 그림 캐시,
//          파일 아이콘(FileIcon), 고리 그리기.
// 부르는 곳: src/files/panes.cpp, main.cpp.
#pragma once
#include "model.h"
#include "core/loop.h"
#include "gfx/canvas.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/theme.h"
#include "ui/widget.h"
#include "ui/window.h"
#include <list>
#include <map>

namespace dsf {
using namespace ds;
using namespace ds::ui;
using TT = ds::theme::T;

constexpr int BTN_LEFT = 0x110, BTN_RIGHT = 0x111;
constexpr uint32_t CURSOR_POINTER = 4;
inline const TT &th() { return ds::theme::get(); }
extern const char *FOLDER_SVG;

struct Line {
    TextLayout l;
    const TextLayout &get(const std::string &s, float size, Weight w, float sc, float maxw = 0) {
        if (!l.same(s, size, w, sc, maxw)) l.set(s, size, w, sc, maxw);
        return l;
    }
};
void draw_mid(Canvas &c, const TextLayout &t, float x, float cy, Color col);
// Text.ElideMiddle: "abcdef…uvwxyz" so that it fits max_w (logical); the result is cached by the caller
std::string elide_middle(const std::string &s, float size, Weight w, float max_w);

// ---- thumbnails: core::thumbs gives a file; this decodes it on a worker and keeps the pixels
class ThumbCache {
public:
    static ThumbCache &get();
    std::function<void()> changed;                   // a picture arrived (all views repaint)
    pixman_image_t *image(Backend &b, const std::string &path, bool big);
    pixman_image_t *file(const std::string &file, int px, uint32_t gen = 0);   // any picture file (QuickLook, details)
private:
    struct E { pixman_image_t *img = nullptr; bool loading = false; };
    std::map<std::string, E> map_;
    std::list<std::string> order_;
    void put(const std::string &key, pixman_image_t *img);
};

// Qt Text: line height = ascent + descent (ds::ui::Label adds 20–25 %), so the panes line up with the QML ones
class QText : public Widget {
public:
    QText(std::string t, float size, Weight w = Weight::Normal) : text_(std::move(t)), size_(size), weight_(w) {}
    Tone tone = Tone::Primary;
    bool wrap = false;
    int max_lines = 0;
    float top_pad = 0;
    Size measure(float avail_w) override {
        float s = scale();
        float mw = wrap && avail_w > 0 ? avail_w : 0;
        if (mw != bw_ || s != bs_) { block_.set(text_, size_, weight_, s, mw > 0 ? mw : 1e6f, wrap ? max_lines : 1); bw_ = mw; bs_ = s; }
        float lh = block_.lines().empty() ? 0 : block_.lines()[0].height();
        return {std::ceil(block_.width()), top_pad + std::ceil(lh * float(std::max<size_t>(1, block_.lines().size())))};
    }
    void paint(Canvas &c, const Rect &) override {
        if (block_.lines().empty()) return;
        Color col = tone_color(tone);
        float y = rect.y + top_pad;
        for (const auto &l : block_.lines()) { l.draw(c, rect.x, y + l.ascent(), col); y += l.height(); }
    }

private:
    std::string text_;
    float size_;
    Weight weight_;
    TextBlock block_;
    float bw_ = -1, bs_ = 0;
};

// FileIcon (FileIcon.qml)
struct IconSpec { std::string path, icon, glyph; bool isDir = false, isImage = false; };
void draw_file_icon(Canvas &c, Backend &b, const IconSpec &s, float x, float y, float size, float alpha = 1.f);

// a ring / donut arc: a0 in degrees (−90 = top), sweep in degrees
void draw_arc(Canvas &c, float cx, float cy, float r, float width, float a0, float sweep, Color col, bool round_cap);

// ---- drag and drop (DropTarget + the window's dragEnter/dragMove/dropOn)
} // namespace dsf
