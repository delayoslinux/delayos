// 하는 일: libdelayui 컨트롤 그리기와 입력 (ui/controls.h). 크기·색·움직임 값은 DelayUI 의 T*.qml 과 같아요.
// 부르는 곳: libdelayui 를 쓰는 앱.
#include "ui/controls.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "gfx/image.h"
#include "ui/theme.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <malloc.h>
#include "gfx/picture.h"
#include "gfx/text.h"
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds::ui {
using theme::T;

namespace {
const T &th() { return theme::get(); }
Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    auto m = [t](uint8_t x, uint8_t y) { return uint8_t(float(x) + (float(y) - float(x)) * t + .5f); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
// Qt.lighter / Qt.darker (HSV value scaled)
Color lighter(Color c, float f) {
    auto s = [f](uint8_t x) { return uint8_t(std::min(255.f, float(x) * f + .5f)); };
    return {s(c.r), s(c.g), s(c.b), c.a};
}
Color darker(Color c, float f) { return lighter(c, 1.f / f); }
float base(const TextLayout &l, const Rect &r) { return r.y + std::round((r.h - l.height()) / 2) + l.ascent(); }
bool activate_key(const KeyEvent &e) {
    return e.pressed && !e.repeat && (e.sym == XKB_KEY_space || e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter);
}
// SLight: the accent edge on top, and a soft glow around when lit
void slight(Canvas &c, const Rect &r, float radius, float lit, float op) {
    if (theme::get().lite()) return;
    theme::light_edge(c, r.x, r.y + .5f, r.w, radius * .8f, 0);
    if (lit <= 0) return;
    const float off[3] = {2, 4, 7}, al[3] = {.22f, .10f, .04f};
    for (int k = 0; k < 3; k++) {
        Rect o{r.x - off[k], r.y - off[k], r.w + 2 * off[k], r.h + 2 * off[k]};
        c.border(o, radius + off[k], 2, th().accent.with_alpha(al[k] * lit * op));
    }
}
} // namespace

Color tone_color(Tone t) {
    const T &x = th();
    switch (t) {
    case Tone::Primary: return x.text1();
    case Tone::Secondary: return x.text2();
    case Tone::Muted: return x.text3();
    case Tone::Accent: return x.accentText();
    case Tone::Danger: return x.dangerText();
    case Tone::OnAccent: return x.textOnAccent();
    }
    return x.text1();
}

void draw_glyph(Canvas &c, const std::string &name, float cx, float cy, float size, Color col, float stroke) {
    if (name.empty()) return;
    int px = int(std::lround(size * c.scale()));
    // TIcon: the stroke is `stroke` px at any size (path units: stroke * 24 / size)
    pixman_image_t *m = glyph::mask(name, px, stroke * 24.f / std::max(1.f, size), glyph::Set::UI);
    if (!m) m = icon::get(name, px);   // 0.3.0-8: a theme icon name (view-refresh) as a tinted mask, like SButton icon:
    if (m) c.mask(m, int(std::lround(cx * c.scale() - px / 2.f)), int(std::lround(cy * c.scale() - px / 2.f)), col);
}

namespace { struct DropAt { float at_x, at_y; Rect combo; }; std::unordered_map<const Menu *, DropAt> &g_drop_at = *new std::unordered_map<const Menu *, DropAt>; }
namespace { struct FileIcon { std::string key; pixman_image_t *img; }; std::vector<FileIcon> g_file_icons; }

void draw_icon(Canvas &c, const std::string &name, const Rect &r) {
    if (name.empty()) return;
    int px = int(std::lround(std::min(r.w, r.h) * c.scale()));
    pixman_image_t *img = name[0] == '/' ? nullptr : icon::get(name, px);
    if (img) { c.image(img, r.x, r.y); return; }
    if (name[0] == '/') {
        // a file: decoded at the drawn size, kept in a small LRU (path@px; a sidebar of SVGs, search tiles)
        auto &lru = g_file_icons;                 // most recent last
        constexpr size_t kMax = 48;
        std::string key = name + '@' + std::to_string(px);
        pixman_image_t *im = nullptr;
        bool hit = false;
        for (size_t i = 0; i < lru.size(); i++)
            if (lru[i].key == key) { FileIcon e = std::move(lru[i]); lru.erase(lru.begin() + long(i)); im = e.img; lru.push_back(std::move(e)); hit = true; break; }
        if (!hit) {
            im = icon::load_file(name.c_str(), px, px);   // nullptr is kept too: a missing file is not read again
            if (lru.size() >= kMax) { if (lru.front().img) pixman_image_unref(lru.front().img); lru.erase(lru.begin()); }
            lru.push_back({key, im});
        }
        if (im) c.image(im, r.x, r.y);
    }
}

// ---------------------------------------------------------------- Label
Label::Label(std::string text, float size, Weight w) {
    t_.str = std::move(text);
    t_.size = size;
    t_.weight = w;
}
void Label::set_text(const std::string &t) {
    if (t == t_.str) return;
    t_.str = t;
    block_w_ = -1;
    relayout();
    update();
}
Size Label::measure(float avail_w) {
    float s = scale();
    if (wrap && avail_w > 0) {
        if (block_w_ != avail_w || block_s_ != s) { block_.set(t_.str, t_.size, t_.weight, s, avail_w, max_lines); block_w_ = avail_w; block_s_ = s; }
        return {std::ceil(block_.width()), std::ceil(block_.height())};
    }
    const TextLayout &l = t_.at(s);
    return {std::ceil(l.width()), std::ceil(l.height() * 1.2f)};
}
void Label::paint(Canvas &c, const Rect &) {
    Color col = (color.a ? color : tone_color(tone)).with_alpha(op());
    float s = c.scale();
    if (wrap) {
        if (block_w_ != rect.w || block_s_ != s) { block_.set(t_.str, t_.size, t_.weight, s, rect.w, max_lines); block_w_ = rect.w; block_s_ = s; }
        float y = rect.y + std::max(0.f, (rect.h - block_.height()) / 2);
        if (text_align == Align::Start || text_align == Align::Fill) block_.draw(c, rect.x, y, col);
        else
            for (auto &l : block_.lines()) {
                float x = text_align == Align::Center ? rect.x + (rect.w - l.width()) / 2 : rect.x + rect.w - l.width();
                c.text(l, x, y + l.ascent(), col);
                y += block_.line_height();
            }
        return;
    }
    const TextLayout &l = t_.at(s, rect.w + .5f);
    float x = rect.x;
    if (text_align == Align::Center) x += std::round((rect.w - l.width()) / 2);
    else if (text_align == Align::End || (text_align == Align::Start && l.rtl() && false)) x += rect.w - l.width();
    c.text(l, x, base(l, rect), col);
}

// ---------------------------------------------------------------- Icon
Icon::Icon(std::string name, float sz) : size(sz), name_(std::move(name)) {}
void Icon::paint(Canvas &c, const Rect &) {
    float x = rect.x + (rect.w - size) / 2, y = rect.y + (rect.h - size) / 2;
    if (full_colour || (!name_.empty() && name_[0] == '/')) { draw_icon(c, name_, {std::round(x), std::round(y), size, size}); return; }
    draw_glyph(c, name_, rect.x + rect.w / 2, rect.y + rect.h / 2, size, (color.a ? color : tone_color(tone)).with_alpha(op()), stroke);
}

// ---------------------------------------------------------------- Button (TButton)
Button::Button(std::string text, std::function<void()> f) : clicked(std::move(f)) {
    t_.str = std::move(text);
    t_.size = T::fsBody;
    t_.weight = Weight::Medium;
}

Size Button::measure(float) {
    t_.size = font_size;
    t_.weight = semibold ? Weight::SemiBold : Weight::Medium;
    bool txt = !t_.str.empty();
    float w = txt ? 12 + (chevron ? 10 : 12) : 16;
    float content = 0;
    if (!glyph.empty()) content += 16;
    if (txt) { if (content > 0) content += 6; content += std::ceil(t_.at(scale()).width()); }
    if (chevron) content += 6 + 12;
    return {std::max(32.f, w + content), 32};
}

void Button::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    bool down = pressed() && hovered();
    float h = hov_.v();
    Color bg;
    switch (variant) {
    case Accent: bg = down ? darker(t.accent, 1.12f) : mix(t.accent, lighter(t.accent, 1.06f), h); break;
    default:
        if (checked) bg = mix(t.accentSoft(), t.accent.with_alpha(.28f), h);
        else if (variant == Subtle) bg = down ? t.keyHover() : mix(t.field(), t.cardHover(), h);
        else if (variant == Link) bg = Color{};   // text only
        else if (variant == Default || variant == Danger)
            bg = down ? t.pressedSoft() : mix(t.buttonBg(), t.buttonHover(), h);
        else bg = down ? t.pressedSoft() : t.hoverStrong().with_alpha(h);
    }
    float rad = radius < 0 ? rect.h / 2 : radius;
    if (bg.a) c.round(rect, rad, bg.with_alpha(o));
    if (variant == Subtle || focus_visible())
        c.border(rect, rad, 1, (focus_visible() ? t.accent : t.fieldBorder()).with_alpha(o));
    Color fg = variant == Accent ? t.textOnAccent() : variant == Danger ? t.dangerText() : (checked || variant == Link) ? t.accentText() : t.text1();
    if (variant == Link && (h > 0 || down)) fg = fg.with_alpha(down ? .7f : 1.f - .15f * h);
    fg = fg.with_alpha(o);
    // content row, centred
    float s = c.scale();
    bool txt = !t_.str.empty();
    float cw = 0;
    float tw = 0;
    if (!glyph.empty()) cw += 16;
    float pad_l = txt ? 12 : 8, pad_r = txt ? (chevron ? 10 : 12) : 8;
    if (txt) { if (cw > 0) cw += 6; tw = t_.at(s).width(); }
    float avail_t = rect.w - pad_l - pad_r - cw - (chevron ? 18 : 0);
    if (txt) cw += std::min(tw, std::max(0.f, avail_t));
    if (chevron) cw += 18;
    float x = std::round(rect.x + std::max(pad_l, (rect.w - cw) / 2));
    float cy = rect.y + rect.h / 2;
    if (!glyph.empty()) { draw_glyph(c, glyph, x + 8, cy, 16, fg); x += 16 + (txt ? 6 : 0); }
    if (txt) {
        const TextLayout &l = t_.at(s, tw > avail_t ? std::max(1.f, avail_t) : 0);
        c.text(l, x, base(l, rect), fg);
        x += l.width();
    }
    if (chevron) draw_glyph(c, "chevron-down", x + 6 + 6, cy, 12, t.text2().with_alpha(o));
}

bool Button::on_press(float, float, int b) { update(); return b == BTN_LEFT; }
void Button::on_click(float, float, int b) { if (b == BTN_LEFT) activate(); }
bool Button::on_key(const KeyEvent &e) {
    if (!activate_key(e)) return false;
    activate();
    return true;
}
void Button::activate() {
    if (checkable) { checked = !checked; update(); }
    if (clicked) clicked();
}

// ---------------------------------------------------------------- IconButton (TIconButton)
IconButton::IconButton(std::string g, std::function<void()> f, std::string t) : Button({}, std::move(f)) {
    glyph = std::move(g);
    tip = std::move(t);
    variant = Ghost;
}
void IconButton::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    bool down = pressed() && hovered();
    float h = hov_.v();
    Rect r{rect.x + (rect.w - box) / 2, rect.y + (rect.h - box) / 2, box, box};
    Color bg = checked ? mix(t.accentSoft(), t.accent.with_alpha(.28f), h)
             : danger_hover ? mix(Color{}, t.danger(), h)
             : down ? t.pressedSoft() : t.hoverStrong().with_alpha(h);
    if (bg.a) c.round(r, T::rSm, bg.with_alpha(o));
    if (focus_visible()) c.border(r, T::rSm, 1, t.accent.with_alpha(o));
    Color fg = checked ? t.accentText() : danger_hover && h > .5f ? Color::rgb(0xFFFFFF) : t.text2();
    draw_glyph(c, glyph, r.x + box / 2, r.y + box / 2, icon_size, fg.with_alpha(o));
}

