// 하는 일: applist.h 구현.
#include "start/applist.h"
#include "search/hangul.h"
#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace { constexpr float kHead = 36, kRow = 44, kGap = 4, kCellW = 56, kCellH = 48; }

void AppList::build() {
    const auto &all = apps::all();
    gen_ = apps::generation();
    ent_.clear();
    group_first_.assign(hangul::kGroups, -1);
    float y = 0;
    int g = -1;
    for (auto &a : all) {
        if (a.group != g) {
            g = a.group;
            group_first_[size_t(g)] = int(ent_.size());
            ent_.push_back({g, nullptr, y, kHead, {}, false});
            y += kHead;
        }
        ent_.push_back({g, &a, y, kRow, {}, false});
        y += kRow;
    }
    content_h_ = y;
    hover_ = press_ = sel_ = -1;
    clamp_scroll();
}

void AppList::rebuild_if_changed() {
    if (ent_.empty() || gen_ != apps::generation()) { build(); inval(); }
}

void AppList::reset() {
    rebuild_if_changed();
    scroll_ = 0;
    sel_ = -1;
    focused = false;
    letters_ = false;
    inval();
}

void AppList::close_letters() { letters_ = false; inval(); }

void AppList::lay(Ent &e) {
    if (e.laid) return;
    e.laid = true;
    if (e.app) kit::set_text(e.label, e.app->name, theme::T::fsBody, Weight::Normal, scale_, view_.w - 12 - 12 - 24 - 14 - 12);
    else kit::set_text(e.label, hangul::group_label(e.group), theme::T::fsBody, Weight::SemiBold, scale_);
}

void AppList::clamp_scroll() {
    float mx = std::max(0.f, content_h_ - view_.h);
    scroll_ = std::clamp(scroll_, 0.f, mx);
}
void AppList::scroll_to(float s) {
    float o = scroll_;
    scroll_ = s;
    clamp_scroll();
    if (scroll_ != o) inval();
}

void AppList::ensure_visible(int i) {
    if (i < 0) return;
    const Ent &e = ent_[size_t(i)];
    // the group header of the first row of a group comes into view with it
    float top = e.y;
    if (i > 0 && !ent_[size_t(i - 1)].app) top = ent_[size_t(i - 1)].y;
    if (top < scroll_) scroll_to(top);
    else if (e.y + e.h > scroll_ + view_.h) scroll_to(e.y + e.h - view_.h);
}

int AppList::first_app() const {
    for (int i = 0; i < int(ent_.size()); i++) if (ent_[size_t(i)].app) return i;
    return -1;
}

void AppList::select(int i) {
    if (i < 0 || i >= int(ent_.size()) || !ent_[size_t(i)].app) return;
    const auto &t = theme::get();
    float y = ent_[size_t(i)].y;
    if (sel_ < 0 || t.motion <= 0) sel_y_.set(y); else sel_y_.go(y, t.ms(theme::T::slideMs));
    sel_ = i;
    ensure_visible(i);
    inval();
}

int AppList::at(float x, float y) const {
    if (!view_.contains(x, y) || x > view_.x + view_.w - 12) return -1;
    float cy = y - view_.y + scroll_;
    auto it = std::upper_bound(ent_.begin(), ent_.end(), cy, [](float v, const Ent &e) { return v < e.y; });
    if (it == ent_.begin()) return -1;
    int i = int(it - ent_.begin()) - 1;
    return cy < ent_[size_t(i)].y + ent_[size_t(i)].h ? i : -1;
}

Rect AppList::letter_cell(int g) const {
    int col = g % 7, row = g / 7;
    float gw = 7 * kCellW + 6 * kGap;
    float x0 = view_.x + (view_.w - 12 - gw) / 2;
    return Rect{x0 + col * (kCellW + kGap), view_.y + 8 + row * (kCellH + kGap), kCellW, kCellH};
}

Rect AppList::bar_rect() const { return Rect{view_.x + view_.w - 10, view_.y, 10, view_.h}; }

void AppList::jump(int g) {
    int i = group_first_[size_t(g)];
    if (i < 0) return;
    letters_ = false;
    // AA-13: the group's first row at the top, selected; keys go back to the list
    scroll_ = ent_[size_t(i)].y;
    clamp_scroll();
    focused = true;
    sel_ = -1;
    select(i + 1);
    inval();
}

