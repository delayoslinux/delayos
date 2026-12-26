// 하는 일: 성능 페이지 자료예요. CPU·메모리·디스크·네트워크·GPU 의 고정 정보(이름·캐시·슬롯·PCI 위치)와 실시간 수치,
//          센서(hwmon 온도·팬·전압·전력, RAPL, CPU 클럭, 배터리), NVIDIA 는 성능 페이지가 보일 때만 nvidia-smi 하나로 읽어요.
// 부르는 곳: backend.h 의 Perf::build (작업 스레드). 파이썬 판 hwinfo.py, sensors.py, main.py _sample_perf 를 옮긴 것이에요.
#include "backend.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <net/if.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <climits>
#include <cstring>
#include <ctime>
#include <thread>
#include "../common/syskit.h"

namespace tmgr {
using sk::tr;

namespace {
const double GB = 1073741824.0;
const float NaN = std::nanf("");

std::string r(const std::string &path, size_t n = 4096) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    std::string s(n, '\0');
    ssize_t k = read(fd, s.data(), n);
    close(fd);
    s.resize(k > 0 ? size_t(k) : 0);
    return sk::strip(s);
}
bool numof(const std::string &s, long long &v) {
    if (s.empty()) return false;
    char *e = nullptr;
    errno = 0;
    v = strtoll(s.c_str(), &e, 10);
    return errno == 0 && e && *e == '\0';
}
long long ival(const std::string &path, long long def = 0) { long long v; return numof(r(path, 64), v) ? v : def; }
bool nval(const std::string &path, long long &v) { return numof(r(path, 64), v); }
std::vector<std::string> ls(const std::string &d) { return sk::list_dir(d); }
std::string realpath_s(const std::string &p) {
    char buf[PATH_MAX];
    return realpath(p.c_str(), buf) ? std::string(buf) : std::string();
}
bool all_digits(std::string_view s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
// natural order: temp2 < temp10
bool natless(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (isdigit((unsigned char)a[i]) && isdigit((unsigned char)b[j])) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && isdigit((unsigned char)a[i2])) i2++;
            while (j2 < b.size() && isdigit((unsigned char)b[j2])) j2++;
            long long x = atoll(a.substr(i, i2 - i).c_str()), y = atoll(b.substr(j, j2 - j).c_str());
            if (x != y) return x < y;
            i = i2; j = j2;
        } else {
            if (a[i] != b[j]) return (unsigned char)a[i] < (unsigned char)b[j];
            i++; j++;
        }
    }
    return a.size() - i < b.size() - j;
}

std::string size_text(double b) {
    if (b >= 1024 * 1048576.0) { double v = b / GB; return fmt(v >= 100 ? "%.0f GB" : "%.1f GB", v); }
    if (b >= 1048576) return fmt(b < 10 * 1048576.0 ? "%.1f MB" : "%.0f MB", b / 1048576);
    return fmt("%.0f KB", b / 1024);
}
sk::Json dmi() {
    std::string s;
    if (!sk::read_file("/run/delay/dmi.json", s)) return sk::Json::obj();
    return sk::Json::parse(s);
}
std::map<std::string, std::string> udev(const std::string &name) {
    std::map<std::string, std::string> d;
    std::string s;
    if (!sk::read_file("/run/udev/data/" + name, s)) return d;
    for (auto &l : sk::lines(s))
        if (sk::starts(l, "E:")) { auto k = l.find('='); if (k != std::string::npos) d[l.substr(2, k - 2)] = l.substr(k + 1); }
    return d;
}
std::string pci_name(const std::string &addr) {
    auto u = udev("+pci:" + addr);
    std::string vendor = u["ID_VENDOR_FROM_DATABASE"], model = u["ID_MODEL_FROM_DATABASE"];
    if (model.empty()) {
        std::string out = sk::strip(sk::sh({"lspci", "-mm", "-s", addr}, 3).out);
        std::vector<std::string> parts;
        size_t p = 0;
        while (p < out.size()) {               // "a" "b" "c": the quoted fields
            auto q = out.find('"', p);
            if (q == std::string::npos) break;
            auto e = out.find('"', q + 1);
            if (e == std::string::npos) break;
            parts.push_back(out.substr(q + 1, e - q - 1));
            p = e + 1;
        }
        if (parts.size() >= 3) { vendor = parts[1]; model = parts[2]; }
    }
    if (model.find('[') != std::string::npos && sk::ends(model, "]")) model = model.substr(model.rfind('[') + 1, model.size() - model.rfind('[') - 2);
    std::string shrt = vendor == "NVIDIA Corporation" ? "NVIDIA" : vendor == "Advanced Micro Devices, Inc. [AMD/ATI]" || vendor == "Advanced Micro Devices, Inc. [AMD]" ? "AMD"
                     : vendor == "Intel Corporation" ? "Intel" : vendor;
    if (model.empty()) return {};
    std::string m = model.substr(0, model.find(" / "));
    if (!shrt.empty() && !sk::starts(sk::lower(model), sk::lower(shrt))) return shrt + " " + m;
    return m;
}
std::string pci_loc(const std::string &addr) {
    auto p = sk::split(addr, ':');
    if (p.size() != 3) return addr;
    auto q = sk::split(p[2], '.');
    if (q.size() != 2) return addr;
    char *e1, *e2, *e3;
    long bus = strtol(p[1].c_str(), &e1, 16), dev = strtol(q[0].c_str(), &e2, 16), fn = strtol(q[1].c_str(), &e3, 16);
    if (*e1 || *e2 || *e3) return addr;
    return fmt(tr("PCI 버스 %d, 장치 %d, 기능 %d").c_str(), int(bus), int(dev), int(fn));
}

// ---------------------------------------------------------------- sensors (sensors.py)
const double TEMP_MAX = 150.0, WARM = 80.0, HOT = 90.0;
bool use_fahrenheit() {
    for (const char *k : {"LC_ALL", "LC_MEASUREMENT", "LANG"}) {
        std::string v = sk::env(k);
        if (!v.empty()) return v.substr(0, v.find_first_of(".@")) == "en_US";
    }
    return false;
}
std::string fmt_temp(double c, bool f) { return f ? fmt("%d °F", int(std::lround(c * 9 / 5 + 32))) : fmt("%d °C", int(std::lround(c))); }
std::string level(double c, double crit = 0) { return c > HOT || (crit > 0 && c >= crit) ? "hot" : c > WARM ? "warm" : "normal"; }
std::string fmt_value(const std::string &kind, double v, bool f = false) {
    if (kind == "temp") return fmt_temp(v, f);
    if (kind == "fan") return fmt("%d RPM", int(v));
    if (kind == "pwm") return fmt("%d%%", int(v));
    if (kind == "in") return fmt("%.3f V", v);
    if (kind == "power") return fmt("%.1f W", v);
    if (kind == "freq") return v >= 1000 ? fmt("%.2f GHz", v / 1000.0) : fmt("%d MHz", int(v));
    if (kind == "curr") return fmt("%.2f A", v);
    return fmt("%g", v);
}
struct Sensor { std::string id, kind, label; double value = 0, crit = 0, mn = 0, mx = 0; int pwm = -1; bool has_mm = false; };
struct Chip { std::string name, title; std::vector<Sensor> sensors; };
struct GpuX { std::map<std::string, double> v; std::pair<double, double> vram{-1, -1}; };
struct Battery { std::string name, status, unit, model, tech; double capacity = -1, watts = -1, health = -1, left = -1, full = 0, design = 0; };
struct SensRead {
    std::vector<Chip> chips;
    double ctemp = NaN, cpower = NaN;
    std::vector<std::pair<std::string, double>> freqs;
    std::map<std::string, GpuX> gpus;
    std::map<std::string, double> disks;
    std::vector<Battery> batteries;
};
int order_of(const std::string &prefix) {
    static const std::map<std::string, int> o{{"temp", 0}, {"fan", 1}, {"power", 2}, {"curr", 3}, {"in", 4}, {"freq", 5}};
    auto it = o.find(prefix);
    return it == o.end() ? 9 : it->second;
}
std::string stem_prefix(const std::string &stem) { size_t k = stem.size(); while (k > 0 && isdigit((unsigned char)stem[k - 1])) k--; return stem.substr(0, k); }

class Sensors {
public:
    struct Raw { std::string dir, hid, name, dev; std::vector<std::string> files; };
    std::vector<Raw> chips;
    double scan_t = -1e9;
    std::map<std::string, std::pair<double, double>> mm;
    bool rapl_ok = true, rapl_known = false;
    std::string rapl_path;
    double rapl_t = -1;
    long long rapl_e = 0;
    bool disk_map_ok = false;
    std::map<std::string, std::string> disk_map;
    static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

