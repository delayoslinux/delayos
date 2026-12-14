// 하는 일: S5 가 맡은 설정 페이지들(네트워크, Bluetooth, 소리, 전원 …)이 같이 쓰는 줄 만들기 도우미예요.
// 부르는 곳: pages/{network,bluetooth,sound,power,notifications,...}.cpp. 헤더만 있어요 (meson 목록을 건드리지 않게).
#pragma once
#include "widgets.h"
#include "ui/edit.h"
#include <algorithm>

namespace ds::settings::s5 {
using namespace ds::ui;

// QML SRow: icon is a theme icon name, or "g:<glyph>" for a DelaySys line glyph
// a theme icon name for a tinted row tile: its -symbolic variant when there is one (a full-colour app icon tints to a blob)
inline std::string tint_name(const std::string &icon) {
    return !icon.empty() && icon[0] != '/' && !sk::ends(icon, "-symbolic") && icon::get(icon + "-symbolic", 16) ? icon + "-symbolic" : icon;
}
inline SettingsRow *row(Box *parent, const std::string &title, const std::string &sub = {}, const std::string &icon = {}) {
    bool g = sk::starts(icon, "g:");
    auto *r = parent->add<SettingsRow>(title, sub, g ? icon.substr(2) : std::string());
    r->set_card(true);
    r->set_subtitle_lines(2);
    // a theme name: its -symbolic variant when there is one; the plain name can be a full-colour app icon whose tinted
    // mask is a grey blob (drive-harddisk, system-software-update: UI-test 30)
    if (!g) r->tile_icon = tint_name(icon);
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

namespace ds::settings::s5 {
// one line of a form dialog: a text field, or (items not empty) a label with a dropdown whose index comes back as text
struct FormField { std::string placeholder; bool password = false; std::string text; std::string label; std::vector<std::string> items; };

// a dialog with fields under its text. `accept(values)` returns false when a value is wrong: the dialog opens
// again with what was typed (the QML dialog stayed open; this one closes on every button)
inline void form_dialog(Window *w, const std::string &title, const std::string &text, const std::string &ok_label,
                        std::vector<FormField> fields, std::function<bool(const std::vector<std::string> &)> accept, float width = 0) {
    auto vals = std::make_shared<std::vector<std::string>>();
    for (auto &f : fields) vals->push_back(f.text);
    auto *col = new Box(Box::Column, 8);
    auto dlg = std::make_shared<Dialog *>(nullptr);
    for (size_t k = 0; k < fields.size(); k++) {
        if (!fields[k].items.empty()) {
            auto *r = col->add<Box>(Box::Row, 8);
            auto *l = r->add<Label>(fields[k].label, 13);
            l->stretch = 1; l->valign = Align::Center;
            int cur = std::atoi(fields[k].text.c_str());
            r->add<Dropdown>(fields[k].items, cur, [vals, k](int i) { (*vals)[k] = std::to_string(i); });
            continue;
        }
        auto *tf = col->add<TextField>(fields[k].placeholder);
        tf->password = fields[k].password;
        tf->set_text(fields[k].text);
        tf->changed = [vals, k](const std::string &s) { (*vals)[k] = s; };
        if (k + 1 == fields.size()) tf->submitted = [dlg] { if (*dlg) (*dlg)->finish(0); };
    }
    *dlg = Dialog::open(w, title, text, {ok_label, sk::tr("취소")}, [=](int i) {
        if (i != 0) return;
        if (!accept(*vals)) {
            std::vector<FormField> again = fields;
            for (size_t k = 0; k < again.size(); k++) again[k].text = (*vals)[k];
            form_dialog(w, title, text, ok_label, again, accept, width);
        }
    }, 0, 1, col);
    if (width > 0 && *dlg) (*dlg)->width = width;
}
} // namespace ds::settings::s5

namespace ds::settings::s5 {
// guard() for the form_dialog answer (bool): a page that is gone says "fine" and does nothing
template <class P, class F> auto bguard(P *p, F f) {
    std::weak_ptr<bool> w = p->life();
    return [w, f](const std::vector<std::string> &v) -> bool { return !w.lock() || f(v); };
}
} // namespace ds::settings::s5
