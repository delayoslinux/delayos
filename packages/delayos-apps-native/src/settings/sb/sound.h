// Sound backend of Settings (port of apps/settings/sb/sound.py): PipeWire through pactl (-f json).
// Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::sound {

// {sinks:[{name,desc,volume,mute,default}], sources:[...]} (monitor sources left out)
Json devices();
Json set_volume(const std::string &kind, const std::string &name, double v);   // {ok:true}
Json set_mute(const std::string &kind, const std::string &name, bool m);       // {ok:true}
Json set_default(const std::string &kind, const std::string &name);           // {ok:true}
// [{id,name,icon,media,volume,mute}] of the playing streams, sorted by name
Json apps();
Json set_app_volume(long long i, double v);      // 0..150 %
Json set_app_mute(long long i, bool m);
// [{name,desc,active,profiles:[{name,desc}]}] of cards with at least two usable profiles
Json cards();
Json set_profile(const std::string &card, const std::string &profile);

// ---- helpers shared with soundadv (sound.py _list, _vol, _num and the profile list) ----
Json list(const std::string &kind);         // pactl -f json list <kind>; [] on any failure
Json vol(const Json &d);                    // highest channel volume / 100 (float), or int 0
long long num(const Json &x);               // Python int(x), -1 when it is not a number
Json profiles(const Json &card);            // usable profiles [{name,desc}], "off" last, then priority desc
std::string pystr(const Json &x);           // Python str() of a JSON value
std::string pyrepr(double x);               // Python repr() of a float
bool py_int_str(const std::string &s, long long &out);   // Python int() of a string

} // namespace ds::settings::sb::sound