    void scan() {
        double t = now();
        if (!chips.empty() && t - scan_t < 60) return;
        scan_t = t;
        chips.clear();
        auto hs = ls("/sys/class/hwmon");
        std::sort(hs.begin(), hs.end(), natless);
        for (auto &h : hs) {
            std::string d = "/sys/class/hwmon/" + h, name = r(d + "/name", 128);
            if (name.empty()) continue;
            std::string dev = sk::exists(d + "/device") ? realpath_s(d + "/device") : "";
            auto files = ls(d);
            if (!std::any_of(files.begin(), files.end(), [](const std::string &f) { return sk::ends(f, "_input"); }) && !dev.empty()) {
                d += "/device";
                files = ls(d);
            }
            chips.push_back({d, h, name, dev, files});
        }
        disk_map_ok = false;
    }
    std::vector<Sensor> chip_sensors(const Raw &c) {
        std::set<std::string> fs(c.files.begin(), c.files.end());
        std::vector<std::string> sorted(c.files.begin(), c.files.end());
        std::sort(sorted.begin(), sorted.end(), [](const std::string &a, const std::string &b) {
            int oa = order_of(stem_prefix(a.substr(0, a.find('_')))), ob = order_of(stem_prefix(b.substr(0, b.find('_'))));
            return oa != ob ? oa < ob : natless(a, b);
        });
        std::vector<Sensor> out;
        for (auto &f : sorted) {
            if (!sk::ends(f, "_input") && !(sk::starts(f, "power") && sk::ends(f, "_average"))) continue;
            std::string stem = f.substr(0, f.rfind('_')), prefix = stem_prefix(stem);
            double div;
            if (prefix == "temp" || prefix == "in" || prefix == "curr") div = 1000;
            else if (prefix == "fan") div = 1;
            else if (prefix == "power" || prefix == "freq") div = 1e6;
            else continue;
            if (prefix == "power" && sk::ends(f, "_input") && fs.count(stem + "_average")) continue;   // amdgpu: the average wins
            long long raw;
            if (!nval(c.dir + "/" + f, raw)) continue;
            double v = double(raw) / div;
            std::string idx = stem.substr(prefix.size());
            if (prefix == "temp" && !(v > 0 && v <= TEMP_MAX)) continue;
            if (prefix == "fan" && (v < 0 || v > 30000 || (v == 0 && !fs.count("pwm" + idx)))) continue;
            if (prefix == "in" && v <= 0) continue;
            if (prefix == "power" && (v < 0 || v > 5000)) continue;
            Sensor s;
            s.id = c.hid + "/" + stem;
            s.kind = prefix;
            s.label = r(c.dir + "/" + stem + "_label", 128);
            if (s.label.empty()) s.label = stem;
            s.value = v;
            if (prefix == "temp") { long long cr; if (nval(c.dir + "/" + stem + "_crit", cr) && cr / 1000.0 > 0 && cr / 1000.0 <= TEMP_MAX) s.crit = cr / 1000.0; }
            if (prefix == "fan" && fs.count("pwm" + idx)) { long long pw; if (nval(c.dir + "/pwm" + idx, pw) && pw >= 0 && pw <= 255) s.pwm = int(std::lround(pw * 100.0 / 255)); }
            out.push_back(s);
        }
        return out;
    }
    std::string disk_of(const std::string &name, const std::string &dev) {
        if (dev.empty()) return {};
        if (!disk_map_ok) {
            disk_map.clear();
            for (auto &b : ls("/sys/block")) {
                std::string dl = "/sys/block/" + b + "/device";
                if (sk::exists(dl)) disk_map.emplace(realpath_s(dl), b);
            }
            disk_map_ok = true;
        }
        if (auto it = disk_map.find(dev); it != disk_map.end()) return it->second;
        std::string base = sk::basename(dev);
        if (name == "nvme" && sk::starts(base, "nvme")) {       // nvme0 -> nvme0n1 (multipath: no device link)
            std::vector<std::string> v;
            for (auto &[k, b] : disk_map) v.push_back(b);
            std::sort(v.begin(), v.end());
            for (auto &b : v) if (sk::starts(b, base + "n")) return b;
        }
        auto bl = ls(dev + "/block");
        return bl.empty() ? std::string() : bl[0];
    }
    std::vector<std::pair<std::string, double>> cpu_freqs() {
        std::vector<std::string> cs;
        for (auto &c : ls("/sys/devices/system/cpu")) if (sk::starts(c, "cpu") && all_digits(std::string_view(c).substr(3))) cs.push_back(c);
        std::sort(cs.begin(), cs.end(), natless);
        std::vector<std::pair<std::string, double>> out;
        for (auto &c : cs) { long long v; if (nval("/sys/devices/system/cpu/" + c + "/cpufreq/scaling_cur_freq", v) && v) out.push_back({c, v / 1000.0}); }
        return out;
    }
    double cpu_power() {
        if (!rapl_ok) return NaN;
        if (!rapl_known) {
            rapl_known = true;
            rapl_path = "/sys/class/powercap/intel-rapl:0/energy_uj";
            long long v;
            if (!nval(rapl_path, v)) { rapl_ok = false; return NaN; }
        }
        long long e;
        if (!nval(rapl_path, e)) { rapl_ok = false; return NaN; }
        double t = now();
        double pt = rapl_t;
        long long pe = rapl_e;
        rapl_t = t; rapl_e = e;
        if (pt < 0 || t - pt <= 0.05) return NaN;
        double de = double(e - pe);
        if (de < 0) {                                          // the counter wrapped
            long long rng;
            if (!nval(sk::dirname(rapl_path) + "/max_energy_range_uj", rng) || !rng) return NaN;
            de += double(rng);
        }
        double w = de / 1e6 / (t - pt);
        return w >= 0 && w < 2000 ? w : NaN;
    }
    static int dpm_current(const std::string &path) {
        for (auto &line : sk::lines(r(path, 2048))) {
            std::string l = sk::strip(line);
            if (!sk::ends(l, "*")) continue;
            std::string v = sk::lower(sk::strip(l.substr(l.find(':') + 1)));
            while (!v.empty() && (v.back() == '*' || v.back() == ' ')) v.pop_back();
            v = sk::strip(sk::replace_all(v, "mhz", ""));
            char *e;
            double d = strtod(v.c_str(), &e);
            return e != v.c_str() ? int(d) : 0;
        }
        return 0;
    }
    std::map<std::string, GpuX> gpu_extra() {
        std::map<std::string, GpuX> out;
        for (auto &c : ls("/sys/class/drm")) {
            if (!sk::starts(c, "card") || !all_digits(std::string_view(c).substr(4))) continue;
            std::string card = "/sys/class/drm/" + c, dev = realpath_s(card + "/device"), addr = sk::basename(dev);
            if (out.count(addr)) continue;
            GpuX g;
            long long v, vu, vt;
            if (nval(dev + "/gpu_busy_percent", v) && v >= 0 && v <= 100) g.v["busy"] = double(v);
            if (nval(dev + "/mem_info_vram_total", vt) && vt) { g.vram = {nval(dev + "/mem_info_vram_used", vu) ? double(vu) : 0, double(vt)}; }
            if (int s = dpm_current(dev + "/pp_dpm_sclk")) g.v["sclk"] = s;
            if (int m = dpm_current(dev + "/pp_dpm_mclk")) g.v["mclk"] = m;
            for (auto &f : {card + "/gt_cur_freq_mhz", card + "/gt/gt0/rps_cur_freq_mhz", dev + "/tile0/gt0/freq0/cur_freq"})
                if (nval(f, v) && v) { g.v["sclk"] = double(v); break; }
            if (!g.v.empty() || g.vram.second > 0) out[addr] = g;
        }
        return out;
    }
    std::vector<Battery> batteries() {
        std::vector<Battery> out;
        for (auto &b : ls("/sys/class/power_supply")) {
            std::string d = "/sys/class/power_supply/" + b;
            if (!sk::starts(b, "BAT") && r(d + "/type", 32) != "Battery") continue;
            if (r(d + "/scope", 32) == "Device" || r(d + "/present", 8) == "0") continue;
            Battery x;
            x.name = b;
            x.status = r(d + "/status", 32);
            if (x.status.empty()) x.status = "Unknown";
            long long cap, pw, cur, volt, tmp;
            bool hcap = nval(d + "/capacity", cap), hpw = nval(d + "/power_now", pw), hcur = nval(d + "/current_now", cur), hvolt = nval(d + "/voltage_now", volt) && volt;
            if (hpw) x.watts = std::fabs(double(pw)) / 1e6;
            else if (hcur && hvolt) x.watts = std::fabs(double(cur)) * double(volt) / 1e12;
            double now = -1, rate = -1;
            bool energy = nval(d + "/energy_full", tmp);
            if (energy) {
                long long n, f, ds;
                if (nval(d + "/energy_now", n)) now = double(n);
                if (nval(d + "/energy_full", f)) x.full = double(f);
                if (nval(d + "/energy_full_design", ds)) x.design = double(ds);
                rate = hpw ? std::fabs(double(pw)) : (hcur && hvolt ? std::fabs(double(cur)) * double(volt) / 1e6 : -1);
            } else if (nval(d + "/charge_full", tmp)) {
                long long n, f, ds;
                if (nval(d + "/charge_now", n)) now = double(n);
                if (nval(d + "/charge_full", f)) x.full = double(f);
                if (nval(d + "/charge_full_design", ds)) x.design = double(ds);
                rate = hcur ? std::fabs(double(cur)) : -1;
            }
            x.capacity = hcap ? double(cap) : (now >= 0 && x.full > 0 ? std::round(now * 100 / x.full) : -1);
            if (x.full > 0 && x.design > 0) x.health = std::round(x.full * 100 / x.design);
            if (rate > 0 && now >= 0) {
                if (x.status == "Discharging") x.left = int(now / rate * 60);
                else if (x.status == "Charging" && x.full > 0) x.left = int(std::max(0.0, x.full - now) / rate * 60);
            }
            if (x.left > 72 * 60) x.left = -1;
            x.unit = energy ? "Wh" : "Ah";
            std::string man = r(d + "/manufacturer", 64), mod = r(d + "/model_name", 64);
            x.model = sk::strip(man + " " + mod);
            x.tech = r(d + "/technology", 32);
            out.push_back(x);
        }
        return out;
    }
    SensRead read() {
        SensRead s;
        s.freqs = cpu_freqs();
        s.gpus = gpu_extra();
        scan();
        std::map<std::string, int> count;
        for (auto &c : chips) count[c.name]++;
        static const std::set<std::string> CPU_CHIPS{"coretemp", "k10temp", "zenpower", "cpu_thermal", "soc_thermal"};
        for (auto &c : chips) {
            auto ss = chip_sensors(c);
            if (ss.empty()) continue;
            std::string title = c.name;
            if (count[c.name] > 1 && !c.dev.empty()) title = c.name + " (" + sk::basename(c.dev) + ")";
            std::vector<const Sensor *> temps;
            std::map<std::string, double> by_label;
            for (auto &x : ss) if (x.kind == "temp") { temps.push_back(&x); by_label.emplace(sk::lower(x.label), x.value); }
            if (CPU_CHIPS.count(c.name) && !temps.empty()) {
                double t = NaN;
                if (c.name == "coretemp") {
                    for (auto &[k, v] : by_label) if (sk::starts(k, "package id")) { t = v; break; }
                    if (std::isnan(t)) { t = temps[0]->value; for (auto *x : temps) t = std::max(t, x->value); }
                } else if (c.name == "k10temp" || c.name == "zenpower") {
                    t = by_label.count("tdie") ? by_label["tdie"] : by_label.count("tctl") ? by_label["tctl"] : temps[0]->value;
                } else t = temps[0]->value;
                if (std::isnan(s.ctemp) || t > s.ctemp) s.ctemp = t;
            } else if ((c.name == "amdgpu" || c.name == "radeon" || c.name == "nouveau" || c.name == "i915" || c.name == "xe") && !c.dev.empty()) {
                GpuX &g = s.gpus[sk::basename(c.dev)];
                if (by_label.count("edge") || !temps.empty()) g.v["temp"] = by_label.count("edge") ? by_label["edge"] : temps[0]->value;
                if (by_label.count("junction")) g.v["hotspot"] = by_label["junction"];
                if (by_label.count("mem")) g.v["memtemp"] = by_label["mem"];
                for (auto &x : ss) if (x.kind == "fan") { g.v["fan"] = x.value; if (x.pwm >= 0) g.v["fanpct"] = x.pwm; break; }
                for (auto &x : ss) if (x.kind == "power") { g.v["power"] = x.value; break; }
            } else if ((c.name == "nvme" || c.name == "drivetemp") && !temps.empty()) {
                std::string b = disk_of(c.name, c.dev);
                if (!b.empty()) {
                    s.disks[b] = by_label.count("composite") ? by_label["composite"] : temps[0]->value;
                    title = c.name + " (" + b + ")";
                }
            }
            for (auto &x : ss) {
                auto it = mm.find(x.id);
                if (it == mm.end()) it = mm.emplace(x.id, std::make_pair(x.value, x.value)).first;
                else { it->second.first = std::min(it->second.first, x.value); it->second.second = std::max(it->second.second, x.value); }
                x.mn = it->second.first; x.mx = it->second.second; x.has_mm = true;
            }
            s.chips.push_back({c.name, title, std::move(ss)});
        }
        s.cpower = cpu_power();
        s.batteries = batteries();
        return s;
    }
    std::pair<double, double> track(const std::string &id, double v) {
        auto it = mm.find(id);
        if (it == mm.end()) return mm[id] = {v, v};
        it->second = {std::min(it->second.first, v), std::max(it->second.second, v)};
        return it->second;
    }
};

