// 하는 일: libdelayui 위젯의 바탕. 위젯 나무(부모/자식), 배치(Box 행/열, Stack), 스크롤(Scroll),
//          보이는 줄만 그리는 목록(ListView)과 격자(GridView), 짧은 움직임(Anim)이에요.
//          모양은 DelayUI(QML)와 같아요. 좌표는 모두 창 기준 논리 픽셀이에요.
// 부르는 곳: ui/controls.h, ui/edit.h, ui/window.h, libdelayui 를 쓰는 앱.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "gfx/canvas.h"
#include "gfx/text.h"
#include "wl/wl.h"

namespace ds::ui {

class Window;
class Scroll;
struct Size { float w = 0, h = 0; };
class Widget;
Size preferred(class Widget *w, float avail_w);   // measure() with fixed_w/h and min_w/h applied
bool mod_active(const char *xkb_mod_name);        // XKB_MOD_NAME_CTRL … held now
enum class Align { Fill, Start, Center, End };

// A short tween (hover fades, toggle knob, list motion). Drive it with go(); read it with v(). While it runs the
// window keeps frame callbacks coming and repaints the owner widget.
class Widget;
class Anim {
public:
    explicit Anim(float v = 0) : from_(v), to_(v) {}
    ~Anim();
    float v() const;
    float target() const { return to_; }
    void go(Widget *owner, float to, int ms);   // ms is scaled by the theme motion; 0 = jump
    void set(float v);                          // jump, no motion
    bool running() const { return win_ != nullptr; }
    bool tick(uint64_t now);                    // internal: false when finished
    Widget *owner = nullptr;
private:
    float from_, to_;
    uint64_t t0_ = 0;
    int ms_ = 0;
    Window *win_ = nullptr;
};

// A string drawn with one font size/weight; laid out again only when the text, width or scale changes.
struct Text {
    std::string str;
    float size = 13;
    Weight weight = Weight::Normal;
    const TextLayout &at(float scale, float max_w = 0) const;
private:
    mutable TextLayout lay_;
};

class Widget {
public:
    Widget() = default;
    virtual ~Widget();
    Widget(const Widget &) = delete;
    Widget &operator=(const Widget &) = delete;

    // ---- tree (a widget owns its children)
    template <class W, class... A> W *add(A &&...a) { return static_cast<W *>(adopt(new W(std::forward<A>(a)...))); }
    Widget *adopt(Widget *child);              // takes ownership
    void remove(Widget *child);                // deletes it
    void clear();                              // deletes every child
    const std::vector<Widget *> &children() const { return kids_; }
    Widget *parent() const { return parent_; }
    Window *window() const;

    // ---- geometry and layout hints
    Rect rect;                                 // window-logical, set by the parent's arrange()
    float fixed_w = -1, fixed_h = -1;          // >= 0: preferred size along that axis
    float min_w = 0, min_h = 0;
    float stretch = 0;                         // share of the extra space in a Box (0 = none)
    Align halign = Align::Fill, valign = Align::Fill;   // inside the space a Box gives it across its axis
    bool visible = true;
    bool enabled = true;                       // disabled: 40 % opacity look, no input
    std::string tip;                           // tooltip text (hover 600 ms)
    virtual Size measure(float avail_w);       // preferred size (default: fixed_w/h, else the children's union)
    virtual void arrange();                    // place the children inside rect (default: each fills rect)
    void place(const Rect &r) { rect = r; arrange(); }
    void set_visible(bool on);
    void set_enabled(bool on);
    void relayout();                           // the size wish changed: the window lays everything out again
    void update();                             // repaint this widget
    void update(const Rect &r);
    float scale() const;                       // device pixels per logical pixel of the window

    // ---- paint: draw yourself, then paint_children (default does just that)
    virtual void paint(Canvas &c, const Rect &dirty);
    void paint_children(Canvas &c, const Rect &dirty);
    virtual bool clips() const { return false; }  // children are clipped to rect (Scroll, lists)
    virtual Scroll *as_scroll() { return nullptr; }   // (no RTTI)
    virtual class Editable *as_editable() { return nullptr; }
    virtual uint32_t cursor_shape() const { return 0; }   // wp_cursor_shape_device_v1 shape; 0 = the parent's
    float op() const;                          // paint opacity: 0.4 when disabled (here or above) times the overlay fade

    // ---- input. Return true when used (unused events go to the parent).
    virtual Widget *hit(float x, float y);     // deepest visible, enabled widget at (x, y)
    virtual bool focusable() const { return false; }
    bool hovered() const;
    bool pressed() const;                      // the left button went down on it and is still held
    bool has_focus() const;
    bool focus_visible() const;                // focused by the keyboard (draw the focus ring)
    void focus();
    virtual void on_hover(bool) {}
    virtual bool on_press(float, float, int /*button*/) { return false; }   // BTN_LEFT/RIGHT/MIDDLE (linux/input)
    virtual void on_release(float, float, int) {}
    virtual void on_drag(float, float) {}       // pointer moved while pressed on this widget
    virtual void on_move(float, float) {}       // pointer moved over it (hover)
    virtual void on_click(float, float, int) {}
    virtual void on_double_click(float, float) {}
    virtual bool on_scroll(float /*dx*/, float /*dy*/) { return false; }   // logical pixels; dy > 0 = down
    virtual bool on_key(const KeyEvent &) { return false; }
    virtual void on_focus(bool) {}
    virtual void on_theme() {}                  // theme (dark/light/accent/font) changed: drop cached colours
    virtual void scrolled_into_view(const Rect &) {}
    // drag and drop target
    virtual bool on_drop_enter(const std::vector<std::string> &mimes) { (void)mimes; return false; }
    virtual void on_drop_leave() {}
    virtual bool on_drop_motion(float, float) { return true; }
    virtual void on_drop(const std::string &mime, const std::string &data, float x, float y) { (void)mime; (void)data; (void)x; (void)y; }
    virtual std::string drop_type(const std::vector<std::string> &mimes);   // the type to take (default text/uri-list, else text)

