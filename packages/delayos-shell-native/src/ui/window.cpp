// 하는 일: libdelayui 앱 창. 위젯 나무 배치/그리기, 마우스·키보드·휠·끌어 놓기를 알맞은 위젯에 보내기,
//          초점(Tab), 풍선 도움말(600 ms), 토스트, 창 안 메뉴/대화상자 층, 입력기(text-input-v3) 연결.
// 부르는 곳: ui/window.h 를 쓰는 앱, ui/app.cpp (마지막 창이 닫히면 끝).
#include "ui/window.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/edit.h"
#include "ui/theme.h"
#include "wl/wl.h"
#include "cursor-shape-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unordered_map>
namespace ds::ui { class Window; void zoom_keys_forget(const Window *w); }
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::ui {

float Window::paint_opacity = 1.f;

// ---------------------------------------------------------------- input method (one text-input per app)
namespace {
zwp_text_input_v3 *g_ti = nullptr;
wl_surface *g_ti_on = nullptr;
bool g_ti_enabled = false;
uint32_t g_ti_commits = 0;
std::string p_pre, p_commit;
int p_pre_cur = -1;
uint32_t p_del_b = 0, p_del_a = 0;
bool p_has_pre = false;

Window *win_of(wl_surface *s) { return s ? static_cast<Window *>(static_cast<Surface *>(wl_surface_get_user_data(s))) : nullptr; }
Editable *editor_of(Window *w) {
    if (!w || !w->focused()) return nullptr;
    Editable *e = w->focused()->as_editable();
    return e && !e->read_only && e->enabled ? e : nullptr;
}
void ti_send(Editable *e) {
    const std::string &t = e->surrounding();
    size_t cur = e->surrounding_cursor();
    // the protocol allows 4000 bytes: a window around the caret
    size_t a = cur > 1500 ? cur - 1500 : 0;
    while (a > 0 && (uint8_t(t[a]) & 0xC0) == 0x80) a--;
    size_t b = std::min(t.size(), a + 3000);
    while (b < t.size() && (uint8_t(t[b]) & 0xC0) == 0x80) b--;
    std::string sur = t.substr(a, b - a);
    int32_t c = int32_t(std::min(cur - a, sur.size()));
    zwp_text_input_v3_set_surrounding_text(g_ti, sur.c_str(), c, c);
    uint32_t hint = e->purpose == ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD
        ? ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT | ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA : ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE;
    zwp_text_input_v3_set_content_type(g_ti, hint, uint32_t(e->purpose));
    Rect r = e->caret();
    float zm = 1.f;
    for (Window *ww : Window::all()) if (ww->wl() == g_ti_on) zm = ww->content_zoom();
    r = {r.x * zm, r.y * zm, r.w * zm, r.h * zm};
    zwp_text_input_v3_set_cursor_rectangle(g_ti, int32_t(r.x), int32_t(r.y), int32_t(std::max(1.f, r.w)), int32_t(std::max(1.f, r.h)));
}
void ti_disable() {
    if (!g_ti_enabled) return;
    zwp_text_input_v3_disable(g_ti);
    zwp_text_input_v3_commit(g_ti);
    g_ti_commits++;
    g_ti_enabled = false;
}
void ti_sync(Window *w) {
    if (!g_ti || !g_ti_on || !w || w->wl() != g_ti_on) return;
    Editable *e = editor_of(w);
    if (!e) { ti_disable(); return; }
    if (!g_ti_enabled) zwp_text_input_v3_enable(g_ti);
    g_ti_enabled = true;
    ti_send(e);
    zwp_text_input_v3_commit(g_ti);
    g_ti_commits++;
}
void t_enter(void *, zwp_text_input_v3 *, wl_surface *s) { g_ti_on = s; ti_sync(win_of(s)); }
void t_leave(void *, zwp_text_input_v3 *, wl_surface *s) {
    if (g_ti_on == s) g_ti_on = nullptr;
    ti_disable();
    if (Editable *e = editor_of(win_of(s))) e->ime_preedit({}, -1);
}
void t_preedit(void *, zwp_text_input_v3 *, const char *t, int32_t begin, int32_t) {
    p_has_pre = t && *t;
    p_pre = t ? t : "";
    p_pre_cur = begin;
}
void t_commit(void *, zwp_text_input_v3 *, const char *t) { p_commit = t ? t : ""; }
void t_delete(void *, zwp_text_input_v3 *, uint32_t b, uint32_t a) { p_del_b = b; p_del_a = a; }
void t_done(void *, zwp_text_input_v3 *, uint32_t serial) {
    Window *w = win_of(g_ti_on);
    Editable *e = g_ti_enabled ? editor_of(w) : nullptr;
    bool had = !p_commit.empty() || p_has_pre || p_del_b || p_del_a;
    if (e && had) {
        perf_mark_input();
        g_input_urgent = true;
        if (p_del_b || p_del_a) e->ime_delete(p_del_b, p_del_a);
        if (!p_commit.empty()) { e->ime_preedit({}, -1); e->ime_commit(p_commit); }
        e->ime_preedit(p_has_pre ? p_pre : std::string(), p_pre_cur);
        g_input_urgent = false;
    } else if (e && !p_has_pre) e->ime_preedit({}, -1);
    p_pre.clear(); p_commit.clear(); p_has_pre = false; p_pre_cur = -1; p_del_b = p_del_a = 0;
    if (had && e && serial == g_ti_commits) { ti_send(e); zwp_text_input_v3_commit(g_ti); g_ti_commits++; }
}
zwp_text_input_v3_listener ti_listener() {
    zwp_text_input_v3_listener l{};
    l.enter = t_enter; l.leave = t_leave; l.preedit_string = t_preedit; l.commit_string = t_commit;
    l.delete_surrounding_text = t_delete; l.done = t_done;
    return l;
}
const zwp_text_input_v3_listener g_ti_l = ti_listener();
void ti_ensure() {
    if (g_ti) return;
    Wl &w = Wl::get();
    if (!w.text_input_mgr || !w.seat) return;
    g_ti = zwp_text_input_manager_v3_get_text_input(w.text_input_mgr, w.seat);
    zwp_text_input_v3_add_listener(g_ti, &g_ti_l, nullptr);
}

std::vector<Window *> &g_windows = *new std::vector<Window *>;   // never destroyed (exit order)

bool in_tree(const Widget *w, const Widget *root) {
    for (; w; w = w->parent()) if (w == root) return true;
    return false;
}
bool tree_enabled(const Widget *w) {
    for (; w; w = w->parent()) if (!w->enabled || !w->visible) return false;
    return true;
}

// Snapshot both paths before calling on_hover. Most widget trees fit on the stack.
struct HoverPath {
    static constexpr size_t capacity = 16;
    Widget *local[capacity];
    std::vector<Widget *> overflow;
    size_t size = 0;

    explicit HoverPath(Widget *w) {
        for (; w; w = w->parent()) {
            if (size < capacity) local[size] = w;
            else overflow.push_back(w);
            ++size;
        }
    }
    Widget *operator[](size_t i) const {
        return i < capacity ? local[i] : overflow[i - capacity];
    }
};
} // namespace

const std::vector<Window *> &Window::all() { return g_windows; }

// ---------------------------------------------------------------- Window
// the room a window may take: the largest output, less the panels (logical px). false while no output is known.
static bool screen_room(int &w, int &h) {
    w = h = 0;
    for (auto *o : Wl::get().outputs) {
        int ow = o->lw > 0 ? o->lw : o->width / std::max(1, o->scale), oh = o->lh > 0 ? o->lh : o->height / std::max(1, o->scale);
        if (ow * oh > w * h) { w = ow; h = oh; }
    }
    if (w <= 0 || h <= 0) return false;
    // the dock or taskbar reserves 43-64 px at the bottom (final ISO test 3); 40 px more leave room around a new
    // window, so KWin can centre it (a window taller than the free area was put at the very top, test 15)
    w -= 40; h -= 64 + 40;
    return w > 200 && h > 150;
}

static LayerSpec window_spec(const std::string &title, const std::string &app_id, int w, int h) {
    LayerSpec s;
    s.toplevel = true;
    s.title = title;
    s.app_id = app_id;
    s.width = w;
    s.height = h;
    s.keyboard = LayerSpec::KbOnDemand;
    return s;
}

static LayerSpec overlay_spec(const std::string &ns, bool keyboard) {
    LayerSpec s;
    s.layer = LayerSpec::Overlay;
    s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
    s.exclusive = -1;                 // the whole screen, over panels
    s.keyboard = keyboard ? LayerSpec::KbExclusive : LayerSpec::KbNone;
    s.title = ns;
    s.ns = "delayos-app-overlay";
    return s;
}

Window::Window(const std::string &ns, OverlayKind, bool keyboard) : Surface(overlay_spec(ns, keyboard)) {
    overlay_ = true;
    bg = Color{0, 0, 0, 0};
    g_windows.push_back(this);
    theme_conn_ = theme::changed.connect([this] {
        if (root_) root_->theme_changed_tree();
        for (auto *o : overlays_) o->theme_changed_tree();
        tip_lay_ = TextLayout();
        toast_.lay = TextLayout();
        invalidate();
    });
}

Window::Window(const std::string &title, const std::string &app_id, int w, int h) : Surface(window_spec(title, app_id, w, h)) {
    g_windows.push_back(this);
    int aw, ah;
    if (screen_room(aw, ah) && (w > aw || h > ah)) set_size(std::min(w, aw), std::min(h, ah));   // a small screen
    theme_conn_ = theme::changed.connect([this] {
        if (root_) root_->theme_changed_tree();
        for (auto *o : overlays_) o->theme_changed_tree();
        tip_lay_ = TextLayout();
        toast_.lay = TextLayout();
        invalidate();
    });
}

Window::~Window() {
    zoom_keys_forget(this);
    save_size();
    theme::changed.disconnect(theme_conn_);
    if (tip_timer_ >= 0) Loop::get().cancel(tip_timer_);
    if (toast_.timer >= 0) Loop::get().cancel(toast_.timer);
    if (g_ti_on == wl()) { ti_disable(); g_ti_on = nullptr; }
    auto ov = std::move(overlays_);
    overlays_.clear();
    for (auto *o : ov) delete o;
    delete root_;
    root_ = nullptr;
    g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), this), g_windows.end());
}

