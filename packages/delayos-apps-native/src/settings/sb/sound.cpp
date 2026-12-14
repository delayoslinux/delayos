// Sound: PipeWire through pactl (JSON output). Port of apps/settings/sb/sound.py, same commands and results.
// Called by settings/qml/pages/Sound.qml (sb.sound.*); soundadv uses list/vol/num/profiles.
#include "sound.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <utility>
#include <vector>

namespace ds::settings::sb::sound {
namespace {

// "%d%%" % int(round(x * 100)): round() is half to even, as nearbyint in the default rounding mode
long long pct(double v) { return (long long)std::nearbyint(v * 100); }

bool ends_monitor(const std::string &n) { return ends(n, ".monitor"); }

// d.get("properties", {}) or {}
const Json &props(const Json &d) {
    static const Json empty = Json::obj();
    const Json &p = d["properties"];
    return p.is_obj() ? p : empty;
}

// x.get(k) or def
Json or_(const Json &x, Json def) { return x.truthy() ? x : def; }
// "HD Audio  Controller": a card with a double space in its name shows it in every list (QA 34)
std::string squeeze(std::string s) { std::string o; for (char c : s) if (!(c == ' ' && !o.empty() && o.back() == ' ')) o += c; return o; }
Json sq(Json j) { return j.is_str() ? Json(squeeze(j.str())) : j; }

} // namespace

bool py_int_str(const std::string &raw, long long &outv) {
    std::string s = strip(raw);
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
    long long v = 0;
    bool digit = false;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c == '_') {   // only single underscores between digits
            if (!digit || i + 1 >= s.size() || !isdigit((unsigned char)s[i + 1])) return false;
            continue;
        }
        if (!isdigit((unsigned char)c)) return false;
        v = v * 10 + (c - '0');
        digit = true;
    }
    if (!digit) return false;
    outv = neg ? -v : v;
    return true;
}

std::string pyrepr(double x) {
    if (std::isnan(x)) return "nan";
    if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
    // shortest digits that read back as the same double, then Python's layout (fixed for 1e-4 <= |x| < 1e16)
    char buf[64];
    int p = 1;
    for (; p < 17; ++p) {
        std::snprintf(buf, sizeof buf, "%.*e", p - 1, x);
        if (std::strtod(buf, nullptr) == x) break;
    }
    std::snprintf(buf, sizeof buf, "%.*e", p - 1, x);
    int exp = std::atoi(std::strchr(buf, 'e') + 1);
    std::string s;
    if (x != 0 && (exp < -4 || exp >= 16)) {
        std::string mant(buf, std::strchr(buf, 'e'));
        s = mant + (exp < 0 ? "e-" : "e+") + (std::abs(exp) < 10 ? "0" : "") + std::to_string(std::abs(exp));
    } else {
        std::snprintf(buf, sizeof buf, "%.*f", std::max(p - 1 - exp, 0), x);
        s = buf;
        if (s.find('.') == std::string::npos) s += ".0";
    }
    return s;
}

std::string pystr(const Json &x) {
    switch (x.type()) {
    case Json::Str: return x.s();
    case Json::Null: return "None";
    case Json::Bool: return x.b() ? "True" : "False";
    case Json::Int: return std::to_string(x.i());
    case Json::Num: return pyrepr(x.d());
    default: return x.dump();   // containers: never equal to an id anyway
    }
}

long long num(const Json &x) {
    long long v = 0;
    switch (x.type()) {
    case Json::Bool: return x.b() ? 1 : 0;
    case Json::Int: return x.i();
    case Json::Num: return std::isfinite(x.d()) ? (long long)std::trunc(x.d()) : -1;
    case Json::Str: return py_int_str(x.s(), v) ? v : -1;
    default: return -1;
    }
}

Json list(const std::string &kind) {
    bool ok = false;
    Json j = Json::parse(sh({"pactl", "-f", "json", "list", kind}, 8).out, &ok);
    // anything but a list (no pactl, no server, a broken answer) counts as nothing
    return ok && j.is_arr() ? j : Json::arr();
}

Json vol(const Json &d) {
    const Json &v = d["volume"];
    if (!v.is_obj()) return 0;                // missing: no channels; anything else: .values() fails
    long long best = 0;
    bool any = false;
    for (auto &[ch, c] : v.fields()) {
        if (!c.is_obj() || !c.has("value_percent")) return 0;
        const Json &p = c["value_percent"];
        std::string s;
        if (p.is_str()) s = p.s();
        else if (p.type() == Json::Int) s = std::to_string(p.i());
        else return 0;                        // str() of a float / None / bool is no integer
        while (!s.empty() && s.back() == '%') s.pop_back();
        long long n = 0;
        if (!py_int_str(s, n)) return 0;
        best = any ? std::max(best, n) : n;
        any = true;
    }
    return any ? Json(best / 100.0) : Json(0);
}

Json profiles(const Json &c) {
    const Json &actv = c["active_profile"];
    std::string act = actv.truthy() ? actv.s() : std::string();
    struct P { std::string name; Json desc; long long prio; };
    std::vector<P> profs;
    const Json &pp = c["profiles"];
    if (pp.is_obj()) {
        for (auto &[pn, pd] : pp.fields()) {
            if (!pd.is_obj()) continue;
            const Json &av = pd["available"];
            // profiles the card reports as not available (nothing plugged in) go; the active one stays
            if (pn != act && av.type() == Json::Bool && !av.b()) continue;
            profs.push_back({pn, sq(or_(pd["description"], pn)), num(pd["priority"])});
        }
    }
    // "off" last, the others by the card's own priority (highest first); ties keep pactl's order
    std::stable_sort(profs.begin(), profs.end(), [](const P &a, const P &b) {
        return std::make_tuple(a.name == "off", -a.prio) < std::make_tuple(b.name == "off", -b.prio);
    });
    Json res = Json::arr();
    for (auto &p : profs) res.push(Json::obj({{"name", p.name}, {"desc", p.desc}}));
    return res;
}

