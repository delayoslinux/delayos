// System event notifications backend of Settings (port of apps/settings/sb/notifyevents.py): the KNotification
// events of every app (/usr/share/knotifications6/<app>.notifyrc), popup and sound per event, the user's choice
// in ~/.config/<app>.notifyrc. Thread-safe (the parsed system files are cached under a mutex); every call blocks.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::notifyevents {

Json apps();                                   // [{id,name,comment,icon,count}] sorted by name
Json events(const std::string &app);           // [{id,name,comment,popup,sound,soundFile,hasSound,changed}]
// kind: popup | sound -> {ok, event} or {ok:false, error: invalid|unknown|noSound|write}
Json set_event(const std::string &app, const std::string &event, const std::string &kind, bool on);
Json reset(const std::string &app);            // {ok} or {ok:false, error:"invalid"}

} // namespace ds::settings::sb::notifyevents
