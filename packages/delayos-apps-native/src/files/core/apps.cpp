// 하는 일: apps.h 의 구현이에요. .desktop 목록은 desktopdb.py 와 같은 폴더 순서·같은 이름 규칙으로 만들어요.
// 부르는 곳: 화면(S2)의 Backend.
#include "apps.h"
#include "mime.h"
#include "util.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <cctype>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

namespace dsf::core::apps {

namespace {
using Entry = std::unordered_map<std::string, std::string>;
struct Program {
    std::string name, icon, exec, desktop, cwd;
    bool terminal;
};
struct Db {
    std::unordered_map<std::string, Program> entries;
    std::vector<std::string> file_apps;                        // visible ids, sorted for name ties
    std::unordered_map<std::string, std::vector<std::string>> by_mime;
};

struct Lang { std::vector<std::string> name_keys; };
const Lang &lang() {
    static Lang L = [] {
        Lang l;
        std::string code = locale_code(), ll = split(code, '_')[0];
        if (!starts(code, "en")) l.name_keys = {"Name[" + code + "]", "Name[" + ll + "]", "Name"};
        else l.name_keys = {"Name"};
        return l;
    }();
    return L;
}

bool parse_desktop(const std::string &path, Entry &e) {
    std::string data;
    if (!read_file(path, data, 1 << 20)) return false;
    bool in = false;
    const auto &names = lang().name_keys;
    std::string_view rest(data);
    while (!rest.empty()) {
        const auto end = rest.find('\n');
        auto line = rest.substr(0, end);
        rest.remove_prefix(end == rest.npos ? rest.size() : end + 1);
        if (!line.empty() && line[0] == '[') { in = strip(line) == "[Desktop Entry]"; continue; }
        size_t eq = line.find('=');
        if (!in || eq == std::string::npos || (!line.empty() && line[0] == '#')) continue;
        std::string k = strip(line.substr(0, eq));
        if (k != "Type" && k != "Exec" && k != "Icon" && k != "Path" && k != "Terminal" &&
            k != "TryExec" && k != "Hidden" && k != "NoDisplay" && k != "MimeType" &&
            k != "OnlyShowIn" && k != "NotShowIn" && std::find(names.begin(), names.end(), k) == names.end()) continue;
        e[std::move(k)] = strip(line.substr(eq + 1));
    }
    return true;
}
std::string get(const Entry &e, const std::string &k, const std::string &def = "") {
    auto it = e.find(k);
    return it == e.end() ? def : it->second;
}
std::string name_of(const Entry &e) {
    for (auto &k : lang().name_keys) { auto v = get(e, k); if (!v.empty()) return v; }
    return "";
}

std::mutex g_mu;
Db *g_db = nullptr;

void index_file_app(Db &d, const std::string &id, const Program &app, const Entry &e) {
    if (app.name.empty() || app.exec.empty() || !e.count("MimeType")) return;
    if (lower_ascii(get(e, "NoDisplay")) == "true" || lower_ascii(get(e, "Hidden")) == "true") return;
    const auto test = get(e, "TryExec");
    if (!test.empty() && !which(test)) return;
    const auto only = split(get(e, "OnlyShowIn"), ';'), except = split(get(e, "NotShowIn"), ';');
    if (!get(e, "OnlyShowIn").empty() && std::find(only.begin(), only.end(), "KDE") == only.end()) return;
    if (std::find(except.begin(), except.end(), "KDE") != except.end()) return;
    bool visible = false;
    for (auto &m : split(get(e, "MimeType"), ';')) {
        if (m.empty() || m == "inode/directory" || m.compare(0, 17, "x-scheme-handler/") == 0) continue;
        auto &ids = d.by_mime[m];
        // An id is processed once. Repeated MIME types therefore have this id at the back.
        if (ids.empty() || ids.back() != id) ids.push_back(id);
        visible = true;
    }
    if (visible) d.file_apps.push_back(id);
}

Db *build() {
    auto *d = new Db;
    std::set<std::string> seen;
    std::string h = home();
    for (auto &dir : {h + "/.local/share/applications", std::string("/usr/local/share/applications"), std::string("/usr/share/applications"),
                      std::string("/var/lib/flatpak/exports/share/applications"), h + "/.local/share/flatpak/exports/share/applications"}) {
        if (!is_dir(dir)) continue;
        for (auto &fn : list_dir(dir)) {
            if (!ends(fn, ".desktop") || !seen.insert(fn).second) continue;
            Entry e;
            if (!parse_desktop(dir + "/" + fn, e) || e.empty() || get(e, "Type", "Application") != "Application") continue;
            std::string id = fn.substr(0, fn.size() - 8);
            Program app{name_of(e), get(e, "Icon"), get(e, "Exec"), dir + "/" + fn,
                        get(e, "Path"), get(e, "Terminal") == "true"};
            index_file_app(*d, id, app, e);
            d->entries.emplace(std::move(id), std::move(app));
        }
    }
    std::sort(d->file_apps.begin(), d->file_apps.end());
    return d;
}
Db &db() {
    std::lock_guard<std::mutex> g(g_mu);
    if (!g_db) g_db = build();
    return *g_db;
}

// POSIX shell-like split (shlex.split): quotes and backslashes; false on an unclosed quote
bool shsplit(const std::string &s, std::vector<std::string> &out) {
    std::string cur;
    bool have = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size()) { cur += s[++i]; have = true; continue; }
        if (c == '\'') {
            size_t e = s.find('\'', i + 1);
            if (e == std::string::npos) return false;
            cur += s.substr(i + 1, e - i - 1); i = e; have = true; continue;
        }
        if (c == '"') {
            size_t j = i + 1;
            for (; j < s.size() && s[j] != '"'; j++) {
                if (s[j] == '\\' && j + 1 < s.size() && strchr("\"\\$`\n", s[j + 1])) j++;
                cur += s[j];
            }
            if (j >= s.size()) return false;
            i = j; have = true; continue;
        }
        if (isspace((unsigned char)c)) { if (have) out.push_back(cur); cur.clear(); have = false; continue; }
        cur += c; have = true;
    }
    if (have) out.push_back(cur);
    return true;
}
} // namespace

