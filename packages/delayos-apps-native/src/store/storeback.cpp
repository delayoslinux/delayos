// 하는 일: storeback.h 참고. 파이썬 storeback.py 와 같은 검사·같은 순서·같은 결과(JSON 모양)를 내요.
// 부르는 곳: store 앱 화면, delay-store-sbcli.
#include "storeback.h"
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <expat.h>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sys/stat.h>
#include <thread>
#include <sys/utsname.h>
#include <unistd.h>
#include <unordered_map>
#include <zlib.h>

using sk::Json;
namespace ds::store::back {
std::atomic<long> jobs_done{0};
namespace {

const int INDEX_V = 4;
const char *SWCAT = "/usr/share/swcatalog";
std::string LANGC() { return sk::korean() ? "ko" : "en"; }
std::string cache_dir() { return sk::home() + "/.cache/delayos/store"; }
std::string catalog_path() { return sk::env("DELAY_STORE_CATALOG", "/usr/share/delayos/store/catalog.json"); }
std::string recommended_path() { return sk::env("DELAY_STORE_RECOMMENDED", "/usr/share/delayos/store/recommended.json"); }

const char *TRENDING[] = {"com.usebottles.bottles", "io.github.ilya_zlobintsev.LACT", "net.davidotek.pupgui2", "com.vysp3r.ProtonPlus",
    "org.prismlauncher.PrismLauncher", "io.github.flattool.Warehouse", "com.github.tchx84.Flatseal", "org.signal.Signal",
    "md.obsidian.Obsidian", "com.visualstudio.code", "org.blender.Blender", "org.kde.kdenlive"};
const char *HERO_IDS[] = {"com.valvesoftware.Steam", "com.discordapp.Discord", "org.libreoffice.LibreOffice", "org.gimp.GIMP",
    "org.mozilla.firefox", "com.google.Chrome", "org.telegram.desktop", "com.spotify.Client"};
struct Nat { const char *id, *pkg, *desktop; };
const Nat NATIVE[] = {{"com.google.chrome", "google-chrome", "google-chrome"}, {"org.mozilla.firefox", "firefox", "firefox"}};
const Nat *native_of(const std::string &lid) {
    for (auto &n : NATIVE) if (lid == n.id) return &n;
    return nullptr;
}

struct Cat { const char *id, *label; std::vector<const char *> as; bool has_as; };
const std::vector<Cat> &categories() {
    static std::vector<Cat> c;
    static std::vector<std::string> keep;
    if (c.empty()) {
        auto L = [&](const char *ko) -> const char * { keep.push_back(sk::tr(ko)); return keep.back().c_str(); };
        keep.reserve(16);
        c = {{"popular", L("인기"), {}, false}, {"Browsers", L("브라우저"), {"WebBrowser"}, true},
             {"Chat", L("채팅"), {"Chat", "InstantMessaging"}, true}, {"Media", L("음악과 동영상"), {"AudioVideo", "Audio", "Video"}, true},
             {"Office", L("오피스"), {"Office"}, true}, {"Creative", L("사진과 디자인"), {"Graphics", "Photography"}, true},
             {"Development", L("개발"), {"Development", "IDE"}, true}, {"Hardware", L("하드웨어"), {"HardwareSettings", "Monitor"}, true},
             {"Utilities", L("도구"), {"Utility", "System"}, true}, {"Gaming", L("게임 도구"), {"Game"}, true},
             {"Education", L("교육"), {"Education", "Science"}, true}};
    }
    return c;
}
std::string cat_label(const std::string &cid) {
    for (auto &c : categories()) if (cid == c.id) return c.label;
    return cid;
}
std::string old_cat(const std::string &c) {
    if (c == "Game") return "Gaming";
    if (c == "Graphics") return "Creative";
    if (c == "AudioVideo") return "Media";
    if (c == "Network") return "Browsers";
    if (c == "Utility") return "Utilities";
    return c;
}

// ------------------------------------------------------------------ text helpers
size_t nchars(const std::string &s) { size_t n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
// Python str.lower() for the scripts that matter here (ASCII, Latin-1/Extended-A, Greek, Cyrillic)
std::string ulower(const std::string &s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        if (c < 0x80) { o += (c >= 'A' && c <= 'Z') ? char(c + 32) : char(c); i++; continue; }
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            unsigned cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F);
            unsigned lo = cp;
            if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) lo = cp + 32;
            else if ((cp >= 0x100 && cp <= 0x137 && cp != 0x130) || (cp >= 0x14A && cp <= 0x177)) lo = cp | 1;
            else if ((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E)) lo = (cp & 1) ? cp + 1 : cp;
            else if (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) lo = cp + 32;
            else if (cp >= 0x410 && cp <= 0x42F) lo = cp + 32;
            else if (cp >= 0x400 && cp <= 0x40F) lo = cp + 80;
            o += char(0xC0 | (lo >> 6));
            o += char(0x80 | (lo & 0x3F));
            i += 2;
            continue;
        }
        size_t n = (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        o.append(s, i, n);
        i += n;
    }
    return o;
}
bool alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool cls(char c, const char *extra) { return alnum(c) || (c && strchr(extra, c)); }
// ^[A-Za-z0-9][A-Za-z0-9._+-]{0,127}$
bool id_ok(const std::string &s) {
    if (s.empty() || s.size() > 128 || !alnum(s[0])) return false;
    for (char c : s) if (!cls(c, "._+-")) return false;
    return true;
}
// ^[a-z0-9@_+][a-z0-9@._+-]*( [a-z0-9@_+][a-z0-9@._+-]*)*$
bool pkg_ok(const std::string &s) {
    if (s.empty()) return false;
    bool start = true;
    for (char c : s) {
        if (c == ' ') { if (start) return false; start = true; continue; }
        bool lw = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '@' || c == '_' || c == '+';
        if (!(lw || (!start && (c == '.' || c == '-')))) return false;
        start = false;
    }
    return !start;
}
// ^[A-Za-z0-9_][A-Za-z0-9_.-]{2,120}$
bool fp_ok(const std::string &s) {
    if (s.size() < 3 || s.size() > 121 || !(alnum(s[0]) || s[0] == '_')) return false;
    for (size_t i = 1; i < s.size(); i++) if (!cls(s[i], "_.-")) return false;
    return true;
}
// ^https://[A-Za-z0-9.-]+(/[A-Za-z0-9/_.~%?=&+:-]*)?$
bool url_ok(const std::string &s) {
    if (!sk::starts(s, "https://")) return false;
    size_t slash = s.find('/', 8);
    std::string host = s.substr(8, slash == std::string::npos ? std::string::npos : slash - 8);
    if (host.empty()) return false;
    for (char c : host) if (!cls(c, ".-")) return false;
    if (slash == std::string::npos) return true;
    for (size_t i = slash + 1; i < s.size(); i++) if (!cls(s[i], "/_.~%?=&+:-")) return false;
    return true;
}
std::string norm_ws(const std::string &s) { return sk::join(sk::split_ws(s), " "); }
// str(v or "")
std::string pystr(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Int: return j.i() ? std::to_string(j.i()) : "";
    case Json::Num: return j.d() != 0 ? sk::fmt("%g", j.d()) : "";
    case Json::Bool: return j.b() ? "True" : "";
    default: return "";
    }
}
std::string txt(const Json &v) {
    if (v.is_obj()) {
        std::string l = LANGC();
        for (const char *k : {l.c_str(), "en", "ko"}) { std::string s = pystr(v[k]); if (!s.empty()) return s; }
        return "";
    }
    return v.is_str() ? v.s() : "";
}
std::string txt_all(const Json &v) {
    if (v.is_obj()) {
        std::vector<std::string> p;
        for (auto &kv : v.fields()) p.push_back(kv.second.is_str() ? kv.second.s() : kv.second.dump());
        return sk::join(p, " ");
    }
    return v.is_str() ? v.s() : "";
}

