// Power & battery, advanced power settings, power mode and game mode.
// Port of the power parts of apps/settings/sb/system.py. Same results, same rules:
//  - the power-profiles-daemon profile belongs to 전원 모드 (delay-perfmode) since round 17: power() reads only
//    the battery and PowerDevil's timeouts / button / lid actions, no busctl / powerprofilesctl;
//  - the main page shows the AC profile and writes the same value to all three profiles (AC, Battery,
//    LowBattery); 고급 전원 설정 changes one profile;
//  - every write answers ok only when all its writes went through, so the page can fall back to the file.
// PowerDevil is told to re-read powerdevilrc through sd-bus (refreshStatus) instead of a qdbus6 process.
#include "power.h"

#include <systemd/sd-bus.h>

#include <algorithm>
#include <cctype>
#include <climits>
#include <dirent.h>
#include <vector>

namespace ds::settings::sb::power {
namespace {

constexpr const char *HELPER = "/usr/lib/delayos/delay-sys-helper";
using G = std::vector<std::string>;   // nested groups (a braced list alone is ambiguous with one string_view group)
const std::vector<std::string> PROFILES = {"AC", "Battery", "LowBattery"};

// Python int() on a string: surrounding whitespace, optional sign, digits (single "_" between digits)
bool py_int(const std::string &s0, long long &v) {
    std::string s = strip(s0);
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
    if (i >= s.size()) return false;
    long long r = 0;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            if (r > (LLONG_MAX - 9) / 10) return false;
            r = r * 10 + (c - '0');
        } else if (c == '_' && i > 0 && std::isdigit((unsigned char)s[i - 1]) && i + 1 < s.size() &&
                   std::isdigit((unsigned char)s[i + 1])) {
            continue;
        } else {
            return false;
        }
    }
    v = neg ? -r : r;
    return true;
}

// int(kread("powerdevilrc", group, key, dflt) or dflt), dflt when the value is no integer
long long kint(const std::vector<std::string> &group, const std::string &key, long long dflt) {
    std::string v = kread("powerdevilrc", group, key, std::to_string(dflt));
    long long r;
    return (!v.empty() && py_int(v, r)) ? r : dflt;
}

// system.py _read: the file's text stripped, d when it cannot be read
std::string read(const std::string &p, const std::string &d = "") {
    std::string s;
    if (is_dir(p) || !read_file(p, s)) return d;
    return strip(s);
}

// os.listdir (any order); false when the folder cannot be read
bool listdir(const std::string &path, std::vector<std::string> &names) {
    DIR *d = opendir(path.c_str());
    if (!d) return false;
    while (dirent *e = readdir(d)) {
        std::string n = e->d_name;
        if (n != "." && n != "..") names.push_back(std::move(n));
    }
    closedir(d);
    return true;
}

// the laptop battery and its sysfs folder; null without one
Json battery(std::string *dir = nullptr) {
    std::vector<std::string> names;
    listdir("/sys/class/power_supply", names);
    std::sort(names.begin(), names.end());
    for (auto &n : names) {
        std::string base = "/sys/class/power_supply/" + n;
        // 12-10: not a wireless mouse or gamepad (hidpp, DualSense, xpadneo: type Battery, scope Device), which a
        // desktop PC showed as its own battery
        if (read(base + "/type") == "Battery" && read(base + "/scope") != "Device") {
            std::string cap = read(base + "/capacity", "0");
            long long pct = 0;
            if (!cap.empty() && !py_int(cap, pct)) pct = 0;   // Python raised on a non-number here
            if (dir) *dir = base;
            return Json::obj({{"percent", pct}, {"status", read(base + "/status")}});
        }
    }
    return Json();
}

// 최대 절전(디스크에 저장)을 쓸 수 있을 때만 그 항목을 보여 줘요. The kernel can write memory to disk and there is a
// swap partition or file for it (zram lives in memory: it cannot hold a hibernation image). Read from /sys and
// /proc, no logind call (this page opens often).
bool can_hibernate() {
    auto st = split_ws(read("/sys/power/state"));
    if (std::find(st.begin(), st.end(), "disk") == st.end()) return false;
    auto ls = lines(read("/proc/swaps"));
    for (size_t i = 1; i < ls.size(); ++i) {
        auto p = split_ws(ls[i]);
        if (!p.empty() && !starts(p[0], "/dev/zram")) return true;
    }
    return false;
}

