// Advanced network settings of Settings (port of apps/settings/sb/netadv.py) through nmcli: VPN profiles
// (WireGuard, OpenVPN with its plugin), IPv6 per connection, 802.1X Wi-Fi, every saved connection.
// Secrets (802.1X passwords, WireGuard keys) never go on a command line and are never logged.
// Every function blocks: call it from a worker thread.
#pragma once
#include "sbkit.h"

#include <string>

namespace ds::settings::sb::netadv {

// {vpns:[{name,uuid,kind,active}], ipv6:[{name,uuid,type,dev,method,on}], all:[{name,uuid,type,active,dev}],
//  plugins:["wireguard"(,"openvpn")], hasWifi}
Json state();
Json up(const std::string &uuid, bool on);                       // {ok}
Json remove(const std::string &uuid);                            // Python delete() ("delete" is a C++ keyword); {ok}
Json rename(const std::string &uuid, const std::string &name);   // {ok} or {ok:false, msg:"format"}
Json vpn_import(const std::string &path);                        // {ok, uuid} or {ok:false, msg: file|type|plugin|import}
Json set_ipv6(const std::string &uuid, bool on);                 // {ok}
Json enterprise(const std::string &ssid, const std::string &eap, const std::string &identity,
                const std::string &password, const std::string &anon = "", const std::string &ca = "system");

} // namespace ds::settings::sb::netadv
