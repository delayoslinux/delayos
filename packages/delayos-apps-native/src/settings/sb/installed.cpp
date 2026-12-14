// 하는 일: 설치된 앱 목록(메뉴 앱 + pacman 패키지·크기 + flatpak)과 앱 제거 명령 줄을 만들어요.
// 부르는 곳: 설정 페이지 Installed (ctx->call("pkgs.installed_apps" / "pkgs.uninstall_argv")), 시험 도구 sbcli.
// Port of installed_apps / uninstall_argv of apps/syskit/pkgs.py (the menu scan is S6's defaultapps::desktop_apps).
#include <algorithm>
#include <climits>
#include <cstring>
#include <cstdlib>
#include <map>
#include <set>
#include <thread>
#include "defaultapps.h"
#include "sbkit.h"

namespace ds::settings::sb::installed {
namespace {

const char *HELPER = "/usr/lib/delayos/delay-sys-helper";

// pkgs._human: B / KB whole, MB / GB one decimal, then TB
std::string human(double n) {
    static const char *u[] = {"B", "KB", "MB", "GB"};
    char b[64];
    for (int i = 0; i < 4; i++) {
        if (n < 1024) {
            snprintf(b, sizeof b, i < 2 ? "%.0f %s" : "%.1f %s", n, u[i]);
            return b;
        }
        n /= 1024;
    }
    snprintf(b, sizeof b, "%.1f TB", n);
    return b;
}

// pkgs._size_to_bytes: "12.5 MiB", "1,2 GB", "300 B"
long long size_to_bytes(const std::string &s0) {
    std::string s = strip(s0);
    size_t i = 0;
    while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == ',')) i++;
    if (!i) return 0;
    std::string numtxt = replace_all(s.substr(0, i), ",", ".");
    size_t j = i;
    while (j < s.size() && isspace((unsigned char)s[j])) j++;
    // ([KMGT]?i?B)
    std::string unit;
    size_t k = j;
    if (k < s.size() && strchr("KMGT", s[k])) unit += s[k++];
    if (k < s.size() && s[k] == 'i') unit += s[k++];
    if (k < s.size() && s[k] == 'B') unit += s[k++];
    else return 0;
    // Python float() of "1.2.3" raises: the whole call failed there; such text does not come from pacman/flatpak
    char *end = nullptr;
    double v = strtod(numtxt.c_str(), &end);
    static const std::map<std::string, double> mul = {{"B", 1}, {"KiB", 1024.0}, {"KB", 1000.0}, {"MiB", 1048576.0}, {"MB", 1e6},
                                                      {"GiB", 1073741824.0}, {"GB", 1e9}, {"TiB", 1099511627776.0}};
    auto it = mul.find(unit);
    return (long long)(v * (it == mul.end() ? 1 : it->second));
}

// PROTECTED: never offer to remove these (desktop / core); DelayStrap is a Store app, removable
bool protected_pkg(const std::string &p) {
    static const char *pre[] = {"plasma-", "kwin", "systemd", "linux", "glibc", "pacman", "filesystem", "sddm", "kde-", "kio", "dolphin",
                                "konsole", "xdg-", "qt6-", "python", "bash", "coreutils", "mesa", "pipewire", "networkmanager"};
    for (auto *x : pre) if (starts(p, x)) return true;
    return starts(p, "delayos") && !starts(p, "delayos-delaystrap");
}

