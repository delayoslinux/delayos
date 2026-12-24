// 하는 일: KDE 식 ini 설정 파일(~/.config/delayosrc, kdeglobals …)을 읽고 써요. 읽은 파일은 바뀔 때까지 기억해요.
// 부르는 곳: bar (고정 앱), theme, settings(S4), start(S2).
#pragma once
#include <map>
#include <string>
#include <vector>
namespace ds::config {
// file: name under ~/.config ("delayosrc") or an absolute path; "" when missing
std::string get(const std::string &file, const std::string &group, const std::string &key, const std::string &def = "");
bool get_bool(const std::string &file, const std::string &group, const std::string &key, bool def);
std::vector<std::string> get_list(const std::string &file, const std::string &group, const std::string &key);
// One metadata check per group read and at most one rename per update.
using Values = std::map<std::string, std::string>;
Values get_group(const std::string &file, const std::string &group);
bool set_many(const std::string &file, const std::string &group, const Values &changes);
bool set(const std::string &file, const std::string &group, const std::string &key, const std::string &value);
void forget(const std::string &file);   // re-read on next get (file watcher / settings changed)
}
