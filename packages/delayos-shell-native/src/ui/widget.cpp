// 하는 일: libdelayui 위젯 바탕(나무, 배치, 움직임), 스크롤, 보이는 줄만 그리는 목록/격자.
// 부르는 곳: ui/widget.h 를 쓰는 모든 곳.
#include "ui/widget.h"
#include "core/loop.h"
#include "ui/theme.h"
#include "ui/window.h"
#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::ui {

bool mod_active(const char *name) {
    xkb_state *s = Wl::get().xkb;
    return s && xkb_state_mod_name_is_active(s, name, XKB_STATE_MODS_EFFECTIVE) > 0;
}
static bool ctrl_down() { return mod_active(XKB_MOD_NAME_CTRL); }
static bool shift_down() { return mod_active(XKB_MOD_NAME_SHIFT); }

Size preferred(Widget *k, float avail) {
    Size s = k->measure(avail);
    if (k->fixed_w >= 0) s.w = k->fixed_w;
    if (k->fixed_h >= 0) s.h = k->fixed_h;
    s.w = std::max(s.w, k->min_w);
    s.h = std::max(s.h, k->min_h);
    return s;
}

static Rect meet(const Rect &a, const Rect &b) {
    float x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    float x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
    return {x0, y0, std::max(0.f, x1 - x0), std::max(0.f, y1 - y0)};
}

// ---------------------------------------------------------------- Anim
Anim::~Anim() { if (win_) win_->remove_anim(this); }

float Anim::v() const {
    if (!win_ || ms_ <= 0) return to_;
    float t = float(Loop::now_us() - t0_) / 1000.f / float(ms_);
    if (t >= 1) return to_;
    return from_ + (to_ - from_) * theme::ease_out(t);
}

void Anim::set(float v) {
    if (win_) { win_->remove_anim(this); win_ = nullptr; }
    from_ = to_ = v;
}

void Anim::go(Widget *o, float to, int ms) {
    owner = o;
    if (to == to_ && win_) return;
    float now = v();
    Window *w = o ? o->window() : nullptr;
    int d = theme::get().ms(ms);
    if (!w || d <= 0 || !w->visible()) { set(to); if (o) o->update(); return; }
    from_ = now;
    to_ = to;
    ms_ = d;
    t0_ = Loop::now_us();
    if (!win_) { win_ = w; w->add_anim(this); }
    o->update();
}

bool Anim::tick(uint64_t now) {
    if (owner) owner->update();
    if (float(now - t0_) / 1000.f >= float(ms_)) { win_ = nullptr; from_ = to_; return false; }
    return true;
}

// ---------------------------------------------------------------- Text
const TextLayout &Text::at(float scale, float max_w) const {
    if (!lay_.same(str, size, weight, scale, max_w)) lay_.set(str, size, weight, scale, max_w);
    return lay_;
}

// ---------------------------------------------------------------- Widget
Widget::~Widget() {
    Window *w = window();
    for (auto *k : kids_) { k->parent_ = nullptr; k->win_ = w; delete k; }
    kids_.clear();
    if (w) w->widget_gone(this);
}

Widget *Widget::adopt(Widget *c) {
    if (!c) return c;
    c->parent_ = this;
    kids_.push_back(c);
    relayout();
    return c;
}

void Widget::remove(Widget *c) {
    auto it = std::find(kids_.begin(), kids_.end(), c);
    if (it == kids_.end()) return;
    kids_.erase(it);
    c->win_ = window();
    c->parent_ = nullptr;
    update();
    delete c;
    relayout();
}

void Widget::clear() {
    if (kids_.empty()) return;
    Window *w = window();
    auto old = std::move(kids_);
    kids_.clear();
    for (auto *k : old) { k->parent_ = nullptr; k->win_ = w; delete k; }
    relayout();
}

Window *Widget::window() const {
    const Widget *w = this;
    while (w->parent_) w = w->parent_;
    return w->win_;
}

Size Widget::measure(float avail_w) {
    Size s{0, 0};
    for (auto *k : kids_) {
        if (!k->visible) continue;
        Size p = preferred(k, avail_w);
        s.w = std::max(s.w, p.w);
        s.h = std::max(s.h, p.h);
    }
    return s;
}

void Widget::arrange() {
    for (auto *k : kids_) if (k->visible) k->place(rect);
}

void Widget::set_visible(bool on) {
    if (visible == on) return;
    if (!on) update();
    visible = on;
    relayout();
    update();
}