// ------------------------------------------------------------------ the app record
struct Alt { bool on = false; std::string source, pkg, desktop, bin; };
struct App {
    std::string desktop, bin, id, name, summary, dev, icon, kw, source, pkg, desc, license, home, version;
    std::vector<std::string> cats, shots;
    bool verified = false;
    Alt alt;
    bool catalog = false, popular = false, cli = false;      // catalogue fields (absent = null in the answers)
    std::string pkgs, url, ccat;
    long long size = 0;
    size_t off = 0, len = 0;      // where this app sits in index.json: desc, shots, license, home and version are read from there when a page needs them
};
Json strs_json(const std::vector<std::string> &v) { return Json::strs(v); }
Json alt_json(const Alt &a) { return Json::obj({{"source", a.source}, {"pkg", a.pkg}, {"desktop", a.desktop}, {"bin", a.bin}}); }
// the Python dict of an index app (all keys that dict has)
Json app_json(const App &a) {
    Json j = Json::obj({{"desktop", a.desktop}, {"bin", a.bin}, {"id", a.id}, {"name", a.name}, {"summary", a.summary}, {"dev", a.dev},
                        {"cats", strs_json(a.cats)}, {"icon", a.icon}, {"kw", a.kw}, {"source", a.source}, {"pkg", a.pkg}, {"desc", a.desc},
                        {"shots", strs_json(a.shots)}, {"license", a.license}, {"home", a.home}, {"version", a.version}, {"verified", a.verified}});
    if (a.alt.on) j.set("alt", alt_json(a.alt));
    if (a.catalog) {
        j.set("pkgs", a.pkgs); j.set("url", a.url); j.set("catalog", true); j.set("ccat", a.ccat);
        j.set("popular", a.popular); j.set("size", a.size); j.set("cli", a.cli);
    }
    return j;
}
App app_from_json(const Json &j, bool light = false) {
    App a;
    a.desktop = j["desktop"].str(); a.bin = j["bin"].str(); a.id = j["id"].str(); a.name = j["name"].str();
    a.summary = j["summary"].str(); a.dev = j["dev"].str(); a.icon = j["icon"].str(); a.kw = j["kw"].str();
    a.source = j["source"].str(); a.pkg = j["pkg"].str(); a.verified = j["verified"].b();
    if (!light) {
        a.desc = j["desc"].str(); a.license = j["license"].str(); a.home = j["home"].str(); a.version = j["version"].str();
        for (auto &x : j["shots"].items()) a.shots.push_back(x.str());
    }
    for (auto &x : j["cats"].items()) a.cats.push_back(x.str());
    const Json &al = j["alt"];
    if (al.is_obj()) { a.alt = {true, al["source"].str(), al["pkg"].str(), al["desktop"].str(), al["bin"].str()}; }
    return a;
}

// insertion-ordered dict (Python dict: replacing a key keeps its place; pop leaves a hole)
struct Index {
    std::vector<App> items;
    std::vector<char> live;
    std::unordered_map<std::string, size_t> pos;
    App *get(const std::string &k) { auto it = pos.find(k); return it == pos.end() ? nullptr : &items[it->second]; }
    void put(const std::string &k, App a) {
        auto it = pos.find(k);
        if (it != pos.end()) { items[it->second] = std::move(a); return; }
        pos[k] = items.size(); items.push_back(std::move(a)); live.push_back(1);
    }
    void pop(const std::string &k) {
        auto it = pos.find(k);
        if (it == pos.end()) return;
        live[it->second] = 0; items[it->second] = App(); pos.erase(it);
    }
    template <class F> void each(F f) { for (size_t i = 0; i < items.size(); i++) if (live[i]) f(items[i]); }
    size_t count() const { return pos.size(); }
};

// ------------------------------------------------------------------ AppStream parse (expat)
struct LocT { bool has_lang; std::string lang, text; };
struct Frame {
    std::string name, text, lang, type, width, key, version;
    bool has_lang = false, child = false;
};
struct DescPart { bool has_lang; std::string lang, tag, text; std::vector<LocT> li; };
struct DescEl { bool has_lang; std::string lang; std::vector<DescPart> parts; };
struct ShotImg { std::string type, width, text; bool has_type; };
struct Comp {
    std::string type, id, bundle, pkgname, license, binary, version, desktop;
    bool seen_id = false, seen_bundle = false, seen_pkg = false, seen_lic = false, seen_bin = false, seen_rel = false, seen_launch = false;
    std::vector<LocT> names, summaries, devnames, dev_in;
    int developers = 0;
    std::vector<std::string> cats, kws;
    struct Ic { std::string type, width, text; };
    std::vector<Ic> icons;
    std::map<std::string, std::string> urls;
    std::vector<DescEl> descs;
    std::vector<std::vector<ShotImg>> shots;
    bool verified = false;
};

struct Parser {
    XML_Parser xp;
    std::vector<Frame> st;
    int comp_depth = -1;
    Comp c;
    std::vector<std::string> icon_dirs;
    std::string source;
    std::vector<std::pair<std::string, App>> out;
    std::string itext;
    int itext_depth = -1;
    DescEl *cur_desc = nullptr;

    static std::string attr(const char **a, const char *k) {
        for (; a && *a; a += 2) if (!strcmp(a[0], k)) return a[1];
        return "";
    }
    static bool has_attr(const char **a, const char *k) {
        for (; a && *a; a += 2) if (!strcmp(a[0], k)) return true;
        return false;
    }
    const Frame *parent(int up = 1) const { int i = (int)st.size() - 1 - up; return i >= 0 ? &st[i] : nullptr; }

