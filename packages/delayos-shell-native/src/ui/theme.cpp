// 하는 일: theme.h 구현. 부팅 때 delay-hwtier 가 쓴 /run/delay/HwTier.qml 에서 tier 를 읽고,
//          kdeglobals 에서 밝은/어두운 색 구성, 강조색, 움직임 속도를 읽어요.
#include "ui/theme.h"
#include "core/config.h"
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
    // TH-03: colour scheme (DelayDark / DelayLight / …) and accent "r,g,b"
    std::string scheme = config::get("kdeglobals", "General", "ColorScheme", "DelayDark");
    g.dark = scheme.find("Light") == std::string::npos && scheme.find("light") == std::string::npos;
    std::string acc = config::get("kdeglobals", "General", "AccentColor");
    int r, gg, b;
    if (sscanf(acc.c_str(), "%d,%d,%d", &r, &gg, &b) == 3)
        g.accent = Color::rgb(uint32_t((r & 255) << 16 | (gg & 255) << 8 | (b & 255)));
    else g.accent = Color::rgb(0x4D6BFE);
    derive_motion();
    loaded = true;
}

void set_perf_mode(std::string_view m) {
    if (!loaded) reload();
    g.perf_mode.assign(m);
    derive_motion();
}

const T &get() { if (!loaded) reload(); return g; }
}