void Widget::set_enabled(bool on) {
    if (enabled == on) return;
    enabled = on;
    update();
}

void Widget::relayout() { if (Window *w = window()) w->request_layout(); }
void Widget::update() { update(rect); }
void Widget::update(const Rect &r) {
    Window *w = window();
    if (!w || r.empty()) return;
    // a clipped ancestor (Scroll) limits what can change on screen
    Rect a = r;
    for (Widget *p = parent_; p; p = p->parent_) if (p->clips()) a = meet(a, p->rect);
    if (!a.empty()) w->invalidate({a.x - 1, a.y - 1, a.w + 2, a.h + 2});
}
float Widget::scale() const { Window *w = window(); return w ? w->scale() * w->content_zoom() : 1.f; }   // content zoom included

void Widget::paint(Canvas &c, const Rect &dirty) { paint_children(c, dirty); }

void Widget::paint_children(Canvas &c, const Rect &dirty) {
    for (auto *k : kids_) {
        if (!k->visible || meet(k->rect, dirty).empty()) continue;
        if (k->clips()) c.push_clip(k->rect);
        k->paint(c, dirty);
        if (k->clips()) c.pop_clip();
    }
}

Widget *Widget::hit(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    if (enabled)
        for (size_t i = kids_.size(); i-- > 0;)
            if (Widget *h = kids_[i]->hit(x, y)) return h;
    return this;
}

bool Widget::hovered() const {
    Window *w = window();
    if (!w) return false;
    for (Widget *h = w->hovered_widget(); h; h = h->parent_) if (h == this) return true;
    return false;
}
bool Widget::pressed() const { Window *w = window(); return w && w->pressed_widget() == this; }
bool Widget::has_focus() const { Window *w = window(); return w && w->focused() == this && w->keyboard_in(); }
float Widget::op() const {
    float o = Window::paint_opacity;
    for (const Widget *w = this; w; w = w->parent_) if (!w->enabled) { o *= .4f; break; }
    return o;
}
bool Widget::focus_visible() const { Window *w = window(); return has_focus() && w->keyboard_focus_visible(); }
void Widget::focus() { if (Window *w = window()) w->set_focus(this); }

std::string Widget::drop_type(const std::vector<std::string> &m) {
    for (const char *t : {"text/uri-list", "text/plain;charset=utf-8", "text/plain"})
        for (auto &x : m) if (x == t) return x;
    return {};
}

void Widget::ensure_visible() {
    for (Widget *p = parent_; p; p = p->parent_)
        if (Scroll *s = p->as_scroll()) { s->reveal(rect); return; }
}

void Widget::theme_changed_tree() {
    on_theme();
    for (auto *k : kids_) k->theme_changed_tree();
    update();
}

// ---------------------------------------------------------------- Box
Size Box::measure(float avail_w) {
    float iw = avail_w > 0 ? avail_w - pad[1] - pad[3] : avail_w;
    float main = 0, cross = 0, st = 0;
    int n = 0;
    for (auto *k : kids_) {
        if (!k->visible) continue;
        n++;
        if (dir == Row && k->stretch > 0 && iw > 0) { st += k->stretch; continue; }   // measured below
        Size p = preferred(k, iw);
        if (dir == Row) { main += p.w; cross = std::max(cross, p.h); }
        else { main += p.h; cross = std::max(cross, p.w); }
    }
    if (n > 1) main += spacing * float(n - 1);
    if (st > 0) {
        // a row's stretch children get the width the others leave (a wrapping label is as tall as it will be)
        float left = std::max(0.f, iw - main);
        for (auto *k : kids_) {
            if (!k->visible || k->stretch <= 0) continue;
            Size p = preferred(k, left * k->stretch / st);
            main += p.w;
            cross = std::max(cross, p.h);
        }
    }
    if (dir == Row) return {main + pad[1] + pad[3], cross + pad[0] + pad[2]};
    return {cross + pad[1] + pad[3], main + pad[0] + pad[2]};
}