// ---------------------------------------------------------------- nvidia-smi
class NvSmi {
public:
    ~NvSmi() { stop(); }
    void start() {
        std::lock_guard<std::mutex> pg(pmu_);
        if (failed_) return;
        if (pid_ > 0) {
            int st;
            if (waitpid(pid_, &st, WNOHANG) == 0) return;      // still running
            pid_ = -1;
        }
        int fds[2];
        if (pipe2(fds, O_CLOEXEC) != 0) { failed_ = true; return; }
        pid_t p = fork();
        if (p < 0) { close(fds[0]); close(fds[1]); failed_ = true; return; }
        if (p == 0) {
            // 꼭 있어야 해요: 신호 설정을 되돌리지 않으면 작업 관리자를 닫아도 nvidia-smi 가 계속 남아요.
            // The app blocks SIGTERM/SIGINT (it waits for them itself) and ignores SIGPIPE, and a child keeps both
            // over exec: stop()'s SIGTERM stayed pending for ever and the closed pipe did not end it either, so
            // every visit to the performance page left one nvidia-smi polling the GPU every 2 s (8 of them, 30 MB
            // each, on the 7800X3D + RTX 4060 test PC after a morning). Default signals again, and SIGTERM when
            // the app dies without running stop() (killed, crashed).
            sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, nullptr);
            signal(SIGPIPE, SIG_DFL);
            prctl(PR_SET_PDEATHSIG, SIGTERM);
            dup2(fds[1], 1);
            int dn = open("/dev/null", O_WRONLY);
            if (dn >= 0) dup2(dn, 2);
            execlp("nvidia-smi", "nvidia-smi", "--query-gpu=pci.bus_id,utilization.gpu,memory.used,memory.total,temperature.gpu,driver_version,"
                   "power.draw,fan.speed,clocks.gr,clocks.mem", "--format=csv,noheader,nounits", "-lms", "2000", (char *)nullptr);
            _exit(127);
        }
        close(fds[1]);
        pid_ = p;
        int fd = fds[0];
        std::thread([this, fd, p] {
            std::string buf;
            char tmp[4096];
            bool any = false;
            for (;;) {
                ssize_t k = read(fd, tmp, sizeof tmp);
                if (k <= 0) break;
                any = true;
                buf.append(tmp, size_t(k));
                size_t nl;
                while ((nl = buf.find('\n')) != std::string::npos) { line(buf.substr(0, nl)); buf.erase(0, nl + 1); }
            }
            close(fd);
            int st;
            if (waitpid(p, &st, 0) == p && !any && WIFEXITED(st) && WEXITSTATUS(st) == 127) failed_ = true;   // no nvidia-smi: not tried again
        }).detach();
    }
    void stop() {
        std::lock_guard<std::mutex> pg(pmu_);
        if (pid_ > 0) { kill(pid_, SIGTERM); pid_ = -1; }
    }
    bool get(const std::string &addr, GpuX &out) {
        std::lock_guard<std::mutex> g(mu_);
        auto it = data_.find(sk::lower(addr));
        if (it == data_.end()) return false;
        out = it->second;
        return true;
    }
    std::string version(const std::string &addr) { std::lock_guard<std::mutex> g(mu_); auto it = ver_.find(sk::lower(addr)); return it == ver_.end() ? "" : it->second; }