    void start(const char *name, const char **a) {
        if (!st.empty()) st.back().child = true;
        Frame f;
        f.name = name;
        f.lang = attr(a, "xml:lang"); f.has_lang = has_attr(a, "xml:lang");
        f.type = attr(a, "type"); f.width = attr(a, "width"); f.key = attr(a, "key"); f.version = attr(a, "version");
        st.push_back(std::move(f));
        int d = (int)st.size() - 1;
        if (comp_depth < 0 && !strcmp(name, "component")) {
            comp_depth = d;
            c = Comp();
            c.type = st[d].type;
            itext_depth = -1;
            return;
        }
        if (comp_depth < 0) return;
        int rel = d - comp_depth;
        const std::string &n = st[d].name;
        if (rel == 1 && n == "description") {
            c.descs.push_back({st[d].has_lang, st[d].lang, {}});
        } else if (rel == 1 && n == "developer") {
            c.developers++;
        } else if (rel == 1 && n == "screenshots") {
        } else if (rel == 2 && n == "screenshot" && st[d - 1].name == "screenshots") {
            c.shots.emplace_back();
        } else if (rel == 3 && n == "image" && st[d - 1].name == "screenshot" && st[d - 2].name == "screenshots") {
        }
        if (rel == 2 && (n == "p" || n == "ul" || n == "ol") && st[d - 1].name == "description") {
            DescEl &de = c.descs.back();
            de.parts.push_back({st[d].has_lang, st[d].lang, n, "", {}});
            if (n == "p") { itext.clear(); itext_depth = d; }
        } else if (rel == 3 && n == "li" && st[d - 1].name != "" && (st[d - 1].name == "ul" || st[d - 1].name == "ol") && st[d - 2].name == "description") {
            itext.clear(); itext_depth = d;
        }
    }
    void chars(const char *s, int len) {
        if (comp_depth < 0 || st.empty()) return;
        if (itext_depth >= 0) itext.append(s, len);
        Frame &f = st.back();
        if (!f.child) f.text.append(s, len);
    }
    void end(const char *) {
        int d = (int)st.size() - 1;
        if (comp_depth < 0) { st.pop_back(); return; }
        Frame f = std::move(st.back());
        int rel = d - comp_depth;
        const std::string &n = f.name;
        const Frame *p = d > 0 ? &st[d - 1] : nullptr;
        if (rel == 0) {
            finish();
            comp_depth = -1;
        } else if (rel == 1) {
            if (n == "id" && !c.seen_id) { c.seen_id = true; c.id = f.text; }
            else if (n == "name") c.names.push_back({f.has_lang, f.lang, f.text});
            else if (n == "summary") c.summaries.push_back({f.has_lang, f.lang, f.text});
            else if (n == "developer_name") c.devnames.push_back({f.has_lang, f.lang, f.text});
            else if (n == "bundle" && !c.seen_bundle) { c.seen_bundle = true; c.bundle = f.text; }
            else if (n == "pkgname" && !c.seen_pkg) { c.seen_pkg = true; c.pkgname = f.text; }
            else if (n == "project_license" && !c.seen_lic) { c.seen_lic = true; c.license = f.text; }
            else if (n == "icon") c.icons.push_back({f.type, f.width, f.text});
            else if (n == "url") c.urls[f.type] = sk::strip(f.text);
            else if (n == "launchable" && f.type == "desktop-id" && !f.text.empty() && !c.seen_launch) {
                c.seen_launch = true;
                std::string t = sk::strip(f.text);
                c.desktop = sk::ends(t, ".desktop") ? t.substr(0, t.size() - 8) : t;
            }
        } else if (rel == 2) {
            const std::string &pn = p->name;
            if (pn == "developer" && n == "name" && c.developers == 1) c.dev_in.push_back({f.has_lang, f.lang, f.text});
            else if (pn == "categories" && n == "category" && !f.text.empty()) c.cats.push_back(f.text);
            else if (pn == "keywords" && n == "keyword") c.kws.push_back(f.text);
            else if (pn == "releases" && n == "release" && !c.seen_rel) { c.seen_rel = true; c.version = f.version; }
            else if (pn == "provides" && n == "binary" && !c.seen_bin) { c.seen_bin = true; c.binary = sk::strip(f.text); }
            else if (pn == "custom" && n == "value" && f.key == "flathub::verification::verified" && f.text == "true") c.verified = true;
            else if (pn == "description" && (n == "p")) { c.descs.back().parts.back().text = itext; itext_depth = -1; }
        } else if (rel == 3) {
            const std::string &pn = p->name;
            if (pn == "screenshot" && n == "image" && d >= 2 && st[d - 2].name == "screenshots")
                c.shots.back().push_back({f.type, f.width, sk::strip(f.text), !f.type.empty()});
            else if (n == "li" && (pn == "ul" || pn == "ol") && d >= 2 && st[d - 2].name == "description") {
                c.descs.back().parts.back().li.push_back({f.has_lang, f.lang, itext});
                itext_depth = -1;
            }
        }
        st.pop_back();
    }
    // _loc(): the text of the best matching element
    static std::string loc(const std::vector<LocT> &v, const std::string &L) {
        const LocT *best = nullptr, *base = nullptr;
        for (auto &x : v) {
            if (x.has_lang && (x.lang == L || x.lang == L + "_KR")) best = &x;
            else if (!x.has_lang && !base) base = &x;
        }
        const LocT *c = best ? best : base;
        return c ? sk::strip(c->text) : "";
    }
    static std::string text_of(const std::string &s) { return sk::join(sk::split_ws(s), " "); }
    std::string desc() {
        std::string L = LANGC();
        const DescEl *best = nullptr, *base = nullptr;
        for (auto &d : c.descs) {
            if (d.has_lang && (d.lang == L || d.lang == L + "_KR")) best = &d;
            else if (!d.has_lang && !base) base = &d;
        }
        const DescEl *d = best ? best : base;
        if (!d) return "";
        std::vector<std::string> parts;
        for (auto &p : d->parts) {
            if (p.has_lang && p.lang != L) continue;
            if (p.tag == "p") parts.push_back(text_of(p.text));
            else for (auto &li : p.li) if (!li.has_lang || li.lang == L) parts.push_back("• " + text_of(li.text));
        }
        std::vector<std::string> keep;
        for (auto &x : parts) if (!x.empty()) keep.push_back(x);
        return sk::join(keep, "\n");
    }
    void finish() {
        if (c.type != "desktop-application" && c.type != "desktop" && c.type != "console-application" && c.type != "web-application") return;
        std::string cid = sk::strip(c.id);
        if (sk::ends(cid, ".desktop")) cid = cid.substr(0, cid.size() - 8);
        std::string L = LANGC();
        std::string name = loc(c.names, L);
        if (cid.empty() || name.empty()) return;
        App a;
        a.summary = loc(c.summaries, L);
        std::string dev = c.developers ? loc(c.dev_in, L) : "";
        if (dev.empty()) dev = loc(c.devnames, L);
        a.dev = sk::strip(dev);
        a.cats = c.cats;
        std::string icon;
        for (auto &ic : c.icons) {
            if (ic.type == "cached" && !ic.text.empty()) {
                std::string w = ic.width.empty() ? "64" : ic.width;
                std::string t = sk::strip(ic.text);
                for (auto &d : icon_dirs) {
                    for (const std::string &size : {std::string("128x128"), w + "x" + w, std::string("64x64")}) {
                        std::string p = d + "/" + size + "/" + t;
                        if (sk::exists(p)) { icon = p; break; }
                    }
                    if (!icon.empty()) break;
                }
            } else if (ic.type == "remote" && !ic.text.empty() && icon.empty()) icon = sk::strip(ic.text);
            else if (ic.type == "stock" && !ic.text.empty() && icon.empty()) icon = sk::strip(ic.text);
            if (!icon.empty() && icon[0] == '/') break;
        }
        a.icon = icon;
        a.kw = sk::join(c.kws, " ");
        a.id = cid; a.name = name; a.source = source;
        size_t slashes = std::count(c.bundle.begin(), c.bundle.end(), '/');
        if (source == "repo") a.pkg = c.pkgname;
        else a.pkg = slashes >= 2 ? sk::split(c.bundle, '/')[1] : cid;
        a.desktop = c.desktop;
        a.bin = c.type == "console-application" ? c.binary : "";
        a.desc = desc();
        for (auto &imgs : c.shots) {
            const ShotImg *pick = nullptr;
            for (auto &im : imgs) { int w = atoi(im.width.c_str()); if (im.type == "thumbnail" && w >= 500 && w <= 1300) { pick = &im; break; } }
            if (!pick) {
                for (auto &im : imgs) if (!im.has_type || im.type == "source") { pick = &im; break; }
                if (!pick && !imgs.empty()) pick = &imgs[0];
            }
            if (pick && !pick->text.empty()) a.shots.push_back(pick->text);
            if (a.shots.size() >= 6) break;
        }
        a.license = c.license;
        auto h = c.urls.find("homepage");
        a.home = h == c.urls.end() ? "" : h->second;
        a.version = c.version;
        a.verified = c.verified;
        if (source == "repo" && c.pkgname.empty()) return;
        out.emplace_back(ulower(cid), std::move(a));
    }
};
void XMLCALL on_start(void *u, const XML_Char *n, const XML_Char **a) { ((Parser *)u)->start(n, (const char **)a); }
void XMLCALL on_end(void *u, const XML_Char *n) { ((Parser *)u)->end(n); }
void XMLCALL on_chars(void *u, const XML_Char *s, int l) { ((Parser *)u)->chars(s, l); }

