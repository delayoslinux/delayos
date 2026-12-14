// 하는 일: apps.h 구현. XDG 데이터 폴더의 applications/ 를 읽어요 (사용자 폴더가 먼저, 같은 ID 는 먼저 찾은 것).
//          inotify 는 목록을 한 번 읽은 뒤에만 켜고, 바뀌면 300 ms 뒤 한 번만 다시 읽어요 (유휴 0).
#include "search/apps.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/log.h"
#include "core/loop.h"
#include "search/hangul.h"
#include "search/kit.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>

namespace ds::apps {
Signal<> changed;
namespace {
std::vector<App> g_apps;
bool g_loaded = false;
uint32_t g_gen = 1;
int g_ino = -1, g_ino_w = -1, g_reload_timer = -1;
std::vector<std::string> g_dirs;
std::string g_lang_full, g_lang;   // "ko_KR", "ko"
// usage
std::unordered_map<std::string, uint32_t> g_use;
bool g_use_loaded = false;
int g_use_timer = -1;

std::string data_home() {
    const char *x = getenv("XDG_DATA_HOME");
    if (x && *x) return x;
    const char *h = getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.local/share";
}

void compute_dirs() {
    g_dirs.clear();
    g_dirs.push_back(data_home() + "/applications");
    const char *xdd = getenv("XDG_DATA_DIRS");
    std::string dd = xdd && *xdd ? xdd : "/usr/local/share:/usr/share";
    for (size_t a = 0; a <= dd.size();) {
        size_t b = dd.find(':', a);
        if (b == std::string::npos) b = dd.size();
        if (b > a) {
            std::string d = dd.substr(a, b - a) + "/applications";
            if (std::find(g_dirs.begin(), g_dirs.end(), d) == g_dirs.end()) g_dirs.push_back(d);
        }
        a = b + 1;
    }
}

void compute_lang() {
    const char *v = nullptr;
    for (const char *e : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) { v = getenv(e); if (v && *v) break; }
    std::string s = v && *v ? v : "en";
    s = s.substr(0, s.find_first_of(":.@"));
    g_lang_full = s;
    g_lang = s.substr(0, s.find('_'));
}

bool desktop_has(const std::string &list, const char *what) {
    // "KDE;GNOME;" style lists
    size_t n = strlen(what);
    for (size_t a = 0; a < list.size();) {
        size_t b = list.find(';', a);
        if (b == std::string::npos) b = list.size();
        if (b - a == n && !list.compare(a, n, what)) return true;
        a = b + 1;
    }
    return false;
}

struct Raw {
    std::string name, name_c, generic, comment, keywords, keywords_c, icon, exec, only, notin, hiddenby;
    int name_q = 0, generic_q = 0, comment_q = 0, keywords_q = 0;   // 0 none, 1 C, 2 lang, 3 lang_COUNTRY
    bool app = false, nodisplay = false, hidden = false, terminal = false;
};

// value of a locale key: Name[ko] / Name[ko_KR]
int locale_q(const char *k, size_t kl, const char *key) {
    size_t n = strlen(key);
    if (kl == n && !memcmp(k, key, n)) return 1;
    if (kl > n + 2 && !memcmp(k, key, n) && k[n] == '[' && k[kl - 1] == ']') {
        std::string_view loc(k + n + 1, kl - n - 2);
        if (loc == g_lang_full) return 3;
        if (loc == g_lang) return 2;
    }
    return 0;
}
void take(std::string &dst, int &dq, int q, const char *v) { if (q > dq) { dst = v; dq = q; } }

bool parse(const std::string &path, Raw &r) {
    FILE *f = fopen(path.c_str(), "re");
    if (!f) return false;
    char line[2048];
    bool in = false, seen = false;
    while (fgets(line, sizeof line, f)) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
        if (line[0] == '[') {
            if (seen) break;                     // only [Desktop Entry]
            in = !strcmp(line, "[Desktop Entry]");
            seen = in;
            continue;
        }
        if (!in || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        char *ke = eq;
        while (ke > line && ke[-1] == ' ') ke--;
        size_t kl = size_t(ke - line);
        const char *v = eq + 1;
        while (*v == ' ') v++;
        int q;
        if ((q = locale_q(line, kl, "Name"))) { if (q == 1) r.name_c = v; take(r.name, r.name_q, q, v); }
        else if ((q = locale_q(line, kl, "GenericName"))) take(r.generic, r.generic_q, q, v);
        else if ((q = locale_q(line, kl, "Comment"))) take(r.comment, r.comment_q, q, v);
        else if ((q = locale_q(line, kl, "Keywords"))) {
            // both the English and the localized keywords are searchable
            if (q == 1) r.keywords_c = v; else take(r.keywords, r.keywords_q, q, v);
        }
        else if (kl == 4 && !memcmp(line, "Type", 4)) r.app = !strcmp(v, "Application");
        else if (kl == 4 && !memcmp(line, "Icon", 4)) r.icon = v;
        else if (kl == 4 && !memcmp(line, "Exec", 4)) r.exec = v;
        else if (kl == 9 && !memcmp(line, "NoDisplay", 9)) r.nodisplay = !strcmp(v, "true");
        else if (kl == 6 && !memcmp(line, "Hidden", 6)) r.hidden = !strcmp(v, "true");
        else if (kl == 10 && !memcmp(line, "OnlyShowIn", 10)) r.only = v;
        else if (kl == 9 && !memcmp(line, "NotShowIn", 9)) r.notin = v;
        else if (kl == 18 && !memcmp(line, "X-DelayOS-HiddenBy", 18)) r.hiddenby = v;
    }
    fclose(f);
    return seen;
}

void scan_dir(const std::string &dir, const std::string &prefix, std::unordered_set<std::string> &seen,
              std::vector<std::pair<std::string, std::string>> &out) {
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string p = dir + "/" + e->d_name;
        size_t n = strlen(e->d_name);
        bool sub = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) { struct stat st; if (stat(p.c_str(), &st) == 0) sub = S_ISDIR(st.st_mode); }
        if (sub) { scan_dir(p, prefix + e->d_name + "-", seen, out); continue; }
        if (n < 9 || strcmp(e->d_name + n - 8, ".desktop")) continue;
        std::string id = prefix + std::string(e->d_name, n - 8);
        if (!seen.insert(id).second) continue;   // an earlier directory (user copy) wins
        out.emplace_back(std::move(id), std::move(p));
    }
    closedir(d);
}

