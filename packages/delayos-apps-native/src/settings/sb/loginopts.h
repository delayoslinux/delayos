// 하는 일: 로그인 옵션이에요. 내 암호 바꾸기, 자동 로그인 켜기/끄기, 화면 잠금(시간, 깨어날 때 잠그기)을 읽고 바꿔요.
// 부르는 곳: 설정 앱 LoginOptions.qml ("sb.loginopts.<함수>"), 파이썬 sb/loginopts.py 를 옮겼어요.
#pragma once
#include <string>

#include "sbkit.h"

namespace ds::settings::sb::loginopts {

Json state();
Json set_autologin(bool on);
Json set_lock(const std::string &key, const Json &value);     // value: bool for autolock/resume, a number for timeout/grace
// passwd on a pty for the own account; the passwords are never logged or returned
Json change_password(const std::string &cur, const std::string &nw);

} // namespace ds::settings::sb::loginopts
