// 하는 일: config.h 구현. [그룹] 키=값, 그룹 이름의 [a][b] 중첩도 그대로 문자열로 다뤄요.
#include "core/config.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

namespace ds::config {
namespace {
struct File { timespec mtime{}; ino_t ino = 0; off_t bytes = 0; std::map<std::string, std::map<std::string, std::string>> g; std::vector<std::string> order; bool loaded = false; };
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
    struct stat st{};
    if (stat(p.c_str(), &st) != 0) {
        // Missing user overrides are normal. Avoid another failed open for every path.
        if (fl.loaded) fl = File{};
        return fl;
    }
    if (fl.loaded && fl.ino == st.st_ino && fl.bytes == st.st_size &&
        fl.mtime.tv_sec == st.st_mtim.tv_sec && fl.mtime.tv_nsec == st.st_mtim.tv_nsec) return fl;
    fl = File{};
    fl.mtime = st.st_mtim;
    fl.bytes = st.st_size;
    fl.ino = st.st_ino;
    if (!S_ISREG(st.st_mode)) return fl;
    FILE *fp = fopen(p.c_str(), "re");
    if (!fp) return fl;
    fl.loaded = true;
    char *line = nullptr;
    size_t capacity = 0;
    std::string grp;
    while (getline(&line, &capacity, fp) >= 0) {
        std::string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        if (s[0] == '[') { grp = s.substr(1, s.rfind(']') - 1); if (!fl.g.count(grp)) fl.order.push_back(grp); fl.g[grp]; continue; }
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        fl.g[grp][trim(s.substr(0, eq))] = trim(s.substr(eq + 1));
    }
    free(line);
    if (ferror(fp) || !feof(fp)) fl = File{};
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
Values get_group(const std::string &file, const std::string &group) {
    Values result;
    auto append = [&](File &f) {
        auto g = f.g.find(group);
        if (g != f.g.end()) result.insert(g->second.begin(), g->second.end());
    };
    append(load(file));
    if (!file.empty() && file[0] != '/') append(load("/etc/xdg/" + file));
    return result;
}

bool set(const std::string &file, const std::string &group, const std::string &key, const std::string &value) {
    return set_many(file, group, {{key, value}});
}

bool set_many(const std::string &file, const std::string &group, const Values &changes) {
    if (changes.empty()) return true;
    File &f = load(file);
    bool dirty = false;
    for (const auto &[key, value] : changes) {
        const auto *old = lookup(f, group, key);
        if (!old || *old != value) { dirty = true; break; }
    }
    if (!dirty) return true;

    std::string p = path_of(file), tmp = p + ".tmp.XXXXXX";
    // Do not turn an unreadable user file or broken symlink into an empty config.
    struct stat st{};
    if (!f.loaded && (lstat(p.c_str(), &st) == 0 || errno != ENOENT)) return false;
    int fd = mkostemp(tmp.data(), O_CLOEXEC);
    if (fd < 0) return false;
    FILE *fp = fdopen(fd, "w");
    if (!fp) { close(fd); unlink(tmp.c_str()); return false; }
    if (!f.g.count(group)) f.order.push_back(group);
    auto &values = f.g[group];
    for (auto &[key, value] : changes) values[key] = value;
    if (f.g.count("")) for (auto &kv : f.g[""]) fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    for (auto &gname : f.order) {
        if (gname.empty()) continue;
        fprintf(fp, "\n[%s]\n", gname.c_str());
        for (auto &kv : f.g[gname]) fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    }
    bool ok = !ferror(fp);
    if (fclose(fp) || !ok || rename(tmp.c_str(), p.c_str())) {
        unlink(tmp.c_str());
        f = File{};  // discard the uncommitted values, not the previous file
        return false;
    }
    if (stat(p.c_str(), &st) == 0) {
        f.mtime = st.st_mtim; f.ino = st.st_ino; f.bytes = st.st_size; f.loaded = true;
    } else f = File{};
    return true;
}
void forget(const std::string &file) {
    g_files.erase(path_of(file));
    if (!file.empty() && file[0] != '/') g_files.erase("/etc/xdg/" + file);
}
}