void Box::arrange() {
    Rect in{rect.x + pad[3], rect.y + pad[0], rect.w - pad[1] - pad[3], rect.h - pad[0] - pad[2]};
    std::vector<Widget *> v;
    for (auto *k : kids_) if (k->visible) v.push_back(k);
    if (v.empty()) return;
    std::vector<float> sz(v.size()), cr(v.size());
    float total = spacing * float(v.size() - 1), st = 0;
    for (size_t i = 0; i < v.size(); i++) {
        Size p = preferred(v[i], dir == Row ? in.w : in.w);
        if (dir == Column && v[i]->halign == Align::Fill) p = preferred(v[i], in.w);
        sz[i] = dir == Row ? p.w : p.h;
        cr[i] = dir == Row ? p.h : p.w;
        total += sz[i];
        st += v[i]->stretch;
    }
    float avail = dir == Row ? in.w : in.h;
    float extra = avail - total;
    if (extra > 0 && st > 0) {
        for (size_t i = 0; i < v.size(); i++) if (v[i]->stretch > 0) sz[i] += extra * v[i]->stretch / st;
    } else if (extra < 0) {
        // too little room: the stretchable children give way first, then everything that is not fixed
        float give = -extra, sh = 0;
        for (size_t i = 0; i < v.size(); i++) if (v[i]->stretch > 0) sh += sz[i] - (dir == Row ? v[i]->min_w : v[i]->min_h);
        if (sh <= 0) for (size_t i = 0; i < v.size(); i++) if ((dir == Row ? v[i]->fixed_w : v[i]->fixed_h) < 0) sh += sz[i];
        bool any_st = false;
        for (auto *k : v) if (k->stretch > 0) any_st = true;
        if (sh > 0)
            for (size_t i = 0; i < v.size(); i++) {
                bool can = any_st ? v[i]->stretch > 0 : (dir == Row ? v[i]->fixed_w : v[i]->fixed_h) < 0;
                if (!can) continue;
                float lo = dir == Row ? v[i]->min_w : v[i]->min_h;
                sz[i] = std::max(lo, sz[i] - give * (sz[i] - (any_st ? lo : 0)) / sh);
            }
    }
    if (dir == Row)   // heights at the final widths (wrapping text)
        for (size_t i = 0; i < v.size(); i++) if (v[i]->stretch > 0) cr[i] = preferred(v[i], sz[i]).h;
    float pos = dir == Row ? in.x : in.y;
    for (size_t i = 0; i < v.size(); i++) {
        Widget *k = v[i];
        Align a = dir == Row ? k->valign : k->halign;
        float cs = dir == Row ? in.h : in.w;
        float c0 = dir == Row ? in.y : in.x;
        float csz = a == Align::Fill ? cs : std::min(cs, cr[i]);
        if (dir == Column && a != Align::Fill) csz = std::min(cs, preferred(k, cs).w);
        float off = a == Align::Center ? (cs - csz) / 2 : a == Align::End ? cs - csz : 0;
        Rect r = dir == Row ? Rect{pos, c0 + off, sz[i], csz} : Rect{c0 + off, pos, csz, sz[i]};
        r.x = std::round(r.x); r.y = std::round(r.y);
        k->place(r);
        pos += sz[i] + spacing;
    }
}

void Box::paint(Canvas &c, const Rect &dirty) {
    if (bg.a) c.round(rect, radius, bg);
    paint_children(c, dirty);
}

Size Stack::measure(float avail_w) { return Widget::measure(avail_w); }

// ---------------------------------------------------------------- Scroll
Size Scroll::measure(float avail_w) {
    Widget *k = content();
    return k ? preferred(k, avail_w) : Size{0, 0};
}

void Scroll::arrange() {
    Widget *k = content();
    ch_ = k ? preferred(k, rect.w).h : 0;
    off_ = std::clamp(off_, 0.f, max_off());
    if (k) k->place({rect.x, std::round(rect.y - off_), rect.w, std::max(ch_, rect.h)});
}

void Scroll::set_off(float y) {
    y = std::clamp(y, 0.f, max_off());
    if (y == off_) return;
    off_ = y;
    if (Widget *k = content()) k->place({rect.x, std::round(rect.y - off_), rect.w, std::max(ch_, rect.h)});
    if (Window *w = window()) w->tooltip_hide();
    update();
}

void Scroll::scroll_to(float y, bool smooth) {
    y = std::clamp(y, 0.f, max_off());
    if (!smooth || theme::get().motion <= 0) { smooth_.set(y); set_off(y); return; }
    smooth_.set(off_);
    smooth_.go(this, y, theme::T::listMs);
}

void Scroll::reveal(const Rect &r) {
    float top = r.y + off_ - rect.y, bottom = top + r.h;
    if (top < off_) scroll_to(top - 8);
    else if (bottom > off_ + rect.h) scroll_to(bottom - rect.h + 8);
}