void Window::set_root(Widget *w) {
    if (root_) { Widget *old = root_; root_ = nullptr; delete old; }
    root_ = w;
    if (w) { w->parent_ = nullptr; w->win_ = this; }
    request_layout();
}

void Window::close() {
    save_size();
    hide();
    tooltip_hide();
    Loop::get().defer([] { app::window_closed(); });
}

void Window::close_requested() {
    if (on_close && !on_close()) return;
    close();
}

void Window::state_changed() {
    if (root_) root_->update();
    if (!mem_id_.empty()) mem_max_ = maximized();
    if (activated() != was_active_) { was_active_ = activated(); if (on_active_changed) on_active_changed(was_active_); }
}

void Window::activate(const std::string &token) {
    Wl &w = Wl::get();
    if (!w.activation || !wl()) return;
    if (!token.empty()) { xdg_activation_v1_activate(w.activation, token.c_str(), wl()); wl_display_flush(w.display); return; }
    // our own token (from the last input of this app): KWin raises the window when the app had the focus lately
    w.activation_token([this](const std::string &t) {
        bool alive = std::find(g_windows.begin(), g_windows.end(), this) != g_windows.end();
        if (alive && !t.empty() && wl()) { xdg_activation_v1_activate(Wl::get().activation, t.c_str(), wl()); wl_display_flush(Wl::get().display); }
    });
}

