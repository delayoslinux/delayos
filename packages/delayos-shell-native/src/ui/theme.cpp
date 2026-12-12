// 하는 일: theme.h 구현. 부팅 때 delay-hwtier 가 쓴 /run/delay/HwTier.qml 에서 tier 를 읽어요.
#include "ui/theme.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace ds::theme {
Signal<> changed;
static T g;
static bool loaded;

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

void reload() {
    struct stat st;
    g.software_render = stat("/run/delay/SoftwareRender.qml", &st) == 0;
    std::string t = grep_value("/run/delay/HwTier.qml", "tier");
    g.tier = t.empty() ? "high" : t;
    const char *home = getenv("HOME");
    if (home) {
        std::string kg = std::string(home) + "/.config/kdeglobals";
        std::string speed = grep_value(kg.c_str(), "AnimationDurationFactor");
        g.motion = speed.empty() ? 1.f : float(atof(speed.c_str()));
    }
    if (g.tier == "potato") g.motion = 0;
    loaded = true;
}
const T &get() { if (!loaded) reload(); return g; }
}
