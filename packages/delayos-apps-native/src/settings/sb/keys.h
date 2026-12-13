// 하는 일: 전역 단축키를 읽고 바꿔요 (sb/keys.py 를 옮김). kglobalaccel(D-Bus, busctl)에 묻고, 명령 단축키는 .desktop 파일로 만들어요.
// 부르는 곳: settings ShortcutEdit.qml 이 "sb.keys.<함수>" 로 불러요, sbcli (시험).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "sbkit.h"

namespace ds::settings::sb::keys {

// portable name of a Qt key int ("Meta+Shift+S"); "" when the key has no name (keys._name)
std::string key_name(int64_t code);
// Qt key int of a portable name; 0 = no key; *mod_only = true (and 0) for a modifier alone (keys._code -> None)
int64_t key_code(const std::string &name, bool *mod_only = nullptr);

Json name_of(int64_t code);                                    // {k, s}
Json list_all();                                               // {ok, items, cur, groups}
Json block(bool on, int64_t seq = 0);                          // {ok, on}
Json set_keys(const std::string &c, const std::string &a, const std::vector<int64_t> &keys, bool steal = false);
Json reset_all();                                              // {ok, n, relogin, changed}
Json add_command(const std::string &name, const std::string &cmd);
Json remove_command(const std::string &c);

} // namespace ds::settings::sb::keys
