// Network through nmcli (terse mode), the state of the DelayOS firewall, KDE's system proxy and the hotspot.
// Port of apps/settings/sb/net.py, same results. Fixed on the way (the Python had these wrong):
//  - wifi_list: one row per SSID with the strongest signal, but "inUse" is true when ANY access point of that
//    SSID is the one in use (keeping only the strongest AP's flag showed "Connect" for the network in use);
//  - forget: ok only when no saved profile of the network is left afterwards (checked, not nmcli's rc);
//  - set_airplane: ok also needs rfkill to have done its part (its result was ignored).
// Secrets never go on a command line: nmcli reads them from a 0600 file in the runtime folder (passwd-file).
#include "net.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <ctime>
#include <fcntl.h>
#include <functional>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ds::settings::sb::net {

const char *const HOTSPOT = "DelayOS-Hotspot";

namespace {

constexpr const char *FW_UNIT = "delay-firewall.service";

const Env &c_env() { static const Env e = {{"LC_ALL", "C"}}; return e; }

// Python str.split(sep): always at least one part
std::vector<std::string> split_at(std::string_view s, char sep) {
    std::vector<std::string> v;
    size_t i = 0;
    for (;;) {
        size_t j = s.find(sep, i);
        if (j == std::string_view::npos) { v.emplace_back(s.substr(i)); break; }
        v.emplace_back(s.substr(i, j - i));
        i = j + 1;
    }
    return v;
}

bool lexists(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }

size_t u8len(std::string_view s) {   // Python len() of the decoded str
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

bool all_digits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// decimal digits (leading zeros allowed) to a number; -1 when empty, not digits, or larger than `max`
long long parse_uint(std::string_view s, long long max) {
    if (!all_digits(s)) return -1;
    long long v = 0;
    for (char c : s) {
        v = v * 10 + (c - '0');
        if (v > max) return -1;
    }
    return v;
}

// Python int(x) for set_ipv4's prefix (int, bool, float, or a string like " 24"); -1 where int() raises.
// Only the 1..32 range matters, so anything far outside it becomes -1 as well.
int py_int(const Json &v) {
    constexpr long long LIM = 1 << 30;
    switch (v.type()) {
    case Json::Bool: return v.b() ? 1 : 0;
    case Json::Int: { long long x = v.i(); return (x < -LIM || x > LIM) ? -1 : (int)x; }
    case Json::Num: {
        double d = v.d();
        if (!std::isfinite(d) || std::fabs(d) > (double)LIM) return -1;
        return (int)std::trunc(d);
    }
    case Json::Str: break;
    default: return -1;
    }
    std::string s = strip(v.s());
    bool neg = false;
    if (!s.empty() && (s[0] == '+' || s[0] == '-')) { neg = s[0] == '-'; s.erase(0, 1); }
    // int() allows single underscores between digits ("2_4")
    std::string d;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '_' && i > 0 && i + 1 < s.size() && s[i - 1] >= '0' && s[i - 1] <= '9' && s[i + 1] >= '0' && s[i + 1] <= '9')
            continue;
        d += s[i];
    }
    long long x = parse_uint(d, LIM);
    if (x < 0) return -1;
    return neg ? (int)-x : (int)x;
}

// ipaddress.IPv4Address(s.strip()): four decimal octets 0-255, no leading zeros; "" when invalid
std::string ip4(const std::string &s) {
    std::string t = strip(s);
    auto parts = split_at(t, '.');
    if (parts.size() != 4) return "";
    for (auto &p : parts)
        if (p.size() > 3 || (p.size() > 1 && p[0] == '0') || parse_uint(p, 255) < 0) return "";
    return t;
}

