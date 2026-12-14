// Notifications: do not disturb, the global toggles and per-app notifications (plasmanotifyrc).
// Port of the notification parts of apps/settings/sb/system.py. Same results, same rules:
//  - writes go through `kwriteconfig6 --notify`: running Plasma parts that watch the file (KConfigWatcher) see
//    the change at once; every setter answers the real result of its writes (13aaaa9: they used to answer ok
//    always);
//  - DND "on" is Until=2100-01-01 (effectively forever); a timed DND set elsewhere shows as on until it ends.
#include "notify.h"

#include <algorithm>
#include <climits>
#include <ctime>
#include <dirent.h>
#include <locale.h>
#include <set>
#include <unordered_set>
#include <vector>
#include <wctype.h>

namespace ds::settings::sb::notify {
namespace {

using G = std::vector<std::string>;   // nested groups

// system.py _read: the file's text stripped, "" when it cannot be read
std::string read(const std::string &p) {
    std::string s;
    if (is_dir(p) || !read_file(p, s)) return "";
    return strip(s);
}

// re.findall(r"^\[Applications\]\[([^\]]+)\]", text, re.M), as a sorted set: ids of the apps with a group
std::set<std::string> app_groups(const std::string &text) {
    static const std::string pre = "[Applications][";
    std::set<std::string> ids;
    size_t p = 0;
    while (p < text.size()) {
        if (text.compare(p, pre.size(), pre) == 0) {
            size_t a = p + pre.size(), b = text.find(']', a);
            if (b != std::string::npos && b > a) ids.insert(text.substr(a, b - a));   // [^\]]+ may span lines, like re
        }
        p = text.find('\n', p);
        if (p == std::string::npos) break;
        ++p;
    }
    return ids;
}

std::string plasmanotifyrc() { return home() + "/.config/plasmanotifyrc"; }

// 방해 금지가 끝나는 시각(until)이 지금보다 뒤면 켜져 있는 거예요. KConfig stores dates as "Y,M,D,h,m,s"; older
// DelayOS builds wrote ISO "Y-M-DTh:m:s".
bool dnd_active(const std::string &until) {
    std::vector<long long> p;
    std::string tok;
    auto flush = [&] {
        bool digits = !tok.empty() && std::all_of(tok.begin(), tok.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (digits) {
            long long v = 0;
            for (char c : tok) {
                if (v > (LLONG_MAX - 9) / 10) { v = LLONG_MAX; break; }   // Python ints have no limit
                v = v * 10 + (c - '0');
            }
            p.push_back(v);
        }
        tok.clear();
    };
    for (char c : strip(until)) {
        if (c == ',' || c == '-' || c == 'T' || c == ':') flush();
        else tok += c;
    }
    flush();
    if (p.size() < 3) return false;
    if (p.size() < 6) p.resize(6, 0);
    time_t now = time(nullptr);
    struct tm t {};
    localtime_r(&now, &t);
    const long long n[6] = {t.tm_year + 1900LL, t.tm_mon + 1LL, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec};
    return std::lexicographical_compare(n, n + 6, p.begin(), p.begin() + 6);   // until > now
}

// kwriteconfig6 --notify: running Plasma parts that watch the file (KConfigWatcher) see the change at once
bool kwrite_notify(const G &groups, const std::string &key, const std::string &value) {
    std::vector<std::string> a{"kwriteconfig6", "--notify", "--file", "plasmanotifyrc"};
    for (auto &g : groups) { a.push_back("--group"); a.push_back(g); }
    a.push_back("--key"); a.push_back(key); a.push_back(value);
    return sh(a).rc == 0;
}

// str.lower() as a sort key: UTF-8 decoded (bad bytes as U+FFFD, like errors="replace"), lowered per code point,
// compared as code points
std::u32string lower_key(const std::string &s) {
    static locale_t loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    std::u32string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (n == 0 || i + n > s.size()) { ++i; o += char32_t(0xFFFD); continue; }
        char32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        bool bad = false;
        for (size_t k = 1; k < n; ++k) {
            unsigned char d = s[i + k];
            if ((d >> 6) != 2) { bad = true; break; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (bad) { ++i; o += char32_t(0xFFFD); continue; }
        i += n;
        if (loc) cp = (char32_t)towlower_l((wint_t)cp, loc);
        else if (cp >= 'A' && cp <= 'Z') cp += 32;
        o += cp;
    }
    return o;
}

// DelayOS's own background parts are not listed
const std::unordered_set<std::string> NOTIFY_HIDE = {"org.kde.plasmashell", "org.kde.kded6", "org.kde.kdeconnect.daemon",
                                                     "org.kde.polkit-kde-authentication-agent-1"};

// ^[A-Za-z0-9._+-]+$
bool valid_id(const std::string &id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '+' || c == '-';
    });
}

} // namespace

Json notifications() {
    bool dnd = dnd_active(kread("plasmanotifyrc", "DoNotDisturb", "Until", ""));
    Json apps = Json::arr();
    for (auto &id : app_groups(read(plasmanotifyrc()))) apps.push(id);
    return Json::obj({
        {"dnd", dnd},
        {"fullscreen", kread("plasmanotifyrc", "DoNotDisturb", "WhenFullscreen", "true") != "false"},
        {"popups", kread("plasmanotifyrc", "Notifications", "CriticalInDndMode", "true") == "true"},
        {"sounds", kread("plasmanotifyrc", "Notifications", "PlaySound", "true") != "false"},
        {"lowPriority", kread("plasmanotifyrc", "Notifications", "LowPriorityPopups", "true") == "true"},
        {"badges", kread("plasmanotifyrc", "Badges", "InTaskManager", "true") == "true"},
        {"apps", apps},
    });
}

Json set_dnd(bool on) {
    return ok(kwrite_notify({"DoNotDisturb"}, "Until", on ? "2100,1,1,0,0,0" : ""));
}

Json set_notify(const std::string &key, bool on) {
    const char *group, *k;
    if (key == "fullscreen") group = "DoNotDisturb", k = "WhenFullscreen";
    else if (key == "popups") group = "Notifications", k = "CriticalInDndMode";
    else if (key == "lowPriority") group = "Notifications", k = "LowPriorityPopups";
    else if (key == "badges") group = "Badges", k = "InTaskManager";
    else if (key == "sounds") group = "Notifications", k = "PlaySound";
    else return ok(false);   // the Python raised KeyError here
    return ok(kwrite_notify({group}, k, on ? "true" : "false"));
}

// ---- 앱별 알림 (KDE's notification window had this; 설정 › 시스템 › 알림 › 앱) ----
// plasmanotifyrc [Applications][<desktop file name>]: ShowPopups, ShowInHistory, ShowBadges (Plasma's
// notification server watches the file, a change applies at once). Listed: the apps that already sent a
// notification (they have a group) and the installed apps that say they send some (X-GNOME-UsesNotifications,
// X-KDE-... in their .desktop file).
Json notify_apps() {
    // first file per id wins, in desktopdb.DIRS order then listing order (the order ties keep after sorting)
    std::vector<std::pair<std::string, std::string>> files;
    std::unordered_set<std::string> seen;
    for (auto &d : desktop_dirs()) {
        DIR *dp = opendir(d.c_str());
        if (!dp) continue;
        while (dirent *e = readdir(dp)) {
            std::string n = e->d_name;
            if (!ends(n, ".desktop")) continue;
            std::string id = n.substr(0, n.size() - 8);
            if (seen.insert(id).second) files.emplace_back(id, d + "/" + n);
        }
        closedir(dp);
    }
    std::set<std::string> used = app_groups(read(plasmanotifyrc()));
    struct Row { Json j; std::u32string key; };
    std::vector<Row> rows;
    for (auto &[id, path] : files) {
        if (NOTIFY_HIDE.count(id)) continue;
        bool is_used = used.count(id) > 0;
        if (!is_used) {
            // 주의(성능): 이걸 바꾸면 느려져요 — 알림을 쓴다는 줄이 파일에 없으면 파싱하지 않고 건너뛰어요.
            std::string txt;
            if (is_dir(path) || !read_file(path, txt) || !contains(txt, "UsesNotifications=true")) continue;
        }
        Entry e;
        if (!parse_desktop(path, e)) e.clear();
        if (eget(e, "NoDisplay") == "true" && !is_used) continue;
        std::string name = name_of(e);
        if (name.empty()) name = id;
        G g{"Applications", id};
        Json j = Json::obj({{"id", id}, {"name", name}, {"icon", eget(e, "Icon")},
                            {"on", kread("plasmanotifyrc", g, "ShowPopups", "true") != "false"},
                            {"history", kread("plasmanotifyrc", g, "ShowInHistory", "true") != "false"},
                            {"badges", kread("plasmanotifyrc", g, "ShowBadges", "true") != "false"}});
        rows.push_back({std::move(j), lower_key(name)});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.key < b.key; });
    Json res = Json::arr();
    for (auto &r : rows) res.push(std::move(r.j));
    return res;
}

Json set_app_notify(const std::string &app_id, const std::string &key, bool on) {
    // key on: popups and the notification history together (off = nothing from this app is shown);
    // badges: the count on its dock / taskbar icon
    if (!valid_id(app_id) || (key != "on" && key != "badges")) return ok(false);
    std::string v = on ? "true" : "false";
    G keys = key == "on" ? G{"ShowPopups", "ShowInHistory"} : G{"ShowBadges"};
    bool good = true;
    for (auto &k : keys) good &= kwrite_notify({"Applications", app_id}, k, v);
    return ok(good);
}

// CLI test table (sbcli), named after the Python module path
SB_FN("system.notifications", [](const Json &) -> Json { return notifications(); });
SB_FN("system.notify_apps", [](const Json &) -> Json { return notify_apps(); });
SB_FN("system.set_notify", [](const Json &a) -> Json { return set_notify(a[size_t{0}].s(), a[1].truthy()); });
SB_FN("system.set_dnd", [](const Json &a) -> Json { return set_dnd(a[size_t{0}].truthy()); });
SB_FN("system.set_app_notify", [](const Json &a) -> Json { return set_app_notify(a[size_t{0}].s(), a[1].s(), a[2].truthy()); });

} // namespace ds::settings::sb::notify
