// Game controls settings: ~/.config/delayos/gamecontrols.json, shared with delay-gamecontrols.
// Port of gamecontrols / set_gamecontrols in apps/settings/sb/appsupport.py. The file keeps its key order (Json
// keeps insertion order, like a Python dict) and is written in json.dump(..., ensure_ascii=False, indent=1)'s
// format, so delay-gamecontrols and a diff against the Python see the same file.
#include "gamecontrols.h"

namespace ds::settings::sb::gamecontrols {
namespace {

std::string gc_file() { return home() + "/.config/delayos/gamecontrols.json"; }

Json gc_default() {
    return Json::obj({
        {"enabled", true},
        {"autoOn", true},
        {"showKeys", true},
        {"aimSpeed", 0.45},
        {"games", Json::arr({Json::obj({{"package", "com.dts.freefiremax"}, {"name", "Free Fire MAX"},
                                        {"layout", "DelayOS 배치"}})})},
    });
}

// json.dump(d, f, ensure_ascii=False, indent=1): one item per line, one space per level, ", " never used
void pretty(const Json &j, int depth, std::string &o) {
    auto nl = [&](int d) { o += '\n'; o.append((size_t)d, ' '); };
    if (j.is_arr() && j.size()) {
        o += '[';
        for (size_t i = 0; i < j.items().size(); ++i) {
            if (i) o += ',';
            nl(depth + 1);
            pretty(j.items()[i], depth + 1, o);
        }
        nl(depth);
        o += ']';
    } else if (j.is_obj() && j.size()) {
        o += '{';
        bool first = true;
        for (auto &[k, v] : j.fields()) {
            if (!first) o += ',';
            first = false;
            nl(depth + 1);
            o += Json(k).dump();
            o += ": ";
            pretty(v, depth + 1, o);
        }
        nl(depth);
        o += '}';
    } else {
        o += j.dump();   // scalars, [] and {}
    }
}

} // namespace

// the file with missing keys filled in (appended, like dict.setdefault); the defaults on any error
Json gamecontrols() {
    std::string s;
    // json.load refuses a UTF-8 BOM
    if (!read_file(gc_file(), s) || starts(s, "\xEF\xBB\xBF")) return gc_default();
    bool good = false;
    Json d = Json::parse(s, &good);
    if (!good || !d.is_obj()) return gc_default();
    const Json def = gc_default();   // kept alive: fields() is a reference into it
    for (auto &[k, v] : def.fields())
        if (!d.has(k)) d.set(k, v);
    return d;
}

Json set_gamecontrols(const std::string &key, const Json &value) {
    Json d = gamecontrols();
    d.set(key, value);
    std::string f = gc_file();
    // the Python raised on these (the bridge answered {error}); no exceptions here
    if (!mkdirs(dirname(f))) return err("cannot create " + dirname(f));
    std::string text;
    pretty(d, 0, text);
    // a temporary file renamed over it: delay-gamecontrols reads this file while Settings writes it
    if (!write_file(f, text)) return err("cannot write " + f);
    return d;
}

// CLI test table (sbcli), named after the Python module path
SB_FN("appsupport.gamecontrols", [](const Json &) -> Json { return gamecontrols(); });
SB_FN("appsupport.set_gamecontrols", [](const Json &a) -> Json { return set_gamecontrols(a[size_t{0}].s(), a[1]); });

} // namespace ds::settings::sb::gamecontrols
