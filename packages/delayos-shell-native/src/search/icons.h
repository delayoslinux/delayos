// 하는 일: 팝업 선 아이콘 마스크 (icons.cpp 참고).
// 부르는 곳: search/kit.cpp.
#pragma once
#include <string_view>
#include <pixman.h>
namespace ds::kit {
// a8 mask, device px; stroke in screen px like Glyph.qml's `stroke` (1.5 default)
pixman_image_t *icon_mask(std::string_view name, int px, float stroke = 1.5f);
void icon_trim();   // all popups of S2 closed for a while
}
