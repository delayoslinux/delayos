// Notifications backend of Settings (port of the notification parts of apps/settings/sb/system.py).
// Page: Notifications.qml. Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::notify {
// {dnd, popups, sounds, lowPriority, badges, apps:[ids with an [Applications][id] group, sorted]}
Json notifications();
// [{id, name, icon, on, history, badges}] sorted by name (case-insensitive)
Json notify_apps();
Json set_notify(const std::string &key, bool on);   // key popups|lowPriority|badges|sounds; {ok}
Json set_dnd(bool on);                               // {ok}
Json set_app_notify(const std::string &app_id, const std::string &key, bool on);   // key on|badges; {ok}
}
