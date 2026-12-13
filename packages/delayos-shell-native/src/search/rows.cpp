// 하는 일: rows.h 구현.
#include "search/rows.h"
#include <algorithm>

namespace ds {

void ResultList::configure(float x, float y, float w, int slots, Style st) {
    x_ = x; y_ = y; w_ = w; st_ = st;
    slots_.resize(size_t(slots));
}

void ResultList::scale_changed(float s) {
    scale_ = s;
    for (int i = 0; i < int(rows_.size()); i++) layout_slot(i);
}

void ResultList::layout_slot(int i) {
    if (i >= int(slots_.size())) return;
    Slot &s = slots_[size_t(i)];
    if (i >= int(rows_.size())) { s.filled = false; return; }
    const auto &r = rows_[size_t(i)];
    // text runs from after the tile to 12 px before the ↵ glyph (16 px at right 18)
    float tx = st_.pad + st_.tile + 12, maxw = w_ - tx - 12 - 34;
    kit::set_text(s.title, r.title, theme::T::fsRow, Weight::SemiBold, scale_, maxw);
    kit::set_text(s.sub, r.subtitle, theme::T::fsSmall, Weight::Normal, scale_, maxw);
}

void ResultList::inval_row(int i) { if (invalidate && i >= 0 && i < int(slots_.size())) invalidate(row_rect(i)); }

bool ResultList::set(std::vector<search::Row> &&rows) {
    if (rows.size() > slots_.size()) rows.resize(slots_.size());
    bool same = rows.size() == rows_.size();
    for (size_t i = 0; same && i < rows.size(); i++) same = rows[i].same(rows_[i]);
    if (same) { rows_ = std::move(rows); return false; }   // (pointers inside may be new: keep the fresh ones)
    const auto &t = theme::get();
    int n_old = int(rows_.size());
    std::vector<search::Row> old = std::move(rows_);
    rows_ = std::move(rows);
    for (int i = 0; i < int(slots_.size()); i++) {
        Slot &s = slots_[size_t(i)];
        bool has = i < int(rows_.size());
        bool changed = has != (i < n_old) || (has && !rows_[size_t(i)].same(old[size_t(i)]));
        if (!changed) continue;
        if (has) {
            layout_slot(i);
            // CB-32 / CB-34: in-place swap; a slot that fills waits index x stagger (18 ms)
            bool appearing = !s.filled;
            if (t.motion > 0) s.fade.go(1.f, t.ms(150), 0.f, appearing ? t.ms(18) * i : 0);
            else s.fade.set(1.f);
            s.filled = true;
        } else s.filled = false;
        inval_row(i);
    }
    // CB-31: the selection goes back to the first row whenever the rows change
    select(0, false);
    return true;
}

void ResultList::select(int i, bool animate) {
    if (rows_.empty()) { if (pill_shown_) inval_row(sel_); pill_shown_ = false; sel_ = 0; return; }
    i = std::clamp(i, 0, int(rows_.size()) - 1);
    float to = y_ + i * st_.pitch;
    int old = sel_;
    float old_y = pill_.value();
    sel_ = i;
    const auto &t = theme::get();
    if (!pill_shown_ || !animate || t.motion <= 0) pill_.set(to);
    else if (pill_.b != to) pill_.go(to, t.ms(theme::T::slideMs));
    pill_shown_ = true;
    if (invalidate) {
        invalidate(Rect{x_, old_y, w_, st_.row_h});
        inval_row(old);
        inval_row(sel_);
    }
}

void ResultList::move(int d, bool wrap) {
    if (rows_.empty()) return;
    int n = int(rows_.size()), i = sel_ + d;
    if (wrap) i = ((i % n) + n) % n; else i = std::clamp(i, 0, n - 1);
    select(i);
}

int ResultList::hit(float x, float y) const {
    for (int i = 0; i < int(rows_.size()); i++) if (row_rect(i).contains(x, y)) return i;
    return -1;
}

bool ResultList::pointer_motion(float x, float y) {
    int h = hit(x, y);
    if (h != hover_) { int o = hover_; hover_ = h; inval_row(o); inval_row(h); }
    // only a real pointer move selects (rows changing under a resting cursor do not)
    bool real = last_px_ >= 0 && (x != last_px_ || y != last_py_);
    last_px_ = x; last_py_ = y;
    if (real && h >= 0 && h != sel_) { select(h); return true; }
    return false;
}

void ResultList::pointer_leave() {
    int o = hover_;
    hover_ = -1;
    last_px_ = last_py_ = -1;
    inval_row(o);
}

bool ResultList::tick() {
    bool any = false;
    if (pill_.running()) {
        any = true;
        float a = std::min(pill_.a, pill_.b), b = std::max(pill_.a, pill_.b);
        if (invalidate) invalidate(Rect{x_, a, w_, b - a + st_.row_h});
    }
    for (int i = 0; i < int(slots_.size()); i++)
        if (slots_[size_t(i)].fade.running()) { any = true; inval_row(i); }
    return any;
}

void ResultList::paint(Canvas &c, const Rect &dirty) {
    const kit::Pal &p = kit::pal();
    if (pill_shown_ && !rows_.empty()) c.round(Rect{x_, pill_.value(), w_, st_.row_h}, theme::T::rMd, p.accentSoft);
    for (int i = 0; i < int(rows_.size()) && i < int(slots_.size()); i++) {
        Rect rr = row_rect(i);
        if (rr.y > dirty.y + dirty.h || rr.y + rr.h < dirty.y) continue;
        const auto &r = rows_[size_t(i)];
        const Slot &s = slots_[size_t(i)];
        if (i == hover_ && i != sel_) c.round(rr, theme::T::rMd, p.hover);
        float k = s.fade.value();
        float alpha = .45f + .55f * k, dy = 5.f * (1.f - k);
        float cy = rr.y + rr.h / 2 + dy;
        float tcx = rr.x + st_.pad + st_.tile / 2;
        if (*r.glyph) {
            c.round(Rect{rr.x + st_.pad, cy - st_.tile / 2, st_.tile, st_.tile}, theme::T::rSm, p.answerTile.with_alpha(alpha));
            kit::glyph(c, r.glyph, tcx, cy, 16, p.accent.with_alpha(alpha));
        } else {
            kit::icon(c, r.icon, tcx, cy, st_.icon, alpha);
        }
        float tx = rr.x + st_.pad + st_.tile + 12;
        if (s.sub.str().empty()) kit::text_mid(c, s.title, tx, cy, p.text1.with_alpha(alpha));
        else {
            float th = s.title.height(), sh = s.sub.height(), tot = th + 1 + sh;
            float top = cy - tot / 2;
            c.text(s.title, tx, top + s.title.ascent(), p.text1.with_alpha(alpha));
            c.text(s.sub, tx, top + th + 1 + s.sub.ascent(), p.text2.with_alpha(alpha));
        }
        if (i == sel_) kit::glyph(c, "corner-down-left", rr.x + rr.w - 18 - 8, cy, 16, p.text2.with_alpha(alpha));
    }
}

} // namespace ds
