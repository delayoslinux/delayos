// 하는 일: libdelayui 앱 창. xdg-shell 창 하나(제목 표시줄은 KWin DelayOS 장식)에 위젯 나무를 그리고,
//          마우스/키보드/입력기/끌어 놓기를 알맞은 위젯에 보내요. 메뉴·대화상자·토스트는 창 안에 겹쳐 그려요
//          (DelayUI TMenu/TDialog/TToast 와 같은 방식).
// 부르는 곳: libdelayui 를 쓰는 앱, ui/controls.cpp (메뉴, 대화상자, 토스트).
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "ui/surface.h"
#include "ui/widget.h"

namespace ds::ui {

class Overlay;   // menus, dialogs, dropdown lists: drawn above the content, get input first

class Window : public Surface {
public:
    // app_id = the .desktop file name without ".desktop" (taskbar icon, KWin rules)
    Window(const std::string &title, const std::string &app_id, int w = 900, int h = 600);
    // a frameless full-screen layer over everything (Snip, Game Controls): no title bar, no taskbar entry, always on
    // top. keyboard: it takes the keys while shown (editors); false = never focused. bg: what is under the widgets
    // (default transparent; Snip: Color::black(.99f)). set_input_passthrough(true): clicks go to the window below.
    enum OverlayKind { FullScreenOverlay };
    Window(const std::string &name, OverlayKind, bool keyboard);
    Color bg{0, 0, 0, 0};
    void set_input_passthrough(bool on);
    bool overlay() const { return overlay_; }
    // focus: with a token from another client (xdg-activation), or the app's own (raise after a D-Bus "open")
    void activate(const std::string &token = {});
    void raise() { activate(); }
    ~Window() override;

    void set_root(Widget *w);                 // takes ownership; the content of the window
    Widget *root() const { return root_; }
    using Surface::set_title;

    // close: the title bar button / Alt+F4 call on_close; return false to keep the window (unsaved changes).
    // Default: hide, and the app quits after its last window closed (App::quit_on_last_window).
    std::function<bool()> on_close;
    void close();

    // ---- focus
    Widget *focused() const { return focus_; }
    void set_focus(Widget *w, bool by_keyboard = false);
    void focus_next(bool forward);            // Tab / Shift+Tab
    bool keyboard_focus_visible() const { return kb_focus_; }

    // ---- keys not used by any widget: shortcuts. Return true when used.
    std::function<bool(const KeyEvent &)> on_key;

    // ---- overlays (internal API for menus, dialogs, dropdowns)
    void push_overlay(Overlay *o);            // takes ownership
    void pop_overlay(Overlay *o);             // deletes it (after its close motion)
    const std::vector<Overlay *> &overlays() const { return overlays_; }

    // DelayUI TToast: a pill at the bottom centre for 2.4 s
    void toast(const std::string &text, const std::string &glyph = "");
    Rect toast_area{};                        // centre the toast over this part (Settings: the content, not the sidebar); w = 0: the window

    // ---- the window has the keyboard focus (Qt.application.state Active): pause refresh timers when false
    bool active() const { return activated(); }
    std::function<void(bool active)> on_active_changed;

    // ---- size memory (~/.local/state/delayos/windows.json, shared with the Python apps' winmem):
    // call before the window is shown; the last windowed size and maximised state come back (clamped to the screen)
    // and are written when the window closes. The default size is always clamped to the screen.
    // ---- content zoom (DelayStrap "page zoom"): layout and drawing at z times the size (0.5 .. 3); the window keeps its size
    void set_zoom(float z);
    float zoom() const { return content_zoom(); }
    // Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0 change the zoom in [min, max] (steps of 0.1); changed gets the new value
    void enable_zoom_keys(float min, float max, std::function<void(float)> changed = {});
    void remember_size(const std::string &app_id);
    void save_size();

    // ---- files dropped on the window outside any widget that takes them
    std::function<void(const std::vector<std::string> &uris)> on_files_dropped;

