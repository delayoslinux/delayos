// 하는 일: 셸 선 아이콘(Lucide 풍 24x24 경로, glyphs.js 와 같은 모양)을 크기/선 굵기별로 그려 캐시해요.
// 부르는 곳: bar, 상태 영역, 메뉴 (Glyph { name; size; stroke } 의 대신).
#pragma once
#include <string_view>
#include <pixman.h>

namespace ds::glyph {
// a8 mask of glyph `name` at size px (device pixels), stroke in 24-grid units (QML stroke:
// 1.5 default). Draw with Canvas::mask(m, x, y, colour). nullptr when the name is unknown.
pixman_image_t *mask(std::string_view name, int px, float stroke = 1.5f);
bool has(std::string_view name);
}
