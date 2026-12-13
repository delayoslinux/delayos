// 하는 일: 글꼴(종류·크기·부드럽게 그리기·힌팅·DPI)과 마우스 포인터 모양·크기를 읽고 바꿔요. sb/looks.py 를 옮겼어요 (kcm_fonts, kcm_cursortheme 창 대신).
// 부르는 곳: 설정 앱 pages/Fonts.qml, Cursors.qml ("sb.looks.<함수>").
#pragma once
#include <string>
#include "sbkit.h"

namespace ds::settings::sb::looks {

Json families();                                             // {all: [..], mono: [..]}, cached per process
Json fonts();
Json set_font(const std::string &role, const std::string &family, double size);
// value: a bool-ish for "antialias", a string for "subpixel" / "hinting"
Json set_render(const std::string &what, const Json &value);
Json set_dpi(long long dpi);
Json cursors();
Json set_cursor(const std::string &theme, long long size);

} // namespace ds::settings::sb::looks
