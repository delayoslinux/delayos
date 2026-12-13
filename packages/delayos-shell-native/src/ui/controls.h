// 하는 일: libdelayui 컨트롤. DelayUI(QML) 의 T* 컨트롤과 같은 모양·크기·색·움직임이에요
//          (TButton, TIconButton, TToggle, TCheckBox, TSlider, TProgressBar, TSegmented, TDropdown, TTabStrip,
//          TNavItem, TSectionHeader, TPageTitle, TCard, TRow, TMenu, TDialog).
// 부르는 곳: libdelayui 를 쓰는 앱.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "ui/widget.h"
#include "ui/window.h"

namespace ds::ui {

// Theme colour roles for labels (DelayUI TText)
enum class Tone { Primary, Secondary, Muted, Accent, Danger, OnAccent };
Color tone_color(Tone t);

// TText: one line (elided) or wrapped text
class Label : public Widget {
public:
    explicit Label(std::string text = {}, float size = 13, Weight w = Weight::Normal);
    void set_text(const std::string &t);
    const std::string &text() const { return t_.str; }
    Tone tone = Tone::Primary;
    Color color{};                            // a > 0 overrides tone
    bool wrap = false;                        // several lines (max_lines 0 = all)
    int max_lines = 0;
    Align text_align = Align::Start;          // Start / Center / End
    void set_size(float s, Weight w = Weight::Normal) { t_.size = s; t_.weight = w; relayout(); }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
private:
    Text t_;
    mutable TextBlock block_;
    mutable float block_w_ = -1, block_s_ = 0;
};

// TIcon: a glyphs.js line icon ("folder", "search" …) or a theme/desktop icon name or file path (full colour)
class Icon : public Widget {
public:
    explicit Icon(std::string name = {}, float size = 16);
    void set(const std::string &name) { name_ = name; update(); }
    float size;
    float stroke = 1.5f;
    Tone tone = Tone::Secondary;
    Color color{};
    bool full_colour = false;                 // a theme icon / image file instead of a line glyph
    Size measure(float) override { return {size, size}; }
    void paint(Canvas &c, const Rect &dirty) override;
private:
    std::string name_;
};
// draw helpers (also used by apps that paint their own rows)
void draw_glyph(Canvas &c, const std::string &name, float cx, float cy, float size, Color col, float stroke = 1.5f);
void draw_icon(Canvas &c, const std::string &name, const Rect &r);   // full-colour theme icon / file
// 0.3.0-11: drop the glyph, icon, file-icon and picture caches and give freed heap back (call after the app
// has been idle a while; the next paint rasterises what it needs again)
void trim_caches();

// TButton
class Button : public Widget {
public:
    enum Variant { Default, Accent, Ghost, Subtle, Danger, Link };   // Link (0.3.0-7): accent text, no fill (SButton kind "link")
    explicit Button(std::string text = {}, std::function<void()> clicked = {});
    Variant variant = Default;
    std::string glyph;                        // TButton iconName
    bool chevron = false;
    bool checkable = false, checked = false;
    bool semibold = false;
    float radius = -1;                        // -1 = pill (height / 2)
    float font_size = 13;
    std::function<void()> clicked;
    void set_text(const std::string &t) { t_.str = t; relayout(); }
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { hov_.go(this, hovered() ? 1 : 0, 140); }
    bool on_press(float, float, int b) override;
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override;
    bool on_key(const KeyEvent &e) override;
protected:
    Text t_;
    Anim hov_;
    void activate();
};

// TIconButton: 32 px icon-only button with a tooltip
class IconButton : public Button {
public:
    explicit IconButton(std::string glyph_, std::function<void()> clicked_ = {}, std::string tip_ = {});
    float box = 32, icon_size = 16;
    bool danger_hover = false;
    Size measure(float) override { return {box, box}; }
    void paint(Canvas &c, const Rect &dirty) override;
};

// TToggle: 40×20 switch, "켬/끔" label on the left
class Toggle : public Widget {
public:
    explicit Toggle(bool on = false, std::function<void(bool)> changed = {});
    bool checked() const { return on_; }
    void set_checked(bool on, bool animate = true);
    bool show_state = true;
    std::string on_text, off_text, text;      // text overrides the state label
    std::function<void(bool)> changed;
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override;
    bool on_key(const KeyEvent &e) override;
private:
    bool on_;
    Anim pos_;
    Text lab_;
};

// TCheckBox: 18 px box, label on the right
class CheckBox : public Widget {
public:
    explicit CheckBox(std::string text = {}, bool on = false, std::function<void(bool)> changed = {});
    bool checked() const { return on_; }
    void set_checked(bool on) { on_ = on; update(); }
    bool partial = false;
    std::function<void(bool)> changed;
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override;
    bool on_key(const KeyEvent &e) override;
private:
    bool on_;
    Text t_;
};

// TSlider: 3 px track, 12/14 px accent handle, value bubble while dragging
class Slider : public Widget {
public:
    Slider(float from = 0, float to = 100, float value = 0, std::function<void(float)> changed = {});
    float from, to, step = 0;                 // step 0 = continuous
    float value() const { return v_; }
    void set_value(float v);
    std::string value_text;                   // bubble text (default: the value, or % when the range is < 10)
    std::function<std::string(float)> format; // bubble text from the value
    std::function<void(float)> changed;       // while dragging
    std::function<void(float)> released;      // drag finished
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { update(); }
    bool on_press(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_release(float x, float y, int b) override;
    bool on_scroll(float dx, float dy) override;
    bool on_key(const KeyEvent &e) override;
private:
    float v_;
    Anim bub_;
    void from_x(float x);
};

// TProgressBar
class ProgressBar : public Widget {
public:
    explicit ProgressBar(float value = 0) : v_(value) { fixed_h = 4; }
    void set_value(float v);                  // 0..1
    bool indeterminate = false;
    float thickness = 4;
    Size measure(float) override { return {120, thickness}; }
    void paint(Canvas &c, const Rect &dirty) override;
private:
    float v_;
    Anim a_;
    uint64_t t0_ = 0;
    friend class Window;
};

// TSegmented
class Segmented : public Widget {
public:
    struct Item { std::string text, glyph; };
    explicit Segmented(std::vector<Item> items = {}, int current = 0, std::function<void(int)> changed = {});
    void set_items(std::vector<Item> items);
    int current() const { return cur_; }
    void set_current(int i);
    float segment_w = 0;                      // 0 = size to content
    std::function<void(int)> changed;
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_move(float x, float y) override;
    void on_hover(bool) override { hov_ = -1; update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float x, float y, int b) override;
    bool on_key(const KeyEvent &e) override;
private:
    std::vector<Item> items_;
    std::vector<Text> texts_;
    int cur_, hov_ = -1;
    std::vector<float> xs_;
    int at(float x) const;
};

// TMenu (+ TMenuItem, TMenuSeparator): a context menu inside the window
struct MenuItem {
    std::string text, glyph, shortcut;
    std::function<void()> fn;
    bool enabled = true, checkable = false, checked = false, danger = false, separator = false;
    std::vector<MenuItem> sub;
    static MenuItem sep() { MenuItem m; m.separator = true; return m; }
};
class Menu : public Overlay {
public:
    // x, y: window coords of the click (the menu opens below/right, flipped to stay inside)
    static Menu *popup(Window *w, float x, float y, std::vector<MenuItem> items, float min_w = 220);
    std::vector<MenuItem> items;
    float min_w = 220;
    Size measure(float avail_w) override;
    void position(const Rect &win) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_move(float x, float y) override;
    void on_hover(bool on) override { if (!on) { hot_ = -1; update(); } }
    bool on_press(float, float, int) override { return true; }
    void on_click(float x, float y, int b) override;
    bool key(const KeyEvent &e) override;
    void dismiss() override;
    bool on_scroll(float dx, float dy) override;
    float max_h = 0;                          // 0 = up to the window height; Dropdown: 360 (TDropdown), then it scrolls
    void reveal(int i, bool centre = false);  // scroll item i into view
    Menu *parent_menu = nullptr, *child = nullptr;
    float at_x = 0, at_y = 0;
private:
    int hot_ = -1;
    float scroll_ = 0, content_h_ = 0;
    bool placed_ = false;
    std::vector<float> ys_;                   // top of each item inside the content
    float view_h() const { return rect.h - 10; }
    std::vector<Text> texts_, keys_;
    int at(float y) const;
    void open_sub(int i);
    void run(int i);
};

// TDropdown: 163×32 field-looking button; the list is a Menu with check marks
class Dropdown : public Button {
public:
    explicit Dropdown(std::vector<std::string> items = {}, int current = 0, std::function<void(int)> changed = {});
    void set_items(std::vector<std::string> items);
    int current() const { return cur_; }
    void set_current(int i);
    bool flat = false;
    std::function<void(int)> changed;
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
private:
    std::vector<std::string> items_;
    int cur_;
};

// TDialog: modal card with scrim (title, text, buttons, optional extra widget under the text)
class Dialog : public Overlay {
public:
    // buttons left to right; accent = index drawn as the accent button; cancel = Escape / scrim
    static Dialog *open(Window *w, std::string title, std::string text, std::vector<std::string> buttons,
                        std::function<void(int)> done, int accent = 0, int cancel = -1, Widget *extra = nullptr);
    float width = 400;
    Size measure(float avail_w) override;
    void position(const Rect &win) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
    bool key(const KeyEvent &e) override;
    void finish(int i);
    Widget *hit(float x, float y) override;
private:
    Label *title_ = nullptr, *text_ = nullptr;
    Widget *extra_ = nullptr;
    Box *buttons_ = nullptr;
    std::function<void(int)> done_;
    int cancel_ = -1;
};

// TTabStrip: browser-like tabs (Files, Notepad)
class TabStrip : public Widget {
public:
    struct Tab { std::string title, glyph, icon; bool dirty = false; };
    std::vector<Tab> tabs;
    int current = 0;
    float tab_max_w = 160;
    bool show_add = true;
    std::function<void(int)> activated, close_requested;
    std::function<void()> add_requested;
    std::function<void(int from, int to)> move_requested;
    void changed() { texts_.clear(); update(); }   // call after editing tabs
    Size measure(float avail_w) override { (void)avail_w; return {200, 36}; }
    void paint(Canvas &c, const Rect &dirty) override;
    void on_move(float x, float y) override;
    void on_hover(bool on) override { if (!on) { hov_ = -1; hot_x_ = -1; update(); } }
    bool on_press(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_click(float x, float y, int b) override;
private:
    std::vector<Text> texts_;
    int hov_ = -1, hot_x_ = -1, drag_ = -1;
    float tab_w() const;
    int at(float x) const;
    Rect close_rect(int i) const;
    Rect add_rect() const;
};

// TNavItem: sidebar item ("soft": accent-soft 32 px; "settings": #37373C 40 px Semibold)
class NavItem : public Widget {
public:
    NavItem(std::string text, std::string glyph = {}, std::function<void()> clicked = {});
    bool selected = false, settings_style = false, collapsed = false;
    std::string badge, icon;                  // icon: full-colour theme icon instead of the glyph
    float icon_size = 16;
    bool icon_tile = false;                   // Settings sidebar: the icon on a 28 px tile (#2C2F37 dark / #FFF light, 1 px rim)
    std::function<void()> clicked;
    void set_selected(bool on) { selected = on; update(); }
    bool focusable() const override { return true; }
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override;
private:
    Text t_, b_;
    std::string glyph_;
};

// TSectionHeader
class SectionHeader : public Widget {
public:
    explicit SectionHeader(std::string text, std::string glyph = {}, bool small = false);
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
private:
    Text t_;
    std::string glyph_;
    bool small_;
};

// TPageTitle: 28 px breadcrumb
class PageTitle : public Widget {
public:
    explicit PageTitle(std::vector<std::string> path = {});
    void set_path(std::vector<std::string> p) { path_ = std::move(p); texts_.clear(); relayout(); }
    std::function<void(int)> crumb_clicked;
    float size = 28;
    Size measure(float avail_w) override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_move(float x, float y) override;
    void on_hover(bool) override { hov_ = -1; update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float x, float y, int b) override;
private:
    std::vector<std::string> path_;
    std::vector<Text> texts_;
    std::vector<float> xs_;
    int hov_ = -1;
    void build() const;
};

// TCard: a card surface (radius 16) with hover light; children inside
class Card : public Box {
public:
    Card() : Box(Column) { padding(16); }
    bool hoverable = false, clickable = false, selected = false;
    std::function<void()> clicked, right_clicked, double_clicked;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { if (hoverable || clickable) light_.go(this, hovered() ? 1 : 0, 160); }
    bool on_press(float, float, int b) override { return (clickable && (b == 0x110 || b == 0x111)); }
    void on_click(float, float, int b) override;
    void on_double_click(float, float) override { if (double_clicked) double_clicked(); }
private:
    Anim light_;
};

// TRow: Settings row, 58 px: icon tile, title, subtitle, a control at the right (add it as the child)
class SettingsRow : public Widget {
public:
    SettingsRow(std::string title, std::string subtitle = {}, std::string glyph = {});
    ~SettingsRow() override;
    // 0.3.0-7 (SRow parity; state kept in controls.cpp): the row draws its own card (Theme.card, rMd, hairline
    // border, cardHover when clickable), and the subtitle wraps to at most `lines` lines (SRow: 2).
    void set_card(bool on);
    bool card() const;
    void set_subtitle_lines(int lines);
    int subtitle_lines() const;
    void set_control(Widget *w);              // takes ownership
    void set_title(const std::string &t) { title_.str = t; update(); }
    void set_subtitle(const std::string &t) { sub_.str = t; relayout(); }
    bool chevron = false, expandable = false, expanded = false;
    std::string icon;                         // full-colour image instead of the glyph tile
    std::string tile_icon;                    // a theme icon (audio-volume-high) drawn as a tinted 16 px mask on the tile
    std::function<void()> clicked;
    void highlight();                         // accent ring flash (search result jump)
    bool focusable() const override { return chevron || expandable; }
    Size measure(float avail_w) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void on_hover(bool) override { if (chevron || expandable) light_.go(this, hovered() ? 1 : 0, 160); }
    bool on_press(float, float, int b) override { return (chevron || expandable) && b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override;
private:
    Text title_, sub_;
    std::string glyph_;
    Widget *control_ = nullptr;
    Anim light_, flash_;
    int flash_timer_ = -1;
};

// the DelayUI list row look (selected accent-soft, hover, keyboard focus ring) for ListView::paint_row
void draw_row_bg(Canvas &c, const Rect &r, const ListView::RowState &st, float radius = 12);

class Separator : public Widget {
public:
    Separator() { fixed_h = 1; }
    Size measure(float) override { return {1, 1}; }
    void paint(Canvas &c, const Rect &) override;
};

} // namespace ds::ui
