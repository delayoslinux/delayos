// 하는 일: 시스템·정보·저장소 페이지 뒷단이에요: PC 이름과 모델, 업데이트 상태, PC 이름 바꾸기, 장치 사양, 디스크 사용량, 정리.
// 부르는 곳: 설정 페이지 System, About, Storage (ctx->call("system.…")), 시험 도구 sbcli.
// Port of the non-power parts of apps/settings/sb/system.py (power, notifications: power.cpp, notify.cpp). Same results.
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <mutex>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <filesystem>
#include "sbkit.h"

namespace ds::settings::sb::sysm {
namespace {

std::string readf(const std::string &p, const std::string &d = "") {
    std::string s;
    if (is_dir(p) || !read_file(p, s)) return d;
    return strip(s);
}

// system.py _human
std::string human(double n) {
    static const char *u[] = {"B", "KB", "MB", "GB", "TB"};
    for (int i = 0; i < 5; i++) {
        if (n < 1024 || i == 4) {
            char b[64];
            snprintf(b, sizeof b, (i < 2 || n >= 100) ? "%.0f %s" : "%.1f %s", n, u[i]);
            return b;
        }
        n /= 1024;
    }
    return "";
}

std::string nodename() { struct utsname u{}; uname(&u); return u.nodename; }

Json device() {
    std::string model = strip(readf("/sys/class/dmi/id/sys_vendor") + " " + readf("/sys/class/dmi/id/product_name"));
    if (contains(model, "VMware") || contains(model, "QEMU") || contains(model, "VirtualBox")) model += tr(" (가상 머신)");
    std::string host = nodename();
    if (host.empty()) host = readf("/etc/hostname", "delayos");
    return Json::obj({{"hostname", host}, {"model", model.empty() ? std::string("PC") : model}});
}

// the version part of a pacman db folder "<name>-<ver>-<rel>" for a package called name, "" when not there
std::string pkg_ver(const std::string &name, bool digit_only = false) {
    std::string best;
    for (auto &d : list_dir("/var/lib/pacman/local")) {
        if (!starts(d, name + "-")) continue;
        std::string rest = d.substr(name.size() + 1);
        size_t dash = rest.rfind('-');
        if (dash == std::string::npos) continue;
        std::string ver = rest.substr(0, dash);
        if (ver.find('-') != std::string::npos) continue;     // another package (name-foo-1.0-1)
        if (digit_only && (ver.empty() || !isdigit((unsigned char)ver[0]))) continue;
        if (ver > best) best = ver;
    }
    return best;
}

std::map<std::string, std::string> osrel() {
    std::map<std::string, std::string> d;
    for (auto &l : lines(readf("/etc/os-release"))) {
        size_t e = l.find('=');
        if (e == std::string::npos) continue;
        std::string v = l.substr(e + 1);
        while (!v.empty() && v.front() == '"') v.erase(0, 1);
        while (!v.empty() && v.back() == '"') v.pop_back();
        d[l.substr(0, e)] = v;
    }
    return d;
}

std::string os_version(std::map<std::string, std::string> &o) {
    std::string pkg = pkg_ver("delayos-settings-base", true);
    std::string img = readf("/var/lib/delay/image-version", "");
    if (!pkg.empty() && !img.empty()) return pkg + " (ISO " + img + ")";
    if (!pkg.empty()) return pkg;
    if (!img.empty()) return img;
    return o.count("VERSION_ID") ? o["VERSION_ID"] : o["BUILD_ID"];
}

std::vector<std::string> qfields(const std::string &l) {
    std::vector<std::string> f;
    size_t i = 0;
    while ((i = l.find('"', i)) != std::string::npos) {
        size_t j = l.find('"', i + 1);
        if (j == std::string::npos) break;
        f.push_back(l.substr(i + 1, j - i - 1));
        i = j + 1;
    }
    return f;
}

Json gpus() {
    Json res = Json::arr();
    for (auto &l : lines(out({"lspci", "-mm"}))) {
        if (!contains(l, "\"VGA compatible controller\"") && !contains(l, "\"3D controller\"") && !contains(l, "\"Display controller\""))
            continue;
        auto f = qfields(l);
        if (f.size() < 3) continue;
        std::string v = replace_all(replace_all(f[1], " Corporation", ""), "Advanced Micro Devices, Inc. [AMD/ATI]", "AMD");
        res.push(v + " " + f[2]);
    }
    return res;
}

std::string plasma_version() {
    std::string v = pkg_ver("plasma-workspace");
    if (!v.empty()) { size_t c = v.find(':'); return c == std::string::npos ? v : v.substr(c + 1); }
    return strip(replace_all(out({"plasmashell", "--version"}), "plasmashell", ""));
}

// the Qt the desktop runs on (the Python app said its own PySide6 Qt: the same qt6-base)
std::string qt_version() {
    std::string v = pkg_ver("qt6-base");
    size_t c = v.find(':');
    return c == std::string::npos ? v : v.substr(c + 1);
}

std::mutex once_mu;
Json gpus_once() {
    static bool done = false;
    static Json v;
    std::lock_guard<std::mutex> l(once_mu);
    if (!done) { v = gpus(); done = true; }
    return v;
}
std::string plasma_once() {
    static bool done = false;
    static std::string v;
    std::lock_guard<std::mutex> l(once_mu);
    if (!done) { v = plasma_version(); done = true; }
    return v;
}

bool secure_boot() {
    std::string s;
    if (!read_file("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", s)) return false;
    return s.size() >= 5 && s[4] == 1;
}

// "%d" one after the other (Python "%d시간 %d분" % (h, m))
std::string pct_d(std::string f, std::initializer_list<long long> v) {
    for (long long x : v) {
        size_t p = f.find("%d");
        if (p == std::string::npos) break;
        f.replace(p, 2, std::to_string(x));
    }
    return f;
}
std::string pct_s(std::string f, const std::string &v) {
    size_t p = f.find("%s");
    if (p != std::string::npos) f.replace(p, 2, v);
    return f;
}

Json summary() {
    Json dev = device();
    std::string cpu;
    for (auto &l : lines(readf("/proc/cpuinfo"))) {
        if (starts(l, "model name")) {
            size_t c = l.find(':');
            if (c != std::string::npos) cpu = join(split_ws(l.substr(c + 1)), " ");
            break;
        }
    }
    long long mem = 0;
    for (auto &l : lines(readf("/proc/meminfo")))
        if (starts(l, "MemTotal")) { auto f = split_ws(l); if (f.size() > 1) mem = atoll(f[1].c_str()) * 1024; }
    auto o = osrel();
    struct utsname u{};
    uname(&u);
    struct statvfs st{};
    double total = 0, used = 0;
    if (statvfs("/", &st) == 0) {
        total = double(st.f_blocks) * st.f_frsize;
        used = total - double(st.f_bfree) * st.f_frsize;
    }
    double up = atof(readf("/proc/uptime", "0").c_str());
    long long upi = (long long)up;
    Json r = Json::obj({
        {"hostname", dev["hostname"]}, {"model", dev["model"]}, {"cpu", cpu}, {"cores", (long long)sysconf(_SC_NPROCESSORS_ONLN)},
        {"ram", human(double(mem))}, {"ramBytes", mem}, {"gpus", gpus_once()},
        {"os", o.count("PRETTY_NAME") ? o["PRETTY_NAME"] : std::string("DelayOS")}, {"osVersion", os_version(o)},
        {"kernel", std::string(u.release)}, {"plasma", plasma_once()}, {"qt", qt_version()},
        {"disk", human(total)}, {"diskUsed", human(used)}, {"diskFrac", total > 0 ? used / total : 0.0},
        {"uptime", pct_d(tr("%d시간 %d분"), {upi / 3600, (upi % 3600) / 60})},
        {"arch", std::string(u.machine)},
        {"secureBoot", secure_boot() ? tr("켬") : tr("끔")},
    });
    return r;
}

Json rename(const std::string &name) {
    auto r = sh({"hostnamectl", "set-hostname", "--", name}, 600);   // 600 s: a password prompt may still be open
    return Json::obj({{"ok", r.rc == 0}});
}

bool all_digits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}
size_t digits_at(std::string_view s, size_t i) { size_t j = i; while (j < s.size() && s[j] >= '0' && s[j] <= '9') j++; return j - i; }

// the last check written by 업데이트 및 드라이버, said in today's language
Json update_status() {
    std::string t = kread("delayosrc", "Updates", "LastResult", "");
    std::string_view v = t;
    std::string_view rest;
    if (starts(v, "최신 상태 · ")) rest = v.substr(strlen("최신 상태 · "));
    else if (starts(v, "Up to date · ")) rest = v.substr(strlen("Up to date · "));
    bool done = false;
    if (!rest.empty()) {
        size_t a = digits_at(rest, 0);
        std::string_view r2 = rest.substr(a);
        size_t sep = starts(r2, "월 ") ? strlen("월 ") : starts(r2, "/") ? 1 : 0;
        if (a && sep) {
            std::string mon(rest.substr(0, a));
            r2 = r2.substr(sep);
            size_t b = digits_at(r2, 0);
            std::string day(r2.substr(0, b));
            r2 = r2.substr(b);
            if (starts(r2, "일")) r2 = r2.substr(strlen("일"));
            if (b && r2.size() == 6 && r2[0] == ' ' && all_digits(r2.substr(1, 2)) && r2[3] == ':' && all_digits(r2.substr(4, 2))) {
                std::string md = replace_all(replace_all(tr("%1월 %2일 "), "%1", mon), "%2", day);
                t = pct_s(tr("최신 상태 · %s"), md + std::string(r2.substr(1)));
                done = true;
            }
        }
    }
    if (!done) {
        std::string n;
        if (starts(v, "업데이트 ") && ends(v, "개 사용 가능")) {
            std::string_view m = v.substr(strlen("업데이트 "), v.size() - strlen("업데이트 ") - strlen("개 사용 가능"));
            if (all_digits(m)) n = m;
        } else if (starts(v, "Updates available: ") && all_digits(v.substr(strlen("Updates available: ")))) {
            n = v.substr(strlen("Updates available: "));
        }
        if (!n.empty()) t = pct_s(tr("업데이트 %s개 사용 가능"), n);
    }
    return Json::obj({{"text", t}});
}

long long du(const std::string &path) {
    auto r = sh({"du", "-sb", path}, 20);
    auto f = split_ws(r.out);
    return f.empty() ? 0 : atoll(f[0].c_str());
}

Json storage() {
    Json drives = Json::arr();
    std::vector<std::string> seen;
    auto df = lines(out({"df", "-B1", "--output=source,size,used,avail,fstype,target", "-x", "tmpfs", "-x", "devtmpfs",
                         "-x", "efivarfs", "-x", "squashfs", "-x", "overlay"}));
    for (size_t i = 1; i < df.size(); i++) {
        // the mount point last and split at most 5 times: "/mnt/Game Drive" stays one field
        std::vector<std::string> q;
        std::string_view l = df[i];
        size_t p = 0;
        while (q.size() < 5) {
            while (p < l.size() && isspace((unsigned char)l[p])) p++;
            if (p >= l.size()) break;
            size_t e = p;
            while (e < l.size() && !isspace((unsigned char)l[e])) e++;
            q.emplace_back(l.substr(p, e - p));
            p = e;
        }
        while (p < l.size() && isspace((unsigned char)l[p])) p++;
        if (q.size() < 5 || p >= l.size()) continue;
        std::string target = strip(std::string(l.substr(p)));
        const std::string &src = q[0], &size = q[1], &usd = q[2], &avail = q[3], &fs = q[4];
        if (!all_digits(size) || !all_digits(usd) || !all_digits(avail)) continue;
        if (starts(target, "/boot") || starts(target, "/efi") || starts(target, "/run") || starts(target, "/var/lib/docker")) continue;
        if (std::find(seen.begin(), seen.end(), src) != seen.end()) continue;   // btrfs subvolumes of one partition
        seen.push_back(src);
        double sz = atof(size.c_str()), us = atof(usd.c_str());
        drives.push(Json::obj({{"dev", src}, {"mount", target}, {"size", human(sz)}, {"used", human(us)},
                               {"free", human(atof(avail.c_str()))}, {"frac", sz > 0 ? us / sz : 0.0}, {"fs", fs}}));
    }
    if (drives.size() == 0) {   // live session: the RAM overlay root
        struct statvfs st{};
        double total = 0, freeb = 0;
        if (statvfs("/", &st) == 0) { total = double(st.f_blocks) * st.f_frsize; freeb = double(st.f_bavail) * st.f_frsize; }
        double used = total - (st.f_bfree * double(st.f_frsize));
        drives.push(Json::obj({{"dev", "airootfs"}, {"mount", "/"}, {"size", human(total)}, {"used", human(used)},
                               {"free", human(freeb)}, {"frac", total > 0 ? used / total : 0.0}, {"fs", "overlay"}}));
    }
    std::string h = home();
    struct G { const char *key; std::string name; std::vector<std::string> paths; };
    std::vector<G> groups = {
        {"cache", tr("임시 파일"), {h + "/.cache"}},
        {"trash", tr("휴지통"), {h + "/.local/share/Trash"}},
        {"pkg", tr("패키지 캐시"), {"/var/cache/pacman/pkg"}},
        {"flatpak", tr("Flatpak 앱"), {"/var/lib/flatpak"}},
        {"docs", tr("문서 및 사진"), {h + "/Documents", h + "/Pictures", h + "/문서", h + "/사진"}},
        {"games", tr("게임"), {h + "/.local/share/Steam", h + "/Games"}},
    };
    // one du per existing folder, side by side (the page waits for the slowest, not the sum)
    std::vector<std::string> paths;
    for (auto &g : groups) for (auto &p : g.paths) if (is_dir(p)) paths.push_back(p);
    std::vector<long long> sizes(paths.size(), 0);
    std::vector<std::function<void()>> calls;
    for (size_t i = 0; i < paths.size(); i++) calls.push_back([&, i] { sizes[i] = du(paths[i]); });
    parallel(calls);
    Json cats = Json::arr();
    for (auto &g : groups) {
        long long b = 0;
        for (auto &p : g.paths)
            for (size_t i = 0; i < paths.size(); i++) if (paths[i] == p) b += sizes[i];
        cats.push(Json::obj({{"key", g.key}, {"name", g.name}, {"bytes", b}, {"size", human(double(b))}}));
    }
    return Json::obj({{"drives", drives}, {"cats", cats}});
}

void rmtree(const std::string &p) {
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
}

Json clean(const std::string &what) {
    std::string h = home();
    bool ok = true;
    if (what == "cache") {
        // only what is rebuilt on its own: thumbnails, shader/QML caches, package-helper caches ("*cache*"), no other app's state
        std::string c = h + "/.cache";
        bool left = false;
        auto safe = [](const std::string &n) {
            std::string l = lower(n);
            static const char *const names[] = {"thumbnails", "pip", "yay", "paru", "fontconfig", "nvidia", "amd", "mesa_shader_cache_db_old"};
            for (const char *x : names) if (l == x) return true;
            return l.find("cache") != std::string::npos && l.rfind("delayos", 0) != 0 && l.find("kwallet") == std::string::npos;
        };
        for (auto &n : list_dir(c)) {
            if (!safe(n)) continue;
            std::string p = c + "/" + n;
            rmtree(p);
            if (access(p.c_str(), F_OK) == 0) left = true;
        }
        ok = !left;
    } else if (what == "trash") {
        std::string t = h + "/.local/share/Trash";
        // gio needs gvfs for trash:// : without it the folders are emptied here
        if (!(have("gio") && sh({"gio", "trash", "--empty"}).rc == 0)) {
            for (const char *sub : {"files", "info", "expunged"}) {
                std::string d = t + "/" + sub;
                for (auto &n : list_dir(d)) {
                    std::string p = d + "/" + n;
                    std::error_code ec;
                    if (std::filesystem::is_symlink(p, ec) || !std::filesystem::is_directory(p, ec)) unlink(p.c_str());
                    else rmtree(p);
                }
            }
        }
        ok = !(is_dir(t + "/files") && !list_dir(t + "/files").empty());
    }
    Json r = storage();
    r.set("ok", ok);
    return r;
}

} // namespace

SB_FN("system.device", [](const Json &) -> Json { return device(); });
SB_FN("system.summary", [](const Json &) -> Json { return summary(); });
SB_FN("system.rename", [](const Json &a) -> Json { return rename(a[size_t{0}].s()); });
SB_FN("system.update_status", [](const Json &) -> Json { return update_status(); });
SB_FN("system.storage", [](const Json &) -> Json { return storage(); });
SB_FN("system.clean", [](const Json &a) -> Json { return clean(a[size_t{0}].s()); });

} // namespace ds::settings::sb::sysm