bool is_alnum(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

// sb/net.py _key_mgmt(): key-mgmt for a new profile from the security nmcli shows for the network (the choice
// `nmcli device wifi connect` makes). "" when the network is not in the scan list.
std::string key_mgmt(const std::string &ssid) {
    for (auto &line : lines(out({"nmcli", "-t", "-f", "SSID,SECURITY", "device", "wifi", "list", "--rescan", "no"}))) {
        auto p = nm_split(line);
        if (p.size() < 2 || p[0] != ssid) continue;
        auto sec = split_ws(p[1]);
        auto has = [&](const char *x) { return std::find(sec.begin(), sec.end(), x) != sec.end(); };
        if (has("802.1X")) return "wpa-eap";
        if (std::any_of(sec.begin(), sec.end(), [](const std::string &s) { return starts(s, "WPA") && s != "WPA3"; }))
            return "wpa-psk";                 // WPA1 / WPA2, and WPA2/WPA3 transition networks
        if (has("WPA3")) return "sae";
        if (has("WEP")) return "none";        // static WEP: key-mgmt none + wep-key0
        return "";
    }
    return "";
}

struct Active { std::string name, uuid, type, dev; };

// (name, uuid, type, device) of the Wi-Fi / Ethernet connection in use, the hotspot left out
bool active_conn(Active &a) {
    for (auto &line : lines(out({"nmcli", "-t", "-f", "NAME,UUID,TYPE,DEVICE", "connection", "show", "--active"}))) {
        auto p = nm_split(line);
        if (p.size() >= 4 && (p[2] == "802-11-wireless" || p[2] == "802-3-ethernet") && p[0] != HOTSPOT) {
            a = {p[0], p[1], p[2], p[3]};
            return true;
        }
    }
    return false;
}

struct Fields {
    std::vector<std::pair<std::string, std::string>> kv;
    std::vector<std::string> dns;
    std::string get(std::string_view k) const {
        for (auto &[key, v] : kv)
            if (key == k) return v;
        return "";
    }
};

Fields fields(const std::vector<std::string> &args) {
    Fields f;
    for (auto &line : lines(out(args))) {
        size_t c = line.find(':');
        std::string k = line.substr(0, c);
        std::string v = c == std::string::npos ? "" : replace_all(line.substr(c + 1), "\\:", ":");  // nmcli -t escapes ':'
        bool seen = std::any_of(f.kv.begin(), f.kv.end(), [&](auto &e) { return e.first == k; });
        if (!seen) f.kv.emplace_back(k, v);  // first one wins
        if (starts(k, "IP4.DNS")) f.dns.push_back(v);
    }
    return f;
}

// nmcli connection modify + device reapply (the link stays up; up again when reapply is refused)
Json apply(const std::string &uuid, const std::vector<std::string> &mods) {
    std::vector<std::string> argv = {"nmcli", "connection", "modify", "uuid", uuid};
    argv.insert(argv.end(), mods.begin(), mods.end());
    Run r = sh(argv, 30, c_env());
    if (r.rc != 0) return Json::obj({{"ok", false}, {"msg", strip(r.out)}});
    Active a;
    if (active_conn(a) && a.uuid == uuid) {
        if (sh({"nmcli", "device", "reapply", a.dev}, 30).rc != 0) sh({"nmcli", "connection", "up", "uuid", uuid}, 45);
    }
    return Json::obj({{"ok", true}});
}

Json format_err() { return Json::obj({{"ok", false}, {"msg", "format"}}); }

} // namespace

// nmcli -t output splits fields at ':'; a ':' inside a value comes with a backslash before it, so read char by char
std::vector<std::string> nm_split(std::string_view line) {
    std::vector<std::string> parts;
    std::string cur;
    bool esc = false;
    for (char ch : line) {
        if (esc) { cur += ch; esc = false; }
        else if (ch == '\\') esc = true;
        else if (ch == ':') { parts.push_back(std::move(cur)); cur.clear(); }
        else cur += ch;
    }
    parts.push_back(std::move(cur));
    return parts;
}

std::string nm_uuid(std::string_view s) {
    auto hex = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); };
    for (size_t i = 0; i + 38 <= s.size(); ++i) {
        if (s[i] != '(' || s[i + 37] != ')') continue;
        bool ok = true;
        for (size_t k = 0; k < 36 && ok; ++k) {
            char c = s[i + 1 + k];
            ok = (k == 8 || k == 13 || k == 18 || k == 23) ? c == '-' : hex(c);
        }
        if (ok) return std::string(s.substr(i + 1, 36));
    }
    return "";
}

