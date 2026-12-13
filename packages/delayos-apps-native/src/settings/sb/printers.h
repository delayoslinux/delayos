// Printers & scanners backend of Settings (port of apps/settings/sb/printers.py). CUPS command line tools
// (lpstat, lpoptions, lpadmin, lpinfo, cancel, lp) and sane's scanimage. Every function blocks: call it from a
// worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::printers {
// {cups, printers:[{name,state,desc,location,model,uri,jobs,reason,kind}], default, sane}; default printer first
Json state();
Json set_default(const std::string &name);   // {ok}: per user (~/.cups/lpoptions)
Json clear_queue(const std::string &name);   // {ok, msg}
Json test_page(const std::string &name);     // {ok, msg}
Json remove(const std::string &name);        // {ok} | {ok:false, cancelled:true} | {ok:false, msg}
// {ok, devices:[{uri,name,make,id,kind,driverless}]}: printers the CUPS backends see, not yet added
Json discover();
// {ok:true, name} | {ok:false, cancelled:true} | {ok:false, msg, noDriver:true}
Json add(const std::string &uri, const std::string &name, const std::string &dev_id = "");
Json scanners();                             // {sane, devices:[{dev,name,type}]}
}
