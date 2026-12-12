// 하는 일: config.h 구현. [그룹] 키=값, 그룹 이름의 [a][b] 중첩도 그대로 문자열로 다뤄요.
#include "core/config.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sys/stat.h>

namespace ds::config {
namespace {
struct File { time_t mtime = 0; std::map<std::string, std::map<std::string, std::string>> g; std::vector<std::string> order; bool loaded = false; };
std::map<std::string, File> g_files;

std::string path_of(const std::string &f) {
    if (!f.empty() && f[0] == '/') return f;
    const char *x = getenv("XDG_CONFIG_HOME");
    if (x && *x) return std::string(x) + "/" + f;
    const char *h = getenv("HOME");
    return std::string(h ? h : "") + "/.config/" + f;
}
std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
File &load(const std::string &f) {
    std::string p = path_of(f);
    File &fl = g_files[p];
    struct stat st;
    time_t mt = stat(p.c_str(), &st) == 0 ? st.st_mtime : 0;
    if (fl.loaded && fl.mtime == mt) return fl;
    fl = File{};
    fl.loaded = true;
    fl.mtime = mt;
    FILE *fp = fopen(p.c_str(), "re");
    if (!fp) return fl;
    char line[4096];
    std::string grp;
    while (fgets(line, sizeof line, fp)) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        if (s[0] == '[') { grp = s.substr(1, s.rfind(']') - 1); if (!fl.g.count(grp)) fl.order.push_back(grp); fl.g[grp]; continue; }
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        fl.g[grp][trim(s.substr(0, eq))] = trim(s.substr(eq + 1));
    }
    fclose(fp);
    return fl;
}
}

static const std::string *lookup(File &f, const std::string &group, const std::string &key) {
    auto g = f.g.find(group);
    if (g == f.g.end()) return nullptr;
    auto k = g->second.find(key);
    return k == g->second.end() ? nullptr : &k->second;
}

// like KConfig: the user file first, then the system default /etc/xdg/<file> (kdeglobals AccentColor, delayosrc …)
std::string get(const std::string &file, const std::string &group, const std::string &key, const std::string &def) {
    if (const std::string *v = lookup(load(file), group, key)) return *v;
    if (!file.empty() && file[0] != '/')
        if (const std::string *v = lookup(load("/etc/xdg/" + file), group, key)) return *v;
    return def;
}
bool get_bool(const std::string &file, const std::string &group, const std::string &key, bool def) {
    std::string v = get(file, group, key);
    if (v.empty()) return def;
    return v == "true" || v == "1" || v == "yes";
}
std::vector<std::string> get_list(const std::string &file, const std::string &group, const std::string &key) {
    std::vector<std::string> out;
    std::string v = get(file, group, key);
    size_t a = 0;
    while (a <= v.size() && !v.empty()) {
        size_t b = v.find(',', a);
        if (b == std::string::npos) b = v.size();
        std::string t = trim(v.substr(a, b - a));
        bool dup = false;
        for (auto &o : out) dup |= o == t;
        if (!t.empty() && !dup) out.push_back(t);
        a = b + 1;
    }
    return out;
}
bool set(const std::string &file, const std::string &group, const std::string &key, const std::string &value) {
    File &f = load(file);
    if (!f.g.count(group)) f.order.push_back(group);
    f.g[group][key] = value;
    std::string p = path_of(file), tmp = p + ".tmp";
    FILE *fp = fopen(tmp.c_str(), "we");
    if (!fp) return false;
    if (f.g.count("")) for (auto &kv : f.g[""]) fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    for (auto &gname : f.order) {
        if (gname.empty()) continue;
        fprintf(fp, "\n[%s]\n", gname.c_str());
        for (auto &kv : f.g[gname]) fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    }
    fclose(fp);
    if (rename(tmp.c_str(), p.c_str())) return false;
    struct stat st;
    if (stat(p.c_str(), &st) == 0) f.mtime = st.st_mtime;
    return true;
}
void forget(const std::string &file) {
    g_files.erase(path_of(file));
    if (!file.empty() && file[0] != '/') g_files.erase("/etc/xdg/" + file);
}
}
