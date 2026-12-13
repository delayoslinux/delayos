// 하는 일: 셸 선 아이콘(Lucide 풍 24x24 경로)을 크기/선 굵기별로 그려 캐시해요.
//          두 모음: glyphs.js(org/delayos/shell, 바/상태 영역) 와 icons.js(DelayShell, 팝업: 시작/검색/전원 …).
// 부르는 곳: bar, 상태 영역, 메뉴, 팝업 (Glyph { name; size; stroke } / Icon { name } 의 대신).
#pragma once
#include <string_view>
#include <pixman.h>

namespace ds::glyph {
// which table: Auto = glyphs.js first, then icons.js; Icons = icons.js first (popups), then glyphs.js
enum class Set { Auto, Glyphs, Icons, UI };   // UI: DelayUI/icons.js (apps; TIcon), then the others
// a8 mask of glyph `name` at size px (device pixels), stroke in 24-grid units (QML stroke:
// 1.5 default). Draw with Canvas::mask(m, x, y, colour). nullptr when the name is unknown.
// icons.js parts: s stroked, f filled, fs/ff the same at 45 % alpha (the "faded" half of an icon).
pixman_image_t *mask(std::string_view name, int px, float stroke = 1.5f, Set set = Set::Auto);
bool has(std::string_view name, Set set = Set::Auto);
}