std::vector<std::string> fields_tab(const std::string &l) {
    std::vector<std::string> v;
    size_t a = 0;
    for (;;) {
        size_t b = l.find('\t', a);
        v.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    return v;
}

Json installed_apps() {
    // the flatpak list runs beside the .desktop scan and the two pacman calls
    std::string flist;
    std::thread ft([&] { flist = out({"flatpak", "list", "--app", "--columns=application,size,version,installation"}, 20); });
    auto apps = defaultapps::desktop_apps();
    std::vector<std::string> sysfiles;
    for (auto &a : apps) if (a.source == "pacman") sysfiles.push_back(a.file);
    std::map<std::string, std::pair<std::string, std::string>> owners;
    if (!sysfiles.empty()) {
        std::vector<std::string> argv = {"pacman", "-Qo"};
        argv.insert(argv.end(), sysfiles.begin(), sysfiles.end());
        auto r = sh(argv, 20, {{"LC_ALL", "C"}});   // read by its English words
        for (auto &l : lines(r.out)) {
            size_t p = l.find(" is owned by ");
            if (p == std::string::npos || p == 0) continue;
            auto f = split_ws(l.substr(p + 13));
            if (f.size() < 2) continue;
            owners[l.substr(0, p)] = {f[0], f[1]};
        }
    }
    std::set<std::string> pk;
    for (auto &[f, o] : owners) pk.insert(o.first);
    std::map<std::string, long long> sizes;
    if (!pk.empty()) {
        std::vector<std::string> argv = {"pacman", "-Qi"};
        argv.insert(argv.end(), pk.begin(), pk.end());
        auto r = sh(argv, 20, {{"LC_ALL", "C"}});
        std::string name;
        for (auto &l : lines(r.out)) {
            size_t c = l.find(':');
            if (starts(l, "Name")) name = c == std::string::npos ? "" : strip(l.substr(c + 1));
            else if (starts(l, "Installed Size") && !name.empty() && c != std::string::npos) sizes[name] = size_to_bytes(l.substr(c + 1));
        }
    }
    ft.join();
    struct F { long long bytes; std::string ver, scope; };
    std::map<std::string, F> fsz;
    for (auto &l : lines(flist)) {
        auto p = fields_tab(l);
        if (p.size() >= 2) fsz[p[0]] = {size_to_bytes(replace_all(p[1], "\xc2\xa0", " ")), p.size() > 2 ? p[2] : "", p.size() > 3 ? p[3] : "system"};
    }
    struct A { Json j; std::string key; };
    std::vector<A> res;
    for (auto &a : apps) {
        // the KDE System Settings launchers sit next to DelayOS Settings: two "시스템 설정" in the list
        if (a.file.size() >= 20 && (ends(a.file, "/systemsettings.desktop") || ends(a.file, "/kdesystemsettings.desktop") || ends(a.file, "/org.kde.plasma.settings.open.desktop") || ends(a.file, "/foot.desktop") || ends(a.file, "/foot-server.desktop") || ends(a.file, "/footclient.desktop") || ends(a.file, "/org.kde.dolphin.desktop"))) continue;
        Json j = Json::obj({{"name", a.name}, {"icon", a.icon}, {"exec", a.exec}, {"comment", a.comment}, {"file", a.file},
                            {"id", a.id}, {"categories", a.categories}, {"source", a.source}});
        long long bytes = 0;
        if (a.source == "flatpak") {
            auto it = fsz.find(a.id);
            F s = it == fsz.end() ? F{0, "", "system"} : it->second;
            bytes = s.bytes;
            j.set("pkg", a.id).set("bytes", bytes).set("version", s.ver).set("scope", s.scope).set("removable", true);
        } else if (owners.count(a.file)) {
            auto &[pkg, ver] = owners[a.file];
            bytes = sizes.count(pkg) ? sizes[pkg] : 0;
            j.set("pkg", pkg).set("version", ver).set("bytes", bytes).set("removable", !protected_pkg(pkg));
        } else {
            // a launcher in the home folder (AppImage, wine shortcut …): its .desktop file is what 제거 takes away
            j.set("pkg", a.source == "user" ? a.file : "").set("version", "").set("bytes", 0).set("removable", a.source == "user");
        }
        j.set("size", bytes ? human(double(bytes)) : "");
        res.push_back({std::move(j), lower(a.name)});
    }
    std::stable_sort(res.begin(), res.end(), [](const A &x, const A &y) { return x.key < y.key; });
    Json r = Json::arr();
    for (auto &a : res) r.push(std::move(a.j));
    return r;
}

std::string realpath_s(const std::string &p) {
    char b[PATH_MAX];
    if (::realpath(p.c_str(), b)) return b;
    // Python realpath of a missing path: the path made absolute (good enough: it fails isfile below)
    return p;
}

Json uninstall_argv(const std::string &source, const std::string &pkg, const std::string &scope) {
    if (source == "flatpak")
        return Json::strs({"flatpak", "uninstall", "-y", "--noninteractive", scope == "user" ? "--user" : "--system", pkg});
    if (source == "user") {
        // own launcher: to the trash (no password)
        std::string h = realpath_s(home()) + "/";
        std::string f = realpath_s(pkg);
        if (!(starts(f, h) && ends(f, ".desktop") && is_file(f))) return Json::strs({"false"});
        return Json::strs({"sh", "-c", "gio trash -- \"$1\" 2>/dev/null || rm -f -- \"$1\" || exit 1; update-desktop-database -q \"$(dirname \"$1\")\" 2>/dev/null; exit 0",
                           "sh", f});
    }
    return Json::strs({"pkexec", HELPER, "remove", pkg});
}

} // namespace

SB_FN("pkgs.installed_apps", [](const Json &) -> Json { return installed_apps(); });
SB_FN("pkgs.uninstall_argv", [](const Json &a) -> Json {
    return uninstall_argv(a[size_t{0}].s(), a[1].s(), a.size() > 2 ? a[2].s() : "system");
});

} // namespace ds::settings::sb::installed