AppList::Out AppList::key(const KeyEvent &e) {
    if (!e.pressed) return Out::None;
    if (letters_) {
        int g = lkey_;
        switch (e.sym) {
        case XKB_KEY_Left: g--; break;
        case XKB_KEY_Right: g++; break;
        case XKB_KEY_Up: g -= 7; break;
        case XKB_KEY_Down: g += 7; break;
        case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
            if (!e.repeat && group_first_[size_t(lkey_)] >= 0) jump(lkey_);
            return Out::Used;
        case XKB_KEY_Escape: close_letters(); return Out::Used;   // AA-14
        default: return Out::Used;
        }
        if (g >= 0 && g < hangul::kGroups) { lkey_ = g; inval(); }
        return Out::Used;
    }
    int n = int(ent_.size());
    auto step = [&](int from, int d, int count) {
        int i = from, last = from;
        while (count > 0) {
            i += d;
            if (i < 0 || i >= n) break;
            if (ent_[size_t(i)].app) { last = i; count--; }
        }
        return last;
    };
    switch (e.sym) {
    case XKB_KEY_Down: select(step(sel_, 1, 1)); return Out::Used;
    case XKB_KEY_Up: {
        int i = step(sel_, -1, 1);
        if (i == sel_) { focused = false; inval(); return Out::ToField; }   // ↑ on the first row
        select(i);
        return Out::Used;
    }
    case XKB_KEY_Home: select(first_app()); return Out::Used;
    case XKB_KEY_End: select(step(n, -1, 1)); return Out::Used;
    case XKB_KEY_Page_Down: select(step(sel_, 1, 8)); return Out::Used;
    case XKB_KEY_Page_Up: select(step(sel_, -1, 8)); return Out::Used;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space:
        if (!e.repeat && sel_ >= 0 && ent_[size_t(sel_)].app && launch) launch(*ent_[size_t(sel_)].app);
        return Out::Used;
    case XKB_KEY_Tab: focused = false; inval(); return Out::ToPower;
    case XKB_KEY_ISO_Left_Tab: focused = false; inval(); return Out::ToBack;
    default:
        if (!e.ctrl && !e.alt && !e.super && e.utf8[0] && uint8_t(e.utf8[0]) >= 0x20 && e.utf8[0] != 0x7F) {
            focused = false;
            inval();
            return Out::TypeAhead;
        }
        return Out::None;
    }
}

void AppList::pointer_motion(float x, float y) {
    if (bar_drag_) {
        float track = view_.h, thumb = std::max(24.f, view_.h * view_.h / std::max(1.f, content_h_));
        float k = (content_h_ - view_.h) / std::max(1.f, track - thumb);
        scroll_to(drag_s0_ + (y - drag_y0_) * k);
        return;
    }
    if (letters_) {
        int h = -1;
        for (int g = 0; g < hangul::kGroups; g++) if (group_first_[size_t(g)] >= 0 && letter_cell(g).contains(x, y)) h = g;
        if (h != lhover_) { lhover_ = h; inval(); }
        return;
    }
    bool bh = content_h_ > view_.h && bar_rect().contains(x, y);
    if (bh != bar_hover_) {
        bar_hover_ = bh;
        const auto &t = theme::get();
        bar_w_.go(bh ? 1.f : 0.f, t.ms(theme::T::fastMs));
        if (invalidate) invalidate(bar_rect());
    }
    int h = at(x, y);
    if (h != hover_) { hover_ = h; inval(); }
}

void AppList::pointer_leave() {
    hover_ = press_ = lhover_ = -1;
    if (bar_hover_) { bar_hover_ = false; bar_w_.go(0, theme::get().ms(theme::T::fastMs)); }
    inval();
}

void AppList::pointer_button(uint32_t b, bool pressed, float x, float y) {
    if (b != 0x110) return;
    if (letters_) {
        if (pressed) return;
        for (int g = 0; g < hangul::kGroups; g++)
            if (letter_cell(g).contains(x, y)) { if (group_first_[size_t(g)] >= 0) jump(g); return; }
        return;
    }
    if (pressed && content_h_ > view_.h && bar_rect().contains(x, y)) {
        bar_drag_ = true;
        drag_y0_ = y;
        drag_s0_ = scroll_;
        inval();
        return;
    }
    if (!pressed && bar_drag_) { bar_drag_ = false; inval(); return; }
    int i = at(x, y);
    if (pressed) { press_ = i; inval(); return; }
    int p = press_;
    press_ = -1;
    inval();
    if (i < 0 || i != p) return;
    if (!ent_[size_t(i)].app) { letters_ = true; lhover_ = -1; lkey_ = ent_[size_t(i)].group; inval(); return; }   // AA-07
    if (launch) launch(*ent_[size_t(i)].app);
}