std::string write_secret(const std::string &prefix, const std::string &content) {
    static const char CH[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    std::string dir = runtime_dir();   // tmpfs, itself 0700
    for (int attempt = 0; attempt < 100; ++attempt) {
        unsigned char rnd[8];
        if (getrandom(rnd, sizeof rnd, 0) != (ssize_t)sizeof rnd) {
            unsigned long x = (unsigned long)time(nullptr) ^ ((unsigned long)getpid() << 16) ^ (unsigned long)attempt * 2654435761u;
            for (auto &b : rnd) { b = (unsigned char)x; x = x * 6364136223846793005ul + 1442695040888963407ul; }
        }
        std::string path = dir + "/" + prefix;
        for (unsigned char b : rnd) path += CH[b % (sizeof CH - 1)];
        // O_EXCL: never an existing file or a planted link; O_CLOEXEC: no child of another thread inherits it
        int fd = ::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            return "";
        }
        bool ok = true;
        for (size_t off = 0; off < content.size();) {
            ssize_t n = ::write(fd, content.data() + off, content.size() - off);
            if (n < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            off += (size_t)n;
        }
        if (::close(fd) != 0) ok = false;
        if (!ok) { ::unlink(path.c_str()); return ""; }
        return path;
    }
    return "";
}

Run nm_with_secret(std::vector<std::string> argv, const std::string &prefix, const std::string &content, int timeout_s) {
    std::string path = write_secret(prefix, content);
    if (path.empty()) return {127, ""};
    argv.push_back("passwd-file");
    argv.push_back(path);
    Run r = sh(argv, timeout_s, c_env());
    ::unlink(path.c_str());
    return r;
}

// State of the DelayOS firewall (delay-firewall.service: nftables, inbound only, on by default), read without
// privileges. The switch itself is pkexec delay-sys-helper tools-service delay-firewall on|off (from QML).
//   installed  the unit file is there
//   on         active (the rules are loaded)
//   other      "firewalld" | "ufw" | "nftables" when the owner enabled one: ours does not start then
//   bootOff    delay.firewall=off on the kernel command line
//   rules      number of the owner's own rule files in /etc/delay/firewall.d
Json firewall() {
    bool installed = exists(std::string("/usr/lib/systemd/system/") + FW_UNIT);
    std::string load, active;
    if (installed) {
        for (auto &line : lines(sh({"systemctl", "show", "-p", "LoadState,ActiveState", FW_UNIT}, 10, c_env()).out)) {
            size_t e = line.find('=');
            std::string k = line.substr(0, e), v = e == std::string::npos ? "" : line.substr(e + 1);
            if (k == "LoadState") load = v;
            else if (k == "ActiveState") active = v;
        }
    }
    struct Other { const char *name; std::vector<const char *> dirs; };
    const Other OTHERS[] = {{"firewalld", {"multi-user"}}, {"ufw", {"multi-user"}}, {"nftables", {"multi-user", "sysinit"}}};
    std::string other;
    for (auto &o : OTHERS) {
        if (std::any_of(o.dirs.begin(), o.dirs.end(), [&](const char *d) {
                return lexists(std::string("/etc/systemd/system/") + d + ".target.wants/" + o.name + ".service");
            })) {
            other = o.name;
            break;
        }
    }
    std::string cmdline;
    bool boot_off = false;
    if (read_file("/proc/cmdline", cmdline)) {
        auto words = split_ws(cmdline);
        boot_off = std::find(words.begin(), words.end(), "delay.firewall=off") != words.end();
    }
    int rules = 0;
    for (auto &n : list_dir("/etc/delay/firewall.d"))
        if (ends(n, ".nft")) ++rules;
    return Json::obj({{"installed", installed}, {"on", active == "active"}, {"masked", load == "masked"},
                      {"other", other}, {"bootOff", boot_off}, {"rules", rules}});
}

Json state() {
    // Performance: the four independent nmcli calls and the firewall check run side by side (each nmcli is its
    // own process and D-Bus round trip); one after another their times add up.
    // Radio switches in terse mode ("enabled:disabled"): the table of plain `nmcli radio all` is translated
    // (ko: "사용" / "사용 안 함"), so looking for "disabled" in it never matched on a Korean system. Airplane
    // mode then read "off" right after it was switched on, and the switch could only send "on" again.
    std::string radio_s, devlist, connected, conns;
    Json fw;
    parallel({[&] { radio_s = out({"nmcli", "-t", "-f", "WIFI,WWAN", "radio", "all"}); },
              [&] { devlist = out({"nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"}); },
              [&] { connected = out({"nmcli", "-t", "-f", "CONNECTIVITY", "general"}); },
              [&] { conns = out({"nmcli", "-t", "-f", "NAME,TYPE,ACTIVE", "connection"}); },
              [&] { fw = firewall(); }});
    auto radio = split_at(radio_s, ':');
    bool wifi_on = radio[0] == "enabled";
    Json devs = Json::arr();
    bool has_wifi = false;
    Json active = nullptr;
    std::string active_dev;
    for (auto &line : lines(devlist)) {
        auto p = nm_split(line);
        if (p.size() < 4 || (p[1] != "ethernet" && p[1] != "wifi")) continue;
        Json d = Json::obj({{"dev", p[0]}, {"type", p[1]}, {"state", p[2]}, {"conn", p[3]}});
        has_wifi = has_wifi || p[1] == "wifi";
        if (active.is_null() && starts(p[2], "connected")) { active = d; active_dev = p[0]; }
        devs.push(std::move(d));
    }
    std::string ip;
    if (!active.is_null()) {
        auto ls = lines(out({"nmcli", "-t", "-f", "IP4.ADDRESS", "device", "show", active_dev}));
        if (!ls.empty()) {
            size_t c = ls[0].find(':');
            ip = c == std::string::npos ? ls[0] : ls[0].substr(c + 1);   // "a.b.c.d/prefix"
        }
    }
    bool airplane = radio.size() >= 2 && radio[0] == "disabled" && radio[1] == "disabled";
    Json vpns = Json::arr();
    for (auto &line : lines(conns)) {
        auto p = nm_split(line);
        if (p.size() >= 3 && (p[1] == "vpn" || p[1] == "wireguard")) vpns.push(Json::obj({{"name", p[0]}, {"active", p[2] == "yes"}}));
    }
    return Json::obj({{"wifiOn", wifi_on}, {"hasWifi", has_wifi}, {"devices", devs}, {"connectivity", connected},
                      {"active", active}, {"ip", ip}, {"airplane", airplane}, {"vpns", vpns}, {"firewall", fw}});
}

Json wifi_list(bool rescan) {
    std::vector<std::string> args = {"nmcli", "-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list",
                                     "--rescan", rescan ? "yes" : "auto"};
    // Performance: the saved profiles are listed beside the scan (the scan waits for the radio, up to seconds
    // with a rescan).
    std::string profiles, scan;
    parallel({[&] { profiles = out({"nmcli", "-t", "-f", "NAME,TYPE", "connection"}); },
              [&] { scan = out(args, 25); }});
    std::vector<std::string> known;
    for (auto &l : lines(profiles))
        if (ends(l, "802-11-wireless")) known.push_back(nm_split(l)[0]);
    struct Row { std::string ssid; int signal; bool secure, in_use, known; };
    std::vector<Row> rows;                     // first-seen order, as Python's dict
    for (auto &line : lines(scan)) {
        auto p = nm_split(line);
        if (p.size() < 4 || p[1].empty()) continue;
        long long s = parse_uint(strip(p[2]), 1000);
        int sig = s < 0 ? 0 : (int)s;
        bool in_use = p[0] == "*", secure = p[3] != "" && p[3] != "--";
        auto it = std::find_if(rows.begin(), rows.end(), [&](const Row &r) { return r.ssid == p[1]; });
        if (it != rows.end()) {
            // one row per SSID with the strongest AP's signal; in use when any of its APs is
            if (in_use) it->in_use = true;
            if (it->signal >= sig) continue;
            it->signal = sig;
            it->secure = secure;
            continue;
        }
        rows.push_back({p[1], sig, secure, in_use, std::find(known.begin(), known.end(), p[1]) != known.end()});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.in_use != b.in_use) return a.in_use;
        return a.signal > b.signal;
    });
    Json res = Json::arr();
    for (auto &r : rows)
        res.push(Json::obj({{"ssid", r.ssid}, {"signal", r.signal}, {"secure", r.secure}, {"inUse", r.in_use}, {"known", r.known}}));
    return res;
}

