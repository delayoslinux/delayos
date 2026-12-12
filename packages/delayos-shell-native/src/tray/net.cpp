// 하는 일: 네트워크(NetworkManager)와 블루투스(BlueZ) 상태 (state.h). 시스템 D-Bus 신호로만 갱신해요.
//          CC-12..16, SA-10..12.
#include "bus/bus.h"
#include "core/launch.h"
#include "core/loop.h"
#include "session/kit.h"
#include "tray/state.h"
#include <cstring>
#include <memory>

namespace ds::s3::st {
Signal<> net_changed, bt_changed, bat_changed, audio_changed, bright_changed, desk_changed;

void start() {
    static bool done = false;
    if (done) return;
    done = true;
    start_net();
    start_power();
    start_audio();
    start_desktops();
}

namespace {
constexpr const char *NM = "org.freedesktop.NetworkManager", *NMP = "/org/freedesktop/NetworkManager";
Net g_net;
Bt g_bt;
bool net_queued = false;
int net_gen = 0;

// ---------------- NetworkManager: one re-read of the few values we show, coalesced per loop turn
struct Scan {
    int gen;
    int pending = 0;
    bool wen = false, whw = false, wifi_dev = false;
    std::string wl_name, eth_name;
    // object paths of the shown connection's device and IP configs, per kind (details read after the scan)
    std::string wl_dev, wl_ip4, wl_ip6, eth_dev, eth_ip4, eth_ip6;
    bool any = false;
    bool nm = false;
};
// first "address" of an IP4Config/IP6Config AddressData (v of aa{sv})
std::string first_address(sd_bus_message *m) {
    std::string a;
    if (!m || sd_bus_message_enter_container(m, 'v', "aa{sv}") <= 0) return a;
    if (sd_bus_message_enter_container(m, 'a', "a{sv}") > 0) {
        if (!sd_bus_message_at_end(m, 0))
            each_dict(m, [&a](const char *k, sd_bus_message *m) { if (!strcmp(k, "address")) var_str(m, a); });
        sd_bus_message_exit_container(m);
    }
    sd_bus_message_exit_container(m);
    return a;
}
// link speed and addresses of the shown connection; each answer updates g_net if the scan is still current
void read_details(int gen, bool wired, const std::string &dev, const std::string &ip4, const std::string &ip6) {
    sd_bus *b = bus::system();
    auto upd = [gen](auto f) {
        return [gen, f](sd_bus_message *m) {
            if (gen != net_gen) return;
            Net n = g_net;
            f(m, n);
            bool ch = n.mbps != g_net.mbps || n.ip4 != g_net.ip4 || n.ip6 != g_net.ip6;
            g_net = n;
            if (ch) net_changed.emit();
        };
    };
    if (dev.size() > 1)
        get_prop(b, NM, dev.c_str(), wired ? "org.freedesktop.NetworkManager.Device.Wired" : "org.freedesktop.NetworkManager.Device.Wireless",
                 wired ? "Speed" : "Bitrate", upd([wired](sd_bus_message *m, Net &n) {
                     uint32_t v = 0;
                     if (m && var_u32(m, v)) n.mbps = wired ? v : v / 1000;   // Bitrate is kbit/s
                 }));
    if (ip4.size() > 1)
        get_prop(b, NM, ip4.c_str(), "org.freedesktop.NetworkManager.IP4Config", "AddressData",
                 upd([](sd_bus_message *m, Net &n) { n.ip4 = first_address(m); }));
    if (ip6.size() > 1)
        get_prop(b, NM, ip6.c_str(), "org.freedesktop.NetworkManager.IP6Config", "AddressData",
                 upd([](sd_bus_message *m, Net &n) { n.ip6 = first_address(m); }));
}

void finish(const std::shared_ptr<Scan> &s) {
    if (--s->pending > 0 || s->gen != net_gen) return;
    Net n;
    n.nm = s->nm;
    n.wifi_hw = s->wifi_dev && s->whw;
    n.wifi_on = s->wen && s->whw;
    n.connected = s->any;
    std::string dev, ip4, ip6;
    if (!s->wl_name.empty()) { n.name = s->wl_name; dev = s->wl_dev; ip4 = s->wl_ip4; ip6 = s->wl_ip6; }
    else if (!s->eth_name.empty()) { n.name = s->eth_name; n.wired = true; dev = s->eth_dev; ip4 = s->eth_ip4; ip6 = s->eth_ip6; }
    if (n.name == g_net.name && n.wired == g_net.wired) { n.mbps = g_net.mbps; n.ip4 = g_net.ip4; n.ip6 = g_net.ip6; }
    bool ch = n.nm != g_net.nm || n.wifi_hw != g_net.wifi_hw || n.wifi_on != g_net.wifi_on || n.connected != g_net.connected ||
              n.name != g_net.name || n.wired != g_net.wired || n.mbps != g_net.mbps || n.ip4 != g_net.ip4 || n.ip6 != g_net.ip6;
    g_net = n;
    if (ch) net_changed.emit();
    if (!n.name.empty()) read_details(s->gen, n.wired, dev, ip4, ip6);
}
void scan_net() {
    net_queued = false;
    sd_bus *b = bus::system();
    if (!b) return;
    auto s = std::make_shared<Scan>();
    s->gen = ++net_gen;
    s->pending = 2;
    get_all(b, NM, NMP, NM, [s, b](const char *k, sd_bus_message *m) {
        if (!strcmp(k, "WirelessEnabled")) var_bool(m, s->wen);
        else if (!strcmp(k, "WirelessHardwareEnabled")) var_bool(m, s->whw);
        else if (!strcmp(k, "ActiveConnections")) {
            std::vector<std::string> ac;
            var_strv(m, ac);
            for (auto &p : ac) {
                s->pending++;
                auto type = std::make_shared<std::string>(), id = std::make_shared<std::string>();
                auto ip4 = std::make_shared<std::string>(), ip6 = std::make_shared<std::string>();
                auto devs = std::make_shared<std::vector<std::string>>();
                get_all(b, NM, p.c_str(), "org.freedesktop.NetworkManager.Connection.Active",
                        [type, id, ip4, ip6, devs](const char *k, sd_bus_message *m) {
                            if (!strcmp(k, "Type")) var_str(m, *type);
                            else if (!strcmp(k, "Id")) var_str(m, *id);
                            else if (!strcmp(k, "Ip4Config")) var_str(m, *ip4);
                            else if (!strcmp(k, "Ip6Config")) var_str(m, *ip6);
                            else if (!strcmp(k, "Devices")) var_strv(m, *devs);
                        },
                        [s, type, id, ip4, ip6, devs](bool) {
                            std::string dev = devs->empty() ? "" : devs->front();
                            if (*type == "802-11-wireless") { s->any = true; if (s->wl_name.empty()) { s->wl_name = *id; s->wl_dev = dev; s->wl_ip4 = *ip4; s->wl_ip6 = *ip6; } }
                            else if (*type == "802-3-ethernet") { s->any = true; if (s->eth_name.empty()) { s->eth_name = *id; s->eth_dev = dev; s->eth_ip4 = *ip4; s->eth_ip6 = *ip6; } }
                            else if (*type == "vpn" || *type == "wireguard" || type->empty()) {}
                            else s->any = true;
                            finish(s);
                        });
            }
        }
    }, [s](bool ok) { s->nm = ok; finish(s); });
    // Wi-Fi hardware present = a device of type 2 (NM_DEVICE_TYPE_WIFI)
    call(b, NM, NMP, NM, "GetDevices", nullptr, [s, b](sd_bus_message *m) {
        std::vector<std::string> devs;
        if (m && sd_bus_message_enter_container(m, 'a', "o") > 0) {
            const char *p;
            while (sd_bus_message_read_basic(m, 'o', &p) > 0) devs.emplace_back(p);
            sd_bus_message_exit_container(m);
        }
        for (auto &d : devs) {
            s->pending++;
            get_prop(b, NM, d.c_str(), "org.freedesktop.NetworkManager.Device", "DeviceType", [s](sd_bus_message *m) {
                uint32_t t = 0;
                if (m && var_u32(m, t) && t == 2) s->wifi_dev = true;
                finish(s);
            });
        }
        finish(s);
    });
}
void queue_net() {
    if (net_queued) return;
    net_queued = true;
    Loop::get().defer(scan_net);
}

// ---------------- BlueZ
struct Adapter { std::string path; bool powered = false; };
std::vector<Adapter> g_ad;
void bt_publish() {
    Bt b;
    b.available = !g_ad.empty();
    for (auto &a : g_ad) if (a.powered) b.on = true;
    if (b.available != g_bt.available || b.on != g_bt.on) { g_bt = b; bt_changed.emit(); }
}
void bt_scan() {
    call(bus::system(), "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, [](sd_bus_message *m) {
        g_ad.clear();
        if (m && sd_bus_message_enter_container(m, 'a', "{oa{sa{sv}}}") > 0) {
            while (sd_bus_message_enter_container(m, 'e', "oa{sa{sv}}") > 0) {
                const char *path = nullptr;
                sd_bus_message_read(m, "o", &path);
                if (sd_bus_message_enter_container(m, 'a', "{sa{sv}}") > 0) {
                    while (sd_bus_message_enter_container(m, 'e', "sa{sv}") > 0) {
                        const char *ifc = nullptr;
                        sd_bus_message_read(m, "s", &ifc);
                        if (ifc && !strcmp(ifc, "org.bluez.Adapter1")) {
                            Adapter a;
                            a.path = path;
                            each_dict(m, [&a](const char *k, sd_bus_message *m) { if (!strcmp(k, "Powered")) var_bool(m, a.powered); });
                            g_ad.push_back(a);
                        } else sd_bus_message_skip(m, "a{sv}");
                        sd_bus_message_exit_container(m);
                    }
                    sd_bus_message_exit_container(m);
                }
                sd_bus_message_exit_container(m);
            }
            sd_bus_message_exit_container(m);
        }
        bt_publish();
    });
}

int on_name_owner(sd_bus_message *m, void *, sd_bus_error *) {
    const char *name = nullptr, *o = nullptr, *n = nullptr;
    if (sd_bus_message_read(m, "sss", &name, &o, &n) < 0 || !name) return 0;
    if (!strcmp(name, NM)) queue_net();
    else if (!strcmp(name, "org.bluez")) bt_scan();
    return 0;
}
}

