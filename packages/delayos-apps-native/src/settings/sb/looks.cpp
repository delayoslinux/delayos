// 하는 일: 글꼴(종류·크기·부드럽게 그리기·힌팅·DPI)과 마우스 포인터 모양·크기를 읽고 바꿔요. sb/looks.py 를 옮겼어요 (kcm_fonts, kcm_cursortheme 창 대신).
// 부르는 곳: 설정 앱 pages/Fonts.qml, Cursors.qml ("sb.looks.<함수>").
#include "looks.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace ds::settings::sb::looks {

struct Role { const char *role, *group, *key, *def; };
// role -> (config group, key, default) as kcm_fonts writes them in kdeglobals
static const Role ROLES[] = {
    {"font", "General", "font", "Inter,10"},
    {"fixed", "General", "fixed", "JetBrains Mono,10"},
    {"smallestReadableFont", "General", "smallestReadableFont", "Inter,8"},
    {"toolBarFont", "General", "toolBarFont", "Inter,10"},
    {"menuFont", "General", "menuFont", "Inter,10"},
    {"activeFont", "WM", "activeFont", "Inter,9"},
};
// Qt 6 QFont::toString() tail of a regular font
static const char *QFONT_TAIL = "-1,5,400,0,0,0,0,0,0,0,0,0,0,1";
static bool in_subpixel(std::string_view v) { return v == "none" || v == "rgb" || v == "bgr"; }
static bool in_hinting(std::string_view v) { return v == "none" || v == "slight" || v == "medium" || v == "full"; }
static std::string fc_conf() { return home() + "/.config/fontconfig/fonts.conf"; }

// ---------------------------------------------------------------- Python-like number parsing
static bool py_float(std::string_view in, double &v) {
    std::string s = strip(in), t;
    if (s.empty()) return false;
    for (size_t k = 0; k < s.size(); k++) {
        if (s[k] == '_') {
            if (k == 0 || k + 1 >= s.size() || !isdigit((unsigned char)s[k - 1]) || !isdigit((unsigned char)s[k + 1])) return false;
            continue;
        }
        t += s[k];
    }
    std::string l = lower(t), body = (l[0] == '+' || l[0] == '-') ? l.substr(1) : l;
    if (body == "inf" || body == "infinity" || body == "nan") {
        v = body == "nan" ? NAN : (l[0] == '-' ? -INFINITY : INFINITY);
        return true;
    }
    for (char c : t) if (!strchr("0123456789+-.eE", c)) return false;
    char *end = nullptr;
    v = strtod(t.c_str(), &end);
    return end && *end == 0 && end != t.c_str();
}
static bool py_int(std::string_view in, long long &v) {
    std::string s = strip(in);
    size_t k = 0;
    bool neg = false;
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) neg = s[k++] == '-';
    if (k >= s.size()) return false;
    long long r = 0;
    bool prev = false;
    for (; k < s.size(); k++) {
        if (s[k] == '_') { if (!prev || k + 1 >= s.size()) return false; prev = false; continue; }
        if (!isdigit((unsigned char)s[k])) return false;
        r = std::min(r * 10 + (s[k] - '0'), 1LL << 52);
        prev = true;
    }
    if (!prev) return false;
    v = neg ? -r : r;
    return true;
}
// Python int(x) / float(x) of a JSON argument; false = TypeError / ValueError
static bool j_int(const Json &j, long long &v) {
    switch (j.type()) {
    case Json::Int: case Json::Bool: v = j.i(); return true;
    case Json::Num: if (!std::isfinite(j.d())) return false; v = (long long)j.d(); return true;
    case Json::Str: return py_int(j.s(), v);
    default: return false;
    }
}
static bool j_float(const Json &j, double &v) {
    switch (j.type()) {
    case Json::Int: case Json::Bool: case Json::Num: v = j.d(j.i()); return true;
    case Json::Str: return py_float(j.s(), v);
    default: return false;
    }
}

static bool kw(const char *file, const char *group, const char *key, const std::string &value) {
    // --notify: KConfigWatcher users (plasma, kde-gtk-config) pick the change up at once
    return sh({"kwriteconfig6", "--notify", "--file", file, "--group", group, "--key", key, value}, 10).rc == 0;
}
static void notify_fonts() {
    // what kcm_fonts sends: Qt apps reload their fonts; KWin redraws the titles
    sh({"dbus-send", "--session", "--type=signal", "/KDEPlatformTheme", "org.kde.KDEPlatformTheme.refreshFonts"}, 5);
    sh({"dbus-send", "--session", "--type=signal", "/KGlobalSettings", "org.kde.KGlobalSettings.notifyChange", "int32:1", "int32:0"}, 5);
    sh({"dbus-send", "--session", "--type=signal", "/KWin", "org.kde.KWin.reloadConfig"}, 5);
}

