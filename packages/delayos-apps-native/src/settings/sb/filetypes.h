// 하는 일: 파일 형식(MIME)별 기본 앱을 읽고 바꿔요 (~/.config/mimeapps.list) — 파이썬 sb/filetypes.py 를 옮겼어요.
// 부르는 곳: 설정 앱 FileTypes.qml 이 "sb.filetypes.<함수>" 로 불러요.
#pragma once
#include <string>

#include "sbkit.h"

namespace ds::settings::sb::filetypes {

Json list_types();                                               // {common, all, apps}
Json by_ext(const std::string &ext);                             // '.xyz' / 'xyz' -> item + names, or {}
Json set_default(const std::string &mime, const std::string &app_id);
Json query(const std::string &mime);                             // xdg-mime query default (a string)

} // namespace ds::settings::sb::filetypes
