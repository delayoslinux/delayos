// Power backend of Settings (port of the power, power-mode and game-mode parts of apps/settings/sb/system.py).
// Pages: Power.qml, PowerAdvanced.qml. Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::power {
// {battery:{percent,status}|null, screenOff, sleep, sleepAction, button, lid, hasLid, canHibernate, chargeLimit}
Json power();
// {profiles:{AC|Battery|LowBattery:{dim,screen,sleep}}, lowLevel, criticalLevel, criticalAction, battery, canHibernate}
Json power_adv();
Json set_button(int action);                     // {ok}: PowerButtonAction in all three profiles
Json set_lid(int action);                        // {ok}: LidAction in all three profiles (16 refused)
Json set_charge_limit(int pct);                  // {ok, cancelled}: pkexec delay-sys-helper charge-limit
Json set_timeout(const std::string &kind, int seconds);       // kind "screen", anything else = sleep; {ok}
Json set_battery_level(const std::string &kind, int value);   // kind low|critical|action; {ok}
Json set_power_adv(const std::string &prof, const std::string &kind, int seconds);   // {ok}
Json perfmode();                                 // {mode: performance|balanced|saver}
Json set_perfmode(const std::string &m);         // {ok}
Json gamemode();                                 // {on}
Json set_gamemode(bool on);                      // {ok}
}