Json set_wifi(bool on) {
    sh({"nmcli", "radio", "wifi", on ? "on" : "off"});
    return Json::obj({{"ok", true}});
}

Json set_airplane(bool on) {
    int rc = sh({"nmcli", "radio", "all", on ? "off" : "on"}).rc;
    int rf = sh({"rfkill", on ? "block" : "unblock", "all"}).rc;
    // the rfkill half counts too (Bluetooth and other radios); a system without rfkill is not a failure
    return Json::obj({{"ok", rc == 0 && (rf == 0 || !have("rfkill"))}});
}

// Connect to a Wi-Fi network. The password never goes on a command line (where every local user can read it in
// /proc/PID/cmdline while nmcli waits, up to 45 s): it is written to a 0600 file in the user's runtime folder,
// handed to `nmcli connection up ... passwd-file`, whose secret agent answers NetworkManager's secret request
// from it, and removed when nmcli returns. NetworkManager stores a system-owned secret it got from an agent in
// the profile, as `device wifi connect ... password` did.
//   known profile (name = SSID)  brought up with the file: the stored key is tried first, the new one is asked
//                                for (and saved) when it fails
//   no profile                   a profile without a secret is added, brought up with the file, and deleted
//                                again when that fails (nothing half-made stays behind)
Json connect(const std::string &ssid, const std::string &password) {
    if (password.empty()) {
        Run r = sh({"nmcli", "device", "wifi", "connect", ssid}, 45);
        return Json::obj({{"ok", r.rc == 0}, {"msg", strip(r.out)}});
    }
    std::string uuid;
    for (auto &l : lines(out({"nmcli", "-t", "-f", "NAME,UUID,TYPE", "connection"}))) {
        auto p = nm_split(l);
        if (p.size() >= 3 && p[0] == ssid && p[2] == "802-11-wireless") { uuid = p[1]; break; }
    }
    bool added = false;
    std::string km;
    if (uuid.empty()) {
        km = key_mgmt(ssid);
        if (km.empty()) km = "wpa-psk";
        if (km == "wpa-eap") return Json::obj({{"ok", false}, {"msg", "802.1X"}});
        Run r = sh({"nmcli", "connection", "add", "type", "wifi", "con-name", ssid, "ssid", ssid, "wifi-sec.key-mgmt", km},
                   20, c_env());
        std::string u = nm_uuid(r.out);
        if (r.rc != 0 || u.empty()) return Json::obj({{"ok", false}, {"msg", strip(r.out)}});
        uuid = u;
        added = true;
    }
    std::vector<std::string> keys = {km == "none" ? "802-11-wireless-security.wep-key0" : "802-11-wireless-security.psk"};
    if (km.empty()) keys.push_back("802-11-wireless-security.wep-key0");   // known profile: whichever it asks for
    std::string content;
    for (auto &k : keys) content += k + ":" + password + "\n";
    Run r = nm_with_secret({"nmcli", "--wait", "40", "connection", "up", "uuid", uuid}, ".delay-wifi-", content, 45);
    if (r.rc != 0 && added) sh({"nmcli", "connection", "delete", "uuid", uuid}, 15);
    return Json::obj({{"ok", r.rc == 0}, {"msg", strip(r.out)}});
}

