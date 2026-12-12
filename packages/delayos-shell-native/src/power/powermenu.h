// 하는 일: 전원 메뉴 (PM-01..08): 잠금, 로그아웃, ─, 절전 모드, 다시 시작, 시스템 종료. 할 수 없는 줄은 빠져요.
//          시작(S2), 제어 센터(전원 단추), Win+X(S2) 가 써요. 주인 팝업은 열린 채로 있고 키를 넘겨줘요:
//              bool MyPopup::key(e) { if (s3::power_menu_key(e)) return; ... }
//          행동을 고르면 메뉴와 주인 팝업이 닫혀요 (PM-06).
// 부르는 곳: power/controlcenter.cpp, start(S2), winx(S2).
#pragma once
#include <cstdint>
#include <functional>
#include <vector>
#include "gfx/text.h"
#include "ui/popup.h"

namespace ds::s3 {
// anchor: LayerSpec::Anchor bits; mx/my: distance of the menu's anchored corner from those screen edges.
// Example (PM-04 openAt(rightX, edgeY, above) with a bottom bar): anchor Bottom|Right, mx = screenW - rightX,
// my = distance of edgeY above the usable area's bottom.
void power_menu(uint32_t anchor, int mx, int my, Popup *owner);
bool power_menu_open();
bool power_menu_key(const KeyEvent &e);   // true when the menu used the key
void power_menu_close();
float power_menu_height();               // PM-02 height for the current capabilities
}

// ---- the same power menu drawn inside the host's own surface (Start ST-30/31, Win+X WX-06): a separate popup
// would take the focus and close the host. The host forwards input and paints it last; coordinates are the
// host surface's logical ones. on_action runs first (the host closes), then the chosen action.
namespace ds::power {
class Menu {
public:
    void open_at(float rightX, float edgeY, bool above);   // right edge at rightX; bottom (above) or top at edgeY
    bool visible() const { return open_; }
    Rect bounds() const { return {x_, y_, kW, h_}; }
    void paint(Canvas &c, const Rect &dirty);
    bool key(const KeyEvent &e);                             // true: used (Up/Down/Home/End/Enter/Space/Esc)
    bool pointer_motion(float x, float y);                   // true: inside the menu
    bool pointer_button(uint32_t button, bool pressed, float x, float y);   // true: used (outside closes and eats it)
    void close();
    std::function<void(const Rect &)> invalidate;
    std::function<void()> on_closed, on_action;
    static constexpr float kW = 200;
private:
    struct Row { const char *text, *glyph; void (*act)(); bool sep; };
    std::vector<Row> rows_;
    std::vector<TextLayout> text_;
    float x_ = 0, y_ = 0, h_ = 0, scale_ = 0;
    int hover_ = -1, press_ = -1, kb_ = -1;
    bool open_ = false;
    Rect row_rect(int i) const;
    int hit(float x, float y) const;
    void inval_row(int i) { if (i >= 0 && invalidate) invalidate(row_rect(i)); }
    void set_kb(int i);
    void run(int i);
};
}
