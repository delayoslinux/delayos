// 하는 일: 가상 데스크톱 목록과 현재 데스크톱 (KWin /VirtualDesktopManager, state.h). CC-30, CC-31.
#include "bus/bus.h"
#include "core/i18n.h"
#include "session/kit.h"
#include "tray/state.h"
#include <cstdio>
#include <cstring>

namespace ds::s3::st {
namespace {
constexpr const char *KW = "org.kde.KWin", *VP = "/VirtualDesktopManager", *VI = "org.kde.KWin.VirtualDesktopManager";
Desktops g_d;

void read_list(sd_bus_message *m) {
    // a(uss): position, id, name — the message is at the variant
    char t;
    const char *c;
    bool in = sd_bus_message_peek_type(m, &t, &c) > 0 && t == 'v';
    if (in) sd_bus_message_enter_container(m, 'v', "a(uss)");
    std::vector<Desk> v;
    if (sd_bus_message_enter_container(m, 'a', "(uss)") > 0) {
        uint32_t pos;
        const char *id, *name;
        while (sd_bus_message_read(m, "(uss)", &pos, &id, &name) > 0) v.push_back({id, name, pos});
        sd_bus_message_exit_container(m);
    }
    if (in) sd_bus_message_exit_container(m);
    g_d.list.swap(v);
}
void scan() {
    get_all(bus::session(), KW, VP, VI, [](const char *k, sd_bus_message *m) {
        if (!strcmp(k, "desktops")) read_list(m);
        else if (!strcmp(k, "current")) var_str(m, g_d.current);
    }, [](bool) { desk_changed.emit(); });
}
}

void start_desktops() {
    sd_bus *s = bus::session();
    if (!s) return;
    sd_bus_match_signal_async(s, nullptr, KW, VP, VI, "currentChanged", [](sd_bus_message *m, void *, sd_bus_error *) {
        const char *id = nullptr;
        if (sd_bus_message_read(m, "s", &id) >= 0 && id) { g_d.current = id; desk_changed.emit(); }
        return 0;
    }, nullptr, nullptr);
    for (const char *sig : {"desktopCreated", "desktopRemoved", "desktopDataChanged", "countChanged"})
        sd_bus_match_signal_async(s, nullptr, KW, VP, VI, sig, [](sd_bus_message *, void *, sd_bus_error *) { scan(); return 0; }, nullptr, nullptr);
    scan();
}

const Desktops &desktops() { return g_d; }

void desk_switch(const std::string &id) {
    call(bus::session(), KW, VP, "org.freedesktop.DBus.Properties", "Set",
         [&id](sd_bus_message *m) { sd_bus_message_append(m, "ssv", VI, "current", "s", id.c_str()); }, [](sd_bus_message *) {});
}
void desk_remove(const std::string &id) {
    call(bus::session(), KW, VP, VI, "removeDesktop", [&id](sd_bus_message *m) { sd_bus_message_append(m, "s", id.c_str()); },
         [](sd_bus_message *) {});
}
void desk_add() {
    char name[64];
    snprintf(name, sizeof name, _("Desktop %u"), unsigned(g_d.list.size() + 1));
    uint32_t pos = uint32_t(g_d.list.size());
    std::string n = name;
    call(bus::session(), KW, VP, VI, "createDesktop", [pos, &n](sd_bus_message *m) { sd_bus_message_append(m, "us", pos, n.c_str()); },
         [](sd_bus_message *) {});
}
}