// ---------------------------------------------------------------- font families (fc-list is slow: once per process)
static std::mutex fam_lock;
static std::optional<Json> fam_cache;

static std::vector<std::string> fc(const std::vector<std::string> &args) {
    std::vector<std::string> argv{"fc-list", "--format", "%{family[0]}\\n"};
    argv.insert(argv.end(), args.begin(), args.end());
    std::vector<std::string> o;
    for (auto &l : lines(sh(argv, 30).out)) {
        std::string s = strip(l);
        if (!s.empty() && !starts(l, ".") && std::find(o.begin(), o.end(), s) == o.end()) o.push_back(s);
    }
    std::sort(o.begin(), o.end(), [](const std::string &a, const std::string &b) {
        std::string la = lower(a), lb = lower(b);
        return la != lb ? la < lb : a < b;
    });
    return o;
}

Json families() {
    std::lock_guard<std::mutex> g(fam_lock);
    if (fam_cache) return *fam_cache;
    std::vector<std::string> all, mono;
    parallel({[&] { all = fc({":"}); }, [&] { mono = fc({":spacing=mono"}); }});
    Json res = Json::obj({{"all", Json::strs(all)}, {"mono", Json::strs(mono.empty() ? all : mono)}});
    if (!all.empty()) fam_cache = res;   // a failed fc-list is asked again next time
    return res;
}

// ---------------------------------------------------------------- tiny XML DOM (the minidom subset fonts.conf needs)
struct XNode {
    enum Kind : uint8_t { Elem, Text, CData, Comment, PI, DocType } k = Elem;
    std::string name;                  // tag, PI target, doctype name
    std::string data;                  // text, comment, PI data
    std::string pub, sys, subset;      // doctype
    bool has_subset = false;
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<XNode> kids;
    std::string attr(std::string_view n) const {
        for (auto &a : attrs) if (a.first == n) return a.second;
        return "";
    }
};
struct XDoc { std::vector<XNode> kids; XNode *root = nullptr; };

namespace {
struct XParser {
    std::string s;
    size_t p = 0;
    bool fail = false;

