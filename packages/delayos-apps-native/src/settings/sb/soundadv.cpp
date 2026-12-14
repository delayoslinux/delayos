// Advanced sound settings on one page: card profiles, device ports and volume, volume above 100 %, the system
// (notification) sounds volume and mute, the sound played when the volume changes (KDE's kcm_pulseaudio window).
// Port of apps/settings/sb/soundadv.py; called by settings/qml/pages/SoundAdvanced.qml (sb.soundadv.*).
#include "soundadv.h"

#include "sound.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>

namespace ds::settings::sb::soundadv {
namespace {

using sound::pystr;

constexpr const char *PARC = "plasmaparc";
// pipewire-pulse keeps plasma-pa's "system sounds" entry (sink-input-by-media-role:event) in the
// route-settings metadata under this key (ext-stream-restore maps the role "event" to "Notification")
constexpr const char *EVENT_KEY = "restore.stream.Output/Audio.media.role:Notification";

Json or_(const Json &x, Json def) { return x.truthy() ? x : def; }
// "HD Audio  Controller": a card with a double space in its name shows it in every list (QA 34)
std::string squeeze(std::string s) { std::string o; for (char c : s) if (!(c == ' ' && !o.empty() && o.back() == ' ')) o += c; return o; }
Json sq(Json j) { return j.is_str() ? Json(squeeze(j.str())) : j; }

const Json &props(const Json &d) {
    static const Json empty = Json::obj();
    const Json &p = d["properties"];
    return p.is_obj() ? p : empty;
}

bool pybool(const std::string &v, bool d) {
    std::string s = lower(strip(v));
    return s.empty() ? d : (s == "true" || s == "1" || s == "yes");
}

bool raise_on() { return pybool(kread(PARC, "General", "RaiseMaximumVolume", ""), false); }

// round(x, n) as Python does it: correctly rounded decimal, ties to even (glibc printf)
double pyround(double x, int n) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", n, x);
    return std::strtod(buf, nullptr);
}

// float(x) of a JSON value (number, bool or numeric string); false where Python would raise
bool pyfloat(const Json &x, double &out) {
    if (x.type() == Json::Bool) { out = x.b() ? 1.0 : 0.0; return true; }
    if (x.is_num()) { out = x.d(); return true; }
    if (!x.is_str()) return false;
    std::string s = strip(x.s());
    if (s.empty()) return false;
    char *end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0';
}

Json ports(const Json &d) {
    Json res = Json::arr();
    const Json &pl = d["ports"];
    if (!pl.is_arr()) return res;
    for (auto &p : pl.items()) {
        if (!p.is_obj() || !p["name"].truthy()) continue;
        res.push(Json::obj({{"name", p["name"]}, {"desc", sq(or_(p["description"], p["name"]))},
                            {"off", p["availability"] == Json("not available")}}));
    }
    return res;
}

struct Dev {
    Json row;                       // what the page gets
    std::vector<std::string> card;  // [card index, device.id, device.name] to find the card it belongs to
};

Dev dev(const Json &d, const char *kind) {
    const Json &p = props(d);
    Json name = d.has("name") ? d["name"] : Json("");
    auto s = [](const Json &o, const char *k) { return o.has(k) ? pystr(o[k]) : std::string(); };
    return {Json::obj({{"kind", kind}, {"name", name}, {"desc", sq(or_(d["description"], name))}, {"volume", sound::vol(d)},
                       {"mute", d["mute"].truthy()}, {"ports", ports(d)}, {"port", or_(d["active_port"], "")}}),
            {s(d, "card"), s(p, "device.id"), s(p, "device.name")}};
}

struct Event {
    std::optional<std::string> key;   // nullopt: no system sounds entry yet
    double volume = 1.0;              // 0..1.5 as pulse shows it
    bool mute = false;
    Json channels = Json::arr();
};

bool ws(char c) { return isspace((unsigned char)c) != 0; }

// re.search(r"key:'([^']*media\.role:(?:Notification|event))'\s+value:'(.*)'\s+type:", l) without std::regex:
// the leftmost "key:'" that fits, value greedy up to the last "'<spaces>type:"
bool match_event(const std::string &l, std::string &key, std::string &val) {
    for (size_t pos = l.find("key:'"); pos != std::string::npos; pos = l.find("key:'", pos + 1)) {
        size_t ks = pos + 5, ke = l.find('\'', ks);
        if (ke == std::string::npos) return false;
        std::string k = l.substr(ks, ke - ks);
        if (!ends(k, "media.role:Notification") && !ends(k, "media.role:event")) continue;
        size_t w = ke + 1;
        while (w < l.size() && ws(l[w])) ++w;
        if (w == ke + 1 || l.compare(w, 7, "value:'") != 0) continue;
        size_t vs = w + 7;
        for (size_t q = l.size(); q > vs;) {
            --q;
            if (l[q] != '\'') continue;
            size_t t = q + 1;
            while (t < l.size() && ws(l[t])) ++t;
            if (t > q + 1 && l.compare(t, 5, "type:") == 0) {
                key = k;
                val = l.substr(vs, q - vs);
                return true;
            }
        }
    }
    return false;
}

// the system sounds entry of the route-settings metadata
Event event() {
    for (auto &l : lines(sh({"pw-metadata", "-n", "route-settings"}, 5).out)) {
        std::string key, val;
        if (!match_event(l, key, val)) continue;
        bool ok = false;
        Json v = Json::parse(val, &ok);
        // Python let a non-object or non-numeric value raise out of state(); such an entry is skipped here
        if (!ok || !v.is_obj()) continue;
        Json vols = Json::arr();
        if (v["volumes"].truthy()) vols = v["volumes"];
        else if (v.has("volume")) vols.push(v["volume"]);
        if (!vols.is_arr()) continue;
        double lin = 1.0;
        bool bad = false, any = false;
        for (auto &x : vols.items()) {
            double f = 0;
            if (!pyfloat(x, f)) { bad = true; break; }
            lin = any ? std::max(lin, f) : f;
            any = true;
        }
        if (bad) continue;
        Event e;
        e.key = key;
        // stored linear (cubic), pulse shows the cube root
        e.volume = pyround(std::pow(std::max(0.0, lin), 1.0 / 3.0), 3);
        e.mute = v["mute"].truthy();
        if (v["channels"].truthy()) e.channels = v["channels"];
        return e;
    }
    return {};
}

// --notify: plasma-pa (tray volume, volume keys) reads it again
bool parc(const char *key, bool on) {
    return sh({"kwriteconfig6", "--file", PARC, "--group", "General", "--key", key, "--type", "bool", "--notify",
               on ? "true" : "false"}).rc == 0;
}

} // namespace