Rect Scroll::bar_rect() const {
    if (ch_ <= rect.h + .5f) return {};
    float th = 3 + 3 * bar_.v();
    float track = rect.h - 4;
    float h = std::max(24.f, track * rect.h / ch_);
    float y = rect.y + 2 + (track - h) * (max_off() > 0 ? off_ / max_off() : 0);
    return {rect.x + rect.w - 2 - th, y, th, h};
}

void Scroll::paint(Canvas &c, const Rect &dirty) {
    if (smooth_.running() || smooth_.v() != off_) {
        float y = std::clamp(smooth_.v(), 0.f, max_off());
        if (smooth_.running() && y != off_) {
            off_ = y;
            if (Widget *k = content()) k->place({rect.x, std::round(rect.y - off_), rect.w, std::max(ch_, rect.h)});
            c.push_clip(rect);
            paint_children(c, rect);
            c.pop_clip();
            goto bar;
        }
    }
    paint_children(c, dirty);
bar:
    Rect b = bar_rect();
    if (!b.empty()) {
        const auto &t = theme::get();
        bool hot = grab_ >= 0;
        float a = hot ? .45f : bar_hot_ ? .32f : .20f;
        Color col = t.dark ? Color::white(a) : Color::black(a);
        float op = (hovered() || hot) ? 1.f : .55f;
        c.round(b, b.w / 2, col.with_alpha(op));
    }
}

Widget *Scroll::hit(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    Rect b = bar_rect();
    if (!b.empty() && x >= rect.x + rect.w - 10) return this;
    return Widget::hit(x, y);
}

bool Scroll::on_scroll(float, float dy) {
    if (max_off() <= 0 || dy == 0) return false;
    float target = std::clamp((smooth_.running() ? smooth_.target() : off_) + dy * 3, 0.f, max_off());
    if (target == off_ && !smooth_.running()) return false;
    smooth_.set(target);
    set_off(target);
    return true;
}

bool Scroll::on_press(float x, float y, int b) {
    Rect r = bar_rect();
    if (b != BTN_LEFT || r.empty() || x < rect.x + rect.w - 10) return false;
    if (y >= r.y && y < r.y + r.h) grab_ = y - r.y;
    else { grab_ = r.h / 2; on_drag(x, y); }
    update();
    return true;
}

void Scroll::on_drag(float, float y) {
    if (grab_ < 0) return;
    Rect r = bar_rect();
    float track = rect.h - 4 - r.h;
    if (track <= 0) return;
    set_off((y - grab_ - rect.y - 2) / track * max_off());
}

void Scroll::on_release(float, float, int) { grab_ = -1; update(); }

void Scroll::on_move(float x, float) {
    bool hot = x >= rect.x + rect.w - 10 && !bar_rect().empty();
    if (hot != bar_hot_) { bar_hot_ = hot; bar_.go(this, hot ? 1 : 0, theme::T::fastMs); }
}

bool Scroll::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    float y = off_;
    switch (e.sym) {
    case XKB_KEY_Page_Up: y -= rect.h * .9f; break;
    case XKB_KEY_Page_Down: y += rect.h * .9f; break;
    case XKB_KEY_Home: y = 0; break;
    case XKB_KEY_End: y = max_off(); break;
    case XKB_KEY_Up: y -= 40; break;
    case XKB_KEY_Down: y += 40; break;
    default: return false;
    }
    scroll_to(y);
    return true;
}

// ---------------------------------------------------------------- ListView
Size ListView::measure(float avail_w) {
    int n = count ? count() : 0;
    int pr = per_row();
    int rows = (n + pr - 1) / std::max(1, pr);
    (void)avail_w;
    return {200, pad_top + pad_bottom + float(rows) * (row_h + gap) - (rows ? gap : 0)};
}

void ListView::arrange() {
    sel_resize();
    int n = count ? count() : 0;
    int pr = std::max(1, per_row());
    int rows = (n + pr - 1) / pr;
    ch_ = pad_top + pad_bottom + float(rows) * (row_h + gap) - (rows ? gap : 0);
    off_ = std::clamp(off_, 0.f, max_off());
}

void ListView::sel_resize() {
    int n = count ? count() : 0;
    if (int(sel_.size()) != n) sel_.resize(size_t(std::max(0, n)), 0);
    if (cur_ >= n) cur_ = n - 1;
    if (anchor_ >= n) anchor_ = n - 1;
    if (hover_ >= n) hover_ = -1;
}

void ListView::reset() { sel_resize(); relayout(); update(); }

