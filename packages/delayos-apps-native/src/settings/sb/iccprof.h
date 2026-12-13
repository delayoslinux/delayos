// Display colour profile backend of Settings (port of apps/settings/sb/iccprof.py): kscreen-doctor (Plasma 6) and
// KWin's kwinoutputconfig.json. Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::iccprof {
// {outputs:[{name,label,capable,icc,iccName,src: sRGB|ICC|EDID}], profiles:[{path,name,mine}]}
Json outputs();
// src sRGB (none) | EDID | ICC (the file set before): {ok} | {ok:false, error: invalid|unsupported}
Json set_source(const std::string &name, const std::string &src);
// use an ICC file on this output (copied to ~/.local/share/icc/ first unless it is there or in a system dir):
// {ok, path} | {ok:false, error: invalid|notIcc|copy}
Json set_profile(const std::string &name, const std::string &path);
}