// a half-downloaded or damaged file ends the list instead of the whole index build
void parse_file(const std::string &path, const std::string &source, const std::vector<std::string> &icon_dirs, Index &apps) {
    gzFile f = gzopen(path.c_str(), "rb");
    if (!f) return;
    Parser ps;
    ps.icon_dirs = icon_dirs;
    ps.source = source;
    ps.xp = XML_ParserCreate(nullptr);
    XML_SetUserData(ps.xp, &ps);
    XML_SetElementHandler(ps.xp, on_start, on_end);
    XML_SetCharacterDataHandler(ps.xp, on_chars);
    std::vector<char> buf(1 << 16);
    for (;;) {
        int n = gzread(f, buf.data(), (unsigned)buf.size());
        if (n < 0) break;
        if (XML_Parse(ps.xp, buf.data(), n, n == 0) == XML_STATUS_ERROR) break;
        if (n == 0) break;
    }
    XML_ParserFree(ps.xp);
    gzclose(f);
    for (auto &kv : ps.out) apps.put(kv.first, std::move(kv.second));
}

// ------------------------------------------------------------------ state
std::mutex g_lock;
struct State {
    Index apps;
    std::vector<std::string> order;
    bool ready = false, refreshing = false;
    std::atomic<bool> refresh_busy{false};            // the background refresh is running (the index is not dropped meanwhile)
    unsigned gen = 0;                                 // bumped when `apps` is replaced (maps below are rebuilt)
    std::unordered_map<std::string, App *> by_pkg, by_alt;
    unsigned maps_gen = ~0u;
    struct Row { std::string n, id, summ; const std::string *kw; App *a; };   // kw: the app's own keyword text, made lower case in place
    std::vector<Row> rows;
    unsigned rows_gen = ~0u;
    std::string cache_file;                           // index.json as the lazy app fields were taken from it
    long long cache_size = 0, cache_mtime = 0;
    long long last_use = 0;                           // seconds (steady clock) of the last request that needed the index
} S;

std::string flathub_dir() {
    struct utsname u;
    std::string machine = uname(&u) == 0 ? u.machine : "x86_64";
    for (std::string base : {std::string("/var/lib/flatpak/appstream/flathub"), sk::home() + "/.local/share/flatpak/appstream/flathub"}) {
        std::string d = base + "/" + machine + "/active";
        if (sk::is_dir(d)) return d;
    }
    return "";
}
Json read_json(const std::string &path) {
    bool ok = false;
    std::string t;
    if (!sk::read_file(path, t)) return Json();
    Json j = Json::parse(t, &ok);
    return ok ? j : Json();
}
long mtime_of(const std::string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 ? (long)st.st_mtime : 0;
}
std::vector<std::string> repo_files() { return sk::glob_ext(std::string(SWCAT) + "/xml", ".xml.gz"); }
std::vector<std::pair<std::string, long>> sources_sig() {
    std::vector<std::string> files;
    std::string d = flathub_dir();
    if (!d.empty()) for (auto &f : sk::list_dir(d)) if (sk::starts(f, "appstream.xml")) files.push_back(d + "/" + f);
    for (auto &f : repo_files()) files.push_back(f);
    std::sort(files.begin(), files.end());
    std::vector<std::pair<std::string, long>> r;
    for (auto &f : files) r.emplace_back(f, mtime_of(f));
    return r;
}
Json sig_json(const std::vector<std::pair<std::string, long>> &s) {
    Json j = Json::arr();
    for (auto &x : s) j.push(Json::arr({x.first, (long long)x.second}));
    return j;
}
bool has_nvidia() {
    for (auto &d : sk::list_dir("/sys/bus/pci/devices")) {
        std::string base = "/sys/bus/pci/devices/" + d;
        if (sk::lower(sk::strip(sk::read_file(base + "/vendor"))) != "0x10de") continue;
        if (sk::starts(sk::lower(sk::strip(sk::read_file(base + "/class"))), "0x03")) return true;
    }
    return false;
}