void start_net() {
    sd_bus *b = bus::system();
    if (!b) return;
    on_props(b, NM, NMP, NM, [](const char *, sd_bus_message *) { queue_net(); });
    // an active connection's Id/State changing (connecting → activated)
    on_props(b, NM, "/org/freedesktop/NetworkManager/ActiveConnection/*", "org.freedesktop.NetworkManager.Connection.Active",
             [](const char *, sd_bus_message *) { queue_net(); });
    sd_bus_match_signal_async(b, nullptr, NM, NMP, NM, "DeviceAdded", [](sd_bus_message *, void *, sd_bus_error *) { queue_net(); return 0; }, nullptr, nullptr);
    sd_bus_match_signal_async(b, nullptr, NM, NMP, NM, "DeviceRemoved", [](sd_bus_message *, void *, sd_bus_error *) { queue_net(); return 0; }, nullptr, nullptr);
    // BlueZ
    on_props(b, "org.bluez", "/org/bluez/*", "org.bluez.Adapter1", [](const char *path, sd_bus_message *m) {
        for (auto &a : g_ad)
            if (a.path == path) each_dict(m, [&a](const char *k, sd_bus_message *m) { if (!strcmp(k, "Powered")) var_bool(m, a.powered); });
        bt_publish();
    });
    sd_bus_match_signal_async(b, nullptr, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded",
                              [](sd_bus_message *, void *, sd_bus_error *) { bt_scan(); return 0; }, nullptr, nullptr);
    sd_bus_match_signal_async(b, nullptr, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved",
                              [](sd_bus_message *, void *, sd_bus_error *) { bt_scan(); return 0; }, nullptr, nullptr);
    // only for our two services (arg0), not every client that connects to the system bus
    for (const char *svc : {NM, "org.bluez"}) {
        std::string rule = std::string("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                                       "member='NameOwnerChanged',arg0='") + svc + "'";
        sd_bus_add_match_async(b, nullptr, rule.c_str(), on_name_owner, nullptr, nullptr);
    }
    queue_net();
    bt_scan();
}

const Net &net() { return g_net; }
const Bt &bt() { return g_bt; }
void refresh_net() { queue_net(); }

void wifi_set(bool on) {
    // optimistic: the tile flips now, NetworkManager's PropertiesChanged confirms it
    g_net.wifi_on = on && g_net.wifi_hw;
    net_changed.emit();
    call(bus::system(), NM, NMP, "org.freedesktop.DBus.Properties", "Set",
         [on](sd_bus_message *m) { sd_bus_message_append(m, "ssv", NM, "WirelessEnabled", "b", int(on)); },
         [](sd_bus_message *) { queue_net(); });
}

void bt_set(bool on) {
    g_bt.on = on && g_bt.available;
    bt_changed.emit();
    auto power = [on] {
        for (auto &a : g_ad) set_prop_b(bus::system(), "org.bluez", a.path.c_str(), "org.bluez.Adapter1", "Powered", on);
    };
    // CC-16: rfkill block/unblock as well as powering every adapter
    if (on) read_cmd({"rfkill", "unblock", "bluetooth"}, [power](int, std::string) { power(); });
    else { power(); launch::run({"rfkill", "block", "bluetooth"}); }
}
}
