// Advanced network settings through nmcli (KDE's kcm_networkmanagement window had these): VPN list / import /
// connect / rename / delete, IPv6 per connection, work Wi-Fi (802.1X), every saved connection.
// Port of apps/settings/sb/netadv.py, same results. Secrets (802.1X passwords, WireGuard keys) never go on a
// command line and are never logged. Fixed on the way: a .conf that is not a WireGuard file (no [Interface])
// is refused as the wrong type ("type") instead of being handed to nmcli and failing as "import".
#include "netadv.h"

#include "net.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <functional>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

namespace ds::settings::sb::netadv {

using net::HOTSPOT;
using net::nm_split;
using net::nm_uuid;

namespace {

const char *const VPN_DIRS[] = {"/usr/lib/NetworkManager/VPN", "/etc/NetworkManager/VPN"};
const Env &c_env() { static const Env e = {{"LC_ALL", "C"}}; return e; }

using Row = std::vector<std::string>;   // name, uuid, type, device, active

// VPN import types this PC can handle: WireGuard is built into NetworkManager; OpenVPN only with the
// NetworkManager-openvpn plugin (networkmanager-openvpn, not in the DelayOS package list)
std::vector<std::string> plugins() {
    std::vector<std::string> res = {"wireguard"};
    if (std::any_of(std::begin(VPN_DIRS), std::end(VPN_DIRS),
                    [](const char *d) { return exists(std::string(d) + "/nm-openvpn-service.name"); }))
        res.push_back("openvpn");
    return res;
}

// every saved connection (loopback left out)
std::vector<Row> conns() {
    std::vector<Row> rows;
    for (auto &line : lines(out({"nmcli", "-t", "-f", "NAME,UUID,TYPE,DEVICE,ACTIVE", "connection", "show"}))) {
        auto p = nm_split(line);
        if (p.size() >= 5 && p[2] != "loopback") rows.push_back(std::move(p));
    }
    return rows;
}

std::string vpn_kind(const std::string &uuid) {
    std::string st = out({"nmcli", "-t", "-g", "vpn.service-type", "connection", "show", "uuid", uuid});
    if (st.empty()) return "vpn";
    size_t d = st.rfind('.');
    return d == std::string::npos ? st : st.substr(d + 1);   // org.freedesktop.NetworkManager.openvpn -> openvpn
}

bool uuid_ok(const std::string &uuid) { return uuid.size() == 36 && nm_uuid("(" + uuid + ")") == uuid; }

size_t u8len(std::string_view s) {   // Python len() of the decoded str
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// a new file (never an existing one or a link) with mode 0600
bool write_new(const std::string &path, const std::string &data) {
    int fd = ::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    bool ok = true;
    for (size_t off = 0; off < data.size();) {
        ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        off += (size_t)n;
    }
    if (::close(fd) != 0) ok = false;
    if (!ok) ::unlink(path.c_str());
    return ok;
}

Json fail(const char *msg) { return Json::obj({{"ok", false}, {"msg", msg}}); }

} // namespace

// vpns: VPN / WireGuard profiles; ipv6: the connections in use with their IPv6 switch; all: every saved
// connection; plugins: what 'Add VPN' may import; hasWifi for the 802.1X form.
Json state() {
    std::vector<Row> rows;
    std::string devs;
    parallel({[&] { rows = conns(); }, [&] { devs = out({"nmcli", "-t", "-f", "DEVICE,TYPE", "device"}); }});
    std::vector<const Row *> vrows, arows;
    for (auto &p : rows) {
        if (p[2] == "vpn" || p[2] == "wireguard") vrows.push_back(&p);
        if (p[4] == "yes" && !p[3].empty() && p[2] != "vpn" && p[0] != HOTSPOT) arows.push_back(&p);
    }
    // every lookup (VPN kind per "vpn" profile, IPv6 method per connection in use) runs side by side
    std::vector<std::string> kinds(vrows.size()), methods(arows.size());
    std::vector<std::function<void()>> calls;
    for (size_t i = 0; i < vrows.size(); ++i)
        if ((*vrows[i])[2] == "vpn") calls.push_back([&, i] { kinds[i] = vpn_kind((*vrows[i])[1]); });
    for (size_t i = 0; i < arows.size(); ++i)
        calls.push_back([&, i] { methods[i] = out({"nmcli", "-t", "-g", "ipv6.method", "connection", "show", "uuid", (*arows[i])[1]}); });
    if (!calls.empty()) parallel(calls);
    Json vpns = Json::arr();
    for (size_t i = 0; i < vrows.size(); ++i) {
        const Row &p = *vrows[i];
        vpns.push(Json::obj({{"name", p[0]}, {"uuid", p[1]}, {"kind", p[2] == "vpn" ? kinds[i] : std::string("wireguard")},
                             {"active", p[4] == "yes"}}));
    }
    Json ipv6 = Json::arr();
    for (size_t i = 0; i < arows.size(); ++i) {
        const Row &p = *arows[i];
        const std::string &m = methods[i];
        ipv6.push(Json::obj({{"name", p[0]}, {"uuid", p[1]}, {"type", p[2]}, {"dev", p[3]}, {"method", m},
                             {"on", m != "disabled" && m != "ignore"}}));
    }
    Json alls = Json::arr();
    for (auto &p : rows)
        alls.push(Json::obj({{"name", p[0]}, {"uuid", p[1]}, {"type", p[2]}, {"active", p[4] == "yes"}, {"dev", p[3]}}));
    bool has_wifi = false;
    for (auto &l : lines(devs)) {
        auto q = nm_split(l);
        if (q.size() >= 2 && q[1] == "wifi") { has_wifi = true; break; }
    }
    return Json::obj({{"vpns", vpns}, {"ipv6", ipv6}, {"all", alls}, {"plugins", Json::strs(plugins())}, {"hasWifi", has_wifi}});
}

// Connect / disconnect a profile. A VPN that needs a password asks for it through the session's secret agent
// (plasma-nm).
Json up(const std::string &uuid, bool on) {
    if (!uuid_ok(uuid)) return Json::obj({{"ok", false}});
    return Json::obj({{"ok", sh({"nmcli", "--wait", "60", "connection", on ? "up" : "down", "uuid", uuid}, 90, c_env()).rc == 0}});
}

Json remove(const std::string &uuid) {
    if (!uuid_ok(uuid)) return Json::obj({{"ok", false}});
    return Json::obj({{"ok", sh({"nmcli", "connection", "delete", "uuid", uuid}, 20, c_env()).rc == 0}});
}

Json rename(const std::string &uuid, const std::string &name_in) {
    std::string name = strip(name_in);
    if (!uuid_ok(uuid) || name.empty() || u8len(name) > 100 || name.find('\n') != std::string::npos) return fail("format");
    return Json::obj({{"ok", sh({"nmcli", "connection", "modify", "uuid", uuid, "connection.id", name}, 20, c_env()).rc == 0}});
}

// Add VPN: a WireGuard .conf or (with the plugin) an OpenVPN .ovpn file. The profile is added with autoconnect
// off (the owner connects it here). WireGuard names the interface after the file, which must be a valid
// interface name (15 characters): the file is copied under such a name to a private folder first.
Json vpn_import(const std::string &path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > (1 << 20)) return fail("file");
    // os.path.splitext of the file name: leading dots do not start an extension
    std::string base = basename(path), stem = base, ext;
    size_t dot = base.rfind('.');
    if (dot != std::string::npos && base.find_first_not_of('.') < dot) { stem = base.substr(0, dot); ext = lower(base.substr(dot)); }
    std::string kind = ext == ".conf" ? "wireguard" : ext == ".ovpn" ? "openvpn" : "";
    if (kind.empty()) return fail("type");
    auto pl = plugins();
    if (std::find(pl.begin(), pl.end(), kind) == pl.end()) return fail("plugin");
    std::string src = path, tmpdir;
    if (kind == "wireguard") {
        std::string data;
        if (!read_file(path, data, 1u << 20)) return fail("file");
        // every .conf used to count as WireGuard; another kind of .conf is the wrong file type
        if (!contains(data, "[Interface]")) return fail("type");
        std::string clean;
        for (char c : stem)
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') clean += c;
        clean = clean.substr(0, 15);
        if (clean.empty()) clean = "wg0";
        std::set<std::string> taken;
        for (auto &p : conns()) taken.insert(p[0]);
        for (auto &n : list_dir("/sys/class/net")) taken.insert(n);
        std::string name = clean;
        for (int n = 2; taken.count(name); ++n) {
            std::string sfx = std::to_string(n);
            name = clean.substr(0, 15 - sfx.size()) + sfx;
        }
        std::string tmpl = runtime_dir() + "/.delay-vpn-XXXXXX";
        if (!mkdtemp(tmpl.data())) return fail("file");   // 0700
        tmpdir = tmpl;
        src = tmpdir + "/" + name + ".conf";
        if (!write_new(src, data)) {
            ::rmdir(tmpdir.c_str());
            return fail("file");
        }
    }
    Run r = sh({"nmcli", "connection", "import", "type", kind, "file", src}, 30, c_env());
    if (!tmpdir.empty()) {
        ::unlink(src.c_str());
        ::rmdir(tmpdir.c_str());
    }
    std::string u = nm_uuid(r.out);
    if (r.rc != 0 || u.empty()) return fail("import");
    sh({"nmcli", "connection", "modify", "uuid", u, "connection.autoconnect", "no"}, 20, c_env());
    return Json::obj({{"ok", true}, {"uuid", u}});
}

// IPv6 of one connection: auto (on) or disabled (off), applied to its device at once
Json set_ipv6(const std::string &uuid, bool on) {
    if (!uuid_ok(uuid)) return Json::obj({{"ok", false}});
    if (sh({"nmcli", "connection", "modify", "uuid", uuid, "ipv6.method", on ? "auto" : "disabled"}, 30, c_env()).rc != 0)
        return Json::obj({{"ok", false}});
    for (auto &l : lines(out({"nmcli", "-t", "-f", "UUID,DEVICE", "connection", "show", "--active"}))) {
        auto p = nm_split(l);
        if (p.size() >= 2 && p[0] == uuid && !p[1].empty()) {
            if (sh({"nmcli", "device", "reapply", p[1]}, 30, c_env()).rc != 0)
                sh({"nmcli", "--wait", "40", "connection", "up", "uuid", uuid}, 45, c_env());
            break;
        }
    }
    return Json::obj({{"ok", true}});
}

// Work Wi-Fi (WPA2/3-Enterprise, 802.1X): PEAP or TTLS with MSCHAPv2 inside. The password goes to nmcli in a
// 0600 file in the runtime folder (as net::connect does) and NetworkManager stores it in the profile; a profile
// that could not connect is deleted again.
Json enterprise(const std::string &ssid_in, const std::string &eap_in, const std::string &identity_in,
                const std::string &password, const std::string &anon_in, const std::string &ca) {
    std::string ssid = strip(ssid_in), identity = strip(identity_in), anon = strip(anon_in), eap = lower(eap_in);
    auto nl = [](const std::string &s) { return s.find('\n') != std::string::npos; };
    if (ssid.empty() || ssid.size() > 32 || (eap != "peap" && eap != "ttls") || identity.empty() || password.empty() ||
        nl(ssid) || nl(identity) || nl(anon) || nl(password) || (ca != "none" && ca != "system"))
        return fail("format");
    std::set<std::string> names;
    for (auto &p : conns()) names.insert(p[0]);
    std::string name = ssid;
    for (int n = 2; names.count(name); ++n) name = ssid + " " + std::to_string(n);
    std::vector<std::string> args = {"nmcli", "connection", "add", "type", "wifi", "con-name", name, "ssid", ssid,
                                     "wifi-sec.key-mgmt", "wpa-eap", "802-1x.eap", eap, "802-1x.phase2-auth", "mschapv2",
                                     "802-1x.identity", identity, "802-1x.password-flags", "0",
                                     "802-1x.system-ca-certs", ca == "system" ? "yes" : "no"};
    if (!anon.empty()) {
        args.push_back("802-1x.anonymous-identity");
        args.push_back(anon);
    }
    Run r = sh(args, 20, c_env());
    std::string uuid = nm_uuid(r.out);
    if (r.rc != 0 || uuid.empty()) return fail("add");
    r = net::nm_with_secret({"nmcli", "--wait", "40", "connection", "up", "uuid", uuid}, ".delay-8021x-",
                            "802-1x.password:" + password + "\n", 45);
    if (r.rc != 0) {
        sh({"nmcli", "connection", "delete", "uuid", uuid}, 15, c_env());
        return fail("connect");
    }
    return Json::obj({{"ok", true}});
}

SB_FN("netadv.state", [](const Json &) -> Json { return state(); });
SB_FN("netadv.up", [](const Json &a) -> Json { return up(a[size_t{0}].s(), a[1].b(false)); });
SB_FN("netadv.delete", [](const Json &a) -> Json { return remove(a[size_t{0}].s()); });
SB_FN("netadv.rename", [](const Json &a) -> Json { return rename(a[size_t{0}].s(), a[1].s()); });
SB_FN("netadv.vpn_import", [](const Json &a) -> Json { return vpn_import(a[size_t{0}].s()); });
SB_FN("netadv.set_ipv6", [](const Json &a) -> Json { return set_ipv6(a[size_t{0}].s(), a[1].b(false)); });
SB_FN("netadv.enterprise", [](const Json &a) -> Json {
    return enterprise(a[size_t{0}].s(), a[1].s(), a[2].s(), a[3].s(), a[4].s(), a[5].is_null() ? std::string("system") : a[5].s());
});

} // namespace ds::settings::sb::netadv