std::string exec_base(const std::string &exec) {
    size_t a = 0;
    // skip "env A=B" style prefixes
    std::string w;
    for (;;) {
        while (a < exec.size() && exec[a] == ' ') a++;
        size_t b = exec.find(' ', a);
        if (b == std::string::npos) b = exec.size();
        w = exec.substr(a, b - a);
        if (w == "env" || w.find('=') != std::string::npos) { a = b; if (a >= exec.size()) break; continue; }
        break;
    }
    if (!w.empty() && w.front() == '"') w.erase(0, 1);
    if (!w.empty() && w.back() == '"') w.pop_back();
    size_t s = w.rfind('/');
    return s == std::string::npos ? w : w.substr(s + 1);
}

void load() {
    g_loaded = true;
    compute_lang();
    compute_dirs();
    std::unordered_set<std::string> seen;
    std::vector<std::pair<std::string, std::string>> files;
    for (auto &d : g_dirs) scan_dir(d, "", seen, files);
    g_apps.clear();
    g_apps.reserve(files.size());
    std::string uh = g_dirs[0] + "/";
    for (auto &[id, path] : files) {
        Raw r;
        if (!parse(path, r) || !r.app || r.nodisplay || r.hidden || r.name.empty()) continue;
        if (!r.only.empty() && !desktop_has(r.only, "KDE")) continue;
        if (desktop_has(r.notin, "KDE")) continue;
        App a;
        a.id = id;
        a.path = path;
        a.name = r.name;
        a.name_c = r.name_c.empty() ? r.name : r.name_c;
        a.generic = r.generic;
        a.comment = r.comment;
        a.icon = r.icon;
        a.exec0 = exec_base(r.exec);
        a.k_name = kit::fold(a.name);
        a.k_name_c = a.name_c == a.name ? std::string() : kit::fold(a.name_c);
        a.k_generic = kit::fold(a.generic);
        std::string kw = r.keywords + ";" + r.keywords_c;
        for (auto &c : kw) if (c == ';') c = ' ';
        a.k_keywords = kit::fold(kw);
        a.k_initials = hangul::initials(a.name);
        if (a.k_initials == a.name) a.k_initials.clear();
        a.k_exec = kit::fold(a.exec0);
        a.group = hangul::group_of(a.name);
        a.own = a.exec0.rfind("delay-", 0) == 0 || a.id.rfind("org.delayos.", 0) == 0;
        a.hidden_by_welcome = r.hiddenby == "delay-welcome" && path.compare(0, uh.size(), uh) == 0;
        g_apps.push_back(std::move(a));
    }
    std::sort(g_apps.begin(), g_apps.end(), [](const App &x, const App &y) {
        if (x.group != y.group) return x.group < y.group;
        return less_ko(x.name, y.name);
    });
    g_gen++;
}