    bool at(std::string_view t) const { return s.compare(p, t.size(), t) == 0; }
    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n')) p++; }
    static bool name_start(unsigned char c) { return isalpha(c) || c == '_' || c == ':' || c >= 0x80; }
    static bool name_char(unsigned char c) { return name_start(c) || isdigit(c) || c == '-' || c == '.'; }
    std::string name() {
        size_t a = p;
        if (p >= s.size() || !name_start((unsigned char)s[p])) { fail = true; return ""; }
        while (p < s.size() && name_char((unsigned char)s[p])) p++;
        return s.substr(a, p - a);
    }
    static void utf8(std::string &o, unsigned long c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | (c >> 18)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    // at '&': append the decoded reference
    void ref(std::string &o) {
        size_t e = s.find(';', p);
        if (e == std::string::npos || e - p > 12) { fail = true; return; }
        std::string r = s.substr(p + 1, e - p - 1);
        p = e + 1;
        if (r == "lt") o += '<'; else if (r == "gt") o += '>'; else if (r == "amp") o += '&';
        else if (r == "quot") o += '"'; else if (r == "apos") o += '\'';
        else if (r.size() > 1 && r[0] == '#') {
            bool hex = r[1] == 'x';
            std::string d = r.substr(hex ? 2 : 1);
            if (d.empty()) { fail = true; return; }
            for (char c : d) if (!(hex ? isxdigit((unsigned char)c) : isdigit((unsigned char)c))) { fail = true; return; }
            unsigned long c = strtoul(d.c_str(), nullptr, hex ? 16 : 10);
            if (c == 0 || c > 0x10FFFF || (c < 0x20 && c != 9 && c != 10 && c != 13)) { fail = true; return; }
            utf8(o, c);
        } else fail = true;
    }
    bool quoted(std::string &o, bool attr) {
        if (p >= s.size() || (s[p] != '"' && s[p] != '\'')) return false;
        char q = s[p++];
        while (p < s.size() && s[p] != q) {
            if (attr && s[p] == '<') { fail = true; return false; }
            if (attr && s[p] == '&') { ref(o); if (fail) return false; continue; }
            o += (attr && (s[p] == '\n' || s[p] == '\t')) ? ' ' : s[p];
            p++;
        }
        if (p >= s.size()) { fail = true; return false; }
        p++;
        return true;
    }
    bool misc(std::vector<XNode> &into) {            // comment or PI; true when one was read
        if (at("<!--")) {
            size_t e = s.find("--", p + 4);
            if (e == std::string::npos || s.compare(e, 3, "-->") != 0) { fail = true; return false; }
            XNode n; n.k = XNode::Comment; n.data = s.substr(p + 4, e - p - 4);
            into.push_back(std::move(n)); p = e + 3;
            return true;
        }
        if (at("<?")) {
            p += 2;
            XNode n; n.k = XNode::PI; n.name = name();
            if (fail || lower(n.name) == "xml") { fail = true; return false; }
            size_t e = s.find("?>", p);
            if (e == std::string::npos) { fail = true; return false; }
            if (e > p && !(s[p] == ' ' || s[p] == '\t' || s[p] == '\n')) { fail = true; return false; }
            ws();
            n.data = p < e ? s.substr(p, e - p) : "";
            into.push_back(std::move(n)); p = e + 2;
            return true;
        }
        return false;
    }
    void element(XNode &el) {
        p++;                                         // '<'
        el.k = XNode::Elem;
        el.name = name();
        if (fail) return;
        for (;;) {
            size_t before = p;
            ws();
            if (at("/>")) { p += 2; return; }
            if (at(">")) { p++; break; }
            if (p == before) { fail = true; return; }
            std::string an = name();
            if (fail) return;
            ws();
            if (!at("=")) { fail = true; return; }
            p++;
            ws();
            std::string av;
            if (!quoted(av, true)) { fail = true; return; }
            for (auto &a : el.attrs) if (a.first == an) { fail = true; return; }
            el.attrs.emplace_back(an, av);
        }
        for (;;) {                                   // content
            if (p >= s.size()) { fail = true; return; }
            if (at("</")) {
                p += 2;
                if (name() != el.name || fail) { fail = true; return; }
                ws();
                if (!at(">")) { fail = true; return; }
                p++;
                return;
            }
            if (at("<![CDATA[")) {
                size_t e = s.find("]]>", p + 9);
                if (e == std::string::npos) { fail = true; return; }
                XNode n; n.k = XNode::CData; n.data = s.substr(p + 9, e - p - 9);
                el.kids.push_back(std::move(n)); p = e + 3;
                continue;
            }
            if (at("<!--") || at("<?")) { misc(el.kids); if (fail) return; continue; }
            if (at("<")) {
                XNode c;
                element(c);
                if (fail) return;
                el.kids.push_back(std::move(c));
                continue;
            }
            // character data (merged with a text node right before it)
            if (el.kids.empty() || el.kids.back().k != XNode::Text) { XNode t; t.k = XNode::Text; el.kids.push_back(std::move(t)); }
            std::string &o = el.kids.back().data;
            while (p < s.size() && s[p] != '<') {
                if (s[p] == '&') { ref(o); if (fail) return; continue; }
                o += s[p++];
            }
        }
    }
    bool doctype(XNode &n) {
        p += 9;                                      // "<!DOCTYPE"
        n.k = XNode::DocType;
        ws();
        n.name = name();
        if (fail) return false;
        ws();
        if (at("SYSTEM")) { p += 6; ws(); if (!quoted(n.sys, false)) return fail = true, false; }
        else if (at("PUBLIC")) {
            p += 6; ws();
            if (!quoted(n.pub, false)) return fail = true, false;
            ws();
            if (!quoted(n.sys, false)) return fail = true, false;
        }
        ws();
        if (at("[")) {
            size_t e = s.find("]", p);
            if (e == std::string::npos) return fail = true, false;
            n.has_subset = true;
            n.subset = s.substr(p + 1, e - p - 1);
            p = e + 1;
            ws();
        }
        if (!at(">")) return fail = true, false;
        p++;
        return true;
    }
    bool parse(XDoc &d) {
        // newlines as an XML parser hands them over
        s = replace_all(replace_all(s, "\r\n", "\n"), "\r", "\n");
        if (starts(s, "\xEF\xBB\xBF")) p = 3;
        if (at("<?xml") && p + 5 < s.size() && (s[p + 5] == ' ' || s[p + 5] == '\t' || s[p + 5] == '\n' || s[p + 5] == '?')) {
            size_t e = s.find("?>", p);
            if (e == std::string::npos) return false;
            p = e + 2;
        }
        bool have_dt = false;
        for (;;) {                                   // prolog
            ws();
            if (fail) return false;
            if (misc(d.kids)) continue;
            if (fail) return false;
            if (at("<!DOCTYPE")) {
                if (have_dt) return false;
                XNode n;
                if (!doctype(n)) return false;
                d.kids.push_back(std::move(n));
                have_dt = true;
                continue;
            }
            break;
        }
        if (!at("<")) return false;
        XNode root;
        element(root);
        if (fail) return false;
        d.kids.push_back(std::move(root));
        size_t ri = d.kids.size() - 1;
        for (;;) {                                   // epilog
            ws();
            if (p >= s.size()) break;
            if (!misc(d.kids) || fail) return false;
        }
        d.root = &d.kids[ri];
        return true;
    }
};

void write_data(std::string &o, std::string_view t, bool attr) {
    for (char c : t) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': if (attr) o += "&quot;"; else o += c; break;
        case '\r': if (attr) o += "&#13;"; else o += c; break;
        case '\n': if (attr) o += "&#10;"; else o += c; break;
        case '\t': if (attr) o += "&#9;"; else o += c; break;
        default: o += c;
        }
    }
}
// minidom Node.writexml
void writexml(std::string &o, const XNode &n, const std::string &indent, const std::string &add, const std::string &nl) {
    switch (n.k) {
    case XNode::Elem:
        o += indent + "<" + n.name;
        for (auto &a : n.attrs) { o += " " + a.first + "=\""; write_data(o, a.second, true); o += "\""; }
        if (!n.kids.empty()) {
            o += ">";
            if (n.kids.size() == 1 && (n.kids[0].k == XNode::Text || n.kids[0].k == XNode::CData)) writexml(o, n.kids[0], "", "", "");
            else {
                o += nl;
                for (auto &c : n.kids) writexml(o, c, indent + add, add, nl);
                o += indent;
            }
            o += "</" + n.name + ">" + nl;
        } else o += "/>" + nl;
        break;
    case XNode::Text: write_data(o, indent + n.data + nl, false); break;
    case XNode::CData: o += "<![CDATA[" + n.data + "]]>"; break;
    case XNode::Comment: o += indent + "<!--" + n.data + "-->" + nl; break;
    case XNode::PI: o += indent + "<?" + n.name + " " + n.data + "?>" + nl; break;
    case XNode::DocType:
        o += "<!DOCTYPE " + n.name;
        if (!n.pub.empty()) o += nl + "  PUBLIC '" + n.pub + "'" + nl + "  '" + n.sys + "'";
        else if (!n.sys.empty()) o += nl + "  SYSTEM '" + n.sys + "'";
        if (n.has_subset) o += " [" + n.subset + "]";
        o += ">" + nl;
        break;
    }
}
std::string toxml(const XDoc &d, bool pretty) {
    std::string nl = pretty ? "\n" : "", add = pretty ? " " : "";
    std::string o = "<?xml version=\"1.0\" ?>" + nl;
    for (auto &c : d.kids) writexml(o, c, "", add, nl);
    return o;
}
bool parse_xml(const std::string &path, XDoc &d) {
    XParser x;
    if (!read_file(path, x.s)) return false;
    return x.parse(d);
}
// Element.getElementsByTagName: descendants in document order
void elements_by_tag(const XNode &n, std::string_view tag, std::vector<const XNode *> &o) {
    for (auto &c : n.kids) {
        if (c.k != XNode::Elem) continue;
        if (c.name == tag) o.push_back(&c);
        elements_by_tag(c, tag, o);
    }
}
} // namespace

