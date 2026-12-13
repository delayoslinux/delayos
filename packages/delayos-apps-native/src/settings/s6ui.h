// 하는 일: S6 페이지들(개인 설정, 계정, 시간, 단축키 …)이 같이 쓰는 작은 도우미예요: 줄 만들기, 오른쪽 조절 부품 달기.
// 부르는 곳: pages/*.cpp 중 S6 가 맡은 페이지.
#pragma once
#include "widgets.h"

namespace ds::settings::s6 {
using namespace ds::ui;

// SRow: icon "g:name" = DelaySys glyph, any other name = full-colour theme icon, "" = none
inline SettingsRow *mkrow(Box *parent, const std::string &title, const std::string &sub = {}, const std::string &icon = {}) {
    bool g = sk::starts(icon, "g:");
    auto *r = parent->add<SettingsRow>(title, sub, g ? icon.substr(2) : std::string());
    if (!g) r->icon = icon;
    return r;
}
// Dropdown that shows `placeholder` while nothing is chosen (QML displayText for index -1)
class PickDropdown : public Dropdown {
public:
    using Dropdown::Dropdown;
    std::string placeholder;
    void paint(Canvas &c, const Rect &dirty) override {
        Dropdown::paint(c, dirty);
        if (current() >= 0 || placeholder.empty()) return;
        ph_.str = placeholder;
        ph_.size = 13;
        const TextLayout &l = ph_.at(c.scale(), std::max(1.f, rect.w - 40));
        c.text(l, rect.x + 10, rect.y + (rect.h - l.height()) / 2 + l.ascent(), theme::get().text1().with_alpha(op()));
    }
private:
    Text ph_;
};
// a row with a Dropdown on the right (width w); returns the dropdown
inline PickDropdown *dd_row(SettingsRow *r, std::vector<std::string> items, int cur, std::function<void(int)> changed, float w = 200) {
    auto *d = new PickDropdown(std::move(items), cur, std::move(changed));
    d->fixed_w = w;
    r->set_control(d);
    return d;
}
// Dropdown with "no selection": items + current index that may be -1
inline void dd_set(PickDropdown *d, std::vector<std::string> items, int cur) {
    d->set_items({});                      // an empty list resets the choice to "none"
    d->set_items(std::move(items));
    if (cur >= 0) d->set_current(cur);
}
inline Toggle *tog_row(SettingsRow *r, bool on, std::function<void(bool)> changed) {
    auto *t = new Toggle(on, std::move(changed));
    r->set_control(t);
    return t;
}
inline std::string fmt1(std::string s, const std::string &a) { return sk::replace_all(std::move(s), "%1", a); }
inline std::string fmt2(std::string s, const std::string &a, const std::string &b) {
    return sk::replace_all(sk::replace_all(std::move(s), "%1", a), "%2", b);
}
} // namespace ds::settings::s6
