// 하는 일: S6 페이지들(개인 설정, 계정, 시간, 단축키 …)이 같이 쓰는 작은 도우미예요: 줄 만들기, 오른쪽 조절 부품 달기.
// 부르는 곳: pages/*.cpp 중 S6 가 맡은 페이지.
#pragma once
#include <algorithm>
#include <map>
#include <unistd.h>
#include "widgets.h"
#include "ui/edit.h"
#include "gfx/glyphs.h"

namespace ds::settings::s6 {
using namespace ds::ui;

// How a row draws its icon (SRow.qml): theme-name icons are masks tinted grey, or in the accent colour for the
// ones the QML gave iconColor: Theme.accentText; Full = the picture as it is (app / file icons, colour icons).
// libdelayui's icon lookup misses <theme>/symbolic/<category>/ and icons that only exist at 16/22/24 px (it wants a size >= the
// drawn one): find the file ourselves, so tinted line icons show up
inline std::string symbolic_path(const std::string &name) {
    static std::map<std::string, std::string> cache;
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    std::string found = name;
    static const char *cats[] = {"actions", "apps", "places", "status", "devices", "mimetypes", "categories", "emblems", "preferences", "panel"};
    auto ok = [](const std::string &p) { return access(p.c_str(), R_OK) == 0; };
    for (auto *c : cats)
        for (std::string n : {name, name + "-symbolic"})
            if (ok("/usr/share/icons/DelayOS/symbolic/" + std::string(c) + "/" + n + ".svg")) { found = "/usr/share/icons/DelayOS/symbolic/" + std::string(c) + "/" + n + ".svg"; goto done; }
    for (auto *sz : {"22x22", "24x24", "16x16"})
        for (auto *c : cats)
            if (ok(std::string("/usr/share/icons/Papirus/") + sz + "/" + c + "/" + name + ".svg")) { found = std::string("/usr/share/icons/Papirus/") + sz + "/" + c + "/" + name + ".svg"; goto done; }
    for (auto *c : cats)
        if (ok(std::string("/usr/share/icons/Adwaita/symbolic/") + c + "/" + name + "-symbolic.svg")) { found = std::string("/usr/share/icons/Adwaita/symbolic/") + c + "/" + name + "-symbolic.svg"; goto done; }
done:
    cache[name] = found;
    return found;
}
enum class Tint { Auto, Gray, Accent, Full };
class TintRow : public SettingsRow {
public:
    std::string ticon;
    bool accent, tile;
    // tile: a DelaySys line glyph on the rounded icon tile (the row's own glyph set lacks it); else a bare tinted icon
    TintRow(std::string t, std::string s, std::string path, bool acc, bool tl) : SettingsRow(std::move(t), std::move(s)), ticon(std::move(path)), accent(acc), tile(tl) {
        icon = "s6-blank";   // keeps the 30 px tile place; nothing is drawn for this name
    }
    void paint(Canvas &c, const Rect &d) override {
        SettingsRow::paint(c, d);
        const auto &t = theme::get();
        float y = rect.y + (rect.h - 30) / 2;
        if (tile) {
            c.round({rect.x + 14, y, 30, 30}, theme::T::rSm, t.iconTile().with_alpha(op()));
            draw_tinted(c, ticon, rect.x + 14 + 7, y + 7, 16, t.text2().with_alpha(op()));
            return;
        }
        Color col = accent ? t.accentText() : (t.dark ? Color::rgb(0xC9CCD3) : Color::rgb(0x4A4F59));
        draw_tinted(c, ticon, rect.x + 14, y, 30, col.with_alpha(op()));
    }
};
// SRow: icon "g:name" = line glyph tile (DelaySys svg when libdelayui has no such glyph), "/path" or Tint::Full = full-colour picture,
// other names = tinted theme icon, "" = none
inline SettingsRow *mkrow(Box *parent, const std::string &title, const std::string &sub = {}, const std::string &icon = {}, Tint tint = Tint::Auto) {
    if (sk::starts(icon, "g:")) {
        std::string g = icon.substr(2);
        if (!glyph::has(g, glyph::Set::UI)) {
            std::string f = "/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/" + g + ".svg";
            if (access(f.c_str(), R_OK) == 0) return parent->add<TintRow>(title, sub, f, false, true);
        }
        return parent->add<SettingsRow>(title, sub, g);
    }
    if (icon.empty()) return parent->add<SettingsRow>(title, sub, std::string());
    if (tint == Tint::Auto) {
        static const char *accent[] = {"insert-image", "view-fullscreen", "view-list-icons", "preferences-desktop-effects"};
        tint = icon[0] == '/' || icon == "preferences-desktop-color" ? Tint::Full : Tint::Gray;
        for (auto *a : accent) if (icon == a) tint = Tint::Accent;
    }
    if (tint == Tint::Full) {
        auto *r = parent->add<SettingsRow>(title, sub, std::string());
        r->icon = icon;
        return r;
    }
    return parent->add<TintRow>(title, sub, symbolic_path(icon), tint == Tint::Accent, false);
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
// Long lists (fonts, time zones, locales): a Dropdown whose popup is a searchable list in a dialog (a Menu does not scroll)
class ChoiceDropdown : public PickDropdown {
public:
    std::string title;
    std::vector<std::string> list;
    int cur = -1;
    ChoiceDropdown(std::string title_, std::function<void(int)> changed_) : PickDropdown({}, -1, std::move(changed_)), title(std::move(title_)) {
        auto menu = clicked;   // the Dropdown's own menu, fine for short lists
        clicked = [this, menu] { if (list.size() <= 12 && menu) menu(); else open_picker(); };
    }
    void assign(std::vector<std::string> items, int c) {
        list = items;
        cur = c;
        set_items({});
        set_items(std::move(items));
        if (c >= 0) set_current(c);
    }
    void open_picker() {
        Window *w = window();
        if (!w || list.empty()) return;
        auto *box = new Box(Box::Column, 8);
        box->fixed_w = 360;
        auto *f = box->add<TextField>(tr("검색"));
        f->glyph = "search";
        auto shown = std::make_shared<std::vector<int>>();
        auto *lv = box->add<ListView>();
        lv->fixed_h = 320;
        lv->row_h = 32;
        auto fill = [this, shown, lv](const std::string &q) {
            shown->clear();
            std::string ql = sk::lower(q);
            int at = -1;
            for (size_t i = 0; i < list.size(); i++)
                if (ql.empty() || sk::contains(sk::lower(list[i]), ql)) { if (int(i) == cur) at = int(shown->size()); shown->push_back(int(i)); }
            lv->reset();
            if (at >= 0) { lv->set_current(at, true); lv->reveal_row(at); }
        };
        lv->count = [shown] { return int(shown->size()); };
        lv->paint_row = [this, shown](Canvas &c, int i, const Rect &r, const ListView::RowState &st) {
            draw_row_bg(c, r, st, 8);
            Text t;
            t.str = list[size_t((*shown)[size_t(i)])];
            t.size = 13;
            const TextLayout &l = t.at(c.scale(), std::max(1.f, r.w - 24));
            bool on = (*shown)[size_t(i)] == cur;
            c.text(l, r.x + 12, r.y + (r.h - l.height()) / 2 + l.ascent(), on ? theme::get().accent : theme::get().text1());
        };
        auto dlg = std::make_shared<Dialog *>(nullptr);
        auto pick = std::make_shared<int>(-1);
        lv->activated = [shown, dlg, pick](int i) { if (i >= 0 && i < int(shown->size()) && *dlg) { *pick = (*shown)[size_t(i)]; (*dlg)->finish(1); } };
        f->changed = [fill](const std::string &q) { fill(q); };
        f->submitted = [lv] { if (lv->current() >= 0 && lv->activated) lv->activated(lv->current()); };
        fill("");
        *dlg = Dialog::open(w, title, "", {tr("취소")}, [this, dlg, pick](int i) {
            *dlg = nullptr;
            if (i == 1 && *pick >= 0 && *pick != cur) { cur = *pick; set_current(cur); if (changed) changed(cur); }
        }, 0, 0, box);
        w->set_focus(f, true);
    }
};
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

namespace ds::settings::s6 {
inline ChoiceDropdown *choice_row(SettingsRow *r, const std::string &title, float w, std::function<void(int)> changed) {
    auto *d = new ChoiceDropdown(title, std::move(changed));
    d->fixed_w = w;
    r->set_control(d);
    return d;
}
} // namespace ds::settings::s6

namespace ds::settings::s6 {
// an image file or theme icon drawn full-colour in a fixed square
class FileIcon : public Widget {
public:
    std::string name;
    explicit FileIcon(std::string n = {}, float size = 36) : name(std::move(n)) { fixed_w = fixed_h = size; }
    void paint(Canvas &c, const Rect &) override { if (!name.empty()) draw_icon(c, name, rect); }
};
} // namespace ds::settings::s6

namespace ds::settings::s6 {
// byte length of the first UTF-8 character of s (0 for "")
inline size_t u8first(const std::string &s) {
    if (s.empty()) return 0;
    unsigned char c = (unsigned char)s[0];
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    return std::min(n, s.size());
}
} // namespace ds::settings::s6

namespace ds::settings::s6 {
// a text field in a dialog form: password or plain, text kept in *store (the dialog may be reopened with it)
inline TextField *form_field(Box *box, const std::string &ph, std::string *store, bool password = false) {
    auto *f = box->add<TextField>(ph);
    f->password = password;
    f->fixed_h = 34;
    f->set_text(*store);
    f->changed = [store](const std::string &t) { *store = t; };
    return f;
}
inline Label *form_error(Box *box, const std::string &text) {
    if (text.empty()) return nullptr;
    auto *e = box->add<Label>(text, 13);
    e->color = theme::get().dangerText();
    e->wrap = true;
    return e;
}
// "title / small text ........ toggle"
inline Toggle *form_toggle(Box *box, const std::string &title, const std::string &sub, bool on, std::function<void(bool)> changed) {
    auto *r = box->add<Box>(Box::Row, 12);
    auto *c = r->add<Box>(Box::Column, 1);
    c->stretch = 1;
    c->add<Label>(title, 13);
    auto *s = c->add<Label>(sub, 12);
    s->tone = Tone::Secondary;
    s->wrap = true;
    auto *t = r->add<Toggle>(on, std::move(changed));
    t->show_state = false;
    t->valign = Align::Center;
    return t;
}
} // namespace ds::settings::s6
