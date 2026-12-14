// 하는 일: menu.h 구현. 메뉴 한 단(하위 메뉴마다 한 단)이 layer-shell 표면 하나예요 (Overlay 층, 위/왼쪽 기준
//          여백으로 자리 잡기). 줄 글자는 열 때 한 번만 만들고, 마우스가 움직이면 바뀐 두 줄만 다시 그려요.
#include "ui/menu.h"
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "gfx/text.h"
#include "ui/popup.h"
#include "ui/theme.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
constexpr float kRowH = 34, kSepH = 9, kInset = 6, kRest = 280;
constexpr int kSubW = 200;

class MenuLevel;
std::unique_ptr<MenuLevel> g_root;
void close_all();

struct Geo { float ow, oh; };
Geo out_size(Output *o) {
    if (!o) return {1920, 1080};
    if (o->lw && o->lh) return {float(o->lw), float(o->lh)};
    float s = o->scale > 0 ? float(o->scale) : 1.f;
    return {o->width ? o->width / s : 1920.f, o->height ? o->height / s : 1080.f};
}

float rows_height(const std::vector<MenuItem> &items) {
    float h = 2 * kInset;
    for (auto &i : items) h += i.separator ? kSepH : kRowH;
    return h;
}

class MenuLevel : public Popup {
public:
    MenuLevel(Output *o, float left, float top, int width, std::vector<MenuItem> items, MenuLevel *parent)
        : Popup([&] {
              LayerSpec s;
              s.layer = LayerSpec::Overlay;
              s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorLeft;
              s.width = width;
              s.height = int(std::ceil(rows_height(items)));
              s.margin[0] = int(std::lround(top));
              s.margin[3] = int(std::lround(left));
              s.exclusive = -1;
              s.ns = "delayos-menu";
              s.output = o;
              s.blur = true;
              return s;
          }()),
          items_(std::move(items)), parent_(parent) {
        anim_kind = Motion::None;   // CM menus open and close at once (the menu objects are deleted on close)
        float y = kInset;
        for (auto &i : items_) {
            float h = i.separator ? kSepH : kRowH;
            y_.push_back(y);
            y += h;
        }
        labels_.resize(items_.size());
    }
    ~MenuLevel() override {
        if (rest_ >= 0) Loop::get().cancel(rest_);
    }

    void resized() override {
        float s = scale();
        for (size_t i = 0; i < items_.size(); i++)
            if (!items_[i].separator) labels_[i].set(items_[i].label, theme::T::fsBody, Weight::Normal, s, float(w_) - 40 - 34);
    }

    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = theme::get();
        Rect all{0, 0, float(w_), float(h_)};
        (void)all;
        // BarMenu is a PopupBase: the common popup surface (PW-02), solid, so lite needs nothing else (TH-10)
        theme::paint_popup(c, float(w_), float(h_), theme::T::rMd);
        Color text1 = t.text1(), text2 = t.text2();
        Color divider = t.divider();
        Color hover_strong = t.hoverStrong();   // CM-03
        float s = c.scale();
        for (size_t i = 0; i < items_.size(); i++) {
            const MenuItem &it = items_[i];
            float y = y_[i], h = it.separator ? kSepH : kRowH;
            if (y > dirty.y + dirty.h || y + h < dirty.y) continue;
            if (it.separator) { c.fill(Rect{10, y + 4, float(w_) - 20, 1}, divider); continue; }
            Rect row{4, y, float(w_) - 8, h};
            bool hot = int(i) == hover_ || (child_ && int(i) == child_row_);
            if (it.enabled && int(i) == press_) c.round(row, theme::T::rSm, t.pressedSoft());
            else if (it.enabled && hot) c.round(row, theme::T::rSm, hover_strong);
            float a = it.enabled ? 1.f : .4f;
            if (!it.glyph.empty()) {
                // "s:" glyphs.js, "u:" DelayUI/icons.js (the apps' set: scissors, copy, rename, info …), else icons.js
                bool g = !it.glyph.compare(0, 2, "s:"), u = !it.glyph.compare(0, 2, "u:");
                std::string_view name = g || u ? std::string_view(it.glyph).substr(2) : std::string_view(it.glyph);
                int px = int(std::lround(15 * s));
                if (pixman_image_t *m = glyph::mask(name, px, g ? 1.6f : 1.5f, g ? glyph::Set::Glyphs : u ? glyph::Set::UI : glyph::Set::Icons))
                    c.mask(m, c.px(14), c.px(y + (h - 15) / 2), text2.with_alpha(a));
            }
            c.text(labels_[i], 40, y + h / 2 + labels_[i].ascent() / 2 - 1.5f, text1.with_alpha(a));
            if (it.checkable && it.checked) {
                int px = int(std::lround(14 * s));
                if (pixman_image_t *m = glyph::mask("check", px, 1.8f))
                    c.mask(m, c.px(float(w_) - 14 - 14), c.px(y + (h - 14) / 2), t.accentText().with_alpha(a));
            }
            if (!it.sub.empty()) {
                int px = int(std::lround(13 * s));
                if (pixman_image_t *m = glyph::mask("chevron-right", px, 1.6f))
                    c.mask(m, c.px(float(w_) - 12 - 13), c.px(y + (h - 13) / 2), text2.with_alpha(a));
            }
        }
    }

    void pointer_motion(float, float y) override { set_hover(row_at(y)); }
    void pointer_enter(float x, float y) override { pointer_motion(x, y); }
    void pointer_leave() override { set_hover(-1); press_ = -1; }
    void pointer_button(uint32_t button, bool pressed, float, float y) override {
        int r = row_at(y);
        if (button != BTN_LEFT && button != BTN_RIGHT) return;
        if (pressed) { press_ = r; inval_row(r); return; }
        int p = press_;
        press_ = -1;
        inval_row(p);
        if (p == r && r >= 0) activate(r);
    }

    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        int n = int(items_.size());
        if (e.sym == XKB_KEY_Escape) { if (parent_) parent_->close_child(); else close_all(); return; }
        if (e.sym == XKB_KEY_Down || e.sym == XKB_KEY_Up) {
            int d = e.sym == XKB_KEY_Down ? 1 : -1, i = hover_;
            for (int k = 0; k < n; k++) {
                i = ((i < 0 ? (d > 0 ? -1 : n) : i) + d + n) % n;
                if (!items_[size_t(i)].separator && items_[size_t(i)].enabled) break;
            }
            set_hover(i);
        } else if ((e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter || e.sym == XKB_KEY_Right) && hover_ >= 0) {
            if (e.sym != XKB_KEY_Right || !items_[size_t(hover_)].sub.empty()) activate(hover_);
        } else if (e.sym == XKB_KEY_Left && parent_) parent_->close_child();
    }

    void keyboard_leave() override {
        // focus went to our submenu: stay; to our parent: only this level closes; elsewhere: the whole chain
        Loop::get().defer([] {
            if (!g_root) return;
            Surface *f = Wl::get().keyboard_focus;
            if (!g_root->owns(f)) close_all();
        });
    }

    bool owns(Surface *s) const { return s == this || (child_ && child_->owns(s)); }
    void close_child() {
        if (!child_) return;
        int r = child_row_;
        auto *dead = child_.release();
        child_row_ = -1;
        dead->hide();
        Loop::get().defer([dead] { delete dead; });
        inval_row(r);
        grab_keyboard();   // CM-06: the parent is active again (keys, Esc)
    }