// = qdbus6 org.kde.Solid.PowerManagement /org/kde/Solid/PowerManagement refreshStatus: PowerDevil re-reads
// powerdevilrc. Result ignored, like the Python.
void refresh_status() {
    sd_bus *b = nullptr;
    if (sd_bus_open_user(&b) < 0) return;
    sd_bus_set_method_call_timeout(b, 20'000'000);
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = nullptr;
    sd_bus_call_method(b, "org.kde.Solid.PowerManagement", "/org/kde/Solid/PowerManagement",
                       "org.kde.Solid.PowerManagement", "refreshStatus", &err, &reply, "");
    sd_bus_error_free(&err);
    sd_bus_message_unref(reply);
    sd_bus_flush_close_unref(b);
}

// PowerDevil's numbers (powerdevilenums.h): 0 nothing, 1 sleep, 2 hibernate, 8 shut down, 16 ask (logout
// screen), 32 lock the screen, 64 turn the screen off
bool button_action(int a) { return a == 0 || a == 1 || a == 2 || a == 8 || a == 16 || a == 32 || a == 64; }

Json write_all_profiles(const std::string &key, int value) {
    bool good = true;
    for (auto &prof : PROFILES) good &= kwrite("powerdevilrc", G{prof, "SuspendAndShutdown"}, key, std::to_string(value));
    refresh_status();
    return ok(good);
}

// the action to write with a sleep time: the one already chosen (2 hibernate, 8 shut down) stays; 0 is no sleep
int suspend_action(const std::string &prof, int seconds) {
    if (seconds <= 0) return 0;
    long long a = kint({prof, "SuspendAndShutdown"}, "AutoSuspendAction", 1);
    return a ? (int)a : 1;
}

bool flag(const std::string &prof, const std::string &group, const std::string &key, bool dflt) {
    return lower(kread("powerdevilrc", G{prof, group}, key, dflt ? "true" : "false")) != "false";
}

// 고급 전원 설정 defaults where powerdevilrc has no value yet: Plasma 6's own (dim s, screen off s, sleep s)
struct Def { long long dim, off, sleep; };
Def pdef(const std::string &prof) {
    if (prof == "AC") return {300, 600, 1800};
    if (prof == "Battery") return {120, 300, 900};
    return {60, 120, 300};
}

// 최고 성능 / 균형 / 절전 (round 17). Names from before (normal, gaming, minimal) read as their new mode.
std::string pm_canon(const std::string &m) {
    if (m == "normal" || m == "gaming") return "balanced";
    if (m == "minimal") return "saver";
    return m;
}
bool pm_known(const std::string &m) { return m == "performance" || m == "balanced" || m == "saver"; }

} // namespace

Json power() {
    std::string bat_dir;
    Json bat = battery(&bat_dir);
    auto g = [](const std::string &group, const std::string &key, long long dflt) {
        return kint({"AC", group}, key, dflt);
    };
    // 충전 한도: 배터리가 지원할 때만 (charge_control_end_threshold, 노트북 대부분)
    std::string limit = bat_dir.empty() ? "" : read(bat_dir + "/charge_control_end_threshold", "");
    bool digits = !limit.empty() && std::all_of(limit.begin(), limit.end(), [](char c) { return c >= '0' && c <= '9'; });
    long long lim = 0;
    if (digits && !py_int(limit, lim)) lim = 0;
    std::vector<std::string> lid;
    bool has_lid = listdir("/proc/acpi/button/lid", lid) && !lid.empty();
    // 안 함 is written as TurnOffDisplayWhenIdle=false with the old timeout left in place
    long long screen_off = lower(kread("powerdevilrc", G{"AC", "Display"}, "TurnOffDisplayWhenIdle", "true")) == "false"
                               ? 0 : g("Display", "TurnOffDisplayIdleTimeoutSec", 600);
    return Json::obj({
        {"battery", bat},
        {"screenOff", screen_off},
        {"sleep", g("SuspendAndShutdown", "AutoSuspendIdleTimeoutSec", 1800)},
        {"sleepAction", g("SuspendAndShutdown", "AutoSuspendAction", 1)},
        // power button and lid (PowerDevil::PowerButtonAction numbers; DelayOS's power button default is 8, shut
        // down: /etc/xdg/powerdevilrc). The AC profile is shown; a change is written to all three profiles.
        {"button", g("SuspendAndShutdown", "PowerButtonAction", 16)},
        {"lid", g("SuspendAndShutdown", "LidAction", 1)},
        {"hasLid", has_lid},
        {"canHibernate", can_hibernate()},
        {"chargeLimit", lim},
    });
}