Rect ListView::cell(int i) const {
    return {rect.x, rect.y + pad_top + float(i) * (row_h + gap) - off_, rect.w, row_h};
}

Rect ListView::row_rect(int i) const { return cell(i); }

int ListView::index_at(float x, float y) const {
    int n = count ? count() : 0;
    if (!rect.contains(x, y)) return -1;
    int pr = std::max(1, per_row());
    float ry = y - rect.y - pad_top + off_;
    if (ry < 0) return -1;
    int r = int(ry / (row_h + gap));
    if (ry - float(r) * (row_h + gap) >= row_h) return -1;
    int i0 = r * pr;
    for (int i = i0; i < std::min(n, i0 + pr); i++) if (cell(i).contains(x, y)) return i;
    return -1;
}

void ListView::paint(Canvas &c, const Rect &dirty) {
    if (smooth_.running()) {
        float y = std::clamp(smooth_.v(), 0.f, max_off());
        off_ = y;
    }
    int n = count ? count() : 0;
    sel_resize();
    if (paint_row && n > 0) {
        int pr = std::max(1, per_row());
        float top = std::max(dirty.y, rect.y) - rect.y - pad_top + off_;
        float bot = std::min(dirty.y + dirty.h, rect.y + rect.h) - rect.y - pad_top + off_;
        int r0 = std::max(0, int(std::floor(top / (row_h + gap))));
        int r1 = int(std::floor(bot / (row_h + gap)));
        bool foc = has_focus();
        for (int r = r0; r <= r1; r++)
            for (int i = r * pr; i < std::min(n, (r + 1) * pr); i++) {
                Rect cr = cell(i);
                if (meet(cr, dirty).empty()) continue;
                RowState st{i == hover_, sel_[size_t(i)] != 0, i == cur_, foc && i == cur_ && focus_visible()};
                paint_row(c, i, cr, st);
            }
    }
    Rect b = bar_rect();
    if (!b.empty()) {
        const auto &t = theme::get();
        float a = grab_ >= 0 ? .45f : bar_hot_ ? .32f : .20f;
        Color col = t.dark ? Color::white(a) : Color::black(a);
        c.round(b, b.w / 2, col.with_alpha((hovered() || grab_ >= 0) ? 1.f : .55f));
    }
}

bool ListView::selected(int i) const { return i >= 0 && i < int(sel_.size()) && sel_[size_t(i)]; }
std::vector<int> ListView::selection() const {
    std::vector<int> v;
    for (size_t i = 0; i < sel_.size(); i++) if (sel_[i]) v.push_back(int(i));
    return v;
}
void ListView::select_all() {
    sel_resize();
    std::fill(sel_.begin(), sel_.end(), multi ? 1 : 0);
    if (!multi && cur_ >= 0) sel_[size_t(cur_)] = 1;
    if (selection_changed) selection_changed();
    update();
}
void ListView::clear_selection() {
    sel_resize();
    std::fill(sel_.begin(), sel_.end(), 0);
    if (selection_changed) selection_changed();
    update();
}

void ListView::set_current(int i, bool select) {
    sel_resize();
    int n = int(sel_.size());
    if (n == 0) { cur_ = -1; return; }
    i = std::clamp(i, 0, n - 1);
    cur_ = i;
    if (select) {
        std::fill(sel_.begin(), sel_.end(), 0);
        sel_[size_t(i)] = 1;
        anchor_ = i;
        if (selection_changed) selection_changed();
    }
    reveal_row(i);
    update();
}

void ListView::reveal_row(int i) {
    if (i < 0) return;
    Rect r = cell(i);
    if (r.y < rect.y) scroll_to(off_ - (rect.y - r.y) - (i / std::max(1, per_row()) == 0 ? pad_top : 0), false);
    else if (r.y + r.h > rect.y + rect.h) scroll_to(off_ + (r.y + r.h - rect.y - rect.h), false);
}

void ListView::click_select(int i, bool ctrl, bool shift) {
    sel_resize();
    if (i < 0) return;
    if (!multi || (!ctrl && !shift)) {
        std::fill(sel_.begin(), sel_.end(), 0);
        sel_[size_t(i)] = 1;
        anchor_ = i;
    } else if (ctrl && !shift) {
        sel_[size_t(i)] ^= 1;
        anchor_ = i;
    } else {
        if (!ctrl) std::fill(sel_.begin(), sel_.end(), 0);
        int a = anchor_ < 0 ? i : anchor_;
        for (int k = std::min(a, i); k <= std::max(a, i); k++) sel_[size_t(k)] = 1;
    }
    cur_ = i;
    if (selection_changed) selection_changed();
    update();
}

