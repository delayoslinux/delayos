// 하는 일: 툴팁 표면(ui/tooltip.h). Overlay 층, 키보드·입력 없음, 다른 표면의 예약 영역을 무시(여백 = 화면 가장자리 기준).
#include "ui/tooltip.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include "gfx/text.h"
#include "ui/surface.h"
#include "ui/theme.h"

namespace ds {
namespace {

constexpr float kPadX = 10, kH = 28;

class Tip : public Surface {
public:
    explicit Tip(Output *o) : Surface([o] {
        LayerSpec s;
        s.layer = LayerSpec::Overlay;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
        s.width = 40;
        s.height = int(kH);
        s.exclusive = -1;
        s.ns = "delayos-tooltip";
        s.output = o;
        s.shadow = true;
        s.blur = true;
        return s;
    }()) {}
    std::string text;
    TextLayout label;
    void resized() override { label.set(text, theme::T::fsSmall, Weight::Normal, scale()); }   // B-27: fsSmall 12
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        Rect all{0, 0, float(w_), float(h_)};
        c.round(all, theme::T::rSm, t.dark ? Color::rgb(0x202024, .97f) : Color::rgb(0xF6F6F8, .97f));
        c.border(all, theme::T::rSm, 1, t.dark ? Color::white(.08f) : Color::black(.08f));
        c.text(label, (float(w_) - label.width()) / 2, float(h_) / 2 + label.ascent() / 2 - 1.5f, t.text1());   // #F7F7F8 / #1B1B1F
    }
};

Tip *g_tip = nullptr;   // never freed: no Wayland calls from static destructors at exit

} // namespace

void tooltip::show(Output *o, const std::string &text, float right, float bottom) {
    if (text.empty()) { hide(); return; }
    if (g_tip && g_tip->output() != o) { delete g_tip; g_tip = nullptr; }
    if (!g_tip) g_tip = new Tip(o);
    Tip &t = *g_tip;
    float s = o && o->scale > 0 ? float(o->scale) : 1.f;
    TextLayout m;
    m.set(text, theme::T::fsSmall, Weight::Normal, s);
    int w = int(std::ceil(m.width() + 2 * kPadX));
    // keep 4 px from the screen's right edge (the tray end of the bar)
    int r = std::max(4, int(std::lround(right - w / 2.f)));
    bool same = t.visible() && t.text == text;
    t.text = text;
    t.set_size(w, int(kH));
    t.set_margin(0, r, int(std::lround(bottom)), 0);
    t.resized();
    if (same) return;
    t.invalidate();
    t.show();
}

void tooltip::hide() {
    if (g_tip) g_tip->hide();
}

} // namespace ds
