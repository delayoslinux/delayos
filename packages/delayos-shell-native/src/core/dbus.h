// 하는 일: 세션/시스템 D-Bus(sd-bus)를 이벤트 루프에 붙여요. 모든 호출은 비동기로 하세요(루프를 막지 않음).
//          KWin 스크립트 불러오기/실행/내리기 도우미도 있어요.
// 부르는 곳: 셸(bus/bus.cpp)과 libdelayui 앱.
//
// Use the sd-bus API directly on these connections; they are driven by ds::Loop:
//   sd_bus_call_method_async(bus::session(), nullptr, "org.kde.KWin", "/KWin", "org.kde.KWin", "currentDesktop", cb, ud, "");
//   sd_bus_match_signal(bus::session(), nullptr, sender, path, iface, member, cb, ud);
//   sd_bus_add_object_vtable(bus::session(), nullptr, "/org/delayos/Foo", "org.delayos.Foo", vtable, ud);
// Never sd_bus_call (blocking) on the loop thread.
#pragma once
#include <functional>
#include <string>
#include <systemd/sd-bus.h>

namespace ds::bus {
sd_bus *session();           // user bus, connected on first use (nullptr without one)
sd_bus *system();            // system bus, connected on first use (logind, UPower, NetworkManager)

// KWin scripting: load `source` (JavaScript) as script `name` and run it; an older script of that name is
// unloaded first. done(true) once it runs. The script can call back with callDBus(service, path, iface, method, ...)
// to an object the app exports (sd_bus_add_object_vtable + sd_bus_request_name_async).
void kwin_script(const std::string &name, const std::string &source, std::function<void(bool)> done = {});
void kwin_script_unload(const std::string &name);
}