void warm() { (void)db(); }

std::vector<Handler> handlers(const std::string &mime) {
    const Db &d = db();
    std::set<std::string> preferred;
    auto add = [&](const std::string &type) {
        auto it = d.by_mime.find(type);
        if (it != d.by_mime.end()) preferred.insert(it->second.begin(), it->second.end());
    };
    add(mime);
    for (const auto &parent : mime::parents(mime)) add(parent);
    std::vector<Handler> choices;
    choices.reserve(d.file_apps.size());
    for (const auto &id : d.file_apps) {
        const auto &e = d.entries.at(id);
        const auto &exec = e.exec;
        // Do not offer a shortcut that just starts an app and ignores the file.
        if (exec.find("%f") == std::string::npos && exec.find("%F") == std::string::npos &&
            exec.find("%u") == std::string::npos && exec.find("%U") == std::string::npos) continue;
        choices.push_back({{id, e.name, e.icon}, preferred.count(id) != 0});
    }
    std::stable_sort(choices.begin(), choices.end(), [](const Handler &a, const Handler &b) {
        if (a.recommended != b.recommended) return a.recommended;
        return a.app.name < b.app.name;
    });
    return choices;
}

std::vector<App> open_with(const std::string &path) {
    Db &d = db();
    std::string mt = mime::for_file(path);
    std::vector<std::string> ids;
    auto it = d.by_mime.find(mt);
    if (it != d.by_mime.end()) ids = it->second;
    if (ids.empty())
        for (auto &pm : mime::parents(mt)) {
            auto p = d.by_mime.find(pm);
            if (p != d.by_mime.end()) ids.insert(ids.end(), p->second.begin(), p->second.end());
        }
    std::vector<App> out;
    std::set<std::string> seen;
    for (auto &id : ids) {
        if (!seen.insert(id).second) continue;
        const auto &e = d.entries.at(id);
        out.push_back({id, e.name, e.icon});
        if (out.size() == 12) break;
    }
    return out;
}

std::vector<std::vector<std::string>> expand_exec(const std::string &exec, const std::vector<std::string> &paths,
                                                  const std::string &icon, const std::string &name, const std::string &file) {
    std::vector<std::string> args;
    if (!shsplit(exec, args)) { args.clear(); for (auto &a : split(exec, ' ')) if (!a.empty()) args.push_back(a); }
    bool single = false, multi = false;
    for (auto &a : args) {
        if (a.find("%f") != std::string::npos || a.find("%u") != std::string::npos) single = true;
        if (a == "%F" || a == "%U") multi = true;
    }
    auto expand = [&](const std::string *one) {
        std::vector<std::string> out;
        for (auto &a : args) {
            if (a == "%F" || a == "%U") { out.insert(out.end(), paths.begin(), paths.end()); continue; }
            if (a == "%i") { if (!icon.empty()) { out.push_back("--icon"); out.push_back(icon); } continue; }
            std::string r;
            bool drop = false;
            for (size_t i = 0; i < a.size(); i++) {
                if (a[i] != '%' || i + 1 >= a.size()) { r += a[i]; continue; }
                char c = a[++i];
                switch (c) {
                case '%': r += '%'; break;
                case 'f': case 'u': if (one) r += *one; else drop = a.size() == 2; break;
                case 'c': r += name; break;
                case 'k': r += file; break;
                default: if (a.size() == 2) drop = true; break;      // %d %D %n %N %v %m and unknown codes
                }
            }
            if (!drop) out.push_back(r);
        }
        return out;
    };
    std::vector<std::vector<std::string>> runs;
    if (single && !multi && paths.size() > 1) {
        for (auto &p : paths) runs.push_back(expand(&p));       // one instance per file
    } else {
        auto argv = expand(paths.empty() ? nullptr : &paths[0]);
        if (!single && !multi) argv.insert(argv.end(), paths.begin(), paths.end());
        runs.push_back(argv);
    }
    return runs;
}

