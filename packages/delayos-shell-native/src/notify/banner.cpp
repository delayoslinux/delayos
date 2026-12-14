// 하는 일: banner.h 구현. 표면은 첫 알림 때 만들고, 숨겨도 버퍼만 남겨 다음 배너를 바로 그려요
//          (낮은 등급에서는 숨길 때 버퍼도 놓아요).
#include "notify/banner.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "notify/server.h"
#include "session/kit.h"
#include "ui/popup.h"
#include "ui/surface.h"
#include <cmath>
#include <cstdio>
#include <linux/input-event-codes.h>
#include <memory>

namespace ds::s3::banner {
namespace {
constexpr int kW = 437, kH = 80;

bool cc_open() {
    Popup *p = popups::get("controlcenter", false);
    return p && p->visible();
}

class Island : public Surface {
public:
    Island() : Surface([] {
        LayerSpec s;
        s.layer = LayerSpec::Overlay;
        s.anchor = LayerSpec::AnchorTop;
        s.width = kW; s.height = kH;
        s.margin[0] = 6;
        s.exclusive = 0;
        s.keyboard = LayerSpec::KbNone;
        s.ns = "delayos-island";
        return s;
    }()) {}

    uint32_t cur = 0;            // shown notification
    int timer = -1;
    bool hovered = false, closing = false;
    Anim swap, badge_pop;   // open/close: Surface::animate(Island), drawn from an offscreen copy (NT-06)
    int swap_dir = 0;            // −1 newer from above, +1 older from below
    int others = 0;
    int hover_act = -1, press_act = -1;
    bool press_body = false;
    TextLayout app_, sum_, badge_;
    std::vector<TextLayout> body_;
    std::vector<TextLayout> act_;
    std::vector<Rect> act_r_;

    std::vector<notify::Note *> candidates() {
        std::vector<notify::Note *> v;
        for (auto *n : notify::all())
            if (!n->expired && !n->during_inhibit && n->urgency > 0) v.push_back(n);
        return v;
    }

    void stop_timer() { if (timer >= 0) { Loop::get().cancel(timer); timer = -1; } }
    void arm() {
        stop_timer();
        notify::Note *n = notify::find(cur);
        if (!n || hovered) return;
        int ms = (n->actions.empty() ? 5000 : 30000);
        uint32_t id = cur;
        timer = Loop::get().after(ms, [this, id] { timer = -1; if (cur == id) notify::expire(id); });
    }

    void layout_text() {
        notify::Note *n = notify::find(cur);
        if (!n) return;
        float s = scale();
        // action pills (NT-12): up to 2, bottom-right
        act_.clear(); act_r_.clear();
        hover_act = press_act = -1;   // G1: the old pill indices may not exist in the new note (assert in pointer_leave)
        float ax = kW - 14;
        size_t na = std::min<size_t>(2, n->actions.size());
        std::vector<float> wv;
        for (size_t i = 0; i < na; i++) { act_.emplace_back(); act_.back().set(n->actions[i].second, 12, Weight::SemiBold, s, 140); }
        for (size_t i = na; i-- > 0;) {
            float w = std::max(56.f, act_[i].width() + 20);
            ax -= w;
            act_r_.insert(act_r_.begin(), Rect{ax, float(kH - 12 - 26), w, 26});
            ax -= 6;
        }
        char b[16];
        snprintf(b, sizeof b, "+%d", others);
        badge_.set(b, 11, Weight::SemiBold, s);
        float right = !act_r_.empty() ? act_r_.front().x - 8 : (others > 0 ? kW - 14 - std::max(22.f, badge_.width() + 10) - 8 : kW - 14);
        float cw = right - (14 + 36 + 12);
        std::string head = (n->app.empty() ? std::string(_("Notification")) : n->app) + "  ·  " + _("now");
        app_.set(head, 11, Weight::Normal, s, cw);
        sum_.set(n->summary, 14, Weight::SemiBold, s, cw);
        wrap(body_, n->body, 12, Weight::Normal, s, cw, n->actions.empty() ? 1 : 2);
    }

    void show_note(uint32_t id, int dir) {
        bool fresh = !visible() || closing;
        int old_others = others;
        cur = id;
        others = int(candidates().size()) - 1;
        if (others < 0) others = 0;
        closing = false;
        const auto &t = theme::get();
        if (fresh) swap = Anim();
        else if (dir) { swap.start(t.ms(150)); swap_dir = dir; }
        if (others > old_others && !fresh) badge_pop.start(t.ms(theme::T::fastMs));
        layout_text();
        if (!visible()) show(); else invalidate();
        if (fresh) animate(Motion::Island, false);
        arm();
    }

