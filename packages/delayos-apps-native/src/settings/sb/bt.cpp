// 하는 일: Bluetooth 켜기·끄기, 장치 찾기, 페어링·연결·끊기·삭제를 BlueZ D-Bus(org.bluez)로 해요.
// 부르는 곳: pages/bluetooth.cpp, sbcli (bt.*).
// Port of apps/settings/sb/bt.py, which ran one bluetoothctl per device and drove an interactive bluetoothctl
// for pairing. Same results, same rules:
//  - no controller in /sys/class/bluetooth → {available:false} at once (bluetoothd does not run then and every
//    call would wait for its timeout: the page stood still for 5 s on PCs without Bluetooth);
//  - pairing uses our own NoInputNoOutput agent: "Just Works" devices pair; a device that wants a PIN or passkey
//    typed, shown or confirmed is answered Rejected and reported {pin:true}. No code is ever guessed. The agent
//    is only this connection's agent for the Pair call, so the desktop's default agent stays the default
//    (bluetoothctl's default-agent used to take that role away);
//  - disconnect / remove report what is true afterwards, not that the command ran.
#include "bt.h"

#include <systemd/sd-bus.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <tuple>

namespace ds::settings::sb::bt {
namespace {

constexpr const char *BLUEZ = "org.bluez";

const char *icon_for(const std::string &icon) {
    static const std::map<std::string, const char *> ICONS = {
        {"audio-headset", "audio-headset"}, {"audio-headphones", "audio-headphones"}, {"input-mouse", "input-mouse"},
        {"input-keyboard", "input-keyboard"}, {"input-gaming", "input-gaming"}, {"phone", "phone"},
        {"audio-card", "audio-speakers"}};
    auto it = ICONS.find(icon);
    return it != ICONS.end() ? it->second : "preferences-system-bluetooth";
}

struct Bus {
    sd_bus *b = nullptr;
    Bus() { if (sd_bus_open_system(&b) < 0) b = nullptr; }
    ~Bus() { if (b) sd_bus_flush_close_unref(b); }
    Bus(const Bus &) = delete;
    Bus &operator=(const Bus &) = delete;
    explicit operator bool() const { return b != nullptr; }
};

bool adapter_present() {
    for (auto &n : list_dir("/sys/class/bluetooth"))
        if (starts(n, "hci")) return true;
    return false;
}

// what we need from one BlueZ object
struct Obj {
    bool adapter = false, powered = false;
    bool device = false, paired = false, connected = false;
    std::string address, alias, name, icon, owner;   // owner = the device's Adapter path
    int battery = -1;
};
using Objs = std::map<std::string, Obj>;

std::string upper(std::string s) { for (auto &c : s) c = (char)toupper((unsigned char)c); return s; }

// one variant value: strings and booleans and bytes are read, everything else skipped
void read_prop(sd_bus_message *m, const std::string &iface, const char *key, Obj &o) {
    const char *sig = nullptr;
    char type;
    if (sd_bus_message_peek_type(m, &type, &sig) < 0 || type != 'v' || !sig) return;
    if (sd_bus_message_enter_container(m, 'v', sig) < 0) return;
    std::string k = key ? key : "";
    char t = sig[0];
    if (sig[1] == 0 && (t == 's' || t == 'o')) {
        const char *s = nullptr;
        sd_bus_message_read_basic(m, t, &s);
        std::string v = s ? s : "";
        if (iface == "org.bluez.Device1") {
            if (k == "Address") o.address = v;
            else if (k == "Alias") o.alias = v;
            else if (k == "Name") o.name = v;
            else if (k == "Icon") o.icon = v;
            else if (k == "Adapter") o.owner = v;
        }
    } else if (sig[1] == 0 && t == 'b') {
        int b = 0;
        sd_bus_message_read_basic(m, 'b', &b);
        if (iface == "org.bluez.Adapter1" && k == "Powered") o.powered = b;
        if (iface == "org.bluez.Device1" && k == "Paired") o.paired = b;
        if (iface == "org.bluez.Device1" && k == "Connected") o.connected = b;
    } else if (sig[1] == 0 && t == 'y') {
        uint8_t y = 0;
        sd_bus_message_read_basic(m, 'y', &y);
        if (iface == "org.bluez.Battery1" && k == "Percentage") o.battery = y;
    } else {
        sd_bus_message_skip(m, sig);
    }
    sd_bus_message_exit_container(m);
}

// ObjectManager.GetManagedObjects; false when bluetoothd does not answer
bool objects(sd_bus *bus, Objs &all) {
    sd_bus_message *reply = nullptr;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int r = sd_bus_call_method(bus, BLUEZ, "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", &err,
                               &reply, "");
    sd_bus_error_free(&err);
    if (r < 0) return false;
    if (sd_bus_message_enter_container(reply, 'a', "{oa{sa{sv}}}") >= 0) {
        while (sd_bus_message_enter_container(reply, 'e', "oa{sa{sv}}") > 0) {
            const char *path = nullptr;
            sd_bus_message_read_basic(reply, 'o', &path);
            Obj o;
            if (sd_bus_message_enter_container(reply, 'a', "{sa{sv}}") >= 0) {
                while (sd_bus_message_enter_container(reply, 'e', "sa{sv}") > 0) {
                    const char *ifc = nullptr;
                    sd_bus_message_read_basic(reply, 's', &ifc);
                    std::string iface = ifc ? ifc : "";
                    if (iface == "org.bluez.Adapter1") o.adapter = true;
                    if (iface == "org.bluez.Device1") o.device = true;
                    if (sd_bus_message_enter_container(reply, 'a', "{sv}") >= 0) {
                        while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
                            const char *key = nullptr;
                            sd_bus_message_read_basic(reply, 's', &key);
                            read_prop(reply, iface, key, o);
                            sd_bus_message_exit_container(reply);
                        }
                        sd_bus_message_exit_container(reply);
                    }
                    sd_bus_message_exit_container(reply);
                }
                sd_bus_message_exit_container(reply);
            }
            if (path) all[path] = std::move(o);
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    return true;
}

// bluetoothctl's default controller: the first adapter (hci0 before hci1); std::map keeps paths sorted
std::string default_adapter(const Objs &objs) {
    for (auto &[path, o] : objs)
        if (o.adapter) return path;
    return {};
}

// the device's object path for a MAC (the default adapter's first); "" when BlueZ does not know it
std::string device_path(const Objs &objs, const std::string &mac) {
    std::string want = upper(mac), def = default_adapter(objs), found;
    for (auto &[path, o] : objs) {
        if (!o.device || upper(o.address) != want) continue;
        if (o.owner == def) return path;
        if (found.empty()) found = path;
    }
    return found;
}

// bt.py _info(): the row the page shows for one device
Json row(const Obj *o, const std::string &mac) {
    std::string name = o ? o->alias : "";
    if (name.empty() && o) name = o->name;
    if (name.empty()) name = mac;
    return Json::obj({{"mac", mac}, {"name", name}, {"paired", o && o->paired}, {"connected", o && o->connected},
                      {"icon", icon_for(o ? o->icon : "")},
                      {"battery", (o && o->battery >= 0) ? std::to_string(o->battery) : std::string()}});
}

Json info(const std::string &mac) {
    Bus bus;
    Objs objs;
    if (bus) objects(bus.b, objs);
    std::string p = device_path(objs, mac);
    return row(p.empty() ? nullptr : &objs[p], mac);
}

Json unavailable() { return Json::obj({{"available", false}, {"powered", false}, {"devices", Json::arr()}}); }

bool call0(sd_bus *bus, const std::string &path, const char *iface, const char *method, uint64_t timeout_us) {
    sd_bus_message *m = nullptr, *reply = nullptr;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int r = sd_bus_message_new_method_call(bus, &m, BLUEZ, path.c_str(), iface, method);
    if (r >= 0) r = sd_bus_call(bus, m, timeout_us, &err, &reply);
    sd_bus_error_free(&err);
    sd_bus_message_unref(reply);
    sd_bus_message_unref(m);
    return r >= 0;
}

bool set_bool(sd_bus *bus, const std::string &path, const char *iface, const char *prop, bool v, uint64_t timeout_us) {
    sd_bus_message *m = nullptr, *reply = nullptr;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int r = sd_bus_message_new_method_call(bus, &m, BLUEZ, path.c_str(), "org.freedesktop.DBus.Properties", "Set");
    if (r >= 0) r = sd_bus_message_append(m, "ssv", iface, prop, "b", (int)v);
    if (r >= 0) r = sd_bus_call(bus, m, timeout_us, &err, &reply);
    sd_bus_error_free(&err);
    sd_bus_message_unref(reply);
    sd_bus_message_unref(m);
    return r >= 0;
}

// keep the connection serviced (agent calls, signals) until done() or the deadline
template <class F> void pump(sd_bus *bus, std::chrono::steady_clock::time_point end, F done) {
    while (!done()) {
        auto left = std::chrono::duration_cast<std::chrono::microseconds>(end - std::chrono::steady_clock::now()).count();
        if (left <= 0) break;
        int p = sd_bus_process(bus, nullptr);
        if (p < 0) break;
        if (p == 0) sd_bus_wait(bus, (uint64_t)std::min<long long>(left, 500000));
    }
}

// ---- pairing agent (org.bluez.Agent1, capability NoInputNoOutput)
struct AgentState { bool asked_code = false; };

int agent_reject(sd_bus_message *m, void *ud, sd_bus_error *) {
    static_cast<AgentState *>(ud)->asked_code = true;   // the device wants a code typed, shown or confirmed
    return sd_bus_reply_method_errorf(m, "org.bluez.Error.Rejected", "code entry is not supported here");
}
int agent_ok(sd_bus_message *m, void *, sd_bus_error *) { return sd_bus_reply_method_return(m, ""); }

const sd_bus_vtable AGENT_VTABLE[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Release", "", "", agent_ok, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestPinCode", "o", "s", agent_reject, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("DisplayPinCode", "os", "", agent_reject, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestPasskey", "o", "u", agent_reject, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("DisplayPasskey", "ouq", "", agent_reject, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("RequestConfirmation", "ou", "", agent_reject, SD_BUS_VTABLE_UNPRIVILEGED),
    // Just Works pairing the user started on this page, and the paired device's services: accepted
    // (bt.py answered "authorize service" with yes the same way)
    SD_BUS_METHOD("RequestAuthorization", "o", "", agent_ok, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AuthorizeService", "os", "", agent_ok, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Cancel", "", "", agent_ok, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END};

struct PairCall { bool done = false; std::string error; };

int pair_done(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *pc = static_cast<PairCall *>(ud);
    pc->done = true;
    if (sd_bus_message_is_method_error(m, nullptr)) {
        const sd_bus_error *e = sd_bus_message_get_error(m);
        pc->error = (e && e->name) ? e->name : "error";
    }
    return 0;
}

// bt.py _pair(): "ok", "pin" or "fail"
std::string pair(const std::string &path, int timeout_s = 25) {
    Bus bus;
    if (!bus || path.empty()) return "fail";
    AgentState st;
    const char *AGENT = "/org/delayos/settings/btagent";
    sd_bus_slot *slot = nullptr;
    if (sd_bus_add_object_vtable(bus.b, &slot, AGENT, "org.bluez.Agent1", AGENT_VTABLE, &st) < 0) return "fail";
    std::string res = "fail";
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int r = sd_bus_call_method(bus.b, BLUEZ, "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent", &err, nullptr,
                               "os", AGENT, "NoInputNoOutput");
    sd_bus_error_free(&err);
    if (r >= 0) {
        // asynchronous, so the agent methods BlueZ calls on us meanwhile are answered (sd_bus_call would queue them)
        PairCall pc;
        sd_bus_slot *cs = nullptr;
        r = sd_bus_call_method_async(bus.b, &cs, BLUEZ, path.c_str(), "org.bluez.Device1", "Pair", pair_done, &pc, "");
        if (r >= 0) {
            pump(bus.b, std::chrono::steady_clock::now() + std::chrono::seconds(timeout_s), [&] { return pc.done; });
            if (!pc.done)
                sd_bus_call_method(bus.b, BLUEZ, path.c_str(), "org.bluez.Device1", "CancelPairing", nullptr, nullptr, "");
            else if (pc.error.empty() || pc.error == "org.bluez.Error.AlreadyExists")
                res = "ok";
            else if (st.asked_code)
                res = "pin";
            sd_bus_slot_unref(cs);
        }
        sd_bus_call_method(bus.b, BLUEZ, "/org/bluez", "org.bluez.AgentManager1", "UnregisterAgent", nullptr, nullptr,
                           "o", AGENT);
    }
    sd_bus_slot_unref(slot);
    return res;
}

} // namespace

Json state() {
    if (!adapter_present()) return unavailable();
    Bus bus;
    Objs objs;
    if (!bus || !objects(bus.b, objs)) return unavailable();
    std::string ad = default_adapter(objs);
    if (ad.empty()) return unavailable();
    struct Row { bool c, p; std::string key; Json j; };
    std::vector<Row> rows;
    for (auto &[path, o] : objs) {
        if (!o.device || o.owner != ad) continue;   // bluetoothctl devices: the default controller's devices
        Json j = row(&o, upper(o.address));
        rows.push_back({o.connected, o.paired, lower(j["name"].s()), std::move(j)});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return std::make_tuple(!a.c, !a.p, std::cref(a.key)) < std::make_tuple(!b.c, !b.p, std::cref(b.key));
    });
    Json devs = Json::arr();
    for (auto &r : rows) devs.push(std::move(r.j));
    return Json::obj({{"available", true}, {"powered", objs[ad].powered}, {"devices", std::move(devs)}});
}

Json power(bool on) {
    if (!adapter_present()) return state();
    if (on) sh({"rfkill", "unblock", "bluetooth"});
    Bus bus;
    Objs objs;
    if (bus && objects(bus.b, objs)) {
        std::string ad = default_adapter(objs);
        if (!ad.empty()) set_bool(bus.b, ad, "org.bluez.Adapter1", "Powered", on, 8'000'000);
    }
    return state();
}

Json scan(int seconds) {
    if (!adapter_present()) return state();
    if (seconds < 1) seconds = 1;
    Bus bus;
    Objs objs;
    if (bus && objects(bus.b, objs)) {
        std::string ad = default_adapter(objs);
        if (!ad.empty() && call0(bus.b, ad, "org.bluez.Adapter1", "StartDiscovery", 5'000'000)) {
            // discovery runs while this connection asks for it (BlueZ stops it when the client goes away)
            pump(bus.b, std::chrono::steady_clock::now() + std::chrono::seconds(seconds), [] { return false; });
            call0(bus.b, ad, "org.bluez.Adapter1", "StopDiscovery", 5'000'000);
        }
    }
    return state();
}

Json connect(const std::string &mac) {
    Bus bus;
    Objs objs;
    if (!bus || !objects(bus.b, objs)) return ok(false);
    std::string path = device_path(objs, mac);
    if (path.empty()) return ok(false);
    if (!objs[path].paired) {
        std::string r = pair(path);
        if (r == "pin") return Json::obj({{"ok", false}, {"pin", true}});
        if (r == "ok") set_bool(bus.b, path, "org.bluez.Device1", "Trusted", true, 5'000'000);
    }
    bool done = call0(bus.b, path, "org.bluez.Device1", "Connect", 20'000'000);
    return ok(done || info(mac)["connected"].b());
}

Json disconnect(const std::string &mac) {
    Bus bus;
    Objs objs;
    if (bus && objects(bus.b, objs)) {
        std::string path = device_path(objs, mac);
        if (!path.empty()) call0(bus.b, path, "org.bluez.Device1", "Disconnect", 10'000'000);
    }
    return ok(!info(mac)["connected"].b());       // checked, not assumed
}

Json remove(const std::string &mac) {
    Bus bus;
    Objs objs;
    if (bus && objects(bus.b, objs)) {
        std::string path = device_path(objs, mac);
        if (!path.empty()) {
            sd_bus_error err = SD_BUS_ERROR_NULL;
            sd_bus_call_method(bus.b, BLUEZ, objs[path].owner.c_str(), "org.bluez.Adapter1", "RemoveDevice", &err,
                               nullptr, "o", path.c_str());
            sd_bus_error_free(&err);
        }
    }
    return ok(!info(mac)["paired"].b());          // gone from the paired list, or a failure toast
}

SB_FN("bt.state", [](const Json &) -> Json { return state(); });
SB_FN("bt.power", [](const Json &a) -> Json { return power(a[size_t{0}].b()); });
SB_FN("bt.scan", [](const Json &a) -> Json { return scan(a[size_t{0}].is_null() ? 8 : (int)a[size_t{0}].i()); });
SB_FN("bt.connect", [](const Json &a) -> Json { return connect(a[size_t{0}].s()); });
SB_FN("bt.disconnect", [](const Json &a) -> Json { return disconnect(a[size_t{0}].s()); });
SB_FN("bt.remove", [](const Json &a) -> Json { return remove(a[size_t{0}].s()); });

} // namespace ds::settings::sb::bt