private:
    pid_t pid_ = -1;
    std::atomic<bool> failed_{false};
    std::mutex mu_, pmu_;
    std::map<std::string, GpuX> data_;
    std::map<std::string, std::string> ver_;
    void line(const std::string &l) {
        auto f0 = sk::split(l, ',');
        std::vector<std::string> f;
        for (auto &x : f0) f.push_back(sk::strip(x));
        if (f.size() < 6) return;
        std::string bus = sk::lower(f[0]);
        if (std::count(bus.begin(), bus.end(), ':') == 2 && bus.find(':') == 8) bus = bus.substr(4);   // 00000000:01:00.0 -> 0000:01:00.0
        GpuX d;
        char *e1, *e2, *e3, *e4;
        long busy = strtol(f[1].c_str(), &e1, 10), mu = strtol(f[2].c_str(), &e2, 10), mt = strtol(f[3].c_str(), &e3, 10);
        double temp = strtod(f[4].c_str(), &e4);
        if (*e1 || *e2 || *e3 || *e4 || f[1].empty()) return;
        d.v["busy"] = double(busy);
        d.vram = {double(mu) * 1048576, double(mt) * 1048576};
        if (temp > 0 && temp <= 150) d.v["temp"] = temp;
        const char *keys[] = {"power", "fanpct", "sclk", "mclk"};
        for (int i = 0; i < 4; i++) {
            if (size_t(6 + i) >= f.size()) break;
            char *e;
            double v = strtod(f[6 + i].c_str(), &e);
            if (e != f[6 + i].c_str() && *e == '\0') d.v[keys[i]] = i == 0 ? v : std::trunc(v);
        }
        std::lock_guard<std::mutex> g(mu_);
        data_[bus] = d;
        ver_[bus] = f[5];
    }
};
} // namespace

// ================================================================ Perf
struct Perf::Impl {
    std::map<std::string, std::vector<float>> hist;
    double prevd_t = -1, prevn_t = -1;
    std::map<std::string, Sampler::Disk> prevd;
    std::map<std::string, std::pair<uint64_t, uint64_t>> prevn;
    struct Mount { std::vector<std::string> mnts; double fmt = 0; bool root = false, swap = false; std::set<std::string> devs; };
    std::map<std::string, Mount> mnts;
    double mnt_t = -1e9, addr_t = -1e9;
    std::map<std::string, std::array<std::string, 3>> addrs;     // iface -> IPv4, IPv6, SSID
    std::unique_ptr<Sensors> sens;
    bool fahr = false;
    NvSmi nvsmi;
    // static caches
    bool cpu_done = false, mem_done = false;
    std::string cpu_model;
    std::vector<std::pair<std::string, std::string>> cpu_info, mem_info;
    std::string mem_model;
    struct DiskS { std::string kind, model; double cap = 0; };
    std::map<std::string, DiskS> disk_s;
    struct NicS { std::string model, driver, mac; };
    std::map<std::string, NicS> nic_s;
    struct Gpu { std::string card, dev, addr, name, driver, version, loc; };
    bool gpus_done = false;
    std::vector<Gpu> gpus;
    std::vector<std::string> freq_paths;
    bool freq_done = false;

    std::vector<float> push(const std::string &k, double v) {
        auto &h = hist[k];
        if (h.empty()) h.assign(60, NaN);
        h.push_back(float(v));
        if (h.size() > 60) h.erase(h.begin(), h.end() - 60);
        return h;
    }
    std::string temp(double c) const { return fmt_temp(c, fahr); }
    void thist(PerfItem &it, const std::string &key, double c) {
        if (std::isnan(c)) return;
        it.thist = push(key, c);
        it.temp = temp(c);
        it.tlevel = level(c);
    }

