// KNotification events: /usr/share/knotifications6/<app>.notifyrc lists an app's events ([Global] Name / IconName,
// [Event/<id>] Name, Action=Popup|Sound|..., Sound=<file>). A user's choice goes to ~/.config/<app>.notifyrc
// [Event/<id>] Action=... exactly as KDE's KNotifyConfig writes it (actions joined by "|", other actions kept);
// KNotification reads that file over the system one. The parsed system files are kept while their mtime stays.
// Port of apps/settings/sb/notifyevents.py; called by settings/qml/pages/NotifyEvents.qml (sb.notifyevents.*).
#include "notifyevents.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace ds::settings::sb::notifyevents {
namespace {

constexpr const char *SYS_DIR = "/usr/share/knotifications6";

// one level of groups is all notifyrc files use; groups in file order (the events are listed in that order)
using Group = std::map<std::string, std::string, std::less<>>;
struct Cfg {
    std::vector<std::pair<std::string, Group>> groups;
    const Group *find(std::string_view g) const {
        for (auto &x : groups)
            if (x.first == g) return &x.second;
        return nullptr;
    }
};

std::string get(const Group &d, std::string_view k, std::string_view def = "") {
    auto it = d.find(k);
    return it == d.end() ? std::string(def) : it->second;
}

// ^[A-Za-z0-9._+-]+$ (strict: Python's "$" also let one trailing newline through)
bool app_ok(const std::string &a) {
    if (a.empty()) return false;
    for (unsigned char c : a)
        if (!(isalnum(c) || c == '.' || c == '_' || c == '+' || c == '-')) return false;
    return true;
}

// open(..., errors="replace"): every invalid UTF-8 sequence becomes U+FFFD
std::string fix_utf8(const std::string &s) {
    std::string o;
    o.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool good = n > 0 && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = ((unsigned char)s[i + k] >> 6) == 2;
        if (good && n > 1) {   // no overlong forms, surrogates or values past U+10FFFF
            unsigned char d = s[i + 1];
            if ((n == 2 && c < 0xC2) || (n == 3 && c == 0xE0 && d < 0xA0) || (n == 3 && c == 0xED && d >= 0xA0) ||
                (n == 4 && c == 0xF0 && d < 0x90) || (n == 4 && (c > 0xF4 || (c == 0xF4 && d >= 0x90))))
                good = false;
        }
        if (good) { o.append(s, i, n); i += n; }
        else { o += "\xEF\xBF\xBD"; ++i; }
    }
    return o;
}

Cfg parse(const std::string &path) {
    Cfg res;
    std::string text;
    if (!read_file(path, text)) return res;
    Group *g = nullptr;
    for (auto &l : lines(fix_utf8(text))) {
        std::string s = strip(l);
        if (s.empty() || s[0] == '#') continue;
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            std::string name = s.substr(1, s.size() - 2);
            g = nullptr;
            for (auto &x : res.groups)       // a repeated group adds to the first one (setdefault)
                if (x.first == name) g = &x.second;
            if (!g) g = &res.groups.emplace_back(name, Group{}).second;
        } else if (g) {
            auto eq = s.find('=');
            if (eq != std::string::npos) (*g)[strip(s.substr(0, eq))] = strip(s.substr(eq + 1));
        }
    }
    return res;
}

std::mutex lock_;
std::map<std::string, std::pair<int64_t, std::shared_ptr<const Cfg>>> parsed_;   // path -> (mtime_ns, groups)

std::shared_ptr<const Cfg> sys(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return std::make_shared<const Cfg>();
    int64_t mt = (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec;
    {
        std::lock_guard<std::mutex> l(lock_);
        auto it = parsed_.find(path);
        if (it != parsed_.end() && it->second.first == mt) return it->second.second;
    }
    auto gs = std::make_shared<const Cfg>(parse(path));   // parsed outside the lock
    std::lock_guard<std::mutex> l(lock_);
    parsed_[path] = {mt, gs};
    return gs;
}

// names in the UI language (Name[ko] in a Korean session)
const std::string &lc() {
    static const std::string c = locale_code();
    return c;
}

std::string locv(const Group &d, const std::string &key) {
    if (!starts(lc(), "en")) {
        for (const std::string &k : {key + "[" + lc() + "]", key + "[" + split(lc(), '_')[0] + "]"}) {
            std::string v = get(d, k);
            if (!v.empty()) return v;
        }
    }
    return get(d, key);
}

std::vector<std::string> actions(const std::string &v) { return split(v, '|', true); }

std::string user_path(const std::string &app) { return config_home() + "/" + app + ".notifyrc"; }

// KNotification in running apps re-reads the file on this signal (KNotifyConfig sends the same)
void reparse(const std::string &app) {
    sh({"dbus-send", "--session", "--type=signal", "/Config", "org.kde.knotification.reparseConfiguration",
        "string:" + app}, 5);
}

// kwriteconfig6, as KConfig writes it (escaping, the rest of the file kept); no value deletes the key
bool write(const std::string &app, const std::string &group, const std::string &key,
           const std::optional<std::string> &value) {
    std::vector<std::string> a{"kwriteconfig6", "--file", app + ".notifyrc", "--group", group, "--key", key};
    a.push_back(value ? *value : "--delete");
    return sh(a, 10).rc == 0;
}

} // namespace