void Window::map_changed() {
    if (!visible()) return;
    // started by a launcher (Start, the dock, another app): its token gives this window the focus
    if (const char *t = getenv("XDG_ACTIVATION_TOKEN"); t && *t && !overlay_) {
        std::string tok = t;
        unsetenv("XDG_ACTIVATION_TOKEN");
        activate(tok);
    }
    if (overlay_) apply_input(false);   // the first frame (drawn next, inside this configure) commits it
}

void Window::set_input_passthrough(bool on) {
    passthrough_ = on;
    apply_input(true);
}

void Window::apply_input(bool commit) {
    if (!wl()) return;
    bool on = passthrough_;
    Wl &w = Wl::get();
    if (on) {
        wl_region *r = wl_compositor_create_region(w.compositor);   // empty: every click goes to the window below
        wl_surface_set_input_region(wl(), r);
        wl_region_destroy(r);
    } else {
        wl_surface_set_input_region(wl(), nullptr);                // the whole surface
    }
    if (!commit) return;
    wl_surface_commit(wl());
    wl_display_flush(w.display);
}

void Window::set_focus(Widget *w, bool by_keyboard) {
    if (w && !w->focusable()) w = nullptr;
    kb_focus_ = by_keyboard;
    if (w == focus_) { if (w) w->update(); return; }
    Widget *old = focus_;
    focus_ = w;
    if (old) { old->on_focus(false); old->update(); }
    if (w) { w->on_focus(true); w->update(); if (by_keyboard) w->ensure_visible(); }
    ti_ensure();
    ti_sync(this);
}

void Window::collect_focusable(Widget *w, std::vector<Widget *> &out) {
    if (!w->visible || !w->enabled) return;
    if (w->focusable()) out.push_back(w);
    for (auto *k : w->children()) collect_focusable(k, out);
}

void Window::focus_next(bool forward) {
    std::vector<Widget *> v;
    // a modal overlay keeps Tab inside itself
    Widget *scope = root_;
    for (size_t i = overlays_.size(); i-- > 0;) if (!overlays_[i]->closing) { scope = overlays_[i]; break; }
    if (!scope) return;
    collect_focusable(scope, v);
    if (v.empty()) return;
    auto it = std::find(v.begin(), v.end(), focus_);
    size_t i;
    if (it == v.end()) i = forward ? 0 : v.size() - 1;
    else {
        i = size_t(it - v.begin());
        i = forward ? (i + 1) % v.size() : (i + v.size() - 1) % v.size();
    }
    set_focus(v[i], true);
}

void Window::ime_update() { ti_sync(this); }

