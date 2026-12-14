// 하는 일: 세션 동작(잠금, 로그아웃, 절전, 다시 시작, 시스템 종료)과 "할 수 있는지" 정보예요.
//          예전 org.kde.plasma.private.sessions (SessionManagement) 의 대신이에요. 확인 화면 없이 바로 해요 (PM-05).
//          잠금: KWin org.freedesktop.ScreenSaver.Lock, 로그아웃/재시작/종료: ksmserver org.kde.Shutdown,
//          절전: logind Suspend. 가능 여부: logind Can*() + kdeglobals [KDE Action Restrictions].
// 부르는 곳: power/powermenu.cpp (전원 메뉴), power/controlcenter.cpp (잠금 단추).
#pragma once
#include "core/signal.h"

namespace ds::session {
struct Caps { bool lock = true, logout = true, suspend = false, reboot = true, shutdown = true; };
const Caps &caps();          // last known; first call starts the async query
void refresh();              // ask logind again (cheap; called when the power menu opens)
extern Signal<> changed;     // caps changed
void lock();
void logout();
void suspend();
void reboot();
void shutdown();
}
namespace ds::s3 {
// G12: Sign out (0) / Restart (1) / Shut down (2) with apps open asks first and runs `run` on yes; false = no apps
// open, nothing shown (the caller acts at once)
bool confirm_session_action(int kind, void (*run)());
}
