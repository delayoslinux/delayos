// 하는 일: Mac 앱 파일(.dmg/.pkg/.app/.zip/Mach-O)을 실행하지 않고 안만 읽어서 어떤 앱인지 알아내고 쓸 방법을 골라요.
//          파이썬 apps/macapps/macback.py 의 analyze / store_search / darling_* 를 그대로 옮겼어요 (같은 표, 같은 결과 모양).
// 부르는 곳: src/macapps/main.cpp (창과 --json).
#pragma once
#include <string>
#include <vector>
#include "syskit.h"

namespace ds::mac {
sk::Json analyze(const std::string &path);                 // never throws; never needs root; never runs the Mac code
sk::Json store_search(const std::string &name);            // {exact:[...], similar:[...]}
std::vector<std::string> darling_argv(const std::string &path, const std::string &kind);
std::vector<std::string> darling_install_argv();
std::string norm(const std::string &s);
} // namespace ds::mac
