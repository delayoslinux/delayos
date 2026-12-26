// 하는 일: 지역 형식을 항목별로 정해요. 기본 지역(LANG)과 숫자, 시간, 통화, 측정 단위, 용지 크기를 따로 고르고
//          보기(1,234.56, 날짜, 금액)를 만들어요. ~/.config/plasma-localerc [Formats]에 KDE 지역 설정 창과 같게 써요.
// 부르는 곳: 설정 앱 RegionFormats.qml 이 "sb.regionfmt.<함수>" 로 불러요.
#include "regionfmt.h"

#include <algorithm>
#include <cstdlib>

#include "timelang.h"

namespace ds::settings::sb::regionfmt {

using timelang::generated;
using timelang::norm;
using timelang::sys_lang;

static const char *CATS[] = {"LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER"};
static const char *FILE_ = "plasma-localerc";

// Korean names of languages and countries; anything else shows its code
static const std::pair<const char *, const char *> LANGS[] = {
    {"af", "아프리칸스어"}, {"am", "암하라어"}, {"ar", "아랍어"}, {"as", "아삼어"}, {"az", "아제르바이잔어"}, {"be", "벨라루스어"},
    {"bg", "불가리아어"}, {"bn", "벵골어"}, {"bs", "보스니아어"}, {"ca", "카탈로니아어"}, {"cs", "체코어"}, {"cy", "웨일스어"},
    {"da", "덴마크어"}, {"de", "독일어"}, {"el", "그리스어"}, {"en", "영어"}, {"eo", "에스페란토어"}, {"es", "스페인어"},
    {"et", "에스토니아어"}, {"eu", "바스크어"}, {"fa", "페르시아어"}, {"fi", "핀란드어"}, {"fil", "필리핀어"}, {"fr", "프랑스어"},
    {"ga", "아일랜드어"}, {"gl", "갈리시아어"}, {"gu", "구자라트어"}, {"he", "히브리어"}, {"hi", "힌디어"}, {"hr", "크로아티아어"},
    {"hu", "헝가리어"}, {"hy", "아르메니아어"}, {"id", "인도네시아어"}, {"is", "아이슬란드어"}, {"it", "이탈리아어"},
    {"ja", "일본어"}, {"ka", "조지아어"}, {"kk", "카자흐어"}, {"km", "크메르어"}, {"kn", "칸나다어"}, {"ko", "한국어"},
    {"ky", "키르기스어"}, {"lo", "라오어"}, {"lt", "리투아니아어"}, {"lv", "라트비아어"}, {"mk", "마케도니아어"},
    {"ml", "말라얄람어"}, {"mn", "몽골어"}, {"mr", "마라티어"}, {"ms", "말레이어"}, {"my", "미얀마어"}, {"nb", "노르웨이어(보크몰)"},
    {"ne", "네팔어"}, {"nl", "네덜란드어"}, {"nn", "노르웨이어(뉘노르스크)"}, {"pa", "펀자브어"}, {"pl", "폴란드어"},
    {"pt", "포르투갈어"}, {"ro", "루마니아어"}, {"ru", "러시아어"}, {"sa", "산스크리트어"}, {"si", "싱할라어"}, {"sk", "슬로바키아어"},
    {"sl", "슬로베니아어"}, {"sq", "알바니아어"}, {"sr", "세르비아어"}, {"sv", "스웨덴어"}, {"sw", "스와힐리어"},
    {"ta", "타밀어"}, {"te", "텔루구어"}, {"tg", "타지크어"}, {"th", "태국어"}, {"tok", "토키포나"}, {"tr", "터키어"}, {"uk", "우크라이나어"},
    {"ur", "우르두어"}, {"uz", "우즈베크어"}, {"vi", "베트남어"}, {"zh", "중국어"}, {"C", "기본(C)"},
};
static const std::pair<const char *, const char *> COUNTRIES[] = {
    {"AE", "아랍에미리트"}, {"AR", "아르헨티나"}, {"AT", "오스트리아"}, {"AU", "오스트레일리아"}, {"BE", "벨기에"}, {"BG", "불가리아"},
    {"BR", "브라질"}, {"BY", "벨라루스"}, {"CA", "캐나다"}, {"CH", "스위스"}, {"CL", "칠레"}, {"CN", "중국"}, {"CO", "콜롬비아"},
    {"CZ", "체코"}, {"DE", "독일"}, {"DK", "덴마크"}, {"EE", "에스토니아"}, {"EG", "이집트"}, {"ES", "스페인"}, {"FI", "핀란드"},
    {"FR", "프랑스"}, {"GB", "영국"}, {"GR", "그리스"}, {"HK", "홍콩"}, {"HR", "크로아티아"}, {"HU", "헝가리"},
    {"ID", "인도네시아"}, {"IE", "아일랜드"}, {"IL", "이스라엘"}, {"IN", "인도"}, {"IR", "이란"}, {"IS", "아이슬란드"},
    {"IT", "이탈리아"}, {"JP", "일본"}, {"KR", "대한민국"}, {"KZ", "카자흐스탄"}, {"LT", "리투아니아"}, {"LU", "룩셈부르크"},
    {"LV", "라트비아"}, {"MX", "멕시코"}, {"MY", "말레이시아"}, {"NG", "나이지리아"}, {"NL", "네덜란드"}, {"NO", "노르웨이"},
    {"NZ", "뉴질랜드"}, {"PE", "페루"}, {"PH", "필리핀"}, {"PK", "파키스탄"}, {"PL", "폴란드"}, {"PT", "포르투갈"},
    {"RO", "루마니아"}, {"RS", "세르비아"}, {"RU", "러시아"}, {"SA", "사우디아라비아"}, {"SE", "스웨덴"}, {"SG", "싱가포르"},
    {"SI", "슬로베니아"}, {"SK", "슬로바키아"}, {"TH", "태국"}, {"TR", "튀르키예"}, {"TW", "대만"}, {"UA", "우크라이나"},
    {"US", "미국"}, {"VE", "베네수엘라"}, {"VN", "베트남"}, {"ZA", "남아프리카 공화국"},
};
template <size_t N>
static const char *lookup(const std::pair<const char *, const char *> (&t)[N], std::string_view k) {
    for (auto &kv : t) if (k == kv.first) return kv.second;
    return nullptr;
}

// Python int(str): surrounding blanks, a sign, digits with single "_" between them
static bool py_int(std::string_view s0, long long &v) {
    std::string s = strip(s0), d;
    size_t k = 0;
    if (k < s.size() && (s[k] == '+' || s[k] == '-')) d += s[k++];
    if (k >= s.size()) return false;
    for (; k < s.size(); k++) {
        char c = s[k];
        if (c >= '0' && c <= '9') d += c;
        else if (c == '_' && k > 0 && s[k - 1] >= '0' && s[k - 1] <= '9' && k + 1 < s.size() && s[k + 1] >= '0' && s[k + 1] <= '9') continue;
        else return false;
    }
    v = strtoll(d.c_str(), nullptr, 10);
    return true;
}

using Dict = std::vector<std::pair<std::string, std::string>>;
static const std::string *dget(const Dict &d, std::string_view k) {
    for (auto &kv : d) if (kv.first == k) return &kv.second;
    return nullptr;
}

static std::string label(const std::string &loc, const Dict &conf) {
    std::string code = split(loc, '.')[0];
    size_t at = loc.find('@');
    std::string mod = at == std::string::npos ? "" : loc.substr(at + 1);
    size_t us = code.find('_');
    std::string ll = code.substr(0, us), cc = us == std::string::npos ? "" : code.substr(us + 1);
    std::string s;
    if (const char *ln = lookup(LANGS, ll)) {
        s = tr(ln);
        if (!cc.empty()) {
            const char *cn = lookup(COUNTRIES, cc);
            s += " (" + (cn ? tr(cn) : cc) + ")";
        }
    } else if (const std::string *c = dget(conf, loc); c && !c->empty()) {
        s = *c;
    } else {
        s = code;
    }
    return s + (mod.empty() ? "" : " @" + mod);
}

// 1234.56 in the LC_MONETARY of `locale -k`: symbol place, grouping, decimals
static std::string money(const Dict &d) {
    auto num = [&](std::string_view key, long long def) {
        const std::string *v = dget(d, key);
        long long n;
        return v ? (py_int(*v, n) ? n : def) : def;
    };
    long long frac = num("frac_digits", 2);
    if (frac < 0 || frac > 4) frac = 2;
    std::string v = fmt("%.*f", (int)frac, 1234.56);
    size_t dot = v.find('.');
    std::string ip = v.substr(0, dot), fp = dot == std::string::npos ? "" : v.substr(dot + 1);
    const std::string *gp = dget(d, "mon_grouping");
    std::string g = split(gp ? *gp : "3", ';')[0];
    const std::string *sp = dget(d, "mon_thousands_sep");
    std::string sep = sp ? *sp : "";
    bool isdig = !g.empty() && std::all_of(g.begin(), g.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (isdig) {
        long long gi = strtoll(g.c_str(), nullptr, 10);
        if (gi > 0 && gi < (long long)ip.size() && !sep.empty()) ip = ip.substr(0, ip.size() - gi) + sep + ip.substr(ip.size() - gi);
    }
    const std::string *dp = dget(d, "mon_decimal_point");
    std::string point = dp && !dp->empty() ? *dp : ".";
    std::string amt = ip + (fp.empty() ? "" : point + fp);
    const std::string *sy = dget(d, "currency_symbol");
    std::string sym = sy ? *sy : "";
    std::string space = num("p_sep_by_space", 0) == 1 ? " " : "";
    return num("p_cs_precedes", 1) == 1 ? sym + space + amt : amt + space + sym;
}

// samples for the chosen locales, one shell
static Json samples(const Dict &cur) {
    Env e{{"LC_ALL", ""}, {"LANG", "C"}, {"LC_CTYPE", "C.UTF-8"}};
    for (auto &kv : cur) e.push_back(kv);
    static const std::string script = R"sh(locale -k LC_MONETARY LC_MEASUREMENT LC_PAPER; )sh"
                                      R"sh(echo "number=$(LC_ALL="$LC_NUMERIC" /usr/bin/printf "%'.2f" 1234.56)"; )sh"
                                      R"sh(echo "date=$(date "+%x %X")")sh";
    Run r = sh({"sh", "-c", script}, 5, e);
    Dict d;
    for (auto &line : lines(r.out)) {
        size_t eq = line.find('=');
        std::string k = line.substr(0, eq), v = eq == std::string::npos ? "" : strip(std::string_view(line).substr(eq + 1));
        size_t a = v.find_first_not_of('"'), b = v.find_last_not_of('"');
        v = a == std::string::npos ? "" : v.substr(a, b - a + 1);
        if (!dget(d, k)) d.emplace_back(k, v);
    }
    long long h = 0, w = 0;
    {
        const std::string *hs = dget(d, "height"), *ws = dget(d, "width");
        bool okh = !hs || py_int(*hs, h), okw = !ws || py_int(*ws, w);
        if (!hs) h = 0;
        if (!ws) w = 0;
        if (!okh || !okw) h = w = 0;
    }
    std::string paper = (w == 210 && h == 297) ? "A4" : (w == 216 && h == 279) ? "Letter" : w ? fmt("%lld×%lld mm", w, h) : "";
    const std::string *mp = dget(d, "measurement");
    std::string meas = mp ? *mp : "";
    auto get = [&](std::string_view k) { const std::string *p = dget(d, k); return p ? *p : std::string(); };
    return Json::obj({
        {"LC_NUMERIC", get("number")},
        {"LC_TIME", get("date")},
        {"LC_MONETARY", dget(d, "currency_symbol") ? money(d) : ""},
        {"LC_MEASUREMENT", meas == "1" ? tr("미터법 (cm, kg)") : meas == "2" ? tr("미국식 (인치, 파운드)") : ""},
        {"LC_PAPER", paper},
    });
}

static std::string fallback_lang() {
    std::string sl = sys_lang();
    if (!sl.empty()) return sl;
    return env("LANG", "en_US.UTF-8");
}

Json state() {
    Dict conf;
    for (auto &p : timelang::table()) {
        bool found = false;
        for (auto &kv : conf) if (kv.first == p[0]) { kv.second = p[4]; found = true; }
        if (!found) conf.emplace_back(p[0], p[4]);
    }
    auto locs = generated();
    std::string lang = kread(FILE_, "Formats", "LANG", "");
    lang = norm(lang.empty() ? fallback_lang() : lang);
    Dict cats;
    for (auto *k : CATS) {   // a category plasma-localerc does not set is what /etc/locale.conf's LC_* line says
        std::string v = norm(kread(FILE_, "Formats", k, ""));
        if (v.empty()) v = timelang::sys_cat(k);
        cats.emplace_back(k, v == lang ? std::string() : v);
    }
    std::vector<std::string> check{lang};
    for (auto &kv : cats) check.push_back(kv.second);
    for (auto &l : check)   // saved but not generated (any more): still shown as the choice
        if (!l.empty() && std::find(locs.begin(), locs.end(), l) == locs.end()) locs.push_back(l);
    std::vector<std::pair<std::string, std::string>> lst;
    for (auto &l : locs) lst.emplace_back(label(l, conf), l);
    std::stable_sort(lst.begin(), lst.end(), [](auto &a, auto &b) { return a.first < b.first; });
    Json jl = Json::arr();
    for (auto &x : lst) jl.push(Json::obj({{"id", x.second}, {"label", x.first}}));
    Json jc = Json::obj();
    Dict eff;
    for (auto &kv : cats) {
        jc.set(kv.first, kv.second);
        eff.emplace_back(kv.first, kv.second.empty() ? lang : kv.second);
    }
    return Json::obj({{"list", jl}, {"lang", lang}, {"cats", jc}, {"samples", samples(eff)}});
}

static bool is_generated(const std::string &loc) {
    auto g = generated();
    return std::find(g.begin(), g.end(), loc) != g.end();
}

Json set_lang(const std::string &loc0) {
    std::string loc = norm(loc0);
    if (!is_generated(loc)) return Json::obj({{"ok", false}});
    return Json::obj({{"ok", kwrite(FILE_, "Formats", "LANG", loc)}});
}

Json set_cat(const std::string &cat, const std::string &loc0) {
    std::string loc = norm(loc0);
    bool known = false;
    for (auto *k : CATS) if (cat == k) known = true;
    if (!known) return Json::obj({{"ok", false}});
    if (loc.empty()) {
        std::string had = kread(FILE_, "Formats", "LANG", "");
        std::string lang = norm(had.empty() ? fallback_lang() : had);
        std::string s = timelang::sys_cat(cat);
        if (!s.empty() && s != lang) {   // /etc/locale.conf sets this category to another locale: removing the key would leave that one
            if (had.empty()) kwrite(FILE_, "Formats", "LANG", lang);
            return Json::obj({{"ok", kwrite(FILE_, "Formats", cat, lang)}});
        }
        return Json::obj({{"ok", sh({"kwriteconfig6", "--file", FILE_, "--group", "Formats", "--key", cat, "--delete"}).rc == 0}});
    }
    if (!is_generated(loc)) return Json::obj({{"ok", false}});
    if (kread(FILE_, "Formats", "LANG", "").empty())   // LANG is what the categories fall back to: written too
        kwrite(FILE_, "Formats", "LANG", norm(fallback_lang()));
    return Json::obj({{"ok", kwrite(FILE_, "Formats", cat, loc)}});
}

// ---- CLI table
static std::string py_str(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Int: return std::to_string(j.i());
    case Json::Bool: return j.b() ? "True" : "False";
    case Json::Null: return "None";
    default: return "";
    }
}
static Json missing(const char *f) { return err(std::string("TypeError: ") + f + "() missing a required argument"); }

SB_FN("regionfmt.state", [](const Json &) -> Json { return state(); });
SB_FN("regionfmt.set_lang", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_lang");
    return set_lang(py_str(a[size_t{0}]));
});
SB_FN("regionfmt.set_cat", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_cat");
    return set_cat(a[size_t{0}].is_str() ? a[size_t{0}].s() : "", py_str(a[1]));
});

} // namespace ds::settings::sb::regionfmt