// ---------------------------------------------------------------- current state
// antialias / rgba / hintstyle from fonts.conf (what KXftConfig writes); false = Python raised (an element as value)
static bool fc_render(Json &res) {
    res = Json::obj();
    XDoc doc;
    if (!parse_xml(fc_conf(), doc)) return true;
    XNode top;
    top.kids = doc.kids;
    std::vector<const XNode *> matches;
    elements_by_tag(top, "match", matches);
    for (auto *m : matches) {
        if (m->attr("target") != "font") continue;
        std::vector<const XNode *> edits;
        elements_by_tag(*m, "edit", edits);
        for (auto *e : edits) {
            std::string n = e->attr("name");
            const XNode *val = nullptr;
            for (auto &c : e->kids) if (c.k == XNode::Elem) { val = &c; break; }
            if (!val || val->kids.empty()) continue;
            if (val->kids[0].k == XNode::Elem) return false;   // nodeValue None .strip()
            std::string v = strip(val->kids[0].data);
            if (n == "antialias") res.set("antialias", v == "true");
            else if (n == "rgba" && (in_subpixel(v) || v == "vrgb" || v == "vbgr")) res.set("subpixel", v);
            else if (n == "hintstyle" && starts(v, "hint")) res.set("hinting", v.substr(4));
        }
    }
    return true;
}

