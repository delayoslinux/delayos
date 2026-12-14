// 하는 일: 스토어 화면 부품이에요 (앱 카드, 타일 격자, 설치 버튼, 알약 탭, 흐름 배치, 머리 그림 등).
// 부르는 곳: store/pages.cpp, store/pages2.cpp, store/app.cpp
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "state.h"

namespace ds::store::ui {

ds::Color darker(ds::Color c, float f);
ds::Color lighter(ds::Color c, float f);
ds::Color mixc(ds::Color a, ds::Color b, float t);
void glyph(ds::Canvas &c, const std::string &name, float cx, float cy, float size, ds::Color col, float stroke = 1.5f);   // "g:web" or a theme icon name
std::string gn(const std::string &qml_name);   // a QML icon name -> the toolkit glyph name ("g:web" -> "web", "go-home" -> "home")
std::string cached_image(const std::string &url_or_path);   // remote images land in ~/.cache/delayos/store/img (starts the download); "" until there

// a block of wrapped text with a cache (the layout is rebuilt only when the width, scale or text changes)
struct Block {
    ds::TextBlock b;
    std::string key;
    float size = 12;
    ds::Weight weight = ds::Weight::Normal;
    int max_lines = 0;
    const ds::TextBlock &at(const std::string &text, float w, float scale);
};

// children flow left to right and wrap; uniform mode: columns of at least cell_min wide fill the width
class Flow : public u::Widget {
public:
    float gap_x = 12, gap_y = 12;
    float cell_min = 0;          // > 0: equal cells (tile grid)
    float cell_h = 0;            // uniform mode: every cell this high
    int max_cols = 0;            // uniform mode: at most this many columns (0 = no limit)
    u::Size measure(float avail_w) override;
    void arrange() override;
    int cols(float w) const;
private:
    struct Pos { float x, y, w, h; };
    std::vector<Pos> lay(float w, float &total_h) const;
};

// the install control (설치 / 받기 / 열기 -> a pill that fills -> 열기); used by AppCard and the app page
void draw_action(ds::Canvas &c, const ds::Rect &r, const Json &app, bool big, bool hover);
void action_click(const Json &app);

class ActionPill : public u::Widget {
public:
    explicit ActionPill(Json a = Json::obj(), bool big = true) : app(std::move(a)), big(big) {}
    Json app;
    bool big;
    u::Size measure(float) override { return {big ? 210.f : 96.f, big ? 40.f : 30.f}; }
    void paint(ds::Canvas &c, const ds::Rect &) override;
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110) action_click(app); }
    bool on_key(const ds::KeyEvent &e) override;
};

class AppCard : public u::Widget {
public:
    AppCard(Json a, bool show_dev);
    Json app;
    bool show_dev;
    std::function<void(const Json &)> open;
    u::Size measure(float avail_w) override { return {avail_w > 0 ? avail_w : 215, 210}; }
    void paint(ds::Canvas &c, const ds::Rect &) override;
    bool focusable() const override { return true; }
    void on_hover(bool) override { act_hov_ = false; update(); }
    void on_move(float x, float y) override;
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float x, float y, int b) override;
    bool on_key(const ds::KeyEvent &e) override;
    uint32_t cursor_shape() const override { return 0; }
private:
    u::Text name_, line_;
    Block sum_;
    bool act_hov_ = false;
    ds::Rect act_rect() const { return {rect.x + 16, rect.y + rect.h - 46, rect.w - 32, 32}; }
};

class TileGrid : public Flow {
public:
    explicit TileGrid(bool show_dev = false) : show_dev(show_dev) { cell_min = 210; cell_h = 210; }
    bool show_dev;
    std::function<void(const Json &)> open;
    void set_apps(const Json &apps);
    size_t count = 0;
};

// pill tabs (categories): [{id,label,icon,tone,count}]
class PillTabs : public Flow {
public:
    PillTabs() { gap_x = 8; gap_y = 8; }
    std::string current;
    std::function<void(const std::string &)> picked;
    void set_items(const std::vector<Json> &items);
    void set_current(const std::string &id);
};

