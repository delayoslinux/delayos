// 하는 일: 기본 웹 브라우저와 시작 프로그램(자동 실행) 목록을 읽고 바꿔요. syskit/pkgs.py 의 defaults/set_browser/startup/set_startup 을 옮겼어요.
// 부르는 곳: 설정 앱 pages/DefaultApps.qml, Startup.qml ("pkgs.<함수>"), autostartadd.cpp (desktop_apps, ini_section).
#include "defaultapps.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace ds::settings::sb::defaultapps {

static const char *BROWSERS[] = {"firefox", "org.mozilla.firefox", "chromium", "google-chrome", "com.google.Chrome",
                                 "brave-browser", "com.brave.Browser", "vivaldi-stable", "microsoft-edge", "com.microsoft.Edge",
                                 "zen", "app.zen_browser.zen", "librewolf", "io.gitlab.librewolf-community", "org.kde.falkon"};

static std::vector<std::string> app_dirs() {
    return {"/usr/share/applications", "/var/lib/flatpak/exports/share/applications",
            home() + "/.local/share/flatpak/exports/share/applications", home() + "/.local/share/applications"};
}

// ---------------------------------------------------------------- .desktop menu apps
static bool desktop(const std::string &path, App &a) {
    Entry e;
    if (!parse_desktop(path, e) || e.empty()) return false;
    if (eget(e, "Type", "Application") != "Application" || eget(e, "NoDisplay", "false") == "true" || eget(e, "Hidden", "false") == "true")
        return false;
    std::string b = basename(path);
    a.name = loc(e, "Name");
    if (a.name.empty()) a.name = b;
    a.icon = eget(e, "Icon");
    a.exec = eget(e, "Exec");
    a.comment = loc(e, "Comment");
    a.file = path;
    a.id = b.size() >= 8 ? b.substr(0, b.size() - 8) : "";
    a.categories = eget(e, "Categories");
    return true;
}

std::vector<App> desktop_apps() {
    std::vector<App> apps;
    std::vector<std::string> seen;
    std::string h = home();
    for (auto &d : app_dirs()) {
        for (auto &f : glob_ext(d, ".desktop")) {
            App a;
            if (!desktop(f, a) || std::find(seen.begin(), seen.end(), a.id) != seen.end()) continue;
            seen.push_back(a.id);
            a.source = contains(f, "/flatpak/") ? "flatpak" : starts(f, h) ? "user" : "pacman";
            apps.push_back(std::move(a));
        }
    }
    return apps;
}

// ---------------------------------------------------------------- configparser subset
static bool valid_utf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        uint32_t cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
        for (size_t k = 1; k < n; k++) {
            unsigned char x = s[i + k];
            if ((x >> 6) != 2) return false;
            cp = (cp << 6) | (x & 0x3F);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += n;
    }
    return true;
}
static bool py_space(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || (c >= 0x1c && c <= 0x1f); }
static std::string py_strip(std::string_view s, bool left = true) {
    size_t a = 0, b = s.size();
    while (left && a < b && py_space(s[a])) a++;
    while (b > a && py_space(s[b - 1])) b--;
    return std::string(s.substr(a, b - a));
}