    void refresh(int dir = 0) {
        auto c = candidates();
        if (c.empty()) { hide_anim(); return; }
        if (c.front()->id != cur || !visible() || closing) show_note(c.front()->id, dir);
        else {
            int o = int(c.size()) - 1;
            if (o != others) { if (o > others) badge_pop.start(theme::get().ms(theme::T::fastMs)); others = o; layout_text(); invalidate(); }
        }
    }

    void hide_anim() {
        stop_timer();
        if (!visible() || closing) return;
        if (theme::get().ms(200) <= 0) { finish_hide(); return; }
        closing = true;
        animate(Motion::Island, true, -1, -1, [this] { if (closing) finish_hide(); });
    }
    void finish_hide() {
        closing = false;
        cur = 0;
        hovered = false;
        hover_act = press_act = -1;
        hide();
        const auto &t = theme::get();
        if (t.tier == "low" || t.tier == "potato") release_buffers();
    }

    bool animating() override {
        return !closing && (swap.running() || badge_pop.running());
    }

    void resized() override { layout_text(); }

    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        notify::Note *n = notify::find(cur);
        const float a = 1, sx = 1;   // open/close scale and fade come from Surface::animate
        float bw = kW * sx, bx = (kW - bw) / 2;
        // the same grey surface as the menus and the Control Center (G22: it was navy); in light mode a visible edge,
        // the white one vanished over a light window (G21)
        Color tint = glass_dark();
        Color rimc = t.dark ? Color::white(.14f) : Color::black(.16f);
        c.round(Rect{bx, 0, bw, float(kH)}, theme::T::rXl, tint.with_alpha(a));
        c.border(Rect{bx, 0, bw, float(kH)}, theme::T::rXl, 1, rimc.with_alpha(a));
        // Delay Light edge
        float x0 = bx + theme::T::rXl * .8f, ew = bw - 2 * (x0 - bx);
        for (int i = 0; i < 24 && ew > 0; i++) {
            float u = (i + .5f) / 24;
            c.fill(Rect{x0 + ew * i / 24.f, 0, ew / 24.f + .25f, 1}, t.accent.with_alpha((t.dark ? .45f : .35f) * (1 - std::fabs(u * 2 - 1)) * a));
        }
        if (!n) return;
        float ca = a, dy = 0;
        if (swap.running() || (swap.ms && swap.t() < 1)) {
            float p = theme::ease_out(swap.t());
            ca *= .45f + .55f * p;
            dy = swap_dir * 7 * (1 - p);
        }
        // icon tile (NT-09)
        Rect tile{14, (kH - 36) / 2.f + dy, 36, 36};
        c.round(tile, theme::T::rSm, button_bg().with_alpha(ca));
        bool drawn = false;
        if (n->image) {
            c.image_scaled(n->image, Rect{tile.x + 7, tile.y + 7, 22, 22}, ca);
            drawn = true;
        }
        if (!drawn) drawn = icon(c, !n->icon_name.empty() ? n->icon_name : n->app_icon, tile, 22, ca);
        if (!drawn) glyph(c, "bell", tile, 16, text1().with_alpha(ca));
        // text column, vertically centred, spacing 1
        float th = app_.height() + 1 + sum_.height();
        for (auto &l : body_) th += 1 + l.height();
        float y = (kH - th) / 2 + dy;
        float x = 14 + 36 + 12;
        c.text(app_, x, y + app_.ascent(), text2().with_alpha(ca));
        y += app_.height() + 1;
        c.text(sum_, x, y + sum_.ascent(), text1().with_alpha(ca));
        y += sum_.height();
        for (auto &l : body_) { y += 1; c.text(l, x, y + l.ascent(), text2().with_alpha(ca)); y += l.height(); }
        // "+N" badge (NT-08)
        if (others > 0 && act_r_.empty()) {
            float bs = badge_pop.ms && badge_pop.t() < 1 ? .7f + .3f * ease_out_back(badge_pop.t(), 2.2f) : 1.f;
            float w = std::max(22.f, badge_.width() + 10) * bs, h = 16 * bs;
            float rx = kW - 14 - std::max(22.f, badge_.width() + 10) / 2;
            Rect br{rx - w / 2, 12 + 8 - h / 2, w, h};
            c.round(br, 8 * bs, (t.dark ? Color::white(.16f) : Color::black(.10f)).with_alpha(a));
            c.text(badge_, rx - badge_.width() / 2, baseline_mid(badge_, br.y, br.h), text1().with_alpha(a));
        } else if (others > 0) {
            float w = std::max(22.f, badge_.width() + 10);
            Rect br{kW - 14 - w, 12, w, 16};
            c.round(br, 8, (t.dark ? Color::white(.16f) : Color::black(.10f)).with_alpha(a));
            c.text(badge_, br.x + (w - badge_.width()) / 2, baseline_mid(badge_, br.y, br.h), text1().with_alpha(a));
        }
        // action pills
        for (size_t i = 0; i < act_r_.size(); i++) {
            const Rect &r = act_r_[i];
            bool hv = int(i) == hover_act;
            Color bg = i == 0 ? t.accent.with_alpha(hv ? .88f : 1.f)
                              : (t.dark ? Color::white(hv ? .18f : .10f) : Color::white(hv ? .60f : .40f));
            c.round(r, 13, bg.with_alpha(a));
            Color fg = i == 0 ? Color::rgb(0xFFFFFF) : text1();
            c.text(act_[i], r.x + (r.w - act_[i].width()) / 2, baseline_mid(act_[i], r.y, r.h), fg.with_alpha(a));
        }
    }