// "family,size,..." -> family + size (int when whole); false + error text as Python would raise
static bool parse_font(const std::string &s0, const char *def, Json &out, std::string &e) {
    std::string s = s0.empty() ? def : s0;
    auto p = split(s, ',');
    std::string fam = strip(p[0]);
    if (fam.empty()) fam = split(def, ',')[0];
    double size = 10.0;
    if (p.size() > 1 && !p[1].empty() && !py_float(p[1], size)) size = 10.0;
    if (size <= 0) size = 10.0;
    if (std::isnan(size)) { e = "ValueError: cannot convert float NaN to integer"; return false; }
    if (std::isinf(size)) { e = "OverflowError: cannot convert float infinity to integer"; return false; }
    Json sz = size == std::floor(size) && std::fabs(size) < 9e18 ? Json((long long)size) : Json(size);
    out = Json::obj({{"family", fam}, {"size", sz}});
    return true;
}

static Json fonts_or_error(bool &good) {
    good = false;
    Json r = Json::obj();
    for (auto &ro : ROLES) {
        Json f;
        std::string e;
        if (!parse_font(kread("kdeglobals", ro.group, ro.key, ""), ro.def, f, e)) return err(e);
        r.set(ro.role, f);
    }
    Json fc;
    if (!fc_render(fc)) return err("AttributeError: 'NoneType' object has no attribute 'strip'");
    std::string aa = kread("kdeglobals", "General", "XftAntialias", "");
    std::string sp = kread("kdeglobals", "General", "XftSubPixel", "");
    std::string hs = kread("kdeglobals", "General", "XftHintStyle", "");
    // no KDE value: what fontconfig renders with
    r.set("antialias", !aa.empty() ? Json(aa != "false") : fc.has("antialias") ? fc["antialias"] : Json(true));
    std::string sub = in_subpixel(sp) ? sp : fc.has("subpixel") ? fc["subpixel"].s() : "none";
    if (!in_subpixel(sub)) sub = sub == "vrgb" ? "rgb" : sub == "vbgr" ? "bgr" : "none";
    r.set("subpixel", sub);
    std::string h = starts(hs, "hint") ? hs.substr(4) : fc.has("hinting") ? fc["hinting"].s() : "slight";
    r.set("hinting", in_hinting(h) ? h : "slight");
    long long dpi = 0;
    std::string ds = kread("kcmfonts", "General", "forceFontDPI", "0");
    if (!ds.empty() && !py_int(ds, dpi)) dpi = 0;
    r.set("dpi", dpi);
    good = true;
    return r;
}
Json fonts() { bool g; return fonts_or_error(g); }

// ---------------------------------------------------------------- changes
Json set_font(const std::string &role, const std::string &family, double size) {
    const Role *ro = nullptr;
    for (auto &r : ROLES) if (role == r.role) ro = &r;
    if (!ro || family.empty() || contains(family, ",")) return ok(false);
    if (!(4 <= size && size <= 72)) return ok(false);
    std::string cur = kread("kdeglobals", ro->group, ro->key, "");
    auto p = split(cur.empty() ? ro->def : cur, ',');
    // keep weight / style of the saved font, drop its style name (the new family may not have it)
    std::string tail = QFONT_TAIL;
    if (p.size() >= 16) tail = join(std::vector<std::string>(p.begin() + 2, p.begin() + 16), ",");
    std::string val = family + "," + (size == std::floor(size) ? fmt("%lld", (long long)size) : fmt("%g", size)) + "," + tail;
    if (!kw("kdeglobals", ro->group, ro->key, val)) return ok(false);
    notify_fonts();
    return ok(true);
}

