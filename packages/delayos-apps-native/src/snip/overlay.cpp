// 하는 일: 캡처 도구(C++) 오버레이 — overlay.h 의 설명을 보세요. 화면(출력)마다 레이어 창 하나, 고르기는 공유해요.
// 부르는 곳: src/snip/main.cpp.
#include "overlay.h"
#include "../common/syskit.h"
#include "core/loop.h"
#include "gfx/text.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace snip {
using namespace ds;
using namespace ds::ui;

namespace {
struct Btn { std::string id, glyph, tip; };
std::vector<Btn> buttons(const Overlay &g) {
    std::vector<Btn> b = {{"rect", "rect", sk::tr("사각형")}, {"free", "lasso", sk::tr("자유형")},
                          {"window", "window", sk::tr("창")}, {"full", "fullscreen", sk::tr("전체 화면")}};
    if (g.screens() > 1) b.push_back({"screen", "monitor", sk::tr("이 화면")});
    return b;
}
}

// one screen: the frozen picture of its part of the desktop, the dim with the hole, the toolbar
class ScreenView : public Widget {
public:
    Overlay &g;
    Output *out;
    float ox = 0, oy = 0;                 // this screen's top left in desk coordinates
    float mx = -1, my = -1;
    int hot = -1;                         // toolbar button under the pointer (n = the close button)
    pixman_image_t *piece = nullptr;      // the grab scaled to this screen in device px (made once per grab)
    Img piece_of;
    float piece_scale = 0;
    TextLayout hint_lay, size_lay;
    ScreenView(Overlay &g_, Output *o) : g(g_), out(o) {}
    ~ScreenView() override { if (piece) pixman_image_unref(piece); }

    Rect bar() const {
        int n = int(buttons(g).size());
        float w = n * 36 + 36 + 1 + 4 * (n + 1) + 12;
        return {std::round((rect.w - w) / 2), 44, w, 45};
    }
    // button i's rect (i == n: close)
    Rect btn(int i) const {
        Rect b = bar();
        int n = int(buttons(g).size());
        float x = b.x + 6 + i * 40 + (i == n ? 5 : 0);
        return {x, b.y + 6.5f, 36, 32};
    }
    int btn_at(float x, float y) const {
        int n = int(buttons(g).size());
        for (int i = 0; i <= n; i++) if (btn(i).contains(x, y)) return i;
        return -1;
    }
    bool on_bar(float x, float y) const { return bar().contains(x, y); }

    void make_piece(float s) {
        if (piece && piece_of == g.shot && piece_scale == s) return;
        if (piece) { pixman_image_unref(piece); piece = nullptr; }
        if (!g.shot) return;
        int W = int(std::lround(rect.w * s)), H = int(std::lround(rect.h * s));
        if (W <= 0 || H <= 0) return;
        piece = pixman_image_create_bits(PIXMAN_x8r8g8b8, W, H, nullptr, W * 4);
        // source: desk (ox, oy, w, h) logical -> grab px (× rx, ry); scaled to W × H
        double fx = rect.w * g.rx / W, fy = rect.h * g.ry / H;
        pixman_transform_t t;
        pixman_transform_init_identity(&t);
        pixman_transform_scale(&t, nullptr, pixman_double_to_fixed(fx), pixman_double_to_fixed(fy));
        bool same = std::abs(fx - 1) < 1e-6 && std::abs(fy - 1) < 1e-6;
        pixman_image_set_transform(g.shot->img, &t);
        pixman_image_set_filter(g.shot->img, same ? PIXMAN_FILTER_NEAREST : PIXMAN_FILTER_BILINEAR, nullptr, 0);
        pixman_image_composite32(PIXMAN_OP_SRC, g.shot->img, nullptr, piece,
                                 int(std::lround(ox * g.rx / fx)), int(std::lround(oy * g.ry / fy)), 0, 0, 0, 0, W, H);
        pixman_image_set_transform(g.shot->img, nullptr);
        pixman_image_set_filter(g.shot->img, PIXMAN_FILTER_NEAREST, nullptr, 0);
        piece_of = g.shot;
        piece_scale = s;
    }

