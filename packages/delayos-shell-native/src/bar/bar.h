// 하는 일: 아래쪽 작업 표시줄/독(모니터마다 하나). 시작, 검색, 작업 보기, 고정/실행 중 앱, 오른쪽 상태 영역, 시계.
//          "split" 배치(기본)에서는 독에 앱만 있고, 상태 영역과 시계는 오른쪽 끝의 따로 떠 있는 시스템 묶음(SysGroup)에 있어요.
//          오른쪽 상태 영역 칸은 다른 모듈이 bar::add_status() 로 끼워 넣어요 (S3 트레이/네트워크/소리, S4 게임 모드 …).
// 부르는 곳: core/main.cpp (출력마다 Bar 를 만들어요).
#pragma once
#include <functional>
#include <memory>
#include <string>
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
// 1000 and up right of the clock (notification bell 1100).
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
}

// The system row: the registered status items (tray, IME 한/A, network, volume, battery …) and the
// two-line clock (time over date). Lives at the right end of the taskbar, or alone in the system group
// surface of the split layout. Not a surface itself: the owner forwards pointer events and paints it.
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

private:
    struct E { StatusItem *s; float x, w; };
    std::vector<std::pair<int, std::unique_ptr<StatusItem>>> items_;   // (order, item), sorted
    std::vector<E> ent_;
    TextLayout time_, date_;
    float x_ = 0, w_ = 0, h_ = 0, scale_ = 1, clock_x_ = 0, clock_w_ = 0;
    float tray_w_ = 0;
    int hover_ = -1, press_ = -1, minute_id_ = -1;
    int tip_timer_ = -1;
    int pop_conn_ = -1;
    void tip_cancel();
    std::function<void(const Rect &)> inval_;
    std::function<void()> relayout_;
    void arrange();
    void update_clock();
    int hit(float x, float y) const;
    void inval(int i);
};

class SysGroup;

class Bar : public Surface {
public:
    explicit Bar(Output *o);
    ~Bar() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    bool animating() override;
    void pointer_motion(float x, float y) override;
    void pointer_enter(float x, float y) override { pointer_motion(x, y); }
    void pointer_leave() override;
    void pointer_button(uint32_t button, bool pressed, float x, float y) override;
    void pointer_axis(float dx, float dy) override;
    static constexpr int kHeight = 43;     // taskbar mode (B-04)
    static constexpr int kDockH = 47;      // dock / system group (B-02)
    static constexpr int kDockGap = 17;    // floating gap to the screen edge (B-03)
    // delayosrc [Shell] layout: "taskbar" = one full-width bar; anything else = split (centred dock with
    // the apps only + the separate system group at the right). "dock" (top bar + dock) is split too until
    // the native top bar exists.
    static bool split_layout();

private:
    enum Kind { Start, Search, TaskView, App, Trailing };
    struct Item {
        Kind kind;
        Item(Kind k) : kind(k) {}
        float x = 0, w = 0;
        std::string app;                  // desktop id (pinned or running)
        std::string icon;                 // Icon= of its .desktop file (else the id)
        bool pinned = false;
        std::vector<tasks::Window *> wins;
        bool active() const;
    };
    Bar(Output *o, bool split);
    const bool split_;
    std::vector<Item> items_;
    std::unique_ptr<StatusRow> row_;      // taskbar mode only
    std::unique_ptr<SysGroup> sys_;       // split mode only
    std::vector<std::string> pins_;
    void save_pins();
    void open_app_menu(const Item &it);
    int hover_ = -1, press_ = -1;
    int task_conn_ = -1, theme_conn_ = -1;
    float row_w_ = 0;                     // width of the item row (the dock's width in split mode)
    void publish_room();                // bar::tray_room for this output
    void rebuild();                     // items from pins + windows
    void layout();
    int hit(float x, float y) const;
    void item_rect_invalidate(int i);
    Rect tile(const Item &it) const;
    void paint_item(Canvas &c, const Item &it, int idx);
};

// split layout: the floating system group at the bottom-right, same height, colour, radius and light
// edge as the dock, as wide as its row
class SysGroup : public Surface {
public:
    explicit SysGroup(Output *o);
    const StatusRow &row() const { return row_; }
    std::function<void()> on_fit;      // the bar republishes tray_room
    ~SysGroup() override;
    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    void pointer_motion(float x, float y) override { row_.motion(x, y); }
    void pointer_enter(float x, float y) override { row_.motion(x, y); }
    void pointer_leave() override { row_.leave(); }
    void pointer_button(uint32_t b, bool p, float x, float y) override { row_.button(b, p, x, y); }
    void pointer_axis(float, float dy) override { row_.axis(dy); }

private:
    StatusRow row_;
    int theme_conn_ = -1;
    void fit();
};

// floating DelayOS panel body: rounded panel colour + Delay Light top edge (B-05/B-06)
void paint_panel(Canvas &c, float w, float h, float radius);

} // namespace ds
