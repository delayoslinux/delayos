// 하는 일: storegames.h 참고. 파이썬 storegames.py 와 같은 검증·같은 결과(JSON 모양)를 내요.
// 부르는 곳: store 앱 게임 화면, delay-store-sbcli.
#include "storegames.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using sk::Json;
namespace ds::store::games {
namespace {

std::string path_env(const char *n, const char *def) { return sk::env(n, def); }
std::string data_path() { return path_env("DELAY_STORE_GAMES", "/usr/share/delayos/store/games.json"); }
std::string data_d() { return path_env("DELAY_STORE_GAMES_D", "/etc/delayos/store/games.d"); }
std::string art_dir() { return path_env("DELAY_STORE_ART", "/usr/share/delayos/store/games"); }
const char *STEAM_FLATPAK = "com.valvesoftware.Steam";

struct Launcher { const char *type, *ref, *name, *bin; };
const Launcher LAUNCHERS[] = {{"lutris", "net.lutris.Lutris", "Lutris", "lutris"},
                              {"heroic", "com.heroicgameslauncher.hgl", "Heroic", "heroic"}};
const Launcher *launcher(const std::string &t) {
    for (auto &l : LAUNCHERS) if (t == l.type) return &l;
    return nullptr;
}
// Flatpak games with a DelayOS launcher
const char *WRAP_REF = "org.vinegarhq.Sober";
const char *WRAP_BIN = "/usr/share/delayos/apps/delaystrap/launch";

// ---- text helpers: Python str.strip()[:limit] counts characters, not bytes
std::string cut(const std::string &s, size_t limit) {
    size_t n = 0, i = 0;
    while (i < s.size()) {
        if (n == limit) break;
        unsigned char c = s[i];
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        n++;
    }
    return s.substr(0, std::min(i, s.size()));
}
size_t nchars(const std::string &s) { size_t n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
std::string S0(const Json &v, size_t limit) { return v.is_str() ? cut(sk::strip(v.s()), limit) : std::string(); }

bool ascii_alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
// ^[a-z0-9][a-z0-9._-]{0,63}$
bool id_ok(const std::string &s) {
    if (s.empty() || s.size() > 64) return false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        bool lw = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (i == 0 ? !lw : !(lw || c == '.' || c == '_' || c == '-')) return false;
    }
    return true;
}
// ^[A-Za-z0-9_][A-Za-z0-9_.-]{2,120}$
bool ref_ok(const std::string &s) {
    if (s.size() < 3 || s.size() > 121) return false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        bool b = ascii_alnum(c) || c == '_';
        if (i == 0 ? !b : !(b || c == '.' || c == '-')) return false;
    }
    return true;
}
bool in_set(char c, const char *extra) { return ascii_alnum(c) || (c && strchr(extra, c)); }
// ^https://[a-z0-9.-]+\.steamstatic\.com/[A-Za-z0-9/_.-]{1,200}\.(jpg|png)$
bool img_ok(const std::string &s) {
    static const std::string pre = "https://";
    if (!sk::starts(s, pre)) return false;
    size_t slash = s.find('/', pre.size());
    if (slash == std::string::npos) return false;
    std::string host = s.substr(pre.size(), slash - pre.size());
    static const std::string suf = ".steamstatic.com";
    if (host.size() <= suf.size() || !sk::ends(host, suf)) return false;
    std::string lead = host.substr(0, host.size() - suf.size());
    for (char c : lead) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return false;
    std::string path = s.substr(slash + 1);
    size_t dot = path.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot + 1);
    if (ext != "jpg" && ext != "png") return false;
    // the greedy class includes '.', so the body before the last ".ext" must be 1..200 chars of the class
    std::string body = path.substr(0, dot);
    if (body.empty() || body.size() > 200) return false;
    for (char c : body) if (!in_set(c, "/_.-")) return false;
    return true;
}
// ^https://[A-Za-z0-9.-]{4,100}(/[A-Za-z0-9/_.~%?=&+-]{0,200})?$
bool page_ok(const std::string &s) {
    static const std::string pre = "https://";
    if (!sk::starts(s, pre)) return false;
    size_t slash = s.find('/', pre.size());
    std::string host = s.substr(pre.size(), slash == std::string::npos ? std::string::npos : slash - pre.size());
    if (host.size() < 4 || host.size() > 100) return false;
    for (char c : host) if (!in_set(c, ".-")) return false;
    if (slash == std::string::npos) return true;
    std::string rest = s.substr(slash + 1);
    if (rest.size() > 200) return false;
    for (char c : rest) if (!in_set(c, "/_.~%?=&+-")) return false;
    return true;
}

