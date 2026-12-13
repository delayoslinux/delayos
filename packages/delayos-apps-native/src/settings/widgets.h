// 하는 일: 설정 페이지들이 같이 쓰는 작은 부품이에요: 펼침 카드(SExpander), 정보 한 줄(InfoLine), 카드 상자.
// 부르는 곳: pages/*.cpp (정보, 앱 지원, 업데이트, 배경, 색 …). 헤더만 있어요 (meson 목록을 건드리지 않게).
#pragma once
#include "page.h"
#include <cmath>
#include "core/loop.h"
#include "gfx/image.h"
#include "ui/theme.h"

namespace ds::settings {

// a card panel (Theme.card, rMd, 1 px rim) that follows light/dark at paint time
class CardBox : public ui::Box {
public:
    explicit CardBox(Dir d = Column, float spacing = 0) : ui::Box(d, spacing) {}
    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = theme::get();
        c.round(rect, theme::T::rMd, t.card());
        c.border(rect, theme::T::rMd, 1, t.dark ? Color::white(0.035f) : Color::rgb(0xE9E9EC));
        ui::Box::paint(c, dirty);
    }
};

// SExpander: a 58 px row header (click: open/close, ^/˅) and a card body 2 px under it; open by default
class Expander : public ui::Box {
public:
    ui::SettingsRow *head;
    CardBox *body;
    Expander(std::string title, std::string subtitle = {}, std::string icon = {}, bool open = true) : ui::Box(Column, 2) {
        bool g = sk::starts(icon, "g:");
        head = add<ui::SettingsRow>(std::move(title), std::move(subtitle), g ? icon.substr(2) : std::string());
        if (!g) head->icon = icon;
        head->expandable = true;
        head->expanded = open;
        body = add<CardBox>(Column, 8);
        body->padding(16);
        body->set_visible(open);
        head->clicked = [this] { set_open(!head->expanded); };
    }
    void set_open(bool o) { head->expanded = o; body->set_visible(o); head->update(); relayout(); }
};

// InfoLine (정보): key 140 px secondary, value wrapping, 48 px in from the card's left
inline ui::Label *info_line(ui::Box *parent, const std::string &k, const std::string &v = {}) {
    auto *r = parent->add<ui::Box>(ui::Box::Row, 12);
    r->pad[3] = 48;
    auto *a = r->add<ui::Label>(k, 13);
    a->tone = ui::Tone::Secondary;
    a->fixed_w = 140;
    auto *b = r->add<ui::Label>(v, 13);
    b->wrap = true;
    b->stretch = 1;
    return b;
}

} // namespace ds::settings

namespace ds::settings {
// SSpinner: 8 dots in a ring, the bright one going round (80 ms a step while visible)
class Spinner : public ui::Widget {
public:
    explicit Spinner(float size = 22) { fixed_w = fixed_h = size; halign = ui::Align::Center; }
    ~Spinner() override { if (timer_ >= 0) Loop::get().cancel(timer_); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        float cx = rect.x + rect.w / 2, cy = rect.y + rect.h / 2, rr = rect.w / 2 - 2.5f;
        for (int k = 0; k < 8; k++) {
            float a = float(k) * 0.785398f;
            int age = (step_ - k + 8) % 8;
            float d = 2.6f;
            c.round({cx + rr * std::cos(a) - d, cy + rr * std::sin(a) - d, 2 * d, 2 * d}, d, t.accent.with_alpha(1.f - age * 0.11f));
        }
        if (timer_ < 0) timer_ = Loop::get().after(80, [this] { timer_ = -1; step_ = (step_ + 1) % 8; if (visible) update(); });
    }
private:
    int step_ = 0, timer_ = -1;
};
} // namespace ds::settings

namespace ds::settings {
// SIcon with a tint (isMask): a theme icon name, an absolute path, or "g:<name>" (DelaySys line glyph file), drawn
// as a mask of `col` at x, y (logical px), size x size
inline void draw_tinted(Canvas &c, const std::string &name, float x, float y, float size, Color col) {
    std::string n = sk::starts(name, "g:") ? "/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/" + name.substr(2) + ".svg" : name;
    int px = int(std::lround(size * c.scale()));
    if (pixman_image_t *img = icon::get(n, px))
        c.mask(img, int(std::lround(x * c.scale())), int(std::lround(y * c.scale())), col);
}
} // namespace ds::settings
