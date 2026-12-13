// 하는 일: 이 PC의 사용자 계정 목록을 읽고, 계정 추가·유형·이름·암호·삭제를 맡아요 (sb/users.py 를 옮김).
// 부르는 곳: settings Users.qml 이 "sb.users.<함수>" 로 불러요 (SB_FN 표), sbcli (시험).
#pragma once
#include <string>

#include "sbkit.h"

namespace ds::settings::sb::users {

Json state();                                                   // {me, users, admins, live}
// every change: {ok} | {ok, warn:"homeleft"} | {ok:false, msg, cancelled}
Json add_user(const std::string &login, const std::string &real, bool admin, const std::string &password, bool nopass);
Json set_admin(const std::string &login, bool admin);
Json set_realname(const std::string &login, const std::string &real);
Json set_password(const std::string &login, const std::string &password);
Json delete_user(const std::string &login, bool remove_home);

} // namespace ds::settings::sb::users
