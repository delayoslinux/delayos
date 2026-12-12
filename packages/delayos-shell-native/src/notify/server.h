// 하는 일: 세션의 알림 서버(org.freedesktop.Notifications)와 알림 기록, 방해 금지(DND)예요 (NT-01..03, NT-20..22).
//          앱 억제(Inhibit/UnInhibit, delay-notify-inhibit 가 게임 중에 써요)도 여기서 받아요: 억제를 건 프로그램의
//          D-Bus 연결이 끊기면 억제가 저절로 풀려요. 설정은 ~/.config/plasmanotifyrc 를 실시간으로 따라요.
// 부르는 곳: notify/banner.cpp (배너), notify/list.cpp (제어 센터 목록), power/controlcenter.cpp (집중 모드 타일),
//          tray/status.cpp (종 아이콘).
#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>
#include <pixman.h>
#include "core/signal.h"

namespace ds::s3::notify {

struct Note {
    uint32_t id = 0;
    std::string app, app_icon, desktop, summary, body, icon_name;
    std::vector<std::pair<std::string, std::string>> actions;   // key, label (without "default")
    bool has_default = false;
    uint8_t urgency = 1;            // 0 low, 1 normal, 2 critical
    bool expired = false;           // put away into the list (seen or timed out)
    bool during_inhibit = false;    // arrived while DND/inhibited: never bannered
    bool transient = false, resident = false;
    time_t when = 0;
    std::string sender;             // unique bus name of the app
    pixman_image_t *image = nullptr; // image-data / image-path, decoded at most 96 px (owned)
    ~Note();
};

void start();                                  // own org.freedesktop.Notifications (shell start)
const std::vector<Note *> &all();              // newest first; owned by the server
Note *find(uint32_t id);
// signals: a new id, an id whose content changed (same-id replace), an id that left the history
extern Signal<uint32_t> added, updated, removed;
extern Signal<> dnd_changed;

void expire(uint32_t id);                      // banner timed out / put away: stays in the list
void dismiss(uint32_t id);                     // user closed it (×, swipe): leaves the list, reason 2
void invoke(uint32_t id, const std::string &key);   // action (or "default"); closes it
void clear_all();                              // NT-35
bool dnd();                                    // DND on (inhibited-until in the future, or an app inhibition)
bool dnd_user();                               // the user's DND only (Focus tile)
void set_dnd(bool on);                         // NT-21
}
