// 하는 일: 개인 설정·배경·색 페이지가 같이 쓰는 부품이에요: 겉모습 상태(Look), 바탕 화면 미리보기(PreviewThumb), 레이아웃 카드, 배경 사진 격자, 사진 고르기.
// 부르는 곳: pages/personalisation.cpp, background.cpp, colours.cpp, system.cpp(make_preview_thumb). 구현: pages/appearance_parts.cpp.
// Port of components/Appearance.qml, PreviewThumb.qml, LayoutCard.qml, FileDialogShim.qml.
#pragma once
#include <memory>
#include <pixman.h>
#include "components.h"
#include "s6ui.h"
#include "ui/portal.h"

namespace ds::settings::s6 {
using namespace ds::ui;

struct Accent { const char *name; uint32_t rgb; };
extern const Accent kAccents[11];
constexpr int kAccentCount = 11;
Color accent_of(const std::string &hex, Color fallback);

// Appearance.qml: the state the three pages show
struct Look {
    Json st = Json::obj(), walls = Json::arr();
    Json cur() const;                                   // the wallpaper that is set (also "내 사진")
    static std::string thumb(const Json &w, bool dark); // file to draw
    std::string mode_label() const;
    std::string wall_name() const;
    bool taskbar() const { return st["layout"].str() == "taskbar"; }
    Color accent() const;
    bool dark_now() const;                              // the mode applied to this moment
};
// appearance.state + appearance.wallpapers at once; done() when both came (the page may be gone: guarded)
void load_look(Page *p, Look *into, std::function<void()> done);
// the colour mode (light/dark/auto) on screen at once; the backend call saves it
void apply_mode_now(const std::string &mode);
void apply_accent_now(Color c);
bool dark_for(const std::string &mode);

// decoded wallpaper pictures: JPEG, WebP, PNG, SVG, cover-fitted and with rounded corners, on a worker thread
class WallPaint {
public:
    std::shared_ptr<bool> life = std::make_shared<bool>(true);
    // the picture for path at pw x ph device px with corner radius pr (device px); nullptr until it is decoded (w->update() then)
    pixman_image_t *get(Widget *w, const std::string &path, int pw, int ph, int pr);
};
void wall_cache_trim();

// 220x134 desktop preview: wallpaper, mini window, dock or taskbar
class PreviewThumb : public Widget {
public:
    std::string wallpaper, wallpaper_dark;   // wallpaper_dark: drawn on the right half when auto_mode
    bool dark = true, taskbar = false, auto_mode = false, has_accent = false, show_window = true;
    Color accent;
    float radius = theme::T::rMd;
    PreviewThumb(float w, float h) { fixed_w = w; fixed_h = h; }
    void paint(Canvas &c, const Rect &dirty) override;
    static void draw(Canvas &c, WallPaint &wp, Widget *w, const Rect &r, float radius, const std::string &wall, bool dark, Color accent, bool taskbar, bool win);
private:
    WallPaint wp_;
};

// 172x128 card: a picture of the dock / taskbar / split layout and its name
class LayoutCard : public Widget {
public:
    bool taskbar = false, split = false, selected = false;
    std::string label;
    std::function<void()> clicked;
    LayoutCard(std::string l, bool tb, bool sp) : taskbar(tb), split(sp), label(std::move(l)) { fixed_w = 172; fixed_h = 128; }
    ~LayoutCard() override;
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return 0; }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override;
    void on_hover(bool) override { update(); }
    void paint(Canvas &c, const Rect &dirty) override;
private:
    pixman_image_t *pic_ = nullptr;
    int pic_w_ = 0, pic_h_ = 0;
    uint32_t pic_key_ = 0;
};

// the three "적용할 모드" tiles: light, dark, auto (left light / right dark)
class ModeTile : public Widget {
public:
    std::string mode, label, wall_day, wall_night;
    bool selected = false;
    Color accent;
    bool taskbar = false;
    std::function<void()> clicked;
    ModeTile(std::string m, std::string l) : mode(std::move(m)), label(std::move(l)) { fixed_w = 120; fixed_h = 74 + 7 + 16; }
    bool focusable() const override { return true; }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override;
    void on_hover(bool) override { update(); }
    void paint(Canvas &c, const Rect &dirty) override;
private:
    WallPaint wp_;
};

// the wallpapers of 배경 > 사진 선택: 3 or 4 columns of 16:10 tiles
class WallGrid : public Widget {
public:
    Json walls = Json::arr();
    std::string selected_id;
    bool dark = true;
    std::function<void(const std::string &id)> picked;
    ~WallGrid() override = default;
    bool focusable() const override { return true; }
    Size measure(float w) override;
    void arrange() override {}
    bool on_press(float x, float y, int b) override { return b == 0x110 && index_at(x, y) >= 0; }
    void on_click(float x, float y, int b) override;
    void on_move(float x, float y) override { int i = index_at(x, y); if (i != hot_) { hot_ = i; update(); } }
    void on_hover(bool h) override { if (!h && hot_ != -1) { hot_ = -1; update(); } }
    bool on_key(const KeyEvent &e) override;
    void paint(Canvas &c, const Rect &dirty) override;
private:
    int cols_for(float w) const { return w > 560 ? 4 : 3; }
    Rect tile(int i) const;
    int index_at(float x, float y) const;
    int hot_ = -1, key_ = -1;
    WallPaint wp_;
};

// the 11 accent colours of 색 (6 per row, 40 px squares)
class AccentGrid : public Widget {
public:
    int current = 0;
    std::function<void(int)> hover_changed, picked;
    AccentGrid() = default;
    bool focusable() const override { return true; }
    Size measure(float) override { return {6 * 40 + 5 * 14.f, 2 * 40 + 14.f}; }
    bool on_press(float x, float y, int b) override { return b == 0x110 && index_at(x, y) >= 0; }
    void on_click(float x, float y, int b) override { int i = index_at(x, y); if (b == 0x110 && i >= 0 && picked) picked(i); }
    void on_move(float x, float y) override { int i = index_at(x, y); if (i != hot_) { hot_ = i; if (hover_changed) hover_changed(i); update(); } }
    void on_hover(bool h) override { if (!h && hot_ != -1) { hot_ = -1; if (hover_changed) hover_changed(-1); update(); } }
    bool on_key(const KeyEvent &e) override;
    void paint(Canvas &c, const Rect &dirty) override;
private:
    Rect tile(int i) const { return {rect.x + (i % 6) * 54.f, rect.y + (i / 6) * 54.f, 40, 40}; }
    int index_at(float x, float y) const { for (int i = 0; i < kAccentCount; i++) if (tile(i).contains(x, y)) return i; return -1; }
    int hot_ = -1, key_ = 0;
};

// widgets side by side, wrapping to the next line when the row is too wide (the QML GridLayout columns: 2 -> 1)
class Flow : public Widget {
public:
    float hgap, vgap;
    Flow(float h, float v) : hgap(h), vgap(v) {}
    Size measure(float avail) override;
    void arrange() override;
};

// the system image picker for 내 사진 사용 (FileDialogShim); the callback gets a local path
void pick_image(Page *p, std::function<void(const std::string &path)> cb);
} // namespace ds::settings::s6
