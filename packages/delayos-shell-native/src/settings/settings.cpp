// 하는 일: settings.h 구현. 파일 감시(fswatch)로만 깨어나요: 설정 파일이 바뀔 때 그 부분만 다시 읽고
//          theme::changed 를 한 번 내보내요 (바, 팝업, 바탕 화면이 글자·색을 새로 만들어요).
#include "settings/settings.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/log.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "settings/fswatch.h"
#include "ui/theme.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <sys/stat.h>
#if __has_include("core/module.h")
#include "core/module.h"
#define DS_S1_HOOKS 1
#endif

namespace ds::settings {
Signal<> desktop_changed;

namespace {
std::string g_font, g_icons, g_lang_chain, g_tier_sig;

std::string home() { const char *h = getenv("HOME"); return h ? h : ""; }

// first word of kdeglobals [General] font ("Inter,10,-1,5,400,0,0,0,0,0,0,0,0,0,0,1")
std::string font_family() {
    std::string f = config::get("kdeglobals", "General", "font");
    size_t c = f.find(',');
    return c == std::string::npos ? f : f.substr(0, c);
}

// the UI language chain: plasma-localerc [Translations] LANGUAGE (written by delay-setlang for this
// user), else /etc/locale.conf. Applied to the environment, then gettext looks again.
bool apply_language() {
    // the user's own file only: the /etc/xdg default (LANGUAGE=en_US on the image) must not override
    // the session's LANG / LANGUAGE, which startplasma already took from the full cascade
    std::string user = config_dir() + "/plasma-localerc";
    config::forget(user);
    std::string chain = config::get(user, "Translations", "LANGUAGE");
    std::string sys = config::get("/etc/locale.conf", "", "LANG");
    static bool first = true;
    if (!first && chain == g_lang_chain) return false;
    std::string before = i18n::lang();
    if (!chain.empty()) setenv("LANGUAGE", chain.c_str(), 1);
    else if (!first) unsetenv("LANGUAGE");   // chain removed: LANG decides (the session's own env stays at start)
    first = false;
    g_lang_chain = chain;
    // gettext ignores LANGUAGE under the C locale: keep a real one
    const char *lang = getenv("LANG");
    if ((!lang || !*lang || !strcmp(lang, "C") || !strcmp(lang, "POSIX")) && !sys.empty()) setenv("LANG", sys.c_str(), 1);
    i18n::reload();
    return before != i18n::lang();
}

void on_kdeglobals() {
    config::forget("kdeglobals");
    theme::reload();
    std::string f = font_family(), ic = config::get("kdeglobals", "Icons", "Theme");
    if (!f.empty() && f != g_font) { g_font = f; text::set_family(f.c_str()); }
    if (ic != g_icons) { g_icons = ic; icon::reset(); }
    theme::changed.emit();
}

const char *kModes[] = {"performance", "balanced", "saver", "normal", "gaming", "minimal"};

// PS-01: only the known modes; anything else is ignored
void set_perf(std::string_view m) {
    bool ok = false;
    for (auto k : kModes) ok |= m == k;
    if (!ok || m == theme::get().perf_mode) return;
#ifdef DS_S1_HOOKS
    theme::set_perf_mode(m);
#endif
    LOGD("perf mode %.*s", int(m.size()), m.data());
    theme::changed.emit();
}

void on_perf_file() {
    std::string m = read_mode(config_dir() + "/delayos/PerfMode.qml");
    set_perf(m.empty() ? "balanced" : m);
}

void on_tier() {
    std::string sig = read_mode("/run/delay/HwTier.qml");
    struct stat st;
    sig += stat("/run/delay/SoftwareRender.qml", &st) == 0 ? "+sw" : "";
    if (sig == g_tier_sig) return;
    g_tier_sig = sig;
    theme::reload();
    theme::changed.emit();
}
} // namespace

std::string config_dir() {
    const char *x = getenv("XDG_CONFIG_HOME");
    return x && *x ? x : home() + "/.config";
}

std::string read_mode(const std::string &file) {
    // `mode: "x"` (PerfMode.qml) or `tier: "x"` (HwTier.qml): the first quoted value after a colon
    FILE *f = fopen(file.c_str(), "re");
    if (!f) return {};
    char buf[512];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    const char *p = strstr(buf, "property string");
    p = p ? strchr(p, ':') : nullptr;
    if (!p || !(p = strchr(p, '"'))) return {};
    const char *e = strchr(++p, '"');
    return e ? std::string(p, e) : std::string();
}

long mem_total_kb() {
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
    const auto &t = theme::get();
    return mem_total_kb() < 3100000 || t.tier == "potato" || t.perf_mode == "saver" || t.perf_mode == "minimal";
}

bool big_memory() {
    const auto &t = theme::get();
    return mem_total_kb() >= 7600000 && t.tier != "low" && t.tier != "potato";
}

bool live_session() {
    static int live = -1;
    if (live < 0) { struct stat st; live = stat("/run/archiso", &st) == 0; }
    return live;
}

void start() {
    static bool started;
    if (started) return;
    started = true;
    g_font = font_family();
    g_icons = config::get("kdeglobals", "Icons", "Theme");
    if (apply_language()) theme::changed.emit();
    g_tier_sig = read_mode("/run/delay/HwTier.qml");
    { struct stat st; g_tier_sig += stat("/run/delay/SoftwareRender.qml", &st) == 0 ? "+sw" : ""; }
    on_perf_file();   // PS-02

    std::string cfg = config_dir();
    fswatch::add(cfg, "kdeglobals", on_kdeglobals);
    fswatch::add(cfg, "plasma-localerc", [] { if (apply_language()) theme::changed.emit(); });
    fswatch::add(cfg, "delayosrc", [] { config::forget("delayosrc"); desktop_changed.emit(); });
    fswatch::add(cfg + "/delayos", "PerfMode.qml", on_perf_file);
    fswatch::add("/run/delay", "", on_tier, 100);
    // PS-01: delay-perfmode / the Control Center say `delay-shell query perfmode <mode>`
    bus::on_query("perfmode", [](std::string_view m) { set_perf(m); });
}

#ifdef DS_S1_HOOKS
static init::Reg reg(0, start);
#endif
}
