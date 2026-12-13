// 하는 일: powermenu.h 구현.
#include "power/powermenu.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "power/menu.h"
#include "session/kit.h"
#include "session/session.h"
#include "ui/theme.h"
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <memory>

namespace ds::s3 {
namespace {
std::unique_ptr<Menu> g_menu;

std::vector<MenuItem> items(Popup *owner) {
    const auto &c = session::caps();
    auto act = [owner](void (*f)()) {
        return [owner, f] {
            if (owner) owner->close();   // PM-06: the owner closes with the menu
            f();
        };
    };
    std::vector<MenuItem> v;
    auto add = [&](const char *text, const char *g, bool vis, void (*f)()) {
        MenuItem m;
        m.text = text; m.glyph = g; m.visible = vis; m.act = act(f);
        v.push_back(std::move(m));
    };
    add(_("Lock"), "lock", c.lock, session::lock);
    add(_("Sign out"), "log-out", c.logout, session::logout);
    MenuItem sep;
    sep.separator = true;
    sep.visible = (c.lock || c.logout) && (c.suspend || c.reboot || c.shutdown);
    v.push_back(sep);
    add(_("Sleep"), "moon", c.suspend, session::suspend);
    add(_("Restart"), "rotate-cw", c.reboot, session::reboot);
    add(_("Shut down"), "power", c.shutdown, session::shutdown);
    return v;
}
}

float power_menu_height() {
    const auto &c = session::caps();
    int n = c.lock + c.logout + c.suspend + c.reboot + c.shutdown;
    bool sep = (c.lock || c.logout) && (c.suspend || c.reboot || c.shutdown);
    return 12 + (sep ? 9 : 0) + 32.f * n;
}

void power_menu(uint32_t anchor, int mx, int my, Popup *owner) {
    session::refresh();   // logind answers before a human can move to a row; the menu follows changed
    if (!g_menu) g_menu = std::make_unique<Menu>();
    // capabilities were fetched at shell start (status area), so the rows are right on the first open
    g_menu->popup(items(owner), MenuStyle::power(), anchor, mx, my, owner, nullptr, true);
}
bool power_menu_open() { return g_menu && g_menu->visible(); }
bool power_menu_key(const KeyEvent &e) { return g_menu && g_menu->forward_key(e); }
void power_menu_close() { if (g_menu) g_menu->dismiss(); }
}

// ---------------------------------------------------------------- power::Menu (in the host's surface)