Json state() {
    Json cards, sinks, srcs;
    Event ev;
    parallel({[&] { cards = sound::list("cards"); }, [&] { sinks = sound::list("sinks"); },
              [&] { srcs = sound::list("sources"); }, [&] { ev = event(); }});
    std::vector<Dev> devs;
    for (auto &s : sinks.items()) devs.push_back(dev(s, "sink"));
    for (auto &s : srcs.items())
        if (!ends(s["name"].s(), ".monitor")) devs.push_back(dev(s, "source"));
    Json res = Json::arr();
    std::vector<bool> used(devs.size(), false);
    for (auto &c : cards.items()) {
        const Json &p = props(c);
        std::set<std::string> ids;
        auto add = [&](const Json &o, const char *k) { ids.insert(o.has(k) ? pystr(o[k]) : std::string()); };
        add(c, "index");
        add(p, "object.id");
        add(c, "name");
        ids.erase("");
        Json mine = Json::arr();
        for (size_t i = 0; i < devs.size(); ++i) {
            if (used[i]) continue;
            bool hit = false;
            for (auto &x : devs[i].card) hit = hit || ids.count(x) > 0;
            if (hit) { used[i] = true; mine.push(devs[i].row); }
        }
        Json name = c.has("name") ? c["name"] : Json("");
        res.push(Json::obj({{"name", name}, {"desc", or_(p["device.description"], name)},
                            {"active", or_(c["active_profile"], "")}, {"profiles", sound::profiles(c)},
                            {"devices", mine}}));
    }
    Json other = Json::arr();      // virtual devices, Bluetooth before its card shows ...
    for (size_t i = 0; i < devs.size(); ++i)
        if (!used[i]) other.push(devs[i].row);
    return Json::obj({{"cards", res}, {"other", other}, {"raise", raise_on()},
                      {"feedback", pybool(kread(PARC, "General", "AudioFeedback", ""), true)},
                      {"event", Json::obj({{"known", ev.key.has_value()}, {"volume", ev.volume}, {"mute", ev.mute}})}});
}

