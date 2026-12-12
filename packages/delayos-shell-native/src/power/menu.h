// 하는 일: S3 의 메뉴 표면 하나로 전원 메뉴(PM), 트레이 앱 메뉴(dbusmenu), 독 앱 메뉴(CM-20..30)를 그려요.
//          행: 아이콘/글리프, 글자, 체크, 하위 메뉴, 구분선, 비활성. 마우스와 키보드(↑↓ Enter Esc ← →) 모두 돼요.
//          주인 팝업(제어 센터 등)이 있으면 메뉴는 키보드 포커스를 가져가지 않고, 주인이 키를 넘겨줘요
//          (주인이 포커스를 잃으면 둘 다 닫혀요: PM-08). 주인이 없으면 메뉴가 포커스를 받고, 잃으면 닫혀요.
// 부르는 곳: power/powermenu.cpp, tray/sni.cpp, session/appmenu.cpp.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "gfx/text.h"
#include "ui/popup.h"

namespace ds::s3 {

struct MenuItem {
    std::string text;
    std::string glyph;          // glyphs.js name ("lock") — or
    std::string icon;           // theme icon name / path
    bool separator = false, enabled = true, visible = true;
    bool checkable = false, checked = false;
    std::vector<MenuItem> children;   // non-empty = submenu
    std::function<void()> on_children; // called before a submenu opens (dbusmenu AboutToShow)
    std::function<void()> act;
};

struct MenuStyle {
    float width = 244, row_h = 34, sep_h = 9, pad_top = 6, pad_bottom = 6, radius = 16, inset = 4;
    float glyph_x = 14, glyph_size = 15, text_size = 13, text_x = 40, glyph_stroke = 1.5f;
    bool dock = false;          // CM-21..23 colours (dock app menu) instead of the glass menu row
    float header_h = 0;         // CM-22 header (app icon + name) when > 0
    std::string header_text, header_icon;
    static MenuStyle power();   // PM-02: 200 wide, rows 32, glyph 14 at 14, text after the glyph + 10
    static MenuStyle tray();    // generic bar menu values (CM-01..04)
    static MenuStyle dock_app(const std::string &name, const std::string &icon);   // CM-21..23
};

class Menu : public Popup {
public:
    Menu();
    ~Menu() override;
    // anchor: LayerSpec::Anchor bits of the corner to place from (e.g. AnchorBottom|AnchorRight);
    // mx/my: logical distances from those screen edges (the usable area: bars are already left out)
    // absolute: margins from the output edge, ignoring the bar's exclusive zone (the caller knows where the bar is)
    void popup(std::vector<MenuItem> items, const MenuStyle &st, uint32_t anchor, int mx, int my, Popup *owner = nullptr,
               Output *out = nullptr, bool absolute = false);
    void dismiss();                          // closes this menu and its submenus
    bool forward_key(const KeyEvent &e);     // the owner hands its keys here while the menu is open
    float content_height() const;
    std::function<void()> on_closed;          // after the menu closed (by any means)

    void paint(Canvas &c, const Rect &dirty) override;
    void resized() override;
    bool animating() override;
    void pointer_motion(float x, float y) override;
    void pointer_enter(float x, float y) override { pointer_motion(x, y); }
    void pointer_leave() override;
    void pointer_button(uint32_t button, bool pressed, float x, float y) override;
    void key(const KeyEvent &e) override;
    void about_to_hide() override;

private:
    std::vector<MenuItem> items_;
    std::vector<TextLayout> text_;
    TextLayout header_;
    MenuStyle st_;
    Popup *owner_ = nullptr;
    Menu *parent_ = nullptr;
    std::unique_ptr<Menu> sub_;
    int sub_row_ = -1;
    int hover_ = -1, press_ = -1, kb_ = -1;
    int fade_row_ = -1;
    float row_y0_ = 0;
    uint32_t anchor_ = 0;
    int mx_ = 0, my_ = 0;
    struct Anim { uint64_t t0 = 0; int ms = 0; } fade_;
    int rest_timer_ = -1;
    float row_top(int i) const;
    float row_height(const MenuItem &m) const { return !m.visible ? 0 : m.separator ? st_.sep_h : st_.row_h; }
    int hit(float y) const;
    Rect row_rect(int i) const;
    void set_hover(int i);
    void activate(int i);
    void open_sub(int i);
    void close_sub();
    Menu *root();
    void move_kb(int dir);
};

} // namespace ds::s3
