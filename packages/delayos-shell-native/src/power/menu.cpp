// 하는 일: menu.h 구현. 치수와 색은 PM-02..08, WX-10..13, CM-01..07, CM-20..23 (shell-native-parity.md) 를 따라요.
#include "power/menu.h"
#include "core/loop.h"
#include "session/kit.h"
#include "ui/theme.h"
#include <algorithm>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::s3 {

MenuStyle MenuStyle::power() {
    MenuStyle s;
    s.width = 200; s.row_h = 32; s.glyph_size = 14; s.glyph_x = 14; s.text_x = 14 + 14 + 10;
    return s;
}
MenuStyle MenuStyle::tray() { return MenuStyle(); }
MenuStyle MenuStyle::dock_app(const std::string &name, const std::string &icon) {
    MenuStyle s;
    s.width = 242; s.row_h = 36; s.pad_top = 4; s.pad_bottom = 4; s.inset = 1;
    s.glyph_x = 11; s.glyph_size = 14; s.text_x = 36; s.dock = true;
    s.header_h = 36; s.header_text = name; s.header_icon = icon;
    return s;
}

Menu::Menu() : Popup([] {
    LayerSpec s;
    s.layer = LayerSpec::Overlay;
    s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft;
    s.width = 200; s.height = 100;
    s.ns = "delayos-menu";
    return s;
}()) { anim_kind = Motion::None; }   // CM-20: menus open and close without motion

Menu::~Menu() { if (rest_timer_ >= 0) Loop::get().cancel(rest_timer_); }

float Menu::content_height() const {
    float h = st_.pad_top + st_.pad_bottom + st_.header_h;
    for (auto &m : items_) h += row_height(m);
    return h;
}

void Menu::popup(std::vector<MenuItem> items, const MenuStyle &st, uint32_t anchor, int mx, int my, Popup *owner,
                 Output *out, bool absolute) {
    if (visible()) dismiss();
    items_ = std::move(items);
    st_ = st;
    owner_ = owner;
    hover_ = press_ = kb_ = fade_row_ = -1;
    anchor_ = anchor; mx_ = mx; my_ = my;
    // only a menu without an owner (and not a submenu) takes the keyboard
    spec_.keyboard = owner || parent_ ? LayerSpec::KbNone : LayerSpec::KbOnDemand;
    close_on_focus_loss = !owner && !parent_;
    spec_.anchor = anchor;
    if (out && !visible()) spec_.output = out;
    set_exclusive(absolute ? -1 : 0);
    int m[4] = {0, 0, 0, 0};
    if (anchor & LayerSpec::AnchorTop) m[0] = my;
    if (anchor & LayerSpec::AnchorBottom) m[2] = my;
    if (anchor & LayerSpec::AnchorLeft) m[3] = mx;
    if (anchor & LayerSpec::AnchorRight) m[1] = mx;
    set_margin(m[0], m[1], m[2], m[3]);
    set_size(int(st_.width), int(content_height() + .5f));
    text_.assign(items_.size(), TextLayout());
    header_ = TextLayout();
    resized();                            // texts: a same-size reopen gets no configure (no resized call)
    if (visible()) invalidate();
    open();
}

void Menu::resized() {
    float s = scale();
    bool has_glyph = false;
    for (auto &m : items_) if (!m.glyph.empty() || !m.icon.empty()) has_glyph = true;
    for (size_t i = 0; i < items_.size(); i++) {
        auto &m = items_[i];
        if (m.separator || !m.visible) continue;
        float x = has_glyph || st_.dock ? st_.text_x : st_.glyph_x;
        float right = (m.checkable || !m.children.empty()) ? 32 : 12;
        text_[i].set(m.text, st_.text_size, Weight::Normal, s, st_.width - x - right);
    }
    if (st_.header_h > 0) header_.set(st_.header_text, 13, Weight::SemiBold, s, st_.width - 36 - 12);
}

float Menu::row_top(int i) const {
    float y = st_.pad_top + st_.header_h;
    for (int k = 0; k < i; k++) y += row_height(items_[size_t(k)]);
    return y;
}
Rect Menu::row_rect(int i) const {
    return {0, row_top(i), float(w_), row_height(items_[size_t(i)])};
}
int Menu::hit(float y) const {
    float top = st_.pad_top + st_.header_h;
    for (size_t i = 0; i < items_.size(); i++) {
        float h = row_height(items_[i]);
        if (y >= top && y < top + h) {
            const auto &m = items_[i];
            return m.separator || !m.enabled || !m.visible ? -1 : int(i);
        }
        top += h;
    }
    return -1;
}

