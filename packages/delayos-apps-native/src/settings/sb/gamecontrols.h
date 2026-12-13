// Game controls (key mapping for Android games) backend of Settings: port of gamecontrols / set_gamecontrols
// in apps/settings/sb/appsupport.py. Page: KeyMapping.qml. Blocking file I/O: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::gamecontrols {
// ~/.config/delayos/gamecontrols.json with missing keys filled from the defaults
// ({enabled, autoOn, showKeys, aimSpeed, games}); the defaults when the file is missing or broken
Json gamecontrols();
// sets one key and writes the file (atomically); returns the written dict, or {error} when the file cannot be
// written (the Python raised there, which the bridge reported as {error})
Json set_gamecontrols(const std::string &key, const Json &value);
}