// a clickable text row of the page: title + sub + "모두 보기"
void confirm_remove(const std::string &name, std::function<void()> go);
u::Widget *section_head(const std::string &title, const std::string &sub = {}, std::function<void()> more = {});

class Hero : public u::Widget {
public:
    bool windows = true;
    Json icons = Json::obj();
    u::Size measure(float avail_w) override;
    void paint(ds::Canvas &c, const ds::Rect &) override;
private:
    struct It { const char *g; std::string a, b; };
    std::vector<It> feats() const;
    float head_h(float w, float scale);                      // the height of the words above the feature rows
    float row_h(int row, float colw, float scale);           // a feature row wraps its two texts under each other
    u::Text brand_, title_;
    Block sub_, bl_[4][2];
};

class LiteBanner : public u::Box {
public:
    LiteBanner();
    ~LiteBanner() override;
    void refresh();
private:
    u::Icon *ic_ = nullptr;
    u::Label *title_ = nullptr, *text_ = nullptr, *prog_ = nullptr;
    u::ProgressBar *bar_ = nullptr;
    u::Button *btn_ = nullptr;
    int cid_ = 0, eid_ = 0;
    u::Size measure(float avail_w) override;
    void paint(ds::Canvas &c, const ds::Rect &d) override;
};

class RecommendedRow : public u::Box {
public:
    RecommendedRow();
    ~RecommendedRow() override;
    void load();
    void refresh();
private:
    Alive alive_;
    Json apps_;
    u::Label *title_ = nullptr, *sub_ = nullptr;
    u::Button *btn_ = nullptr;
    Flow *chips_ = nullptr;
    int cid_ = 0, eid_ = 0;
    void rebuild();
    void paint(ds::Canvas &c, const ds::Rect &d) override;
    bool wanted(const Json &a) const;
};

// the page base: a Scroll with a content column; reshow() runs when the page is shown again
class Page : public u::Scroll {
public:
    Page();
    u::Box *col = nullptr;                  // the content column (spacing 16)
    virtual void reshow() { scroll_to(0, false); }
    template <class W, class... A> W *put(A &&...a) { return col->add<W>(std::forward<A>(a)...); }
    u::Label *heading(const std::string &t, float size = 28, ds::Weight w = ds::Weight::SemiBold);
    u::Label *sub_label(const std::string &t, float size = 13);
    u::Widget *busy();                       // an indeterminate bar, centred
    Alive alive_;                            // see call()
};

} // namespace ds::store::ui

namespace ds::store::ui {
// "Proton 권장": the Lite edition has no Proton (ProtonCard.qml)
class ProtonCard : public u::Box {
public:
    explicit ProtonCard(bool compact = false, bool show = true);
    ~ProtonCard() override;
    bool show_card;
    void refresh();
private:
    bool compact_;
    u::Label *title_ = nullptr, *text_ = nullptr, *prog_ = nullptr;
    u::ProgressBar *bar_ = nullptr;
    u::Button *btn_ = nullptr;
    int cid_ = 0, eid_ = 0;
    void paint(ds::Canvas &c, const ds::Rect &d) override;
};
// one app icon (a path, a web address or a theme icon name)
class AppIconW : public u::Widget {
public:
    AppIconW(std::string icon, float size) : icon(std::move(icon)), size(size) { fixed_w = fixed_h = size; }
    std::string icon;
    float size;
    u::Size measure(float) override { return {size, size}; }
    void paint(ds::Canvas &c, const ds::Rect &) override { draw_app_icon(c, this, icon, rect); }
};
} // namespace ds::store::ui

namespace ds::store::ui {
// a horizontal gradient in a rounded rectangle (stops: position 0..1 and colour); strips of a few pixels
struct GradStop { float at; ds::Color c; };
void hgrad_round(ds::Canvas &c, const ds::Rect &r, float radius, const std::vector<GradStop> &stops);
} // namespace ds::store::ui
