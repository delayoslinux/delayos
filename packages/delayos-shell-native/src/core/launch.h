// 하는 일: 앱 실행. 데스크톱 ID(org.delayos.Files)로 .desktop 파일을 찾아 kioclient exec 로 실행해요
//          (예전 DelayShell/AppLaunch.qml, delay-shell launch 와 같은 길). 셸은 기다리지 않아요.
// 부르는 곳: bar(고정 앱), start/search(S2), 전원/설정 버튼.
#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace ds::launch {
std::string desktop_path(std::string_view id);              // "" when not installed
bool app(std::string_view desktop_id, const std::vector<std::string> &args = {});
bool run(const std::vector<std::string> &argv);              // detached, own session, no output
}
