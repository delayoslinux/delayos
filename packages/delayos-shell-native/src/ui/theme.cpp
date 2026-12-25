// 하는 일: theme.h 구현. 부팅 때 delay-hwtier 가 쓴 /run/delay/HwTier.qml 에서 tier 를 읽고,
//          kdeglobals 에서 밝은/어두운 색 구성, 강조색, 움직임 속도를 읽어요.
#include "ui/theme.h"
#include "core/config.h"
#include "core/launch.h"
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace ds::theme {
Signal<> changed;
static T g;
static bool loaded;
static float g_factor = .25f;   // kdeglobals AnimationDurationFactor (DelayOS default 0.25)

static std::string grep_value(const char *file, const char *key) {
    FILE *f = fopen(file, "re");
    if (!f) return {};
    char line[256];
    std::string out;
    size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) {
        char *p = strstr(line, key);
        if (!p) continue;
        p += kl;
        while (*p == ' ' || *p == ':' || *p == '=' || *p == '"' || *p == '\'') p++;
        char *e = p;
        while (*e && *e != '"' && *e != '\'' && *e != '\n' && *e != ';' && *e != ' ') e++;
        out.assign(p, e);
        break;
    }
    fclose(f);
    return out;
}

// B-51: motion = min(2, factor * 4), factor 0 = no animation; potato, game and minimal modes = none
static void derive_motion() {
    g.motion = g_factor <= 0 ? 0.f : std::min(2.f, g_factor * 4);
    if (g.tier == "potato" || g.perf_mode == "gaming" || g.perf_mode == "minimal") g.motion = 0;
}

void reload() {
    struct stat st;
    g.software_render = stat("/run/delay/SoftwareRender.qml", &st) == 0;
    std::string t = grep_value("/run/delay/HwTier.qml", "tier");
    g.tier = t.empty() ? "high" : t;
    config::forget("kdeglobals");
    std::string speed = config::get("kdeglobals", "KDE", "AnimationDurationFactor");
    g_factor = speed.empty() ? .25f : float(atof(speed.c_str()));
    // PW-10: dark or light from the application palette (kdeglobals [Colors:Window] BackgroundNormal lightness),
    // the scheme name when the palette has no colours
    bool was_dark = g.dark;
    int r, gg, b;
    std::string win = config::get("kdeglobals", "Colors:Window", "BackgroundNormal");
    if (sscanf(win.c_str(), "%d,%d,%d", &r, &gg, &b) == 3) {
        int mx = std::max({r, gg, b}), mn = std::min({r, gg, b});
        g.dark = (mx + mn) / 2.f / 255.f < .5f;
    } else {
        std::string scheme = config::get("kdeglobals", "General", "ColorScheme", "DelayDark");
        g.dark = scheme.find("Light") == std::string::npos && scheme.find("light") == std::string::npos;
    }
    // TH-03 / SA-27, the order of the Python apps (syskit read_accent) and the Qt palette:
    // the accent picked in Settings (delayosrc [Appearance] Accent "#RRGGBB"), then the user's own kdeglobals
    // AccentColor, then the palette highlight every Qt app and the QML shell draw ([Colors:Selection]
    // BackgroundNormal), then the system AccentColor (/etc/xdg), then #4D6BFE
    const char *xch = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    std::string ucfg = xch && *xch ? std::string(xch) : std::string(home ? home : "") + "/.config";
    config::forget("delayosrc");
    std::string pick = config::get("delayosrc", "Appearance", "Accent");
    unsigned hex = 0;
    if (pick.size() == 7 && pick[0] == '#' && sscanf(pick.c_str() + 1, "%6x", &hex) == 1) g.accent = Color::rgb(hex);
    else {
        // reload() invalidated kdeglobals above. The absolute key uses the same cached file.
        std::string acc = config::get(ucfg + "/kdeglobals", "General", "AccentColor");
        if (acc.empty()) acc = config::get("kdeglobals", "Colors:Selection", "BackgroundNormal");
        if (acc.empty()) acc = config::get("kdeglobals", "General", "AccentColor");
        if (sscanf(acc.c_str(), "%d,%d,%d", &r, &gg, &b) == 3)
            g.accent = Color::rgb(uint32_t((r & 255) << 16 | (gg & 255) << 8 | (b & 255)));
        else g.accent = Color::rgb(0x4D6BFE);
    }
    // TH-19: the colour scheme flipped while running: glass theme + window frame follow (unless another style)
    if (loaded && was_dark != g.dark && !app_mode) launch::run({"delay-shell-layout", "sync-look"});
    derive_motion();
    loaded = true;
}

