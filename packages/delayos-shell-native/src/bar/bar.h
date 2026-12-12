// 하는 일: 아래쪽 작업 표시줄/독(모니터마다 하나). 시작, 검색, 작업 보기, 고정/실행 중 앱, 오른쪽 상태 영역, 시계.
//          오른쪽 상태 영역 칸은 다른 모듈이 bar::add_status() 로 끼워 넣어요 (S3 트레이/네트워크/소리, S4 게임 모드 …).
// 부르는 곳: core/main.cpp (출력마다 Bar 를 만들어요).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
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
    // call to repaint this item (state changed); set by the bar
    std::function<void()> invalidate;
    std::function<void()> relayout;                             // width changed
};
namespace bar {
using StatusFactory = StatusItem *(*)();
// order: lower first (left). The clock is 1000 and the notification bell 1100.
struct StatusReg { StatusReg(int order, StatusFactory f); };
}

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
    static constexpr int kHeight = 43;   // taskbar mode (B-04)

private:
    enum Kind { Start, Search, TaskView, App, Trailing, Status };
    struct Item {
        Kind kind;
        float x = 0, w = 0;
        std::string app;                  // desktop id (pinned or running)
        std::string icon;                 // Icon= of its .desktop file (else the id)
        bool pinned = false;
        std::vector<tasks::Window *> wins;
        StatusItem *status = nullptr;
        bool active() const;
    };
    std::vector<Item> items_;
    std::vector<std::unique_ptr<StatusItem>> status_;
    std::vector<std::string> pins_;
    int hover_ = -1, press_ = -1;
    int task_conn_ = -1, minute_id_ = -1, theme_conn_ = -1;
    TextLayout time_, date_;
    float clock_x_ = 0, clock_w_ = 0;
    uint64_t anim_start_ = 0;
    void rebuild();                     // items from pins + windows
    void layout();
    void update_clock();
    int hit(float x, float y) const;
    void item_rect_invalidate(int i);
    Rect tile(const Item &it) const;
    void paint_item(Canvas &c, const Item &it, int idx);
};

} // namespace ds
