// 하는 일: macback.store_view 의 C++ 판 (macapps.json 표를 분류별로 묶고, 설치 후보마다 설치됨/아이콘을 채워요).
// 부르는 곳: store/pages2.cpp (Mac 앱 화면), store/sbcli.cpp (시험)
#include "macback.h"
#include <set>
#include "storeback.h"

namespace ds::store::macback {
using sk::Json;

static std::string table_path() {
    const char *e = getenv("DELAY_MACAPPS_JSON");
    return e && *e ? e : "/usr/share/delayos/apps/macapps/macapps.json";
}
static Json cand(const Json &c, const ds::store::back::Installed &inst, const std::string &def) {
    const std::string src = c["source"].s(), pkg = c["pkg"].s();
    Json a = src != "aur" ? ds::store::back::brief(pkg) : Json();
    std::string nm = c["name"].truthy() ? sk::tr(c["name"].s()) : "";
    if (nm.empty()) nm = a.is_obj() && a["name"].truthy() ? a["name"].s() : (def.empty() ? pkg : def);
    std::string icon = a.is_obj() ? a["icon"].s() : "";
    if (icon.empty()) icon = pkg;
    Json r = Json::obj({{"id", pkg}, {"source", src}, {"pkg", pkg}, {"name", nm}, {"icon", icon},
                        {"summary", a.is_obj() ? a["summary"].s() : ""}, {"nogui", c["nogui"].truthy()}});
    r.set("installed", src == "flathub" ? inst.flatpak.count(sk::lower(pkg)) > 0 : inst.repo.count(pkg) > 0);
    return r;
}

Json store_view() {
    Json tbl = sk::Json::parse(sk::read_file(table_path()));
    const Json &apps = tbl["apps"];
    auto inst = ds::store::back::installed_set();
    static std::set<std::string> repo_names;
    static bool have_names = false;
    auto offerable = [&](const Json &c) {
        if (c["source"].s() != "repo" || c["installed"].b()) return true;
        if (!have_names) {
            for (auto &n : sk::split(sk::pyout({"pacman", "-Slq"}, 20), '\n')) if (!n.empty()) repo_names.insert(n);
            have_names = true;
        }
        return repo_names.empty() || repo_names.count(c["pkg"].s()) > 0;
    };
    Json cats = Json::arr();
    std::vector<std::string> order;
    std::vector<Json> lists;
    for (auto &e : apps.items()) {
        const std::string name = sk::tr(e["name"].s());
        Json r = Json::obj({{"name", name}, {"cat", sk::tr(e["cat"].s())}, {"note", e["note"].truthy() ? sk::tr(e["note"].s()) : ""},
                            {"win", e["win"].s()}, {"web", e["web"].s()}, {"link", e["link"].s()}});
        const Json &b = e["builtin"];
        if (b.is_obj()) {
            Json bb = b;
            bb.set("label", b["label"].truthy() ? sk::tr(b["label"].s()) : "");
            r.set("builtin", bb);
        } else r.set("builtin", b.is_null() ? Json("") : b);
        Json lin = Json::arr(), alt = Json::arr();
        for (auto &c : e["linux"].items()) { Json x = cand(c, inst, name); if (offerable(x)) lin.push(x); }
        for (auto &c : e["alt"].items()) { Json x = cand(c, inst, ""); if (offerable(x)) alt.push(x); }
        // installed first (stable)
        Json lin2 = Json::arr();
        for (auto &c : lin.items()) if (c["installed"].b()) lin2.push(c);
        for (auto &c : lin.items()) if (!c["installed"].b()) lin2.push(c);
        r.set("linux", lin2); r.set("alt", alt);
        const char *v = lin2.size() ? "linux" : r["builtin"].truthy() ? "builtin" : r["link"].truthy() ? "link" : alt.size() ? "alt"
                      : r["win"].truthy() ? "win" : r["web"].truthy() ? "web" : "none";
        r.set("verdict", v);
        const std::string cat = r["cat"].s();
        size_t k = 0;
        while (k < order.size() && order[k] != cat) k++;
        if (k == order.size()) { order.push_back(cat); lists.push_back(Json::arr()); }
        lists[k].push(r);
    }
    for (size_t i = 0; i < order.size(); i++) cats.push(Json::obj({{"label", order[i]}, {"apps", lists[i]}}));
    return Json::obj({{"count", apps.size()}, {"cats", cats}});
}
} // namespace ds::store::macback
