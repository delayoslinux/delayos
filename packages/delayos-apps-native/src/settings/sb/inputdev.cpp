// Mouse & touchpad via KWin's InputDevice D-Bus API (live) + kcminputrc (persistent).
// Port of apps/settings/sb/inputdev.py.
// KWin reads kcminputrc group [Libinput][<vendor>][<product>][<name>] at start; we set the D-Bus properties for
// immediate effect and write the same keys so they survive a re-login.
// Pointer speed: KWin pointerAcceleration -1..1. Scrolling speed: scrollFactor (the page uses 0.2..3).
#include "inputdev.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>
#include <vector>

namespace ds::settings::sb::inputdev {
namespace {

constexpr const char *IFACE = "org.kde.KWin.InputDevice";

// Python repr(float): shortest round-trip digits, exponent form below 1e-4 or from 1e16
std::string py_float(double x) {
    if (std::isnan(x)) return "nan";
    if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
    char buf[64];
    for (int p = 1; p <= 17; ++p) {
        snprintf(buf, sizeof buf, "%.*e", p - 1, x);
        if (strtod(buf, nullptr) == x) break;
    }
    std::string s = buf;   // [-]d.ddde±XX
    bool neg = s[0] == '-';
    if (neg) s.erase(0, 1);
    auto e = s.find('e');
    int exp10 = atoi(s.c_str() + e + 1);
    std::string digits;
    for (char c : s.substr(0, e)) if (c != '.') digits += c;
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    int decpt = exp10 + 1;
    std::string r;
    if (decpt <= -4 || decpt > 16) {
        r = digits.substr(0, 1);
        if (digits.size() > 1) r += "." + digits.substr(1);
        char eb[16];
        snprintf(eb, sizeof eb, "e%c%02d", exp10 < 0 ? '-' : '+', std::abs(exp10));
        r += eb;
    } else if (decpt <= 0) {
        r = "0." + std::string(-decpt, '0') + digits;
    } else if ((size_t)decpt >= digits.size()) {
        r = digits + std::string(decpt - digits.size(), '0') + ".0";
    } else {
        r = digits.substr(0, decpt) + "." + digits.substr(decpt);
    }
    return neg ? "-" + r : r;
}

// Python str() of a scalar
std::string py_str(const Json &v) {
    switch (v.type()) {
    case Json::Str: return v.s();
    case Json::Bool: return v.b() ? "True" : "False";
    case Json::Null: return "None";
    case Json::Int: return std::to_string(v.i());
    case Json::Num: return py_float(v.d());
    default: return v.dump();
    }
}

// Python float(v); false where Python would raise
bool py_to_float(const Json &v, double &out) {
    if (v.is_num()) { out = v.d(); return true; }
    if (v.type() == Json::Bool) { out = v.b() ? 1.0 : 0.0; return true; }
    if (v.is_str()) {
        std::string s = strip(v.s());
        char *end = nullptr;
        out = strtod(s.c_str(), &end);
        return !s.empty() && end && *end == 0;
    }
    return false;
}

// Python round(x, 3): glibc's %.3f is correctly rounded from the exact binary value, as CPython's dtoa is
double round3(double x) {
    char buf[512];
    snprintf(buf, sizeof buf, "%.3f", x);
    return strtod(buf, nullptr);
}

Json get(const std::string &path, const std::string &prop) {
    std::string o = out({"busctl", "--user", "get-property", "org.kde.KWin", path, IFACE, prop});
    // e.g. 'b true', 'd 0.2', 's "name"', 'u 1133'
    auto sp = o.find(' ');
    if (sp == std::string::npos) return nullptr;
    std::string t = o.substr(0, sp), v = o.substr(sp + 1);
    if (t == "b") return v == "true";
    if (t == "d") return strtod(v.c_str(), nullptr);
    if (t == "u" || t == "t") return Json((unsigned long long)strtoull(v.c_str(), nullptr, 10));
    if (t == "i" || t == "x") return Json((long long)strtoll(v.c_str(), nullptr, 10));
    if (t == "s") {   // v.strip('"')
        size_t a = v.find_first_not_of('"'), b = v.find_last_not_of('"');
        return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
    }
    return v;
}

void set(const std::string &path, const std::string &prop, const std::string &typ, const Json &val) {
    std::string s = typ == "b" ? (val.truthy() ? "true" : "false") : py_str(val);
    sh({"busctl", "--user", "set-property", "org.kde.KWin", path, IFACE, prop, typ, s});
}

// Every property of one device in one busctl call (Properties.GetAll), or null when that fails.
Json all(const std::string &path) {
    Run r = sh({"busctl", "--user", "--json=short", "call", "org.kde.KWin", path, "org.freedesktop.DBus.Properties",
                "GetAll", "s", IFACE}, 10);
    if (r.rc != 0) return nullptr;
    bool ok = false;
    Json j = Json::parse(r.out, &ok);
    if (!ok) return nullptr;
    const Json &d = j["data"];
    if (!d.is_arr() || d.size() < 1 || !d[size_t{0}].is_obj()) return nullptr;
    Json res = Json::obj();
    for (auto &[k, v] : d[size_t{0}].fields()) {
        if (!v.is_obj() || !v.has("data")) return nullptr;   // Python: KeyError → None
        res.set(k, v["data"]);
    }
    return res;
}

struct Dev {
    std::string path, sys, name;
    Json props;          // GetAll answer or null
    Json vendor, product;
    bool touchpad = false;
};

// A property of a device: from its GetAll answer, else one busctl call for it.
Json val(const Dev &d, const std::string &prop) {
    if (d.props.is_obj() && d.props.has(prop)) return d.props[prop];
    return get(d.path, prop);
}

// re.findall(r'"([^"]+)"', o)
std::vector<std::string> quoted(const std::string &o) {
    std::vector<std::string> v;
    size_t i = o.find('"');
    while (i != std::string::npos) {
        size_t j = o.find('"', i + 1);
        if (j == std::string::npos) break;
        if (j > i + 1) { v.push_back(o.substr(i + 1, j - i - 1)); i = o.find('"', j + 1); }
        else i = j;   // "": the closing quote may open the next match
    }
    return v;
}

std::vector<Dev> devices() {
    // One GetAll per device, side by side (a PC has 10 to 20 input devices). It was one busctl process per
    // property: "pointer" for every device, then name, vendor, product, touchpad and four settings per pointer.
    std::string o = out({"busctl", "--user", "get-property", "org.kde.KWin", "/org/kde/KWin/InputDevice",
                         "org.kde.KWin.InputDeviceManager", "devicesSysNames"});
    std::vector<std::string> names = quoted(o);
    std::vector<Json> alls(names.size());
    std::vector<std::function<void()>> calls;
    for (size_t i = 0; i < names.size(); ++i)
        calls.push_back([&, i] { alls[i] = all("/org/kde/KWin/InputDevice/" + names[i]); });
    // performance: GetAll per device, all at once; per-property calls were dozens of processes
    parallel(calls);
    std::vector<Dev> devs;
    for (size_t i = 0; i < names.size(); ++i) {
        Dev d;
        d.path = "/org/kde/KWin/InputDevice/" + names[i];
        d.props = std::move(alls[i]);
        if (!val(d, "pointer").truthy()) continue;
        d.sys = names[i];
        Json nm = val(d, "name");
        d.name = nm.truthy() ? py_str(nm) : names[i];
        Json v = val(d, "vendor"), p = val(d, "product");
        d.vendor = v.truthy() ? v : Json(0);
        d.product = p.truthy() ? p : Json(0);
        d.touchpad = val(d, "touchpad").truthy();
        devs.push_back(std::move(d));
    }
    return devs;
}

std::vector<std::string> group(const Dev &d) { return {"Libinput", py_str(d.vendor), py_str(d.product), d.name}; }

Json or_default(const Json &v, double def) { return v.truthy() ? v : Json(def); }

// prop -> (dbus type, kcminputrc key)
struct Key { const char *prop, *typ, *key; };
constexpr Key KEYS[] = {
    {"leftHanded", "b", "LeftHanded"},
    {"pointerAcceleration", "d", "PointerAcceleration"},
    {"naturalScroll", "b", "NaturalScroll"},
    {"scrollFactor", "d", "ScrollFactor"},
    {"tapToClick", "b", "TapToClick"},
    {"middleEmulation", "b", "MiddleButtonEmulation"},
    {"disableWhileTyping", "b", "DisableWhileTyping"},
};

bool any(const std::vector<const Dev *> &v, const char *prop) {
    for (auto *d : v)
        if (val(*d, prop).truthy()) return true;
    return false;
}

} // namespace

Json state() {
    auto devs = devices();
    std::vector<const Dev *> mice, pads;
    for (auto &d : devs) (d.touchpad ? pads : mice).push_back(&d);
    Json res = Json::obj({{"hasMouse", !mice.empty()}, {"hasTouchpad", !pads.empty()}});
    if (!mice.empty()) {
        const Dev &d = *mice[0];
        res.set("mouse", Json::obj({
            {"leftHanded", val(d, "leftHanded").truthy()},
            {"accel", or_default(val(d, "pointerAcceleration"), 0.0)},
            {"natural", val(d, "naturalScroll").truthy()},
            {"scroll", or_default(val(d, "scrollFactor"), 1.0)},
            // 게이밍(원시 입력): libinput's flat profile = the pointer moves exactly as far as the mouse reports
            // (the speed slider still scales it), no acceleration curve
            {"flat", val(d, "pointerAccelerationProfileFlat").truthy()},
            {"flatSupported", any(mice, "supportsPointerAccelerationProfileFlat")},
            // left + right pressed together = middle click (mice without a wheel button)
            {"middle", val(d, "middleEmulation").truthy()},
            {"middleSupported", any(mice, "supportsMiddleEmulation")},
        }));
    }
    if (!pads.empty()) {
        const Dev &d = *pads[0];
        res.set("touchpad", Json::obj({
            {"tap", val(d, "tapToClick").truthy()},
            {"accel", or_default(val(d, "pointerAcceleration"), 0.0)},
            {"natural", val(d, "naturalScroll").truthy()},
            {"scroll", or_default(val(d, "scrollFactor"), 1.0)},
            {"dwt", val(d, "disableWhileTyping").truthy()},
            {"dwtSupported", any(pads, "supportsDisableWhileTyping")},
        }));
    }
    return res;
}

// Live (D-Bus) and in kcminputrc, so it stays after a re-login.
Json set_prop(bool touchpad, const std::string &prop, const Json &value) {
    const Key *k = nullptr;
    for (auto &x : KEYS)
        if (prop == x.prop) k = &x;
    if (!k) return err("'" + prop + "'");   // Python: KeyError, reported by the bridge as {error}
    std::string typ = k->typ, stored;
    if (typ == "b") {
        stored = value.truthy() ? "true" : "false";
    } else {
        double f;
        if (!py_to_float(value, f)) return err("could not convert value to float");
        stored = py_float(round3(f));
    }
    for (auto &d : devices()) {
        if (d.touchpad != touchpad) continue;
        set(d.path, prop, typ, value);
        kwrite("kcminputrc", group(d), k->key, stored);
    }
    return Json::obj({{"ok", true}});
}

// Flat ("게이밍(원시 입력)") or adaptive acceleration for every mouse that offers both (not touchpads). KWin writes
// the choice to kcminputrc itself (PointerAccelerationProfile), so it stays after a re-login.
// Game mode (delay-gamemode) switches adaptive mice to flat while it is on and back when it ends; a choice made
// here meanwhile wins: its "flat=" lines go from game mode's state file, so ending game mode does not undo it.
Json set_flat(bool on) {
    bool ok = false;
    for (auto &d : devices()) {
        if (d.touchpad || !val(d, "supportsPointerAccelerationProfileFlat").truthy()) continue;
        set(d.path, "pointerAccelerationProfileFlat", "b", on);
        ok = true;
    }
    std::string st = runtime_dir() + "/delay-gaming", text;
    if (read_file(st, text)) {
        std::string keep;
        size_t i = 0;
        while (i < text.size()) {
            size_t j = text.find('\n', i);
            size_t e = j == std::string::npos ? text.size() : j + 1;
            if (text.compare(i, 5, "flat=") != 0) keep.append(text, i, e - i);
            i = e;
        }
        if (keep != text) write_file(st, keep);
    }
    return Json::obj({{"ok", ok}});
}

SB_FN("inputdev.state", [](const Json &) -> Json { return state(); });
SB_FN("inputdev.set_prop", [](const Json &a) -> Json { return set_prop(a[size_t{0}].truthy(), a[1].s(), a[2]); });
SB_FN("inputdev.set_flat", [](const Json &a) -> Json { return set_flat(a[size_t{0}].truthy()); });

} // namespace ds::settings::sb::inputdev