void Window::push_overlay(Overlay *o) {
    tooltip_hide();
    o->parent_ = nullptr;
    o->win_ = this;
    overlays_.push_back(o);
    o->layout_in({0, 0, cw_(), ch_()});
    o->show_anim.set(0);
    o->show_anim.go(o, 1, theme::T::popMs);
    if (press_) { press_ = nullptr; }
    hover_at(mx_, my_);
    invalidate();
}

void Window::pop_overlay(Overlay *o) {
    auto it = std::find(overlays_.begin(), overlays_.end(), o);
    if (it == overlays_.end()) return;
    overlays_.erase(it);
    invalidate(o->rect);
    if (o->modal) invalidate();
    // focus inside the overlay goes back to the content
    if (focus_ && in_tree(focus_, o)) { focus_ = nullptr; }
    if (hover_ && in_tree(hover_, o)) hover_ = nullptr;
    if (press_ && in_tree(press_, o)) press_ = nullptr;
    auto cb = std::move(o->closed);
    delete o;
    if (cb) cb();
    hover_at(mx_, my_);
}

void Window::add_anim(Anim *a) {
    if (std::find(anims_.begin(), anims_.end(), a) == anims_.end()) anims_.push_back(a);
}
void Window::remove_anim(Anim *a) { anims_.erase(std::remove(anims_.begin(), anims_.end(), a), anims_.end()); }

void Window::widget_gone(Widget *w) {
    if (focus_ == w) { focus_ = nullptr; ti_sync(this); }
    if (hover_ == w) hover_ = w->parent_;
    if (press_ == w) press_ = nullptr;
    if (drop_w_ == w) drop_w_ = nullptr;
    if (tip_w_ == w) tooltip_hide();
    for (auto *a : anims_) if (a->owner == w) a->owner = nullptr;
}

void Window::layout_now() {
    layout_dirty_ = false;
    Rect all{0, 0, cw_(), ch_()};
    if (root_) root_->place(all);
    for (auto *o : overlays_) o->layout_in(all);
}

void Window::resized() {
    layout_dirty_ = true;
    // a snapped window keeps the size it had before it was snapped (it reopened as wide as the half it was snapped
    // to, partly off screen; global retest M4)
    if (!mem_id_.empty() && !maximized() && !fullscreen() && !surface_tiled(this) && width() > 0 && height() > 0) { mem_w_ = width(); mem_h_ = height(); }
}

bool Window::animating() {
    uint64_t now = Loop::now_us();
    auto copy = anims_;
    for (auto *a : copy)
        if (std::find(anims_.begin(), anims_.end(), a) != anims_.end() && !a->tick(now)) remove_anim(a);
    return false;   // partial repaints only: every running Anim invalidated its owner
}

void Window::paint(Canvas &c, const Rect &dirty) {
    if (layout_dirty_) { layout_now(); invalidate(); }
    float z = content_zoom();
    if (z == 1.f) { paint_content(c, dirty); return; }
    // zoomed: the same pixels, drawn at scale * z; the dirty rectangle in content units
    Canvas zc(c.image(), c.scale() * z);
    zc.clip(c.clip_region());
    paint_content(zc, {std::floor(dirty.x / z) - 1, std::floor(dirty.y / z) - 1, std::ceil(dirty.w / z) + 3, std::ceil(dirty.h / z) + 3});
}

void Window::paint_content(Canvas &c, const Rect &dirty) {
    const auto &t = theme::get();
    c.fill_src(dirty, overlay_ ? bg : t.windowBg());
    paint_opacity = 1.f;
    if (root_ && root_->visible) root_->paint(c, dirty);
    for (auto *o : overlays_) {
        float a = std::clamp(o->show_anim.v(), 0.f, 1.f);
        if (o->modal) c.fill(dirty, t.scrim().with_alpha(a));
        paint_opacity = a;
        if (o->visible) o->paint(c, dirty);
        paint_opacity = 1.f;
    }
    if (!tip_text_.empty()) {
        Rect r = tip_rect_;
        c.round(r, theme::T::rSm, t.popupBg());
        c.border(r, theme::T::rSm, 1, t.popupRim());
        const TextLayout &l = tip_lay_;
        c.text(l, r.x + 9, r.y + 6 + l.ascent(), t.text1());
    }
    paint_toast(c);
}