// the <match target="font"> edits KXftConfig keeps in fonts.conf; other content of the file is kept
static bool write_fc(bool antialias, const std::string &subpixel, const std::string &hinting) {
    static const char *ours[] = {"antialias", "hinting", "hintstyle", "rgba"};
    std::string path = fc_conf();
    XDoc doc;
    if (!parse_xml(path, doc) || doc.root->name != "fontconfig") {
        doc = XDoc();
        XNode dt; dt.k = XNode::DocType; dt.name = "fontconfig"; dt.sys = "urn:fontconfig:fonts.dtd";
        XNode root; root.k = XNode::Elem; root.name = "fontconfig";
        doc.kids.push_back(std::move(dt));
        doc.kids.push_back(std::move(root));
        doc.root = &doc.kids.back();
    }
    auto &kids = doc.root->kids;
    kids.erase(std::remove_if(kids.begin(), kids.end(), [](const XNode &m) {
        if (m.k != XNode::Elem || m.name != "match" || m.attr("target") != "font") return false;
        bool any = false;
        for (auto &c : m.kids) {
            if (c.k != XNode::Elem) continue;
            any = true;
            std::string n = c.attr("name");
            if (c.name != "edit" || std::none_of(std::begin(ours), std::end(ours), [&](const char *o) { return n == o; })) return false;
        }
        return any;
    }), kids.end());
    auto add = [&](const char *name, const char *kind, const std::string &value) {
        XNode m; m.name = "match"; m.attrs = {{"target", "font"}};
        XNode e; e.name = "edit"; e.attrs = {{"name", name}, {"mode", "assign"}};
        XNode v; v.name = kind;
        XNode t; t.k = XNode::Text; t.data = value;
        v.kids.push_back(std::move(t));
        e.kids.push_back(std::move(v));
        m.kids.push_back(std::move(e));
        kids.push_back(std::move(m));
    };
    add("antialias", "bool", antialias ? "true" : "false");
    add("hinting", "bool", hinting == "none" ? "false" : "true");
    add("hintstyle", "const", "hint" + hinting);
    add("rgba", "const", subpixel);
    mkdirs(dirname(path));
    std::string text = toxml(doc, !is_file(path));
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool good = fwrite(text.data(), 1, text.size(), f) == text.size();
    good = fclose(f) == 0 && good;
    if (!good || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

Json set_render(const std::string &what, const Json &value) {
    bool g;
    Json cur = fonts_or_error(g);
    if (!g) return cur;
    bool aa = cur["antialias"].truthy();
    std::string sp = cur["subpixel"].s(), hs = cur["hinting"].s();
    if (what == "antialias") aa = value.truthy();
    else if (what == "subpixel" && value.is_str() && in_subpixel(value.s())) sp = value.s();
    else if (what == "hinting" && value.is_str() && in_hinting(value.s())) hs = value.s();
    else return ok(false);
    bool good = kw("kdeglobals", "General", "XftAntialias", aa ? "true" : "false");
    good = kw("kdeglobals", "General", "XftSubPixel", sp) && good;
    good = kw("kdeglobals", "General", "XftHintStyle", "hint" + hs) && good;
    if (!write_fc(aa, sp, hs)) good = false;
    notify_fonts();
    return ok(good);
}

Json set_dpi(long long dpi) {
    if (dpi != 0 && !(50 <= dpi && dpi <= 400)) return ok(false);
    std::string v = fmt("%lld", dpi);
    bool good = kw("kcmfonts", "General", "forceFontDPI", v);
    if (env("XDG_SESSION_TYPE") == "wayland") kw("kcmfonts", "General", "forceFontDPIWayland", v);   // older Plasma on Wayland
    return ok(good);
}

// ---------------------------------------------------------------- cursor themes
static std::vector<std::string> icon_dirs() { return {home() + "/.local/share/icons", home() + "/.icons", "/usr/share/icons"}; }
static std::string preview_dir() { return home() + "/.cache/delayos/cursor-preview"; }

static std::string theme_name(const std::string &path, const std::string &fallback) {
    std::string code = locale_code();
    const std::string keys[3] = {"Name[" + code + "]", "Name[" + split(code, '_')[0] + "]", "Name"};
    std::string found[3];
    std::string data, grp;
    if (read_file(path + "/index.theme", data)) {
        for (auto &raw : split(data, '\n')) {
            std::string ln = strip(raw);
            if (starts(ln, "[")) grp = ln;
            else if (grp == "[Icon Theme]" && ln.find('=') != std::string::npos) {
                std::string k = strip(std::string_view(ln).substr(0, ln.find('=')));
                for (int i = 0; i < 3; i++) if (k == keys[i]) found[i] = strip(std::string_view(ln).substr(ln.find('=') + 1));
            }
        }
    }
    for (auto &f : found) if (!f.empty()) return f;
    return fallback;
}

// PNG writer without zlib: stored deflate blocks (same picture, bigger file than Python's zlib level 6)
static uint32_t crc32_of(const uint8_t *d, size_t n, uint32_t c = 0) {
    static uint32_t tab[256];
    static std::once_flag once;
    std::call_once(once, [] {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t r = i;
            for (int k = 0; k < 8; k++) r = r & 1 ? 0xEDB88320u ^ (r >> 1) : r >> 1;
            tab[i] = r;
        }
    });
    c = ~c;
    for (size_t i = 0; i < n; i++) c = tab[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}
static void be32(std::string &o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o += (char)((v >> s) & 0xFF); }
static void chunk(std::string &o, const char *type, const std::string &data) {
    be32(o, (uint32_t)data.size());
    std::string c = std::string(type, 4) + data;
    o += c;
    be32(o, crc32_of((const uint8_t *)c.data(), c.size()));
}
static std::string png(uint32_t w, uint32_t h, const std::string &rgba) {
    std::string raw;
    for (uint32_t y = 0; y < h; y++) { raw += '\0'; raw.append(rgba, (size_t)y * w * 4, (size_t)w * 4); }
    std::string z = "\x78\x01";
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw.size() || off == 0; ) {
        size_t n = std::min<size_t>(65535, raw.size() - off);
        bool last = off + n >= raw.size();
        z += (char)(last ? 1 : 0);
        z += (char)(n & 0xFF); z += (char)(n >> 8);
        z += (char)(~n & 0xFF); z += (char)((~n >> 8) & 0xFF);
        z.append(raw, off, n);
        off += n;
        if (last) break;
    }
    be32(z, (b << 16) | a);
    std::string ihdr;
    be32(ihdr, w); be32(ihdr, h);
    ihdr += std::string("\x08\x06\x00\x00\x00", 5);
    std::string o = "\x89PNG\r\n\x1a\n";
    chunk(o, "IHDR", ihdr);
    chunk(o, "IDAT", z);
    chunk(o, "IEND", "");
    return o;
}
// the image nearest `want` px of an Xcursor file as PNG bytes; "" when none or malformed
static std::string xcursor_png(const std::string &src, uint32_t want = 32) {
    std::string d;
    if (!read_file(src, d) || d.compare(0, 4, "Xcur") != 0) return "";
    auto u32 = [&](size_t at, bool &good) -> uint32_t {
        if (at + 4 > d.size()) { good = false; return 0; }
        const uint8_t *q = (const uint8_t *)d.data() + at;
        return q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24);
    };
    bool good = true;
    if (d.size() < 16) return "";
    uint32_t hsize = u32(4, good), ntoc = u32(12, good);
    bool have = false;
    uint32_t bsub = 0, bpos = 0;
    auto dist = [&](uint32_t s) { return s > want ? s - want : want - s; };
    for (uint64_t i = 0; i < ntoc; i++) {
        uint64_t at = (uint64_t)hsize + i * 12;
        if (at + 12 > d.size()) return "";
        uint32_t typ = u32(at, good), sub = u32(at + 4, good), pos = u32(at + 8, good);
        if (typ == 0xFFFD0002u && (!have || dist(sub) < dist(bsub))) { have = true; bsub = sub; bpos = pos; }
    }
    if (!have || (uint64_t)bpos + 24 > d.size()) return "";
    uint32_t w = u32(bpos + 16, good), h = u32(bpos + 20, good);
    uint64_t off = (uint64_t)bpos + 36;
    if ((uint64_t)w * h == 0 || w > 512 || h > 512 || off + (uint64_t)w * h * 4 > d.size()) return "";
    std::string px((size_t)w * h * 4, '\0');
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const uint8_t *q = (const uint8_t *)d.data() + off + i * 4;   // premultiplied ARGB, little endian
        unsigned b = q[0], g = q[1], r = q[2], a = q[3];
        if (a) { r = std::min(255u, r * 255 / a); g = std::min(255u, g * 255 / a); b = std::min(255u, b * 255 / a); }
        px[i * 4] = (char)r; px[i * 4 + 1] = (char)g; px[i * 4 + 2] = (char)b; px[i * 4 + 3] = (char)a;
    }
    return png(w, h, px);
}

