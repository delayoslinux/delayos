// 하는 일: 도구 페이지의 상태(서비스, DNS, 패키지 캐시, 필요 없는 패키지, 게임 모드, CPU 스케줄러 등)를 읽어요.
//          바꾸는 일은 페이지가 pkexec delay-sys-helper 로 직접 해요 (ctx->spawn, 출력이 보이게).
// 부르는 곳: 설정 페이지 Tools (ctx->call("tools.…")), 시험 도구 sbcli.
// Port of apps/settings/sb/tools.py. Same results; status() stays fast (two systemctl side by side, file reads).
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include "sbkit.h"

namespace ds::settings::sb::tools {
namespace {

const std::vector<std::pair<const char *, const char *>> UNITS = {
    {"oomd", "systemd-oomd.service"}, {"bluetooth", "bluetooth.service"}, {"ananicy", "ananicy-cpp.service"}};
constexpr const char *DNS_FILE = "/etc/systemd/resolved.conf.d/50-delayos-dns.conf";
const Env CENV = {{"LC_ALL", "C"}};

using Props = std::map<std::string, std::string>;

// systemctl [--user] show -p ... for several units in one process -> {Id: {prop: value}}
std::map<std::string, Props> show(const std::vector<std::string> &scope, const std::vector<std::string> &units) {
    std::vector<std::string> a{"systemctl"};
    a.insert(a.end(), scope.begin(), scope.end());
    a.insert(a.end(), {"show", "-p", "Id,LoadState,UnitFileState,ActiveState", "--"});
    a.insert(a.end(), units.begin(), units.end());
    Run r = sh(a, 10, CENV);
    std::map<std::string, Props> res;
    Props cur;
    for (auto &l : sk::split(r.out + "\n", '\n')) {
        if (strip(l).empty()) {
            if (cur.count("Id") && !cur["Id"].empty()) res[cur["Id"]] = cur;
            cur.clear();
            continue;
        }
        size_t e = l.find('=');
        if (e == std::string::npos) cur[l] = "";
        else cur[l.substr(0, e)] = l.substr(e + 1);
    }
    return res;
}

Json unit(const Props *d) {
    if (!d || !d->count("LoadState") || d->at("LoadState") != "loaded")
        return Json::obj({{"installed", false}, {"enabled", false}, {"active", false}});
    auto g = [d](const char *k) { auto it = d->find(k); return it == d->end() ? std::string() : it->second; };
    std::string uf = g("UnitFileState"), as = g("ActiveState");
    return Json::obj({{"installed", true},
                      {"enabled", uf == "enabled" || uf == "enabled-runtime" || uf == "static" || uf == "alias"},
                      {"active", as == "active" || as == "activating" || as == "reloading"}});
}

std::string read1(const std::string &p) {
    std::string s;
    if (is_dir(p) || !read_file(p, s)) return "";
    size_t n = s.find('\n');
    return strip(n == std::string::npos ? s : s.substr(0, n));
}

// CPU security protections at the next start: false only when /etc/default/grub has mitigations=off
bool mitig_next() {
    std::string s;
    if (!read_file("/etc/default/grub", s)) return true;
    for (auto &l : sk::split(s, '\n')) {
        if (!starts(l, "GRUB_CMDLINE_LINUX_DEFAULT=")) continue;
        std::string t = replace_all(replace_all(l, "\"", " "), "'", " ");
        for (auto &w : split_ws(t)) if (w == "mitigations=off") return false;
        return true;
    }
    return true;
}

std::string dns() {
    std::string s;
    if (!read_file(DNS_FILE, s)) return "auto";
    for (auto &l : sk::split(s, '\n')) {
        if (!starts(l, "DNS=")) continue;
        auto w = split_ws(l.substr(4));
        std::string first = w.empty() ? "" : w[0].substr(0, w[0].find('#'));
        if (first == "1.1.1.1") return "cloudflare";
        if (first == "8.8.8.8") return "google";
        if (first == "9.9.9.9") return "quad9";
        if (first == "94.140.14.14") return "adguard";
        return "custom";
    }
    return "auto";
}

// a pacman process is running (not the read-only queries this process starts itself)
bool pacman_running() {
    pid_t me = getpid();
    DIR *d = opendir("/proc");
    if (!d) return false;
    bool found = false;
    while (dirent *e = readdir(d)) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        std::string st;
        if (!read_file(std::string("/proc/") + e->d_name + "/stat", st)) continue;
        size_t a = st.find('('), b = st.rfind(')');
        if (a == std::string::npos || b == std::string::npos || b < a) continue;
        if (st.substr(a + 1, b - a - 1) != "pacman") continue;
        auto f = split_ws(st.substr(b + 2));
        if (f.size() > 1 && atoi(f[1].c_str()) != me) { found = true; break; }
    }
    closedir(d);
    return found;
}

long long cache_bytes() {
    long long n = 0;
    DIR *d = opendir("/var/cache/pacman/pkg");
    if (!d) return 0;
    while (dirent *e = readdir(d)) {
        if (!strstr(e->d_name, ".pkg.tar")) continue;
        struct stat st;
        if (lstat((std::string("/var/cache/pacman/pkg/") + e->d_name).c_str(), &st) == 0 && S_ISREG(st.st_mode)) n += st.st_size;
    }
    closedir(d);
    return n;
}

bool py_int(const std::string &s, long long &v) {
    std::string t = strip(s);
    if (t.empty()) return false;
    char *e = nullptr;
    v = strtoll(t.c_str(), &e, 10);
    return e && *e == 0;
}

Json sysfiles() {
    std::string s;
    if (!read_file("/run/delay-sysfiles/last", s)) return Json::obj();
    std::map<std::string, std::string> kv;
    for (auto &l : sk::split(s, '\n')) {
        std::string t = strip(l);
        size_t e = t.find('=');
        if (e != std::string::npos) kv[t.substr(0, e)] = t.substr(e + 1);
    }
    if (kv["root"] != "/") return Json::obj();
    long long c = 0, dm = 0, f = 0, db = 0;
    auto num = [&kv](const char *k, long long &v) { return !kv.count(k) ? (v = 0, true) : py_int(kv[k], v); };
    if (!num("checked", c) || !num("damaged", dm) || !num("files", f) || !num("db", db)) return Json::obj();
    return Json::obj({{"checked", c}, {"damaged", dm}, {"files", f}, {"db", db},
                      {"keyring", kv.count("keyring") ? kv["keyring"] : std::string("ok")},
                      {"result", kv.count("result") ? kv["result"] : std::string()}});
}

std::string human(double n) {
    static const char *u[] = {"B", "KB", "MB", "GB"};
    for (int i = 0; i < 4; i++) {
        if (n < 1024 || i == 3) {
            char b[64];
            snprintf(b, sizeof b, (i < 2 || n >= 100) ? "%.0f %s" : "%.1f %s", n, u[i]);
            return b;
        }
        n /= 1024;
    }
    return "";
}

std::set<std::string> pacman_names() {
    std::set<std::string> names;
    for (auto &d : list_dir("/var/lib/pacman/local")) {
        size_t a = d.rfind('-');
        if (a == std::string::npos || a == 0) continue;
        size_t b = d.rfind('-', a - 1);
        if (b == std::string::npos || b == 0) continue;
        names.insert(d.substr(0, b));
    }
    if (names.empty())
        for (auto &l : sk::split(sh({"pacman", "-Qq"}, 20, CENV).out, '\n')) if (!strip(l).empty()) names.insert(strip(l));
    return names;
}

Json orphans() {
    Json a = Json::arr();
    for (auto &l : sk::split(sh({"pacman", "-Qdt"}, 20, CENV).out, '\n')) {
        auto f = split_ws(l);
        if (f.empty()) continue;
        a.push(Json::obj({{"name", f[0]}, {"version", f.size() > 1 ? f[1] : std::string()}}));
    }
    return a;
}

bool x_ok(const char *p) { return access(p, X_OK) == 0; }

Json status() {
    auto names = pacman_names();
    bool psd_pkg = names.count("profile-sync-daemon") > 0;
    std::map<std::string, Props> sysu, useru;
    std::vector<std::string> us;
    for (auto &u : UNITS) us.push_back(u.second);
    parallel({[&] { sysu = show({}, us); }, [&] { if (psd_pkg) useru = show({"--user"}, {"psd.service"}); }});
    Json opts = Json::obj();
    for (auto &u : UNITS) {
        auto it = sysu.find(u.second);
        opts.set(u.first, unit(it == sysu.end() ? nullptr : &it->second));
    }
    if (psd_pkg) { auto it = useru.find("psd.service"); opts.set("psd", unit(it == useru.end() ? nullptr : &it->second)); }
    else opts.set("psd", Json::obj({{"installed", false}, {"enabled", false}, {"active", false}}));
    for (auto &f : opts.fields()) f.second.set("available", f.second["installed"].truthy() || f.first == "psd");
    std::string run = env("XDG_RUNTIME_DIR");
    if (run.empty()) run = "/tmp";
    long long cache = cache_bytes();
    std::vector<std::string> rings;
    if (is_dir("/usr/share/pacman/keyrings"))
        for (auto &f : list_dir("/usr/share/pacman/keyrings")) if (ends(f, ".gpg")) rings.push_back(f.substr(0, f.size() - 4));
    std::sort(rings.begin(), rings.end());
    std::string mirror = have("rate-mirrors") ? "rate-mirrors" : have("reflector") ? "reflector" : "";
    std::string state = env("XDG_STATE_HOME");
    if (state.empty()) state = home() + "/.local/state";
    bool mitig_running = true;
    for (auto &w : split_ws(read1("/proc/cmdline"))) if (w == "mitigations=off") mitig_running = false;
    std::string sched = read1("/var/lib/delay/scx-on");
    return Json::obj({
        {"ok", true},
        {"opts", opts},
        {"dns", dns()},
        {"lock", exists("/var/lib/pacman/db.lck")},
        {"pacmanRunning", pacman_running()},
        {"keyrings", Json::strs(rings)},
        {"mirrorTool", mirror},
        {"cache", human(double(cache))}, {"cacheBytes", cache},
        {"packages", (long long)names.size()},
        {"sysfiles", sysfiles()},
        {"gaming", exists(run + "/delay-gaming")},
        {"gamingCli", x_ok("/usr/local/bin/delay-gamemode")},
        {"steamAuto", exists(state + "/delayos/steam-launch.on")},
        {"steamAutoCli", x_ok("/usr/bin/delay-steam-launch")},
        {"store", have("delay-store")},
        {"sched", sched.empty() ? std::string("bore") : sched},
        {"schedExt", is_dir("/sys/kernel/sched_ext") && exists("/usr/lib/systemd/system/scx_loader.service")},
        {"mitigNext", mitig_next()},
        {"mitigRunning", mitig_running},
        {"mitigCan", exists("/etc/default/grub") && !exists("/run/archiso")},
    });
}

Json reinstall_preview() {
    Run r = sh({"pacman", "-Sl"}, 30, CENV);
    std::set<std::string> seen;
    std::vector<std::string> pk;
    for (auto &l : sk::split(r.out, '\n')) {
        auto f = split_ws(l);
        if (f.size() >= 3 && !seen.count(f[1])) {
            seen.insert(f[1]);
            if (f.size() == 4 && f[3] == "[installed]") pk.push_back(f[1]);
        }
    }
    if (pk.empty()) return Json::obj({{"count", 0}, {"size", ""}, {"foreign", 0}});
    std::vector<std::string> a{"pacman", "-Sp", "--print-format", "%s", "--"};
    a.insert(a.end(), pk.begin(), pk.end());
    Run p = sh(a, 60, CENV);
    long long total = 0;
    for (auto &w : split_ws(p.out))
        if (!w.empty() && std::all_of(w.begin(), w.end(), [](char c) { return c >= '0' && c <= '9'; })) total += atoll(w.c_str());
    long long foreign = (long long)pacman_names().size() - (long long)pk.size();
    return Json::obj({{"count", (long long)pk.size()}, {"size", p.rc == 0 ? human(double(total)) : std::string()},
                      {"foreign", std::max(0LL, foreign)}});
}

} // namespace

SB_FN("tools.status", [](const Json &) -> Json { return status(); });
SB_FN("tools.details", [](const Json &) -> Json { return Json::obj({{"orphans", orphans()}}); });
SB_FN("tools.orphans", [](const Json &) -> Json { return Json::obj({{"orphans", orphans()}}); });
SB_FN("tools.reinstall_preview", [](const Json &) -> Json { return reinstall_preview(); });

} // namespace ds::settings::sb::tools
