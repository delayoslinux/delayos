// 하는 일: 겉모습 설정(라이트/다크, 강조색, 배경 화면, 독/작업 표시줄, 모든 앱 보기, 애니메이션 속도)을 읽고 바꿔요. sb/appearance.py 를 옮겼어요.
// 부르는 곳: 설정 앱 components/Appearance.qml, pages/Personalisation·Background·Colours·Accessibility ("sb.appearance.<함수>"), delay-shell-layout sync-look (reapply_scheme).
#pragma once
#include <string>
#include "sbkit.h"

namespace ds::settings::sb::appearance {

Json state();
std::string motion_level();                                  // "on" | "fast" | "off"
Json set_motion(const Json &level);
Json reapply_scheme();
Json set_accent(const std::string &hexcol, const std::string &name = "");
Json set_mode(const std::string &mode);
Json wallpapers();
std::string current_wallpaper();
Json set_wallpaper(const std::string &path);
Json set_layout(const std::string &layout);
Json set_autohide(bool on);
std::string allapps_style();                                 // "list" | "grid"
Json set_allapps(const Json &style);
std::string read_accent();                                   // syskit.read_accent: "#RRGGBB" or ""

} // namespace ds::settings::sb::appearance