struct Game {
    Json j;           // validated entry (the shape of Python _norm)
};

std::mutex g_mu;
std::vector<std::tuple<std::string, long, long>> g_sig;
bool g_have = false;
Json g_doc;           // {categories, games, checked}
std::set<std::string> *g_art = nullptr;

Json art_of(const std::string &gid) {
    if (!g_art) {
        g_art = new std::set<std::string>();
        for (auto &n : sk::list_dir(art_dir())) g_art->insert(n);
    }
    Json r = Json::obj();
    for (const char *k : {"cover", "hero", "logo"}) {
        std::string f = gid + "_" + k + ".webp";
        r.set(k, g_art->count(f) ? art_dir() + "/" + f : std::string());
    }
    return r;
}

bool norm(const Json &d, Json &out) {
    if (!d.is_obj()) return false;
    std::string gid = sk::lower(S0(d["id"], 64));
    std::string name = S0(d["name"], 100);
    std::string plat = S0(d["platform"], 16);
    const Json &how = d["how"].is_obj() ? d["how"] : Json::none();
    std::string typ = S0(how["type"], 16);
    if (!id_ok(gid) || name.empty() || (plat != "native" && plat != "windows" && plat != "unsupported")) return false;
    Json h = Json::obj({{"type", typ}});
    const Json &appid = how["appid"];
    if (appid.type() == Json::Int && appid.i() > 0 && appid.i() < 10000000000LL) h.set("appid", appid.i());
    if (typ == "steam") {
        if (!h.has("appid")) return false;
    } else if (typ == "flatpak") {
        std::string ref = S0(how["ref"], 130);
        h.set("ref", ref);
        if (!ref_ok(ref)) return false;
    } else if (launcher(typ)) {
        const Json &sv = how["service"].truthy() ? how["service"] : how["store"];
        h.set("service", S0(sv, 40));
    } else if (typ == "winmanual") {
        h.set("service", S0(how["service"], 40));
        std::string page = S0(how["page"], 300);
        h.set("page", page_ok(page) ? page : std::string());
    } else if (plat != "unsupported") {
        return false;
    }
    std::string img = S0(d["image"], 300);
    Json cats = Json::arr();
    if (d["cats"].is_arr()) {
        for (auto &x : d["cats"].items()) {
            std::string c = S0(x, 24);
            if (!c.empty()) cats.push(c);
        }
        while (cats.size() > 8) cats.items().pop_back();
    }
    std::string nko = S0(d["name_ko"], 100);
    out = Json::obj({{"id", gid}, {"name", name}, {"nameKo", nko.empty() ? name : nko}, {"pub", S0(d["pub"], 80)},
                     {"cats", cats}, {"platform", plat}, {"verify", d["verify"].type() == Json::Bool && d["verify"].b()},
                     {"free", d["free"].type() == Json::Bool && d["free"].b()}, {"how", h},
                     {"ac", S0(d["ac"], 80)}, {"note", S0(d["note"], 500)}, {"kw", sk::lower(S0(d["kw"], 200))},
                     {"image", img_ok(img) ? img : std::string()}, {"source", S0(d["source"], 300)}});
    Json a = art_of(gid);
    for (auto &kv : a.fields()) out.set(kv.first, kv.second);
    return true;
}

const Json &load() {
    std::lock_guard<std::mutex> lk(g_mu);
    std::vector<std::string> files{data_path()};
    for (auto &f : sk::glob_ext(data_d(), ".json")) files.push_back(f);
    std::vector<std::tuple<std::string, long, long>> sig;
    for (auto &f : files) {
        struct stat st;
        if (stat(f.c_str(), &st) == 0) sig.emplace_back(f, (long)st.st_mtime, (long)st.st_size);
    }
    if (g_have && sig == g_sig) return g_doc;
    Json cats = Json::arr(), games = Json::arr();
    std::set<std::string> seen;
    std::string checked;
    for (auto &[f, mt, size] : sig) {
        (void)mt;
        if (size > 4 * 1024 * 1024) continue;
        bool ok = false;
        Json doc = Json::parse(sk::read_file(f), &ok);
        if (!ok || !doc.is_obj()) continue;
        if (checked.empty()) checked = S0(doc["checked"], 20);
        if (doc["categories"].is_arr()) {
            for (auto &c : doc["categories"].items()) {
                if (!c.is_obj() || S0(c["id"], 24).empty()) continue;
                std::string id = S0(c["id"], 24);
                bool dup = false;
                for (auto &x : cats.items()) if (x["id"].s() == id) dup = true;
                if (dup) continue;
                std::string label = S0(c["label"], 40);
                cats.push(Json::obj({{"id", id}, {"label", label.empty() ? id : label}}));
            }
        }
        if (doc["games"].is_arr()) {
            for (auto &d : doc["games"].items()) {
                Json g;
                if (norm(d, g) && seen.insert(g["id"].s()).second) games.push(std::move(g));
            }
        }
    }
    g_sig = sig;
    g_have = true;
    g_doc = Json::obj({{"categories", cats}, {"games", games}, {"checked", checked}});
    return g_doc;
}