// ---------------------------------------------------------------- Toggle (TToggle)
Toggle::Toggle(bool on, std::function<void(bool)> f) : changed(std::move(f)), on_(on), pos_(on ? 1.f : 0.f) {
    on_text = _("On");
    off_text = _("Off");
    lab_.size = T::fsSmall;
}
void Toggle::set_checked(bool on, bool animate) {
    if (on == on_) return;
    on_ = on;
    if (animate) pos_.go(this, on ? 1 : 0, T::toggleMs); else { pos_.set(on ? 1 : 0); update(); }
    relayout();
}
Size Toggle::measure(float) {
    if (!show_state) return {40, 24};
    lab_.str = !text.empty() ? text : on_ ? on_text : off_text;
    return {std::ceil(lab_.at(scale()).width()) + 10 + 40, 24};
}
void Toggle::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    float p = pos_.v();
    bool hov = hovered(), down = pressed() && hov;
    Rect tr{rect.x + rect.w - 40, rect.y + std::round((rect.h - 20) / 2), 40, 20};
    if (hov) c.round(tr, 10, t.hoverSoft().with_alpha(o));
    c.border(tr, 10, 1, (focus_visible() ? t.accent : t.toggleOffKnob()).with_alpha(o));
    // the accent track fades in (OutCubic, toggleMs)
    if (p > 0) c.round(tr, 10, (hov ? lighter(t.accent, 1.06f) : t.accent).with_alpha(o * p));
    float kh = hov && !down ? 15 : 14;
    float kw = down ? 17 : kh;
    // knob x follows the spring curve (easeSpring overshoots a little)
    float sp = theme::bezier(.3f, 1.3f, .55f, 1, p);
    float x0 = tr.x + 3, x1 = tr.x + tr.w - kw - 3;
    Rect k{x0 + (x1 - x0) * sp, tr.y + std::round((tr.h - kh) / 2), kw, kh};
    c.round(k, kh / 2, mix(t.text2(), Color::rgb(0xFFFFFF), p).with_alpha(o));
    if (show_state) {
        lab_.str = !text.empty() ? text : on_ ? on_text : off_text;
        const TextLayout &l = lab_.at(c.scale(), std::max(1.f, rect.w - 50));
        c.text(l, rect.x + rect.w - 50 - l.width(), base(l, rect), t.text1().with_alpha(o));
    }
}
void Toggle::on_click(float, float, int b) {
    if (b != BTN_LEFT) return;
    set_checked(!on_);
    if (changed) changed(on_);
}
bool Toggle::on_key(const KeyEvent &e) {
    if (!activate_key(e)) return false;
    set_checked(!on_);
    if (changed) changed(on_);
    return true;
}

// ---------------------------------------------------------------- CheckBox (TCheckBox)
CheckBox::CheckBox(std::string text, bool on, std::function<void(bool)> f) : changed(std::move(f)), on_(on) {
    t_.str = std::move(text);
    t_.size = T::fsBody;
}
Size CheckBox::measure(float) {
    float w = 18;
    if (!t_.str.empty()) w += 10 + std::ceil(t_.at(scale()).width());
    return {w, 28};
}
void CheckBox::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    Rect b{rect.x, rect.y + std::round((rect.h - 18) / 2), 18, 18};
    bool any = on_ || partial;
    if (any) c.round(b, T::rXs, t.accent.with_alpha(o));
    else {
        if (hovered()) c.round(b, T::rXs, t.hoverSoft().with_alpha(o));
        c.border(b, T::rXs, 1, (focus_visible() ? t.accent : t.toggleOffKnob()).with_alpha(o));
    }
    if (on_) draw_glyph(c, "check", b.x + 9, b.y + 9, 14, t.textOnAccent().with_alpha(o), 2);
    else if (partial) c.round({b.x + 4, b.y + 8, 10, 2}, 1, t.textOnAccent().with_alpha(o));
    if (focus_visible() && any) c.border({b.x - 2, b.y - 2, 22, 22}, T::rXs + 2, 1, t.accent.with_alpha(o));
    if (!t_.str.empty()) {
        const TextLayout &l = t_.at(c.scale(), std::max(1.f, rect.w - 28));
        c.text(l, rect.x + 28, base(l, rect), t.text1().with_alpha(o));
    }
}
void CheckBox::on_click(float, float, int b) {
    if (b != BTN_LEFT) return;
    on_ = !on_;
    partial = false;
    update();
    if (changed) changed(on_);
}
bool CheckBox::on_key(const KeyEvent &e) {
    if (!e.pressed || e.repeat || e.sym != XKB_KEY_space) return false;
    on_click(0, 0, BTN_LEFT);
    return true;
}