    void ensure_visible();                     // scroll the enclosing Scroll/list so rect is seen
    void theme_changed_tree();                 // on_theme() for this widget and every child

protected:
    std::vector<Widget *> kids_;
    Widget *parent_ = nullptr;
    Window *win_ = nullptr;                    // set on the root by Window; children ask their parent
    friend class Window;
};

// ---- layout containers
class Box : public Widget {
public:
    enum Dir { Row, Column };
    explicit Box(Dir d = Column, float spacing = 0) : dir(d), spacing(spacing) {}
    Dir dir;
    float spacing;
    float pad[4] = {0, 0, 0, 0};               // top right bottom left
    void padding(float all) { pad[0] = pad[1] = pad[2] = pad[3] = all; }
    void padding(float v, float h) { pad[0] = pad[2] = v; pad[1] = pad[3] = h; }
    Color bg{};                                // filled behind the children (a = 0: none)
    float radius = 0;
    Size measure(float avail_w) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
};
inline Box *row(float spacing = 0) { return new Box(Box::Row, spacing); }
inline Box *column(float spacing = 0) { return new Box(Box::Column, spacing); }

class Spacer : public Widget {
public:
    explicit Spacer(float size = 0, float stretch_ = 1) { fixed_w = fixed_h = size; stretch = stretch_; }
};

class Stack : public Widget {                 // every child fills rect; the last is on top
public:
    Size measure(float avail_w) override;
};

// Vertical scrolling with the DelayUI thin overlay bar (TScrollBar). The one child is laid out at its measured
// height; wheel, bar drag, PageUp/Down, Home/End.
class Scroll : public Widget {
public:
    Widget *content() const { return kids_.empty() ? nullptr : kids_[0]; }
    void set_content(Widget *w) { clear(); adopt(w); relayout(); }
    float offset() const { return off_; }
    void scroll_to(float y, bool smooth = true);
    void reveal(const Rect &r);                // scroll so r (window coords) is visible
    Size measure(float avail_w) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
    Scroll *as_scroll() override { return this; }
    bool clips() const override { return true; }
    Widget *hit(float x, float y) override;
    bool on_scroll(float dx, float dy) override;
    bool on_press(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_release(float x, float y, int b) override;
    void on_move(float x, float y) override;
    void on_hover(bool) override { update(); }
    bool on_key(const KeyEvent &e) override;
    float content_h() const { return ch_; }
protected:
    float off_ = 0, ch_ = 0, grab_ = -1;
    Anim smooth_, bar_;
    bool bar_hot_ = false;
    float max_off() const { return std::max(0.f, ch_ - rect.h); }
    void set_off(float y);
    Rect bar_rect() const;
    friend class ListView;
    friend class GridView;
};

// Rows of equal height, drawn only where they are seen (Files, Task Manager, Store lists). The model is the
// count and a paint callback; the list owns hover, selection (single or multi), keyboard navigation, scrolling.
class ListView : public Scroll {
public:
    struct RowState { bool hovered, selected, current, focused; };
    std::function<int()> count;
    std::function<void(Canvas &, int index, const Rect &r, const RowState &)> paint_row;
    std::function<void(int index)> activated;                  // double click / Enter
    std::function<void(int index, float x, float y)> context;  // right click (x, y window coords)
    std::function<void()> selection_changed;
    std::function<bool(int index)> drag_start;                 // pointer dragged from a row: start a drag, true = taken
    float row_h = 32;
    float gap = 0;                              // between rows
    float pad_top = 0, pad_bottom = 0;
    bool multi = false;                         // Ctrl/Shift selection
    int current() const { return cur_; }
    void set_current(int i, bool select = true);
    bool selected(int i) const;
    std::vector<int> selection() const;
    void select_all();
    void clear_selection();
    void reset();                               // the model changed: clamp, repaint
    int index_at(float x, float y) const;       // -1 = none
    Rect row_rect(int i) const;                 // window coords
    void reveal_row(int i);
    // Scroll
    Size measure(float avail_w) override;
    void arrange() override;
    void paint(Canvas &c, const Rect &dirty) override;
    Widget *hit(float x, float y) override { return Widget::hit(x, y); }
    bool focusable() const override { return true; }
    bool on_press(float x, float y, int b) override;
    void on_release(float x, float y, int b) override;
    void on_drag(float x, float y) override;
    void on_move(float x, float y) override;
    void on_hover(bool on) override;
    void on_double_click(float x, float y) override;
    bool on_key(const KeyEvent &e) override;
protected:
    int cur_ = -1, anchor_ = -1, hover_ = -1, press_row_ = -1;
    float press_x_ = 0, press_y_ = 0;
    bool drag_sent_ = false, bar_drag_ = false;
    std::vector<uint8_t> sel_;
    virtual int per_row() const { return 1; }
    virtual Rect cell(int i) const;
    void sel_resize();
    void click_select(int i, bool ctrl, bool shift);
};

// Equal cells in rows (Files icon view, Store grid, Settings wallpapers)
class GridView : public ListView {
public:
    float cell_w = 96;                          // the columns fill the width; cells keep this width
    float cell_gap = 8;
protected:
    int per_row() const override;
    Rect cell(int i) const override;
};

} // namespace ds::ui