    double cpu_freq() {
        if (!freq_done) {
            freq_done = true;
            for (auto &d : ls("/sys/devices/system/cpu/cpufreq")) if (sk::starts(d, "policy")) freq_paths.push_back("/sys/devices/system/cpu/cpufreq/" + d + "/scaling_cur_freq");
        }
        double sum = 0;
        int n = 0;
        for (auto &p : freq_paths) { long long v; if (nval(p, v)) { sum += v / 1000.0; n++; } }
        if (!n) {                                   // no cpufreq driver (virtual machines): /proc/cpuinfo
            for (auto &l : sk::lines(sk::read_file("/proc/cpuinfo")))
                if (sk::starts(l, "cpu MHz")) { sum += strtod(l.substr(l.find(':') + 1).c_str(), nullptr); n++; }
        }
        return n ? sum / n : 0;
    }
    void cpu_static() {
        if (cpu_done) return;
        cpu_done = true;
        std::string flags;
        for (auto &l : sk::lines(sk::read_file("/proc/cpuinfo"))) {
            if (cpu_model.empty() && sk::starts(l, "model name")) cpu_model = sk::strip(l.substr(l.find(':') + 1));
            else if (sk::starts(l, "flags")) { flags = " " + sk::strip(l.substr(l.find(':') + 1)) + " "; break; }
        }
        const std::string base = "/sys/devices/system/cpu";
        std::set<std::string> pkgs, cores;
        std::map<std::string, std::map<std::string, double>> caches;
        int ncpu = 0;
        for (auto &c : ls(base)) {
            if (!sk::starts(c, "cpu") || !all_digits(std::string_view(c).substr(3))) continue;
            ncpu++;
            std::string t = base + "/" + c + "/topology/", pk = r(t + "physical_package_id");
            pkgs.insert(pk);
            std::string sib = r(t + "core_cpus_list");
            if (sib.empty()) sib = r(t + "thread_siblings_list");
            if (sib.empty()) sib = c;
            cores.insert(pk + ":" + sib);
            std::string cd = base + "/" + c + "/cache";
            for (auto &i : ls(cd)) {
                if (!sk::starts(i, "index")) continue;
                std::string p = cd + "/" + i + "/", lvl = r(p + "level"), typ = r(p + "type"), shared = r(p + "shared_cpu_list"), sz = r(p + "size");
                if (lvl.empty() || sz.empty()) continue;
                double mult = sk::ends(sz, "M") ? 1048576 : sk::ends(sz, "K") ? 1024 : 1;
                std::string n = sz;
                while (!n.empty() && (n.back() == 'K' || n.back() == 'M' || n.back() == 'G')) n.pop_back();
                long long v;
                if (numof(n, v)) caches[lvl][shared + typ] = double(v) * mult;
            }
        }
        sk::Json dj = dmi();
        const sk::Json &dc = dj["cpu"];
        long long basemhz = dc["baseMHz"].i(0);
        if (!basemhz) { basemhz = ival(base + "/cpu0/cpufreq/base_frequency") / 1000; if (!basemhz) basemhz = ival(base + "/cpu0/acpi_cppc/nominal_freq"); }
        std::string drv = r(base + "/cpu0/cpufreq/scaling_driver");
        long long maxmhz = sk::starts(drv, "amd") ? 0 : ival(base + "/cpu0/cpufreq/cpuinfo_max_freq") / 1000;
        auto parts = sk::split(tr("사용,사용 안 함"), ',');
        std::string virt = parts.size() >= 2 ? parts[flags.find(" vmx ") != std::string::npos || flags.find(" svm ") != std::string::npos ? 0 : 1] : "";
        if (flags.find(" hypervisor ") != std::string::npos) virt = tr("가상 머신");
        int nc = int(sysconf(_SC_NPROCESSORS_ONLN));
        if (basemhz) cpu_info.push_back({tr("기본 속도"), fmt("%.2f GHz", basemhz / 1000.0)});
        if (maxmhz && maxmhz != basemhz) cpu_info.push_back({tr("최대 속도"), fmt("%.2f GHz", maxmhz / 1000.0)});
        long long sockets = dc["sockets"].i(0);
        cpu_info.push_back({tr("소켓"), std::to_string(sockets ? sockets : pkgs.empty() ? 1 : (long long)pkgs.size())});
        cpu_info.push_back({tr("코어"), std::to_string(cores.empty() ? nc : int(cores.size()))});
        cpu_info.push_back({tr("논리 프로세서"), std::to_string(ncpu ? ncpu : nc)});
        cpu_info.push_back({tr("가상화"), virt});
        for (const char *lvl : {"1", "2", "3", "4"}) {
            auto it = caches.find(lvl);
            if (it == caches.end()) continue;
            double sum = 0;
            for (auto &[k, v] : it->second) sum += v;
            cpu_info.push_back({sk::replace_all(tr("L%s 캐시"), "%s", lvl), size_text(sum)});
        }
        if (!dc["socket"].s().empty()) cpu_info.push_back({tr("소켓 이름"), dc["socket"].s()});
    }
    void mem_static(double memtotal) {
        if (mem_done) return;
        mem_done = true;
        sk::Json dj = dmi();
        sk::Json d = dj["mem"];
        long long speed = d["speed"].i(0), slots = d["slots"].i(0), used = d["slotsUsed"].i(0);
        std::string type = d["type"].s(), form = d["form"].s();
        if (!speed) {                                    // dmidecode text (written by root; may be missing)
            std::string txt = sk::read_file("/var/cache/delayos/dmi-memory");
            if (!txt.empty()) {
                long long sl = 0, us = 0, sp = 0;
                std::string mt;
                size_t pos = 0;
                std::vector<std::string> blocks;
                while ((pos = txt.find("Memory Device", pos)) != std::string::npos) {
                    size_t nx = txt.find("Memory Device", pos + 13);
                    blocks.push_back(txt.substr(pos + 13, nx == std::string::npos ? std::string::npos : nx - pos - 13));
                    pos += 13;
                }
                for (auto &b : blocks) {
                    sl++;
                    std::map<std::string, std::string> kv;
                    for (auto &l : sk::lines(b)) { auto k = l.find(':'); if (k != std::string::npos) kv[sk::strip(l.substr(0, k))] = sk::strip(l.substr(k + 1)); }
                    std::string size = kv["Size"];
                    if (size.empty() || sk::starts(size, "No Module") || sk::starts(size, "Not Installed") || sk::starts(size, "0")) continue;
                    us++;
                    for (const char *k : {"Configured Memory Speed", "Configured Clock Speed", "Speed"}) {
                        auto w = sk::split_ws(kv[k]);
                        long long v;
                        if (!w.empty() && numof(w[0], v)) { sp = std::max(sp, v); break; }
                    }
                    if (kv["Type"] != "" && kv["Type"] != "Unknown" && kv["Type"] != "Other") mt = kv["Type"];
                }
                if (sl) {
                    if (!speed) speed = sp;
                    if (!slots) slots = sl;
                    if (!used) used = us;
                    if (type.empty()) type = mt;
                }
            }
        }
        double installed = double(d["installedMB"].i(0)) * 1048576;
        if (installed <= 0) {                            // memory blocks the kernel knows
            std::string bs = r("/sys/devices/system/memory/block_size_bytes");
            char *e;
            double b = double(strtoull(bs.c_str(), &e, 16));
            int n = 0;
            for (auto &m : ls("/sys/devices/system/memory")) if (sk::starts(m, "memory") && r("/sys/devices/system/memory/" + m + "/online") == "1") n++;
            installed = b * n;
        }
        if (speed) mem_info.push_back({tr("속도"), fmt("%lld MT/s", speed)});
        if (used) mem_info.push_back({tr("사용된 슬롯"), fmt("%lld/%lld", used, slots ? slots : used)});
        if (!form.empty()) mem_info.push_back({tr("폼 팩터"), tr(form)});
        if (!type.empty()) mem_info.push_back({tr("종류"), type});
        if (installed > memtotal) mem_info.push_back({tr("하드웨어 예약"), size_text(installed - memtotal)});
        if (installed > 0) mem_model = sk::strip(fmt("%.0f GB ", installed / GB) + type);
    }
    std::pair<double, double> zram() {
        double o = 0, c = 0;
        for (auto &z : ls("/sys/block")) {
            if (!sk::starts(z, "zram")) continue;
            auto f = sk::split_ws(r("/sys/block/" + z + "/mm_stat", 256));
            if (f.size() >= 2) { o += atof(f[0].c_str()); c += atof(f[1].c_str()); }
        }
        return {o, c};
    }
    std::set<std::string> parent_disks(const std::string &dev) {
        std::string name = sk::basename(realpath_s(dev).empty() ? dev : realpath_s(dev));
        std::set<std::string> out;
        std::vector<std::string> todo{name};
        for (int i = 0; i < 8 && !todo.empty(); i++) {
            std::string n = todo.back();
            todo.pop_back();
            auto sl = ls("/sys/class/block/" + n + "/slaves");
            if (!sl.empty()) { todo.insert(todo.end(), sl.begin(), sl.end()); continue; }
            std::string p = realpath_s("/sys/class/block/" + n), parent = sk::basename(sk::dirname(p));
            out.insert(sk::exists("/sys/block/" + parent + "/" + n) ? parent : n);
        }
        return out;
    }
    void disk_mounts() {
        mnts.clear();
        for (auto &line : sk::lines(sk::read_file("/proc/self/mounts"))) {
            auto f = sk::split_ws(line);
            if (f.size() < 3 || !sk::starts(f[0], "/dev/")) continue;
            std::string dev = f[0], mnt = sk::replace_all(f[1], "\\040", " ");
            for (auto &d : parent_disks(dev)) {
                Mount &m = mnts[d];
                if (m.devs.count(dev)) continue;           // btrfs subvolumes: the same device again
                m.devs.insert(dev);
                m.mnts.push_back(mnt);
                struct statvfs st;
                if (statvfs(mnt.c_str(), &st) == 0) m.fmt += double(st.f_blocks) * double(st.f_frsize);
                if (mnt == "/") m.root = true;
            }
        }
        auto ls_ = sk::lines(sk::read_file("/proc/swaps"));
        for (size_t i = 1; i < ls_.size(); i++) {
            auto f = sk::split_ws(ls_[i]);
            if (f.empty() || !sk::starts(f[0], "/dev/") || sk::starts(sk::basename(f[0]), "zram")) continue;
            for (auto &d : parent_disks(f[0])) mnts[d].swap = true;
        }
    }
    const DiskS &disk_static(const std::string &name) {
        auto it = disk_s.find(name);
        if (it != disk_s.end()) return it->second;
        std::string b = "/sys/block/" + name, path = realpath_s(b);
        DiskS d;
        bool rot = r(b + "/queue/rotational") == "1";
        d.kind = sk::starts(name, "nvme") ? "SSD(NVMe)" : rot ? "HDD" : path.find("/usb") != std::string::npos ? tr("이동식(USB)")
               : sk::starts(name, "mmcblk") ? "SD/eMMC" : "SSD";
        d.model = r(b + "/device/model");
        if (d.model.empty()) d.model = r(b + "/device/name");
        if (d.model.empty()) d.model = name;
        d.cap = double(ival(b + "/size")) * 512;
        return disk_s[name] = d;
    }
    const NicS &nic_static(const std::string &name) {
        auto it = nic_s.find(name);
        if (it != nic_s.end()) return it->second;
        std::string idx = r("/sys/class/net/" + name + "/ifindex");
        auto u = idx.empty() ? std::map<std::string, std::string>() : udev("n" + idx);
        std::string model = u["ID_MODEL_FROM_DATABASE"], vendor = u["ID_VENDOR_FROM_DATABASE"];
        if (model.empty()) {
            std::string dev = realpath_s("/sys/class/net/" + name + "/device");
            if (dev.find("/pci") != std::string::npos) model = pci_name(sk::basename(dev));
        } else if (!vendor.empty() && !sk::starts(sk::lower(model), sk::lower(sk::split_ws(vendor)[0]))) {
            std::string v = vendor.substr(0, vendor.find(','));
            v = sk::replace_all(sk::replace_all(v, " Corporation", ""), " Semiconductor Co., Ltd.", "");
            model = v + " " + model;
        }
        NicS n;
        n.model = model.empty() ? name : model;
        std::string drvp = "/sys/class/net/" + name + "/device/driver";
        n.driver = sk::exists(drvp) ? sk::basename(realpath_s(drvp)) : "";
        n.mac = r("/sys/class/net/" + name + "/address");
        return nic_s[name] = n;
    }
    std::array<std::string, 3> nic_addrs(const std::string &name, bool wifi) {
        std::array<std::string, 3> out;
        int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (s >= 0) {
            ifreq ifr{};
            strncpy(ifr.ifr_name, name.c_str(), IFNAMSIZ - 1);
            if (ioctl(s, SIOCGIFADDR, &ifr) == 0) {
                char b[INET_ADDRSTRLEN];
                auto *sin = reinterpret_cast<sockaddr_in *>(&ifr.ifr_addr);
                if (inet_ntop(AF_INET, &sin->sin_addr, b, sizeof b)) out[0] = b;
            }
            close(s);
        }
        int best_rank = 99;
        for (auto &line : sk::lines(sk::read_file("/proc/net/if_inet6"))) {
            auto f = sk::split_ws(line);
            if (f.size() < 6 || f[5] != name || f[0].size() != 32) continue;
            unsigned char a[16];
            for (int i = 0; i < 16; i++) a[i] = (unsigned char)strtol(f[0].substr(size_t(i) * 2, 2).c_str(), nullptr, 16);
            char b[INET6_ADDRSTRLEN];
            if (!inet_ntop(AF_INET6, a, b, sizeof b)) continue;
            int scope = int(strtol(f[3].c_str(), nullptr, 16)), flags = int(strtol(f[4].c_str(), nullptr, 16));
            int rank = (scope != 0 ? 2 : 0) + ((flags & 1) ? 1 : 0);     // global first, then not temporary
            if (rank < best_rank) { best_rank = rank; out[1] = b; }
        }
        if (wifi)
            for (auto &l : sk::lines(sk::sh({"iw", "dev", name, "link"}, 2).out)) {
                std::string t = sk::strip(l);
                if (sk::starts(t, "SSID:")) { out[2] = sk::strip(t.substr(5)); break; }
            }
        return out;
    }
    void list_gpus() {
        if (gpus_done) return;
        gpus_done = true;
        std::vector<std::string> cards;
        for (auto &c : ls("/sys/class/drm")) if (sk::starts(c, "card") && all_digits(std::string_view(c).substr(4))) cards.push_back(c);
        std::sort(cards.begin(), cards.end(), [](const std::string &a, const std::string &b) { return atoi(a.c_str() + 4) < atoi(b.c_str() + 4); });
        std::set<std::string> seen;
        utsname un{};
        uname(&un);
        std::string rel = std::string(un.release).substr(0, std::string(un.release).find('-'));
        for (auto &c : cards) {
            std::string dev = realpath_s("/sys/class/drm/" + c + "/device"), addr = sk::basename(dev);
            if (!seen.insert(addr).second) continue;
            std::string drv = sk::exists(dev + "/driver") ? sk::basename(realpath_s(dev + "/driver")) : "";
            if (drv == "simpledrm" || drv == "efifb" || drv == "vkms" || drv == "nouveau" || drv.empty()) continue;
            bool pci = std::count(addr.begin(), addr.end(), ':') == 2;
            std::string name = pci ? pci_name(addr) : "";
            if (name.empty())
                name = drv == "virtio_gpu" ? "Virtio GPU" : drv == "vmwgfx" ? "VMware SVGA" : drv == "qxl" ? "QXL" : drv == "bochs-drm" ? "Bochs" : drv;
            std::string ver;
            if (drv == "nvidia") ver = r("/sys/module/nvidia/version");
            else if (drv == "amdgpu" || drv == "i915" || drv == "xe" || drv == "radeon") {
                ver = tr("%s (커널 %s)");
                auto k = ver.find("%s");
                if (k != std::string::npos) ver.replace(k, 2, drv);
                k = ver.find("%s");
                if (k != std::string::npos) ver.replace(k, 2, rel);
            }
            gpus.push_back({c, dev, addr, name, drv, ver, pci ? pci_loc(addr) : ""});
        }
    }
    static double hwmon_temp(const std::string &dev) {
        for (auto &h : ls(dev + "/hwmon")) { long long t = ival(dev + "/hwmon/" + h + "/temp1_input", -1); if (t > 0) return t / 1000.0; }
        return NaN;
    }
};