// ---------------------------------------------------------------- Slider (TSlider)
Slider::Slider(float f, float t, float v, std::function<void(float)> ch) : from(f), to(t), changed(std::move(ch)), v_(v) {}
void Slider::set_value(float v) {
    float lo = std::min(from, to), hi = std::max(from, to);
    v = std::clamp(v, lo, hi);
    if (step > 0) v = from + std::round((v - from) / step) * step;
    if (v == v_) return;
    v_ = v;
    update({rect.x - 30, rect.y - 40, rect.w + 60, rect.h + 40});
}
Size Slider::measure(float) { return {150, 24}; }
void Slider::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    float pad = 6;
    float aw = rect.w - 2 * pad;
    float pos = to != from ? (v_ - from) / (to - from) : 0;
    pos = std::clamp(pos, 0.f, 1.f);
    Rect tr{rect.x + pad, rect.y + std::round((rect.h - 3) / 2), aw, 3};
    c.round(tr, 1.5f, t.sliderTrack().with_alpha(o));
    if (pos > 0) c.round({tr.x, tr.y, aw * pos, 3}, 1.5f, t.accent.with_alpha(o));
    bool big = pressed() || hovered();
    float kw = big ? 14 : 12;
    Rect k{rect.x + pad + pos * (aw - kw), rect.y + std::round((rect.h - kw) / 2), kw, kw};
    c.round(k, kw / 2, darker(t.accent, 1.6f).with_alpha(o));
    c.round(k.inset(2), kw / 2 - 2, t.accent.with_alpha(o));
    if (focus_visible()) c.border({k.x - 3, k.y - 3, kw + 6, kw + 6}, kw / 2 + 3, 1, t.accent.with_alpha(o));
    float ba = bub_.v();
    if (ba > 0) {
        std::string s = !value_text.empty() ? value_text : format ? format(v_)
            : std::fabs(to - from) >= 10 ? std::to_string(int(std::lround(v_))) : std::to_string(int(std::lround(pos * 100))) + "%";
        TextLayout l;
        l.set(s, T::fsSmall, Weight::Normal, c.scale());
        float sc = .8f + .2f * theme::bezier(.3f, 1.3f, .55f, 1, ba);
        float bw = std::max(34.f, l.width() + 14) * sc, bh = 22 * sc;
        Rect b{k.x + kw / 2 - bw / 2, k.y - 6 - bh, bw, bh};
        c.round(b, bh / 2, (t.dark ? Color::rgb(0xE4E4E8) : Color::rgb(0x2D2D31)).with_alpha(o * ba));
        c.text(l, b.x + (bw - l.width()) / 2, base(l, b), (t.dark ? Color::rgb(0x14161C) : Color::rgb(0xF7F7F8)).with_alpha(o * ba));
    }
}
void Slider::from_x(float x) {
    float pad = 6, aw = rect.w - 2 * pad - 12;
    float p = aw > 0 ? (x - rect.x - pad - 6) / aw : 0;
    float old = v_;
    set_value(from + std::clamp(p, 0.f, 1.f) * (to - from));
    if (v_ != old && changed) changed(v_);
}
bool Slider::on_press(float x, float, int b) {
    if (b != BTN_LEFT) return false;
    bub_.go(this, 1, T::fastMs);
    from_x(x);
    return true;
}
void Slider::on_drag(float x, float) { from_x(x); }
void Slider::on_release(float, float, int) {
    bub_.go(this, 0, T::fastMs);
    update({rect.x - 30, rect.y - 40, rect.w + 60, rect.h + 40});
    if (released) released(v_);
}
bool Slider::on_scroll(float, float dy) {
    if (!has_focus() && !hovered()) return false;
    float st = step > 0 ? step : (to - from) / 20;
    float old = v_;
    set_value(v_ - (dy > 0 ? st : -st));
    if (v_ != old) { if (changed) changed(v_); if (released) released(v_); }
    return true;
}
bool Slider::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    float st = step > 0 ? step : (to - from) / 100;
    float old = v_;
    switch (e.sym) {
    case XKB_KEY_Left: case XKB_KEY_Down: set_value(v_ - st); break;
    case XKB_KEY_Right: case XKB_KEY_Up: set_value(v_ + st); break;
    case XKB_KEY_Page_Down: set_value(v_ - st * 10); break;
    case XKB_KEY_Page_Up: set_value(v_ + st * 10); break;
    case XKB_KEY_Home: set_value(from); break;
    case XKB_KEY_End: set_value(to); break;
    default: return false;
    }
    if (v_ != old) { if (changed) changed(v_); if (released) released(v_); }
    return true;
}

// ---------------------------------------------------------------- ProgressBar (TProgressBar)
void ProgressBar::set_value(float v) {
    v = std::clamp(v, 0.f, 1.f);
    if (v == v_) return;
    v_ = v;
    update();
}
void ProgressBar::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    Rect r{rect.x, rect.y + std::round((rect.h - thickness) / 2), rect.w, thickness};
    c.round(r, thickness / 2, t.sliderTrack().with_alpha(o));
    if (!indeterminate) {
        if (v_ > 0) c.round({r.x, r.y, r.w * v_, r.h}, thickness / 2, t.accent.with_alpha(o));
        return;
    }
    // a 30 % piece sliding across (1.2 s), driven by a looping Anim
    if (!a_.running()) {
        a_.set(0);
        a_.go(this, 1, int(1200 / std::max(.01f, theme::get().motion)));
    }
    float p = a_.v();
    float w = r.w * .3f;
    float x = r.x - w + (r.w + w) * p;
    float x0 = std::max(r.x, x), x1 = std::min(r.x + r.w, x + w);
    if (x1 > x0) c.round({x0, r.y, x1 - x0, r.h}, thickness / 2, t.accent.with_alpha(o));
}

// ---------------------------------------------------------------- Segmented (TSegmented)
Segmented::Segmented(std::vector<Item> items, int current, std::function<void(int)> f) : changed(std::move(f)), cur_(current) {
    set_items(std::move(items));
}
void Segmented::set_items(std::vector<Item> items) {
    items_ = std::move(items);
    texts_.assign(items_.size(), Text{});
    for (size_t i = 0; i < items_.size(); i++) { texts_[i].str = items_[i].text; texts_[i].size = T::fsBody; }
    relayout();
}
void Segmented::set_current(int i) {
    if (i == cur_ || i < 0 || i >= int(items_.size())) return;
    cur_ = i;
    relayout();
    update();
}
Size Segmented::measure(float) {
    float s = scale();
    float w = 6;
    xs_.clear();
    for (size_t i = 0; i < items_.size(); i++) {
        texts_[i].weight = int(i) == cur_ ? Weight::SemiBold : Weight::Normal;
        float cw = std::ceil(texts_[i].at(s).width()) + (items_[i].glyph.empty() ? 0 : 14 + (items_[i].text.empty() ? 0 : 6));
        float sw = segment_w > 0 ? segment_w : cw + 24;
        xs_.push_back(sw);
        w += sw + (i ? 2 : 0);
    }
    return {w, 32};
}
int Segmented::at(float x) const {
    float px = rect.x + 3;
    for (size_t i = 0; i < xs_.size(); i++) {
        if (x >= px && x < px + xs_[i]) return int(i);
        px += xs_[i] + 2;
    }
    return -1;
}
void Segmented::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    if (xs_.size() != items_.size()) measure(rect.w);
    c.round(rect, rect.h / 2, t.field().with_alpha(o));
    c.border(rect, rect.h / 2, 1, (focus_visible() ? t.accent : t.fieldBorder()).with_alpha(o));
    float x = rect.x + 3, h = rect.h - 6;
    float s = c.scale();
    for (size_t i = 0; i < items_.size(); i++) {
        bool sel = int(i) == cur_;
        Rect r{x, rect.y + 3, xs_[i], h};
        if (sel) c.round(r, h / 2, t.card2().with_alpha(o));
        else if (int(i) == hov_) c.round(r, h / 2, t.hoverSoft().with_alpha(o));
        texts_[i].weight = sel ? Weight::SemiBold : Weight::Normal;
        const TextLayout &l = texts_[i].at(s);
        float gw = items_[i].glyph.empty() ? 0 : 14 + (items_[i].text.empty() ? 0 : 6);
        float cw = gw + l.width();
        float cx = r.x + (r.w - cw) / 2;
        if (gw > 0) draw_glyph(c, items_[i].glyph, cx + 7, r.y + r.h / 2, 14, (sel ? t.accentText() : t.text2()).with_alpha(o));
        c.text(l, std::round(cx + gw), base(l, r), (sel ? t.text1() : t.text2()).with_alpha(o));
        x += xs_[i] + 2;
    }
}
void Segmented::on_move(float x, float) {
    int h = at(x);
    if (h != hov_) { hov_ = h; update(); }
}
void Segmented::on_click(float x, float, int b) {
    if (b != BTN_LEFT) return;
    int i = at(x);
    if (i < 0 || i == cur_) return;
    set_current(i);
    if (changed) changed(i);
}
bool Segmented::on_key(const KeyEvent &e) {
    if (!e.pressed) return false;
    int i = cur_;
    if (e.sym == XKB_KEY_Left) i--;
    else if (e.sym == XKB_KEY_Right) i++;
    else return false;
    if (i < 0 || i >= int(items_.size())) return true;
    set_current(i);
    if (changed) changed(i);
    return true;
}