bool ini_section(const std::string &path, std::string_view section, Section &out) {
    out.clear();
    std::string data;
    if (!read_file(path, data) || !valid_utf8(data)) return false;
    data = replace_all(replace_all(data, "\r\n", "\n"), "\r", "\n");   // universal newlines
    using Vals = std::map<std::string, std::vector<std::string>, std::less<>>;
    std::map<std::string, Vals, std::less<>> sections;
    Vals defaults;
    Vals *cur = nullptr;
    std::string optname;
    bool have_opt = false, bad = false;
    size_t indent_level = 0;
    for (auto &line : split(data, '\n')) {
        std::string value = py_strip(line);
        bool comment = !value.empty() && (value[0] == '#' || value[0] == ';');
        if (value.empty() || comment) {
            if (!comment && cur && have_opt && !optname.empty()) (*cur)[optname].push_back("");   // empty_lines_in_values
            continue;
        }
        size_t cur_indent = 0;
        while (cur_indent < line.size() && py_space(line[cur_indent])) cur_indent++;
        if (cur && have_opt && cur_indent > indent_level) { (*cur)[optname].push_back(value); continue; }
        indent_level = cur_indent;
        size_t close = value.rfind(']');
        if (value[0] == '[' && close != std::string::npos && close > 1) {
            std::string name = value.substr(1, close - 1);
            cur = name == "DEFAULT" ? &defaults : &sections[name];
            have_opt = false;
            continue;
        }
        if (!cur) return false;                          // MissingSectionHeaderError
        size_t d = value.find_first_of("=:");
        if (d == std::string::npos) { bad = true; have_opt = false; continue; }
        optname = py_strip(std::string_view(value).substr(0, d));
        if (optname.empty()) bad = true;
        have_opt = true;
        (*cur)[optname] = {py_strip(std::string_view(value).substr(d + 1))};
    }
    if (bad) return false;                               // ParsingError, raised after the whole file
    auto it = sections.find(section);
    if (it == sections.end()) return false;              // KeyError
    auto join_vals = [](const std::vector<std::string> &v) {
        std::string s = join(v, "\n");
        size_t b = s.size();
        while (b > 0 && py_space(s[b - 1])) b--;
        return s.substr(0, b);
    };
    for (auto &[k, v] : defaults) out[k] = join_vals(v);
    for (auto &[k, v] : it->second) out[k] = join_vals(v);
    return true;
}
static std::string sget(const Section &e, std::string_view k, std::string_view def = "") {
    auto it = e.find(k);
    return it != e.end() ? it->second : std::string(def);
}
// pkgs._loc over a configparser section
static std::string sloc(const Section &e, std::string_view key, std::string_view def = "") {
    std::string lc = locale_code();
    if (!starts(lc, "en"))
        for (auto &k : {std::string(key) + "[" + lc + "]", std::string(key) + "[" + split(lc, '_')[0] + "]"})
            if (auto it = e.find(k); it != e.end() && !it->second.empty()) return it->second;
    return sget(e, key, def);
}

// ---------------------------------------------------------------- default browser
Json defaults() {
    // only the .desktop files (no pacman / flatpak); xdg-settings (a shell script) runs beside the scan
    std::string cur;
    std::vector<App> apps;
    parallel({[&] { cur = out({"xdg-settings", "get", "default-web-browser"}); }, [&] { apps = desktop_apps(); }});
    std::stable_sort(apps.begin(), apps.end(), [](const App &a, const App &b) { return lower(a.name) < lower(b.name); });
    Json choices = Json::arr();
    for (auto &a : apps) {
        bool known = std::any_of(std::begin(BROWSERS), std::end(BROWSERS), [&](const char *b) { return a.id == b; });
        if (known || contains(a.categories, "WebBrowser"))
            choices.push(Json::obj({{"id", a.id + ".desktop"}, {"name", a.name}, {"icon", a.icon}}));
    }
    return Json::obj({{"browser", cur}, {"browsers", choices}});
}

Json set_browser(const std::string &desktop_id) {
    int rc = sh({"xdg-settings", "set", "default-web-browser", desktop_id}).rc;
    sh({"xdg-mime", "default", desktop_id, "x-scheme-handler/http", "x-scheme-handler/https", "text/html"});
    return ok(rc == 0);
}

// ---------------------------------------------------------------- startup apps
static std::string user_autostart() { return home() + "/.config/autostart"; }

Json startup() {
    Json res = Json::arr();
    std::string user = user_autostart();
    std::vector<std::string> seen;
    for (const std::string &d : {user, std::string("/etc/xdg/autostart")}) {
        for (auto &f : glob_ext(d, ".desktop")) {
            std::string b = basename(f);
            if (std::find(seen.begin(), seen.end(), b) != seen.end()) continue;
            seen.push_back(b);
            // session plumbing (tray proxy, backup daemon, clock daemon ...) is not something a person starts: hidden here
            static const char *const internal[] = {"gmenudbusmenuproxy.desktop", "kup-daemon.desktop", "org.kde.kclockd-autostart.desktop", "at-spi-dbus-bus.desktop",
                "baloo_file.desktop", "org.kde.plasma-fallback-session-restore.desktop", "org.kde.plasmashell.desktop", "pam_kwallet_init.desktop",
                "polkit-kde-authentication-agent-1.desktop", "powerdevil.desktop", "xembedsniproxy.desktop", "xdg-user-dirs.desktop", "xdg-user-dirs-update-gtk.desktop", "org.delayos.Session.desktop", "delay-shell-native-offer.desktop"};
            bool hide = false;
            for (const char *n : internal) if (b == n) hide = true;
            if (hide) continue;
            Section e;
            if (!ini_section(f, "Desktop Entry", e)) continue;
            std::string onlyin = sget(e, "OnlyShowIn");
            if (!onlyin.empty() && !contains(onlyin, "KDE")) continue;
            if (sget(e, "NoDisplay", "false") == "true" && d != user) continue;
            if (e.count("X-KDE-autostart-condition") || !sget(e, "X-KDE-autostart-phase").empty()) continue;
            // the same keys as 작업 관리자 › 시작 앱 reads
            bool enabled = lower(sget(e, "Hidden", "false")) != "true" && sget(e, "X-KDE-autostart-enabled", "true") != "false" &&
                           sget(e, "X-GNOME-Autostart-enabled", "true") != "false";
            res.push(Json::obj({{"file", b}, {"name", sloc(e, "Name", b)}, {"icon", sget(e, "Icon")},
                                {"comment", sloc(e, "Comment")}, {"enabled", enabled}}));
        }
    }
    return res;
}

