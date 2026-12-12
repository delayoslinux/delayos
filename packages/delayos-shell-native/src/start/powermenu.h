// 하는 일: 시작 메뉴/Win+X 안에 그리는 전원 메뉴 (잠금, 로그아웃, 절전, 다시 시작, 종료; PM-*).
//          자기 표면 안에 그려서 포커스를 뺏지 않아요 (따로 팝업을 띄우면 시작 메뉴가 닫혀요).
//          S3 의 src/power 가 같은 모양의 API 를 내면 그쪽으로 바꿔요 (그때까지 여기서 직접 실행).
// 부르는 곳: start/start.cpp, start/winx.cpp.
#pragma once
#include <functional>
#include "start/menu.h"

namespace ds {

class PowerMenu {
public:
    PowerMenu();
    // PM-04: right edge at rightX; bottom at edgeY when above, else top at edgeY
    void open_at(float right_x, float edge_y, bool above);
    void close();
    bool visible() const { return open_; }
    Rect bounds() const { return menu_.bounds(); }
    void scale_changed(float s) { menu_.scale_changed(s); }
    void paint(Canvas &c, const Rect &dirty);
    bool key(const KeyEvent &e);                     // Esc closes the menu only (PM-07)
    void pointer_motion(float x, float y) { if (open_) menu_.pointer_motion(x, y); }
    void pointer_leave() { menu_.pointer_leave(); }
    bool pointer_button(uint32_t b, bool pressed, float x, float y);   // false: outside (host closes it)
    bool tick() { return open_ && menu_.tick(); }
    std::function<void(const Rect &)> invalidate;
    std::function<void()> on_closed;                 // menu closed without an action
    std::function<void()> on_action;                 // an action ran: the host closes too (PM-06)

private:
    GlassMenu menu_;
    bool open_ = false;
    std::vector<int> acts_;                          // row -> action
};

} // namespace ds