// ---------------------------------------------------------------- Menu (TMenu / TMenuItem / TMenuSeparator)
Menu *Menu::popup(Window *w, float x, float y, std::vector<MenuItem> items, float min_w) {
    if (!w || items.empty()) return nullptr;
    auto *m = new Menu;
    m->items = std::move(items);
    m->min_w = min_w;
    m->at_x = x;
    m->at_y = y;
    w->push_overlay(m);
    return m;
}
Size Menu::measure(float) {
    float s = scale();
    texts_.assign(items.size(), Text{});
    keys_.assign(items.size(), Text{});
    float w = 0, h = 10;
    ys_.assign(items.size(), 0);
    for (size_t i = 0; i < items.size(); i++) {
        auto &it = items[i];
        ys_[i] = h - 5;
        if (it.separator) { h += 9; continue; }
        texts_[i].str = it.text; texts_[i].size = T::fsBody;
        keys_[i].str = it.shortcut; keys_[i].size = T::fsSmall;
        float iw = 20 + ((!it.glyph.empty() || it.checkable) ? 26 : 0) + std::ceil(texts_[i].at(s).width())
                 + (it.shortcut.empty() ? 0 : std::ceil(keys_[i].at(s).width()) + 28) + (it.sub.empty() ? 0 : 24);
        w = std::max(w, iw);
        h += 32;
    }
    content_h_ = h - 10;
    return {std::max(min_w, w + 10), h};
}
void Menu::position(const Rect &win) {
    Size s = preferred(this, win.w);
    float x = at_x, y = at_y;
    float h = std::min(s.h, win.h - 8);
    if (max_h > 0) h = std::min(h, max_h);
    auto da = g_drop_at.find(this);
    if (da != g_drop_at.end() && (da->second.at_x != at_x || da->second.at_y != at_y)) { g_drop_at.erase(da); da = g_drop_at.end(); }
    if (da != g_drop_at.end()) {
        // a dropdown list stays attached to its combo: below it, else above it, else on the side with more
        // room (scrolling); a list wider than a combo in the right half ends at the combo's right edge
        const Rect &a = da->second.combo;
        float below = win.h - 4 - (a.y + a.h + 4), above = a.y - 4 - 4;
        if (h <= below || below >= above) { h = std::min(h, std::max(below, 64.f)); y = a.y + a.h + 4; }
        else { h = std::min(h, above); y = a.y - 4 - h; }
        if (s.w > a.w && a.x + a.w / 2 > win.w / 2) x = a.x + a.w - s.w;
        if (x + s.w > win.w - 4) x = win.w - 4 - s.w;
    } else {
        if (x + s.w > win.w - 4) x = parent_menu ? parent_menu->rect.x - s.w + 4 : win.w - 4 - s.w;
        if (y + h > win.h - 4) y = std::max(4.f, win.h - 4 - h);
    }
    rect = {std::round(std::max(4.f, x)), std::round(std::max(4.f, y)), s.w, h};
    scroll_ = std::clamp(scroll_, 0.f, std::max(0.f, content_h_ - view_h()));
    if (!placed_) {
        placed_ = true;
        for (size_t i = 0; i < items.size(); i++)
            if (items[i].checkable && items[i].checked) { reveal(int(i), true); hot_ = int(i); break; }
    }
}
void Menu::reveal(int i, bool centre) {
    if (i < 0 || i >= int(ys_.size())) return;
    float top = ys_[size_t(i)], vh = view_h(), max = std::max(0.f, content_h_ - vh);
    if (centre) scroll_ = top - (vh - 32) / 2;
    else if (top < scroll_) scroll_ = top;
    else if (top + 32 > scroll_ + vh) scroll_ = top + 32 - vh;
    scroll_ = std::clamp(scroll_, 0.f, max);
    update();
}
bool Menu::on_scroll(float, float dy) {
    float max = std::max(0.f, content_h_ - view_h());
    if (max <= 0) return true;
    float n = std::clamp(scroll_ + dy * 3, 0.f, max);
    if (n != scroll_) {
        scroll_ = n;
        if (child) { child->dismiss(); child = nullptr; }
        hot_ = at(window() ? window()->mouse_y() : -1);
        update();
    }
    return true;
}
int Menu::at(float y) const {
    if (y < rect.y + 5 || y >= rect.y + rect.h - 5) return -1;
    float py = rect.y + 5 - scroll_;
    for (size_t i = 0; i < items.size(); i++) {
        float h = items[i].separator ? 9 : 32;
        if (y >= py && y < py + h) return items[i].separator ? -1 : int(i);
        py += h;
    }
    return -1;
}
void Menu::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    float shift = (1 - o) * 4;
    Rect r{rect.x, rect.y - shift, rect.w, rect.h};
    if (!t.lite()) c.round({r.x, r.y + 3, r.w, r.h + 3}, T::rMd + 2, Color::black(.18f * o));
    c.round(r, T::rMd, t.popupBg().with_alpha(o));
    c.border(r, T::rMd, 1, t.popupRim().with_alpha(o));
    slight(c, r, T::rMd, 0, o);
    float y = r.y + 5 - scroll_;
    float s = c.scale();
    if (texts_.size() != items.size()) measure(rect.w);
    bool clip = content_h_ > view_h() + .5f;
    if (clip) c.push_clip({r.x, r.y + 5, r.w, r.h - 10});
    for (size_t i = 0; i < items.size(); i++) {
        auto &it = items[i];
        if (clip && (y + 32 < r.y || y > r.y + r.h)) { y += it.separator ? 9 : 32; continue; }
        if (it.separator) { c.fill({r.x + 6, y + 4, r.w - 12, 1}, t.divider().with_alpha(o)); y += 9; continue; }
        float io = o * (it.enabled ? 1 : .4f);
        Rect row{r.x + 5, y, r.w - 10, 32};
        if ((int(i) == hot_ || (child && child->parent_menu == this && child->at_y == y - 5)) && it.enabled)
            c.round(row, T::rSm, t.hoverStrong().with_alpha(o));
        float x = row.x + 10;
        bool lead = !it.glyph.empty() || it.checkable;
        if (!it.glyph.empty())
            draw_glyph(c, it.glyph, x + 8, row.y + 16, 16, (it.danger ? t.dangerText() : it.checkable ? t.accentText() : t.text2()).with_alpha(io));
        else if (it.checkable && it.checked) draw_glyph(c, "check", x + 8, row.y + 16, 16, t.accentText().with_alpha(io));
        if (lead) x += 26;
        float right = row.x + row.w - 10;
        if (!it.sub.empty()) { draw_glyph(c, "chevron-right", row.x + row.w - 8 - 7, row.y + 16, 14, t.text2().with_alpha(io)); right -= 20; }
        if (!it.shortcut.empty()) {
            const TextLayout &k = keys_[i].at(s);
            c.text(k, row.x + row.w - 8 - (it.sub.empty() ? 0 : 20) - k.width(), base(k, row), t.text3().with_alpha(io));
            right -= k.width() + 16;
        }
        const TextLayout &l = texts_[i].at(s, std::max(1.f, right - x));
        c.text(l, x, base(l, row), (it.danger ? t.dangerText() : t.text1()).with_alpha(io));
        y += 32;
    }
    if (clip) {
        c.pop_clip();
        // the thin TScrollBar look (Scroll): 3 px, text colour .3, inside the right edge
        float vh = r.h - 10, bh = std::max(24.f, vh * vh / content_h_);
        float by = r.y + 5 + (vh - bh) * (scroll_ / std::max(1.f, content_h_ - vh));
        c.round({r.x + r.w - 6, by, 3, bh}, 1.5f, t.text1().with_alpha(.3f * o));
    }
}
void Menu::on_move(float, float y) {
    int h = at(y);
    if (h == hot_) return;
    hot_ = h;
    update();
    if (h >= 0 && !items[size_t(h)].sub.empty() && items[size_t(h)].enabled) open_sub(h);
    else if (child) { child->dismiss(); child = nullptr; }
}
void Menu::open_sub(int i) {
    if (child) { child->dismiss(); child = nullptr; }
    Window *w = window();
    if (!w) return;
    float y = rect.y + 5 - scroll_;
    for (int k = 0; k < i; k++) y += items[size_t(k)].separator ? 9 : 32;
    auto *m = new Menu;
    m->items = items[size_t(i)].sub;
    m->parent_menu = this;
    m->at_x = rect.x + rect.w - 4;
    m->at_y = y - 5;
    child = m;
    m->closed = [this, m] { if (child == m) child = nullptr; };
    w->push_overlay(m);
}
void Menu::run(int i) {
    if (i < 0) return;
    auto &it = items[size_t(i)];
    if (!it.enabled || it.separator) return;
    if (!it.sub.empty()) { open_sub(i); return; }
    auto fn = it.fn;
    // close the whole menu chain first, then run (the action may open a dialog)
    Menu *root = this;
    while (root->parent_menu) root = root->parent_menu;
    for (Menu *m = root; m; m = m->child) m->dismiss();
    if (fn) Loop::get().defer(fn);
}
void Menu::on_click(float, float y, int b) {
    if (b == BTN_LEFT || b == BTN_RIGHT) run(at(y));
}
bool Menu::key(const KeyEvent &e) {
    if (!e.pressed) return false;
    int n = int(items.size());
    auto next = [&](int from, int d) {
        for (int k = 0, i = from; k < n; k++) {
            i = (i + d + n) % n;
            if (!items[size_t(i)].separator && items[size_t(i)].enabled) return i;
        }
        return -1;
    };
    switch (e.sym) {
    case XKB_KEY_Escape:
        dismiss();
        if (parent_menu) parent_menu->child = nullptr;
        return true;
    case XKB_KEY_Left:
        if (parent_menu) { dismiss(); parent_menu->child = nullptr; }
        return true;
    case XKB_KEY_Down: hot_ = next(hot_ < 0 ? -1 : hot_, 1); reveal(hot_); update(); return true;
    case XKB_KEY_Up: hot_ = next(hot_ < 0 ? 0 : hot_, -1); reveal(hot_); update(); return true;
    case XKB_KEY_Home: hot_ = next(-1, 1); reveal(hot_); return true;
    case XKB_KEY_End: hot_ = next(0, -1); reveal(hot_); return true;
    case XKB_KEY_Page_Down: case XKB_KEY_Page_Up: {
        int d = e.sym == XKB_KEY_Page_Down ? 1 : -1, steps = std::max(1, int(view_h() / 32) - 1);
        for (int k = 0; k < steps; k++) { int nx = next(hot_ < 0 ? (d > 0 ? -1 : 0) : hot_, d); if (nx < 0 || (d > 0 ? nx < hot_ : nx > hot_)) break; hot_ = nx; }
        reveal(hot_);
        return true;
    }
    case XKB_KEY_Right:
        if (hot_ >= 0 && !items[size_t(hot_)].sub.empty()) open_sub(hot_);
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space: run(hot_); return true;
    default: return true;   // a menu takes the keyboard while it is open
    }
}
void Menu::dismiss() {
    g_drop_at.erase(this);
    if (child) { child->dismiss(); child = nullptr; }
    Overlay::dismiss();
}

