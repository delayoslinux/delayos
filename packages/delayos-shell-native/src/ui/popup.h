// 하는 일: 팝업(시작, 검색, 제어 센터 …)의 바탕. 키보드 포커스를 받고, Esc 나 다른 곳 클릭(포커스 잃음)에 닫혀요.
//          이름으로 등록하면 delay-shell show/hide/toggle/query <이름> 과 바의 버튼이 그 팝업을 열어요.
// 부르는 곳: 팝업 모듈 전부 (S2 start/search, S3 power/notify, S4 settings …).
//
//   class StartMenu : public ds::Popup { ... };
//   DS_POPUP("start", StartMenu)          // in start/start.cpp: created on first use, never before
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include "core/signal.h"
#include "ui/surface.h"

namespace ds {

class Popup : public Surface {
public:
    explicit Popup(const LayerSpec &s);
    virtual void query(std::string_view /*text*/) {}     // delay-shell query <name> "<text>"
    virtual void opened() {}                              // before the first frame of each open
    // opened (or, while already open, re-asked) under `name`: the popup itself or one of its aliases
    // (popups::alias). S2: "clipboard" and "emoji" are two tabs of one panel.
    virtual void opened_as(std::string_view /*name*/) {}
    std::string shown_as;                                  // the name of the last open/switch
    virtual void about_to_hide() {}
    void open();
    void close();
    void toggle() { visible() ? close() : open(); }
    bool close_on_focus_loss = true;
    // set by the registry; the bar listens to highlight its button
    std::function<void(bool)> on_visible;

    void key(const KeyEvent &e) override;
    void keyboard_leave() override;
    void map_changed() override;
    void output_changed() override;   // the screen is known only after the map (wl_surface.enter): buttons again
};

namespace popups {
using Factory = Popup *(*)();
struct Reg { Reg(const char *name, Factory f); };
Popup *get(std::string_view name, bool create = true);   // nullptr when unknown
bool exists(std::string_view name);
void show(std::string_view name);
void hide(std::string_view name);                         // "all" closes every open popup
void toggle(std::string_view name);
void query(std::string_view name, std::string_view text);
// another name for a registered popup: show/toggle(alias) open `target` and call opened_as(alias); toggle(alias)
// closes it only when it is showing as that alias, otherwise it switches (emoji tab ↔ clipboard tab)
void alias(const char *alias, const char *target);
// popups not shown for a while are destroyed on low tiers (memory); called from main
void trim();
// a popup was mapped or unmapped: the bar repaints the buttons that show "open" (clock, Control Center …)
extern Signal<> changed;
bool any_open();                                          // a registered popup is on screen
// `name` is on screen on output `o` (the clock / start button of each screen lights only for its own popup)
bool open_on(std::string_view name, Output *o);
}

} // namespace ds

#define DS_POPUP_CAT2(a, b) a##b
#define DS_POPUP_CAT(a, b) DS_POPUP_CAT2(a, b)
#define DS_POPUP(name, Class) \
    static ds::popups::Reg DS_POPUP_CAT(ds_popup_reg_, __LINE__)(name, []() -> ds::Popup * { return new Class(); })