// os.path.join(a, b)
static std::string pjoin(const std::string &a, const std::string &b) {
    if (starts(b, "/")) return b;
    return a.empty() || ends(a, "/") ? a + b : a + "/" + b;
}
// Python's OSError text for a failed open
static Json oserr(int e, const std::string &path) {
    const char *cls = e == ENOENT ? "FileNotFoundError" : e == EACCES || e == EPERM ? "PermissionError"
                    : e == EISDIR ? "IsADirectoryError" : e == ENOTDIR ? "NotADirectoryError" : "OSError";
    std::string q = path.find('\'') != std::string::npos && path.find('"') == std::string::npos ? "\"" + path + "\"" : "'" + path + "'";
    return err(fmt("%s: [Errno %d] %s: %s", cls, e, strerror(e), q.c_str()));
}
static bool read_text(const std::string &path, std::string &s, int &e) {
    errno = 0;
    if (is_dir(path)) { e = EISDIR; return false; }
    if (!read_file(path, s)) { e = errno ? errno : ENOENT; return false; }
    s = replace_all(replace_all(s, "\r\n", "\n"), "\r", "\n");
    return true;
}
// open(path, "w").write(text): writes through, as Python (no tmp + rename)
static bool write_text(const std::string &path, const std::string &text, int &e) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) { e = errno; return false; }
    size_t off = 0;
    while (off < text.size()) {
        ssize_t n = write(fd, text.data() + off, text.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { e = errno; close(fd); return false; }
        off += n;
    }
    close(fd);
    return true;
}

Json set_startup(const std::string &fname, bool on) {
    std::string user = user_autostart();
    mkdirs(user);
    std::string dst = pjoin(user, fname), txt;
    int e = 0;
    if (!exists(dst)) {
        std::string src = pjoin("/etc/xdg/autostart", fname);
        if (!read_text(src, txt, e)) return oserr(e, src);
        if (!write_text(dst, txt, e)) return oserr(e, dst);
    }
    if (!read_text(dst, txt, e)) return oserr(e, dst);
    std::vector<std::string> out_l;
    bool done = false;
    for (auto &l : lines(txt)) {
        if (starts(l, "Hidden=") || starts(l, "X-KDE-autostart-enabled=") || starts(l, "X-GNOME-Autostart-enabled=")) continue;
        out_l.push_back(l);
        if (strip(l) == "[Desktop Entry]" && !done) {
            out_l.push_back(std::string("Hidden=") + (on ? "false" : "true"));
            done = true;
        }
    }
    if (!write_text(dst, join(out_l, "\n") + "\n", e)) return oserr(e, dst);
    return ok(true);
}

// ---------------------------------------------------------------- CLI table
// Python's TypeError text for missing positional arguments (names: all of them; given: how many came)
static Json missing(const char *fn, std::initializer_list<const char *> names, size_t given) {
    std::vector<std::string> m;
    size_t k = 0;
    for (auto *n : names) if (k++ >= given) m.push_back(std::string("'") + n + "'");
    std::string list = m.size() == 1 ? m[0] : m.size() == 2 ? m[0] + " and " + m[1] : "";
    if (m.size() > 2) { for (size_t i = 0; i + 1 < m.size(); i++) list += m[i] + ", "; list += "and " + m.back(); }
    return err(fmt("TypeError: %s() missing %zu required positional argument%s: %s", fn, m.size(), m.size() == 1 ? "" : "s", list.c_str()));
}
static std::string pystr(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Null: return "None";
    case Json::Bool: return j.b() ? "True" : "False";
    default: return j.dump();
    }
}
SB_FN("pkgs.defaults", [](const Json &) -> Json { return defaults(); });
SB_FN("pkgs.set_browser", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_browser", {"desktop_id"}, a.size());
    return set_browser(pystr(a[size_t{0}]));
});
SB_FN("pkgs.startup", [](const Json &) -> Json { return startup(); });
SB_FN("pkgs.set_startup", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_startup", {"fname", "on"}, a.size());
    return set_startup(pystr(a[size_t{0}]), a[1].truthy());
});

} // namespace ds::settings::sb::defaultapps