void Window::paint_toast(Canvas &c) {
    if (toast_.text.empty()) return;
    float a = toast_.a.v();
    if (a <= 0) { if (!toast_.a.running()) toast_.text.clear(); return; }
    const auto &t = theme::get();
    float s = scale();
    if (!toast_.lay.same(toast_.text, theme::T::fsBody, Weight::Normal, s)) toast_.lay.set(toast_.text, theme::T::fsBody, Weight::Normal, s);
    float iw = toast_.glyph.empty() ? 0 : 16 + 8;
    float w = toast_.lay.width() + iw + 32, h = 39;
    Rect A = toast_area.w > 0 ? toast_area : Rect{0, 0, cw_(), ch_()};
    float y = A.y + A.h - 24 - h + (1 - a) * 30;
    Rect r{std::round(A.x + (A.w - w) / 2), std::round(y), std::ceil(w), h};
    c.round({r.x, r.y + 4, r.w, r.h + 2}, h / 2, Color::black(.25f * a));
    c.round(r, h / 2, t.popupBg().with_alpha(a));
    c.border(r, h / 2, 1, t.popupRim().with_alpha(a));
    float x = r.x + 16;
    if (!toast_.glyph.empty()) {
        draw_glyph(c, toast_.glyph, x + 8, r.y + h / 2, 16, t.success().with_alpha(a));
        x += iw;
    }
    c.text(toast_.lay, x, r.y + (h - toast_.lay.height()) / 2 + toast_.lay.ascent(), t.text1().with_alpha(a));
}

void Window::toast(const std::string &text, const std::string &glyph) {
    if (toast_.timer >= 0) Loop::get().cancel(toast_.timer);
    invalidate(toast_band());
    toast_.text = text;
    toast_.glyph = glyph;
    if (!root_) return;
    toast_.a.go(root_, 1, theme::T::popMs + 10);
    invalidate(toast_band());
    toast_.timer = Loop::get().after(2200, [this] {
        toast_.timer = -1;
        toast_.a.go(root_, 0, 160);
        invalidate(toast_band());
    });
}

// ---------------------------------------------------------------- tooltip
void Window::tooltip_hide() {
    if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
    if (!tip_text_.empty()) { invalidate(tip_rect_); tip_text_.clear(); }
    tip_w_ = nullptr;
}

void Window::tooltip_arm(Widget *w) {
    if (w == tip_w_) return;
    tooltip_hide();
    while (w && w->tip.empty()) w = w->parent();
    if (!w) return;
    tip_w_ = w;
    tip_timer_ = Loop::get().after(600, [this] {
        tip_timer_ = -1;
        if (!tip_w_ || press_) return;
        tip_text_ = tip_w_->tip;
        tip_lay_.set(tip_text_, theme::T::fsSmall, Weight::Normal, scale());
        float w = std::ceil(tip_lay_.width() + 18), h = std::ceil(tip_lay_.height() + 12);
        Rect a = tip_w_->rect;
        float x = std::clamp(a.x + (a.w - w) / 2, 4.f, std::max(4.f, cw_() - w - 4));
        float y = a.y + a.h + 6;
        if (y + h > ch_() - 4) y = a.y - h - 6;
        tip_rect_ = {std::round(x), std::round(y), w, h};
        invalidate(tip_rect_);
    });
}

// ---------------------------------------------------------------- input
Widget *Window::target_at(float x, float y) {
    if (!overlays_.empty()) {
        for (size_t i = overlays_.size(); i-- > 0;) {
            Overlay *o = overlays_[i];
            if (o->closing) continue;
            if (Widget *h = o->hit(x, y)) return h;
            if (o->modal) return nullptr;
        }
        return nullptr;   // menus open: the content under them gets no hover/press
    }
    return root_ ? root_->hit(x, y) : nullptr;
}

void Window::hover_at(float x, float y) {
    Widget *h = (x < 0 || y < 0) ? nullptr : target_at(x, y);
    if (h != hover_) {
        // leave the widgets no longer under the pointer, then enter the new ones (outermost first)
        HoverPath oldc(hover_), newc(h);
        // Common ancestors form a single suffix, even on a parent/child transition.
        while (oldc.size && newc.size && oldc[oldc.size - 1] == newc[newc.size - 1]) {
            --oldc.size;
            --newc.size;
        }
        hover_ = h;
        for (size_t i = 0; i < oldc.size; ++i) oldc[i]->on_hover(false);
        for (size_t i = newc.size; i-- > 0;) newc[i]->on_hover(true);
        tooltip_arm(h);
        uint32_t shape = 0;
        for (Widget *w = h; w && !shape; w = w->parent()) if (tree_enabled(w)) shape = w->cursor_shape();
        Wl::get().set_cursor(shape ? shape : uint32_t(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT));
    }
    for (Widget *w = h; w; w = w->parent()) w->on_move(x, y);
}

void Window::pointer_enter(float x, float y) { x /= content_zoom(); y /= content_zoom(); mx_ = x; my_ = y; hover_at(x, y); }

void Window::pointer_motion(float x, float y) {
    x /= content_zoom(); y /= content_zoom();
    mx_ = x; my_ = y;
    if (press_) { press_->on_drag(x, y); return; }
    hover_at(x, y);
}

void Window::pointer_leave() {
    mx_ = my_ = -1;
    if (!press_) hover_at(-1, -1);
    tooltip_hide();
}