Json devices() {
    // four pactl processes side by side: one after another the page would wait for the sum
    std::string dsink, dsrc;
    Json lsinks, lsrcs;
    parallel({[&] { dsink = out({"pactl", "get-default-sink"}); }, [&] { dsrc = out({"pactl", "get-default-source"}); },
              [&] { lsinks = list("sinks"); }, [&] { lsrcs = list("sources"); }});
    auto row = [](const Json &s, const std::string &def) {
        const std::string &name = s["name"].s();
        return Json::obj({{"name", name}, {"desc", sq(s.has("description") ? s["description"] : Json(name))},
                          {"volume", vol(s)}, {"mute", s.has("mute") ? s["mute"] : Json(false)},
                          {"default", name == def}});
    };
    Json sinks = Json::arr(), srcs = Json::arr();
    for (auto &s : lsinks.items())
        if (s["name"].is_str()) sinks.push(row(s, dsink));
    for (auto &s : lsrcs.items())
        if (s["name"].is_str() && !ends_monitor(s["name"].s())) srcs.push(row(s, dsrc));
    return Json::obj({{"sinks", sinks}, {"sources", srcs}});
}

Json set_volume(const std::string &kind, const std::string &name, double v) {
    sh({"pactl", "set-" + kind + "-volume", name, std::to_string(pct(v)) + "%"});
    return Json::obj({{"ok", true}});
}

Json set_mute(const std::string &kind, const std::string &name, bool m) {
    sh({"pactl", "set-" + kind + "-mute", name, m ? "1" : "0"});
    return Json::obj({{"ok", true}});
}

Json set_default(const std::string &kind, const std::string &name) {
    sh({"pactl", "set-default-" + kind, name});
    return Json::obj({{"ok", true}});
}

// ---- per-app volume, device profiles (what KDE's sound window had; settings stay in the system sound) ----
Json apps() {
    std::vector<std::pair<std::string, Json>> res;
    Json inputs = list("sink-inputs");   // kept alive for the loop (items() of a temporary would dangle)
    for (auto &s : inputs.items()) {
        const Json &p = props(s);
        // streams of the sound system itself: event sounds, the volume feedback beep
        if (p["media.role"] == Json("event") || p["application.id"] == Json("org.kde.plasma.volumefeedback")) continue;
        long long i = num(s["index"]);
        if (i < 0) continue;
        Json name = "?";
        for (const char *k : {"application.name", "application.process.binary", "media.name"})
            if (p[k].truthy()) { name = p[k]; break; }
        Json row = Json::obj({{"id", i}, {"name", name}, {"icon", or_(p["application.icon_name"], "")},
                              {"media", or_(p["media.name"], "")}, {"volume", vol(s)}, {"mute", s["mute"].truthy()}});
        res.emplace_back(lower(name.is_str() ? name.s() : name.dump()), std::move(row));
    }
    std::stable_sort(res.begin(), res.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    Json o = Json::arr();
    for (auto &a : res) o.push(std::move(a.second));
    return o;
}

Json set_app_volume(long long i, double v) {
    long long p = std::clamp<long long>(pct(v), 0, 150);
    return Json::obj({{"ok", sh({"pactl", "set-sink-input-volume", std::to_string(i), std::to_string(p) + "%"}).rc == 0}});
}

Json set_app_mute(long long i, bool m) {
    return Json::obj({{"ok", sh({"pactl", "set-sink-input-mute", std::to_string(i), m ? "1" : "0"}).rc == 0}});
}

Json cards() {
    Json res = Json::arr();
    Json cardlist = list("cards");
    for (auto &c : cardlist.items()) {
        Json profs = profiles(c);
        if (profs.size() < 2) continue;      // one profile: nothing to choose
        Json name = c.has("name") ? c["name"] : Json("");
        res.push(Json::obj({{"name", name}, {"desc", sq(or_(props(c)["device.description"], name))},
                            {"active", or_(c["active_profile"], "")}, {"profiles", profs}}));
    }
    return res;
}

Json set_profile(const std::string &card, const std::string &profile) {
    return Json::obj({{"ok", sh({"pactl", "set-card-profile", card, profile}, 15).rc == 0}});
}

SB_FN("sound.devices", [](const Json &) -> Json { return devices(); });
SB_FN("sound.set_volume", [](const Json &a) -> Json { return set_volume(a[size_t{0}].s(), a[1].s(), a[2].d(0)); });
SB_FN("sound.set_mute", [](const Json &a) -> Json { return set_mute(a[size_t{0}].s(), a[1].s(), a[2].truthy()); });
SB_FN("sound.set_default", [](const Json &a) -> Json { return set_default(a[size_t{0}].s(), a[1].s()); });
SB_FN("sound.apps", [](const Json &) -> Json { return apps(); });
SB_FN("sound.set_app_volume", [](const Json &a) -> Json { return set_app_volume(a[size_t{0}].i(-1), a[1].d(0)); });
SB_FN("sound.set_app_mute", [](const Json &a) -> Json { return set_app_mute(a[size_t{0}].i(-1), a[1].truthy()); });
SB_FN("sound.cards", [](const Json &) -> Json { return cards(); });
SB_FN("sound.set_profile", [](const Json &a) -> Json { return set_profile(pystr(a[size_t{0}]), pystr(a[1])); });

} // namespace ds::settings::sb::sound
