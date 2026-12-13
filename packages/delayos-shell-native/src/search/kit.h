// 하는 일: S2 팝업(시작, 검색, Win+X, 클립보드/이모지, 모든 앱)이 같이 쓰는 작은 부품이에요.
//          DelayUI/Theme.qml 의 색 이름(text1, accentSoft …), 짧은 움직임(트윈), 팝업 바탕 그리기, 선 아이콘 그리기.
// 부르는 곳: src/start/*, src/search/*.
#pragma once
#include <cstdint>
#include <string_view>
#include "core/i18n.h"
#include "core/loop.h"
#include "gfx/canvas.h"
#include "gfx/text.h"
#include "ui/theme.h"

namespace ds { class Surface; }

namespace ds::kit {
// a translation with a context (msgctxt): "Recommended" is 추천 in Start but 권장 in the control centre, and the
// modules share one catalogue. key = "ctx\004English" as gettext stores it; English when untranslated.
inline const char *tr_ctx(const char *key, const char *en) {
    const char *t = dgettext("delay-shell-native", key);
    return t == key ? en : t;
}

// Theme.qml tokens (TH-01..03) that the S1 theme does not carry
struct Pal {
    bool dark;
    Color accent, accentSoft, accentText, text1, text2, text3, glass, rim, hover, hoverStrong, pressed, divider, buttonBg,
        answerTile;
};
const Pal &pal();            // recomputed when theme::changed fires

// one number moving from a to b over d ms (OutCubic / easeOut); ms() == 0 jumps at once
struct Tween {
    float a = 0, b = 0;
    uint64_t t0 = 0;
    int d = 0;
    void set(float v) { a = b = v; d = 0; }
    void go(float to, int ms, float from_now = -1.f, int delay_ms = 0) {
        a = from_now >= 0 ? from_now : value();
        b = to;
        t0 = Loop::now_us() + uint64_t(delay_ms) * 1000;
        d = ms;
        if (ms <= 0) a = b;
    }
    bool running() const { return d > 0 && Loop::now_us() < t0 + uint64_t(d) * 1000; }
    float value() const {
        if (d <= 0) return b;
        uint64_t now = Loop::now_us();
        if (now <= t0) return a;
        float t = float(now - t0) / (float(d) * 1000.f);
        if (t >= 1.f) return b;
        return a + (b - a) * theme::ease_out(t);
    }
};

// popup surface (PW-02): rounded rect in glassDark, 1 px rim, Delay Light top edge
void frame(Canvas &c, float w, float h, float radius);
// a line glyph centred in r (logical), colour c; size logical px
void glyph(Canvas &c, std::string_view name, float cx, float cy, float size, Color col, float stroke = 1.5f);
// app icon (name or path) centred at cx, cy, logical size; falls back to application-x-executable
void icon(Canvas &c, std::string_view name, float cx, float cy, float size, float alpha = 1.f);
// text vertically centred on cy
inline void text_mid(Canvas &c, const TextLayout &t, float x, float cy, Color col) {
    c.text(t, x, cy + (t.ascent() - t.descent()) / 2.f, col);
}
// keyboard focus ring (TH-20): 2 px accent, 3 px outside r
void focus_ring(Canvas &c, const Rect &r, float radius);
// TextLayout cache helper: rebuild only when something changed
inline void set_text(TextLayout &t, std::string_view s, float size, Weight w, float scale, float maxw = 0) {
    if (!t.same(s, size, w, scale, maxw)) t.set(s, size, w, scale, maxw);
}
// clipboard: copy UTF-8 text (data-control when the compositor has it, else wl-copy)
void copy_text(std::string_view s);
// first letter of a UTF-8 string, upper-cased when ASCII
std::string_view utf8_first(std::string_view s);
size_t utf8_prev(std::string_view s, size_t i);
size_t utf8_next(std::string_view s, size_t i);
uint32_t utf8_decode(std::string_view s, size_t &i);
void utf8_append(std::string &out, uint32_t cp);
// case-folded copy (ASCII + Latin-1 + Cyrillic/Greek basics), for substring matching
std::string fold(std::string_view s);

} // namespace ds::kit

namespace ds::kit {
// logical size of the screen a surface is on (the output it asked for, else the first one)
struct Size { float w, h; };
Size screen_of(const Surface &s);
}

namespace ds::kit {
// draw only inside box (logical) for the lifetime of this object; the frame's dirty rect is restored after
class ClipScope {
public:
    ClipScope(Canvas &c, const Rect &box, const Rect &dirty);
    ~ClipScope();
    bool empty() const { return empty_; }
private:
    Canvas &c_;
    Rect dirty_;
    bool empty_;
};
// text cut in the middle with "…" to fit max_w (ST-18 recommended names)
void set_text_mid(TextLayout &t, std::string_view s, float size, Weight w, float scale, float max_w);
}

namespace ds::kit {
// app icon decoded once at `size` and drawn scaled by k about its centre (press/hover scale)
void icon_scaled(Canvas &c, std::string_view name, float cx, float cy, float size, float k, float alpha = 1.f);
}

#include "core/log.h"
namespace ds::kit {
// DELAY_SHELL_PERF=1: prints "s2 <what> N us" for the scope (search, paint) next to S1's "perf commit" lines
struct Prof {
    const char *what;
    uint64_t t0;
    explicit Prof(const char *w) : what(w), t0(g_perf ? Loop::now_us() : 0) {}
    ~Prof() { if (g_perf) std::fprintf(stderr, "s2 %s %llu us\n", what, (unsigned long long)(Loop::now_us() - t0)); }
};
}

namespace ds::kit {
// last size/margins a popup asked for: place() runs again from resized() once the real output is known
// (the first place() before mapping only knows the first output) and changes nothing when equal
struct Placed {
    int v[6] = {-1, -1, -1, -1, -1, -1};
    bool changed(int w, int h, int t, int r, int b, int l) {
        int n[6] = {w, h, t, r, b, l};
        bool c = false;
        for (int i = 0; i < 6; i++) if (n[i] != v[i]) { v[i] = n[i]; c = true; }
        return c;
    }
};
}