static std::string preview(const std::string &id, const std::string &path) {
    std::string src = path + "/cursors/left_ptr";
    if (!exists(src)) src = path + "/cursors/default";
    struct stat st;
    if (stat(src.c_str(), &st) != 0) return "";
    std::string dir = preview_dir(), dst = dir + "/" + id + "-" + std::to_string((long long)st.st_mtim.tv_sec) + ".png";
    if (is_file(dst)) return dst;
    std::string p = xcursor_png(src);
    if (p.empty()) return "";
    mkdirs(dir);
    for (auto &old : list_dir(dir)) {                    // an older preview of the same theme
        if (!starts(old, id + "-") || old.size() < id.size() + 1 + 4) continue;
        std::string mid = old.substr(id.size() + 1, old.size() - id.size() - 1 - 4);
        if (!mid.empty() && std::all_of(mid.begin(), mid.end(), [](char c) { return isdigit((unsigned char)c); }))
            unlink((dir + "/" + old).c_str());
    }
    std::string tmp = dst + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return "";
    bool good = fwrite(p.data(), 1, p.size(), f) == p.size();
    good = fclose(f) == 0 && good;
    if (!good || rename(tmp.c_str(), dst.c_str()) != 0) { unlink(tmp.c_str()); return ""; }
    return dst;
}