void Menu::paint(Canvas &c, const Rect &dirty) {
    const auto &t = theme::get();
    float w = float(w_), h = float(h_);
    if (st_.dock) {
        Color bg = t.dark ? Color{8, 16, 26, uint8_t((t.lite() ? .96f : .78f) * 255)}
                          : Color{246, 247, 250, uint8_t((t.lite() ? .97f : .78f) * 255)};
        surface_bg(c, w, h, theme::T::rMd, bg, t.dark ? Color::white(.10f) : Color::black(.08f), false);
    } else {
        surface_bg(c, w, h, theme::T::rMd, glass_dark(), rim(), true);
    }
    float s = c.scale();
    (void)s;
    if (st_.header_h > 0 && dirty.y < st_.pad_top + st_.header_h) {
        Rect hr{0, st_.pad_top, w, st_.header_h};
        if (!icon(c, st_.header_icon, Rect{10, hr.y, 16, hr.h}, 16)) glyph(c, "grid", Rect{10, hr.y, 16, hr.h}, 14, text2());
        c.text(header_, 36, baseline_mid(header_, hr.y, hr.h), t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F));
    }
    // fading-out highlight (WX-11)
    float fade = 0;
    if (fade_row_ >= 0 && fade_.ms > 0) {
        float p = float(Loop::now_us() - fade_.t0) / (fade_.ms * 1000.f);
        fade = p >= 1 ? 0 : 1 - theme::ease_out(p);
    }
    for (size_t i = 0; i < items_.size(); i++) {
        const auto &m = items_[i];
        if (!m.visible) continue;
        Rect r = row_rect(int(i));
        if (r.y > dirty.y + dirty.h || r.y + r.h < dirty.y) continue;
        if (m.separator) {
            c.fill(Rect{10, r.y + float(int(r.h / 2)), w - 20, 1}, st_.dock ? (t.dark ? Color::white(.08f) : Color::black(.08f)) : divider());
            continue;
        }
        int idx = int(i);
        Rect hl{st_.inset, r.y, w - 2 * st_.inset, r.h};
        Color hov = st_.dock ? (t.dark ? Color::white(.08f) : Color::black(.06f)) : hover_strong();
        Color prs = st_.dock ? (t.dark ? Color::white(.12f) : Color::black(.09f)) : pressed();
        if (idx == press_) c.round(hl, theme::T::rSm, prs);
        else if (idx == hover_ || idx == kb_ || idx == sub_row_) c.round(hl, theme::T::rSm, hov);
        else if (idx == fade_row_ && fade > 0) c.round(hl, theme::T::rSm, hov.with_alpha(fade));
        float alpha = m.enabled ? 1.f : .4f;
        Color gcol = st_.dock ? (t.dark ? Color::rgb(0xC9CDD4) : Color::rgb(0x3A3E46)) : (idx == kb_ ? accent_text() : text2());
        Rect gb{st_.glyph_x, r.y, st_.glyph_size, r.h};
        if (!m.glyph.empty()) glyph(c, m.glyph, gb, st_.glyph_size, gcol.with_alpha(alpha), st_.glyph_stroke);
        else if (!m.icon.empty()) icon(c, m.icon, gb, st_.glyph_size + 1, alpha);
        float tx = (!m.glyph.empty() || !m.icon.empty() || st_.dock) ? st_.text_x : st_.glyph_x;
        bool any_glyph = false;
        for (auto &o : items_) if (!o.glyph.empty() || !o.icon.empty()) any_glyph = true;
        if (any_glyph) tx = st_.text_x;
        Color tc = st_.dock ? (t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F)) : text1();
        c.text(text_[i], tx, baseline_mid(text_[i], r.y, r.h), tc.with_alpha(alpha));
        if (m.checkable && m.checked)
            glyph(c, "check", Rect{w - 12 - 14, r.y, 14, r.h}, 14, st_.dock ? t.accent : accent_text(), 1.8f);
        if (!m.children.empty())
            glyph(c, "chevron-right", Rect{w - 12 - 13, r.y, 13, r.h}, 13, text2(), 1.6f);
    }
}

bool Menu::animating() {
    if (fade_row_ >= 0) {
        if (float(Loop::now_us() - fade_.t0) >= fade_.ms * 1000.f) { int r = fade_row_; fade_row_ = -1; invalidate(row_rect(r)); }
        else invalidate(row_rect(fade_row_));
    }
    return false;   // only the fading row is redrawn, never the whole menu
}

void Menu::set_hover(int i) {
    if (i == hover_) return;
    int old = hover_;
    hover_ = i;
    if (old >= 0 && old != sub_row_) {
        int ms = theme::get().ms(theme::T::fastMs);
        if (ms > 0 && i < 0) { fade_row_ = old; fade_ = {Loop::now_us(), ms}; }
        invalidate(row_rect(old));
    }
    if (i >= 0) { if (i == fade_row_) fade_row_ = -1; invalidate(row_rect(i)); }
    // CM-05: resting 280 ms on a submenu row opens it; on another row closes an open submenu
    if (rest_timer_ >= 0) { Loop::get().cancel(rest_timer_); rest_timer_ = -1; }
    if (i >= 0 && (!items_[size_t(i)].children.empty() || sub_)) {
        rest_timer_ = Loop::get().after(280, [this, i] {
            rest_timer_ = -1;
            if (hover_ != i) return;
            if (!items_[size_t(i)].children.empty()) { if (sub_row_ != i) open_sub(i); }
            else close_sub();
        });
    }
}

