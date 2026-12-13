// 하는 일: 지금 로그인한 사람의 이름, 사진, 관리자 여부를 읽고 이름과 사진을 바꿔요 (파이썬 sb/accounts.py 를 옮겼어요).
// 부르는 곳: 설정 앱 main.qml(창을 열 때 "sb.accounts.me")과 Accounts.qml.
#pragma once
#include <string>

#include "sbkit.h"

namespace ds::settings::sb::accounts {

Json me();
Json set_avatar(const std::string &path);
Json set_realname(const std::string &name);

} // namespace ds::settings::sb::accounts