// ------------------------------------------------------------------ catalogue merge
// false when the entry is not valid; *base_out is the index app it replaces (or null)
bool make_entry(const Json &e, Index &apps, const std::unordered_map<std::string, App *> &by_pkg, App &out, App **base_out) {
    *base_out = nullptr;
    if (!e.is_obj()) return false;
    std::string aid = pystr(e["id"]);
    std::string s = e["source"].is_str() ? e["source"].s() : "";
    std::string src = s == "flathub" || s == "flatpak" ? "flathub" : s == "repo" || s == "delayos" ? "repo" : s == "engine" ? "engine" : s == "web" ? "web" : "";
    if (!id_ok(aid) || src.empty()) return false;
    std::string pkg = norm_ws(pystr(e["pkg"]));
    std::string url = pystr(e["url"]);
    if (src == "flathub") {
        if (pkg.empty()) pkg = aid;
        if (!fp_ok(pkg)) return false;
    } else if (src == "repo") {
        if (!pkg_ok(pkg)) return false;
    } else if (!url_ok(url)) {
        return false;
    }
    std::string first = pkg.empty() ? "" : sk::split_ws(pkg)[0];
    App *base = apps.get(ulower(aid));
    if (!base && !first.empty()) { auto it = by_pkg.find(ulower(first)); if (it != by_pkg.end()) base = it->second; }
    App a = base ? *base : App();
    if (base && base->source != src) {
        Alt old = a.alt;
        a.alt = {true, base->source, base->pkg, base->desktop, base->bin};
        if (old.on && old.source == src) { a.desktop = old.desktop; a.bin = old.bin; } else { a.desktop.clear(); a.bin.clear(); }
    }
    std::string nm = pystr(e["name"]);
    if (nm.empty()) nm = a.name;
    if (nm.empty()) nm = aid;
    a.id = aid; a.name = nm; a.source = src; a.pkg = first; a.pkgs = pkg; a.url = url; a.catalog = true;
    std::string summ = txt(e["summary"]);
    if (!summ.empty()) a.summary = summ;
    if (a.desc.empty()) a.desc = a.summary;
    std::string icon = pystr(e["icon"]);
    if (!icon.empty() && !(a.icon.size() && a.icon[0] == '/')) a.icon = icon;
    std::string cc = pystr(e["category"]);
    if (!cc.empty()) a.ccat = cc;
    if (e.has("popular")) a.popular = e["popular"].truthy();
    if (e.has("size")) {
        const Json &z = e["size"];
        long long v = 0;
        if (z.type() == Json::Int) v = z.i();
        else if (z.type() == Json::Num) v = (long long)z.d();
        else if (z.is_str()) { char *end; v = strtoll(z.s().c_str(), &end, 10); if (*end || z.s().empty()) v = 0; }
        else if (z.type() == Json::Bool) v = z.b();
        a.size = std::max(0LL, v);
    }
    if (e.has("cli")) a.cli = e["cli"].truthy();
    if (e["desktop"].truthy() && a.desktop.empty()) a.desktop = pystr(e["desktop"]);
    if (e["bin"].truthy() && a.bin.empty()) a.bin = pystr(e["bin"]);
    std::vector<std::string> kwp;
    for (const std::string &x : {a.kw, txt_all(e["summary"]), a.name}) if (!x.empty()) kwp.push_back(x);
    a.kw = sk::join(kwp, " ");
    out = std::move(a);
    *base_out = base;
    return true;
}
std::string lang_extra(const Json &e) {
    const Json &lp = e["langPkgs"];
    if (!lp.is_obj()) return "";
    std::string code = sk::korean() ? "ko" : sk::lower(sk::split(sk::locale_code(), '_')[0]);
    const Json &v = lp[code];
    if (!v.is_str()) return "";
    std::string n = norm_ws(v.s());
    return pkg_ok(n.empty() ? "-" : n) ? n : "";
}
// "aur" becomes the repository package when a sync repository has it, else the app's Flathub version
bool rec_norm(const Json &e0, Index &apps, Json &e) {
    if (!e0.is_obj()) return false;
    e = e0;
    std::string pkg = norm_ws(pystr(e["pkg"]));
    if (e["source"].is_str() && e["source"].s() == "aur") {
        if (!pkg.empty() && pkg_ok(pkg) && sk::sh({"pacman", "-Si", sk::split_ws(pkg)[0]}, 20).rc == 0) {
            e.set("source", "repo");
        } else {
            App *fl = apps.get(ulower(pystr(e["id"])));
            if (fl && fl->source == "flathub") { e.set("source", "flathub"); e.set("pkg", fl->pkg); }
            else if (fl && fl->alt.on && fl->alt.source == "flathub") { e.set("source", "flathub"); e.set("pkg", fl->alt.pkg); }
        }
    }
    if (e["source"].is_str() && (e["source"].s() == "repo" || e["source"].s() == "delayos")) {
        std::string extra = lang_extra(e);
        if (!extra.empty()) e.set("pkg", pkg + " " + extra);
    }
    return true;
}
Json catalog_json() {
    Json d = read_json(catalog_path());
    if (!d.is_obj() || !d["apps"].is_arr()) return Json::obj({{"apps", Json::arr()}, {"categories", Json::arr()}});
    return d;
}
std::vector<std::string> apply_catalog(Index &apps) {
    std::unordered_map<std::string, App *> by_pkg;
    apps.each([&](App &x) { by_pkg.emplace(ulower(x.pkg), &x); });
    std::vector<std::string> order;
    Json cat = catalog_json();
    std::vector<Json> entries(cat["apps"].items().begin(), cat["apps"].items().end());
    Json recd = read_json(recommended_path());
    std::set<std::string> ids;
    for (auto &e : entries) if (e.is_obj()) ids.insert(ulower(pystr(e["id"])));
    if (recd.is_obj() && recd["apps"].is_arr()) {
        for (auto &e : recd["apps"].items()) {
            if (e.is_obj() && !ids.count(ulower(pystr(e["id"])))) {
                Json n;
                entries.push_back(rec_norm(e, apps, n) ? n : Json());
            }
        }
    }
    int nv = -1;
    for (auto &e : entries) {
        if (e.is_obj() && e["requires"].is_str() && e["requires"].s() == "nvidia") {
            if (nv < 0) nv = has_nvidia();
            if (!nv) continue;
        }
        App a, *base;
        if (!make_entry(e, apps, by_pkg, a, &base)) continue;
        if (base && ulower(base->id) != ulower(a.id)) apps.pop(ulower(base->id));
        std::string key = ulower(a.id);
        apps.put(key, std::move(a));
        order.push_back(key);
    }
    return order;
}

// ------------------------------------------------------------------ installed state
std::mutex g_inst;
struct InstLast { double started = 0; long gen = -1; bool have = false; Installed v; } g_last;
double mono() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
std::set<std::string> flatpak_apps() {
    std::set<std::string> ids;
    if (!sk::env("FLATPAK_SYSTEM_DIR").empty() || !sk::env("FLATPAK_USER_DIR").empty() || !sk::list_dir("/etc/flatpak/installations.d").empty()) {
        for (auto &l : sk::lines(sk::pyout({"flatpak", "list", "--app", "--columns=application"}, 20))) { std::string t = sk::strip(l); if (!t.empty()) ids.insert(t); }
        return ids;
    }
    for (std::string base : {std::string("/var/lib/flatpak/app"), sk::data_home() + "/flatpak/app"})
        for (auto &n : sk::list_dir(base)) if (sk::exists(base + "/" + n + "/current/active")) ids.insert(n);
    return ids;
}
std::set<std::string> pacman_names() {
    std::set<std::string> names;
    for (auto &d : sk::list_dir("/var/lib/pacman/local")) {
        size_t a = d.rfind('-');
        if (a == std::string::npos || a == 0) continue;
        size_t b = d.rfind('-', a - 1);
        if (b == std::string::npos || b == 0) continue;
        names.insert(d.substr(0, b));
    }
    if (!names.empty()) return names;
    for (auto &l : sk::lines(sk::pyout({"pacman", "-Qq"}, 20))) { std::string t = sk::strip(l); if (!t.empty()) names.insert(t); }
    return names;
}
std::set<std::string> lower_set(const std::set<std::string> &in) {
    std::set<std::string> r;
    for (auto &x : in) r.insert(ulower(x));
    return r;
}