Json set_button(int action) {
    // 설정 › 전원 › 전원 단추를 누르면 (KDE's power window had this)
    if (!button_action(action)) return ok(false);
    return write_all_profiles("PowerButtonAction", action);
}

Json set_lid(int action) {
    // 설정 › 전원 › 노트북 덮개를 닫으면. The logout screen (16) is no lid choice: nobody sees it.
    if (!button_action(action) || action == 16) return ok(false);
    return write_all_profiles("LidAction", action);
}

Json set_charge_limit(int pct) {
    // Stop charging at pct % (100 = no limit): the helper writes the battery's charge_control_end_threshold and
    // keeps the value for the next boots (/etc/tmpfiles.d).
    if (pct != 60 && pct != 70 && pct != 80 && pct != 90 && pct != 100) return ok(false);
    // 12-10: 120 s timed out (127 = "cancelled") while the password prompt was still open
    int rc = sh({"pkexec", HELPER, "charge-limit", std::to_string(pct)}, 600).rc;
    return Json::obj({{"ok", rc == 0}, {"cancelled", rc == 126 || rc == 127}});
}

Json set_timeout(const std::string &kind, int seconds) {
    // ok only when every write went through: the page goes back to the value in the file otherwise
    bool good = true;
    // 전원 연결, 배터리, 배터리 부족 세 경우 모두에 같은 값을 써요.
    for (auto &prof : PROFILES) {
        if (kind == "screen") {
            good &= kwrite("powerdevilrc", G{prof, "Display"}, "TurnOffDisplayWhenIdle", seconds > 0 ? "true" : "false");
            if (seconds > 0)
                good &= kwrite("powerdevilrc", G{prof, "Display"}, "TurnOffDisplayIdleTimeoutSec", std::to_string(seconds));
        } else {
            good &= kwrite("powerdevilrc", G{prof, "SuspendAndShutdown"}, "AutoSuspendAction",
                           std::to_string(suspend_action(prof, seconds)));
            if (seconds > 0)
                good &= kwrite("powerdevilrc", G{prof, "SuspendAndShutdown"}, "AutoSuspendIdleTimeoutSec",
                               std::to_string(seconds));
        }
    }
    refresh_status();
    return ok(good);
}

Json power_adv() {
    Json profiles = Json::obj();
    for (auto &prof : PROFILES) {
        Def d = pdef(prof);
        auto num = [&](const std::string &group, const std::string &key, long long dflt) {
            return kint({prof, group}, key, dflt);
        };
        long long dim = flag(prof, "Display", "DimDisplayWhenIdle", true) ? num("Display", "DimDisplayIdleTimeoutSec", d.dim) : 0;
        long long scr = flag(prof, "Display", "TurnOffDisplayWhenIdle", true)
                            ? num("Display", "TurnOffDisplayIdleTimeoutSec", d.off) : 0;
        long long slp = num("SuspendAndShutdown", "AutoSuspendAction", 1) != 0
                            ? num("SuspendAndShutdown", "AutoSuspendIdleTimeoutSec", d.sleep) : 0;
        profiles.set(prof, Json::obj({{"dim", dim}, {"screen", scr}, {"sleep", slp}}));
    }
    auto bm = [](const std::string &key, long long dflt) { return kint({"BatteryManagement"}, key, dflt); };
    return Json::obj({
        {"profiles", profiles},
        {"lowLevel", bm("BatteryLowLevel", 10)},
        {"criticalLevel", bm("BatteryCriticalLevel", 5)},
        {"criticalAction", bm("BatteryCriticalAction", 1)},
        // the Python called power() for this; only its battery part is needed
        {"battery", !battery().is_null()},
        {"canHibernate", can_hibernate()},
    });
}