    // ---- internal
    void request_layout() { layout_dirty_ = true; invalidate(); }
    void add_anim(Anim *a);
    void remove_anim(Anim *a);
    void widget_gone(Widget *w);              // a widget is being deleted: forget it everywhere
    float mouse_x() const { return mx_; }
    float mouse_y() const { return my_; }
    Widget *hovered_widget() const { return hover_; }
    Widget *pressed_widget() const { return press_; }
    void tooltip_hide();
    void ime_update();                        // the focused editor changed its text/caret: tell the input method
    bool keyboard_in() const { return kb_in_; }
    static float paint_opacity;               // internal: overlay fade while it paints
    static const std::vector<Window *> &all();   // every open Window of the app

    // Surface
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    bool animating() override;
    void pointer_enter(float x, float y) override;
    void pointer_motion(float x, float y) override;
    void pointer_leave() override;
    void pointer_button(uint32_t button, bool pressed, float x, float y) override;
    void pointer_axis(float dx, float dy) override;
    void key(const KeyEvent &e) override;
    void keyboard_enter() override;
    void keyboard_leave() override;
    void close_requested() override;
    void state_changed() override;
    void map_changed() override;
    bool drop_enter(float x, float y, const std::vector<std::string> &mimes) override;
    bool drop_motion(float x, float y) override;
    void drop_leave() override;
    void drop(const std::string &mime, const std::string &data, float x, float y) override;

private:
    Widget *root_ = nullptr;
    bool overlay_ = false, passthrough_ = false;
    void apply_input(bool commit);
    Widget *focus_ = nullptr, *hover_ = nullptr, *press_ = nullptr, *drop_w_ = nullptr;
    std::vector<Overlay *> overlays_;
    std::vector<Anim *> anims_;
    bool layout_dirty_ = true, kb_focus_ = false, kb_in_ = false;
    float mx_ = -1, my_ = -1, press_x_ = 0, press_y_ = 0;
    int press_btn_ = 0;
    uint64_t last_click_us_ = 0;
    float last_click_x_ = 0, last_click_y_ = 0;
    int tip_timer_ = -1, theme_conn_ = -1;
    Widget *tip_w_ = nullptr;
    std::string tip_text_;
    Rect tip_rect_{};
    TextLayout tip_lay_;
    struct Toast { std::string text, glyph; Anim a; int timer = -1; TextLayout lay; } toast_;
    bool was_active_ = false;
    std::string mem_id_;
    int mem_w_ = 0, mem_h_ = 0;
    bool mem_max_ = false;
    void layout_now();
    void hover_at(float x, float y);
    Widget *target_at(float x, float y);
    void tooltip_arm(Widget *w);
    void paint_toast(Canvas &c);
    float cw_() const { return float(w_) / content_zoom(); }   // the content size (zoom)
    float ch_() const { return float(h_) / content_zoom(); }
    void paint_content(Canvas &c, const Rect &dirty);
    bool zoom_step(int dir);
    Rect toast_band() const { Rect A = toast_area.w > 0 ? toast_area : Rect{0, 0, cw_(), ch_()}; return {A.x, A.y + A.h - 120, A.w, 120}; }
    void collect_focusable(Widget *w, std::vector<Widget *> &out);
};

// Something drawn above the window content (menu, dialog, dropdown list). Gets the input first; a click
// outside closes it when `modal` is false.
class Overlay : public Widget {
public:
    bool modal = false;                       // dialogs: scrim, input outside is swallowed
    bool closing = false;
    Anim show_anim{0};
    std::function<void()> closed;
    virtual void dismiss();                   // play the close motion, then pop
    virtual bool key(const KeyEvent &e);      // Escape = dismiss
    void layout_in(const Rect &win);          // place itself; default: measure, centre
    virtual void position(const Rect &win);
};

} // namespace ds::ui