void native_swap(const App &a, const Installed &inst, std::string &source, std::string &pkg) {
    const Nat *nat = native_of(ulower(a.id));
    if (nat && inst.repo.count(nat->pkg) && !inst.flatpak.count(ulower(a.pkg))) { source = "repo"; pkg = nat->pkg; }
}
bool is_installed(const App &a, const Installed &inst) {
    if (a.source == "engine" || a.source == "web") return false;
    if (a.source == "flathub" && inst.flatpak.count(ulower(a.pkg))) return true;
    if (a.source == "repo" && inst.repo.count(a.pkg)) return true;
    if (a.alt.on && (a.alt.source == "flathub" ? inst.flatpak.count(ulower(a.alt.pkg)) : inst.repo.count(a.alt.pkg))) return true;
    const Nat *nat = native_of(ulower(a.id));
    return nat && inst.repo.count(nat->pkg);
}
// the fields that are not kept in memory (desc, shots, license, home, version): read this app's slice of index.json again
void fill_heavy(App &a) {
    if (!a.len || S.cache_file.empty()) return;
    struct stat st;
    if (stat(S.cache_file.c_str(), &st) != 0 || st.st_size != S.cache_size || st.st_mtime != S.cache_mtime) {
        if (a.desc.empty()) a.desc = a.summary;
        return;
    }
    FILE *f = fopen(S.cache_file.c_str(), "rb");
    if (!f) return;
    std::string buf(a.len, '\0');
    bool ok = fseek(f, (long)a.off, SEEK_SET) == 0 && fread(buf.data(), 1, a.len, f) == a.len;
    fclose(f);
    if (!ok) return;
    Json j = Json::parse(buf);
    if (!j.is_obj()) return;
    App b = app_from_json(j);
    a.desc = std::move(b.desc); a.shots = std::move(b.shots); a.license = std::move(b.license); a.home = std::move(b.home); a.version = std::move(b.version);
}
Json lite(const App &a, const Installed &inst) {
    Json r = Json::obj({{"id", a.id}, {"name", a.name}, {"summary", a.summary}, {"dev", a.dev}, {"icon", a.icon}, {"source", a.source},
                        {"pkg", a.pkg}, {"verified", a.verified}});
    if (a.catalog) { r.set("size", a.size); r.set("pkgs", a.pkgs); r.set("url", a.url); r.set("ccat", a.ccat); r.set("cli", a.cli); }
    else for (const char *k : {"size", "pkgs", "url", "ccat", "cli"}) r.set(k, Json());
    r.set("installed", is_installed(a, inst));
    std::string src = a.source, pkg = a.pkg;
    native_swap(a, inst, src, pkg);
    r.set("source", src); r.set("pkg", pkg);
    return r;
}
void ensure_maps() {
    if (S.maps_gen == S.gen) return;
    S.by_pkg.clear(); S.by_alt.clear();
    S.apps.each([&](App &x) { S.by_pkg.emplace(ulower(x.pkg), &x); S.by_alt.emplace(ulower(x.alt.on ? x.alt.pkg : ""), &x); });
    S.maps_gen = S.gen;
}
App *get_app(const std::string &app_id) {
    std::string q = ulower(app_id);
    if (App *a = S.apps.get(q)) return a;
    ensure_maps();
    auto it = S.by_pkg.find(q);
    if (it != S.by_pkg.end()) return it->second;
    auto it2 = S.by_alt.find(q);
    return it2 == S.by_alt.end() ? nullptr : it2->second;
}
std::vector<App *> cat_apps() {
    std::vector<App *> r;
    for (auto &k : S.order) if (App *a = S.apps.get(k)) r.push_back(a);
    return r;
}
Json status_nolock() {
    return Json::obj({{"ready", S.ready}, {"count", (long long)S.apps.count()}, {"flathub", !flathub_dir().empty()},
                      {"repo", !repo_files().empty()}});
}
void index_ready_apps(Index &&apps, std::vector<std::string> order) {
    S.apps = std::move(apps);
    S.order = std::move(order);
    S.gen++;
    S.ready = true;
}
} // namespace

// ------------------------------------------------------------------ public
Json online() {
    bool first = true;
    for (auto &l : sk::lines(sk::read_file("/proc/net/route"))) {
        if (first) { first = false; continue; }
        auto p = sk::split_ws(l);
        if (p.size() > 3 && p[1] == "00000000" && (strtol(p[3].c_str(), nullptr, 16) & 1)) return Json::obj({{"online", true}});
    }
    for (auto &l : sk::lines(sk::read_file("/proc/net/ipv6_route"))) {
        auto p = sk::split_ws(l);
        if (p.size() > 9 && p[0] == std::string(32, '0') && p[1] == "00" && p[9] != "lo" && (strtol(p[8].c_str(), nullptr, 16) & 1)) return Json::obj({{"online", true}});
    }
    return Json::obj({{"online", false}});
}

bool refresh_appstream(int timeout) {
    std::string d = flathub_dir();
    if (d.empty() || (double)time(nullptr) - (double)mtime_of(d) > 3 * 86400) {
        if (online()["online"].b()) sk::sh({"flatpak", "update", "--appstream", "flathub", "--noninteractive"}, timeout);
    }
    return !flathub_dir().empty();
}

Json build_index(bool force);
namespace {
// once per run, in the background: fetch the catalog when missing or older than three days, rebuild if it changed
void refresh_later() {
    if (S.refreshing) return;
    S.refreshing = true;
    std::thread([] {
        S.refresh_busy = true;
        auto sig = sources_sig();
        refresh_appstream();
        if (sources_sig() != sig) build_index(true);
        S.refresh_busy = false;
    }).detach();
}
} // namespace

Json build_index(bool force) {
    std::lock_guard<std::mutex> lk(g_lock);
    S.last_use = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (S.ready && !force) return status_nolock();
    sk::mkdirs(cache_dir());
    std::string cache = cache_dir() + "/index.json";
    auto sig = sources_sig();
    if (!force && sk::exists(cache)) {
        Index apps;
        bool pok = false;
        Json c;
        {
            std::string txt = sk::read_file(cache);
            c = Json::parse_members(txt, "apps", [&](const std::string &k, Json &&v, size_t b, size_t e) { App a = app_from_json(v, true); a.off = b; a.len = e - b; apps.put(k, std::move(a)); }, &pok);
        }
        if (pok && c.is_obj() && c["sig"] == sig_json(sig) && c["v"].i() == INDEX_V && (c.has("lang") ? c["lang"].str() : "ko") == LANGC() && c["apps"].is_obj()) {
            c = Json();
            { struct stat st; if (stat(cache.c_str(), &st) == 0) { S.cache_file = cache; S.cache_size = st.st_size; S.cache_mtime = st.st_mtime; } }
            auto order = apply_catalog(apps);
            index_ready_apps(std::move(apps), std::move(order));
            refresh_later();
            return status_nolock();
        }
    }
    // first start: the window waits for this, so the catalog download gets 25 s here
    refresh_appstream(25);
    refresh_later();
    Index apps;
    for (auto &x : repo_files()) {
        std::string repo_name = sk::split(sk::basename(x), '.')[0];
        parse_file(x, "repo", {std::string(SWCAT) + "/icons/archlinux-arch-" + repo_name}, apps);
    }
    std::string d = flathub_dir();
    if (!d.empty()) {
        std::string fx = sk::exists(d + "/appstream.xml.gz") ? d + "/appstream.xml.gz" : sk::exists(d + "/appstream.xml") ? d + "/appstream.xml" : "";
        if (!fx.empty()) {
            Index fl;
            parse_file(fx, "flathub", {d + "/icons"}, fl);
            std::vector<std::string> keys(fl.items.size());
            for (auto &kv : fl.pos) keys[kv.second] = kv.first;
            for (size_t i = 0; i < fl.items.size(); i++) {
                if (!fl.live[i]) continue;
                App &a = fl.items[i];
                if (App *r = apps.get(keys[i])) {
                    a.alt = {true, "repo", r->pkg, r->desktop, r->bin};
                    if (!(a.icon.size() && a.icon[0] == '/') && r->icon.size() && r->icon[0] == '/') a.icon = r->icon;
                }
                apps.put(keys[i], std::move(a));
            }
        }
    }
    // the cache holds the AppStream data only; the catalogue is merged in at every start
    {
        Json ja = Json::obj();
        std::vector<std::string> keys(apps.items.size());
        for (auto &kv : apps.pos) keys[kv.second] = kv.first;
        for (size_t i = 0; i < apps.items.size(); i++) if (apps.live[i]) ja.set(keys[i], app_json(apps.items[i]));
        Json doc = Json::obj({{"v", INDEX_V}, {"lang", LANGC()}, {"sig", sig_json(sources_sig())}, {"apps", ja}});
        sk::write_file(cache, doc.dump(), 0644);
    }
    auto order = apply_catalog(apps);
    index_ready_apps(std::move(apps), std::move(order));
    return status_nolock();
}
Json status() { std::lock_guard<std::mutex> lk(g_lock); return status_nolock(); }
Json catalog_doc() { return catalog_json(); }