void reload_now() {
    g_reload_timer = -1;
    std::vector<std::string> before;
    before.reserve(g_apps.size());
    for (auto &a : g_apps) before.push_back(a.id + '\x1f' + a.name + '\x1f' + a.icon);
    uint32_t gen = g_gen;
    load();
    bool same = before.size() == g_apps.size();
    for (size_t i = 0; same && i < before.size(); i++)
        same = before[i] == g_apps[i].id + '\x1f' + g_apps[i].name + '\x1f' + g_apps[i].icon;
    if (same) { g_gen = gen; return; }
    LOGD("apps: %zu (changed)", g_apps.size());
    changed.emit();
}

void watch() {
    if (g_ino >= 0) return;
    g_ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (g_ino < 0) return;
    for (auto &d : g_dirs) {
        if (d == g_dirs[0]) mkdir(d.c_str(), 0755);   // so a later user copy is seen
        inotify_add_watch(g_ino, d.c_str(), IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ONLYDIR);
    }
    g_ino_w = Loop::get().watch(g_ino, EPOLLIN, [](uint32_t) {
        char buf[4096];
        while (read(g_ino, buf, sizeof buf) > 0) {}
        // pacman writes many files in a burst: one reload after it settles
        if (g_reload_timer >= 0) Loop::get().cancel(g_reload_timer);
        g_reload_timer = Loop::get().after(300, reload_now);
    });
}

// ---- usage counts (~/.local/share/delayos/app-usage: "count id" lines)
std::string use_path() { return data_home() + "/delayos/app-usage"; }
void use_load() {
    if (g_use_loaded) return;
    g_use_loaded = true;
    FILE *f = fopen(use_path().c_str(), "re");
    if (!f) return;
    char id[512];
    unsigned n;
    while (fscanf(f, "%u %511s", &n, id) == 2) g_use[id] = n;
    fclose(f);
}
void use_save() {
    g_use_timer = -1;
    std::string p = use_path();
    mkdir((data_home() + "/delayos").c_str(), 0700);
    FILE *f = fopen((p + ".new").c_str(), "we");
    if (!f) return;
    for (auto &[id, n] : g_use) fprintf(f, "%u %s\n", n, id.c_str());
    fclose(f);
    rename((p + ".new").c_str(), p.c_str());
}
} // namespace

const std::vector<App> &all() {
    if (!g_loaded) { load(); watch(); }
    return g_apps;
}

const App *find(std::string_view id) {
    if (id.size() > 8 && id.substr(id.size() - 8) == ".desktop") id.remove_suffix(8);
    for (auto &a : all()) if (a.id == id) return &a;
    return nullptr;
}

