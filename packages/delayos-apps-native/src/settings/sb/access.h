// Accessibility backend of Settings (port of apps/settings/sb/access.py): magnifier, colour inversion, colour
// filter, pointer size, sticky / slow / bounce / toggle keys, visible bell. Every function blocks.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::access {

// {zoom, invert, filter, filterMode, cursor, motion, orca, sticky, gestures, slow, bounce, toggle, bell}
Json state();
Json set_effect(const std::string &name, bool on);   // zoom | invert | colorblindnesscorrection -> {ok}
Json set_filter_mode(int mode);                       // 0 protanopia, 1 deuteranopia, 2 tritanopia -> {ok}
Json set_cursor_size(int px);                         // 24 32 48 64 96 -> {ok}
Json set_key(const std::string &name, bool on);       // sticky gestures slow bounce toggle bell -> {ok}

} // namespace ds::settings::sb::access
