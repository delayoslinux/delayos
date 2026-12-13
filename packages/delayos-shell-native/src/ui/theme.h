// 하는 일: 셸의 색, 둥글기, 글자 크기, 움직임 속도, 하드웨어 등급(tier)이에요. 값은 DelayUI/Theme.qml 과 같아요.
//          설정이 바뀌면 theme::reload() 후 theme::changed 를 내보내요 (S4 가 실시간 반영을 맡아요).
// 부르는 곳: 모든 모듈의 paint().
#pragma once
#include <string>
#include <string_view>
#include "core/signal.h"
#include "gfx/canvas.h"

namespace ds::theme {
struct T {
    bool dark = true;
    Color accent = Color::rgb(0x4D6BFE);
    std::string font = "Inter";
    std::string tier = "high";        // potato | low | mid | high (/run/delay/HwTier.qml)
    std::string perf_mode;            // PerfModeSync (game, saver, ...)
    bool software_render = false;     // /run/delay/SoftwareRender.qml exists
    float motion = 1.f;               // 0 = no animations (game mode, potato)
    bool lite() const { return software_render || tier == "potato" || perf_mode == "minimal" || perf_mode == "saver"; }
    int ms(int base) const { return int(base * motion + .5f); }
    // Theme.qml radii and font sizes
    static constexpr int rXs = 8, rSm = 12, rMd = 16, rLg = 22, rXl = 28;
    static constexpr int fsTiny = 11, fsSmall = 12, fsBody = 13, fsRow = 14, fsHeader = 14, fsTitle = 28, fsGreeting = 30;
    static constexpr int popMs = 120, closeMs = 90, islandMs = 280, fastMs = 140, pageMs = 180, listMs = 160,
                         toggleMs = 160, pressMs = 120, swapMs = 150, slideMs = 140, staggerMs = 18;
    // TH-01 / TH-02 palette tokens (DelayUI Theme.qml)
    Color windowBg() const { return dark ? Color::rgb(0x1C1C1F) : Color::rgb(0xF3F3F5); }
    Color card() const { return dark ? Color::rgb(0x2A2A2E) : Color::rgb(0xFFFFFF); }
    Color text1() const { return dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F); }
    Color text2() const { return dark ? Color::rgb(0xC2C2C8) : Color::rgb(0x5E5E66); }
    Color text3() const { return dark ? Color::rgb(0x8E8E95) : Color::rgb(0x85858C); }
    Color glassDark() const { return dark ? Color::rgb(0x202024) : Color::rgb(0xF3F3F5); }
    Color glassBar() const { return dark ? Color::rgb(0x1C1C1F) : Color::rgb(0xEEEEF1); }
    Color glassTile() const { return dark ? Color::white(.06f) : Color::white(.70f); }
    Color rim() const { return dark ? Color::white(.05f) : Color::black(.06f); }
    Color hoverSoft() const { return dark ? Color::white(.05f) : Color::black(.045f); }   // Theme.hover
    Color hoverStrong() const { return dark ? Color::white(.08f) : Color::black(.07f); }
    Color pressedSoft() const { return dark ? Color::white(.11f) : Color::black(.10f); } // Theme.pressed
    Color divider() const { return dark ? Color::white(.06f) : Color::black(.08f); }
    Color buttonBg() const { return dark ? Color::white(.08f) : Color::black(.06f); }
    Color popupBg() const { return dark ? Color::rgb(0x2B2B2F) : Color::rgb(0xFAFAFB); }
    Color popupRim() const { return dark ? Color::white(.09f) : Color::black(.10f); }
    // TH-03: accent derived colours
    Color accentSoft() const { return accent.with_alpha(.22f); }
    // DelayUI Theme.qml tokens for app windows (libdelayui)
    Color sidebar() const { return dark ? Color::rgb(0x1A1A1D) : Color::rgb(0xEEEEF1); }
    Color cardHover() const { return dark ? Color::rgb(0x323236) : Color::rgb(0xF5F5F7); }
    Color card2() const { return dark ? Color::rgb(0x37373C) : Color::rgb(0xE9E9EC); }
    Color field() const { return dark ? Color::rgb(0x2D2D31) : Color::rgb(0xFFFFFF); }
    Color fieldBorder() const { return dark ? Color::white(.08f) : Color::black(.12f); }
    Color fieldHoverBorder() const { return dark ? Color::white(.14f) : Color::black(.22f); }
    Color toggleOffTrack() const { return dark ? Color::rgb(0x3A3A3F) : Color::rgb(0xD6D6DB); }
    Color toggleOffKnob() const { return Color::rgb(0xA0A0A7); }
    Color sliderTrack() const { return dark ? Color::rgb(0x5A5A60) : Color::rgb(0xC2C2C8); }
    Color iconTile() const { return dark ? Color::rgb(0x303034) : Color::rgb(0xEAEAED); }
    Color pill() const { return dark ? Color::rgb(0x303034) : Color::rgb(0xE9E9EC); }
    Color key() const { return dark ? Color::rgb(0x2D2D31) : Color::rgb(0xFFFFFF); }
    Color keyHover() const { return dark ? Color::rgb(0x353539) : Color::rgb(0xF5F5F7); }
    Color buttonHover() const { return dark ? Color::white(.12f) : Color::black(.10f); }
    Color success() const { return Color::rgb(0x3FB27F); }
    Color danger() const { return Color::rgb(0xD93F3F); }
    Color dangerText() const { return Color::rgb(0xF7706B); }
    Color scrim() const { return Color::black(.45f); }
    Color accentBorder() const { return accent.with_alpha(.60f); }
    Color accentText() const {
        if (!dark) return accent;
        auto mix = [](uint8_t c) { return uint8_t(c + (255 - c) * .32f + .5f); };
        return {mix(accent.r), mix(accent.g), mix(accent.b), 255};
    }
    Color textOnAccent() const;
    // bar tiles (B-14) and glyphs on the bar (B-16)
    Color text() const { return dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1F1F23); }
    Color glyph() const { return dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1F1F23); }
    Color hover() const { return dark ? Color::white(.10f) : Color::black(.07f); }
    Color pressed() const { return dark ? Color::white(.16f) : Color::black(.12f); }
};
const T &get();
void reload();                         // re-read the files above + kdeglobals
// TH-11: low-memory mode (no warm popups): MemTotal < 3,100,000 kB, potato tier, or saver/minimal
bool low_memory();
// TH-12: Control Center and calendar stay built after closing only with MemTotal >= 7,600,000 kB and tier mid/high
bool big_memory();
// PW-02: the common popup surface: rounded glassDark fill, 1 px rim border, Delay Light along the top
void paint_popup(Canvas &c, float w, float h, float radius);
// TH-14 Delay Light: 1 px accent line at y, alpha 0 at both ends and 0.45 dark / 0.35 light in the middle (0.95
// when lit, plus three glow lines 3/7/12 px away on the `out` side: −1 above, +1 below), inset from both ends
void light_edge(Canvas &c, float x, float y, float w, float inset, float lit = 0, int out = -1);
// TH-20: the keyboard focus ring: accent 2 px, 3 px outside `r`, radius = control radius + 3; settle 0..1 grows
// it from 5 % larger (140 ms, the caller animates)
void focus_ring(Canvas &c, const Rect &r, float radius, float settle = 1.f);
// PerfModeSync (S4): sets perf_mode and re-derives motion; does not emit `changed` (the caller does)
void set_perf_mode(std::string_view m);
extern Signal<> changed;
// libdelayui apps: true = do not touch the desktop look when the colour scheme flips (only the shell does that)
extern bool app_mode;
// cubic ease-out used everywhere for 0..1 progress
inline float ease_out(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; float u = 1 - t; return 1 - u * u * u; }
// CSS cubic-bezier(x1, y1, x2, y2) at progress t (TH-06: easeOut (0.2, 0.8, 0.2, 1), easeSpring (0.3, 1.3, 0.55, 1))
inline float bezier(float x1, float y1, float x2, float y2, float t) {
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float lo = 0, hi = 1, u = t;
    for (int i = 0; i < 18; i++) {   // x(u) is monotonic for 0 <= x1, x2 <= 1: bisection, 18 steps < 1e-5
        float a = 1 - u, x = 3 * a * a * u * x1 + 3 * a * u * u * x2 + u * u * u;
        if (x < t) lo = u; else hi = u;
        u = (lo + hi) / 2;
    }
    float a = 1 - u;
    return 3 * a * a * u * y1 + 3 * a * u * u * y2 + u * u * u;
}
inline float ease_pop(float t) { return bezier(.2f, .8f, .2f, 1.f, t); }
// Qt OutBack with the given overshoot (NT-06 island: 0.9)
inline float out_back(float t, float s) { t = (t < 0 ? 0 : t > 1 ? 1 : t) - 1; return t * t * ((s + 1) * t + s) + 1; }
}
