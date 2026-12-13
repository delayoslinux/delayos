// 하는 일: 화면 설정을 읽고 바꿔요. 해상도, 주사율, 배율, 방향, VRR, HDR, 여러 화면 배치, 야간 모드, 밝기.
// 부르는 곳: 설정 페이지 Display (ctx->call("display.…")), 시험 도구 sbcli.
// Port of apps/settings/sb/display.py. Same results: kscreen-doctor -j for outputs and modes, a custom mode
// (CVT reduced) for a common size the monitor does not list, a detached shell that puts the old mode back after
// REVERT_S s unless the page keeps it (confirm_mode), KWin night light in kwinrc, PowerDevil brightness.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unistd.h>
#include "sbkit.h"

namespace ds::settings::sb::display {
namespace {

const int COMMON[][2] = {
    {640, 480}, {720, 480}, {720, 576}, {800, 600}, {1024, 576}, {1024, 768}, {1152, 648}, {1152, 864},
    {1176, 664}, {1280, 720}, {1280, 768}, {1280, 800}, {1280, 960}, {1280, 1024}, {1360, 768}, {1366, 768},
    {1440, 900}, {1440, 1080}, {1600, 900}, {1600, 1024}, {1600, 1200}, {1680, 1050}, {1720, 1080}, {1768, 992},
    {1920, 1080}, {1920, 1200}, {1920, 1440}, {2048, 1152}, {2048, 1536}, {2160, 1440}, {2256, 1504},
    {2304, 1440}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {2560, 1920}, {2560, 2048}, {2880, 1620},
    {2880, 1800}, {3000, 2000}, {3200, 1800}, {3440, 1440}, {3840, 1080}, {3840, 1600}, {3840, 2160},
    {3840, 2400}, {4096, 2160}, {5120, 1440}, {5120, 2160}, {5120, 2880}, {7680, 2160}, {7680, 4320},
};
constexpr int REVERT_S = 20;   // the page counts down 15 s and reverts itself; this is the fallback when Settings is gone

const char *rot_name(int64_t r) {
    switch (r) { case 2: return "left"; case 4: return "inverted"; case 8: return "right"; default: return "normal"; }
}

Json kjson() {
    Run r = sh({"kscreen-doctor", "-j"}, 10);
    bool okp = false;
    Json j = Json::parse(r.out, &okp);
    return okp ? j : Json();
}

const Json *find_out(const Json &data, const std::string &name) {
    for (auto &op : data["outputs"].items())
        if (op["name"].s() == name) return &op;
    return nullptr;
}

std::pair<int, int> msize(const Json &m) { return {int(m["size"]["width"].i()), int(m["size"]["height"].i())}; }
std::string sid(const Json &v) { return v.is_str() ? v.s() : v.is_num() ? std::to_string(v.i()) : std::string(); }
bool connected(const Json &op) { return op.has("connected") ? op["connected"].truthy() : true; }
bool enabled(const Json &op) { return op.has("enabled") ? op["enabled"].truthy() : true; }
double rate_of(const Json &m) { return m["refreshRate"].d(0); }
double round2(double v) { return std::nearbyint(v * 100) / 100; }

const Json *mode_by_id(const Json &op, const std::string &id) {
    for (auto &m : op["modes"].items()) if (sid(m["id"]) == id) return &m;
    return nullptr;
}

// display.py _pick: the mode of size w×h nearest to `rate` (a tie goes to the faster one)
const Json *pick(const Json &op, int w, int h, double rate) {
    const Json *best = nullptr;
    for (auto &m : op["modes"].items()) {
        if (msize(m) != std::make_pair(w, h)) continue;
        if (!best) { best = &m; continue; }
        if (rate <= 0) { if (rate_of(m) > rate_of(*best)) best = &m; continue; }
        double a = std::fabs(rate_of(m) - rate), b = std::fabs(rate_of(*best) - rate);
        if (a < b || (a == b && rate_of(m) > rate_of(*best))) best = &m;
    }
    return best;
}

std::string pref_id(const Json &op) {
    const Json &p = op["preferredModes"];
    return p.is_arr() && p.size() ? sid(p[size_t{0}]) : std::string();
}

struct G { int x, y, w, h; };
G geom(const Json &op) {
    const Json *m = mode_by_id(op, sid(op["currentModeId"]));
    if (!m) {
        m = mode_by_id(op, pref_id(op));
        if (!m && op["modes"].size()) m = &op["modes"][size_t{0}];
    }
    int w = 1920, h = 1080;
    if (m) std::tie(w, h) = msize(*m);
    double sc = op["scale"].d(1.0);
    if (sc == 0) sc = 1.0;
    int64_t rot = op.has("rotation") ? op["rotation"].i(1) : 1;
    if (rot == 2 || rot == 8) std::swap(w, h);
    const Json &pos = op["pos"];
    return {int(pos["x"].i(0)), int(pos["y"].i(0)), int(std::nearbyint(w / sc)), int(std::nearbyint(h / sc))};
}

const char *side(const G &g, const G &p) {
    if (g.x >= p.x + p.w) return "right";
    if (g.x + g.w <= p.x) return "left";
    if (g.y >= p.y + p.h) return "below";
    if (g.y + g.h <= p.y) return "above";
    return "";
}

std::string label(int w, int h) { return std::to_string(w) + " × " + std::to_string(h); }

Json outputs() {
    Json data = kjson();
    if (data.is_null()) return Json::obj({{"outputs", Json::arr()}, {"error", "kscreen-doctor"}});
    std::vector<const Json *> conn;
    for (auto &op : data["outputs"].items()) if (connected(op)) conn.push_back(&op);
    const Json *prim = nullptr;
    for (auto *op : conn) if ((*op)["priority"].i(0) == 1) { prim = op; break; }
    if (!prim && !conn.empty()) prim = conn[0];
    G pg{};
    if (prim) pg = geom(*prim);
    Json res = Json::arr();
    for (auto *opp : conn) {
        const Json &op = *opp;
        const Json *curm = mode_by_id(op, sid(op["currentModeId"]));
        Json curmode;
        int cw = 0, ch = 0;
        if (curm) {
            std::tie(cw, ch) = msize(*curm);
            curmode = Json::obj({{"id", (*curm)["id"]}, {"w", cw}, {"h", ch},
                                 {"r", round2(curm->has("refreshRate") ? rate_of(*curm) : 60)}, {"label", label(cw, ch)}});
        }
        // one entry per size, the fastest mode of it (in first-seen order, as a Python dict)
        std::vector<std::pair<std::pair<int, int>, const Json *>> sizes;
        for (auto &m : op["modes"].items()) {
            auto k = msize(m);
            auto it = std::find_if(sizes.begin(), sizes.end(), [&](auto &e) { return e.first == k; });
            if (it == sizes.end()) sizes.push_back({k, &m});
            else if (rate_of(m) > rate_of(*it->second)) it->second = &m;
        }
        int maxw = 0, maxh = 0;
        for (auto &e : sizes) { maxw = std::max(maxw, e.first.first); maxh = std::max(maxh, e.first.second); }
        struct M { Json j; int w, h; };
        std::vector<M> modes;
        for (auto &e : sizes) {
            auto [w, h] = e.first;
            modes.push_back({Json::obj({{"id", (*e.second)["id"]}, {"w", w}, {"h", h},
                                        {"r", round2(e.second->has("refreshRate") ? rate_of(*e.second) : 60)},
                                        {"label", label(w, h)}, {"custom", false}}), w, h});
        }
        for (auto &c : COMMON) {
            int w = c[0], h = c[1];
            bool have_it = std::any_of(sizes.begin(), sizes.end(), [&](auto &e) { return e.first == std::make_pair(w, h); });
            if (!have_it && w <= maxw && h <= maxh)
                modes.push_back({Json::obj({{"id", ""}, {"w", w}, {"h", h}, {"r", 0}, {"label", label(w, h)}, {"custom", true}}), w, h});
        }
        std::stable_sort(modes.begin(), modes.end(), [](const M &a, const M &b) {
            long long pa = (long long)a.w * a.h, pb = (long long)b.w * b.h;
            if (pa != pb) return pa > pb;
            return a.w > b.w;
        });
        if (const Json *pm = mode_by_id(op, pref_id(op))) {
            auto pk = msize(*pm);
            std::stable_sort(modes.begin(), modes.end(), [&](const M &a, const M &b) {
                return (std::make_pair(a.w, a.h) == pk ? 0 : 1) < (std::make_pair(b.w, b.h) == pk ? 0 : 1);
            });
        }
        Json mj = Json::arr();
        for (auto &m : modes) mj.push(std::move(m.j));
        Json rates = Json::arr();
        if (curm) {
            std::vector<const Json *> all;
            for (auto &m : op["modes"].items()) all.push_back(&m);
            std::stable_sort(all.begin(), all.end(), [](const Json *a, const Json *b) { return rate_of(*a) > rate_of(*b); });
            std::vector<long long> seen;
            for (auto *m : all) {
                if (msize(*m) != std::make_pair(cw, ch)) continue;
                long long r = (long long)std::nearbyint(m->has("refreshRate") ? rate_of(*m) : 60);
                if (std::find(seen.begin(), seen.end(), r) != seen.end()) continue;
                seen.push_back(r);
                rates.push(r);
            }
        }
        std::string sd;
        if (prim && opp != prim && enabled(op)) sd = side(geom(op), pg);
        res.push(Json::obj({
            {"name", op["name"]}, {"id", op["id"]},
            {"enabled", op.has("enabled") ? op["enabled"] : Json(true)},
            {"primary", op["priority"].i(0) == 1},
            {"scale", op.has("scale") ? op["scale"] : Json(1.0)},
            {"rotation", rot_name(op.has("rotation") ? op["rotation"].i(1) : 1)},
            {"current", curmode}, {"modes", mj}, {"rates", rates},
            {"vrr", op.has("vrrPolicy") ? op["vrrPolicy"] : Json(0)}, {"vrrCapable", op.has("vrrPolicy")},
            {"hdr", op["hdr"].truthy()}, {"hdrCapable", op.has("hdr")},
            {"wcg", op["wcg"].truthy()}, {"wcgCapable", op.has("wcg")},
            {"type", op.has("type") ? op["type"] : Json("")},
            {"side", sd},
        }));
    }
    return Json::obj({{"outputs", res}});
}

std::string keep_file(const std::string &token) {
    std::string d = env("XDG_RUNTIME_DIR");
    return (d.empty() ? std::string("/tmp") : d) + "/delay-display-keep." + token;
}

// the revert runs in a detached shell: it also works when the screen is black and Settings is closed
std::string arm_revert(const std::string &name, const std::string &old_id) {
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::string token = std::to_string(getpid()) + std::to_string(ms);
    std::string script = "sleep " + std::to_string(REVERT_S) +
                         "; if [ -e \"$1\" ]; then rm -f \"$1\"; else kscreen-doctor \"output.$2.mode.$3\"; fi";
    if (!detach({"sh", "-c", script, "delay-display-revert", keep_file(token), name, old_id})) return "";
    return token;
}

bool digits(const std::string &s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }

Json confirm_mode(const std::string &token) {
    if (digits(token) && !write_file(keep_file(token), "")) return ok(false);
    return ok(true);
}

bool kd(const std::vector<std::string> &args) {
    std::vector<std::string> a{"kscreen-doctor"};
    a.insert(a.end(), args.begin(), args.end());
    return sh(a, 15).rc == 0;
}

Json set_mode(const std::string &name, int w, int h, double rate) {
    Json data = kjson();
    const Json *op = find_out(data, name);
    if (!op) return Json::obj({{"ok", false}, {"error", "no output"}});
    std::string old = sid((*op)["currentModeId"]);
    const Json *oldm = mode_by_id(*op, old);
    if (rate == 0 && oldm) rate = rate_of(*oldm);
    const Json *m = pick(*op, w, h, rate);
    bool custom = false;
    Json data2;
    if (!m) {
        double base = rate != 0 ? rate : (oldm && oldm->has("refreshRate") ? rate_of(*oldm) : 60);
        long long mhz = (long long)std::nearbyint(base * 1000);
        if (!kd({"output." + name + ".addCustomMode." + std::to_string(w) + "." + std::to_string(h) + "." + std::to_string(mhz) + ".reduced"}))
            return Json::obj({{"ok", false}, {"error", "custom mode"}});
        data2 = kjson();
        const Json *op2 = find_out(data2, name);
        m = op2 ? pick(*op2, w, h, rate) : nullptr;
        if (!m) return Json::obj({{"ok", false}, {"error", "custom mode"}});
        custom = true;
    }
    std::string mid = sid((*m)["id"]);
    if (mid == old) return Json::obj({{"ok", true}, {"old", old}, {"token", ""}});
    if (!kd({"output." + name + ".mode." + mid})) return ok(false);
    std::string token = arm_revert(name, old);
    return Json::obj({{"ok", true}, {"old", old}, {"token", token}, {"custom", custom},
                      {"rate", (long long)std::nearbyint(rate_of(*m))}});
}

Json set_rate(const std::string &name, double rate) {
    Json data = kjson();
    const Json *op = find_out(data, name);
    if (!op) return ok(false);
    std::string old = sid((*op)["currentModeId"]);
    const Json *oldm = mode_by_id(*op, old);
    if (!oldm) return ok(false);
    auto [w, h] = msize(*oldm);
    const Json *m = pick(*op, w, h, rate);
    if (!m || sid((*m)["id"]) == old) return Json::obj({{"ok", m != nullptr}, {"old", old}, {"token", ""}});
    if (!kd({"output." + name + ".mode." + sid((*m)["id"])})) return ok(false);
    return Json::obj({{"ok", true}, {"old", old}, {"token", arm_revert(name, old)}});
}

Json onoff(const std::string &name, const char *key, bool on) {
    Json data = kjson();
    const Json *op = find_out(data, name);
    if (!op || !op->has(key)) return Json::obj({{"ok", false}, {"error", "unsupported"}});
    return ok(kd({"output." + name + "." + key + "." + (on ? "enable" : "disable")}));
}

Json set_enabled(const std::string &name, bool on) {
    Json data = kjson();
    if (!find_out(data, name)) return Json::obj({{"ok", false}, {"error", "unknown"}});
    if (!on) {
        bool others = false;
        for (auto &o : data["outputs"].items())
            if (connected(o) && enabled(o) && o["name"].s() != name) others = true;
        if (!others) return Json::obj({{"ok", false}, {"error", "last"}});
    }
    return ok(kd({"output." + name + "." + (on ? "enable" : "disable")}));
}

Json set_position(const std::string &name, const std::string &sd) {
    if (sd != "left" && sd != "right" && sd != "above" && sd != "below") return Json::obj({{"ok", false}, {"error", "side"}});
    Json data = kjson();
    std::vector<const Json *> conn;
    for (auto &op : data["outputs"].items()) if (connected(op) && enabled(op)) conn.push_back(&op);
    const Json *me = nullptr, *prim = nullptr;
    for (auto *op : conn) if ((*op)["name"].s() == name) { me = op; break; }
    for (auto *op : conn) if ((*op)["priority"].i(0) == 1) { prim = op; break; }
    if (!me || !prim || me == prim) return Json::obj({{"ok", false}, {"error", "unknown"}});
    G p = geom(*prim), g = geom(*me);
    std::pair<int, int> nw = sd == "left" ? std::make_pair(p.x - g.w, p.y) : sd == "right" ? std::make_pair(p.x + p.w, p.y)
                           : sd == "above" ? std::make_pair(p.x, p.y - g.h) : std::make_pair(p.x, p.y + p.h);
    std::vector<std::pair<std::string, std::pair<int, int>>> pos;
    for (auto *op : conn) {
        G q = geom(*op);
        pos.push_back({(*op)["name"].s(), (*op)["name"].s() == name ? nw : std::make_pair(q.x, q.y)});
    }
    int mx = 0, my = 0;
    bool first = true;
    for (auto &e : pos) {
        if (first || e.second.first < mx) mx = e.second.first;
        if (first || e.second.second < my) my = e.second.second;
        first = false;
    }
    std::vector<std::string> args;
    for (auto &e : pos)
        args.push_back("output." + e.first + ".position." + std::to_string(e.second.first - mx) + "," + std::to_string(e.second.second - my));
    return ok(kd(args));
}

Json nightlight() {
    bool active = kread("kwinrc", "NightColor", "Active", "false") == "true";
    long long temp = 4500;
    std::string t = strip(kread("kwinrc", "NightColor", "NightTemperature", "4500"));
    if (!t.empty()) {
        char *e = nullptr;
        long long v = strtoll(t.c_str(), &e, 10);
        if (e && *e == 0) temp = v;
    }
    return Json::obj({{"active", active}, {"temp", temp}, {"mode", kread("kwinrc", "NightColor", "Mode", "Automatic")}});
}

Json set_nightlight(bool active, const Json &temp) {
    kwrite("kwinrc", "NightColor", "Active", active ? "true" : "false");
    if (temp.truthy()) kwrite("kwinrc", "NightColor", "NightTemperature", std::to_string(temp.i()));
    sh({"qdbus6", "org.kde.KWin", "/KWin", "reconfigure"});
    return ok(true);
}

const std::vector<std::string> BRIGHT = {"qdbus6", "org.kde.Solid.PowerManagement",
                                         "/org/kde/Solid/PowerManagement/Actions/BrightnessControl"};
std::vector<std::string> bq(const char *m) { auto v = BRIGHT; v.push_back(m); return v; }

bool to_ll(const std::string &s, long long &v) {
    std::string t = strip(s);
    if (t.empty()) return false;
    char *e = nullptr;
    v = strtoll(t.c_str(), &e, 10);
    return e && *e == 0;
}

Json brightness() {
    std::string mx, cur;
    parallel({[&] { mx = out(bq("brightnessMax")); }, [&] { cur = out(bq("brightness")); }});
    long long a, b;
    if (to_ll(mx, a) && to_ll(cur, b) && a != 0) return Json::obj({{"available", a > 0}, {"value", double(b) / double(a)}});
    return Json::obj({{"available", false}, {"value", 1.0}});
}

Json set_brightness(double v) {
    long long mx;
    if (to_ll(out(bq("brightnessMax")), mx)) {
        auto a = bq("setBrightnessSilent");
        a.push_back(std::to_string((long long)std::nearbyint(v * double(mx))));
        sh(a);
    }
    return ok(true);
}

double num(const Json &v) { return v.is_str() ? strtod(v.s().c_str(), nullptr) : v.d(0); }

} // namespace

SB_FN("display.outputs", [](const Json &) -> Json { return outputs(); });
SB_FN("display.confirm_mode", [](const Json &a) -> Json { return confirm_mode(a[size_t{0}].is_str() ? a[size_t{0}].s() : sid(a[size_t{0}])); });
SB_FN("display.revert_mode", [](const Json &a) -> Json { return ok(kd({"output." + a[size_t{0}].s() + ".mode." + sid(a[size_t{1}])})); });
SB_FN("display.set_mode", [](const Json &a) -> Json { return set_mode(a[size_t{0}].s(), int(num(a[size_t{1}])), int(num(a[size_t{2}])), num(a[size_t{3}])); });
SB_FN("display.set_rate", [](const Json &a) -> Json { return set_rate(a[size_t{0}].s(), num(a[size_t{1}])); });
SB_FN("display.set_scale", [](const Json &a) -> Json {
    const Json &s = a[size_t{1}];
    std::string v = s.is_str() ? s.s() : s.type() == Json::Int ? std::to_string(s.i()) : Json(s).dump();
    return ok(kd({"output." + a[size_t{0}].s() + ".scale." + v}));
});
SB_FN("display.set_rotation", [](const Json &a) -> Json { return ok(kd({"output." + a[size_t{0}].s() + ".rotation." + a[size_t{1}].s()})); });
SB_FN("display.set_vrr", [](const Json &a) -> Json { return ok(kd({"output." + a[size_t{0}].s() + ".vrrpolicy." + sid(a[size_t{1}])})); });
SB_FN("display.set_hdr", [](const Json &a) -> Json { return onoff(a[size_t{0}].s(), "hdr", a[size_t{1}].truthy()); });
SB_FN("display.set_wcg", [](const Json &a) -> Json { return onoff(a[size_t{0}].s(), "wcg", a[size_t{1}].truthy()); });
SB_FN("display.set_primary", [](const Json &a) -> Json { return ok(kd({"output." + a[size_t{0}].s() + ".priority.1"})); });
SB_FN("display.set_enabled", [](const Json &a) -> Json { return set_enabled(a[size_t{0}].s(), a[size_t{1}].truthy()); });
SB_FN("display.set_position", [](const Json &a) -> Json { return set_position(a[size_t{0}].s(), a[size_t{1}].s()); });
SB_FN("display.nightlight", [](const Json &) -> Json { return nightlight(); });
SB_FN("display.set_nightlight", [](const Json &a) -> Json { return set_nightlight(a[size_t{0}].truthy(), a[size_t{1}]); });
SB_FN("display.brightness", [](const Json &) -> Json { return brightness(); });
SB_FN("display.set_brightness", [](const Json &a) -> Json { return set_brightness(num(a[size_t{0}])); });

} // namespace ds::settings::sb::display