void Window::pointer_button(uint32_t button, bool down, float x, float y) {
    x /= content_zoom(); y /= content_zoom();
    mx_ = x; my_ = y;
    int b = int(button);
    if (down) {
        tooltip_hide();
        if (press_) return;   // a second button while one is held
        Widget *h = target_at(x, y);
        if (!h && !overlays_.empty()) {
            // a click outside the open menus closes them (and is used up)
            for (size_t i = overlays_.size(); i-- > 0;) {
                Overlay *o = overlays_[i];
                if (o->modal) break;
                if (!o->closing) o->dismiss();
            }
            return;
        }
        // the first focusable widget under the pointer takes the focus
        for (Widget *w = h; w; w = w->parent())
            if (w->focusable() && tree_enabled(w)) { if (w != focus_) set_focus(w, false); else kb_focus_ = false; break; }
        for (Widget *w = h; w; w = w->parent()) {
            if (!tree_enabled(w)) break;
            if (w->on_press(x, y, b)) { press_ = w; press_btn_ = b; break; }
        }
        if (press_ && b == BTN_LEFT) {
            uint64_t now = Loop::now_us();
            if (now - last_click_us_ < 400000 && std::fabs(x - last_click_x_) < 5 && std::fabs(y - last_click_y_) < 5) {
                press_->on_double_click(x, y);
                last_click_us_ = 0;
            } else { last_click_us_ = now; last_click_x_ = x; last_click_y_ = y; }
        }
        press_x_ = x; press_y_ = y;
        if (press_) press_->update();
        return;
    }
    if (!press_ || b != press_btn_) return;
    Widget *w = press_;
    press_ = nullptr;
    w->on_release(x, y, b);
    // a click: released on the widget that took the press (or one of its children)
    if (std::find(g_windows.begin(), g_windows.end(), this) == g_windows.end()) return;
    Widget *h = target_at(x, y);
    bool on = false;
    for (Widget *p = h; p; p = p->parent()) if (p == w) { on = true; break; }
    if (on && tree_enabled(w)) w->on_click(x, y, b);
    hover_at(mx_, my_);
}

void Window::pointer_axis(float dx, float dy) {
    if (dy != 0 && zoom_step(0)) {   // Ctrl+wheel when zoom keys are on
        Wl &wl = Wl::get();
        if (wl.xkb && xkb_state_mod_name_is_active(wl.xkb, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) { zoom_step(dy < 0 ? 1 : -1); return; }
    }
    tooltip_hide();
    for (Widget *w = target_at(mx_, my_); w; w = w->parent()) {
        if (!tree_enabled(w)) break;
        if (w->on_scroll(dx, dy)) break;
    }
    hover_at(mx_, my_);
}

void Window::key(const KeyEvent &e) {
    if (e.pressed && e.ctrl && !e.alt && zoom_step(0)) {
        if (e.sym == XKB_KEY_equal || e.sym == XKB_KEY_plus || e.sym == XKB_KEY_KP_Add) { zoom_step(1); return; }
        if (e.sym == XKB_KEY_minus || e.sym == XKB_KEY_KP_Subtract) { zoom_step(-1); return; }
        if (e.sym == XKB_KEY_0 || e.sym == XKB_KEY_KP_0) { zoom_step(2); return; }
    }
    if (e.pressed) tooltip_hide();
    Overlay *top = nullptr;
    for (size_t i = overlays_.size(); i-- > 0;) if (!overlays_[i]->closing) { top = overlays_[i]; break; }
    // 1. the focused widget and its parents (inside the top overlay when one is open)
    if (focus_ && (!top || in_tree(focus_, top)))
        for (Widget *w = focus_; w; w = w->parent()) {
            if (!tree_enabled(w)) break;
            if (w->on_key(e)) return;
        }
    if (!e.pressed) return;
    // 2. the overlay (Escape, arrows in menus)
    if (top && top->key(e)) return;
    // 3. Tab moves the focus
    if (e.sym == XKB_KEY_Tab || e.sym == XKB_KEY_ISO_Left_Tab) {
        if (!e.ctrl && !e.alt) { focus_next(!(e.shift || e.sym == XKB_KEY_ISO_Left_Tab)); return; }
    }
    if (top && top->modal) return;
    // 4. window shortcuts
    if (on_key) on_key(e);
}

void Window::keyboard_enter() {
    kb_in_ = true;
    ti_ensure();
    if (focus_) focus_->update();
    if (!focus_ && root_) {
        // the first text field gets the focus when nothing has it (like Qt's focus: true on a search field)
    }
}

void Window::keyboard_leave() {
    kb_in_ = false;
    if (focus_) focus_->update();
    tooltip_hide();
}

// ---------------------------------------------------------------- drag and drop onto the window
static Widget *drop_target(Widget *h, const std::vector<std::string> &mimes, std::string &type) {
    for (Widget *w = h; w; w = w->parent())
        if (tree_enabled(w) && w->on_drop_enter(mimes)) { type = w->drop_type(mimes); if (!type.empty()) return w; w->on_drop_leave(); }
    return nullptr;
}

static std::vector<std::string> g_drop_mimes;

bool Window::drop_enter(float x, float y, const std::vector<std::string> &mimes) {
    x /= content_zoom(); y /= content_zoom();
    g_drop_mimes = mimes;
    std::string type;
    drop_w_ = drop_target(target_at(x, y), mimes, type);
    if (drop_w_) { drop_mime = type; return drop_w_->on_drop_motion(x, y); }
    if (on_files_dropped)
        for (auto &m : mimes) if (m == "text/uri-list") { drop_mime = m; return true; }
    return false;
}

bool Window::drop_motion(float x, float y) {
    x /= content_zoom(); y /= content_zoom();
    std::string type;
    Widget *h = target_at(x, y);
    bool same = false;
    for (Widget *w = h; w; w = w->parent()) if (w == drop_w_) { same = true; break; }
    if (!same) {
        if (drop_w_) drop_w_->on_drop_leave();
        drop_w_ = drop_target(h, g_drop_mimes, type);
        if (drop_w_) drop_mime = type;
        else if (on_files_dropped) drop_mime = "text/uri-list";
    }
    if (drop_w_) return drop_w_->on_drop_motion(x, y);
    if (on_files_dropped) for (auto &m : g_drop_mimes) if (m == "text/uri-list") return true;
    return false;
}

void Window::drop_leave() {
    if (drop_w_) drop_w_->on_drop_leave();
    drop_w_ = nullptr;
}

void Window::drop(const std::string &mime, const std::string &data, float x, float y) {
    x /= content_zoom(); y /= content_zoom();
    if (drop_w_) { Widget *w = drop_w_; drop_w_ = nullptr; w->on_drop(mime, data, x, y); w->on_drop_leave(); return; }
    if (on_files_dropped && mime == "text/uri-list") {
        std::vector<std::string> uris;
        size_t a = 0;
        while (a < data.size()) {
            size_t b = data.find('\n', a);
            if (b == std::string::npos) b = data.size();
            std::string l = data.substr(a, b - a);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!l.empty() && l[0] != '#') uris.push_back(l);
            a = b + 1;
        }
        on_files_dropped(uris);
    }
}