    void paint(Canvas &c, const Rect &) override {
        auto &t = theme::get();
        make_piece(c.scale());
        if (piece) c.image(piece, 0, 0);
        // dim everywhere but the hole (desk coords -> this screen), 1 px white rim around it
        Rect h = g.hole();
        Color dim = Color::black(.35f);
        if (h.w > 0) {
            Rect l{h.x - ox, h.y - oy, h.w, h.h};
            float x0 = std::clamp(l.x, 0.f, rect.w), x1 = std::clamp(l.x + l.w, 0.f, rect.w);
            float y0 = std::clamp(l.y, 0.f, rect.h), y1 = std::clamp(l.y + l.h, 0.f, rect.h);
            c.fill({0, 0, rect.w, y0}, dim);
            c.fill({0, y1, rect.w, rect.h - y1}, dim);
            c.fill({0, y0, x0, y1 - y0}, dim);
            c.fill({x1, y0, rect.w - x1, y1 - y0}, dim);
            c.border({l.x - 1, l.y - 1, l.w + 2, l.h + 2}, 0, 1, Color::white(1));
            // the size in device px, inside the selection (below it when it is under 40 px tall)
            if (g.sel && g.sw() > 4 && l.x >= 0 && l.x < rect.w && l.y >= 0 && l.y < rect.h) {
                std::string s = std::to_string(int(std::lround(g.sw() * g.rx))) + " × " + std::to_string(int(std::lround(g.sh() * g.ry)));
                if (!size_lay.same(s, 11, Weight::Normal, c.scale())) size_lay.set(s, 11, Weight::Normal, c.scale());
                Rect r{l.x + 2, l.y + 4 + (g.sh() > 40 ? 0 : g.sh()), size_lay.width() + 12, 20};
                c.round(r, theme::T::rXs, Color{13, 15, 23, 217});
                c.text(size_lay, r.x + 6, r.y + (20 - size_lay.height()) / 2 + size_lay.ascent(), Color::white(1));
            }
        } else c.fill({0, 0, rect.w, rect.h}, dim);
        // freeform path
        if (g.mode == "free" && g.points.size() >= 2) {
            std::vector<Pt> p;
            p.reserve(g.points.size());
            for (auto &q : g.points) p.push_back({q.x - ox, q.y - oy});
            c.stroke(p, 1.5f, Color::white(1), Cap::Round);
        }
        // crosshair (accent, 19 px) in rect / free mode, not over the toolbar
        if ((g.mode == "rect" || g.mode == "free") && mx >= 0 && !on_bar(mx, my)) {
            c.fill({std::round(mx) - .75f, std::round(my) - 9, 1.5f, 19}, t.accent);
            c.fill({std::round(mx) - 9, std::round(my) - .75f, 19, 1.5f}, t.accent);
        }
        // toolbar
        Rect b = bar();
        c.round(b, theme::T::rMd, Color{8, 16, 26, 224});
        c.border(b, theme::T::rMd, 1, Color::white(.10f));
        auto bs = buttons(g);
        int n = int(bs.size());
        for (int i = 0; i <= n; i++) {
            Rect r = btn(i);
            bool on = i < n && g.mode == bs[i].id;
            if (on) c.round(r, theme::T::rSm, t.accent);
            else if (hot == i) c.round(r, theme::T::rSm, Color::white(.10f));
            draw_glyph(c, i < n ? bs[i].glyph : "x", r.x + 18, r.y + 16, 16, on ? t.textOnAccent() : Color::white(1));
        }
        c.fill({btn(n).x - 5 + 2, b.y + (45 - 22) / 2.f, 1, 22}, Color::white(.14f));
        // hint under the bar
        if (!g.sel) {
            std::string s = g.mode == "rect" ? sk::tr("영역을 드래그하여 캡처하세요")
                          : g.mode == "free" ? sk::tr("원하는 모양으로 그려서 캡처하세요")
                          : g.mode == "window" ? sk::tr("캡처할 창을 클릭하세요") : "";
            if (!s.empty()) {
                if (!hint_lay.same(s, 12, Weight::Normal, c.scale())) hint_lay.set(s, 12, Weight::Normal, c.scale());
                float x = std::round((rect.w - hint_lay.width()) / 2), base = b.y + b.h + 8 + hint_lay.ascent();
                c.text(hint_lay, x, base + 1, Color::black(.6f));   // Text.Raised
                c.text(hint_lay, x, base, Color::white(1));
            }
        }
    }
    uint32_t cursor_shape() const override {
        if (mx >= 0 && on_bar(mx, my)) return 1;          // default
        return g.mode == "window" ? 4 : 8;                // pointer / crosshair
    }
    void track(float x, float y) {
        mx = x - rect.x; my = y - rect.y;
        int h = on_bar(mx, my) ? btn_at(mx, my) : -1;
        if (h != hot) hot = h;
    }
    void on_hover(bool in) override { if (!in) { mx = my = -1; hot = -1; } update(); }
    void on_move(float x, float y) override {
        track(x, y);
        if (!on_bar(mx, my)) g.move(false, mx + ox, my + oy);
        update();
    }
    bool on_press(float x, float y, int b) override {
        track(x, y);
        if (on_bar(mx, my)) return true;
        g.press(b == 0x111, mx + ox, my + oy);
        return true;
    }
    void on_drag(float x, float y) override {
        bool bar_press = on_bar(mx, my) && !g.sel && g.points.empty();
        track(x, y);
        if (!bar_press) g.move(true, mx + ox, my + oy);
        update();
    }
    void on_release(float x, float y, int b) override {
        track(x, y);
        if (b == 0x110) g.release();
    }
    void on_click(float x, float y, int b) override {
        if (b != 0x110) return;
        track(x, y);
        int i = on_bar(mx, my) ? btn_at(mx, my) : -1;
        if (i < 0) return;
        auto bs = buttons(g);
        if (i == int(bs.size())) { g.cancel(); return; }
        const std::string &id = bs[i].id;
        if (id == "full") { g.finish(0, 0, g.desk.w, g.desk.h, nullptr); return; }
        if (id == "screen") { g.finish(ox, oy, rect.w, rect.h, nullptr); return; }
        g.set_mode(id);
    }
};

