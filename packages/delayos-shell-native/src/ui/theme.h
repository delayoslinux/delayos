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
    static constexpr int popMs = 120, closeMs = 90, fastMs = 140, pressMs = 120, slideMs = 140;
    Color text() const { return dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1F1F23); }
    Color glyph() const { return dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1F1F23); }
    Color hover() const { return dark ? Color::white(.10f) : Color::black(.07f); }
    Color pressed() const { return dark ? Color::white(.16f) : Color::black(.12f); }
};
const T &get();
void reload();                         // re-read the files above + kdeglobals
// PerfModeSync (S4): sets perf_mode and re-derives motion; does not emit `changed` (the caller does)
void set_perf_mode(std::string_view m);
extern Signal<> changed;
// cubic ease-out used everywhere for 0..1 progress
inline float ease_out(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; float u = 1 - t; return 1 - u * u * u; }
}