namespace ds::power {
using namespace ds::s3;
namespace { constexpr float kRow = 32, kSep = 9, kPad = 6, kGx = 14, kG = 14, kTx = 38; }

void Menu::open_at(float rightX, float edgeY, bool above) {
    session::refresh();
    const auto &c = session::caps();
    rows_.clear();
    if (c.lock) rows_.push_back({_("Lock"), "lock", session::lock, false});
    if (c.logout) rows_.push_back({_("Sign out"), "log-out", session::logout, false});
    if ((c.lock || c.logout) && (c.suspend || c.reboot || c.shutdown)) rows_.push_back({"", "", nullptr, true});
    if (c.suspend) rows_.push_back({_("Sleep"), "moon", session::suspend, false});
    if (c.reboot) rows_.push_back({_("Restart"), "rotate-cw", session::reboot, false});
    if (c.shutdown) rows_.push_back({_("Shut down"), "power", session::shutdown, false});
    h_ = 2 * kPad;
    for (auto &r : rows_) h_ += r.sep ? kSep : kRow;
    x_ = rightX - kW;
    y_ = above ? edgeY - h_ : edgeY;
    text_.assign(rows_.size(), TextLayout());
    scale_ = 0;
    hover_ = press_ = kb_ = -1;
    if (open_ && invalidate) invalidate(bounds());
    open_ = true;
    if (invalidate) invalidate(bounds());
}

void Menu::close() {
    if (!open_) return;
    open_ = false;
    if (invalidate) invalidate(bounds());
    if (on_closed) on_closed();
}

Rect Menu::row_rect(int i) const {
    float y = y_ + kPad;
    for (int k = 0; k < i; k++) y += rows_[size_t(k)].sep ? kSep : kRow;
    return {x_, y, kW, rows_[size_t(i)].sep ? kSep : kRow};
}
int Menu::hit(float x, float y) const {
    if (x < x_ || x >= x_ + kW) return -1;
    for (int i = 0; i < int(rows_.size()); i++) {
        Rect r = row_rect(i);
        if (y >= r.y && y < r.y + r.h) return rows_[size_t(i)].sep ? -1 : i;
    }
    return -1;
}
void Menu::set_kb(int i) { int o = kb_; kb_ = i; inval_row(o); inval_row(i); }

void Menu::run(int i) {
    if (i < 0 || i >= int(rows_.size()) || rows_[size_t(i)].sep) return;
    void (*f)() = rows_[size_t(i)].act;
    open_ = false;
    if (on_action) on_action();   // PM-06: the host closes with the menu
    if (on_closed) on_closed();
    if (f) Loop::get().defer(f);  // after the host is gone (a lock screen must not race its unmap)
}

void Menu::paint(Canvas &c, const Rect &dirty) {
    if (!open_) return;
    Rect b = bounds();
    if (b.x > dirty.x + dirty.w || b.y > dirty.y + dirty.h || b.x + b.w < dirty.x || b.y + b.h < dirty.y) return;
    if (c.scale() != scale_) {
        scale_ = c.scale();
        for (size_t i = 0; i < rows_.size(); i++) if (!rows_[i].sep) text_[i].set(rows_[i].text, 13, Weight::Normal, scale_);
    }
    surface_bg_at(c, b, theme::T::rMd, glass_dark(), rim(), true);
    for (int i = 0; i < int(rows_.size()); i++) {
        Rect r = row_rect(i);
        const Row &m = rows_[size_t(i)];
        if (m.sep) { c.fill(Rect{x_ + 10, r.y + float(int(r.h / 2)), kW - 20, 1}, divider()); continue; }
        Rect hl{x_ + 4, r.y, kW - 8, r.h};
        if (i == press_) c.round(hl, theme::T::rSm, pressed());
        else if (i == hover_ || i == kb_) c.round(hl, theme::T::rSm, hover_strong());
        glyph(c, m.glyph, Rect{x_ + kGx, r.y, kG, r.h}, kG, i == kb_ ? accent_text() : text2());
        c.text(text_[size_t(i)], x_ + kTx, baseline_mid(text_[size_t(i)], r.y, r.h), text1());
    }
}

bool Menu::key(const KeyEvent &e) {
    if (!open_ || !e.pressed) return open_;
    int n = int(rows_.size());
    auto step = [&](int from, int d) {
        for (int k = 0, i = from; k < n; k++) { i = (i + d + n) % n; if (!rows_[size_t(i)].sep) return i; }
        return -1;
    };
    switch (e.sym) {
    case XKB_KEY_Escape: close(); return true;
    case XKB_KEY_Down: case XKB_KEY_Tab: set_kb(step(kb_ < 0 ? -1 : kb_, 1)); return true;
    case XKB_KEY_Up: case XKB_KEY_ISO_Left_Tab: set_kb(step(kb_ < 0 ? 0 : kb_, -1)); return true;
    case XKB_KEY_Home: set_kb(step(-1, 1)); return true;
    case XKB_KEY_End: set_kb(step(0, -1)); return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space: if (kb_ >= 0) run(kb_); return true;
    default: return true;   // the menu is modal while open
    }
}

bool Menu::pointer_motion(float x, float y) {
    if (!open_) return false;
    int h = hit(x, y);
    if (h != hover_) { int o = hover_; hover_ = h; inval_row(o); inval_row(h); }
    Rect b = bounds();
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

bool Menu::pointer_button(uint32_t button, bool pressed, float x, float y) {
    if (!open_) return false;
    Rect b = bounds();
    bool in = x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
    if (!in) { if (pressed) close(); return true; }
    if (button != BTN_LEFT) return true;
    int h = hit(x, y);
    if (pressed) { int o = press_; press_ = h; inval_row(o); inval_row(h); return true; }
    int p = press_;
    press_ = -1;
    inval_row(p);
    if (p >= 0 && p == h) run(h);
    return true;
}
}
