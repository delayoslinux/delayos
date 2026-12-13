// Accessibility: KWin effects (zoom, invert, colorblindnesscorrection: kwinrc [Plugins] + load/unload over
// D-Bus, live), pointer size (kcminputrc [Mouse] cursorSize + KGlobalSettings notifyChange), keyboard aids and
// the visible bell (kaccessrc, written with --notify: KWin's sticky/slow/bounce keys plugins watch the file).
// Port of apps/settings/sb/access.py; called by settings/qml/pages/Accessibility.qml (sb.access.*).
#include "access.h"

#include "sound.h"   // py_int_str

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <tuple>

namespace ds::settings::sb::access {
namespace {

const char *const EFFECTS[] = {"zoom", "invert", "colorblindnesscorrection"};

// KWin's invert effect starts switched off at every login (its shortcut turns it on): this entry turns it on
std::string invert_autostart() { return config_home() + "/autostart/delay-invert.desktop"; }

const std::vector<std::string> INVOKE_INVERT = {"busctl", "--user", "call", "org.kde.kglobalaccel", "/component/kwin",
                                                "org.kde.kglobalaccel.Component", "invokeShortcut", "s", "Invert"};

struct Key { const char *page, *group, *key; bool def; };
// page key -> kaccessrc group, key, default (state() lists them in this order)
const Key KEYS[] = {
    {"sticky", "Keyboard", "StickyKeys", false}, {"gestures", "Keyboard", "Gestures", false},
    {"slow", "Keyboard", "SlowKeys", false},     {"bounce", "Keyboard", "BounceKeys", false},
    {"toggle", "Keyboard", "ToggleKeysBeep", false}, {"bell", "Bell", "VisibleBell", false},
};

const int CURSOR_SIZES[] = {24, 32, 48, 64, 96};

bool b(const char *file, const char *group, const char *key, bool def) {
    return lower(kread(file, group, key, def ? "true" : "false")) == "true";
}

// Python int() / float() of a config value; nullopt where Python raises ValueError
std::optional<long long> to_int(const std::string &s) {
    long long v = 0;
    return sound::py_int_str(s, v) ? std::optional<long long>(v) : std::nullopt;
}
std::optional<double> to_float(const std::string &raw) {
    std::string s = strip(raw);
    if (s.empty()) return std::nullopt;
    char *end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    return (end && *end == '\0') ? std::optional<double>(v) : std::nullopt;
}

// isEffectLoaded / loadEffect answer a boolean ("b true"); the others only succeed or fail
bool effects(const std::string &method, const std::string &name) {
    Run r = sh({"busctl", "--user", "call", "org.kde.KWin", "/Effects", "org.kde.kwin.Effects", method, "s", name}, 10);
    if (method == "isEffectLoaded" || method == "loadEffect") return r.rc == 0 && strip(r.out) == "b true";
    return r.rc == 0;
}

// kwinrc is written without --notify: the effect is loaded or unloaded here, in a known order
bool kw(const std::string &file, const std::string &group, const std::string &key, const std::string &value,
        bool notify = true) {
    std::vector<std::string> a{"kwriteconfig6"};
    if (notify) a.push_back("--notify");
    a.insert(a.end(), {"--file", file, "--group", group, "--key", key, value});
    return sh(a, 10).rc == 0;
}

Json set_invert(bool on) {
    const std::string path = invert_autostart();
    // the effect itself stays enabled (KWin's default, so Meta+Ctrl+I keeps working); a freshly loaded
    // effect is not inverting: off = load it anew, on = load it anew and turn it on with its own shortcut action
    if (!on) {
        std::remove(path.c_str());
        effects("unloadEffect", "invert");     // also ends an inversion made with Meta+Ctrl+I
        if (b("kwinrc", "Plugins", "invertEnabled", true)) effects("loadEffect", "invert");
        return ok(!exists(path));
    }
    if (!kw("kwinrc", "Plugins", "invertEnabled", "true", false)) return ok(false);
    effects("unloadEffect", "invert");
    if (!effects("loadEffect", "invert")) return ok(false);
    if (sh(INVOKE_INVERT, 10).rc != 0) return ok(false);
    mkdirs(dirname(path));
    // a failed write is ignored: inverted now; only the next login would start without it
    write_file(path, "[Desktop Entry]\nType=Application\nName=DelayOS colour inversion\n"
                     "Comment=Settings > Accessibility > Colour inversion: turns KWin's invert effect on at login\n"
                     "Exec=sh -c \"sleep 3; " + join(INVOKE_INVERT, " ") + "\"\n"
                     "NoDisplay=true\nX-KDE-autostart-phase=2\n");
    return ok(true);
}

// Python int(x) of a page argument; nullopt for TypeError / ValueError
std::optional<long long> arg_int(const Json &x) {
    switch (x.type()) {
    case Json::Bool: return x.b() ? 1 : 0;
    case Json::Int: return x.i();
    case Json::Num: return std::isfinite(x.d()) ? std::optional<long long>((long long)std::trunc(x.d())) : std::nullopt;
    case Json::Str: return to_int(x.s());
    default: return std::nullopt;
    }
}

} // namespace

Json state() {
    long long mode = to_int(kread("kwinrc", "Effect-colorblindnesscorrection", "Mode", "0")).value_or(0);
    long long cursor = to_int(kread("kcminputrc", "Mouse", "cursorSize", "24")).value_or(24);
    auto f = to_float(kread("kdeglobals", "KDE", "AnimationDurationFactor", "0.25"));
    bool motion = f ? *f > 0 : true;
    Json r = Json::obj({
        // zoom and invert are on by default in KWin (Win+= / Meta+Ctrl+I work without a setting);
        // "invert" here = the screen is inverted from login on (our autostart entry)
        {"zoom", b("kwinrc", "Plugins", "zoomEnabled", true)},
        {"invert", b("kwinrc", "Plugins", "invertEnabled", true) && is_file(invert_autostart())},
        {"filter", b("kwinrc", "Plugins", "colorblindnesscorrectionEnabled", false)},
        {"filterMode", (mode >= 0 && mode <= 2) ? mode : 0},
        {"cursor", cursor},
        {"motion", motion},
        {"orca", have("orca")},
    });
    for (auto &k : KEYS) r.set(k.page, b("kaccessrc", k.group, k.key, k.def));
    return r;
}

Json set_effect(const std::string &name, bool on) {
    bool known = false;
    for (auto *e : EFFECTS) known = known || name == e;
    if (!known) return ok(false);
    if (name == "invert") return set_invert(on);
    if (!kw("kwinrc", "Plugins", name + "Enabled", on ? "true" : "false", false)) return ok(false);
    bool r;
    if (on) {
        r = effects("isEffectLoaded", name) || effects("loadEffect", name);
    } else {
        effects("unloadEffect", name);
        r = !effects("isEffectLoaded", name);
    }
    return ok(r);
}

Json set_filter_mode(int mode) {
    if (mode < 0 || mode > 2 || !kw("kwinrc", "Effect-colorblindnesscorrection", "Mode", std::to_string(mode), false))
        return ok(false);
    if (b("kwinrc", "Plugins", "colorblindnesscorrectionEnabled", false))
        effects("reconfigureEffect", "colorblindnesscorrection");
    return ok(true);
}

Json set_cursor_size(int px) {
    bool known = false;
    for (int s : CURSOR_SIZES) known = known || px == s;
    if (!known || !kw("kcminputrc", "Mouse", "cursorSize", std::to_string(px))) return ok(false);
    // KWin and Plasma load the pointer again on KGlobalSettings' CursorChanged (5), as plasma-apply-cursortheme does
    sh({"busctl", "--user", "emit", "/KGlobalSettings", "org.kde.KGlobalSettings", "notifyChange", "ii", "5", "0"}, 5);
    return ok(true);
}

Json set_key(const std::string &name, bool on) {
    const Key *k = nullptr;
    for (auto &x : KEYS)
        if (name == x.page) k = &x;
    if (!k) return ok(false);
    if (!kw("kaccessrc", k->group, k->key, on ? "true" : "false")) return ok(false);
    sh({"busctl", "--user", "call", "org.kde.KWin", "/KWin", "org.kde.KWin", "reconfigure"}, 10);
    return ok(true);
}

SB_FN("access.state", [](const Json &) -> Json { return state(); });
SB_FN("access.set_effect", [](const Json &a) -> Json { return set_effect(a[size_t{0}].s(), a[1].truthy()); });
SB_FN("access.set_filter_mode", [](const Json &a) -> Json {
    auto m = arg_int(a[size_t{0}]);   // Python int(mode): anything that is no integer -> {ok:false}
    return m && *m >= 0 && *m <= 2 ? set_filter_mode((int)*m) : ok(false);
});
SB_FN("access.set_cursor_size", [](const Json &a) -> Json {
    auto px = arg_int(a[size_t{0}]);
    return px && *px > 0 && *px <= 96 ? set_cursor_size((int)*px) : ok(false);
});
SB_FN("access.set_key", [](const Json &a) -> Json { return set_key(a[size_t{0}].s(), a[1].truthy()); });

} // namespace ds::settings::sb::access