Json apps() {
    std::vector<std::pair<std::string, Json>> res;
    for (auto &fn : list_dir(SYS_DIR)) {
        if (!ends(fn, ".notifyrc")) continue;
        auto gs = sys(std::string(SYS_DIR) + "/" + fn);
        long long n = 0;
        for (auto &g : gs->groups) n += starts(g.first, "Event/");
        if (!n) continue;
        static const Group none;
        const Group *glp = gs->find("Global");
        const Group &gl = glp ? *glp : none;
        std::string app = fn.substr(0, fn.size() - 9);
        std::string nm = locv(gl, "Name"), cm = locv(gl, "Comment");
        std::string name = !nm.empty() ? nm : !cm.empty() ? cm : app;
        res.emplace_back(lower(name), Json::obj({{"id", app}, {"name", name}, {"comment", nm.empty() ? "" : cm},
                                                 {"icon", get(gl, "IconName")}, {"count", n}}));
    }
    std::stable_sort(res.begin(), res.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    Json o = Json::arr();
    for (auto &r : res) o.push(std::move(r.second));
    return o;
}

Json events(const std::string &app) {
    Json res = Json::arr();
    if (!app_ok(app)) return res;
    auto sysg = sys(std::string(SYS_DIR) + "/" + app + ".notifyrc");
    Cfg user = parse(user_path(app));
    static const Group none;
    for (auto &[g, d] : sysg->groups) {
        if (!starts(g, "Event/")) continue;
        const Group *up = user.find(g);
        const Group &u = up ? *up : none;
        bool uact = u.count("Action") > 0;
        auto act = actions(uact ? get(u, "Action") : get(d, "Action"));
        std::string snd = get(u, "Sound");
        if (snd.empty()) snd = get(d, "Sound");
        std::string sf;
        if (!snd.empty()) {
            sf = basename(snd);
            auto dot = sf.rfind('.');
            if (dot != std::string::npos) sf.resize(dot);
        }
        auto has = [&](const char *a) { return std::find(act.begin(), act.end(), a) != act.end(); };
        std::string id = g.substr(6), nm = locv(d, "Name"), cm = locv(d, "Comment");
        res.push(Json::obj({{"id", id}, {"name", !nm.empty() ? nm : !cm.empty() ? cm : id},
                            {"comment", nm.empty() ? "" : cm}, {"popup", has("Popup")},
                            {"sound", has("Sound") && !snd.empty()}, {"soundFile", sf}, {"hasSound", !snd.empty()},
                            {"changed", uact}}));
    }
    return res;
}

Json set_event(const std::string &app, const std::string &event, const std::string &kind, bool on) {
    auto fail = [](const char *e) { return Json::obj({{"ok", false}, {"error", e}}); };
    if (!app_ok(app) || (kind != "popup" && kind != "sound")) return fail("invalid");
    auto sysg = sys(std::string(SYS_DIR) + "/" + app + ".notifyrc");
    std::string g = "Event/" + event;
    const Group *sg = sysg->find(g);
    if (!sg) return fail("unknown");
    Cfg user = parse(user_path(app));
    static const Group none;
    const Group *up = user.find(g);
    const Group &u = up ? *up : none;
    auto act = actions(u.count("Action") ? get(u, "Action") : get(*sg, "Action"));
    std::string name = kind == "popup" ? "Popup" : "Sound";
    if (kind == "sound" && on && get(u, "Sound").empty() && get(*sg, "Sound").empty()) return fail("noSound");
    // the event's other actions (Taskbar, TTS, Logfile, Execute) are kept
    act.erase(std::remove(act.begin(), act.end(), name), act.end());
    if (on) act.push_back(name);
    if (!write(app, g, "Action", join(act, "|"))) return fail("write");
    reparse(app);
    Json ev;
    Json evs = events(app);   // kept alive: a range-for over a temporary's items() would dangle
    for (auto &e : evs.items())
        if (e["id"].s() == event) { ev = e; break; }
    return Json::obj({{"ok", !ev.is_null() && ev[kind].b() == on}, {"event", ev}});
}

Json reset(const std::string &app) {
    if (!app_ok(app)) return Json::obj({{"ok", false}, {"error", "invalid"}});
    Cfg user = parse(user_path(app));
    bool good = true;
    // back to the app's own settings: the Action keys of the user's file go
    for (auto &[g, d] : user.groups)
        if (starts(g, "Event/") && d.count("Action")) good = write(app, g, "Action", std::nullopt) && good;
    reparse(app);
    return ok(good);
}

SB_FN("notifyevents.apps", [](const Json &) -> Json { return apps(); });
SB_FN("notifyevents.events", [](const Json &a) -> Json { return events(a[size_t{0}].s()); });
SB_FN("notifyevents.set_event", [](const Json &a) -> Json {
    return set_event(a[size_t{0}].s(), a[1].s(), a[2].s(), a[3].truthy());
});
SB_FN("notifyevents.reset", [](const Json &a) -> Json { return reset(a[size_t{0}].s()); });

} // namespace ds::settings::sb::notifyevents