// ---------------------------------------------------------------- Dropdown (TDropdown)
Dropdown::Dropdown(std::vector<std::string> items, int current, std::function<void(int)> f)
    : changed(std::move(f)), items_(std::move(items)), cur_(current) {
    clicked = [this] {
        Window *w = window();
        if (!w || items_.empty()) return;
        std::vector<MenuItem> mi;
        for (size_t i = 0; i < items_.size(); i++) {
            MenuItem m;
            m.text = items_[i];
            m.checkable = true;
            m.checked = int(i) == cur_;
            int k = int(i);
            m.fn = [this, k] { if (k != cur_) { set_current(k); if (changed) changed(k); } };
            mi.push_back(std::move(m));
        }
        auto *m = new Menu;   // (not Menu::popup: max_h must be set before it is placed)
        m->items = std::move(mi);
        m->min_w = std::max(rect.w, 160.f);
        m->at_x = rect.x;
        m->at_y = rect.y + rect.h + 4;
        m->max_h = 360;
        g_drop_at[m] = {m->at_x, m->at_y, rect};
        w->push_overlay(m);
    };
}
void Dropdown::set_items(std::vector<std::string> items) {
    items_ = std::move(items);
    if (cur_ >= int(items_.size())) cur_ = int(items_.size()) - 1;
    update();
}
void Dropdown::set_current(int i) {
    if (i < 0 || i >= int(items_.size())) return;
    cur_ = i;
    update();
}
Size Dropdown::measure(float) { return {163, flat ? 30.f : 32.f}; }
void Dropdown::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    bool down = pressed() && hovered();
    bool hov = hovered();
    bool open = false;
    if (Window *w = window()) open = !w->overlays().empty() && has_focus();
    Color bg = flat ? (hov || down ? t.hoverStrong() : Color{}) : down ? t.keyHover() : hov ? t.cardHover() : t.field();
    if (bg.a) c.round(rect, T::rSm, bg.with_alpha(o));
    if (!flat) c.border(rect, T::rSm, 1, (focus_visible() || open ? t.accent : t.fieldBorder()).with_alpha(o));
    float x = rect.x + (glyph.empty() ? 10 : 32);
    if (!glyph.empty()) draw_glyph(c, glyph, rect.x + 10 + 7, rect.y + rect.h / 2, 14, t.text2().with_alpha(o));
    if (cur_ >= 0 && cur_ < int(items_.size())) {
        t_.str = items_[size_t(cur_)];
        t_.size = 13;
        t_.weight = Weight::Normal;
        const TextLayout &l = t_.at(c.scale(), std::max(1.f, rect.x + rect.w - 30 - x));
        c.text(l, x, base(l, rect), t.text1().with_alpha(o));
    }
    draw_glyph(c, "chevron-down", rect.x + rect.w - 22 + 6.5f, rect.y + rect.h / 2, 13, t.text2().with_alpha(o));
}