Json set_power_adv(const std::string &prof, const std::string &kind, int seconds) {
    // one profile's dim / screen off / sleep time (0 = 안 함)
    if (std::find(PROFILES.begin(), PROFILES.end(), prof) == PROFILES.end() ||
        (kind != "dim" && kind != "screen" && kind != "sleep") || seconds < 0 || seconds > 86400)
        return ok(false);
    bool good;
    if (kind == "dim" || kind == "screen") {
        std::string on = kind == "dim" ? "DimDisplayWhenIdle" : "TurnOffDisplayWhenIdle";
        std::string sec = kind == "dim" ? "DimDisplayIdleTimeoutSec" : "TurnOffDisplayIdleTimeoutSec";
        good = kwrite("powerdevilrc", G{prof, "Display"}, on, seconds > 0 ? "true" : "false");
        if (seconds > 0) good &= kwrite("powerdevilrc", G{prof, "Display"}, sec, std::to_string(seconds));
    } else {
        good = kwrite("powerdevilrc", G{prof, "SuspendAndShutdown"}, "AutoSuspendAction",
                      std::to_string(suspend_action(prof, seconds)));
        if (seconds > 0)
            good &= kwrite("powerdevilrc", G{prof, "SuspendAndShutdown"}, "AutoSuspendIdleTimeoutSec",
                           std::to_string(seconds));
    }
    refresh_status();
    return ok(good);
}

Json set_battery_level(const std::string &kind, int value) {
    // 배터리 부족 / 위험 기준 (%) and what happens at the critical level (0 nothing, 1 sleep, 2 hibernate, 8 shut down)
    std::string key;
    if (kind == "low" && value >= 5 && value <= 50) key = "BatteryLowLevel";
    else if (kind == "critical" && value >= 1 && value <= 30) key = "BatteryCriticalLevel";
    else if (kind == "action" && (value == 0 || value == 1 || value == 2 || value == 8)) key = "BatteryCriticalAction";
    else return ok(false);
    bool good = kwrite("powerdevilrc", G{"BatteryManagement"}, key, std::to_string(value));
    refresh_status();
    return ok(good);
}

// ---- power mode (delay-perfmode; 시스템 › 전원 및 배터리 › 전원 모드, also the Control Center chip) ----
Json perfmode() {
    Run r = sh({"/usr/local/bin/delay-perfmode", "get"});
    std::string m = "balanced";
    if (r.rc == 0) {
        std::string o = strip(r.out);
        m = o.substr(0, o.find('\n'));
    }
    m = pm_canon(m);
    return Json::obj({{"mode", pm_known(m) ? m : std::string("balanced")}});
}

Json set_perfmode(const std::string &mode) {
    std::string m = pm_canon(mode);
    if (!pm_known(m)) return ok(false);
    return ok(sh({"/usr/local/bin/delay-perfmode", "set", m}, 30).rc == 0);
}

// ---- 게임 모드 (delay-gamemode): its own switch next to the power mode (Control Center, Win+G) ----
Json gamemode() {
    Run r = sh({"/usr/local/bin/delay-gamemode", "status"});
    return Json::obj({{"on", r.rc == 0 && starts(strip(r.out), "on")}});
}

Json set_gamemode(bool on) {
    return ok(sh({"/usr/local/bin/delay-gamemode", on ? "on" : "off"}, 30).rc == 0);
}

// CLI test table (sbcli), named after the Python module path
SB_FN("system.power", [](const Json &) -> Json { return power(); });
SB_FN("system.power_adv", [](const Json &) -> Json { return power_adv(); });
SB_FN("system.set_button", [](const Json &a) -> Json { return set_button((int)a[size_t{0}].i()); });
SB_FN("system.set_charge_limit", [](const Json &a) -> Json { return set_charge_limit((int)a[size_t{0}].i()); });
SB_FN("system.set_lid", [](const Json &a) -> Json { return set_lid((int)a[size_t{0}].i()); });
SB_FN("system.set_timeout", [](const Json &a) -> Json { return set_timeout(a[size_t{0}].s(), (int)a[1].i()); });
SB_FN("system.set_battery_level", [](const Json &a) -> Json { return set_battery_level(a[size_t{0}].s(), (int)a[1].i()); });
SB_FN("system.set_power_adv", [](const Json &a) -> Json { return set_power_adv(a[size_t{0}].s(), a[1].s(), (int)a[2].i()); });
SB_FN("system.perfmode", [](const Json &) -> Json { return perfmode(); });
SB_FN("system.set_perfmode", [](const Json &a) -> Json { return set_perfmode(a[size_t{0}].s()); });
SB_FN("system.gamemode", [](const Json &) -> Json { return gamemode(); });
SB_FN("system.set_gamemode", [](const Json &a) -> Json { return set_gamemode(a[size_t{0}].truthy()); });

} // namespace ds::settings::sb::power
