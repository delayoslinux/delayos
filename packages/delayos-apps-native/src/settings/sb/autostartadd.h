// 하는 일: 시작 프로그램에 앱(.desktop 복사)이나 스크립트(Exec=<스크립트> 새 .desktop)를 넣고, 이 페이지가 넣은 것(X-DelayOS-Added=true)을 보여 주고 빼요. sb/autostartadd.py 를 옮겼어요.
// 부르는 곳: 설정 앱 pages/StartupAdd.qml ("sb.autostartadd.<함수>").
#pragma once
#include <string>
#include "sbkit.h"

namespace ds::settings::sb::autostartadd {

Json apps();
Json add_app(const std::string &src);
Json add_script(const std::string &path);
Json added();
Json remove(const std::string &fname);

} // namespace ds::settings::sb::autostartadd