bool ListView::on_press(float x, float y, int b) {
    if (Scroll::on_press(x, y, b)) { bar_drag_ = true; return true; }
    bar_drag_ = false;
    focus();
    int i = index_at(x, y);
    press_row_ = i;
    press_x_ = x; press_y_ = y;
    drag_sent_ = false;
    if (b == BTN_LEFT) {
        if (i < 0) { if (!ctrl_down()) clear_selection(); return true; }
        // a press on a row of a multi selection keeps it (it may be dragged); the release selects just the row
        if (!(multi && selected(i) && !ctrl_down() && !shift_down())) click_select(i, ctrl_down(), shift_down());
        else { cur_ = i; update(); }
    } else if (b == BTN_RIGHT) {
        if (i >= 0 && !selected(i)) click_select(i, false, false);
        if (context) context(i, x, y);
    }
    return true;
}

void ListView::on_release(float x, float y, int b) {
    if (bar_drag_) { Scroll::on_release(x, y, b); bar_drag_ = false; return; }
    if (b == BTN_LEFT && !drag_sent_ && press_row_ >= 0 && multi && !ctrl_down() && !shift_down() &&
        index_at(x, y) == press_row_ && selection().size() > 1)
        click_select(press_row_, false, false);
    press_row_ = -1;
}

void ListView::on_drag(float x, float y) {
    if (bar_drag_) { Scroll::on_drag(x, y); return; }
    if (press_row_ < 0 || drag_sent_ || !drag_start) return;
    if (std::fabs(x - press_x_) + std::fabs(y - press_y_) < 8) return;
    drag_sent_ = drag_start(press_row_);
}

void ListView::on_move(float x, float y) {
    Scroll::on_move(x, y);
    int i = index_at(x, y);
    if (i != hover_) {
        if (hover_ >= 0) update(cell(hover_));
        hover_ = i;
        if (i >= 0) update(cell(i));
    }
}

void ListView::on_hover(bool on) {
    if (!on && hover_ >= 0) { update(cell(hover_)); hover_ = -1; }
    update(bar_rect());
}

void ListView::on_double_click(float x, float y) {
    int i = index_at(x, y);
    if (i >= 0 && activated) activated(i);
}

bool ListView::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    int n = count ? count() : 0;
    if (n == 0) return Scroll::on_key(e);
    int pr = std::max(1, per_row());
    int page = std::max(1, int(rect.h / (row_h + gap))) * pr;
    int i = cur_ < 0 ? 0 : cur_;
    switch (e.sym) {
    case XKB_KEY_Up: i -= pr; break;
    case XKB_KEY_Down: i += pr; if (cur_ < 0) i = 0; break;
    case XKB_KEY_Left: if (pr == 1) return false; i -= 1; break;
    case XKB_KEY_Right: if (pr == 1) return false; i += 1; break;
    case XKB_KEY_Page_Up: i -= page; break;
    case XKB_KEY_Page_Down: i += page; break;
    case XKB_KEY_Home: i = 0; break;
    case XKB_KEY_End: i = n - 1; break;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter:
        if (cur_ >= 0 && activated) { activated(cur_); return true; }
        return false;
    case XKB_KEY_space:
        if (e.ctrl && multi && cur_ >= 0) { click_select(cur_, true, false); return true; }
        return false;
    case XKB_KEY_a: case XKB_KEY_A:
        if (e.ctrl && multi) { select_all(); return true; }
        return false;
    case XKB_KEY_Escape:
        if (!selection().empty()) { clear_selection(); return true; }
        return false;
    default: return false;
    }
    i = std::clamp(i, 0, n - 1);
    if (e.shift && multi) {
        if (anchor_ < 0) anchor_ = cur_ < 0 ? i : cur_;
        click_select(i, false, true);
    } else if (e.ctrl && multi) { cur_ = i; update(); }
    else click_select(i, false, false);
    reveal_row(i);
    return true;
}

int GridView::per_row() const { return std::max(1, int((rect.w + cell_gap) / (cell_w + cell_gap))); }

Rect GridView::cell(int i) const {
    int pr = per_row();
    int r = i / pr, col = i % pr;
    float x = rect.x + float(col) * (cell_w + cell_gap);
    return {x, rect.y + pad_top + float(r) * (row_h + gap) - off_, cell_w, row_h};
}

} // namespace ds::ui