    int act_at(float x, float y) {
        for (size_t i = 0; i < act_r_.size(); i++) if (act_r_[i].contains(x, y)) return int(i);
        return -1;
    }
    void pointer_enter(float x, float y) override {
        hovered = true;
        stop_timer();   // NT-10: hover pauses
        pointer_motion(x, y);
    }
    void pointer_motion(float x, float y) override {
        int h = act_at(x, y);
        if (h != hover_act) {
            if (hover_act >= 0 && hover_act < int(act_r_.size())) invalidate(act_r_[size_t(hover_act)]);
            hover_act = h;
            if (h >= 0) invalidate(act_r_[size_t(h)]);
        }
    }
    void pointer_leave() override {
        hovered = false;
        if (hover_act >= 0 && hover_act < int(act_r_.size())) invalidate(act_r_[size_t(hover_act)]);
        hover_act = -1;
        press_act = -1;
        press_body = false;
        arm();   // leaving restarts the timer
    }
    void pointer_button(uint32_t button, bool pressed, float x, float y) override {
        if (button != BTN_LEFT || closing) return;
        int h = act_at(x, y);
        if (pressed) { press_act = h; press_body = h < 0; return; }
        notify::Note *n = notify::find(cur);
        if (!n) return;
        uint32_t id = cur;
        if (h >= 0 && h == press_act && h < int(n->actions.size())) {
            notify::invoke(id, n->actions[size_t(h)].first);   // NT-12: invoke and close
        } else if (h < 0 && press_body) {
            if (n->has_default) notify::invoke(id, "default");   // NT-11
            else notify::expire(id);
        }
        press_act = -1;
        press_body = false;
    }
};

std::unique_ptr<Island> g;
Island &island() { if (!g) g = std::make_unique<Island>(); return *g; }

void on_added(uint32_t id) {
    notify::Note *n = notify::find(id);
    if (!n) return;
    if (cc_open()) { notify::expire(id); return; }                     // NT-15
    if (n->during_inhibit || n->urgency == 0) {                         // NT-07/NT-16: straight to the list
        if (n->urgency == 0 || n->during_inhibit) notify::expire(id);
        return;
    }
    island().refresh(-1);
}
}

void start() {
    notify::added.connect(on_added);
    notify::updated.connect([](uint32_t id) {
        if (!g) return;
        if (id == g->cur) {
            notify::Note *n = notify::find(id);
            if (n && n->expired) { g->refresh(+1); return; }   // put away: the next (older) one settles from below
            g->layout_text();                                   // NT-14: same-id update in place
            g->invalidate();
            return;
        }
        if (g->visible()) g->refresh();
    });
    notify::removed.connect([](uint32_t) { if (g && g->visible()) g->refresh(+1); });   // NT-17
    notify::dnd_changed.connect([] {
        // NT-16: DND on expires everything pending that is not critical
        if (!notify::dnd()) return;
        std::vector<uint32_t> ids;
        for (auto *n : notify::all()) if (!n->expired && n->urgency < 2) ids.push_back(n->id);
        for (auto id : ids) notify::expire(id);
    });
}

void hold() {
    std::vector<uint32_t> ids;
    for (auto *n : notify::all()) if (!n->expired) ids.push_back(n->id);
    for (auto id : ids) notify::expire(id);
    if (g && g->visible()) { g->stop_timer(); g->finish_hide(); }
}
}