bool launch_with(const std::string &id, const std::vector<std::string> &paths, std::string &error) {
    Db &d = db();
    auto it = d.entries.find(id);
    if (it == d.entries.end()) { error = tr("앱을 열지 못했어요"); return false; }
    auto &e = it->second;
    auto runs = expand_exec(e.exec, paths, e.icon, e.name, e.desktop);
    if (runs.empty() || runs.front().empty() || runs.front().front().empty()) {
        error = tr("앱을 열지 못했어요");
        return false;
    }
    const auto &cwd = e.cwd;
    bool term = e.terminal;
    for (auto argv : runs) {
        if (argv.empty()) continue;
        if (term) argv.insert(argv.begin(), {which("delay-terminal") ? "delay-terminal" : "konsole", "-e"});
        int en = 0;
        if (!spawn_detached(argv, &en, true, cwd)) { error = tr("앱을 열지 못했어요"); return false; }
    }
    return true;
}

bool open_terminal(const std::string &path, std::string &error) {
    std::string dir = is_dir(path) ? path : dirname(path);
    const char *term = which("delay-terminal") ? "delay-terminal" : "konsole";
    // stdout/stderr stay with the app's (Popen without redirection)
    if (!spawn_detached({term, "--workdir", dir}, nullptr, false)) { error = tr("터미널을 열지 못했어요"); return false; }
    return true;
}

bool set_wallpaper(const std::string &path, std::string &error) {
    if (!spawn_detached({"plasma-apply-wallpaperimage", path})) { error = tr("배경을 바꾸지 못했어요"); return false; }
    // the shell's OSD pill: "배경을 바꿨어요 / Aurora.jpg"
    spawn_detached({"qdbus6", "org.kde.plasmashell", "/org/kde/osdService", "org.kde.osdService.showText",
                    "preferences-desktop-wallpaper", tr("배경을 바꿨어요\n") + basename(path)});
    return true;
}

bool choose_app(const std::string &path, std::string &error) {
    if (spawn_detached({"/usr/lib/delayos/delay-open-with-native", path})) return true;
    error = tr("앱을 열지 못했어요");
    return false;
}

bool open_file(const std::string &path, std::string &error, std::string *unhandled) {
    if (unhandled) unhandled->clear();
    // Windows programs go to the Delay Engine; xdg-open would hand them to KIO ("launching executables is not allowed")
    {
        std::string lo = path;
        for (auto &ch : lo) ch = (char)tolower((unsigned char)ch);
        auto ends = [&](const char *e) { size_t n = strlen(e); return lo.size() > n && lo.compare(lo.size() - n, n, e) == 0; };
        if ((ends(".exe") || ends(".msi")) && which("delay-winengine")) {
            if (!spawn_detached({"delay-winengine", path})) { error = tr("앱을 열지 못했어요"); return false; }
            return true;
        }
    }
    // no default app for the type (an empty file, a plain-text file): the notepad, never a random handler such as a KDE settings page
    auto ft = run({"xdg-mime", "query", "filetype", path}, 5);
    std::string mime = ft.out;
    while (!mime.empty() && (mime.back() == '\n' || mime.back() == ' ')) mime.pop_back();
    // Windows programs: xdg-open goes through KIO, which refuses any executable type ("launching executables
    // is not allowed in this context"); delay-open hands them to the Delay Engine
    static const char *win_types[] = {"application/x-ms-dos-executable", "application/x-msdownload", "application/x-msi",
                                      "application/vnd.microsoft.portable-executable", "application/x-ms-installer",
                                      "application/x-ms-shortcut", "application/x-bat", "application/x-ms-ne-executable"};
    for (const char *t : win_types)
        if (mime == t && which("delay-open")) {
            if (!spawn_detached({"delay-open", path})) { error = tr("앱을 열지 못했어요"); return false; }
            return true;
        }
    if (!mime.empty()) {
        auto df = run({"xdg-mime", "query", "default", mime}, 5);
        bool none = df.out.find_first_not_of(" \n\t") == std::string::npos;
        // KDE and file(1) report different types for the same empty document.
        if (none && df.started && !df.timed_out && (mime == "inode/x-empty" || mime == "application/x-zerosize" ||
                     mime.compare(0, 5, "text/") == 0) && which("delay-notepad")) {
            if (!spawn_detached({"delay-notepad", path})) { error = tr("앱을 열지 못했어요"); return false; }
            return true;
        }
        if (none && !df.timed_out && df.started && mime != "inode/directory" &&
            mime != "application/x-desktop" && mime != "application/x-executable") {
            if (unhandled) { *unhandled = mime; return true; }
            if (which("/usr/lib/delayos/delay-open-with-native")) return choose_app(path, error);
        }
    }
    if (!spawn_detached({"xdg-open", path})) { error = tr("앱을 열지 못했어요"); return false; }
    return true;
}

} // namespace dsf::core::apps
