// 하는 일: 오른쪽 클릭 메뉴 (CM-01..08). 줄, 구분선, 체크, 하위 메뉴, 아이콘. 바탕 화면(S4), 독 앱 메뉴(S3),
//          바 빈 곳 메뉴가 같이 써요. 메뉴는 한 번에 하나: 새 메뉴를 열면 앞의 메뉴는 닫혀요.
// 부르는 곳: desktop(S4), session/appmenu(S3), bar.
//
//   menu::popup(output, x, y, {
//       {.label = _("Refresh"), .glyph = "rotate-cw", .fn = [] { ... }},
//       {.separator = true},
//       {.label = _("Sort by"), .sub = {{.label = _("Name"), .checked = true, .checkable = true, .fn = ...}}},
//   });
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace ds {
struct Output;

struct MenuItem {
    std::string label;
    std::string glyph;              // icons.js name, "s:<name>" glyphs.js, "u:<name>" DelayUI/icons.js; "" = none
    bool checked = false, checkable = false, enabled = true, separator = false;
    std::vector<MenuItem> sub;      // non-empty = submenu
    std::function<void()> fn;       // runs after the menu has closed
};

namespace menu {
// x, y: output-logical point (the click). above: the menu's bottom edge sits at y (bar menus).
// width: 244 default (CM-01: bar context area 216, desktop 248).
void popup(Output *o, float x, float y, std::vector<MenuItem> items, bool above = false, int width = 244);
void close();                       // close the open menu, if any
bool open();
// logical px at the bottom of every screen that menus keep clear of (the bar / dock: set by bar.cpp)
extern float bottom_reserve;
}
} // namespace ds