Json disconnect(const std::string &dev) {
    return Json::obj({{"ok", sh({"nmcli", "device", "disconnect", dev}).rc == 0}});
}

// Every saved Wi-Fi profile of this network: the one named after the SSID, and any other whose
// 802-11-wireless.ssid is it (a profile renamed or made elsewhere was left behind before).
Json forget(const std::string &ssid) {
    struct Row { std::string uuid; bool by_name; std::string ssid_of; };
    std::vector<Row> rows;
    for (auto &l : lines(out({"nmcli", "-t", "-f", "UUID,TYPE,NAME", "connection"}))) {
        auto p = nm_split(l);
        if (p.size() >= 3 && p[1] == "802-11-wireless") rows.push_back({p[0], p[2] == ssid, ""});
    }
    // the other profiles' SSIDs are looked up side by side (Python asked one after another)
    std::vector<std::function<void()>> calls;
    for (auto &r : rows)
        if (!r.by_name) calls.push_back([&r] { r.ssid_of = out({"nmcli", "-g", "802-11-wireless.ssid", "connection", "show", r.uuid}); });
    if (!calls.empty()) parallel(calls);
    std::vector<std::string> uuids;
    for (auto &r : rows) {
        // -g may escape ':' and '\' in the value
        if (r.by_name || r.ssid_of == ssid || replace_all(replace_all(r.ssid_of, "\\:", ":"), "\\\\", "\\") == ssid)
            uuids.push_back(r.uuid);
    }
    if (uuids.empty()) return Json::obj({{"ok", false}});
    std::vector<std::string> argv = {"nmcli", "connection", "delete", "uuid"};
    argv.insert(argv.end(), uuids.begin(), uuids.end());
    sh(argv, 30);
    // real success: none of them is still saved
    Run left = sh({"nmcli", "-t", "-f", "UUID", "connection"});
    if (left.rc != 0) return Json::obj({{"ok", false}});
    for (auto &l : lines(left.out))
        if (std::find(uuids.begin(), uuids.end(), strip(l)) != uuids.end()) return Json::obj({{"ok", false}});
    return Json::obj({{"ok", true}});
}

Json vpn(const std::string &name, bool on) {
    return Json::obj({{"ok", sh({"nmcli", "connection", on ? "up" : "down", "id", name}, 30).rc == 0}});
}

