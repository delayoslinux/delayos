// 하는 일: list.h 구현.
#include "notify/list.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "notify/server.h"
#include "session/kit.h"
#include <algorithm>
#include <cstdio>

namespace ds::s3 {

constexpr float kW = 322, kCard = 56, kGap = 6;

NoteList::NoteList() {
    auto ch = [this](uint32_t) { if (relayout) relayout(); };
    conn_[0] = notify::added.connect(ch);
    conn_[1] = notify::updated.connect(ch);
    conn_[2] = notify::removed.connect(ch);
}
NoteList::~NoteList() {
    notify::added.disconnect(conn_[0]);
    notify::updated.disconnect(conn_[1]);
    notify::removed.disconnect(conn_[2]);
}

float NoteList::build(float scale) {
    scale_ = scale;
    rows_.clear();
    const auto &all = notify::all();
    if (all.empty()) { h_ = 0; hover_ = press_ = drag_ = -1; return 0; }   // NT-30: only with rows
    float y = 0;
    Row hd; hd.kind = Row::Header;
    hd.y = 0; hd.h = 28;
    hd.a.set(_("Notifications"), 14, Weight::SemiBold, scale);
    hd.b.set(_("Clear all"), 13, Weight::Normal, scale);
    rows_.push_back(std::move(hd));
    y = 28 + 4;
    // groups by application, ordered by their newest notification (history is newest first)
    std::vector<std::string> order;
    for (auto *n : all) {
        std::string k = n->app;
        if (std::find(order.begin(), order.end(), k) == order.end()) order.push_back(k);
    }
    for (auto &app : order) {
        std::vector<notify::Note *> kids;
        for (auto *n : all) if (n->app == app) kids.push_back(n);
        bool open = std::find(expanded_.begin(), expanded_.end(), app) != expanded_.end();
        Row g; g.kind = Row::Group;
        g.app = app; g.y = y; g.h = 22; g.count = int(kids.size());
        g.a.set(app.empty() ? _("Other notifications") : app, 12, Weight::Normal, scale, 180);
        if (kids.size() > 1) {
            char b[64];
            snprintf(b, sizeof b, open ? _("Show less") : _("Show all %d"), int(kids.size()));
            g.b.set(b, 12, Weight::Normal, scale);
        }
        rows_.push_back(std::move(g));
        y += 22 + 2;
        size_t n = open ? kids.size() : 1;   // group limit 1 (NT-02)
        for (size_t i = 0; i < n; i++) {
            Row c; c.kind = Row::Card;
            c.id = kids[i]->id; c.app = app; c.y = y; c.h = kCard;
            c.a.set(kids[i]->summary.empty() ? kids[i]->app : kids[i]->summary, 13, Weight::SemiBold, scale, kW - 48 - 28);
            c.b.set(kids[i]->body, 12, Weight::Normal, scale, kW - 48 - 28);
            rows_.push_back(std::move(c));
            y += kCard + kGap;
        }
        y += 4;
    }
    h_ = y;
    if (hover_ >= int(rows_.size())) hover_ = -1;
    press_ = drag_ = -1;
    return h_;
}

Rect NoteList::row_rect(int i) const { const Row &r = rows_[size_t(i)]; return {-2, r.y - 2, kW + 4, r.h + 4}; }

int NoteList::hit(float x, float y, int &part) const {
    part = 0;
    for (size_t i = 0; i < rows_.size(); i++) {
        const Row &r = rows_[i];
        if (y < r.y || y >= r.y + r.h || x < 0 || x >= kW) continue;
        if (r.kind == Row::Header) part = x >= kW - r.b.width() - 4 ? 1 : 0;
        else if (r.kind == Row::Group) {
            if (x >= kW - 16) part = 2;                                         // × closes the group
            else if (r.count > 1 && x >= kW - 16 - 8 - r.b.width() - 4) part = 1;   // show all / less
        } else part = (x >= kW - 8 - 16 && y < r.y + 8 + 16) ? 2 : 0;           // × on hover
        return int(i);
    }
    return -1;
}

float NoteList::offset(const Row &r, float &alpha) const {
    alpha = 1;
    if (r.kind != Row::Card) {
        if (clearing_) { float t = std::min(1.f, float(Loop::now_us() - clear_t0_) / 200000.f); alpha = 1 - t; }
        return 0;
    }
    for (auto &f : fly_)
        if (f.id == r.id) {
            float t = f.ms ? std::min(1.f, float(Loop::now_us() - f.t0) / (f.ms * 1000.f)) : 1;
            float x = f.from + (f.to - f.from) * theme::ease_out(t);
            alpha = f.dismiss ? std::max(0.f, 1 - x / kW) : std::max(0.f, 1 - x / kW);
            return x;
        }
    if (dragging_ && drag_ >= 0 && rows_[size_t(drag_)].id == r.id) { alpha = std::max(0.f, 1 - drag_dx_ / kW); return drag_dx_; }
    if (clearing_) {
        int idx = 0;
        for (auto &o : rows_) { if (&o == &r) break; if (o.kind == Row::Card) idx++; }
        float t = float(Loop::now_us() - clear_t0_) / 1000.f - std::min(idx, 8) * 24.f;
        t = std::max(0.f, std::min(1.f, t / 200.f));
        alpha = 1 - t;
        return kW * .7f * theme::ease_out(t);
    }
    return 0;
}

void NoteList::paint(Canvas &c, float ox, float oy, const Rect &dirty) {
    const auto &t = theme::get();
    for (size_t i = 0; i < rows_.size(); i++) {
        const Row &r = rows_[i];
        if (oy + r.y > dirty.y + dirty.h || oy + r.y + r.h < dirty.y) continue;
        float a;
        float dx = offset(r, a);
        if (a <= 0) continue;
        float x = ox + dx, y = oy + r.y;
        bool hv = int(i) == hover_;
        if (r.kind == Row::Header) {
            c.text(r.a, x, baseline_mid(r.a, y, r.h), text1().with_alpha(a));
            Color cc = hv && hover_part_ == 1 ? t.accent : text2();
            c.text(r.b, x + kW - r.b.width(), baseline_mid(r.b, y, r.h), cc.with_alpha(a));
        } else if (r.kind == Row::Group) {
            c.text(r.a, x + 2, baseline_mid(r.a, y, r.h), text2().with_alpha(a));
            if (r.count > 1) c.text(r.b, x + kW - 16 - 8 - r.b.width(), baseline_mid(r.b, y, r.h), (hv && hover_part_ == 1 ? text1() : text2()).with_alpha(a));
            glyph(c, "x", Rect{x + kW - 14, y, 12, r.h}, 12, (hv && hover_part_ == 2 ? text1() : text2()).with_alpha(a));
        } else {
            notify::Note *n = notify::find(r.id);
            if (!n) continue;
            Rect card{x, y, kW, r.h};
            c.round(card, theme::T::rMd, (t.dark ? Color::white(.08f) : Color::white(.75f)).with_alpha(a));
            c.border(card, theme::T::rMd, 1, (t.dark ? Color::white(.06f) : Color::white(.30f)).with_alpha(a));
            if (hv && hover_part_ != 2) c.round(card, theme::T::rMd, hover().with_alpha(a));
            Rect tile{x + 10, y + (r.h - 28) / 2, 28, 28};
            c.round(tile, theme::T::rSm, Color::white(.08f).with_alpha(a));
            bool ok = false;
            if (n->image) { c.image_scaled(n->image, Rect{tile.x + 5, tile.y + 5, 18, 18}, a); ok = true; }
            if (!ok) ok = icon(c, !n->icon_name.empty() ? n->icon_name : n->app_icon, tile, 18, a);
            if (!ok) glyph(c, "bell", tile, 14, text1().with_alpha(a));
            float th = r.a.height() + (r.b.str().empty() ? 0 : 2 + r.b.height());
            float ty = y + (r.h - th) / 2;
            c.text(r.a, x + 48, ty + r.a.ascent(), text1().with_alpha(a));
            if (!r.b.str().empty()) c.text(r.b, x + 48, ty + r.a.height() + 2 + r.b.ascent(), text2().with_alpha(a));
            if (hv) glyph(c, "x", Rect{x + kW - 8 - 12, y + 8, 12, 12}, 12, (hover_part_ == 2 ? text1() : text2()).with_alpha(a));
        }
    }
}

bool NoteList::animating() {
    bool any = false;
    uint64_t now = Loop::now_us();
    for (size_t k = 0; k < fly_.size();) {
        Fly &f = fly_[k];
        for (size_t i = 0; i < rows_.size(); i++) if (rows_[i].id == f.id && invalidate) invalidate(row_rect(int(i)));
        if (now - f.t0 >= uint64_t(f.ms) * 1000) {
            uint32_t id = f.id;
            bool d = f.dismiss;
            fly_.erase(fly_.begin() + long(k));
            if (d) notify::dismiss(id);   // rebuilds the list (relayout)
            continue;
        }
        any = true;
        k++;
    }
    if (clearing_) {
        for (size_t i = 0; i < rows_.size(); i++) if (invalidate) invalidate(row_rect(int(i)));
        int cards = 0;
        for (auto &r : rows_) if (r.kind == Row::Card) cards++;
        float total = 200 + std::min(cards, 8) * 24.f;
        if ((now - clear_t0_) / 1000.f >= total) { clearing_ = false; notify::clear_all(); }
        else any = true;
    }
    return any;
}

void NoteList::motion(float x, float y) {
    if (dragging_ || (press_ >= 0 && rows_[size_t(press_)].kind == Row::Card && x - drag_x0_ > 6)) {
        // NT-34: drag right only
        if (!dragging_) { dragging_ = true; drag_ = press_; }
        drag_dx_ = std::max(0.f, x - drag_x0_);
        if (invalidate) invalidate(row_rect(drag_));
        return;
    }
    int part;
    int h = hit(x, y, part);
    if (h == hover_ && part == hover_part_) return;
    if (hover_ >= 0 && invalidate) invalidate(row_rect(hover_));
    hover_ = h; hover_part_ = part;
    if (h >= 0 && invalidate) invalidate(row_rect(h));
}

void NoteList::leave() {
    if (hover_ >= 0 && invalidate) invalidate(row_rect(hover_));
    hover_ = -1;
    if (dragging_) { button(false, drag_x0_ + drag_dx_, rows_[size_t(drag_)].y + 1); }
    press_ = -1;
}

void NoteList::button(bool pressed, float x, float y) {
    int part;
    int h = hit(x, y, part);
    if (pressed) { press_ = h; drag_x0_ = x; drag_dx_ = 0; dragging_ = false; return; }
    int p = press_;
    press_ = -1;
    if (dragging_) {
        dragging_ = false;
        const Row &r = rows_[size_t(drag_)];
        int ms = theme::get().ms(drag_dx_ > kW * .3f ? 400 : 150);
        bool out = drag_dx_ > kW * .3f;
        if (ms <= 0) { if (out) notify::dismiss(r.id); else if (invalidate) invalidate(row_rect(drag_)); }
        else fly_.push_back({r.id, drag_dx_, out ? kW : 0.f, Loop::now_us(), ms, out});
        drag_ = -1;
        return;
    }
    if (h < 0 || h != p || clearing_) return;
    Row &r = rows_[size_t(h)];
    if (r.kind == Row::Header && part == 1) {
        // NT-35: rows slide out staggered, then everything is cleared; at once with motion 0
        if (theme::get().motion <= 0) notify::clear_all();
        else { clearing_ = true; clear_t0_ = Loop::now_us(); if (invalidate) invalidate(Rect{-2, 0, kW + 4, h_}); }
    } else if (r.kind == Row::Group) {
        if (part == 1) {
            auto it = std::find(expanded_.begin(), expanded_.end(), r.app);
            if (it == expanded_.end()) expanded_.push_back(r.app); else expanded_.erase(it);
            if (relayout) relayout();
        } else if (part == 2) {
            std::vector<uint32_t> ids;
            for (auto *n : notify::all()) if (n->app == r.app) ids.push_back(n->id);
            for (auto id : ids) notify::dismiss(id);
        }
    } else if (r.kind == Row::Card) {
        uint32_t id = r.id;
        if (part == 2) notify::dismiss(id);
        else if (notify::Note *n = notify::find(id)) {
            if (n->has_default) notify::invoke(id, "default");
            else if (!n->desktop.empty()) { /* nothing to invoke: leave it */ }
        }
    }
}

}