// ---- what is installed
std::set<std::string> flatpaks() {
    std::set<std::string> r;
    for (auto &b : {std::string("/var/lib/flatpak/app"), sk::data_home() + "/flatpak/app"})
        for (auto &n : sk::list_dir(b)) r.insert(n);
    return r;
}
std::vector<std::string> steam_cmd(const std::set<std::string> &have) {
    if (sk::have("steam")) return {"steam"};
    if (have.count(STEAM_FLATPAK)) return {"flatpak", "run", STEAM_FLATPAK};
    return {};
}
std::string realpath_s(const std::string &p) {
    char buf[4096];
    return realpath(p.c_str(), buf) ? std::string(buf) : p;
}
std::vector<std::string> steam_libraries() {
    std::string home = sk::home();
    std::vector<std::string> roots{home + "/.local/share/Steam", home + "/.steam/steam", home + "/.steam/root",
                                   home + "/.var/app/" + STEAM_FLATPAK + "/.local/share/Steam",
                                   home + "/.var/app/" + STEAM_FLATPAK + "/data/Steam"};
    std::vector<std::string> libs;
    for (auto &r : roots) {
        std::string sa = r + "/steamapps";
        if (!sk::is_dir(sa)) continue;
        libs.push_back(sa);
        std::string vdf;
        sk::read_file(sa + "/libraryfolders.vdf", vdf, 256 * 1024);
        // "path"\s+"([^"]+)"
        size_t pos = 0;
        while ((pos = vdf.find("\"path\"", pos)) != std::string::npos) {
            pos += 6;
            size_t q = pos;
            while (q < vdf.size() && isspace((unsigned char)vdf[q])) q++;
            if (q == pos || q >= vdf.size() || vdf[q] != '"') continue;
            size_t e = vdf.find('"', q + 1);
            if (e == std::string::npos || e == q + 1) continue;
            libs.push_back(sk::replace_all(vdf.substr(q + 1, e - q - 1), "\\\\", "/") + "/steamapps");
            pos = e + 1;
        }
    }
    std::set<std::string> seen;
    std::vector<std::string> res;
    for (auto &p : libs) {
        std::string rp = realpath_s(p);
        if (!seen.count(rp) && sk::is_dir(rp)) { seen.insert(rp); res.push_back(rp); }
    }
    return res;
}
std::set<long long> steam_installed_ids() {
    std::set<long long> ids;
    for (auto &lib : steam_libraries()) {
        for (auto &n : sk::list_dir(lib)) {
            // ^appmanifest_(\d+)\.acf$
            if (!sk::starts(n, "appmanifest_") || !sk::ends(n, ".acf")) continue;
            std::string d = n.substr(12, n.size() - 16);
            if (d.empty() || !std::all_of(d.begin(), d.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
            ids.insert(atoll(d.c_str()));
        }
    }
    return ids;
}

struct State {
    std::vector<std::string> steam;
    std::set<long long> steam_ids;
    std::set<std::string> flat;
    std::vector<std::string> lau[2];   // lutris, heroic (empty = missing)
};
State state() {
    State s;
    s.flat = flatpaks();
    s.steam = steam_cmd(s.flat);
    s.steam_ids = steam_installed_ids();
    for (int i = 0; i < 2; i++) {
        const Launcher &l = LAUNCHERS[i];
        if (sk::have(l.bin)) s.lau[i] = {l.bin};
        else if (s.flat.count(l.ref)) s.lau[i] = {"flatpak", "run", l.ref};
    }
    return s;
}
Json argv_of(std::vector<std::string> v, std::initializer_list<std::string> add = {}) {
    for (auto &a : add) v.push_back(a);
    return Json::strs(v);
}

std::string how_text(const Json &g) {
    const Json &h = g["how"];
    std::string t = h["type"].s();
    if (t == "steam") return sk::tr("Steam (Linux용 또는 Proton)");
    if (t == "flatpak") return sk::tr("Flatpak 앱");
    if (const Launcher *l = launcher(t)) return std::string(l->name) + (h["service"].truthy() ? " + " + sk::tr(h["service"].s()) : "");
    if (t == "winmanual") return sk::tr("Windows용 설치 파일 · 딜레이엔진") + (h["service"].truthy() ? " · " + sk::tr(h["service"].s()) : "");
    return "";
}
Json act_obj(std::initializer_list<std::pair<const char *, Json>> l) { return Json::obj(l); }

// returns (installed, act)
std::pair<bool, Json> act(const Json &g, const State &st) {
    const Json &h = g["how"];
    std::string t = h["type"].s();
    std::string play = sk::tr("플레이"), inst = sk::tr("설치");
    if (g["platform"].s() == "unsupported")
        return {false, act_obj({{"kind", "none"}, {"label", sk::tr("지원 안 됨")}, {"icon", ""}})};
    if (t == "steam") {
        long long appid = h["appid"].i();
        if (st.steam_ids.count(appid) && !st.steam.empty())
            return {true, act_obj({{"kind", "run"}, {"label", play}, {"icon", "media-playback-start"},
                                   {"argv", argv_of(st.steam, {sk::fmt("steam://rungameid/%lld", appid)})},
                                   {"toast", sk::tr("Steam에서 게임을 시작합니다")}})};
        if (!st.steam.empty())
            return {false, act_obj({{"kind", "run"}, {"label", inst}, {"icon", "download"},
                                    {"argv", argv_of(st.steam, {sk::fmt("steam://install/%lld", appid)})},
                                    {"toast", sk::tr("Steam에서 설치를 계속하세요")}})};
        return {false, act_obj({{"kind", "dep"}, {"label", inst}, {"icon", "download"},
                                {"dep", Json::obj({{"id", "steam"}, {"name", "Steam"}, {"source", "repo"}, {"pkg", "steam"}})},
                                {"argv", Json::arr({"steam", sk::fmt("steam://install/%lld", appid)})},
                                {"toast", sk::tr("먼저 Steam을 설치합니다. 끝나면 Steam에서 게임 설치가 열립니다.")}})};
    }
    if (t == "flatpak") {
        std::string ref = h["ref"].s();
        if (ref == WRAP_REF && sk::exists(WRAP_BIN)) {
            if (st.flat.count(ref))
                return {true, act_obj({{"kind", "run"}, {"label", play}, {"icon", "media-playback-start"},
                                       {"argv", Json::arr({WRAP_BIN, "--play"})}, {"toast", ""}})};
            return {false, act_obj({{"kind", "run"}, {"label", inst}, {"icon", "download"},
                                    {"argv", Json::arr({WRAP_BIN, "--install"})}, {"toast", ""}})};
        }
        if (st.flat.count(ref))
            return {true, act_obj({{"kind", "run"}, {"label", play}, {"icon", "media-playback-start"},
                                   {"argv", Json::arr({"flatpak", "run", ref})}, {"toast", ""}})};
        return {false, act_obj({{"kind", "flatpak"}, {"label", inst}, {"icon", "download"},
                                {"app", Json::obj({{"id", ref}, {"name", sk::korean() ? g["nameKo"] : g["name"]},
                                                   {"source", "flathub"}, {"pkg", ref}})}})};
    }
    if (const Launcher *l = launcher(t)) {
        const std::vector<std::string> &argv = st.lau[l - LAUNCHERS];
        if (!argv.empty()) {
            std::string svc = h["service"].truthy() ? h["service"].s() : "게임";
            return {false, act_obj({{"kind", "run"}, {"label", sk::fmt(sk::tr("%s 열기").c_str(), l->name)}, {"icon", "window-new"},
                                    {"argv", Json::strs(argv)},
                                    {"toast", sk::fmt(sk::tr("%s에서 %s에 로그인해 설치하세요").c_str(), l->name, sk::tr(svc).c_str())}})};
        }
        return {false, act_obj({{"kind", "flatpak"}, {"label", sk::fmt(sk::tr("%s 설치").c_str(), l->name)}, {"icon", "download"},
                                {"app", Json::obj({{"id", l->ref}, {"name", l->name}, {"source", "flathub"}, {"pkg", l->ref}})}})};
    }
    return {false, act_obj({{"kind", "manual"}, {"label", sk::tr("설치 방법")}, {"icon", "help-about"}})};
}

std::string badge(const std::string &p) {
    return p == "native" ? sk::tr("DelayOS에서 바로") : p == "windows" ? sk::tr("딜레이엔진으로 시도") : sk::tr("지원 안 됨");
}

Json lite(const Json &g, const State &st) {
    auto [installed, a] = act(g, st);
    Json r = Json::obj();
    for (const char *k : {"id", "name", "nameKo", "pub", "cats", "platform", "verify", "free", "ac", "note", "image", "source", "cover", "hero", "logo"})
        r.set(k, g[k]);
    const Json &h = g["how"];
    r.set("installed", installed);
    r.set("act", a);
    r.set("badge", badge(g["platform"].s()));
    r.set("howText", how_text(g));
    r.set("howType", h["type"]);
    r.set("page", h["page"].s());
    r.set("requires", Json::arr());
    r.set("ac", sk::tr(r["ac"].s()));
    r.set("note", sk::tr(r["note"].s()));
    if (!sk::korean()) r.set("nameKo", g["name"]);
    return r;
}

} // namespace

Json view() {
    const Json &doc = load();
    State st = state();
    Json games = Json::arr();
    long long cn = 0, cw = 0, cu = 0;
    for (auto &g : doc["games"].items()) {
        games.push(lite(g, st));
        const std::string &p = g["platform"].s();
        (p == "native" ? cn : p == "windows" ? cw : cu)++;
    }
    Json cats = Json::arr();
    for (auto &c : doc["categories"].items()) cats.push(Json::obj({{"id", c["id"]}, {"label", sk::tr(c["label"].s())}}));
    return Json::obj({{"categories", cats}, {"games", games}, {"checked", doc["checked"]},
                      {"counts", Json::obj({{"native", cn}, {"windows", cw}, {"unsupported", cu}})},
                      {"steam", !st.steam.empty()}});
}

Json search(const std::string &q0, int limit) {
    std::string q = sk::lower(sk::strip(q0));
    if (q.empty()) return Json::arr();
    std::string qn = sk::replace_all(q, " ", "");
    const Json &doc = load();
    struct Hit { int s; size_t i; };
    std::vector<Hit> hits;
    auto has_word = [](const std::string &kw, const std::string &w) {
        for (auto &x : sk::split_ws(kw)) if (x == w) return true;
        return false;
    };
    size_t i = 0;
    for (auto &g : doc["games"].items()) {
        std::string names[2] = {sk::lower(g["nameKo"].s()), sk::lower(g["name"].s())};
        std::string flat[2] = {sk::replace_all(names[0], " ", ""), sk::replace_all(names[1], " ", "")};
        auto any = [&](auto pred) { for (int k = 0; k < 2; k++) if (pred(names[k], flat[k])) return true; return false; };
        int s;
        if (any([&](auto &n, auto &f) { return q == n || qn == f; })) s = 0;
        else if (any([&](auto &n, auto &f) { return sk::starts(n, q) || sk::starts(f, qn); }) || has_word(g["kw"].s(), q)) s = 1;
        else if (any([&](auto &n, auto &f) { return sk::contains(n, q) || sk::contains(f, qn); })) s = 2;
        else if (sk::contains(g["kw"].s(), q) || sk::contains(g["id"].s(), q)) s = 3;
        else if (nchars(q) >= 2 && sk::contains(sk::lower(g["pub"].s()), q)) s = 4;
        else { i++; continue; }
        hits.push_back({s, i++});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.s != b.s ? a.s < b.s : a.i < b.i; });
    if (hits.empty()) return Json::arr();
    State st = state();
    Json r = Json::arr();
    for (size_t k = 0; k < hits.size() && (int)k < limit; k++) r.push(lite(doc["games"][hits[k].i], st));
    return r;
}

Json stats() {
    const Json &doc = load();
    long long t = 0, n = 0, w = 0, u = 0;
    Json verify = Json::arr();
    for (auto &g : doc["games"].items()) {
        t++;
        const std::string &p = g["platform"].s();
        (p == "native" ? n : p == "windows" ? w : u)++;
        if (g["verify"].b()) verify.push(g["id"]);
    }
    return Json::obj({{"total", t}, {"native", n}, {"windows", w}, {"unsupported", u}, {"verify", verify}});
}

} // namespace ds::store::games