void AppList::axis(float dy) {
    if (letters_) return;
    scroll_to(scroll_ + dy * 2.5f);
}

bool AppList::tick() {
    bool any = false;
    if (sel_y_.running()) { any = true; inval(); }
    if (bar_w_.running()) { any = true; if (invalidate) invalidate(bar_rect()); }
    return any;
}

void AppList::paint(Canvas &c, const Rect &dirty, float alpha, float dy) {
    const kit::Pal &p = kit::pal();
    Rect v{view_.x, view_.y + dy, view_.w, view_.h};
    kit::ClipScope clip(c, v, dirty);
    if (clip.empty()) return;
    if (letters_) {
        for (int g = 0; g < hangul::kGroups; g++) {
            kit::set_text(letter_lay_[g], hangul::group_label(g), 15, Weight::SemiBold, scale_);
            Rect r = letter_cell(g);
            r.y += dy;
            bool has = group_first_[size_t(g)] >= 0;
            if (g == lhover_ || g == lkey_) c.round(r, theme::T::rSm, p.hover.with_alpha(alpha));
            const TextLayout &l = letter_lay_[g];
            kit::text_mid(c, l, r.x + (r.w - l.width()) / 2, r.y + r.h / 2, (has ? p.text1 : p.text3).with_alpha(alpha));
        }
        return;
    }
    float top = v.y - scroll_;
    if (focused && sel_ >= 0)
        c.round(Rect{v.x, top + sel_y_.value(), v.w - 12, kRow}, theme::T::rMd, p.accentSoft.with_alpha(alpha));
    auto first = std::upper_bound(ent_.begin(), ent_.end(), scroll_, [](float val, const Ent &e) { return val < e.y; });
    if (first != ent_.begin()) --first;
    for (auto it = first; it != ent_.end(); ++it) {
        Ent &e = *it;
        float y = top + e.y;
        if (y > v.y + v.h) break;
        if (y + e.h < dirty.y || y > dirty.y + dirty.h) continue;
        lay(e);
        int i = int(it - ent_.begin());
        if (e.app) {
            Rect r{v.x, y, v.w - 12, kRow};
            if (i == press_) c.round(r, theme::T::rMd, p.hoverStrong.with_alpha(alpha));
            else if (i == hover_) c.round(r, theme::T::rMd, p.hover.with_alpha(alpha));
            kit::icon(c, e.app->icon, r.x + 12 + 12, r.y + r.h / 2, 24, alpha);
            kit::text_mid(c, e.label, r.x + 12 + 24 + 14, r.y + r.h / 2, p.text1.with_alpha(alpha));
        } else {
            Rect box{v.x + 6, y + 4, 32, 28};
            if (i == hover_) c.round(box, theme::T::rSm, p.hover.with_alpha(alpha));
            kit::text_mid(c, e.label, box.x + (box.w - e.label.width()) / 2, box.y + box.h / 2, p.text1.with_alpha(alpha));
        }
    }
    // AA-11: overlay scroll bar
    if (content_h_ > view_.h) {
        float thumb = std::max(24.f, view_.h * view_.h / content_h_);
        float ty = v.y + (view_.h - thumb) * (scroll_ / (content_h_ - view_.h));
        float k = bar_drag_ ? 1.f : bar_w_.value();
        float w = 3 + 3 * k;
        Color col = bar_drag_ ? (p.dark ? Color::white(.45f) : Color::black(.50f))
                              : (p.dark ? Color::white(.20f + .12f * k) : Color::black(.25f + .15f * k));
        float op = (bar_hover_ || bar_drag_) ? 1.f : .55f;
        c.round(Rect{v.x + v.w - 2 - w, ty, w, thumb}, w / 2, col.with_alpha(op * alpha));
    }
}

} // namespace ds