class ScreenWin : public Window {
public:
    ScreenView *view;
    Output *out;
    ScreenWin(Overlay &g, Output *o, bool keyboard) : Window(sk::tr("캡처 도구 오버레이"), FullScreenOverlay, keyboard), out(o) {
        spec_.output = o;                     // this screen (layer surfaces are per output)
        spec_.ns = "delayos-snip";
        bg = Color::black(.99f);              // not opaque on purpose: no direct scan-out freeze
        view = new ScreenView(g, o);
        set_root(view);
        on_key = [&g](const KeyEvent &e) {
            if (e.pressed && e.sym == XKB_KEY_Escape) { g.cancel(); return true; }
            return false;
        };
        on_close = [&g] { g.cancel(); return false; };
    }
};

Rect Overlay::hole() const {
    if (sel) return {sx(), sy(), sw(), sh()};
    if (mode == "window" && hover >= 0 && hover < int(wins.size())) return {wins[hover].x, wins[hover].y, wins[hover].w, wins[hover].h};
    return {0, 0, 0, 0};
}

void Overlay::ensure_windows() {
    auto &outs = Wl::get().outputs;
    bool same = wins_.size() == outs.size();
    for (size_t i = 0; same && i < outs.size(); i++) same = wins_[i]->out == outs[i];
    if (same && !wins_.empty()) return;
    for (auto *w : wins_) delete w;
    wins_.clear();
    for (size_t i = 0; i < outs.size(); i++) wins_.push_back(new ScreenWin(*this, outs[i], i == 0));
    if (outs.empty()) wins_.push_back(new ScreenWin(*this, nullptr, true));
}