Perf::Perf() : d(new Impl) {}
Perf::~Perf() = default;
void Perf::stop_nvsmi() { d->nvsmi.stop(); }

std::vector<PerfItem> Perf::build(const Sampler &s, const std::vector<Proc> &procs, const Totals &t, bool full) {
    Impl &I = *d;
    if (!full && built) {                        // keep the histories warm cheaply (totals only)
        I.push("cpu", t.cpu);
        I.push("mem", t.mem);
        I.nvsmi.stop();
        return {};
    }
    built = true;
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec / 1e9;
    std::vector<PerfItem> out;
    auto mget = [&](const char *k) -> double { auto it = s.mem.find(k); return it == s.mem.end() ? 0.0 : double(it->second); };
    double total = mget("MemTotal"), avail = s.mem.count("MemAvailable") ? mget("MemAvailable") : mget("MemFree");
    double freq = I.cpu_freq();
    long long nthreads = 0;
    for (auto &p : procs) nthreads += p.threads;
    // time since boot from the boot clock (suspend included; never negative on a dual-boot PC)
    timespec bt;
    clock_gettime(CLOCK_BOOTTIME, &bt);
    long long up = bt.tv_sec;
    I.cpu_static();
    if (!I.sens) { I.sens = std::make_unique<Sensors>(); I.fahr = use_fahrenheit(); }
    SensRead sn = I.sens->read();
    double ctemp = sn.ctemp, cpow = sn.cpower;
    int cpu = int(t.cpu);
    // ---- CPU
    PerfItem c;
    c.key = "cpu"; c.title = "CPU"; c.icon = "cpu"; c.value = fmt("%d%%", cpu);
    c.kv = {{tr("이용률"), fmt("%d%%", cpu)}, {tr("속도"), freq ? fmt("%.2f GHz", freq / 1000.0) : "—"},
            {tr("프로세스"), std::to_string(procs.size())}, {tr("스레드"), std::to_string(nthreads)},
            {tr("핸들"), [] { auto f = sk::split_ws(r("/proc/sys/fs/file-nr", 128)); return f.empty() ? std::string("0") : f[0]; }()},
            {tr("작동 시간"), fmt("%lld:%02lld:%02lld:%02lld", up / 86400, up % 86400 / 3600, up % 3600 / 60, up % 60)}};
    if (!std::isnan(ctemp)) c.kv.push_back({tr("온도"), I.temp(ctemp)});
    else c.kv.push_back({tr("온도"), tr("이 하드웨어에서는 사용할 수 없습니다"), "note"});
    if (!std::isnan(cpow)) c.kv.push_back({tr("전력"), fmt("%.1f W", cpow)});
    for (auto &ch : sn.chips) {
        bool hit = false;
        for (auto &x : ch.sensors) {
            std::string lb = sk::lower(x.label);
            if (x.kind == "fan" && (lb.find("cpu") != std::string::npos || lb.find("processor") != std::string::npos)) { c.kv.push_back({tr("팬"), fmt("%d RPM", int(x.value))}); hit = true; break; }
        }
        if (hit) break;
    }
    c.sub = (freq ? fmt("%d%%  %.2f GHz", cpu, freq / 1000.0) : fmt("%d%%", cpu)) + (std::isnan(ctemp) ? "" : "  (" + I.temp(ctemp) + ")");
    c.hist = I.push("cpu", t.cpu);
    c.model = I.cpu_model;
    c.info = I.cpu_info;
    I.thist(c, "cputemp", ctemp);
    out.push_back(std::move(c));
    // ---- memory
    double used = total - avail;
    int pct = int(t.mem);
    I.mem_static(total);
    auto [zo, zc] = I.zram();
    PerfItem m;
    m.key = "mem"; m.title = tr("메모리"); m.icon = "memory"; m.value = fmt("%d%%", pct);
    m.kv = {{tr("사용 중(압축)"), fmt("%.1f GB (", used / GB) + (zc ? size_text(zc) : std::string("0 MB")) + ")"},
            {tr("사용 가능"), fmt("%.1f GB", avail / GB)},
            {tr("커밋됨"), fmt("%.1f/%.1f GB", mget("Committed_AS") / GB, mget("CommitLimit") / GB)},
            {tr("캐시됨"), fmt("%.1f GB", (mget("Cached") + mget("SReclaimable")) / GB)},
            {tr("페이징 풀"), size_text(mget("SReclaimable"))},
            {tr("비페이징 풀"), size_text(mget("SUnreclaim") + mget("KernelStack") + mget("PageTables"))},
            {tr("스왑"), fmt("%.1f/%.1f GB", (mget("SwapTotal") - mget("SwapFree")) / GB, mget("SwapTotal") / GB)}};
    if (zo) m.kv.push_back({tr("압축 전 크기"), size_text(zo)});
    m.sub = fmt("%.1f/%.1f GB (%d%%)", used / GB, total / GB, pct);
    m.hist = I.push("mem", pct);
    m.model = I.mem_model.empty() ? fmt("%.1f GB", total / GB) : I.mem_model;
    m.info = I.mem_info;
    out.push_back(std::move(m));
    // ---- disks
    double dt = I.prevd_t >= 0 ? std::max(0.2, now - I.prevd_t) : 1.0;
    if (now - I.mnt_t > 5.0) { I.disk_mounts(); I.mnt_t = now; }
    int di = 0;
    for (auto &[name, dd] : s.disks) {
        if (!is_disk(name)) continue;
        double busy = 0, rdv = 0, wrv = 0, lat = -1;
        if (auto pd = I.prevd.find(name); pd != I.prevd.end()) {
            busy = std::clamp((double(dd.busy) - double(pd->second.busy)) / (dt * 10.0), 0.0, 100.0);
            rdv = std::max(0.0, (double(dd.rd) - double(pd->second.rd)) / dt);
            wrv = std::max(0.0, (double(dd.wr) - double(pd->second.wr)) / dt);
            double nio = double(dd.nio) - double(pd->second.nio);
            if (nio > 0) lat = std::max(0.0, (double(dd.ms) - double(pd->second.ms)) / nio);
        }
        const auto &ds = I.disk_static(name);
        Impl::Mount mt;
        if (auto it = I.mnts.find(name); it != I.mnts.end()) mt = it->second;
        std::vector<std::string> mounts;
        for (auto &x : mt.mnts) if (!sk::starts(x, "/boot") && !sk::starts(x, "/efi")) mounts.push_back(x);
        if (mounts.empty()) mounts = mt.mnts;
        std::string where = mounts.empty() ? name : sk::join(std::vector<std::string>(mounts.begin(), mounts.begin() + std::min<size_t>(2, mounts.size())), ", ");
        std::string title = tr("디스크 %d (%s)");
        if (auto k = title.find("%d"); k != std::string::npos) title.replace(k, 2, std::to_string(di));
        if (auto k = title.find("%s"); k != std::string::npos) title.replace(k, 2, where);
        double dtemp = sn.disks.count(name) ? sn.disks[name] : NaN;
        PerfItem it;
        it.key = "disk:" + name; it.title = title; it.icon = "drive"; it.value = fmt("%d%%", int(busy));
        it.kv = {{tr("활성 시간"), fmt("%d%%", int(busy))}, {tr("평균 응답 시간"), lat >= 0 ? fmt("%.1fms", lat) : "0ms"},
                 {tr("읽기 속도"), fmt_rate(rdv)}, {tr("쓰기 속도"), fmt_rate(wrv)}};
        if (!std::isnan(dtemp)) it.kv.push_back({tr("온도"), I.temp(dtemp)});
        it.sub = ds.kind + "\n" + fmt("%d%%", int(busy)) + (std::isnan(dtemp) ? "" : "  (" + I.temp(dtemp) + ")");
        it.hist = I.push("disk:" + name, busy);
        it.model = ds.model;
        I.thist(it, "dtemp:" + name, dtemp);
        it.info = {{tr("용량"), size_text(ds.cap)}, {tr("포맷"), mt.fmt > 0 ? size_text(mt.fmt) : "—"},
                   {tr("시스템 디스크"), mt.root ? tr("예") : tr("아니요")}, {tr("페이지 파일(스왑)"), mt.swap ? tr("예") : tr("아니요")},
                   {tr("종류"), ds.kind}, {tr("장치"), "/dev/" + name}};
        out.push_back(std::move(it));
        di++;
    }
    I.prevd_t = now;
    I.prevd = s.disks;
    // ---- network
    dt = I.prevn_t >= 0 ? std::max(0.2, now - I.prevn_t) : 1.0;
    bool refresh_addr = now - I.addr_t > 5.0;
    if (refresh_addr) I.addr_t = now;
    for (auto &[name, n] : s.nets) {
        auto st = s.nic.find(name);
        if (name == "lo" || st == s.nic.end() || !st->second.first) continue;
        bool skip = false;
        for (const char *p : {"veth", "docker", "br-", "virbr", "tun", "tap", "wg"}) if (sk::starts(name, p)) skip = true;
        if (skip) continue;
        double tx = 0, rx = 0;
        if (auto pn = I.prevn.find(name); pn != I.prevn.end()) {
            tx = std::max(0.0, (double(n.first) - double(pn->second.first)) * 8 / dt);
            rx = std::max(0.0, (double(n.second) - double(pn->second.second)) * 8 / dt);
        }
        bool wifi = sk::starts(name, "wl") || sk::is_dir("/sys/class/net/" + name + "/wireless");
        std::string kind = wifi ? "Wi-Fi" : tr("이더넷");
        double kb = (tx + rx) / 1000.0;
        if (refresh_addr || !I.addrs.count(name)) I.addrs[name] = I.nic_addrs(name, wifi);
        auto &a = I.addrs[name];
        const auto &ns = I.nic_static(name);
        PerfItem it;
        it.info = {{tr("어댑터 이름"), name}, {tr("연결 형식"), kind}};
        if (!a[2].empty()) it.info.push_back({"SSID", a[2]});
        it.info.push_back({tr("IPv4 주소"), a[0].empty() ? "—" : a[0]});
        it.info.push_back({tr("IPv6 주소"), a[1].empty() ? "—" : a[1]});
        it.info.push_back({tr("링크 속도"), st->second.second > 0 ? fmt("%d Mbps", st->second.second) : "—"});
        if (!ns.driver.empty()) it.info.push_back({tr("드라이버"), ns.driver});
        if (!ns.mac.empty()) it.info.push_back({tr("MAC 주소"), ns.mac});
        it.key = "net:" + name; it.title = kind; it.icon = wifi ? "wifi" : "network"; it.value = fmt("%.0f Kbps", kb);
        // K24: "보냄: 0 Kbps 받음: 3 Kbps" was cut off in the sidebar; arrows are short in every language
        std::string sub = name + "\n\u2191 " + fmt_bps(tx) + "  \u2193 " + fmt_bps(rx);
        it.sub = sub;
        it.hist = I.push("net:" + name, kb);
        it.max = 0;
        it.model = ns.model;
        it.kv = {{tr("보내기"), fmt_bps(tx)}, {tr("받기"), fmt_bps(rx)}};
        out.push_back(std::move(it));
    }
    I.prevn_t = now;
    I.prevn = s.nets;
    // ---- GPUs
    I.list_gpus();
    if (std::any_of(I.gpus.begin(), I.gpus.end(), [](const Impl::Gpu &g) { return g.driver == "nvidia"; })) I.nvsmi.start();
    int gi = 0;
    for (auto &g : I.gpus) {
        GpuX live;
        bool have_live = false;
        std::string nvver;
        if (g.driver == "nvidia") { have_live = I.nvsmi.get(g.addr, live); nvver = I.nvsmi.version(g.addr); }
        else {
            long long b = ival(g.dev + "/gpu_busy_percent", -1), vu = ival(g.dev + "/mem_info_vram_used", -1), vt = ival(g.dev + "/mem_info_vram_total", -1);
            long long gu = ival(g.dev + "/mem_info_gtt_used", -1), gt = ival(g.dev + "/mem_info_gtt_total", -1);
            if (b >= 0) live.v["busy"] = double(b);
            if (vt > 0) live.vram = {double(vu), double(vt)};
            if (gt > 0) { live.v["gttu"] = double(gu); live.v["gttt"] = double(gt); }
            double tp = Impl::hwmon_temp(g.dev);
            if (!std::isnan(tp)) live.v["temp"] = tp;
            have_live = true;
        }
        auto sx = sn.gpus.find(g.addr);
        if (sx != sn.gpus.end()) {
            if (sx->second.v.count("temp") || !live.v.count("temp")) {
                if (sx->second.v.count("temp")) live.v["temp"] = sx->second.v.at("temp"); else live.v.erase("temp");
            }
            for (auto &[k, v] : sx->second.v) live.v.emplace(k, v);
            if (live.vram.second <= 0 && sx->second.vram.second > 0) live.vram = sx->second.vram;
        } else if (!live.v.count("temp")) live.v.erase("temp");
        auto has = [&](const char *k) { return live.v.count(k) > 0; };
        auto val = [&](const char *k) { return live.v.at(k); };
        double busy = has("busy") ? val("busy") : NaN, temp = has("temp") ? val("temp") : NaN;
        bool vram = live.vram.second > 0, gtt = has("gttt") && val("gttt") > 0;
        PerfItem it;
        it.kv = {{tr("이용률"), std::isnan(busy) ? "—" : fmt("%d%%", int(busy))}};
        if (vram) it.kv.push_back({tr("전용 GPU 메모리"), fmt("%.1f/%.1f GB", live.vram.first / GB, live.vram.second / GB)});
        if (gtt) it.kv.push_back({tr("공유 GPU 메모리"), fmt("%.1f/%.1f GB", val("gttu") / GB, val("gttt") / GB)});
        if (vram || gtt) {
            double u = (vram ? live.vram.first : 0) + (gtt ? val("gttu") : 0), tt = (vram ? live.vram.second : 0) + (gtt ? val("gttt") : 0);
            it.kv.push_back({tr("GPU 메모리"), fmt("%.1f/%.1f GB", u / GB, tt / GB)});
        }
        if (!std::isnan(temp)) it.kv.push_back({tr("온도"), I.temp(temp)});
        if (has("hotspot")) it.kv.push_back({tr("핫스폿 온도"), I.temp(val("hotspot"))});
        if (has("memtemp")) it.kv.push_back({tr("메모리 온도"), I.temp(val("memtemp"))});
        if (has("fan") || has("fanpct")) {
            std::vector<std::string> f;
            if (has("fan")) f.push_back(fmt("%d RPM", int(val("fan"))));
            if (has("fanpct")) f.push_back(fmt("%d%%", int(val("fanpct"))));
            it.kv.push_back({tr("팬"), sk::join(f, " ")});
        }
        if (has("power")) it.kv.push_back({tr("전력"), fmt("%.1f W", val("power"))});
        std::string ver = !nvver.empty() ? nvver : g.version;
        it.info = {{tr("드라이버"), g.driver.empty() ? "—" : g.driver}, {tr("드라이버 버전"), ver.empty() ? "—" : ver}};
        if (!g.loc.empty()) it.info.push_back({tr("실제 위치"), g.loc});
        if (has("sclk") && val("sclk")) it.info.push_back({tr("GPU 클럭"), fmt_value("freq", val("sclk"))});
        if (has("mclk") && val("mclk")) it.info.push_back({tr("메모리 클럭"), fmt_value("freq", val("mclk"))});
        int b = std::isnan(busy) ? 0 : int(busy);
        it.key = "gpu:" + g.addr; it.title = fmt("GPU %d", gi); it.icon = "gpu"; it.value = fmt("%d%%", b);
        it.sub = g.name + "\n" + fmt("%d%%", b) + (std::isnan(temp) ? "" : " (" + I.temp(temp) + ")");
        it.hist = I.push("gpu:" + g.addr, b);
        it.model = g.name;
        I.thist(it, "gtemp:" + g.addr, temp);
        out.push_back(std::move(it));
        if (g.driver == "nvidia" && have_live) {
            Chip ch{"nvidia", "nvidia-smi (" + g.addr + ")", {}};
            std::vector<std::tuple<std::string, std::string, const char *>> nv{
                {"temp", tr("GPU 온도"), "temp"}, {"power", tr("전력"), "power"}, {"pwm", tr("팬"), "fanpct"},
                {"freq", tr("GPU 클럭"), "sclk"}, {"freq", tr("메모리 클럭"), "mclk"}};
            for (auto &[k, lbl, key] : nv)
                if (has(key)) { Sensor x; x.kind = k; x.label = lbl; x.value = val(key); x.id = "nv:" + g.addr + ":" + k + lbl; ch.sensors.push_back(x); }
            if (!ch.sensors.empty()) sn.chips.push_back(std::move(ch));
        }
        gi++;
    }
    // ---- batteries
    int bi = 0;
    for (auto &bt : sn.batteries) {
        std::string st = bt.status == "Charging" ? tr("충전 중") : bt.status == "Discharging" ? tr("방전 중") : bt.status == "Full" ? tr("완전히 충전됨")
                       : bt.status == "Not charging" ? tr("충전 안 함") : tr("알 수 없음");
        std::string capt = bt.capacity >= 0 ? fmt("%d%%", int(bt.capacity)) : "—";
        PerfItem it;
        it.kv = {{tr("충전량"), capt}, {tr("상태"), st}};
        if (bt.watts >= 0) it.kv.push_back({tr("전력"), fmt("%.1f W", bt.watts)});
        if (bt.left >= 0) {
            std::string lt = tr("%d시간 %02d분");
            it.kv.push_back({bt.status == "Discharging" ? tr("남은 시간") : tr("완충까지"), fmt(lt.c_str(), int(bt.left) / 60, int(bt.left) % 60)});
        }
        if (bt.health >= 0) it.info.push_back({tr("배터리 수명"), fmt("%d%%", int(bt.health))});
        if (bt.design > 0) it.info.push_back({tr("설계 용량"), fmt("%.1f ", bt.design / 1e6) + bt.unit});
        if (bt.full > 0) it.info.push_back({tr("완전 충전 용량"), fmt("%.1f ", bt.full / 1e6) + bt.unit});
        if (!bt.tech.empty()) it.info.push_back({tr("종류"), bt.tech});
        it.info.push_back({tr("장치"), bt.name});
        it.key = "bat:" + bt.name;
        it.title = tr("배터리") + (sn.batteries.size() > 1 ? fmt(" %d", bi) : "");
        it.icon = "battery";
        it.value = capt;
        it.sub = capt + "\n" + st;
        it.hist = I.push("bat:" + bt.name, bt.capacity >= 0 ? bt.capacity : 0);
        it.model = bt.model.empty() ? bt.name : bt.model;
        out.push_back(std::move(it));
        bi++;
    }
    // ---- 센서: every sensor by chip, with min / max since the window opened
    PerfItem se;
    bool any_hw = false;
    for (auto &ch : sn.chips) {
        se.rows.push_back({ch.title, "", "", "", "", ""});
        for (auto &x : ch.sensors) {
            auto mm = x.has_mm ? std::make_pair(x.mn, x.mx) : I.sens->track(x.id, x.value);
            std::string lv = x.kind == "temp" ? level(x.value, x.crit) : "normal";
            std::string cur = fmt_value(x.kind, x.value, I.fahr);
            if (x.pwm >= 0) cur += fmt("  (%d%%)", x.pwm);
            se.rows.push_back({"", x.label, cur, fmt_value(x.kind, mm.first, I.fahr), fmt_value(x.kind, mm.second, I.fahr), lv});
            any_hw = true;
        }
    }
    if (!std::isnan(sn.cpower)) {
        auto mm = I.sens->track("rapl", sn.cpower);
        se.rows.push_back({"RAPL", "", "", "", "", ""});
        se.rows.push_back({"", tr("CPU 패키지 전력"), fmt("%.1f W", sn.cpower), fmt("%.1f W", mm.first), fmt("%.1f W", mm.second), "normal"});
        any_hw = true;
    }
    if (!sn.freqs.empty()) {
        se.rows.push_back({tr("CPU 클럭"), "", "", "", "", ""});
        for (auto &[cn, mhz] : sn.freqs) {
            auto mm = I.sens->track("freq:" + cn, mhz);
            std::string up_ = cn;
            for (auto &ch : up_) ch = char(toupper((unsigned char)ch));
            se.rows.push_back({"", up_, fmt_value("freq", mhz), fmt_value("freq", mm.first), fmt_value("freq", mm.second), "normal"});
            any_hw = true;
        }
    }
    if (!any_hw) se.rows.clear();
    double top = ctemp;
    if (std::isnan(top))
        for (auto &ch : sn.chips) for (auto &x : ch.sensors) if (x.kind == "temp" && (std::isnan(top) || x.value > top)) top = x.value;
    se.key = "sensors"; se.title = tr("센서"); se.icon = "thermometer";
    se.value = std::isnan(top) ? "—" : I.temp(top);
    se.sub = std::isnan(top) ? tr("이 하드웨어에서는 사용할 수 없습니다") : (std::isnan(ctemp) ? "" : "CPU ") + I.temp(top);
    se.hist = std::isnan(top) ? std::vector<float>(60, NaN) : I.push("sensors", top);
    se.empty = tr("이 하드웨어에서는 사용할 수 없습니다");
    out.push_back(std::move(se));
    return out;
}
} // namespace tmgr