// ---------------------------------------------------------------- Overlay
void Overlay::position(const Rect &win) {
    Size s = preferred(this, std::min(win.w - 32, 640.f));
    rect = {std::round(win.x + (win.w - s.w) / 2), std::round(win.y + (win.h - s.h) / 2), s.w, s.h};
}

void Overlay::layout_in(const Rect &win) {
    position(win);
    arrange();
}

void Overlay::dismiss() {
    if (closing) return;
    closing = true;
    Window *w = window();
    if (!w) return;
    w->tooltip_hide();
    show_anim.go(this, 0, theme::T::closeMs);
    int ms = theme::get().ms(theme::T::closeMs);
    Overlay *self = this;
    auto pop = [w, self] {
        if (std::find(g_windows.begin(), g_windows.end(), w) == g_windows.end()) return;
        for (auto *o : w->overlays()) if (o == self) { w->pop_overlay(self); return; }
    };
    if (ms <= 0) Loop::get().defer(pop);
    else Loop::get().after(ms + 8, pop);
}

bool Overlay::key(const KeyEvent &e) {
    if (e.sym == XKB_KEY_Escape) { dismiss(); return true; }
    return modal;   // a dialog keeps every other key from the content
}

} // namespace ds::ui

// ---------------------------------------------------------------- size memory (windows.json, like winmem.py)
namespace ds::ui {
namespace {
std::string mem_path() {
    const char *s = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    std::string base = s && *s ? s : std::string(home ? home : "/tmp") + "/.local/state";
    return base + "/delayos/windows.json";
}
std::string read_all(const std::string &p) {
    std::string out;
    if (FILE *f = fopen(p.c_str(), "re")) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        fclose(f);
    }
    return out;
}
struct Mem { int w = 0, h = 0; bool max = false; };
// {"id": {"w": 980, "h": 640, "max": false}, ...}: the flat shape winmem.py writes
std::vector<std::pair<std::string, Mem>> mem_parse(const std::string &s) {
    std::vector<std::pair<std::string, Mem>> out;
    size_t i = s.find('{');
    if (i == std::string::npos) return out;
    i++;
    while (true) {
        size_t q = s.find('"', i);
        if (q == std::string::npos) break;
        size_t q2 = s.find('"', q + 1);
        size_t ob = s.find('{', q2 == std::string::npos ? q : q2), cb = ob == std::string::npos ? ob : s.find('}', ob);
        if (q2 == std::string::npos || cb == std::string::npos) break;
        std::string obj = s.substr(ob, cb - ob);
        Mem m;
        auto num = [&](const char *k) {
            size_t p = obj.find(std::string("\"") + k + "\"");
            if (p == std::string::npos) return std::string();
            p = obj.find(':', p);
            size_t e = obj.find_first_of(",}", p);
            std::string v = obj.substr(p + 1, (e == std::string::npos ? obj.size() : e) - p - 1);
            v.erase(0, v.find_first_not_of(" \t\n"));
            return v;
        };
        m.w = atoi(num("w").c_str());
        m.h = atoi(num("h").c_str());
        m.max = num("max").rfind("true", 0) == 0;
        out.emplace_back(s.substr(q + 1, q2 - q - 1), m);
        i = cb + 1;
    }
    return out;
}
} // namespace