// ---- network properties (Settings › Network & internet › Properties; KDE's network window had these) ----
// The connection in use (Wi-Fi or Ethernet): IPv4 automatic / manual, DNS servers, metered. Changes go through
// `nmcli connection modify` and are applied to the device at once (`device reapply`, without dropping the link).
Json props() {
    Active a;
    if (!active_conn(a)) return Json::obj({{"conn", nullptr}});
    Fields c, live;
    parallel({[&] {
                  c = fields({"nmcli", "-t", "-f", "ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns,ipv4.ignore-auto-dns,connection.metered",
                              "connection", "show", "uuid", a.uuid});
              },
              [&] { live = fields({"nmcli", "-t", "-f", "IP4.ADDRESS,IP4.GATEWAY,IP4.DNS", "device", "show", a.dev}); }});
    std::string addr = strip(split_at(c.get("ipv4.addresses"), ',')[0]);
    size_t sl = addr.find('/');
    std::string ip = addr.substr(0, sl), prefix = sl == std::string::npos ? "" : addr.substr(sl + 1);
    std::string now = live.get("IP4.ADDRESS[1]");
    size_t nsl = now.find('/');
    std::string now_ip = now.substr(0, nsl), now_prefix = nsl == std::string::npos ? "" : now.substr(nsl + 1);
    std::string pre = !prefix.empty() ? prefix : now_prefix;
    int pfx = pre.empty() ? 24 : py_int(Json(pre));
    if (pfx < 0) pfx = 24;   // Python's int() raised here; a garbled value falls back to the default instead
    std::string gw = c.get("ipv4.gateway");
    if (gw.empty()) gw = live.get("IP4.GATEWAY");
    Json dns = Json::arr();
    for (auto &x : split_at(c.get("ipv4.dns"), ','))
        if (!strip(x).empty()) dns.push(strip(x));
    return Json::obj({{"conn", Json::obj({{"name", a.name}, {"uuid", a.uuid},
                                          {"type", a.type == "802-11-wireless" ? "wifi" : "ethernet"}, {"dev", a.dev}})},
                      {"manual", c.get("ipv4.method") == "manual"},
                      {"ip", ip.empty() ? now_ip : ip},
                      {"prefix", pfx},
                      {"gateway", gw},
                      {"dns", dns},
                      {"dnsNow", Json::strs(live.dns)},
                      {"metered", c.get("connection.metered") == "yes"}});
}

// IP assignment: automatic (DHCP) or a fixed address / prefix / gateway
Json set_ipv4(const std::string &uuid, bool manual, const std::string &ip, const Json &prefix, const std::string &gateway) {
    if (!manual) return apply(uuid, {"ipv4.method", "auto", "ipv4.addresses", "", "ipv4.gateway", ""});
    std::string a = ip4(ip), gw = gateway.empty() ? "" : ip4(gateway);
    int p = py_int(prefix);
    if (a.empty() || p < 1 || p > 32 || (!gateway.empty() && gw.empty())) return format_err();
    return apply(uuid, {"ipv4.method", "manual", "ipv4.addresses", a + "/" + std::to_string(p), "ipv4.gateway", gw});
}

// DNS servers: [] = the ones the network gives (DHCP); else these, and the network's own are ignored
Json set_dns(const std::string &uuid, const Json &servers) {
    std::vector<std::string> list;
    if (servers.is_str()) {
        list = split_ws(replace_all(servers.s(), ",", " "));
    } else {
        for (auto &s : servers.items()) list.push_back(s.s());   // a non-string is no address (fails as in Python)
    }
    std::string joined;
    for (auto &s : list) {
        std::string a = ip4(s);
        if (a.empty()) return format_err();
        joined += (joined.empty() ? "" : ",") + a;
    }
    if (list.size() > 3) return format_err();
    if (list.empty()) return apply(uuid, {"ipv4.dns", "", "ipv4.ignore-auto-dns", "no"});
    return apply(uuid, {"ipv4.dns", joined, "ipv4.ignore-auto-dns", "yes"});
}

// metered connection: apps that care (updates, Store downloads, Flatpak) hold back their big downloads
Json set_metered(const std::string &uuid, bool on) {
    return Json::obj({{"ok", sh({"nmcli", "connection", "modify", "uuid", uuid, "connection.metered", on ? "yes" : "no"}, 30).rc == 0}});
}

