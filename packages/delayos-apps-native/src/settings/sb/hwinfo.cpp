// 하는 일: 자세한 하드웨어 정보(프로세서, 메모리, 그래픽, 디스크, PCI, USB, 센서)를 /proc, /sys, lspci, lsblk로 읽어요.
// 부르는 곳: 설정 페이지 HardwareInfo (ctx->call("hwinfo.…")), 시험 도구 sbcli. Port of apps/settings/sb/hwinfo.py.
#include <algorithm>
#include <cmath>
#include <glob.h>
#include <map>
#include <set>
#include <unistd.h>
#include "sbkit.h"

namespace ds::settings::sb::hwinfo {
namespace {

std::string readf(const std::string &p, const std::string &d = "") {
    std::string s;
    if (is_dir(p) || !read_file(p, s)) return d;
    return strip(s);
}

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

bool digits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    return true;
}

std::vector<std::string> globv(const std::string &pat) {
    std::vector<std::string> r;
    glob_t g{};
    if (::glob(pat.c_str(), 0, nullptr, &g) == 0)
        for (size_t i = 0; i < g.gl_pathc; i++) r.emplace_back(g.gl_pathv[i]);
    globfree(&g);
    return r;   // glob() sorts like Python sorted() for these ASCII paths
}

// "32K" -> 32 (KB), "8M" -> 8192, "1G", a bare number = bytes
double size_kb(const std::string &s) {
    size_t i = 0;
    while (i < s.size() && isdigit((unsigned char)s[i])) i++;
    if (!i) return 0;
    double n = atof(s.substr(0, i).c_str());
    char u = i < s.size() ? s[i] : 0;
    if (u == 'K') return n;
    if (u == 'M') return n * 1024;
    if (u == 'G') return n * 1024 * 1024;
    return n / 1024;
}

std::pair<std::string, std::string> partition(const std::string &l, char sep) {
    size_t p = l.find(sep);
    if (p == std::string::npos) return {l, ""};
    return {l.substr(0, p), l.substr(p + 1)};
}

Json cpu() {
    std::string model, vendor, flags, mc, pid;
    std::set<std::string> sockets;
    std::set<std::pair<std::string, std::string>> cores;
    bool has_pid = false;
    for (auto &l : lines(readf("/proc/cpuinfo"))) {
        auto [k0, v0] = partition(l, ':');
        std::string k = strip(k0), v = strip(v0);
        if (k == "model name" && model.empty()) model = join(split_ws(v), " ");
        else if (k == "vendor_id" && vendor.empty()) vendor = v;
        else if (k == "flags" && flags.empty()) flags = v;
        else if (k == "microcode" && mc.empty()) mc = v;
        else if (k == "physical id") { pid = v; has_pid = true; sockets.insert(v); }
        else if (k == "core id") cores.insert({has_pid ? pid : "0", v});
    }
    std::set<std::string> fl;
    for (auto &f : split_ws(flags)) fl.insert(f);
    long threads = sysconf(_SC_NPROCESSORS_ONLN);
    if (threads < 0) threads = 0;
    std::string base = "/sys/devices/system/cpu";
    std::string fmax = readf(base + "/cpu0/cpufreq/cpuinfo_max_freq"), fmin = readf(base + "/cpu0/cpufreq/cpuinfo_min_freq");
    struct C { double size; std::set<std::string> groups; };
    std::map<std::string, C> caches;
    for (auto &idx : globv(base + "/cpu[0-9]*/cache/index[0-9]*")) {
        std::string lvl = readf(idx + "/level"), typ = readf(idx + "/type");
        std::string key = "L" + lvl + (typ == "Data" ? "d" : typ == "Instruction" ? "i" : "");
        auto it = caches.find(key);
        if (it == caches.end()) it = caches.emplace(key, C{size_kb(readf(idx + "/size")), {}}).first;
        it->second.groups.insert(readf(idx + "/shared_cpu_list"));
    }
    Json cache = Json::arr();
    for (auto &[k, c] : caches) {
        double tot = c.size * double(c.groups.size());
        cache.push(Json::obj({{"name", k}, {"total", human(tot * 1024)}, {"each", human(c.size * 1024)}, {"count", (long long)c.groups.size()}}));
    }
    Json ext = Json::arr();
    static const std::pair<const char *, const char *> exts[] = {{"sse4_2", "SSE4.2"}, {"avx", "AVX"}, {"avx2", "AVX2"}, {"fma", "FMA"},
                                                                 {"avx512f", "AVX-512"}, {"sha_ni", "SHA"}, {"aes", "AES-NI"}};
    for (auto &[f, n] : exts) if (fl.count(f)) ext.push(n);
    std::string virt = fl.count("vmx") ? "VT-x" : fl.count("svm") ? "AMD-V" : "";
    std::string lvl = fl.count("avx512f") ? "x86-64-v4"
                    : (fl.count("avx2") && fl.count("bmi2") && fl.count("fma")) ? "x86-64-v3"
                    : (fl.count("sse4_2") && fl.count("popcnt") && fl.count("ssse3")) ? "x86-64-v2" : "x86-64";
    return Json::obj({{"model", model}, {"vendor", vendor}, {"sockets", (long long)std::max<size_t>(1, sockets.size())},
                      {"cores", cores.empty() ? (long long)threads : (long long)cores.size()}, {"threads", (long long)threads},
                      {"maxMHz", digits(fmax) ? atoll(fmax.c_str()) / 1000 : 0LL}, {"minMHz", digits(fmin) ? atoll(fmin.c_str()) / 1000 : 0LL},
                      {"governor", readf(base + "/cpu0/cpufreq/scaling_governor")}, {"driver", readf(base + "/cpu0/cpufreq/scaling_driver")},
                      {"microcode", mc}, {"cache", cache}, {"ext", ext}, {"virt", virt}, {"level", lvl}});
}

Json memory() {
    std::map<std::string, double> mi;
    for (auto &l : lines(readf("/proc/meminfo"))) {
        auto [k, v] = partition(l, ':');
        auto p = split_ws(v);
        if (!p.empty() && digits(p[0])) mi[k] = atof(p[0].c_str()) * 1024;
    }
    auto r = sh({"udevadm", "info", "--query=property", "--path=/devices/virtual/dmi/id"}, 5);
    std::map<std::string, std::string> props;
    for (auto &l : lines(r.out)) { auto [k, v] = partition(l, '='); props[k] = v; }
    std::map<long long, std::map<std::string, std::string>> dimms;
    for (auto &[k, v] : props) {
        // MEMORY_DEVICE_<n>_<WORD>
        if (!starts(k, "MEMORY_DEVICE_")) continue;
        std::string rest = k.substr(14);
        size_t i = 0;
        while (i < rest.size() && isdigit((unsigned char)rest[i])) i++;
        if (!i || i >= rest.size() || rest[i] != '_' || i + 1 >= rest.size()) continue;
        std::string w = rest.substr(i + 1);
        bool word = true;
        for (char c : w) if (!(isalnum((unsigned char)c) || c == '_')) word = false;
        if (!word) continue;
        dimms[atoll(rest.substr(0, i).c_str())][w] = v;
    }
    auto get = [](std::map<std::string, std::string> &d, const char *k) { auto it = d.find(k); return it == d.end() ? std::string() : it->second; };
    struct S { Json j; bool empty; };
    std::vector<S> slots;
    // boards with two channels name the slots of each "DIMM 0", "DIMM 1": the same label twice says
    // nothing about which slot is empty, so those get the last word of the bank ("P0 CHANNEL A" -> "DIMM 0 (A)":
    // the label column is narrow, the whole bank name would be cut off before the slot number)
    std::map<std::string, int> seen;
    for (auto &[n, d] : dimms) seen[get(d, "LOCATOR")]++;
    double installed = 0;
    for (auto &[n, d] : dimms) {
        std::string sz = get(d, "SIZE");
        long long size = digits(sz) ? atoll(sz.c_str()) : 0;
        installed += double(size);
        std::string slot = get(d, "LOCATOR"), bank = get(d, "BANK_LOCATOR");
        if (slot.empty()) slot = bank;
        else if (seen[slot] > 1 && !bank.empty()) {
            auto w = split_ws(bank);
            if (!w.empty()) slot += " (" + w.back() + ")";
        }
        if (slot.empty()) slot = std::to_string(n);
        std::string speed = get(d, "CONFIGURED_SPEED_MTS");
        if (speed.empty()) speed = get(d, "SPEED_MTS");
        slots.push_back({Json::obj({{"slot", slot}, {"size", size ? human(double(size)) : ""}, {"type", size ? get(d, "TYPE") : ""},
                                    {"speed", speed}, {"maker", size ? get(d, "MANUFACTURER") : ""},
                                    {"part", size ? strip(get(d, "PART_NUMBER")) : ""}, {"form", get(d, "FORM_FACTOR")}, {"empty", !size}}),
                         !size});
    }
    long long empty = 0;
    for (auto &s : slots) empty += s.empty;
    Json js = Json::arr();
    for (auto &s : slots) if (empty <= 4 || !s.empty) js.push(s.j);
    if (empty <= 4) empty = 0;
    std::string maxcap = get(props, "MEMORY_ARRAY_MAX_CAPACITY");
    // "installed" is what the modules add up to (32 GB), not MemTotal (30.4 GB: the firmware and the
    // integrated graphics keep some). Only when the firmware's figure is believable: at least MemTotal
    // and no more than half as much again; otherwise MemTotal as before.
    double total = mi["MemTotal"];
    if (installed >= total && installed <= total * 1.5) total = installed;
    return Json::obj({{"total", human(total)}, {"avail", human(mi["MemAvailable"])},
                      {"swap", mi["SwapTotal"] ? human(mi["SwapTotal"]) : ""}, {"slots", js}, {"emptySlots", empty},
                      {"maxCap", digits(maxcap) ? human(atof(maxcap.c_str())) : ""}});
}

struct Pci { std::string slot, cls, vendor, device, driver, rev; };

std::vector<Pci> lspci() {
    std::vector<Pci> devs;
    if (!have("lspci")) return devs;
    std::map<std::string, std::string> cur;
    auto flush = [&] {
        if (cur.empty()) return;
        devs.push_back({cur["Slot"], cur["Class"], cur["Vendor"], cur["Device"], cur["Driver"], cur["Rev"]});
        cur.clear();
    };
    for (auto &l : lines(out({"lspci", "-vmm", "-k", "-D"}, 10))) {
        if (strip(l).empty()) { flush(); continue; }
        auto [k, v] = partition(l, ':');
        cur.emplace(strip(k), strip(v));   // the first value of a key wins (setdefault)
    }
    flush();
    return devs;
}

Json pci_json(const std::vector<Pci> &v) {
    Json r = Json::arr();
    for (auto &d : v) r.push(Json::obj({{"slot", d.slot}, {"cls", d.cls}, {"vendor", d.vendor}, {"device", d.device}, {"driver", d.driver}, {"rev", d.rev}}));
    return r;
}

Json gpus(const std::vector<Pci> &pci) {
    Json g = Json::arr();
    for (auto &d : pci) {
        if (!contains(d.cls, "VGA") && !contains(d.cls, "3D") && !contains(d.cls, "Display")) continue;
        std::string sysd = "/sys/bus/pci/devices/" + d.slot;
        std::string vram = readf(sysd + "/mem_info_vram_total");
        bool boot = readf(sysd + "/boot_vga") == "1";
        g.push(Json::obj({{"name", strip(d.vendor + " " + d.device)}, {"driver", d.driver}, {"slot", d.slot},
                          {"vram", digits(vram) && atoll(vram.c_str()) ? human(atof(vram.c_str())) : ""}, {"boot", boot}}));
    }
    return g;
}

bool jtrue(const Json &v) { return v.is_str() ? v.s() == "1" : (v.b() && (v.is_num() ? v.i() == 1 : true)); }

Json disks() {
    auto r = sh({"lsblk", "-J", "-d", "-b", "-o", "NAME,MODEL,SIZE,TYPE,TRAN,ROTA,RM"}, 5);
    bool ok = false;
    Json j = Json::parse(r.out, &ok);
    Json res = Json::arr();
    if (!ok) return res;
    for (auto &d : j["blockdevices"].items()) {
        std::string name = d["name"].str();
        if (d["type"].str() != "disk" || starts(name, "zram") || starts(name, "loop")) continue;
        std::string tran = lower(d["tran"].str());
        std::string kind = (tran == "nvme" || starts(name, "nvme")) ? "NVMe" : tran == "usb" ? "USB" : (jtrue(d["rota"]) ? "HDD" : "SSD");
        double size = d["size"].is_str() ? atof(d["size"].s().c_str()) : d["size"].d();
        res.push(Json::obj({{"name", d["name"]}, {"model", strip(d["model"].str())}, {"size", human(size)}, {"kind", kind},
                            {"removable", jtrue(d["rm"])}}));
    }
    return res;
}

Json usb() {
    struct U { Json j; bool root; long long bus, dev; };
    std::vector<U> r;
    for (auto &p : globv("/sys/bus/usb/devices/*")) {
        std::string b = basename(p);
        if (b.find(':') != std::string::npos || !exists(p + "/idVendor")) continue;
        std::string vid = readf(p + "/idVendor"), pid = readf(p + "/idProduct"), cls = readf(p + "/bDeviceClass");
        if (cls == "00") cls = readf(p + "/" + b + ":1.0/bInterfaceClass");
        std::string name = strip(readf(p + "/manufacturer") + " " + readf(p + "/product"));
        bool root = starts(b, "usb");
        std::string bus = readf(p + "/busnum"), dev = readf(p + "/devnum");
        std::string id = vid + ":" + pid;
        r.push_back({Json::obj({{"id", id}, {"name", name.empty() ? id : name}, {"cls", cls}, {"root", root},
                                {"speed", readf(p + "/speed")}, {"bus", bus}, {"dev", dev}}),
                     root, atoll(bus.c_str()), atoll(dev.c_str())});
    }
    std::stable_sort(r.begin(), r.end(), [](const U &a, const U &b) {
        return std::tie(a.root, a.bus, a.dev) < std::tie(b.root, b.bus, b.dev);
    });
    Json res = Json::arr();
    for (auto &u : r) res.push(u.j);
    return res;
}

Json summary() {
    Json c, m, ds, us;
    std::vector<Pci> pci;
    parallel({[&] { c = cpu(); }, [&] { m = memory(); }, [&] { pci = lspci(); }, [&] { ds = disks(); }, [&] { us = usb(); }});
    Json board = Json::obj();
    for (const char *k : {"board_vendor", "board_name", "bios_vendor", "bios_version", "bios_date", "sys_vendor", "product_name"})
        board.set(k, readf(std::string("/sys/class/dmi/id/") + k));
    return Json::obj({{"cpu", c}, {"mem", m}, {"gpus", gpus(pci)}, {"pci", pci_json(pci)}, {"disks", ds}, {"usb", us},
                      {"board", board}, {"efi", is_dir("/sys/firmware/efi")}});
}

Json vulkan() {
    Json devs = Json::arr();
    if (!have("vulkaninfo")) return Json::obj({{"devices", devs}});
    auto r = sh({"vulkaninfo", "--summary"}, 8);
    std::vector<Json> all;
    bool in = false;
    for (auto &l0 : lines(r.out)) {
        std::string l = strip(l0);
        // "GPU<n>:"
        if (starts(l, "GPU")) {
            size_t i = 3;
            while (i < l.size() && isdigit((unsigned char)l[i])) i++;
            if (i > 3 && i < l.size() && l[i] == ':') { all.push_back(Json::obj()); in = true; continue; }
        }
        if (!in) continue;
        auto [k, v] = partition(l, '=');
        k = strip(k);
        if (k == "apiVersion" || k == "driverName" || k == "driverInfo" || k == "deviceName" || k == "deviceType" || k == "conformanceVersion")
            all.back().set(k, strip(v));
    }
    for (auto &d : all) if (!d["deviceName"].str().empty()) devs.push(d);
    return Json::obj({{"devices", devs}});
}

long long num_of(const std::string &base) {   // int(re.sub(r"\D", "", name) or 0)
    std::string d;
    for (char c : base) if (isdigit((unsigned char)c)) d += c;
    return d.empty() ? 0 : atoll(d.c_str());
}

Json sensors() {
    Json r = Json::arr();
    for (auto &h : globv("/sys/class/hwmon/hwmon*")) {
        std::string chip = readf(h + "/name");
        Json items = Json::arr();
        auto temps = globv(h + "/temp*_input");
        std::stable_sort(temps.begin(), temps.end(), [](const std::string &a, const std::string &b) { return num_of(basename(a)) < num_of(basename(b)); });
        for (auto &t : temps) {
            std::string v = readf(t);
            std::string_view vv = v;
            if (!vv.empty() && vv[0] == '-') vv.remove_prefix(1);
            if (!digits(vv)) continue;
            std::string pre = t.substr(0, t.size() - 6);
            std::string crit = readf(pre + "_crit"), label = readf(pre + "_label");
            double val = std::nearbyint(atof(v.c_str()) / 1000 * 10) / 10;
            items.push(Json::obj({{"kind", "temp"}, {"label", label.empty() ? basename(pre) : label}, {"value", val},
                                  {"crit", digits(crit) ? (long long)std::nearbyint(atof(crit.c_str()) / 1000) : 0LL}}));
        }
        for (auto &f : globv(h + "/fan*_input")) {
            std::string v = readf(f);
            if (!digits(v)) continue;
            std::string pre = f.substr(0, f.size() - 6), label = readf(pre + "_label");
            items.push(Json::obj({{"kind", "fan"}, {"label", label.empty() ? basename(pre) : label}, {"value", atoll(v.c_str())}}));
        }
        if (items.size()) r.push(Json::obj({{"chip", chip.empty() ? basename(h) : chip}, {"items", items}}));
    }
    return r;
}

} // namespace

SB_FN("hwinfo.summary", [](const Json &) -> Json { return summary(); });
SB_FN("hwinfo.memory", [](const Json &) -> Json { return memory(); });   // 정보 페이지의 "설치된 RAM"
SB_FN("hwinfo.vulkan", [](const Json &) -> Json { return vulkan(); });
SB_FN("hwinfo.sensors", [](const Json &) -> Json { return sensors(); });

} // namespace ds::settings::sb::hwinfo
