// Network backend of Settings (port of apps/settings/sb/net.py): nmcli in terse mode, the DelayOS firewall
// state, KDE's system proxy and the mobile hotspot. Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>
#include <string_view>
#include <vector>

namespace ds::settings::sb::net {

// ---- shared with netadv ----
// split one `nmcli -t` line at ':' (nmcli escapes ':' and '\' inside values with a backslash)
std::vector<std::string> nm_split(std::string_view line);
// the hotspot profile's name (left out of the "connection in use" lists)
extern const char *const HOTSPOT;
// first "(xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx)" in nmcli's output ("Connection 'x' (UUID) successfully added."),
// without the parentheses; "" when there is none
std::string nm_uuid(std::string_view text);
// a new 0600 file <runtime dir>/<prefix>XXXXXXXX (O_EXCL) holding `content`, for nmcli's passwd-file.
// Returns its path, "" on failure. The caller unlinks it as soon as nmcli returns.
std::string write_secret(const std::string &prefix, const std::string &content);
// sh(argv + ["passwd-file", F], timeout, LC_ALL=C) with `content` in such a file, removed when nmcli returns.
// rc 127 and "" when the file could not be written.
Run nm_with_secret(std::vector<std::string> argv, const std::string &prefix, const std::string &content, int timeout_s);

// ---- page API (same results as the Python module) ----
Json firewall();                 // {installed, on, masked, other, bootOff, rules}
Json state();                    // {wifiOn, hasWifi, devices, connectivity, active, ip, airplane, vpns, firewall}
Json wifi_list(bool rescan = false);  // [{ssid, signal, secure, inUse, known}] in use first, then by signal
Json set_wifi(bool on);          // {ok}
Json set_airplane(bool on);      // {ok}
Json connect(const std::string &ssid, const std::string &password = "");   // {ok, msg}
Json disconnect(const std::string &dev);   // {ok}
Json forget(const std::string &ssid);      // {ok}: no saved profile of this network is left afterwards
Json vpn(const std::string &name, bool on);   // {ok}
Json props();                    // {conn:null} or {conn{name,uuid,type,dev}, manual, ip, prefix, gateway, dns, dnsNow, metered}
// prefix and servers are loosely typed as in Python (int or string; list or "a, b c" string)
Json set_ipv4(const std::string &uuid, bool manual, const std::string &ip = "", const Json &prefix = Json(24),
              const std::string &gateway = "");
Json set_dns(const std::string &uuid, const Json &servers);
Json set_metered(const std::string &uuid, bool on);
Json proxy();                    // {mode, host, port, pac, noProxy}
Json set_proxy(const std::string &mode, const std::string &host = "", const std::string &port = "",
               const std::string &pac = "", const std::string &no_proxy = "");
Json hotspot();                  // {hasWifi, on, ssid, dropsWifi}
Json set_hotspot(bool on, const std::string &ssid = "", const std::string &password = "");

} // namespace ds::settings::sb::net