Installed installed_set() {
    long gen = jobs_done.load();
    std::lock_guard<std::mutex> lk(g_inst);
    if (g_last.have && g_last.gen == gen && mono() - g_last.started < 0.25) return g_last.v;
    double started = mono();
    Installed r;
    r.flatpak = lower_set(flatpak_apps());
    r.repo = pacman_names();
    g_last = {started, gen, true, r};
    return r;
}
Json installed_ids() {
    Installed i = installed_set();
    Json f = Json::arr(), r = Json::arr();
    for (auto &x : i.flatpak) f.push(x);
    for (auto &x : i.repo) r.push(x);
    return Json::obj({{"flatpak", f}, {"repo", r}});
}

Json home() {
    build_index(false);
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    auto cat = cat_apps();
    Json popular = Json::arr();
    for (App *a : cat) if (a->popular) popular.push(lite(*a, inst));
    Json rows = Json::arr();
    for (const char *cid : {"Browsers", "Chat", "Media", "Creative", "Gaming", "Development"}) {
        Json lst = Json::arr();
        for (App *a : cat) { if (a->ccat == cid) { lst.push(lite(*a, inst)); if (lst.size() >= 6) break; } }
        if (lst.size()) rows.push(Json::obj({{"id", cid}, {"label", cat_label(cid)}, {"apps", lst}}));
    }
    Json icons = Json::obj();
    for (const char *k : HERO_IDS) { App *a = get_app(k); icons.set(k, a ? a->icon : std::string()); }
    Json cats = Json::arr();
    for (auto &c : categories()) cats.push(Json::obj({{"id", c.id}, {"label", c.label}}));
    return Json::obj({{"popular", popular}, {"essentials", popular}, {"rows", rows}, {"icons", icons}, {"categories", cats}, {"status", status_nolock()}});
}

Json category(const std::string &cid0, int limit) {
    build_index(false);
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    std::string cid = old_cat(cid0);
    auto cat = cat_apps();
    std::vector<App *> lst;
    if (cid == "popular") {
        for (App *a : cat) if (a->popular) lst.push_back(a);
        for (App *a : cat) if (!a->popular) lst.push_back(a);
    } else if (cid == "trending") {
        for (const char *i : TRENDING) lst.push_back(get_app(i));
    } else if (cid == "Windows") {
        for (App *a : cat) if (a->source == "engine") lst.push_back(a);
    } else {
        std::vector<std::string> cats;
        for (auto &c : categories()) if (cid == c.id && c.has_as) for (auto *x : c.as) cats.push_back(x);
        if (cats.empty()) cats = {cid};
        for (App *a : cat) if (a->ccat == cid) lst.push_back(a);
        std::vector<App *> rest;
        S.apps.each([&](App &a) {
            if (a.catalog) return;
            for (auto &c : cats) if (std::find(a.cats.begin(), a.cats.end(), c) != a.cats.end()) { rest.push_back(&a); return; }
        });
        std::stable_sort(rest.begin(), rest.end(), [](App *x, App *y) {
            bool vx = !x->verified, vy = !y->verified, fx = x->source != "flathub", fy = y->source != "flathub";
            if (vx != vy) return vx < vy;
            if (fx != fy) return fx < fy;
            return ulower(x->name) < ulower(y->name);
        });
        for (App *a : rest) lst.push_back(a);
    }
    Json apps = Json::arr();
    std::vector<App *> kept;
    for (App *a : lst) if (a) kept.push_back(a);        // Python drops None first, then slices
    for (size_t i = 0; i < kept.size() && (int)i < limit; i++) apps.push(lite(*kept[i], inst));
    return Json::obj({{"id", cid}, {"apps", apps}});
}

Json recommended() {
    build_index(false);
    Installed inst = installed_set();
    Json d = read_json(recommended_path());
    std::lock_guard<std::mutex> lk(g_lock);
    Json res = Json::arr();
    if (!(d.is_obj() && d["apps"].is_arr())) return Json::obj({{"apps", res}});
    ensure_maps();
    for (auto &e : d["apps"].items()) {
        Json n;
        if (!rec_norm(e, S.apps, n)) continue;
        App a, *base;
        if (make_entry(n, S.apps, S.by_pkg, a, &base)) { res.push(lite(a, inst)); continue; }
        std::string pkg = norm_ws(pystr(n["pkg"]));
        if (n["source"].is_str() && n["source"].s() == "aur" && id_ok(pystr(n["id"])) && pkg_ok(pkg.empty() ? "-" : pkg)) {
            App *b = get_app(pystr(n["id"]));
            std::string first = pkg.empty() ? "" : sk::split_ws(pkg)[0];
            std::string nm = pystr(n["name"]);
            res.push(Json::obj({{"id", n["id"]}, {"name", nm.empty() ? pystr(n["id"]) : nm}, {"summary", b ? b->summary : std::string()},
                                {"icon", b ? b->icon : std::string()}, {"source", "aur"}, {"pkg", first}, {"pkgs", pkg},
                                {"installed", inst.repo.count(first) > 0}, {"size", 0}}));
        }
    }
    return Json::obj({{"apps", res}});
}

Json search(const std::string &q0, int limit) {
    build_index(false);
    std::string q = ulower(sk::strip(q0));
    if (q.empty()) return Json::arr();
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    if (S.rows_gen != S.gen) {
        S.rows.clear();
        S.apps.each([&](App &a) { a.kw = ulower(a.kw); S.rows.push_back({ulower(a.name), ulower(a.id), ulower(a.summary), &a.kw, &a}); });
        S.rows_gen = S.gen;
    }
    struct H { int s; bool nv, nf; size_t len; App *a; };
    std::vector<H> hits;
    for (auto &r : S.rows) {
        int s;
        if (r.n == q) s = 0;
        else if (sk::starts(r.n, q)) s = 1;
        else if (sk::contains(r.n, q)) s = 2;
        else if (sk::contains(r.id, q) || sk::contains(*r.kw, q)) s = 3;
        else if (sk::contains(r.summ, q)) s = 4;
        else continue;
        hits.push_back({s, !r.a->verified, r.a->source != "flathub", nchars(r.n), r.a});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const H &a, const H &b) {
        if (a.s != b.s) return a.s < b.s;
        if (a.nv != b.nv) return a.nv < b.nv;
        if (a.nf != b.nf) return a.nf < b.nf;
        return a.len < b.len;
    });
    Json r = Json::arr();
    for (size_t i = 0; i < hits.size() && (int)i < limit; i++) r.push(lite(*hits[i].a, inst));
    return r;
}

Json details(const std::string &app_id) {
    build_index(false);
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    App *a = get_app(app_id);
    if (!a) return sk::err("not found");
    App full = *a;
    fill_heavy(full);
    Json d = app_json(full);
    d.set("installed", is_installed(*a, inst));
    std::string src = a->source, pkg = a->pkg;
    native_swap(*a, inst, src, pkg);
    d.set("source", src);
    d.set("pkg", pkg);
    Json labels = Json::arr();
    const auto &cs = categories();
    for (size_t i = 1; i < cs.size(); i++) {
        bool hit = cs[i].id == a->ccat;
        if (!hit && cs[i].has_as) for (auto *x : cs[i].as) if (std::find(a->cats.begin(), a->cats.end(), x) != a->cats.end()) { hit = true; break; }
        if (hit) labels.push(cs[i].label);
    }
    d.set("catLabels", labels);
    if (!d.has("size")) d.set("size", 0);
    return d;
}

