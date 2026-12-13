// 하는 일: 기본 웹 브라우저와 시작 프로그램(자동 실행) 목록을 읽고 바꿔요. syskit/pkgs.py 의 defaults/set_browser/startup/set_startup 을 옮겼어요.
// 부르는 곳: 설정 앱 pages/DefaultApps.qml, Startup.qml ("pkgs.<함수>"), autostartadd.cpp (desktop_apps, ini_section).
#pragma once
#include <map>
#include <string>
#include <vector>
#include "sbkit.h"

namespace ds::settings::sb::defaultapps {

// pkgs._desktop: one menu app
struct App { std::string name, icon, exec, comment, file, id, categories, source; };
std::vector<App> desktop_apps();                              // pkgs._desktop_apps: APP_DIRS, the first id wins

// configparser.RawConfigParser(strict=False, interpolation=None, optionxform=str) view of one section of a file;
// false when the file cannot be read / decoded / parsed or has no such section (Python raised)
using Section = std::map<std::string, std::string, std::less<>>;
bool ini_section(const std::string &path, std::string_view section, Section &out);

Json defaults();
Json set_browser(const std::string &desktop_id);
Json startup();
Json set_startup(const std::string &fname, bool on);

} // namespace ds::settings::sb::defaultapps