void Menu::pointer_motion(float, float y) { set_hover(hit(y)); }
void Menu::pointer_leave() {
    set_hover(-1);
    if (press_ >= 0) { int p = press_; press_ = -1; invalidate(row_rect(p)); }
}

void Menu::pointer_button(uint32_t button, bool pressed, float, float y) {
    int i = hit(y);
    if (pressed) {
        press_ = i;
        if (i >= 0) invalidate(row_rect(i));
        return;
    }
    int p = press_;
    press_ = -1;
    if (p >= 0) invalidate(row_rect(p));
    if (p != i || i < 0 || (button != BTN_LEFT && button != BTN_RIGHT)) return;
    activate(i);
}

Menu *Menu::root() { Menu *m = this; while (m->parent_) m = m->parent_; return m; }

void Menu::activate(int i) {
    const MenuItem &m = items_[size_t(i)];
    if (!m.enabled || m.separator) return;
    if (!m.children.empty()) { open_sub(i); return; }
    // CM-07 / PM-06: close the whole chain first, then run the action
    std::function<void()> act = m.act;
    root()->dismiss();
    if (act) act();
}

void Menu::open_sub(int i) {
    close_sub();
    MenuItem &m = items_[size_t(i)];
    if (m.on_children) m.on_children();
    if (!sub_) { sub_ = std::make_unique<Menu>(); sub_->parent_ = this; }
    sub_row_ = i;
    invalidate(row_rect(i));
    MenuStyle cs = st_;
    cs.width = 200; cs.header_h = 0;
    float ch = 12;
    for (auto &c : m.children) ch += !c.visible ? 0 : c.separator ? cs.sep_h : cs.row_h;
    float rt = row_top(i);
    uint32_t a = 0;
    int mx = 0, my = 0;
    if (anchor_ & LayerSpec::AnchorRight) { a |= LayerSpec::AnchorRight; mx = mx_ + w_ - 4; }
    else { a |= LayerSpec::AnchorLeft; mx = mx_ + w_ - 4; }
    if (anchor_ & LayerSpec::AnchorTop) { a |= LayerSpec::AnchorTop; my = my_ + int(rt) - 6; }
    else { a |= LayerSpec::AnchorBottom; my = std::max(0, my_ + h_ - int(rt) + 6 - int(ch)); }
    sub_->popup(m.children, cs, a, mx, my, nullptr);
}

void Menu::close_sub() {
    if (!sub_ || !sub_->visible()) { sub_row_ = -1; return; }
    int r = sub_row_;
    sub_row_ = -1;
    sub_->dismiss();
    if (r >= 0) invalidate(row_rect(r));
}

void Menu::dismiss() {
    if (sub_) sub_->dismiss();
    close();
}

void Menu::about_to_hide() {
    if (sub_ && sub_->visible()) sub_->dismiss();
    sub_row_ = -1;
    if (rest_timer_ >= 0) { Loop::get().cancel(rest_timer_); rest_timer_ = -1; }
    if (on_closed) { auto f = on_closed; f(); }
}

void Menu::move_kb(int dir) {
    int n = int(items_.size());
    if (!n) return;
    int i = kb_;
    for (int k = 0; k < n; k++) {
        i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
        const auto &m = items_[size_t(i)];
        if (m.visible && !m.separator && m.enabled) break;
    }
    int old = kb_;
    kb_ = i;
    if (old >= 0) invalidate(row_rect(old));
    invalidate(row_rect(kb_));
}

bool Menu::forward_key(const KeyEvent &e) {
    if (!visible()) return false;
    if (sub_ && sub_->visible()) {
        if (e.pressed && e.sym == XKB_KEY_Left) { close_sub(); return true; }
        if (sub_->forward_key(e)) return true;
    }
    if (!e.pressed) return true;
    switch (e.sym) {
    case XKB_KEY_Down: case XKB_KEY_Tab: move_kb(1); return true;
    case XKB_KEY_Up: case XKB_KEY_ISO_Left_Tab: move_kb(-1); return true;
    case XKB_KEY_Right:
        if (kb_ >= 0 && !items_[size_t(kb_)].children.empty()) { open_sub(kb_); if (sub_) sub_->move_kb(1); }
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
        if (kb_ >= 0) activate(kb_);
        return true;
    case XKB_KEY_Escape: dismiss(); return true;   // PM-07: back to the owner
    default: return true;   // the menu eats every key while open
    }
}

void Menu::key(const KeyEvent &e) { forward_key(e); }

} // namespace ds::s3
