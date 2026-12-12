// 하는 일: 배터리/AC (UPower DisplayDevice) 와 화면 밝기 (PowerDevil org.kde.ScreenBrightness) 상태 (state.h).
//          CC-23, CC-33, SA-11, SA-14. 신호로만 갱신해요.
#include "bus/bus.h"
#include "session/kit.h"
#include "tray/state.h"
#include <cmath>
#include <cstring>

namespace ds::s3::st {
namespace {
constexpr const char *UP = "org.freedesktop.UPower", *UPP = "/org/freedesktop/UPower",
                     *DD = "/org/freedesktop/UPower/devices/DisplayDevice", *UPD = "org.freedesktop.UPower.Device";
constexpr const char *SB = "org.kde.ScreenBrightness", *SBP = "/org/kde/ScreenBrightness";
Bat g_bat;
Bright g_br;
bool g_present = false;
uint32_t g_type = 0;
double g_pct = 0;

void bat_apply(const char *k, sd_bus_message *m) {
    if (!strcmp(k, "IsPresent")) var_bool(m, g_present);
    else if (!strcmp(k, "Type")) var_u32(m, g_type);
    else if (!strcmp(k, "Percentage")) var_double(m, g_pct);
    else if (!strcmp(k, "State")) var_u32(m, g_bat.state);
}
void bat_publish() {
    Bat b = g_bat;
    b.present = g_present && g_type == 2;   // 2 = battery (a UPS or mouse is not "the" battery)
    b.pct = int(std::lround(g_pct));
    bool ch = b.present != g_bat.present || b.pct != g_bat.pct || b.ac != g_bat.ac || b.state != g_bat.state;
    g_bat = b;
    if (ch) bat_changed.emit();
}
void bat_scan() {
    sd_bus *b = bus::system();
    get_all(b, UP, DD, UPD, bat_apply, [](bool) { bat_publish(); });
    get_prop(b, UP, UPP, UP, "OnBattery", [](sd_bus_message *m) {
        bool on = false;
        if (m && var_bool(m, on)) { g_bat.ac = !on; bat_changed.emit(); }
    });
}

// ---- brightness: the first display PowerDevil lists (CC-23)
void br_read() {
    if (g_br.path.empty()) { if (g_br.avail) { g_br.avail = false; bright_changed.emit(); } return; }
    std::string p = g_br.path;
    get_all(bus::session(), SB, p.c_str(), "org.kde.ScreenBrightness.Display", [](const char *k, sd_bus_message *m) {
        int32_t v;
        if (!strcmp(k, "Brightness") && var_i32(m, v)) g_br.val = v;
        else if (!strcmp(k, "MaxBrightness") && var_i32(m, v)) g_br.max = v > 0 ? v : 1;
    }, [](bool ok) {
        g_br.avail = ok && g_br.max > 0;
        bright_changed.emit();
    });
}
void br_scan() {
    get_prop(bus::session(), SB, SBP, SB, "DisplaysDBusNames", [](sd_bus_message *m) {
        std::vector<std::string> names;
        if (m) var_strv(m, names);
        g_br.path = names.empty() ? "" : std::string(SBP) + "/" + names[0];
        br_read();
    });
}
}

void start_power() {
    sd_bus *b = bus::system();
    if (b) {
        on_props(b, UP, DD, UPD, [](const char *, sd_bus_message *m) { each_dict(m, bat_apply); bat_publish(); });
        on_props(b, UP, UPP, UP, [](const char *, sd_bus_message *m) {
            each_dict(m, [](const char *k, sd_bus_message *m) {
                bool on;
                if (!strcmp(k, "OnBattery") && var_bool(m, on)) { g_bat.ac = !on; bat_changed.emit(); }
            });
        });
        bat_scan();
    }
    sd_bus *s = bus::session();
    if (s) {
        sd_bus_match_signal_async(s, nullptr, SB, SBP, SB, "BrightnessChanged", [](sd_bus_message *m, void *, sd_bus_error *) {
            const char *name = nullptr;
            int32_t v = 0;
            if (sd_bus_message_read(m, "si", &name, &v) < 0 || !name) return 0;
            if (g_br.path.size() > strlen(SBP) + 1 && g_br.path.compare(strlen(SBP) + 1, std::string::npos, name) == 0) {
                g_br.val = v;
                bright_changed.emit();
            }
            return 0;
        }, nullptr, nullptr);
        for (const char *sig : {"DisplayAdded", "DisplayRemoved"})
            sd_bus_match_signal_async(s, nullptr, SB, SBP, SB, sig, [](sd_bus_message *, void *, sd_bus_error *) { br_scan(); return 0; }, nullptr, nullptr);
        on_props(s, SB, "/org/kde/ScreenBrightness/*", "org.kde.ScreenBrightness.Display", [](const char *path, sd_bus_message *m) {
            if (g_br.path != path) return;
            each_dict(m, [](const char *k, sd_bus_message *m) {
                int32_t v;
                if (!strcmp(k, "MaxBrightness") && var_i32(m, v)) g_br.max = v > 0 ? v : 1;
                else if (!strcmp(k, "Brightness") && var_i32(m, v)) g_br.val = v;
            });
            bright_changed.emit();
        });
        br_scan();
    }
}

const Bat &bat() { return g_bat; }
const Bright &bright() { return g_br; }

void bright_set(int v) {
    if (!g_br.avail) return;
    if (v < 1) v = 1;
    if (v > g_br.max) v = g_br.max;
    g_br.val = v;
    std::string p = g_br.path;
    // flags 1 = SuppressIndicator: the Control Center slider is its own indicator (no OSD on top)
    call(bus::session(), SB, p.c_str(), "org.kde.ScreenBrightness.Display", "SetBrightness",
         [v](sd_bus_message *m) { sd_bus_message_append(m, "iu", v, 1u); }, [](sd_bus_message *) {});
}
}
