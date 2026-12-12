// 하는 일: 유리 메뉴 줄 목록 (예전 DelayShell/MenuItem.qml + MenuKeyHighlight). Win+X 메뉴(36 px 줄)와
//          시작 메뉴 안의 전원 메뉴(32 px 줄)가 써요. ↑/↓ 는 구분선을 건너뛰며 돌고(처음 ↓ 는 첫 줄, 처음 ↑ 는 끝 줄),
//          키보드 강조는 막대 하나가 줄 사이를 미끄러지고, 마우스 강조는 바로 나타나 140 ms 에 사라져요.
// 부르는 곳: start/winx.cpp, start/powermenu.cpp.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "search/kit.h"
#include "wl/wl.h"

namespace ds {

class GlassMenu {
public:
    struct Item { const char *glyph; std::string label; bool submenu = false; bool separator = false; };
    void set_items(std::vector<Item> items, float row_h, float width);
    void place(float x, float y) { x_ = x; y_ = y; }
    float width() const { return w_; }
    float height() const;                       // rows + separators + 6 px top/bottom padding
    Rect bounds() const { return Rect{x_, y_, w_, height()}; }
    Rect row_rect(int i) const;
    void reset();                               // no highlight (each open)
    void scale_changed(float s);
    // drawing: rows only (the caller draws the menu surface)
    void paint(Canvas &c, const Rect &dirty);
    bool key(const KeyEvent &e);                // ↑/↓/Enter/Space; true when used
    void pointer_motion(float x, float y);
    void pointer_leave();
    bool pointer_button(uint32_t button, bool pressed, float x, float y);   // true when inside
    bool tick();
    void hold(int i) { held_ = i; if (invalidate) invalidate(row_rect(i)); }   // submenu open: row stays lit
    int held() const { return held_; }
    std::function<void(const Rect &)> invalidate;
    std::function<void(int)> activated;

private:
    std::vector<Item> items_;
    std::vector<TextLayout> labels_;
    float x_ = 0, y_ = 0, w_ = 0, row_h_ = 32, scale_ = 1;
    int hover_ = -1, key_ = -1, held_ = -1, fading_ = -1;
    kit::Tween key_y_, key_a_, hover_fade_;
    int next(int from, int d) const;
    void set_key(int i);
};

} // namespace ds
