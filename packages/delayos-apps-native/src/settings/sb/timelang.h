// 하는 일: 표준 시간대, 자동 시간 맞춤, 표시 언어, 자판 배열, 지역 형식을 읽고 바꿔요 (파이썬 sb/timelang.py 를 옮겼어요).
// 부르는 곳: 설정 앱 시간 및 언어 화면 (Time.qml, "sb.timelang.<함수>"), regionfmt.cpp (언어 목록·로캘 도우미).
#pragma once
#include <string>
#include <vector>

#include "sbkit.h"

namespace ds::settings::sb::timelang {

Json state();
Json timezones();
Json set_timezone(const std::string &tz);
Json set_ntp(bool on);
Json set_lang(const std::string &loc);
Json set_layouts(const Json &lst);                 // array of layout ids
Json set_hangul(bool on);                          // Korean typing: the hangul entry of the fcitx5 profile
Json set_time(const std::string &date, const std::string &hm);
Json formats();
Json set_formats(const std::string &loc);

// shared with regionfmt (Python: from .timelang import _generated, _norm, _sys_lang, _table)
std::vector<std::vector<std::string>> table();     // languages.conf lines: locale|layouts|variants|im|name
std::string norm(std::string loc);                 // ja_JP.utf8 -> ja_JP.UTF-8
std::string sys_lang();                            // LANG of /etc/locale.conf
std::string sys_cat(const std::string &key);       // an LC_* line of /etc/locale.conf, normalised ("" = none)
std::vector<std::string> generated();              // UTF-8 locales of `locale -a`, normalised

} // namespace ds::settings::sb::timelang