Json cursors() {
    std::string cur = kread("kcminputrc", "Mouse", "cursorTheme", "breeze_cursors");
    if (cur.empty()) cur = "breeze_cursors";
    long long size = 24;
    std::string ss = kread("kcminputrc", "Mouse", "cursorSize", "24");
    if (!ss.empty() && !py_int(ss, size)) size = 24;
    struct T { std::string id, name, path, preview; };
    std::vector<T> themes;
    std::vector<std::string> seen;
    for (auto &d : icon_dirs()) {
        for (auto &n : list_dir(d)) {
            std::string p = d + "/" + n;
            if (std::find(seen.begin(), seen.end(), n) != seen.end() || n == "default" || !is_dir(p + "/cursors")) continue;
            seen.push_back(n);
            themes.push_back({n, theme_name(p, n), p, ""});
        }
    }
    // previews side by side, 8 at a time (syskit.parallel)
    std::atomic<size_t> next{0};
    auto work = [&] { for (size_t k; (k = next++) < themes.size();) themes[k].preview = preview(themes[k].id, themes[k].path); };
    std::vector<std::thread> pool;
    for (size_t k = 1; k < std::min<size_t>(8, themes.size()); k++) pool.emplace_back(work);
    work();
    for (auto &t : pool) t.join();
    std::stable_sort(themes.begin(), themes.end(), [&](const T &a, const T &b) {
        bool ca = a.id != cur, cb = b.id != cur;
        return ca != cb ? !ca : lower(a.name) < lower(b.name);
    });
    Json arr = Json::arr();
    for (auto &t : themes) arr.push(Json::obj({{"id", t.id}, {"name", t.name}, {"preview", t.preview}}));
    return Json::obj({{"current", cur}, {"size", size}, {"themes", arr}});
}

Json set_cursor(const std::string &theme, long long size) {
    if (theme.empty() || contains(theme, "/") || !(8 <= size && size <= 256)) return ok(false);
    bool found = false;
    for (auto &d : icon_dirs()) if (is_dir(d + "/" + theme + "/cursors")) found = true;
    if (!found) return ok(false);
    std::string sz = fmt("%lld", size);
    // plasma-apply-cursortheme has no size option: the size is written and announced first, then the theme
    if (kread("kcminputrc", "Mouse", "cursorSize", "24") != sz) {
        if (sh({"kwriteconfig6", "--file", "kcminputrc", "--group", "Mouse", "--key", "cursorSize", "--notify", sz}, 10).rc != 0)
            return ok(false);
        sh({"busctl", "--user", "emit", "/KGlobalSettings", "org.kde.KGlobalSettings", "notifyChange", "ii", "5", "0"}, 5);
    }
    int rc = sh({"plasma-apply-cursortheme", theme}, 20).rc;
    // it exits 0 also when the theme is already set; check what is saved
    bool good = (rc == 0 || kread("kcminputrc", "Mouse", "cursorTheme", "") == theme) && kread("kcminputrc", "Mouse", "cursorSize", "") == sz;
    return ok(good);
}

// ---------------------------------------------------------------- CLI table
// Python's TypeError text for missing positional arguments (names: all of them; given: how many came)
static Json missing(const char *fn, std::initializer_list<const char *> names, size_t given) {
    std::vector<std::string> m;
    size_t k = 0;
    for (auto *n : names) if (k++ >= given) m.push_back(std::string("'") + n + "'");
    std::string list = m.size() == 1 ? m[0] : m.size() == 2 ? m[0] + " and " + m[1] : "";
    if (m.size() > 2) { for (size_t i = 0; i + 1 < m.size(); i++) list += m[i] + ", "; list += "and " + m.back(); }
    return err(fmt("TypeError: %s() missing %zu required positional argument%s: %s", fn, m.size(), m.size() == 1 ? "" : "s", list.c_str()));
}
SB_FN("looks.families", [](const Json &) -> Json { return families(); });
SB_FN("looks.fonts", [](const Json &) -> Json { return fonts(); });
SB_FN("looks.set_font", [](const Json &a) -> Json {
    if (a.size() < 3) return missing("set_font", {"role", "family", "size"}, a.size());
    // role not in ROLES / not family / "," in family come before float(size)
    if (!a[size_t{0}].is_str() || !a[1].is_str() || !a[1].truthy()) return ok(false);
    double size;
    if (!j_float(a[2], size)) return ok(false);
    return set_font(a[size_t{0}].s(), a[1].s(), size);
});
SB_FN("looks.set_render", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_render", {"what", "value"}, a.size());
    return set_render(a[size_t{0}].s(), a[1]);
});
SB_FN("looks.set_dpi", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_dpi", {"dpi"}, a.size());
    long long d;
    return j_int(a[size_t{0}], d) ? set_dpi(d) : ok(false);
});
SB_FN("looks.cursors", [](const Json &) -> Json { return cursors(); });
SB_FN("looks.set_cursor", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_cursor", {"theme", "size"}, a.size());
    long long s;
    if (!j_int(a[1], s)) return ok(false);
    return set_cursor(a[size_t{0}].s(), s);
});

} // namespace ds::settings::sb::looks