// ---- proxy: KDE's system proxy (kioslaverc [Proxy Settings]), read by KDE apps, Chromium-based browsers and
// Firefox set to "use system proxy settings"
Json proxy() {
    const char *G = "Proxy Settings";
    std::string t = kread("kioslaverc", G, "ProxyType", "0");
    std::string mode = t == "1" ? "manual" : t == "2" ? "pac" : "none";
    // "http://host 8080" (KDE's own form) or "http://host:8080"
    std::string hp = kread("kioslaverc", G, "httpProxy", "");
    size_t sch = hp.find("://");
    if (sch != std::string::npos) hp = hp.substr(sch + 3);
    hp = strip(hp);
    char sep = hp.find(' ') != std::string::npos ? ' ' : ':';
    std::string host = hp, port;
    size_t at = hp.rfind(sep);
    if (at != std::string::npos) { host = hp.substr(0, at); port = hp.substr(at + 1); }
    return Json::obj({{"mode", mode}, {"host", strip(host)}, {"port", strip(port)},
                      {"pac", kread("kioslaverc", G, "Proxy Config Script", "")},
                      {"noProxy", kread("kioslaverc", G, "NoProxyFor", "")}});
}

Json set_proxy(const std::string &mode, const std::string &host_in, const std::string &port_in, const std::string &pac_in,
               const std::string &no_proxy) {
    if (mode != "none" && mode != "manual" && mode != "pac") return Json::obj({{"ok", false}});
    const char *G = "Proxy Settings";
    if (mode == "manual") {
        std::string host = strip(host_in), port = strip(port_in);
        bool host_ok = !host.empty() && host.size() <= 253 &&
                       std::all_of(host.begin(), host.end(), [](char c) { return is_alnum(c) || c == '.' || c == '-'; });
        // port.isdigit() and 0 < int(port) < 65536; int() takes leading zeros ("0080")
        size_t z = port.find_first_not_of('0');
        long long pn = !all_digits(port) ? -1 : z == std::string::npos ? 0 : parse_uint(std::string_view(port).substr(z), 65535);
        if (!host_ok || pn < 1 || pn > 65535) return format_err();
        // checked before anything is written (Python's '$' also let one trailing newline through)
        std::string_view np = no_proxy;
        if (ends(np, "\n")) np.remove_suffix(1);
        if (!std::all_of(np.begin(), np.end(), [](char c) { return is_alnum(c) || std::string_view(".,*_ -").find(c) != std::string_view::npos; }))
            return format_err();
        std::string v = "http://" + host + " " + port;
        for (const char *k : {"httpProxy", "httpsProxy", "ftpProxy"}) kwrite("kioslaverc", G, k, v);
        std::string npv = strip(no_proxy);
        kwrite("kioslaverc", G, "NoProxyFor", npv.empty() ? "localhost,127.0.0.1" : npv);
    } else if (mode == "pac") {
        std::string pac = strip(pac_in);
        std::string_view rest;
        bool scheme = false;
        for (const char *s : {"http://", "https://", "file://"})
            if (starts(pac, s)) { rest = std::string_view(pac).substr(std::string_view(s).size()); scheme = true; break; }
        bool ok = scheme && !rest.empty() && std::none_of(rest.begin(), rest.end(), [](char c) {
            return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1c && c <= 0x1f);   // \S
        });
        if (!ok) return format_err();
        kwrite("kioslaverc", G, "Proxy Config Script", pac);
    }
    bool ok = kwrite("kioslaverc", G, "ProxyType", mode == "none" ? "0" : mode == "manual" ? "1" : "2");
    // running KDE programs read the proxy again
    sh({"dbus-send", "--session", "--type=signal", "/KIO/Scheduler", "org.kde.KIO.Scheduler.reparseSlaveConfiguration", "string:"}, 5);
    return Json::obj({{"ok", ok}});
}

// ---- mobile hotspot: share this PC's connection over its Wi-Fi (a NetworkManager access point, shared IPv4) ----
Json hotspot() {
    std::vector<std::vector<std::string>> wifi;
    for (auto &l : lines(out({"nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"}))) {
        auto p = nm_split(l);
        if (p.size() >= 4 && p[1] == "wifi") wifi.push_back(std::move(p));
    }
    bool on = std::any_of(wifi.begin(), wifi.end(), [](const auto &p) { return p[3] == HOTSPOT; });
    std::string ssid = kread("delayosrc", "Hotspot", "SSID", "");
    if (ssid.empty()) {
        char h[256] = {};
        if (gethostname(h, sizeof h - 1) == 0) ssid = h;
        if (ssid.empty()) ssid = "DelayOS";
    }
    // with one Wi-Fi card the hotspot takes it over: the Wi-Fi connection drops while it is on
    bool drops = wifi.size() < 2 && std::any_of(wifi.begin(), wifi.end(), [](const auto &p) {
        return starts(p[2], "connected") && p[3] != HOTSPOT;
    });
    return Json::obj({{"hasWifi", !wifi.empty()}, {"on", on}, {"ssid", ssid}, {"dropsWifi", drops}});
}

