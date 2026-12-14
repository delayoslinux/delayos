// 하는 일: session.h 구현. 모든 호출은 비동기예요 (루프를 막지 않음).
#include "session/session.h"
#include "bus/bus.h"
#include "core/launch.h"
#include "session/kit.h"
#include <cstdlib>
#include <cstring>

namespace ds::session {
Signal<> changed;
namespace {
Caps g;
bool asked = false;
constexpr const char *kLogin = "org.freedesktop.login1", *kLoginPath = "/org/freedesktop/login1",
                     *kLoginIf = "org.freedesktop.login1.Manager";

void ask(const char *method, bool Caps::*field) {
    s3::call(bus::system(), kLogin, kLoginPath, kLoginIf, method, nullptr, [field](sd_bus_message *m) {
        const char *v = nullptr;
        bool ok = m && sd_bus_message_read(m, "s", &v) >= 0 && v && (!strcmp(v, "yes") || !strcmp(v, "challenge"));
        // reboot/shutdown also need the KDE "logout" right (like SessionManagement)
        if (field != &Caps::suspend) ok = ok && s3::authorized("logout");
        if (g.*field != ok) { g.*field = ok; changed.emit(); }
    });
}
void ksm(const char *member) {
    s3::call(bus::session(), "org.kde.Shutdown", "/Shutdown", "org.kde.Shutdown", member, nullptr, [member](sd_bus_message *m) {
        if (m) return;
        // ksmserver not answering (crashed, or a session without it): fall back to logind / systemd
        if (!strcmp(member, "logoutAndReboot")) launch::run({"systemctl", "reboot"});
        else if (!strcmp(member, "logoutAndShutdown")) launch::run({"systemctl", "poweroff"});
        else if (const char *id = getenv("XDG_SESSION_ID")) launch::run({"loginctl", "terminate-session", id});
    });
}
}

const Caps &caps() { if (!asked) refresh(); return g; }

void refresh() {
    asked = true;
    bool lk = s3::authorized("lock_screen"), lo = s3::authorized("logout");
    if (lk != g.lock || lo != g.logout) { g.lock = lk; g.logout = lo; changed.emit(); }
    ask("CanSuspend", &Caps::suspend);
    ask("CanReboot", &Caps::reboot);
    ask("CanPowerOff", &Caps::shutdown);
}

void lock() {
    s3::call(bus::session(), "org.freedesktop.ScreenSaver", "/ScreenSaver", "org.freedesktop.ScreenSaver", "Lock", nullptr,
             [](sd_bus_message *m) { if (!m) launch::run({"loginctl", "lock-session"}); });
}
// G12: with apps open, a confirmation first (session/confirm.cpp); none open: at once, as before
void logout() { if (!s3::confirm_session_action(0, [] { ksm("logout"); })) ksm("logout"); }
void reboot() { if (!s3::confirm_session_action(1, [] { ksm("logoutAndReboot"); })) ksm("logoutAndReboot"); }
void shutdown() { if (!s3::confirm_session_action(2, [] { ksm("logoutAndShutdown"); })) ksm("logoutAndShutdown"); }
void suspend() {
    s3::call(bus::system(), kLogin, kLoginPath, kLoginIf, "Suspend",
             [](sd_bus_message *m) { sd_bus_message_append(m, "b", 1); }, [](sd_bus_message *) {});
}
}