// ---------------------------------------------------------------- Dialog (TDialog)
Dialog *Dialog::open(Window *w, std::string title, std::string text, std::vector<std::string> buttons,
                     std::function<void(int)> done, int accent, int cancel, Widget *extra) {
    if (!w) return nullptr;
    auto *d = new Dialog;
    d->modal = true;
    d->done_ = std::move(done);
    d->cancel_ = cancel < 0 ? int(buttons.size()) - 1 : cancel;
    d->title_ = d->add<Label>(std::move(title), 15, Weight::SemiBold);
    d->title_->wrap = true;
    d->text_ = d->add<Label>(std::move(text), T::fsBody);
    d->text_->tone = Tone::Secondary;
    d->text_->wrap = true;
    d->text_->visible = !d->text_->text().empty();
    if (extra) d->extra_ = d->adopt(extra);
    d->buttons_ = static_cast<Box *>(d->adopt(row(8)));
    d->buttons_->add<Spacer>(0, 1);
    // one order in every app: Cancel on the left, the accent (the action) on the right; the indices stay
    std::vector<int> ord;
    if (d->cancel_ >= 0 && d->cancel_ < int(buttons.size()) && buttons.size() > 1) ord.push_back(d->cancel_);
    for (int i = 0; i < int(buttons.size()); i++) if (i != d->cancel_ && i != accent) ord.push_back(i);
    if (accent >= 0 && accent < int(buttons.size()) && accent != d->cancel_) ord.push_back(accent);
    if (ord.size() != buttons.size()) { ord.clear(); for (int i = 0; i < int(buttons.size()); i++) ord.push_back(i); }
    Button *focus = nullptr;
    for (int i : ord) {
        auto *b = d->buttons_->add<Button>(buttons[size_t(i)]);
        b->min_w = 84;
        b->variant = i == accent ? Button::Accent : Button::Default;
        if (i == accent) focus = b;
        int k = i;
        b->clicked = [d, k] { d->finish(k); };
    }
    w->push_overlay(d);
    // the accent button has the focus (Enter), like the QML dialog
    if (focus) w->set_focus(focus, false);
    return d;
}
Size Dialog::measure(float avail_w) {
    float w = std::min(width, avail_w);
    float iw = w - 44;
    float h = 20 + 22;
    int n = 0;
    for (auto *k : kids_) {
        if (!k->visible) continue;
        h += preferred(k, iw).h;
        n++;
    }
    h += 10 * float(std::max(0, n - 1)) + 8;
    return {w, h};
}
void Dialog::position(const Rect &win) {
    Size s = measure(std::min(width, win.w - 32));
    rect = {std::round((win.w - s.w) / 2), std::round((win.h - s.h) / 2), s.w, s.h};
}
void Dialog::arrange() {
    float iw = rect.w - 44;
    float y = rect.y + 20;
    for (auto *k : kids_) {
        if (!k->visible) continue;
        if (k == buttons_) y += 8;
        float h = preferred(k, iw).h;
        k->place({rect.x + 22, y, iw, h});
        y += h + 10;
    }
}
void Dialog::paint(Canvas &c, const Rect &dirty) {
    const T &t = th();
    float o = op();
    float sc = .96f + .04f * o;
    Rect r{rect.x + rect.w * (1 - sc) / 2, rect.y + rect.h * (1 - sc) / 2, rect.w * sc, rect.h * sc};
    if (!t.lite()) c.round({r.x, r.y + 6, r.w, r.h + 4}, T::rXl + 4, Color::black(.22f * o));
    c.round(r, T::rXl, t.popupBg().with_alpha(o));
    c.border(r, T::rXl, 1, t.popupRim().with_alpha(o));
    slight(c, r, T::rXl, 0, o);
    paint_children(c, dirty);
}
Widget *Dialog::hit(float x, float y) {
    if (Widget *h = Overlay::hit(x, y)) return h;
    return this;   // the scrim: everything outside the card belongs to the dialog
}
bool Dialog::key(const KeyEvent &e) {
    if (!e.pressed) return true;
    if (e.sym == XKB_KEY_Escape) { finish(cancel_); return true; }
    return true;
}
void Dialog::finish(int i) {
    if (closing) return;
    auto d = std::move(done_);
    dismiss();
    if (d) Loop::get().defer([d, i] { d(i); });
}

// ---------------------------------------------------------------- TabStrip (TTabStrip)
float TabStrip::tab_w() const {
    return std::max(72.f, std::min(tab_max_w, (rect.w - 48) / float(std::max<size_t>(1, tabs.size()))));
}
int TabStrip::at(float x) const {
    float tw = tab_w();
    float px = x - rect.x - 6;
    if (px < 0) return -1;
    int i = int(px / (tw + 2));
    if (i >= int(tabs.size()) || px - float(i) * (tw + 2) > tw) return -1;
    return i;
}
Rect TabStrip::close_rect(int i) const {
    float tw = tab_w();
    float x = rect.x + 6 + float(i) * (tw + 2);
    return {x + tw - 6 - 22, rect.y + 2 + (rect.h - 4 - 22) / 2, 22, 22};
}
Rect TabStrip::add_rect() const {
    float tw = tab_w();
    float x = rect.x + 6 + float(tabs.size()) * (tw + 2) + 4;
    return {x, rect.y + 2 + (rect.h - 4 - 32) / 2, 32, 32};
}
void TabStrip::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    float tw = tab_w();
    float s = c.scale();
    if (texts_.size() != tabs.size()) {
        texts_.assign(tabs.size(), Text{});
        for (size_t i = 0; i < tabs.size(); i++) { texts_[i].str = tabs[i].title; texts_[i].size = T::fsBody; }
    }
    for (size_t i = 0; i < tabs.size(); i++) {
        bool act = int(i) == current;
        Rect r{rect.x + 6 + float(i) * (tw + 2), rect.y + 2, tw, rect.h - 4};
        // the active tab joins the page below (its bottom corners run under the strip edge)
        if (act) { c.push_clip({r.x, r.y, r.w, r.h}); c.round({r.x, r.y, r.w, r.h + 8}, T::rSm, t.cardHover().with_alpha(o)); c.pop_clip(); c.round({r.x + 10, r.y, r.w - 20, 2.f}, 1.f, t.accent.with_alpha(o)); }   // accent bar: the active tab also reads in light mode
        else if (int(i) == hov_) { c.push_clip({r.x, r.y, r.w, r.h}); c.round({r.x, r.y, r.w, r.h + 8}, T::rSm, t.hoverSoft().with_alpha(o)); c.pop_clip(); }
        Color fg = (act ? t.text1() : t.text2()).with_alpha(o);
        if (!tabs[i].icon.empty()) draw_icon(c, tabs[i].icon, {r.x + 10, r.y + (r.h - 14) / 2, 14, 14});
        else if (!tabs[i].glyph.empty()) draw_glyph(c, tabs[i].glyph, r.x + 17, r.y + r.h / 2, 14, fg);
        const TextLayout &l = texts_[i].at(s, std::max(1.f, r.w - 32 - 30));
        c.text(l, r.x + 32, base(l, r), fg);
        Rect cr = close_rect(int(i));
        bool show_close = act || int(i) == hov_;
        if (tabs[i].dirty && !(show_close && hot_x_ == int(i)))
            c.round({cr.x + 7.5f, cr.y + 7.5f, 7, 7}, 3.5f, t.text2().with_alpha(o));
        else if (show_close) {
            if (hot_x_ == int(i)) c.round(cr, T::rSm, t.hoverStrong().with_alpha(o));
            draw_glyph(c, "x", cr.x + 11, cr.y + 11, 14, t.text2().with_alpha(o));
        }
    }
    if (show_add) {
        Rect a = add_rect();
        if (hot_x_ == -2) c.round(a, T::rSm, t.hoverStrong().with_alpha(o));
        draw_glyph(c, "plus", a.x + 16, a.y + 16, 16, t.text2().with_alpha(o));
    }
}
void TabStrip::on_move(float x, float y) {
    int h = at(x);
    int hx = -1;
    if (h >= 0 && close_rect(h).contains(x, y)) hx = h;
    if (show_add && add_rect().contains(x, y)) hx = -2;
    if (h != hov_ || hx != hot_x_) { hov_ = h; hot_x_ = hx; update(); }
}
bool TabStrip::on_press(float x, float y, int b) {
    drag_ = -1;
    if (b == BTN_MIDDLE) return at(x) >= 0;
    if (b != BTN_LEFT) return false;
    int i = at(x);
    if (i >= 0 && !close_rect(i).contains(x, y)) {
        if (i != current) { current = i; update(); if (activated) activated(i); }
        drag_ = i;
    }
    return true;
}
void TabStrip::on_drag(float x, float) {
    if (drag_ < 0 || !move_requested) return;
    float tw = tab_w();
    int to = std::clamp(int(std::floor((x - rect.x - 6) / (tw + 2))), 0, int(tabs.size()) - 1);
    if (to != drag_) {
        move_requested(drag_, to);
        drag_ = to;
        texts_.clear();
        update();
    }
}
void TabStrip::on_click(float x, float y, int b) {
    int i = at(x);
    if (b == BTN_MIDDLE) { if (i >= 0 && close_requested) close_requested(i); return; }
    if (b != BTN_LEFT) return;
    if (i >= 0 && close_rect(i).contains(x, y)) { if (close_requested) close_requested(i); return; }
    if (show_add && add_rect().contains(x, y) && add_requested) add_requested();
}

