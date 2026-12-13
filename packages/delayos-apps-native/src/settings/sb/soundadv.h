// Advanced sound backend of Settings (port of apps/settings/sb/soundadv.py): per-card profiles, per-device
// ports and volume, volume above 100 %, the system sounds volume / mute and the volume-change sound.
// PipeWire through pactl (JSON), pw-metadata (stream restore) and plasmaparc. Every function blocks.
#pragma once
#include "sbkit.h"

#include <optional>
#include <string>

namespace ds::settings::sb::soundadv {

// {cards:[{name,desc,active,profiles,devices}], other:[devices], raise, feedback, event:{known,volume,mute}}
// device: {kind,name,desc,volume,mute,ports:[{name,desc,off}],port}
Json state();
Json set_port(const std::string &kind, const std::string &dev, const std::string &port);   // {ok}
Json set_volume(const std::string &kind, const std::string &dev, double v);               // {ok}, 100/150 % cap
Json set_raise(bool on);       // {ok}; off also brings every device above 100 % back to 100 %
Json set_feedback(bool on);    // {ok}
// system sounds volume (0..1) and mute; nullopt keeps the current value
Json set_event(std::optional<double> volume = std::nullopt, std::optional<bool> mute = std::nullopt);

} // namespace ds::settings::sb::soundadv