// Start (ssid, WPA2 password of 8-63 characters) or stop the hotspot. The password never goes on a command line:
// as in connect(), nmcli gets it from a 0600 file in the runtime folder and NetworkManager stores it.
Json set_hotspot(bool on, const std::string &ssid_in, const std::string &password) {
    if (!on) return Json::obj({{"ok", sh({"nmcli", "connection", "down", "id", HOTSPOT}, 20).rc == 0}});
    std::string ssid = strip(ssid_in);
    size_t pl = u8len(password);
    if (ssid.empty() || ssid.size() > 32 || pl < 8 || pl > 63 || password.find('\n') != std::string::npos) return format_err();
    std::string dev;
    for (auto &l : lines(out({"nmcli", "-t", "-f", "DEVICE,TYPE", "device"}))) {
        auto p = nm_split(l);
        if (p.size() >= 2 && p[1] == "wifi") { dev = p[0]; break; }
    }
    if (dev.empty()) return Json::obj({{"ok", false}, {"msg", "nowifi"}});
    sh({"nmcli", "connection", "delete", "id", HOTSPOT}, 15);   // a new profile each time: new name / password
    Run r = sh({"nmcli", "connection", "add", "type", "wifi", "ifname", dev, "con-name", HOTSPOT, "autoconnect", "no",
                "ssid", ssid, "802-11-wireless.mode", "ap", "802-11-wireless.band", "bg", "ipv4.method", "shared",
                "ipv6.method", "ignore", "wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.proto", "rsn",
                "wifi-sec.pairwise", "ccmp", "wifi-sec.group", "ccmp"}, 20, c_env());
    if (r.rc != 0) return Json::obj({{"ok", false}, {"msg", strip(r.out)}});
    kwrite("delayosrc", "Hotspot", "SSID", ssid);
    r = nm_with_secret({"nmcli", "--wait", "40", "connection", "up", "id", HOTSPOT}, ".delay-hotspot-",
                       "802-11-wireless-security.psk:" + password + "\n", 45);
    if (r.rc != 0) sh({"nmcli", "connection", "delete", "id", HOTSPOT}, 15);
    return Json::obj({{"ok", r.rc == 0}, {"msg", strip(r.out)}});
}

SB_FN("net.firewall", [](const Json &) -> Json { return firewall(); });
SB_FN("net.state", [](const Json &) -> Json { return state(); });
SB_FN("net.wifi_list", [](const Json &a) -> Json { return wifi_list(a[size_t{0}].b(false)); });
SB_FN("net.set_wifi", [](const Json &a) -> Json { return set_wifi(a[size_t{0}].b(false)); });
SB_FN("net.set_airplane", [](const Json &a) -> Json { return set_airplane(a[size_t{0}].b(false)); });
SB_FN("net.connect", [](const Json &a) -> Json { return connect(a[size_t{0}].s(), a[1].s()); });
SB_FN("net.disconnect", [](const Json &a) -> Json { return disconnect(a[size_t{0}].s()); });
SB_FN("net.forget", [](const Json &a) -> Json { return forget(a[size_t{0}].s()); });
SB_FN("net.vpn", [](const Json &a) -> Json { return vpn(a[size_t{0}].s(), a[1].b(false)); });
SB_FN("net.props", [](const Json &) -> Json { return props(); });
SB_FN("net.set_ipv4", [](const Json &a) -> Json {
    return set_ipv4(a[size_t{0}].s(), a[1].b(false), a[2].s(), a[3].is_null() ? Json(24) : a[3], a[4].s());
});
SB_FN("net.set_dns", [](const Json &a) -> Json { return set_dns(a[size_t{0}].s(), a[1]); });
SB_FN("net.set_metered", [](const Json &a) -> Json { return set_metered(a[size_t{0}].s(), a[1].b(false)); });
SB_FN("net.proxy", [](const Json &) -> Json { return proxy(); });
SB_FN("net.set_proxy", [](const Json &a) -> Json { return set_proxy(a[size_t{0}].s(), a[1].s(), a[2].s(), a[3].s(), a[4].s()); });
SB_FN("net.hotspot", [](const Json &) -> Json { return hotspot(); });
SB_FN("net.set_hotspot", [](const Json &a) -> Json { return set_hotspot(a[size_t{0}].b(false), a[1].s(), a[2].s()); });

} // namespace ds::settings::sb::net
