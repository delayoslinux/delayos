// Mouse & touchpad backend of Settings (port of apps/settings/sb/inputdev.py): KWin's InputDevice D-Bus API
// through busctl --user (live) + kcminputrc (persistent). Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::inputdev {
// {hasMouse, hasTouchpad, mouse?:{leftHanded,accel,natural,scroll,flat,flatSupported,middle,middleSupported},
//  touchpad?:{tap,accel,natural,scroll,dwt,dwtSupported}} (first mouse / first touchpad)
Json state();
// prop of every mouse (touchpad=false) or every touchpad: live + kcminputrc. {ok:true}; unknown prop → {error}
Json set_prop(bool touchpad, const std::string &prop, const Json &value);
Json set_flat(bool on);   // flat acceleration profile on every mouse that offers it: {ok: any device}
}