private:
    std::vector<MenuItem> items_;
    std::vector<float> y_;
    std::vector<TextLayout> labels_;
    MenuLevel *parent_;
    std::unique_ptr<MenuLevel> child_;
    int child_row_ = -1, hover_ = -1, press_ = -1, rest_ = -1;

    int row_at(float y) const {
        for (size_t i = 0; i < items_.size(); i++) {
            float h = items_[i].separator ? kSepH : kRowH;
            if (y >= y_[i] && y < y_[i] + h) return items_[i].separator ? -1 : int(i);
        }
        return -1;
    }
    void inval_row(int i) {
        if (i < 0 || i >= int(items_.size())) return;
        invalidate(Rect{0, y_[size_t(i)], float(w_), items_[size_t(i)].separator ? kSepH : kRowH});
    }
    void set_hover(int i) {
        if (i == hover_) return;
        inval_row(hover_);
        hover_ = i;
        inval_row(hover_);
        // CM-05: resting 280 ms opens the row's submenu, or closes an open one
        Loop &l = Loop::get();
        if (rest_ >= 0) { l.cancel(rest_); rest_ = -1; }
        if (i < 0) return;
        rest_ = l.after(int(kRest), [this] {
            rest_ = -1;
            if (hover_ < 0) return;
            if (!items_[size_t(hover_)].sub.empty()) { if (child_row_ != hover_) open_child(hover_); }
            else close_child();
        });
    }
    void open_child(int r) {
        close_child();
        const MenuItem &it = items_[size_t(r)];
        Geo g = out_size(output());
        float h = rows_height(it.sub);
        float left = float(spec_.margin[3]) + float(w_) - 4;
        if (left + kSubW > g.ow - 8) left = float(spec_.margin[3]) - kSubW + 4;   // no room right: open left
        float top = std::min(float(spec_.margin[0]) + y_[size_t(r)] - kInset, g.oh - menu::bottom_reserve - h - 8);
        child_ = std::make_unique<MenuLevel>(output(), std::max(8.f, left), std::max(8.f, top), kSubW, it.sub, this);
        child_row_ = r;
        child_->open();
        inval_row(r);
    }
    void activate(int r) {
        const MenuItem &it = items_[size_t(r)];
        if (!it.enabled || it.separator) return;
        if (!it.sub.empty()) { if (child_row_ != r) open_child(r); return; }
        // CM-07: close the whole chain first, then run the action
        std::function<void()> fn = it.fn;
        close_all();
        if (fn) Loop::get().defer(std::move(fn));
    }
};

void close_all() {
    if (!g_root) return;
    MenuLevel *dead = g_root.release();
    dead->close_child();
    dead->hide();
    Loop::get().defer([dead] { delete dead; });
}
} // namespace

namespace menu {
float bottom_reserve = 0;
void popup(Output *o, float x, float y, std::vector<MenuItem> items, bool above, int width) {
    close_all();
    if (items.empty()) return;
    if (!o && !Wl::get().outputs.empty()) o = Wl::get().outputs[0];
    Geo g = out_size(o);
    float h = rows_height(items);
    // CM-02: clamped 8 px inside the screen; above = the bottom edge at y
    float left = std::clamp(x, 8.f, std::max(8.f, g.ow - float(width) - 8));
    // S4: never over the bar / dock. A menu that does not fit below the click opens upwards from it instead.
    float bottom = g.oh - (above ? 0.f : bottom_reserve) - 8;   // above: bar menus, the caller puts y at the bar
    float top = above ? y - h : y;
    if (!above && top + h > bottom && y - h >= 8) top = y - h;
    top = std::clamp(top, 8.f, std::max(8.f, bottom - h));
    g_root = std::make_unique<MenuLevel>(o, left, top, width, std::move(items), nullptr);
    g_root->open();
}
void close() { close_all(); }
bool open() { return g_root != nullptr; }
}
} // namespace ds