// ---------------------------------------------------------------- NavItem (TNavItem)
NavItem::NavItem(std::string text, std::string glyph, std::function<void()> f) : clicked(std::move(f)), glyph_(std::move(glyph)) {
    t_.str = std::move(text);
    t_.size = T::fsBody;
    b_.size = T::fsSmall;
}
Size NavItem::measure(float) { return {200, settings_style ? 40.f : 32.f}; }
void NavItem::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    bool down = pressed() && hovered();
    Color bg = selected ? (settings_style ? t.card2() : t.accentSoft()) : down ? t.pressedSoft() : hovered() ? t.hoverSoft() : Color{};
    if (bg.a) c.round(rect, T::rSm, bg.with_alpha(o));
    if (focus_visible()) c.border(rect, T::rSm, 1, t.accent.with_alpha(o));
    if (selected) {
        float bh = settings_style ? 16 : std::min(16.f, rect.h - 12);
        c.round({rect.x, rect.y + (rect.h - bh) / 2, 3, bh}, 1.5f, t.accent.with_alpha(o));
    }
    float x = rect.x + 10;
    float box = icon_tile ? 28 : icon_size;     // the room the icon takes on the line
    if (icon_tile && (!icon.empty() || !glyph_.empty())) {
        Rect tr{x, std::round(rect.y + (rect.h - 28) / 2), 28, 28};
        c.round(tr, 12, (t.dark ? Color::rgb(0x2C2F37) : Color::rgb(0xFFFFFF)).with_alpha(o));
        c.border(tr, 12, 1, (t.dark ? Color::white(.06f) : Color::black(.08f)).with_alpha(o));
    }
    if (!icon.empty()) { draw_icon(c, icon, {x + (box - icon_size) / 2, rect.y + (rect.h - icon_size) / 2, icon_size, icon_size}); x += box + 10; }
    else if (!glyph_.empty()) { draw_glyph(c, glyph_, x + box / 2, rect.y + rect.h / 2, icon_size, t.text2().with_alpha(o)); x += box + 10; }
    if (collapsed) return;
    float right = rect.x + rect.w - 10;
    if (!badge.empty()) {
        b_.str = badge;
        const TextLayout &bl = b_.at(c.scale());
        c.text(bl, right - bl.width(), base(bl, rect), t.text3().with_alpha(o));
        right -= bl.width() + 8;
    }
    t_.weight = selected && settings_style ? Weight::SemiBold : Weight::Normal;
    const TextLayout &l = t_.at(c.scale(), std::max(1.f, right - x));
    c.text(l, x, base(l, rect), t.text1().with_alpha(o));
}
bool NavItem::on_key(const KeyEvent &e) {
    if (!activate_key(e)) return false;
    if (clicked) clicked();
    return true;
}

// ---------------------------------------------------------------- SectionHeader / PageTitle
SectionHeader::SectionHeader(std::string text, std::string glyph, bool small) : glyph_(std::move(glyph)), small_(small) {
    t_.str = std::move(text);
    t_.size = small ? T::fsSmall - 1 : T::fsBody;
    t_.weight = small ? Weight::Medium : Weight::SemiBold;
}
Size SectionHeader::measure(float) {
    const TextLayout &l = t_.at(scale());
    float rh = std::max(glyph_.empty() ? 0.f : 15.f, std::ceil(l.height() * 1.2f));
    return {std::ceil(l.width()) + (glyph_.empty() ? 0 : 22), (small_ ? 10 : 16) + rh + (small_ ? 4 : 8)};
}
void SectionHeader::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    const TextLayout &l = t_.at(c.scale(), rect.w);
    float top = rect.y + (small_ ? 10 : 16);
    float rh = std::max(glyph_.empty() ? 0.f : 15.f, std::ceil(l.height() * 1.2f));
    Rect r{rect.x, top, rect.w, rh};
    float x = rect.x;
    if (!glyph_.empty()) { draw_glyph(c, glyph_, x + 7.5f, top + rh / 2, 15, t.text2().with_alpha(o)); x += 22; }
    c.text(l, x, base(l, r), (small_ ? t.text3() : t.text1()).with_alpha(o));
}

PageTitle::PageTitle(std::vector<std::string> path) : path_(std::move(path)) {}
void PageTitle::build() const {
    auto *self = const_cast<PageTitle *>(this);
    if (texts_.size() == path_.size() * 2) return;
    self->texts_.clear();
    for (size_t i = 0; i < path_.size(); i++) {
        Text a; a.str = path_[i]; a.size = size; a.weight = Weight::SemiBold;
        self->texts_.push_back(a);
        Text sep; sep.str = "\xE2\x80\xBA"; sep.size = size; sep.weight = Weight::SemiBold;
        self->texts_.push_back(sep);
    }
}
Size PageTitle::measure(float) {
    build();
    float s = scale();
    float w = 0, h = 0;
    for (size_t i = 0; i + 1 < texts_.size(); i++) {
        const TextLayout &l = texts_[i].at(s);
        w += std::ceil(l.width()) + 10;
        h = std::max(h, std::ceil(l.height() * 1.2f));
    }
    return {w, h};
}
void PageTitle::paint(Canvas &c, const Rect &) {
    const T &t = th();
    float o = op();
    build();
    float s = c.scale();
    float x = rect.x;
    xs_.clear();
    for (size_t i = 0; i < path_.size(); i++) {
        bool last = i + 1 == path_.size();
        const TextLayout &l = texts_[i * 2].at(s, last ? std::max(1.f, rect.x + rect.w - x) : 0);
        xs_.push_back(x);
        c.text(l, x, base(l, rect), (last || int(i) == hov_ ? t.text1() : t.text2()).with_alpha(o));
        x += l.width() + 10;
        if (!last) {
            const TextLayout &sp = texts_[i * 2 + 1].at(s);
            c.text(sp, x, base(sp, rect), t.text3().with_alpha(o));
            x += sp.width() + 10;
        }
        xs_.push_back(x);
    }
}
void PageTitle::on_move(float x, float) {
    int h = -1;
    for (size_t i = 0; i + 1 < path_.size() && 2 * i + 1 < xs_.size(); i++)
        if (x >= xs_[2 * i] && x < xs_[2 * i] + texts_[2 * i].at(scale()).width()) h = int(i);
    if (h != hov_) { hov_ = h; update(); }
}
void PageTitle::on_click(float x, float y, int b) {
    on_move(x, y);
    if (b == BTN_LEFT && hov_ >= 0 && crumb_clicked) crumb_clicked(hov_);
}

// ---------------------------------------------------------------- Card (TCard)
void Card::paint(Canvas &c, const Rect &dirty) {
    const T &t = th();
    float o = op();
    float l = light_.v();
    bool lit = selected || l > 0;
    Color bg = selected ? t.cardHover() : mix(t.card(), t.cardHover(), (hoverable || clickable) ? l : 0);
    c.round(rect, T::rMd, bg.with_alpha(o));
    if (selected) c.border(rect, T::rMd, 1, t.accentBorder().with_alpha(o));
    slight(c, rect, T::rMd, lit ? (selected ? .7f : l) : 0, o);
    paint_children(c, dirty);
}
void Card::on_click(float, float, int b) {
    if (b == BTN_LEFT && clicked) clicked();
    else if (b == BTN_RIGHT && right_clicked) right_clicked();
}