void Overlay::start(Img grab) {
    shot = grab;
    ensure_windows();
    // the desktop: the union of the screens (logical); spectacle -f gives its picture in device px
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (auto *w : wins_) {
        Output *o = w->out;
        if (!o || o->lw <= 0) continue;
        x0 = std::min(x0, float(o->lx)); y0 = std::min(y0, float(o->ly));
        x1 = std::max(x1, float(o->lx + o->lw)); y1 = std::max(y1, float(o->ly + o->lh));
    }
    desk = x1 > x0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{0, 0, float(grab->w()), float(grab->h())};
    rx = grab->w() / std::max(1.f, desk.w);
    ry = grab->h() / std::max(1.f, desk.h);
    sel = false; points.clear(); hover = -1; wins.clear();
    shown = true;
    for (auto *w : wins_) {
        Output *o = w->out;
        w->view->ox = o && o->lw > 0 ? o->lx - desk.x : 0;
        w->view->oy = o && o->lw > 0 ? o->ly - desk.y : 0;
        w->view->mx = w->view->my = -1;
        w->show();
        w->invalidate();
    }
    if (!wins_.empty()) wins_[0]->activate();
    if (mode == "window") set_mode("window");
}

void Overlay::set_mode(const std::string &m) {
    mode = m; sel = false; points.clear();
    if (mode == "window" && wins.empty())
        windows([this](std::vector<Win> l) {
            wins.clear();
            for (auto &w : l) wins.push_back({w.x - desk.x, w.y - desk.y, w.w, w.h, w.caption});
            repaint();
        });
    repaint();
}

void Overlay::repaint() { for (auto *w : wins_) w->invalidate(); }

void Overlay::press(bool right, float x, float y) {
    if (right) { cancel(); return; }
    if (mode == "rect") { ax = bx = x; ay = by = y; sel = true; }
    else if (mode == "free") points = {{x, y}};
    repaint();
}

void Overlay::move(bool pressed, float x, float y) {
    if (mode == "rect" && sel && pressed) { bx = x; by = y; repaint(); }
    else if (mode == "free" && pressed && !points.empty()) { points.push_back({x, y}); repaint(); }
    else if (mode == "window") {
        int hit = -1;
        for (int i = 0; i < int(wins.size()); i++) {
            auto &w = wins[i];
            if (x >= w.x && x < w.x + w.w && y >= w.y && y < w.y + w.h) { hit = i; break; }
        }
        if (hit != hover) { hover = hit; repaint(); }
    }
}

void Overlay::release() {
    if (mode == "rect" && sel) {
        if (sw() < 3 || sh() < 3) { sel = false; repaint(); return; }
        finish(sx(), sy(), sw(), sh(), nullptr);
    } else if (mode == "free" && points.size() > 2) {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (auto &p : points) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
        // a line or a dot (no area): start again, as a too small rectangle does, never a 1 px tall picture
        if (x1 - x0 < 3 || y1 - y0 < 3) { points.clear(); repaint(); return; }
        std::vector<Pt> poly = points;
        finish(x0, y0, x1 - x0, y1 - y0, &poly);
    } else if (mode == "free") {
        points.clear(); repaint();
    } else if (mode == "window" && hover >= 0 && hover < int(wins.size())) {
        auto w = wins[hover];
        float x = std::max(0.f, w.x), y = std::max(0.f, w.y);
        finish(x, y, std::min(desk.w, w.x + w.w) - x, std::min(desk.h, w.y + w.h) - y, nullptr);
    }
}

void Overlay::finish(float x, float y, float w, float h, const std::vector<Pt> *poly) {
    std::vector<Pt> dp;
    if (poly) for (auto &p : *poly) dp.push_back({p.x * rx, p.y * ry});
    Img out = crop(shot, x * rx, y * ry, w * rx, h * ry, dp);
    shown = false;
    for (auto *win : wins_) win->hide();
    shot = nullptr;
    for (auto *win : wins_) { win->view->piece_of = nullptr; if (win->view->piece) { pixman_image_unref(win->view->piece); win->view->piece = nullptr; } }
    if (out) { if (done) done(out); }
    else if (cancelled) cancelled();
}

void Overlay::cancel() {
    if (!shown) return;
    shown = false;
    for (auto *win : wins_) win->hide();
    shot = nullptr;
    for (auto *win : wins_) { win->view->piece_of = nullptr; if (win->view->piece) { pixman_image_unref(win->view->piece); win->view->piece = nullptr; } }
    if (cancelled) cancelled();
}
} // namespace snip
