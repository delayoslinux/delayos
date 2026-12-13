// 하는 일: S5 가 맡은 설정 페이지들(네트워크, Bluetooth, 소리, 전원 …)이 같이 쓰는 줄 만들기 도우미예요.
// 부르는 곳: pages/{network,bluetooth,sound,power,notifications,...}.cpp. 헤더만 있어요 (meson 목록을 건드리지 않게).
#pragma once
#include "widgets.h"
#include "ui/edit.h"
#include <algorithm>

namespace ds::settings::s5 {
using namespace ds::ui;

// QML SRow: icon is a theme icon name, or "g:<glyph>" for a DelaySys line glyph
inline SettingsRow *row(Box *parent, const std::string &title, const std::string &sub = {}, const std::string &icon = {}) {
    bool g = sk::starts(icon, "g:");
    auto *r = parent->add<SettingsRow>(title, sub, g ? icon.substr(2) : std::string());
    if (!g) r->icon = icon;
    return r;
}

// SRow + SToggle: `changed(on)` runs when the user flips it; the page calls set_checked() to show the real state
inline Toggle *toggle_row(Box *parent, const std::string &title, const std::string &sub, const std::string &icon,
                          std::function<void(Toggle *, bool)> changed, SettingsRow **out_row = nullptr) {
    SettingsRow *r = row(parent, title, sub, icon);
    auto *t = new Toggle(false);
    t->changed = [t, changed = std::move(changed)](bool on) { changed(t, on); };
    r->set_control(t);
    if (out_row) *out_row = r;
    return t;
}

// SText role "sub"
inline Label *sub_text(Box *parent, const std::string &text) {
    auto *l = parent->add<Label>(text, 13);
    l->tone = Tone::Secondary;
    l->wrap = true;
    return l;
}

// the toast every failed write shows (and a page re-reads the real state after it)
inline bool ok(const Json &r) { return r["ok"].is_str() ? false : r["ok"].truthy() && !r.has("error"); }
} // namespace ds::settings::s5

namespace ds::settings::s5 {
// QString::arg for the numbered placeholders of the translated texts ("%1분 %2초")
inline std::string arg(std::string s, const std::string &a1, const std::string &a2 = {}) {
    s = sk::replace_all(std::move(s), "%1", a1);
    if (!a2.empty()) s = sk::replace_all(std::move(s), "%2", a2);
    return s;
}
inline std::string arg(std::string s, long long n) { return arg(std::move(s), std::to_string(n)); }

// SRow + SDropdown (width 0 = the default 163)
inline Dropdown *dropdown_row(Box *parent, const std::string &title, const std::string &sub, const std::string &icon,
                              std::vector<std::string> items, int cur, std::function<void(int)> changed, float width = 0,
                              SettingsRow **out_row = nullptr) {
    SettingsRow *r = row(parent, title, sub, icon);
    auto *d = new Dropdown(std::move(items), cur < 0 ? 0 : cur, std::move(changed));
    if (width > 0) d->fixed_w = width;
    r->set_control(d);
    if (out_row) *out_row = r;
    return d;
}
} // namespace ds::settings::s5
