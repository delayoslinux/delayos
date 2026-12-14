// 하는 일: 전역 단축키 (GS). 예전 셸에서 plasmashell 이 kglobalaccel 에 걸어 둔 동작
//          ("activate application launcher" = Meta/Alt+F1/Ctrl+Esc, 위젯마다 "activate widget <id>" = Meta+S/A/V/X)
//          을 네이티브 셸이 같은 이름으로 이어받아요. 키는 사용자가 바꾼 그대로 (kglobalshortcutsrc) 쓰여요.
//          또 /PlasmaShell activateLauncherMenu (delay-shell-activate start) 도 받아요.
//          Meta+Q/R/N/. 은 .desktop 단축키가 delay-shell 명령을 불러서 여기 없이도 돼요.
// 부르는 곳: 정적 등록 (init 단계 1). D-Bus 호출은 모두 비동기예요.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bus/bus.h"
#include "core/log.h"
#include "core/module.h"
#include "ui/popup.h"

namespace ds {
namespace {
constexpr const char *kComp = "plasmashell";
constexpr const char *kLauncher = "activate application launcher";

struct Action { std::string name; std::string popup; };
std::vector<Action> g_actions;

std::string config_dir() {
    const char *x = getenv("XDG_CONFIG_HOME");
    if (x && *x) return x;
    const char *h = getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.config";
}

// applet id → plugin from the panel layout: "[Containments][N][Applets][ID]" followed by "plugin=org.delayos.X"
void read_widgets() {
    FILE *f = fopen((config_dir() + "/plasma-org.kde.plasma.desktop-appletsrc").c_str(), "re");
    if (!f) return;
    char line[512];
    std::string id;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '[') {
            id.clear();
            const char *a = strstr(line, "][Applets][");
            if (!a) continue;
            a += 11;
            const char *e = strchr(a, ']');
            if (e && e[1] == '\n' && e > a) id.assign(a, size_t(e - a));
            continue;
        }
        if (id.empty() || strncmp(line, "plugin=org.delayos.", 19)) continue;
        std::string p(line + 19);
        while (!p.empty() && (p.back() == '\n' || p.back() == '\r')) p.pop_back();
        // the popups the native shell has under the same names (dock/status are bar parts, not popups)
        static const char *const kPopups[] = {"commandbar", "controlcenter", "clipboard", "winx", "calendar", "allapps", "start"};
        for (const char *k : kPopups)
            if (p == k) { g_actions.push_back({"activate widget " + id, p}); break; }
        id.clear();
    }
    fclose(f);
}

int on_pressed(sd_bus_message *m, void *, sd_bus_error *) {
    const char *comp = nullptr, *name = nullptr;
    int64_t ts = 0;
    if (sd_bus_message_read(m, "ssx", &comp, &name, &ts) < 0 || !comp || strcmp(comp, kComp)) return 0;
    for (auto &a : g_actions)
        if (a.name == name) { popups::toggle(a.popup); break; }
    return 0;
}

int on_launcher(sd_bus_message *m, void *, sd_bus_error *) {
    popups::toggle("start");
    return sd_bus_reply_method_return(m, "");
}
const sd_bus_vtable kShellVt[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("activateLauncherMenu", "", "", on_launcher, 0),
    SD_BUS_VTABLE_END,
};

// doRegister + setShortcut(SetPresent): kglobalaccel keeps the stored keys and marks the action present.
// `keys` are only used if the action was never stored (a fresh profile).
void claim(sd_bus *b, const std::string &name, const std::vector<int32_t> &keys) {
    for (int step = 0; step < 2; step++) {
        sd_bus_message *m = nullptr;
        if (sd_bus_message_new_method_call(b, &m, "org.kde.kglobalaccel", "/kglobalaccel", "org.kde.KGlobalAccel",
                                           step ? "setShortcut" : "doRegister") < 0) return;
        sd_bus_message_append(m, "as", 4, kComp, name.c_str(), kComp, name.c_str());
        if (step) {
            sd_bus_message_append_array(m, 'i', keys.data(), keys.size() * sizeof(int32_t));
            sd_bus_message_append(m, "u", 2u);   // SetPresent
        }
        sd_bus_call_async(b, nullptr, m, nullptr, nullptr, 0);
        sd_bus_message_unref(m);
    }
}

void start() {
    sd_bus *b = bus::session();
    if (!b) return;
    // the native shell owns org.kde.plasmashell (media/osd.cpp); the launcher method lives at /PlasmaShell
    sd_bus_add_object_vtable(b, nullptr, "/PlasmaShell", "org.kde.PlasmaShell", kShellVt, nullptr);
    sd_bus_match_signal(b, nullptr, "org.kde.kglobalaccel", "/component/plasmashell", "org.kde.kglobalaccel.Component",
                        "globalShortcutPressed", on_pressed, nullptr);
    g_actions.push_back({kLauncher, "start"});
    read_widgets();
    // Qt key codes: Meta (alone), Alt+F1, Ctrl+Esc
    claim(b, kLauncher, {0x01000022, 0x08000000 | 0x01000030, 0x04000000 | 0x01000000});
    for (size_t i = 1; i < g_actions.size(); i++) claim(b, g_actions[i].name, {});
    // a profile the QML panel never ran in (fresh install with the native shell) has no widgets, so Meta+S/A/V/X
    // were never claimed and did nothing (global retest M2): our own actions with the Windows keys
    static const struct { const char *popup; int32_t key; } kOwn[] = {
        {"commandbar", 0x53}, {"controlcenter", 0x41}, {"clipboard", 0x56}, {"winx", 0x58}};
    for (auto &o : kOwn) {
        bool have = false;
        for (auto &a : g_actions) if (a.popup == o.popup) have = true;
        if (have) continue;
        g_actions.push_back({std::string("delayos ") + o.popup, o.popup});
        claim(b, g_actions.back().name, {0x10000000 | o.key});   // Meta+key
    }
    LOGD("shortcuts: %zu plasmashell actions claimed", g_actions.size());
}

init::Reg g_reg{1, start};
}
}
