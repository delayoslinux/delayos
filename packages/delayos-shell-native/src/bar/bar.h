// 하는 일: 아래쪽 작업 표시줄/독(모니터마다 하나). 시작, 검색, 작업 보기, 고정/실행 중 앱, 오른쪽 상태 영역, 시계.
//          "split" 배치(기본)에서는 독에 앱만 있고, 상태 영역과 시계는 오른쪽 끝의 따로 떠 있는 시스템 묶음(SysGroup)에 있어요.
//          오른쪽 상태 영역 칸은 다른 모듈이 bar::add_status() 로 끼워 넣어요 (S3 트레이/네트워크/소리, S4 게임 모드 …).
// 부르는 곳: core/main.cpp (출력마다 Bar 를 만들어요).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "core/signal.h"
#include "gfx/text.h"
#include "ui/surface.h"

namespace ds {

namespace tasks { struct Window; }

// one item in the bar's right-hand status area, provided by another module
class StatusItem {
public:
    virtual ~StatusItem() = default;
    virtual float width(float bar_h) = 0;                       // logical px
    virtual void paint(Canvas &c, const Rect &r, bool hover, bool pressed) = 0;
    virtual void click(uint32_t button) = 0;                    // BTN_LEFT / BTN_RIGHT / BTN_MIDDLE
    virtual void scroll(float) {}
    virtual const char *popup() { return nullptr; }             // name of the popup it opens (active colour)
    // one line shown after the pointer rests on the item (empty = none). S3: network name + speed, never the IP.
    virtual std::string tooltip() { return {}; }
    // call to repaint this item (state changed); set by the bar
    std::function<void()> invalidate;
    std::function<void()> relayout;                             // width changed
};
namespace bar {
using StatusFactory = StatusItem *(*)();
// order: lower first (left). Below 1000 left of the clock (tray 300, network/volume/battery 600, IME …);
// 1000 and up right of the clock (none now; the bell is 100, the far left: 12-13 the clock is rightmost).
struct StatusReg { StatusReg(int order, StatusFactory f); };
// Logical px that the tray items (order 290..399, all of them together) may take on output `o` before the pill
// (split) or the status row (taskbar) comes within 16 px of the dock / task list. It counts everything except
// those items, so it does not change when the tray changes its own width. -1 = not laid out yet.
// room_changed: the dock width, layout, scale or another status item changed it (S3: tray overflow).
float tray_room(Output *o);
extern Signal<> room_changed;

// right-click on an app in the dock: the app menu (S3, session/appmenu). S3 sets `app_menu` from a static
// initializer; nullptr = no menu yet. Coordinates are logical, relative to the output.
struct AppMenuReq {
    std::string app;                      // desktop id ("org.delayos.Files")
    std::string name, icon;               // Name= and Icon= of its .desktop file (name falls back to the id)
    bool pinned = false, has_launcher = false;
    std::vector<tasks::Window *> wins;
    std::function<void()> toggle_pin;     // pin / unpin (the bar saves delayosrc [Dock] launchers)
    Output *output = nullptr;
    float x = 0, w = 0;                   // the app tile, output-logical
    float bar_top = 0;                    // distance from the output bottom edge to the top of the bar
};
extern void (*app_menu)(const AppMenuReq &);
// AL-06: a Windows-engine app (dock badge, top bar "Windows app"), by app id or desktop-file basename
bool windows_app(std::string_view id);
// AL-03: the first installed desktop id for a Metrics.apps key (files, store, notepad, calculator, settings,
// taskmanager, android, terminal, snip, drivers, welcome); an unknown key is taken as a desktop id. "" = none
std::string app_for(std::string_view key);
bool launch_key(std::string_view key);
// delayosrc [Shell] layout / [Dock] options changed (bar menu, Settings via SIGUSR1): every bar re-reads them
extern Signal<> config_changed;
// LY-03: "taskbar" (one full-width bar), "split" (floating dock + system group, the default of new users) or
// "dock" (top bar + floating dock). No key = an install from before 12.12: taskbar (delay-shell-layout status)
std::string layout_name();
}

// The system row: the registered status items (tray, IME 한/A, network, volume, battery …) and the clock.
// Lives at the right end of the taskbar, alone in the system group surface (split layout), or at the right of the
// top bar (dock layout: one-line "date  time", 24 px buttons). Not a surface: the owner forwards pointer events.
class StatusRow {
public:
    StatusRow(std::function<void(const Rect &)> inval, std::function<void()> relayout);
    ~StatusRow();
    float measure(float h, float scale);    // logical width of the whole row (items + clock)
    void place(float x) { x_ = x; arrange(); }
    float x() const { return x_; }
    float width() const { return w_; }
    bool contains(float x) const { return x >= x_ && x < x_ + w_; }
    void paint(Canvas &c, const Rect &dirty);
    void motion(float x, float y);
    void leave();
    void button(uint32_t button, bool pressed, float x, float y);
    void axis(float dy);
    static constexpr int kClock = 1000;
    // the host shows a tooltip for the item centred at `cx` (host-surface x); set by Bar / SysGroup
    std::function<void(float cx, const std::string &text)> tip;
    float fixed_width() const { return w_ - tray_w_; }   // measured width without the tray items (290..399)
    Output *out = nullptr;                  // the screen of the host bar (the clock lights for its own calendar)
    Surface *host = nullptr;                // the surface it is drawn in (PW-05: popups grow from the clicked item)
    bool topbar = false;                    // SA-03/SA-15: 24 px buttons, one-line date + time
    bool hovered() const { return hover_ >= 0; }
    bool animating() const;   // SA-23/24: the host keeps drawing while the row moves

private:
    // SA-23/24: from = slide offset at slide_t0 (old x − new x); in_t0 = a newly shown item settling in
    struct E { StatusItem *s; float x, w; float from = 0; uint64_t slide_t0 = 0, in_t0 = 0; };
    std::vector<std::pair<int, std::unique_ptr<StatusItem>>> items_;   // (order, item), sorted
    std::vector<E> ent_;
    TextLayout time_, date_;
    float x_ = 0, w_ = 0, h_ = 0, scale_ = 1, clock_x_ = 0, clock_w_ = 0;
    float tray_w_ = 0;
    float clock_from_ = 0;
    uint64_t clock_t0_ = 0, born_ = 0;   // SA-25: row motion is off for the first 2.5 s
    int hover_ = -1, press_ = -1, minute_id_ = -1;
    int tip_timer_ = -1;
    int pop_conn_ = -1;
    void tip_cancel();
    std::function<void(const Rect &)> inval_;
    std::function<void()> relayout_;
    void arrange();
    void update_clock();
    float btn_h() const;
    float clock_text_w() const;
    int hit(float x, float y) const;
    void inval(int i);
};

class SysGroup;
class TopBar;
class EdgeStrip;

class Bar : public Surface {
public:
    explicit Bar(Output *o);
    ~Bar() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    bool animating() override;
    void pointer_motion(float x, float y) override;
    void pointer_enter(float x, float y) override;
    void pointer_leave() override;
    void pointer_button(uint32_t button, bool pressed, float x, float y) override;
    void pointer_axis(float dx, float dy) override;
    static constexpr int kHeight = 43;     // taskbar mode (B-04)
    static constexpr int kDockH = 47;      // dock / system group (B-02)
    static constexpr int kDockGap = 17;    // floating gap to the screen edge (B-03)
    static constexpr int kTopH = 28;       // top bar (TB-01)
    // a floating dock at the bottom centre (split and dock layouts); false = the full-width taskbar
    static bool split_layout();
    // Win+1..9 (GS-08, delay-shell-activate dock-entry N): the N-th app of the dock, 1-based; false = none
    bool activate_entry(unsigned n);
    const std::string &layout_kind() const { return layout_; }
    void output_changed() override;   // a scale/resolution change: dock position + tray room again (K4)
    void closed() override;           // KWin closed the layer surface (invalid geometry): made again
    // B-49 auto-hide: the pointer reached the bottom edge / left the dock
    void reveal();
    void sys_hover(bool in);

private:
    enum Kind { Start, Search, TaskView, App, Trailing };
    struct Item {
        Kind kind;
        Item(Kind k) : kind(k) {}
        float x = 0, w = 0;
        std::string app;                  // desktop id (pinned or running)
        std::string icon;                 // Icon= of its .desktop file (else the id)
        std::string name;                 // Name= (tooltip)
        bool pinned = false, win_app = false;
        std::vector<tasks::Window *> wins;
        bool active() const;
        // motion (B-15/B-31 tile scale, B-33 indicator, B-42 reorder slide, B-40 launch bounce)
        float sc_from = 1, sc_to = 1; uint64_t sc_t0 = 0;
        float act_from = 0, act_to = 0; uint64_t act_t0 = 0;
        float slide_from = 0; uint64_t slide_t0 = 0;
        uint64_t launch_t0 = 0;
    };
    Bar(Output *o, const std::string &layout);
    const std::string layout_;
    const bool split_;
    std::vector<Item> items_;
    std::unique_ptr<StatusRow> row_;      // taskbar mode only
    std::unique_ptr<SysGroup> sys_;       // split layout only
    std::unique_ptr<TopBar> top_;         // dock layout only
    std::unique_ptr<EdgeStrip> edge_;     // auto-hide: the bottom edge that brings the dock back
    std::vector<std::string> pins_;
    std::string search_mode_ = "icon";
    bool show_taskview_ = true, locked_ = false, autohide_ = false, hidden_ = false, over_sys_ = false, over_ = false;
    bool rebuild_pending_ = false, menu_mine_ = false, menu_was_open_ = false;
    TextLayout search_label_;
    int hover_ = -1, press_ = -1;
    int task_conn_ = -1, theme_conn_ = -1, cfg_conn_ = -1, pop_conn_ = -1;
    int tip_timer_ = -1, geo_timer_ = -1, hide_timer_ = -1, bounce_timer_ = -1;
    float row_w_ = 0;                     // width of the item row (the dock's width in split mode)
    int dock_want_ = 0;                   // the dock width asked for (spec width is 0 while stretched by margins)
    // B-41..B-43 pin dragging
    bool lbtn_ = false;
    bool peek_hover_ = false, peek_press_ = false;   // SA-21: the show-desktop strip (taskbar, last 8 px)
    bool in_peek(float x) const { return row_ && !split_ && x >= float(w_) - 8; }
    void set_peek_hover(bool on);
    int drag_ = -1;                       // the dragged item while dragging
    float press_x_ = 0, drag_x_ = 0, grab_dx_ = 0;
    uint64_t drag_t0_ = 0;
    void read_config();
    void save_pins();
    void open_app_menu(const Item &it);
    void open_bar_menu(float x);
    void publish_room();                // bar::tray_room for this output
    float dock_left(float W) const;     // split: centred, moved left only when the system pill would go under it
    float taskbar_left() const;         // taskbar: the task row centred, moved left only when the status row would cover it
    void place_dock();
    void rebuild();                     // items from pins + windows
    void click_app(Item &it);           // left click on an app tile (also Win+1..9)
    void layout();
    int hit(float x, float y) const;
    void item_rect_invalidate(int i);
    Rect tile(const Item &it) const;
    void paint_item(Canvas &c, const Item &it, int idx);
    float item_scale(const Item &it) const;
    void retarget(int i);               // hover / press changed: new tile scale target
    void tip_schedule();
    void publish_geometry();            // B-45 (debounced)
    void schedule_hide();
    void hide_dock();
    void drop_pins(const std::vector<std::string> &uris);
};

// split layout: the floating system group at the bottom-right, same height, colour, radius and light
// edge as the dock, as wide as its row
class SysGroup : public Surface {
public:
    explicit SysGroup(Output *o);
    const StatusRow &row() const { return row_; }
    std::function<void()> on_fit;      // the bar republishes tray_room
    std::function<void(bool)> on_hover;   // auto-hide: the pointer is over the group
    ~SysGroup() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    void pointer_motion(float x, float y) override { row_.motion(x, y); }
    void pointer_enter(float x, float y) override { row_.motion(x, y); if (on_hover) on_hover(true); }
    void pointer_leave() override { row_.leave(); if (on_hover) on_hover(false); }
    void pointer_button(uint32_t b, bool p, float x, float y) override { row_.button(b, p, x, y); }
    bool animating() override { return row_.animating(); }
    void pointer_axis(float, float dy) override { row_.axis(dy); }

private:
    StatusRow row_;
    int theme_conn_ = -1;
    void fit();
};

// dock layout: the 28 px top bar (TB-01..13): DelayOS logo button, the active app's name, the status row at the right
class TopBar : public Surface {
public:
    explicit TopBar(Output *o);
    ~TopBar() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    bool animating() override;
    void pointer_motion(float x, float y) override;
    void pointer_enter(float x, float y) override { pointer_motion(x, y); }
    void pointer_leave() override;
    void pointer_button(uint32_t button, bool pressed, float x, float y) override;
    void pointer_axis(float, float dy) override { row_.axis(dy); }
    std::function<void()> on_fit;

private:
    StatusRow row_;
    TextLayout label_;
    std::string name_;
    int hover_ = 0, press_ = 0;            // 1 = logo
    uint64_t name_t0_ = 0;                 // TB-10
    int task_conn_ = -1, theme_conn_ = -1, pop_conn_ = -1;
    Rect logo() const;
    void update_name();
    void fit();
};

// floating DelayOS panel body: rounded panel colour + Delay Light top edge (B-05/B-06)
void paint_panel(Canvas &c, float w, float h, float radius);

} // namespace ds