Json set_port(const std::string &kind, const std::string &dev, const std::string &port) {
    if (kind != "sink" && kind != "source") return Json::obj({{"ok", false}});
    return Json::obj({{"ok", sh({"pactl", "set-" + kind + "-port", dev, port}, 10).rc == 0}});
}

Json set_volume(const std::string &kind, const std::string &dev, double v) {
    if (kind != "sink" && kind != "source") return Json::obj({{"ok", false}});
    long long top = raise_on() ? 150 : 100;
    long long p = std::clamp<long long>((long long)std::nearbyint(v * 100), 0, top);   // round(): half to even
    return Json::obj({{"ok", sh({"pactl", "set-" + kind + "-volume", dev, std::to_string(p) + "%"}).rc == 0}});
}

Json set_raise(bool on) {
    bool ok = parc("RaiseMaximumVolume", on);
    if (ok && !on) {
        // turning it off: nothing stays above 100 %
        Json ls = sound::list("sinks"), lr = sound::list("sources");
        auto clamp100 = [](const char *kind, const Json &lst) {
            for (auto &d : lst.items())
                if (sound::vol(d).d() > 1.0)
                    sh({"pactl", std::string("set-") + kind + "-volume", d.has("name") ? pystr(d["name"]) : std::string(),
                        "100%"});
        };
        clamp100("sink", ls);
        clamp100("source", lr);
    }
    return Json::obj({{"ok", ok}});
}

Json set_feedback(bool on) { return Json::obj({{"ok", parc("AudioFeedback", on)}}); }

Json set_event(std::optional<double> volume, std::optional<bool> mute) {
    Event e = event();
    double v = volume ? std::clamp(*volume, 0.0, 1.0) : e.volume;
    bool m = mute ? *mute : e.mute;
    Json ch = (e.channels.is_arr() && e.channels.size() > 0) ? e.channels : Json::arr({"FL", "FR"});
    double lin = pyround(v * v * v, 6);
    // the value text exactly as Python's json.dumps writes it
    std::string vols, chs;
    for (size_t i = 0; i < ch.size(); ++i) {
        if (i) { vols += ", "; chs += ", "; }
        vols += sound::pyrepr(lin);
        chs += ch[i].dump();
    }
    std::string val = std::string("{\"mute\": ") + (m ? "true" : "false") + ", \"volumes\": [" + vols +
                      "], \"channels\": [" + chs + "]}";
    return Json::obj({{"ok", sh({"pw-metadata", "-n", "route-settings", "0", e.key ? *e.key : std::string(EVENT_KEY), val,
                                 "Spa:String:JSON"}, 5).rc == 0}});
}

SB_FN("soundadv.state", [](const Json &) -> Json { return state(); });
SB_FN("soundadv.set_port", [](const Json &a) -> Json { return set_port(a[size_t{0}].s(), pystr(a[1]), pystr(a[2])); });
SB_FN("soundadv.set_volume", [](const Json &a) -> Json { return set_volume(a[size_t{0}].s(), pystr(a[1]), a[2].d(0)); });
SB_FN("soundadv.set_raise", [](const Json &a) -> Json { return set_raise(a[size_t{0}].truthy()); });
SB_FN("soundadv.set_feedback", [](const Json &a) -> Json { return set_feedback(a[size_t{0}].truthy()); });
SB_FN("soundadv.set_event", [](const Json &a) -> Json {
    return set_event(a[size_t{0}].is_null() ? std::nullopt : std::optional<double>(a[size_t{0}].d()),
                     a[1].is_null() ? std::nullopt : std::optional<bool>(a[1].truthy()));
});

} // namespace ds::settings::sb::soundadv