namespace {
// the DelayOS app first, then the stock ones it stands in for (pins; search shows only the first one installed, G30)
struct Alt { const char *key; const char *ids[3]; };
const Alt kAlternatives[] = {
        {"files", {"org.delayos.Files", "org.kde.dolphin"}},
        {"store", {"org.delayos.Store", "org.kde.discover"}},
        {"notepad", {"org.delayos.Notepad", "org.kde.kwrite", "org.kde.kate"}},
        {"calculator", {"org.delayos.Calculator", "org.kde.kcalc"}},
        {"settings", {"org.delayos.Settings", "systemsettings"}},
        {"taskmanager", {"org.delayos.TaskManager", "org.kde.plasma-systemmonitor"}},
        {"android", {"org.delayos.AndroidApps", "delay-android", "waydroid"}},
        {"terminal", {"org.delayos.Terminal", "org.kde.konsole"}},
        {"snip", {"org.delayos.Snip", "org.kde.spectacle"}},
        {"drivers", {"org.delayos.Drivers"}},
        {"welcome", {"org.delayos.Welcome", "org.kde.plasma-welcome"}},
        {"disks", {"org.delayos.Disks", "org.kde.partitionmanager", "gnome-disk-utility"}},
};
}

bool shadowed(std::string_view id) {
    // only KCalc for now: the others (Dolphin, Kate, Konsole …) do things ours do not, and are found on purpose
    for (auto &e : kAlternatives) if (!strcmp(e.key, "calculator"))
        for (size_t i = 1; i < 3 && e.ids[i]; i++)
            if (id == e.ids[i]) {
                for (size_t j = 0; j < i; j++) if (find(e.ids[j])) return true;
                return false;
            }
    return false;
}

const App *resolve_key(std::string_view key, bool respect_hidden) {
    for (auto &e : kAlternatives) {
        if (key != e.key) continue;
        for (const char *id : e.ids) {
            if (!id) break;
            // ST-14: a pin hidden by Welcome is left out, and its later fallbacks are not used either
            if (respect_hidden && hidden_by_welcome(id)) return nullptr;
            if (const App *a = find(id)) return a;
        }
        return nullptr;
    }
    return find(key);
}

bool hidden_by_welcome(std::string_view id) {
    const App *a = find(id);
    if (a) return a->hidden_by_welcome;
    // a user copy with NoDisplay=true is filtered out of all(): read it directly
    std::string p = data_home() + "/applications/" + std::string(id) + ".desktop";
    Raw r;
    return parse(p, r) && r.hiddenby == "delay-welcome";
}

bool launch(const App &a) {
    use_load();
    g_use[a.id]++;
    if (g_use_timer < 0) g_use_timer = Loop::get().after(3000, use_save);
    return launch::run({"kioclient", "exec", a.path});
}

std::vector<const App *> popular(size_t max) {
    use_load();
    std::vector<std::pair<uint32_t, const App *>> v;
    for (auto &a : all()) {
        auto it = g_use.find(a.id);
        if (it != g_use.end() && it->second > 0) v.push_back({it->second, &a});
    }
    std::stable_sort(v.begin(), v.end(), [](auto &x, auto &y) { return x.first > y.first; });
    std::vector<const App *> out;
    for (size_t i = 0; i < v.size() && i < max; i++) out.push_back(v[i].second);
    return out;
}

uint32_t generation() { return g_gen; }

bool less_ko(std::string_view a, std::string_view b) {
    auto cls = [](uint32_t c) { return c >= 0xAC00 && c <= 0xD7A3 ? 2 : (c < 0x80 && isalpha(int(c))) ? 1 : (c < 0x80 ? 0 : 3); };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        uint32_t x = kit::utf8_decode(a, i), y = kit::utf8_decode(b, j);
        if (x < 0x80) x = uint32_t(tolower(int(x)));
        if (y < 0x80) y = uint32_t(tolower(int(y)));
        if (x == y) continue;
        int cx = cls(x), cy = cls(y);
        if (cx != cy) return cx < cy;
        return x < y;
    }
    return a.size() - i < b.size() - j;
}

void unload() {
    if (g_ino_w >= 0) { Loop::get().unwatch(g_ino_w); g_ino_w = -1; }
    if (g_ino >= 0) { close(g_ino); g_ino = -1; }
    if (g_reload_timer >= 0) { Loop::get().cancel(g_reload_timer); g_reload_timer = -1; }
    std::vector<App>().swap(g_apps);
    g_loaded = false;
    g_gen++;
}
}