Json installed_apps() {
    build_index(false);
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    std::vector<Json> res;
    S.apps.each([&](App &a) {
        if (!is_installed(a, inst)) return;
        Json x = lite(a, inst);
        std::string src = x["source"].s(), pkg = x["pkg"].s();
        if (a.source == "repo" && inst.repo.count(a.pkg)) {
        } else if (a.source != "flathub" && a.alt.on && a.alt.source == "flathub" && inst.flatpak.count(ulower(a.alt.pkg))) {
            src = "flathub"; pkg = a.alt.pkg;
        } else if (!(a.source == "flathub" && inst.flatpak.count(ulower(a.pkg)))) {
            const Nat *nat = native_of(ulower(a.id));
            src = "repo";
            pkg = nat && inst.repo.count(nat->pkg) ? nat->pkg : (a.alt.on ? a.alt.pkg : a.pkg);
        }
        x.set("source", src);
        x.set("pkg", pkg);
        // pkgs.PROTECTED: ^(plasma-|kwin|systemd|linux|glibc|pacman|filesystem|sddm|kde-|kio|dolphin|konsole|xdg-|qt6-|python|bash|coreutils|mesa|pipewire|networkmanager|delayos(?!-delaystrap))
        bool prot = false;
        if (src == "repo") {
            for (const char *p : {"plasma-", "kwin", "systemd", "linux", "glibc", "pacman", "filesystem", "sddm", "kde-", "kio", "dolphin", "konsole",
                                  "xdg-", "qt6-", "python", "bash", "coreutils", "mesa", "pipewire", "networkmanager"})
                if (sk::starts(pkg, p)) { prot = true; break; }
            if (!prot && sk::starts(pkg, "delayos") && !sk::starts(pkg.substr(7), "-delaystrap")) prot = true;
        }
        x.set("removable", !prot);
        res.push_back(std::move(x));
    });
    std::stable_sort(res.begin(), res.end(), [](const Json &a, const Json &b) { return ulower(a["name"].s()) < ulower(b["name"].s()); });
    Json r = Json::arr();
    for (auto &p : res) r.push(std::move(p));
    return r;
}

Json updates() {
    auto r = sk::sh({"flatpak", "remote-ls", "--updates", "--app", "--columns=application,version"}, 120);
    if (r.rc != 0) return sk::err("offline");
    build_index(false);
    std::lock_guard<std::mutex> lk(g_lock);
    Json res = Json::arr();
    for (auto &l : sk::lines(r.out)) {
        auto p = sk::split(l, '\t');
        if (p.empty() || p[0].empty()) continue;
        App *a = get_app(p[0]);
        res.push(Json::obj({{"id", p[0]}, {"name", a ? a->name : p[0]}, {"icon", a ? a->icon : std::string()}, {"version", p.size() > 1 ? p[1] : std::string()}}));
    }
    return res;
}

Json launch_argv(const std::string &app_id, const std::string &source, const std::string &pkg) {
    build_index(false);
    Installed inst = installed_set();
    std::lock_guard<std::mutex> lk(g_lock);
    if (source == "flathub" && inst.flatpak.count(ulower(pkg))) return Json::arr({"flatpak", "run", pkg});
    App *a = get_app(app_id);
    Alt alt = a ? a->alt : Alt();
    if (alt.on && alt.source == "flathub" && inst.flatpak.count(ulower(alt.pkg)) && !(source == "repo" && inst.repo.count(pkg)))
        return Json::arr({"flatpak", "run", alt.pkg});
    std::string did = a ? a->id : app_id;
    if (a) {
        std::string rd = a->source == "repo" ? a->desktop : alt.desktop, rb = a->source == "repo" ? a->bin : alt.bin;
        if (rd.empty() && !rb.empty()) return Json::arr({"konsole", "--hold", "-e", rb});
        if (!rd.empty()) did = rd;
    }
    const Nat *nat = native_of(ulower(a ? a->id : app_id));
    if (nat && inst.repo.count(nat->pkg)) did = nat->desktop;
    return Json::arr({"gtk-launch", did});
}

Json engine_plan(const std::string &app_id) {
    build_index(false);
    std::string url;
    {
        std::lock_guard<std::mutex> lk(g_lock);
        App *a = get_app(app_id);
        if (!a || a->source != "engine" || !url_ok(a->url)) return sk::err("not a Delay Engine app");
        url = a->url;
    }
    // userdirs.user_dir("DOWNLOAD")
    std::string home = sk::home(), dir = home + "/Downloads";
    for (auto &line : sk::lines(sk::read_file(sk::config_home() + "/user-dirs.dirs"))) {
        std::string l = sk::strip(line);
        if (!sk::starts(l, "XDG_DOWNLOAD_DIR=")) continue;
        std::string v = sk::strip(l.substr(17));
        while (!v.empty() && v.front() == '"') v.erase(0, 1);
        while (!v.empty() && v.back() == '"') v.pop_back();
        if (sk::starts(v, "$HOME")) v = home + v.substr(5);
        else if (v.empty() || v[0] != '/') continue;
        v = sk::replace_all(v, "\\\"", "\"");
        while (v.size() > 1 && v.back() == '/') v.pop_back();
        if (v != home) { dir = v; break; }
    }
    std::string last = url.substr(0, url.find('?'));
    last = last.substr(last.rfind('/') + 1);
    std::string name;
    for (size_t i = 0; i < last.size();) {      // one "_" per character
        unsigned char c = last[i];
        size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (n == 1 && cls((char)c, "._-")) name += (char)c; else name += '_';
        i += n;
    }
    if (name.empty()) name = "setup.exe";
    std::string ln = sk::lower(name);
    if (!sk::ends(ln, ".exe") && !sk::ends(ln, ".msi")) name += ".exe";
    if (!sk::mkdirs(dir)) return sk::err("no download folder");
    std::string dest = dir + "/" + name;
    return Json::obj({{"dest", dest}, {"argv", Json::arr({"curl", "-fL", "--retry", "2", "--connect-timeout", "20", "-#", "-o", dest, url})}});
}

Json edition() {
    std::string ed = "full";
    std::string e = sk::strip(sk::read_file("/var/lib/delay/edition"));
    if (e == "lite" || e == "minimal") ed = "lite";
    bool proton = sk::exists("/usr/share/steam/compatibilitytools.d/proton-delayos/proton") || sk::have("umu-run");
    bool linux_ = sk::have("distrobox") && sk::have("podman");
    return Json::obj({{"edition", ed}, {"proton", proton}, {"linux", linux_}});
}

} // namespace ds::store::back

// ---- the Mac page / dialogs: name, icon and summary of one Store entry (macback._index_app) ----
namespace ds::store::back {
Json brief(const std::string &pkg) {
    build_index(false);
    std::lock_guard<std::mutex> lk(g_lock);
    App *a = get_app(pkg);
    if (!a) return Json();
    return Json::obj({{"name", a->name}, {"icon", a->icon}, {"summary", a->summary}});
}
} // namespace ds::store::back

// ---- memory: the index is the biggest part of an idle Store, so it is dropped when nobody asked for it for a while (the next request reads it back) ----
namespace ds::store::back {
bool release_idle(int secs) {
    std::lock_guard<std::mutex> lk(g_lock);
    long long now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!S.ready || S.refresh_busy || now - S.last_use < secs) return false;
    S.apps = Index();
    S.order.clear(); S.order.shrink_to_fit();
    S.by_pkg.clear(); S.by_alt.clear(); S.rows.clear(); S.rows.shrink_to_fit();
    std::unordered_map<std::string, App *>().swap(S.by_pkg);
    std::unordered_map<std::string, App *>().swap(S.by_alt);
    S.maps_gen = ~0u; S.rows_gen = ~0u;
    S.ready = false;
    return true;
}
} // namespace ds::store::back
