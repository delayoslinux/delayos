// 하는 일: 세션 D-Bus(sd-bus)를 이벤트 루프에 붙여요. 모든 호출은 비동기예요 (루프를 막지 않음).
//          ShellBus: delay-shell 명령이 보내는 org.delayos.Shell.Toggle/Show/Hide(s), Query(ss) 신호를 받아
//          팝업 등록부로 넘겨요 (예전 DelayShell/ShellListener.qml 과 같은 신호).
// 부르는 곳: core/main.cpp (init), D-Bus 를 쓰는 모듈 (notify, tray, media, power, game …).
#pragma once
#include <functional>
#include <string_view>
#include <systemd/sd-bus.h>

namespace ds::bus {
bool init();
sd_bus *session();           // user bus
sd_bus *system();            // system bus, connected on first use (logind, UPower, NetworkManager)
// handlers for "delay-shell query <name> <text>" names that are not popups (perfmode, start-allapps)
void on_query(const char *name, std::function<void(std::string_view)> fn);
}