// ---------------------------------------------------------------- SettingsRow (TRow)
SettingsRow::SettingsRow(std::string title, std::string subtitle, std::string glyph) : glyph_(std::move(glyph)) {
    title_.str = std::move(title);
    title_.size = T::fsBody;
    sub_.str = std::move(subtitle);
    sub_.size = T::fsSmall;
}
void SettingsRow::set_control(Widget *w) {
    if (control_) remove(control_);
    control_ = w ? adopt(w) : nullptr;
}
// 0.3.0-7: card + wrapped subtitle, kept here so SettingsRow keeps its size (ABI 0.3)
namespace {
struct RowX {
    bool card = false;
    int lines = 1;
    TextBlock blk;                  // subtitle at paint scale
    Text flat; std::string flat_src;   // one-line subtitle with its line breaks as spaces
    std::string key; float kw = -1, ks = 0;
    const TextBlock &sub(const Text &t, float s, float w) {
        if (key != t.str || kw != w || ks != s) { blk.set(t.str, t.size, t.weight, s, w, lines); key = t.str; kw = w; ks = s; }
        return blk;
    }
};
std::unordered_map<const SettingsRow *, RowX> &g_rowx = *new std::unordered_map<const SettingsRow *, RowX>;   // never destroyed (exit order)
}
SettingsRow::~SettingsRow() { g_rowx.erase(this); }
void SettingsRow::set_card(bool on) { g_rowx[this].card = on; update(); }
bool SettingsRow::card() const { auto it = g_rowx.find(this); return it != g_rowx.end() && it->second.card; }
void SettingsRow::set_subtitle_lines(int n) { g_rowx[this].lines = std::max(1, n); relayout(); }
int SettingsRow::subtitle_lines() const { auto it = g_rowx.find(this); return it == g_rowx.end() ? 1 : it->second.lines; }

Size SettingsRow::measure(float avail_w) {
    auto it = g_rowx.find(this);
    if (it == g_rowx.end() || it->second.lines <= 1 || sub_.str.empty()) return {600, 58};
    float w = avail_w > 0 ? avail_w : 600;
    bool tile = !glyph_.empty() || !icon.empty() || !tile_icon.empty();
    float left = tile ? 14 + 30 + 14 : 16;
    float right = 12;
    if (control_ && control_->visible) right = preferred(control_, w / 2).w + 16 + 12;
    else if (chevron || expandable) right = 16 + 15 + 10;
    TextBlock b;
    b.set(sub_.str, sub_.size, sub_.weight, 1, std::max(1.f, w - left - right), it->second.lines);
    float h = title_.at(1).height() + 2 + b.height();
    return {600, std::max(58.f, std::ceil(h + 18))};
}
void SettingsRow::arrange() {
    if (!control_) return;
    Size s = preferred(control_, rect.w / 2);
    float right = rect.x + rect.w - ((chevron || expandable) ? 10 + 15 + 16 : 16);
    control_->place({std::round(right - s.w), std::round(rect.y + (rect.h - s.h) / 2), s.w, s.h});
}
void SettingsRow::highlight() {
    flash_.set(1);
    update();
    if (flash_timer_ >= 0) Loop::get().cancel(flash_timer_);
    flash_timer_ = Loop::get().after(900, [this] { flash_timer_ = -1; flash_.go(this, 0, 600); });
}
void SettingsRow::paint(Canvas &c, const Rect &dirty) {
    const T &t = th();
    float o = op();
    float l = light_.v();
    auto rx = g_rowx.find(this);
    RowX *X = rx == g_rowx.end() ? nullptr : &rx->second;
    if (X && X->card) {   // SRow: Theme.card, cardHover when clickable, hairline border
        c.round(rect, T::rMd, mix(t.card(), t.cardHover(), l).with_alpha(o));
        c.border(rect, T::rMd, 1, (t.dark ? Color::white(.035f) : Color::rgb(0xE9E9EC)).with_alpha(o));
    } else if (l > 0) c.round(rect, T::rMd, t.hoverSoft().with_alpha(o * l));
    float x = rect.x;
    bool tile = !glyph_.empty() || !icon.empty() || !tile_icon.empty();
    if (tile) {
        Rect tr{rect.x + 14, std::round(rect.y + (rect.h - 30) / 2), 30, 30};
        if (!icon.empty()) draw_icon(c, icon, tr);
        else {
            // STile: the tile with a faint rim in dark, the glyph or the theme icon (SIcon isMask) tinted on it
            c.round(tr, T::rSm, t.iconTile().with_alpha(o));
            if (t.dark) c.border(tr, T::rSm, 1, Color::white(.045f).with_alpha(o));
            Color tint = (t.dark ? Color::rgb(0xC9CCD3) : Color::rgb(0x4A4F59)).with_alpha(o);
            int px = int(std::lround(16 * c.scale()));
            pixman_image_t *m = tile_icon.empty() ? nullptr : icon::get(tile_icon, px);
            if (m) c.mask(m, int(std::lround((tr.x + 7) * c.scale())), int(std::lround((tr.y + 7) * c.scale())), tint);
            else if (!glyph_.empty()) draw_glyph(c, glyph_, tr.x + 15, tr.y + 15, 16, t.text2().with_alpha(o));
            else draw_glyph(c, tile_icon, tr.x + 15, tr.y + 15, 16, tint);   // no theme icon: a line glyph of that name
        }
        x = tr.x + 30 + 14;
    } else x += 16;
    float right = rect.x + rect.w - 12;
    if (control_ && control_->visible) right = control_->rect.x - 12;
    if (chevron || expandable) {
        draw_glyph(c, expandable ? (expanded ? "chevron-up" : "chevron-down") : "chevron-right",
                   rect.x + rect.w - 16 - 7.5f, rect.y + rect.h / 2, 15, t.text2().with_alpha(o));
        if (!control_) right = rect.x + rect.w - 16 - 15 - 10;
    }
    float s = c.scale();
    const TextLayout &tl = title_.at(s, std::max(1.f, right - x));
    if (sub_.str.empty()) c.text(tl, x, base(tl, rect), t.text1().with_alpha(o));
    else {
        if (X && X->lines > 1) {
            const TextBlock &b = X->sub(sub_, s, std::max(1.f, right - x));
            float h = tl.height() + 2 + b.height();
            float y = rect.y + std::round((rect.h - h) / 2);
            c.text(tl, x, y + tl.ascent(), t.text1().with_alpha(o));
            b.draw(c, x, y + tl.height() + 2, t.text2().with_alpha(o));
        } else {
        const Text *st = &sub_;
        if (sub_.str.find('\n') != std::string::npos) {   // one line: "\n" as a space, not a box
            RowX &r = g_rowx[this];
            if (r.flat_src != sub_.str) { r.flat_src = sub_.str; r.flat.size = sub_.size; r.flat.weight = sub_.weight; r.flat.str = sub_.str; std::replace(r.flat.str.begin(), r.flat.str.end(), '\n', ' '); }
            st = &r.flat;
        }
        const TextLayout &sl = st->at(s, std::max(1.f, right - x));
        float h = tl.height() + 2 + sl.height();
        float y = rect.y + std::round((rect.h - h) / 2);
        c.text(tl, x, y + tl.ascent(), t.text1().with_alpha(o));
        c.text(sl, x, y + tl.height() + 2 + sl.ascent(), t.text2().with_alpha(o));
        }
    }
    float f = flash_.v();
    if (f > 0) c.border(rect, T::rMd, 1, t.accent.with_alpha(o * f));
    if (focus_visible()) c.border(rect, T::rMd, 1, t.accent.with_alpha(o));
    paint_children(c, dirty);
}
bool SettingsRow::on_key(const KeyEvent &e) {
    if (!activate_key(e) || !(chevron || expandable)) return false;
    if (clicked) clicked();
    return true;
}

void Separator::paint(Canvas &c, const Rect &) {
    c.fill({rect.x, rect.y + std::floor((rect.h - 1) / 2), rect.w, 1}, th().divider().with_alpha(op()));
}

void draw_row_bg(Canvas &c, const Rect &r, const ListView::RowState &st, float radius) {
    const T &t = th();
    if (st.selected) c.round(r, radius, t.accentSoft());
    else if (st.hovered) c.round(r, radius, t.hoverSoft());
    if (st.focused) c.border(r, radius, 1, t.accent);
}

} // namespace ds::ui

// ---------------------------------------------------------------- 0.3.0-11: idle trim
namespace ds::ui {
void trim_caches() {
    text::trim();                                  // rasterised glyphs (drawn again on the next paint)
    icon::trim(); icon::trim();                    // theme icons (twice: the first pass only clears "used")
    picture::trim(); picture::trim();
    for (auto &e : g_file_icons) if (e.img) pixman_image_unref(e.img);
    g_file_icons.clear();
    malloc_trim(0);                                // hand the freed heap back to the kernel
}
} // namespace ds::ui
