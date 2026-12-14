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
struct Db {
    std::unordered_map<std::string, Entry> entries;            // id -> keys
    std::vector<std::string> order;                            // ids in scan order (Python dict order)
    std::unordered_map<std::string, std::vector<std::string>> by_mime;
};

struct Lang { std::vector<std::string> name_keys; std::set<std::string> keep; };
const Lang &lang() {
    static Lang L = [] {
        Lang l;
        std::string code = locale_code(), ll = split(code, '_')[0];
        if (!starts(code, "en")) l.name_keys = {"Name[" + code + "]", "Name[" + ll + "]", "Name"};
        else l.name_keys = {"Name"};
        std::string dash = code;
        std::replace(dash.begin(), dash.end(), '_', '-');
        l.keep = {"[" + code + "]", "[" + ll + "]", "[" + dash + "]"};
        return l;
    }();
    return L;
}

bool parse_desktop(const std::string &path, Entry &e) {
    std::string data;
    if (!read_file(path, data, 1 << 20)) return false;
    bool in = false;
    for (auto &line : split(data, '\n')) {
        if (!line.empty() && line[0] == '[') { in = strip(line) == "[Desktop Entry]"; continue; }
        size_t eq = line.find('=');
        if (!in || eq == std::string::npos || (!line.empty() && line[0] == '#')) continue;
        std::string k = strip(line.substr(0, eq));
        size_t b = k.find('[');
        if (b != std::string::npos && b > 0 && !lang().keep.count(k.substr(b)) && !(b + 1 < k.size() && k[b + 1] == '$')) continue;
        e[k] = strip(line.substr(eq + 1));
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

Db *build() {
    auto *d = new Db;
    std::set<std::string> seen;
    std::string h = home();
    for (auto &dir : {h + "/.local/share/applications", std::string("/usr/local/share/applications"), std::string("/usr/share/applications"),
                      std::string("/var/lib/flatpak/exports/share/applications"), h + "/.local/share/flatpak/exports/share/applications"}) {
        if (!is_dir(dir)) continue;
        for (auto &fn : list_dir(dir)) {
            if (!ends(fn, ".desktop") || seen.count(fn)) continue;
            seen.insert(fn);
            Entry e;
            if (!parse_desktop(dir + "/" + fn, e) || e.empty() || get(e, "Type", "Application") != "Application") continue;
            std::string id = fn.substr(0, fn.size() - 8);
            e["_id"] = id;
            e["_path"] = dir + "/" + fn;
            e["_name"] = name_of(e);
            if (!d->entries.count(id)) d->order.push_back(id);
            d->entries[id] = std::move(e);
        }
    }
    for (auto &id : d->order) {
        auto &e = d->entries[id];
        if (get(e, "NoDisplay", "false") == "true") continue;
        std::set<std::string> ms;
        for (auto &m : split(get(e, "MimeType"), ';')) ms.insert(m);
        for (auto &m : ms) d->by_mime[m].push_back(id);
    }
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
        auto &e = d.entries[id];
        out.push_back({id, get(e, "_name"), get(e, "Icon")});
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
    auto runs = expand_exec(get(e, "Exec"), paths, get(e, "Icon"), get(e, "_name"), get(e, "_path"));
    std::string cwd = get(e, "Path");
    bool term = get(e, "Terminal", "false") == "true";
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

bool open_file(const std::string &path, std::string &error) {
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
        if (none && (mime == "inode/x-empty" || mime.compare(0, 5, "text/") == 0) && which("delay-notepad")) {
            if (!spawn_detached({"delay-notepad", path})) { error = tr("앱을 열지 못했어요"); return false; }
            return true;
        }
    }
    if (!spawn_detached({"xdg-open", path})) { error = tr("앱을 열지 못했어요"); return false; }
    return true;
}

} // namespace dsf::core::apps
