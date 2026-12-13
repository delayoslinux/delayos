// Game controllers backend of Settings (port of apps/settings/sb/gamepad.py): the list of controllers and a live
// test through the joystick interface (/dev/input/jsN). Thread-safe; devices() blocks briefly (sysfs reads).
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::gamepad {
// [{js, name, bus: usb|bluetooth|other, id: "vendor:product", battery: null|{percent,level,charging}}] sorted by N
Json devices();
// open jsN for the live test (one at a time; any other reader stops): {ok}
Json start(const std::string &js);
// {running, error: ""|"open"|"gone", axes:[-1..1], buttons:[0|1], axisNames, buttonNames} or {running:false}
Json poll(const std::string &js);
Json stop();   // {ok:true}: every reader ends
}