void Window::remember_size(const std::string &app_id) {
    mem_id_ = app_id;
    if (app_id.empty()) return;
    for (auto &[id, m] : mem_parse(read_all(mem_path()))) {
        if (id != app_id || m.w <= 0 || m.h <= 0) continue;
        int aw, ah, w = std::max(m.w, 200), h = std::max(m.h, 150);
        // a remembered size gets the same room as a new window: KWin centres it again (a window as tall as the free
        // area opened at the very top on the second start, test 15). Maximized is remembered on its own (m.max).
        if (screen_room(aw, ah)) { w = std::min(w, aw); h = std::min(h, ah); }
        set_size(w, h);
        mem_w_ = w; mem_h_ = h; mem_max_ = m.max;
        if (m.max) set_maximized(true);
        return;
    }
}

void Window::save_size() {
    if (mem_id_.empty() || mem_w_ <= 0 || mem_h_ <= 0) return;
    std::string p = mem_path();
    auto all = mem_parse(read_all(p));
    bool found = false;
    for (auto &[id, m] : all)
        if (id == mem_id_) {
            if (m.w == mem_w_ && m.h == mem_h_ && m.max == mem_max_) return;   // nothing changed: no write
            m = {mem_w_, mem_h_, mem_max_};
            found = true;
        }
    if (!found) all.emplace_back(mem_id_, Mem{mem_w_, mem_h_, mem_max_});
    std::string dir = p.substr(0, p.rfind('/'));
    std::string parent = dir.substr(0, dir.rfind('/'));
    mkdir(parent.c_str(), 0755);
    mkdir(dir.c_str(), 0755);
    std::string out = "{";
    for (size_t i = 0; i < all.size(); i++) {
        char b[96];
        snprintf(b, sizeof b, "\": {\"w\": %d, \"h\": %d, \"max\": %s}", all[i].second.w, all[i].second.h, all[i].second.max ? "true" : "false");
        out += (i ? ", \"" : "\"") + all[i].first + b;
    }
    out += "}\n";
    std::string tmp = p + ".tmp";
    if (FILE *f = fopen(tmp.c_str(), "we")) {
        fwrite(out.data(), 1, out.size(), f);
        fclose(f);
        rename(tmp.c_str(), p.c_str());
    }
}
} // namespace ds::ui

// ---------------------------------------------------------------- content zoom
namespace ds::ui {
void zoom_keys_forget(const Window *w);
}

namespace ds::ui {
namespace {
struct ZoomKeys { float lo, hi; std::function<void(float)> changed; };
std::unordered_map<const Window *, ZoomKeys> &g_zoom_keys = *new std::unordered_map<const Window *, ZoomKeys>;   // beside the class (0.3 ABI)
}
void zoom_keys_forget(const Window *w) { g_zoom_keys.erase(w); }

void Window::set_zoom(float z) {
    z = std::clamp(z, .5f, 3.f);
    if (std::fabs(z - content_zoom()) < .001f) return;
    tooltip_hide();
    set_content_zoom(z);
    if (mx_ >= 0) { mx_ = -1; my_ = -1; }   // the next motion gives content coordinates again
    request_layout();
    invalidate();
    ime_update();
}

void Window::enable_zoom_keys(float min, float max, std::function<void(float)> changed) {
    if (min <= 0 || max <= 0) { g_zoom_keys.erase(this); return; }
    g_zoom_keys[this] = {std::min(min, max), std::max(min, max), std::move(changed)};
}

// dir 0: are the keys on; 1 / -1: a step of 0.1; 2: back to 1
bool Window::zoom_step(int dir) {
    auto it = g_zoom_keys.find(this);
    if (it == g_zoom_keys.end()) return false;
    if (dir == 0) return true;
    float z = dir == 2 ? 1.f : std::round((content_zoom() + .1f * float(dir)) * 10.f) / 10.f;
    z = std::clamp(z, it->second.lo, it->second.hi);
    if (std::fabs(z - content_zoom()) < .001f) return true;
    set_zoom(z);
    if (it->second.changed) it->second.changed(content_zoom());
    return true;
}
} // namespace ds::ui
