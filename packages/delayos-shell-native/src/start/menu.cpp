// 하는 일: menu.h 구현.
#include "start/menu.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace { constexpr float kSep = 9, kPad = 6; }

void GlassMenu::set_items(std::vector<Item> items, float row_h, float width) {
    items_ = std::move(items);
    row_h_ = row_h;
    w_ = width;
    labels_.assign(items_.size(), TextLayout{});
    scale_changed(scale_);
    reset();
}

void GlassMenu::scale_changed(float s) {
    scale_ = s;
    for (size_t i = 0; i < items_.size(); i++) {
        if (items_[i].separator) continue;
        float tx = items_[i].glyph ? 14 + 14 + 10 : 14;
        float maxw = w_ - tx - (items_[i].submenu ? 12 + 12 + 8 : 12);
        kit::set_text(labels_[i], items_[i].label, theme::T::fsBody, Weight::Normal, s, maxw);
    }
}

float GlassMenu::height() const {
    float h = 2 * kPad;
    for (auto &it : items_) h += it.separator ? kSep : row_h_;
    return h;
}

Rect GlassMenu::row_rect(int i) const {
    float y = y_ + kPad;
    for (int k = 0; k < i && k < int(items_.size()); k++) y += items_[size_t(k)].separator ? kSep : row_h_;
    return Rect{x_, y, w_, i >= 0 && i < int(items_.size()) && items_[size_t(i)].separator ? kSep : row_h_};
}

void GlassMenu::reset() {
    hover_ = key_ = held_ = fading_ = -1;
    key_a_.set(0);
    hover_fade_.set(0);
}

int GlassMenu::next(int from, int d) const {
    int n = int(items_.size());
    if (n == 0) return -1;
    int i = from;
    if (i < 0) i = d > 0 ? -1 : n;
    for (int k = 0; k < n; k++) {
        i = ((i + d) % n + n) % n;
        if (!items_[size_t(i)].separator) return i;
    }
    return -1;
}

void GlassMenu::set_key(int i) {
    const auto &t = theme::get();
    Rect r = row_rect(i);
    if (invalidate && key_ >= 0) invalidate(row_rect(key_));
    // WX-13: no slide on the first selection; slides in slideMs afterwards
    if (key_ < 0 || t.motion <= 0) key_y_.set(r.y);
    else key_y_.go(r.y, t.ms(theme::T::slideMs));
    key_a_.set(1);
    key_ = i;
    if (invalidate) invalidate(r);
}

bool GlassMenu::key(const KeyEvent &e) {
    if (!e.pressed) return false;
    switch (e.sym) {
    case XKB_KEY_Down: set_key(next(key_, 1)); return true;
    case XKB_KEY_Up: set_key(next(key_, -1)); return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
        if (key_ >= 0 && activated) activated(key_);
        return key_ >= 0;
    default: return false;
    }
}

void GlassMenu::pointer_motion(float x, float y) {
    int h = -1;
    for (int i = 0; i < int(items_.size()); i++)
        if (!items_[size_t(i)].separator && row_rect(i).contains(x, y)) h = i;
    if (h == hover_) return;
    const auto &t = theme::get();
    // WX-11: the hover highlight appears at once and fades out in fastMs
    if (hover_ >= 0) { fading_ = hover_; hover_fade_.go(0, t.ms(theme::T::fastMs), 1.f); if (invalidate) invalidate(row_rect(hover_)); }
    hover_ = h;
    if (h >= 0 && invalidate) invalidate(row_rect(h));
}

void GlassMenu::pointer_leave() { pointer_motion(-1, -1); }

bool GlassMenu::pointer_button(uint32_t button, bool pressed, float x, float y) {
    if (!bounds().contains(x, y)) return false;
    if (!pressed && button == 0x110) {
        for (int i = 0; i < int(items_.size()); i++)
            if (!items_[size_t(i)].separator && row_rect(i).contains(x, y)) { if (activated) activated(i); break; }
    }
    return true;
}

bool GlassMenu::tick() {
    bool any = false;
    if (key_y_.running()) {
        any = true;
        if (invalidate) {
            float a = std::min(key_y_.a, key_y_.b), b = std::max(key_y_.a, key_y_.b);
            invalidate(Rect{x_, a, w_, b - a + row_h_});
        }
    }
    if (hover_fade_.running() && fading_ >= 0) { any = true; if (invalidate) invalidate(row_rect(fading_)); }
    return any;
}

void GlassMenu::paint(Canvas &c, const Rect &dirty) {
    const kit::Pal &p = kit::pal();
    auto pill = [&](float y, float a) { c.round(Rect{x_ + 4, y, w_ - 8, row_h_}, theme::T::rSm, p.hoverStrong.with_alpha(a)); };
    if (fading_ >= 0 && fading_ != hover_ && hover_fade_.running()) pill(row_rect(fading_).y, hover_fade_.value());
    if (hover_ >= 0 && hover_ != key_) pill(row_rect(hover_).y, 1);
    if (held_ >= 0 && held_ != hover_ && held_ != key_) pill(row_rect(held_).y, 1);
    if (key_ >= 0) pill(key_y_.value(), key_a_.value());
    for (int i = 0; i < int(items_.size()); i++) {
        Rect r = row_rect(i);
        if (r.y > dirty.y + dirty.h || r.y + r.h < dirty.y) continue;
        const Item &it = items_[size_t(i)];
        if (it.separator) {
            c.fill(Rect{r.x + 10, r.y + 4, r.w - 20, 1}, p.dark ? Color::white(.08f) : Color::black(.08f));
            continue;
        }
        float cy = r.y + r.h / 2;
        float tx = r.x + 14;
        if (it.glyph) {
            kit::glyph(c, it.glyph, r.x + 14 + 7, cy, 14, i == key_ ? p.accentText : p.text2);
            tx += 14 + 10;
        }
        kit::text_mid(c, labels_[size_t(i)], tx, cy, p.text1);
        if (it.submenu) kit::glyph(c, "chevron-right", r.x + r.w - 12 - 6, cy, 12, p.text2);
    }
}

} // namespace ds
