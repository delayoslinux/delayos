// 하는 일: ShellBus: delay-shell 명령이 보내는 org.delayos.Shell.Toggle/Show/Hide(s), Query(ss) 신호를 받아
//          팝업 등록부로 넘겨요 (예전 DelayShell/ShellListener.qml 과 같은 신호). 연결 자체는 core/dbus 에 있어요.
// 부르는 곳: core/main.cpp (init), D-Bus 를 쓰는 모듈 (notify, tray, media, power, game …).
#pragma once
#include "core/dbus.h"
#include <functional>
#include <string_view>

namespace ds::bus {
bool init();
// handlers for "delay-shell query <name> <text>" names that are not popups (perfmode, start-allapps)
void on_query(const char *name, std::function<void(std::string_view)> fn);
}