bool app_mode = false;

void set_perf_mode(std::string_view m) {
    if (!loaded) reload();
    g.perf_mode.assign(m);
    derive_motion();
}

const T &get() { if (!loaded) reload(); return g; }
}

namespace ds::theme {
Color T::textOnAccent() const {
    auto lin = [](uint8_t c) { float v = c / 255.f; return v <= .03928f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
    float L = .2126f * lin(accent.r) + .7152f * lin(accent.g) + .0722f * lin(accent.b);
    return L > .198f ? Color::rgb(0x14161C) : Color::rgb(0xFFFFFF);
}

static long mem_total_kb() {
    static long kb = -1;
    if (kb >= 0) return kb;
    kb = 0;
    if (FILE *f = fopen("/proc/meminfo", "re")) {
        char line[128];
        while (fgets(line, sizeof line, f)) if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) break;
        fclose(f);
    }
    return kb;
}
bool low_memory() {
    const T &t = get();
    return mem_total_kb() < 3100000 || t.tier == "potato" || t.perf_mode == "saver" || t.perf_mode == "minimal";
}
bool big_memory() {
    const T &t = get();
    return mem_total_kb() >= 7600000 && t.tier != "low" && t.tier != "potato";
}

void light_edge(Canvas &c, float x, float y, float w, float inset, float lit, int out) {
    const T &t = get();
    float peak = (t.dark ? .45f : .35f) + ((.95f - (t.dark ? .45f : .35f)) * lit);
    float len = w - 2 * inset;
    if (len <= 0) return;
    // one device pixel per step: an even gradient at every scale without a per-frame allocation
    int steps = std::max(8, int(len * c.scale() / 4));
    auto line = [&](float yy, float hh, float a0) {
        for (int i = 0; i < steps; i++) {
            float u = (i + .5f) / float(steps);
            float a = a0 * (1 - std::fabs(u * 2 - 1));
            c.fill(Rect{x + inset + len * float(i) / float(steps), yy, len / float(steps) + .5f, hh}, t.accent.with_alpha(a));
        }
    };
    line(y - .5f, 1, peak);
    if (lit > 0) {   // glow: three soft lines 3 / 7 / 12 px out, alpha .30 / .15 / .07, widths 3 / 4 / 4
        const float off[3] = {3, 7, 12}, wid[3] = {3, 4, 4}, al[3] = {.30f, .15f, .07f};
        for (int k = 0; k < 3; k++) {
            float yy = out < 0 ? y - off[k] - wid[k] / 2 : y + off[k] - wid[k] / 2;
            line(yy, wid[k], al[k] * lit);
        }
    }
}

void paint_popup(Canvas &c, float w, float h, float radius) {
    const T &t = get();
    Rect all{0, 0, w, h};
    c.round(all, radius, t.glassDark());
    c.border(all, radius, 1, t.rim());
    light_edge(c, 0, .5f, w, radius * .8f);
}

void focus_ring(Canvas &c, const Rect &r, float radius, float settle) {
    const T &t = get();
    float grow = .05f * (1 - std::clamp(settle, 0.f, 1.f));
    Rect o{r.x - 3 - r.w * grow / 2, r.y - 3 - r.h * grow / 2, r.w + 6 + r.w * grow, r.h + 6 + r.h * grow};
    c.border(o, radius + 3, 2, t.accent);
}
} // namespace ds::theme
