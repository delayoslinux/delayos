// 하는 일: 표준 시간대, 자동 시간 맞춤, 표시 언어, 자판 배열, 지역 형식을 읽고 바꿔요 (timedatectl, delay-setlang, kxkbrc).
// 부르는 곳: 설정 앱 Time.qml 이 "sb.timelang.<함수>" 로 불러요. regionfmt.cpp 가 언어 목록·로캘 도우미를 같이 써요.
#include "timelang.h"

#include <algorithm>
#include <filesystem>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <functional>
#include <thread>

namespace ds::settings::sb::timelang {

static const char *LANG_TABLE = "/usr/share/delayos/languages.conf";
// the categories a format sample shows (regionfmt's CATS)
static const char *FMT_KEYS[] = {"LC_NUMERIC", "LC_TIME", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER"};
static const char *LC_KEYS[] = {"LC_NUMERIC", "LC_TIME",  "LC_MONETARY", "LC_MEASUREMENT", "LC_COLLATE",
                                "LC_CTYPE",   "LC_PAPER", "LC_ADDRESS",  "LC_NAME",        "LC_TELEPHONE"};

static std::vector<std::pair<std::string, std::string>> layouts_fixed() {
    return {{"kr", tr("한국어")}, {"us", tr("영어(미국)")}, {"jp", tr("일본어")}, {"de", tr("독일어")}, {"fr", tr("프랑스어")}};
}

// Python str.lower() for the scripts language names use (Latin-1/Extended-A, Greek, Cyrillic); the rest as is
static std::string u8lower(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (size_t k = 0; k < s.size();) {
        unsigned char c = s[k];
        uint32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6 && k + 1 < s.size()) { cp = (c & 31) << 6 | (s[k + 1] & 63); n = 2; }
        else { o += (char)c; k++; continue; }   // 3- and 4-byte sequences: no case mapping needed here
        if (n == 1) { o += (char)(cp >= 'A' && cp <= 'Z' ? cp + 32 : cp); k++; continue; }
        if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3AB && cp != 0x3A2) || (cp >= 0x410 && cp <= 0x42F)) cp += 0x20;
        else if (cp >= 0x400 && cp <= 0x40F) cp += 0x50;
        else if (cp >= 0x100 && cp <= 0x17F && cp != 0x130 && cp != 0x138 && cp != 0x149 && cp != 0x178 && cp != 0x17F) {
            // pairs: even upper / odd lower, except 0x139-0x148 and 0x179-0x17E (odd upper)
            bool odd_upper = (cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E);
            if (odd_upper ? (cp & 1) : !(cp & 1)) cp += 1;
        }
        o += (char)(0xC0 | cp >> 6);
        o += (char)(0x80 | (cp & 63));
        k += 2;
    }
    return o;
}

// syskit.parallel: at most 8 workers, results in call order
static std::vector<std::string> run_parallel(const std::vector<std::function<std::string()>> &calls) {
    std::vector<std::string> res(calls.size());
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t k; (k = next++) < calls.size();) res[k] = calls[k]();
    };
    size_t n = std::max<size_t>(1, std::min<size_t>(8, calls.size()));
    std::vector<std::thread> th;
    for (size_t k = 1; k < n; k++) th.emplace_back(work);
    work();
    for (auto &t : th) t.join();
    return res;
}

std::vector<std::vector<std::string>> table() {
    std::vector<std::vector<std::string>> res;
    std::string data;
    if (!read_file(LANG_TABLE, data))
        return {{"en_US.UTF-8", "us", "", "-", "English (United States)"}, {"ko_KR.UTF-8", "kr", "kr104", "hangul", "한국어"}};
    for (auto &line : lines(data)) {
        auto p = split(line, '|');
        if (!starts(line, "#") && p.size() >= 5 && !p[0].empty()) res.push_back(std::move(p));
    }
    return res;
}

std::string norm(std::string loc) { return replace_all(replace_all(std::move(loc), ".utf8", ".UTF-8"), ".utf-8", ".UTF-8"); }

std::string sys_lang() {
    std::string data;
    if (!read_file("/etc/locale.conf", data)) return "";
    for (auto &line : lines(data)) {
        if (!starts(line, "LANG=")) continue;
        std::string v = strip(std::string_view(line).substr(5));
        size_t a = v.find_first_not_of('"'), b = v.find_last_not_of('"');
        return a == std::string::npos ? "" : v.substr(a, b - a + 1);
    }
    return "";
}

// LC_* lines of /etc/locale.conf: the installer writes them when the region differs from the language, and they
// are in every session's environment. Where plasma-localerc says nothing about a category, this is in effect.
std::string sys_cat(const std::string &key) {
    std::string data;
    if (!read_file("/etc/locale.conf", data)) return "";
    const std::string pre = key + "=";
    for (auto &line : lines(data)) {
        std::string l = strip(std::string_view(line));
        if (l.compare(0, pre.size(), pre) != 0) continue;
        std::string v = l.substr(pre.size());
        size_t a = v.find_first_not_of('"'), b = v.find_last_not_of('"');
        if (a != std::string::npos) return norm(v.substr(a, b - a + 1));
    }
    return "";
}

std::vector<std::string> generated() {
    std::vector<std::string> res;
    for (auto &l0 : lines(out({"locale", "-a"}))) {
        std::string l = strip(l0);
        size_t dot = l.find('.');
        if (dot == std::string::npos || !contains(l, "_")) continue;
        if (!starts(replace_all(lower(l.substr(dot + 1)), "-", ""), "utf8")) continue;
        std::string n = norm(l);
        if (std::find(res.begin(), res.end(), n) == res.end()) res.push_back(n);
    }
    return res;
}

// the time now in zone tz (tzdb of libstdc++, the same data zoneinfo reads); false: unknown zone
static bool zone_now(const std::string &tz, struct tm &t, std::string &abbrev) {
    using namespace std::chrono;
    if (tz.empty() || !is_file("/usr/share/zoneinfo/tzdata.zi")) return false;   // get_tzdb() would throw without it
    const tzdb &db = get_tzdb();
    auto find = [&](const std::string &name) -> const time_zone * {
        auto it = std::lower_bound(db.zones.begin(), db.zones.end(), name,
                                   [](const time_zone &a, const std::string &b) { return a.name() < b; });
        return it != db.zones.end() && it->name() == name ? &*it : nullptr;
    };
    const time_zone *z = find(tz);
    if (!z)
        for (auto &l : db.links)
            if (l.name() == tz) { z = find(std::string(l.target())); break; }
    if (!z) return false;
    auto now = floor<seconds>(system_clock::now());
    sys_info info = z->get_info(now);
    local_seconds lt = z->to_local(now);
    local_days dp = floor<days>(lt);
    year_month_day ymd{dp};
    hh_mm_ss hms{lt - dp};
    memset(&t, 0, sizeof t);
    t.tm_year = (int)ymd.year() - 1900;
    t.tm_mon = (int)(unsigned)ymd.month() - 1;
    t.tm_mday = (int)(unsigned)ymd.day();
    t.tm_hour = (int)hms.hours().count();
    t.tm_min = (int)hms.minutes().count();
    t.tm_sec = (int)hms.seconds().count();
    t.tm_wday = (int)weekday{dp}.c_encoding();
    t.tm_yday = (int)(dp - local_days{ymd.year() / January / 1}).count();
    t.tm_isdst = info.save != minutes{0};
    t.tm_gmtoff = info.offset.count();
    abbrev = info.abbrev;
    t.tm_zone = abbrev.c_str();
    return true;
}

static std::string ftime(const std::string &f, const struct tm &t) {
    if (f.empty()) return "";
    std::string buf(256, '\0');
    for (int k = 0; k < 6; k++) {
        size_t n = strftime(buf.data(), buf.size(), f.c_str(), &t);
        if (n > 0) return buf.substr(0, n);
        buf.resize(buf.size() * 4);
    }
    return "";
}

// ---- Korean typing = the "hangul" entry of the fcitx5 profile (kime: always on)
static std::string fcitx_profile() { return home() + "/.config/fcitx5/profile"; }
static bool profile_has_hangul() {
    std::string t;
    if (!read_file(fcitx_profile(), t)) return false;
    for (auto &l : lines(t)) if (strip(l) == "Name=hangul") return true;
    return false;
}
// The keyboard layouts that can really be typed: the keyboard-<layout>[-<variant>] items of fcitx5's group
// (fcitx5 is KWin's input method). kxkbrc is not that list: fcitx5 writes its default layout alone into it
// every time it starts, so a list kept there was back to one layout after the next login (2026.12.24 bug
// check). Without fcitx5 (kime, or no profile yet) kxkbrc is the list.
static void current_layouts(std::vector<std::string> &lay, std::vector<std::string> &var) {
    lay.clear();
    var.clear();
    std::string t;
    if (!have("kime") && have("fcitx5") && read_file(fcitx_profile(), t)) {
        bool items = false;
        for (auto &l0 : lines(t)) {
            std::string l = strip(l0);
            if (!l.empty() && l[0] == '[') { items = l.rfind("[Groups/0/Items/", 0) == 0; continue; }
            if (!items || l.rfind("Name=keyboard-", 0) != 0) continue;
            std::string n = l.substr(14);
            size_t d = n.find('-');
            lay.push_back(d == std::string::npos ? n : n.substr(0, d));
            var.push_back(d == std::string::npos ? "" : n.substr(d + 1));
        }
    }
    if (!lay.empty()) return;
    lay = split(kread("kxkbrc", "Layout", "LayoutList", "us"), ',', true);
    var = split(kread("kxkbrc", "Layout", "VariantList", ""), ',');
}

Json set_hangul(bool on) {
    if (have("kime")) return Json::obj({{"ok", true}});
    std::string t;
    read_file(fcitx_profile(), t);
    std::vector<std::string> out_l, ls = lines(t);
    if (ls.empty()) ls = {"[Groups/0]", "Name=Default", "Default Layout=us", "DefaultIM=keyboard-us", "", "[Groups/0/Items/0]",
                          "Name=keyboard-us", "Layout=", "", "[GroupOrder]", "0=Default"};
    int maxi = -1;
    for (auto &l : ls)
        if (l.rfind("[Groups/0/Items/", 0) == 0) maxi = std::max(maxi, atoi(l.c_str() + 16));
    if (on) {
        if (profile_has_hangul()) return Json::obj({{"ok", true}});
        bool done = false;
        for (auto &l : ls) {
            if (!done && l == "[GroupOrder]") {
                out_l.push_back("[Groups/0/Items/" + std::to_string(maxi + 1) + "]");
                out_l.push_back("Name=hangul");
                out_l.push_back("Layout=");
                out_l.push_back("");
                done = true;
            }
            out_l.push_back(l);
        }
        if (!done) { out_l.push_back("[Groups/0/Items/" + std::to_string(maxi + 1) + "]"); out_l.push_back("Name=hangul"); out_l.push_back("Layout="); }
    } else {
        // drop the section whose Name is hangul (its header line to the blank line after it); keep at least the first item
        size_t i = 0;
        while (i < ls.size()) {
            if (ls[i].rfind("[Groups/0/Items/", 0) == 0) {
                size_t j = i + 1;
                bool h = false;
                while (j < ls.size() && ls[j].rfind("[", 0) != 0) { if (strip(ls[j]) == "Name=hangul") h = true; j++; }
                if (h) { i = j; continue; }
            }
            out_l.push_back(ls[i++]);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(home() + "/.config/fcitx5", ec);
    if (!write_file(fcitx_profile(), join(out_l, "\n") + "\n")) return Json::obj({{"ok", false}});
    sh({"fcitx5-remote", "-r"}, 5);
    return Json::obj({{"ok", true}});
}

Json state() {
    std::vector<std::pair<std::string, std::string>> d;
    auto dget = [&](std::string_view k, std::string def) {
        for (auto &kv : d) if (kv.first == k) return kv.second;
        return def;
    };
    for (auto &l : lines(out({"timedatectl", "show"}))) {
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        bool found = false;
        for (auto &kv : d) if (kv.first == k) { kv.second = v; found = true; }
        if (!found) d.emplace_back(k, v);
    }
    std::string fmt_ = kread("plasma-localerc", "Formats", "LANG", "");
    if (fmt_.empty()) fmt_ = strip(env("LANG"));
    if (fmt_.empty()) fmt_ = "en_US.UTF-8";
    std::string sl = sys_lang();
    std::string lang = norm(!sl.empty() ? sl : fmt_);
    std::string tz = dget("Timezone", "UTC");
    // the time in the zone timedatectl reports now (a zone changed since start must show at once)
    struct tm now{};
    std::string abbrev;
    if (!zone_now(tz, now, abbrev)) {
        time_t t = time(nullptr);
        localtime_r(&t, &now);
    }
    auto tbl = table();
    Json langs = Json::arr();
    bool have_lang = false;
    for (auto &p : tbl) {
        langs.push(Json::obj({{"id", p[0]}, {"label", p[4]}}));
        if (p[0] == lang) have_lang = true;
    }
    if (!lang.empty() && !have_lang) langs.items().insert(langs.items().begin(), Json::obj({{"id", lang}, {"label", lang}}));
    std::vector<std::string> cur, cur_v;
    current_layouts(cur, cur_v);
    auto choices = layouts_fixed();
    std::vector<std::string> cur_l;
    for (auto &p : tbl)
        if (p[0] == lang) { cur_l = split(p[1], ',', true); break; }
    std::vector<std::string> extra = cur_l;
    extra.insert(extra.end(), cur.begin(), cur.end());
    for (auto &x : extra) {
        bool in = false;
        for (auto &c : choices) if (c.first == x) in = true;
        if (!in) choices.emplace_back(x, x);
    }
    Json lc = Json::arr();
    for (auto &c : choices) lc.push(Json::obj({{"id", c.first}, {"label", c.second}}));
    std::string ime = have("kime") ? "kime" : have("fcitx5") ? "fcitx5" : "";
    return Json::obj({
        {"timezone", tz},
        {"ntp", dget("NTP", "") == "yes"},
        {"date", ftime("%Y-%m-%d", now)},
        {"time", ftime("%H:%M", now)},
        {"now", ftime(tr("%Y년 %-m월 %-d일 %H:%M"), now)},
        {"lang", lang},
        {"langs", langs},
        {"layouts", Json::strs(cur)},
        {"layoutChoices", lc},
        {"use24h", kread("plasma-localerc", "Formats", "LC_TIME", fmt_) != "en_US.UTF-8"},
        {"ime", ime},
        {"hangul", !ime.empty() && (ime == "kime" || profile_has_hangul())},
    });
}

Json timezones() { return Json::strs(lines(out({"timedatectl", "list-timezones"}))); }

Json set_timezone(const std::string &tz) {
    return Json::obj({{"ok", sh({"timedatectl", "set-timezone", tz}, 600).rc == 0}});   // 600 s: a polkit prompt may stay open
}

Json set_ntp(bool on) { return Json::obj({{"ok", sh({"timedatectl", "set-ntp", on ? "true" : "false"}, 600).rc == 0}}); }

static void reload_layouts() {
    sh({"dbus-send", "--session", "--type=signal", "--reply-timeout=100", "/Layouts", "org.kde.keyboard.reloadConfig"});
}

Json set_lang(const std::string &loc) {
    // delay-setlang (through the helper) writes the system and this user's files; a cancelled prompt changes nothing
    if (sh({"pkexec", "/usr/lib/delayos/delay-sys-helper", "set-lang", loc}, 300).rc != 0) return Json::obj({{"ok", false}});
    reload_layouts();
    return Json::obj({{"ok", true}, {"system", true}});
}

// Python str() of a JSON scalar (what reaches the regex)
static std::string py_str(const Json &j) {
    switch (j.type()) {
    case Json::Str: return j.s();
    case Json::Int: return std::to_string(j.i());
    case Json::Bool: return j.b() ? "True" : "False";
    case Json::Null: return "None";
    default: return "";
    }
}
static bool layout_id(const std::string &s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

Json set_layouts(const Json &lst0) {
    std::vector<std::string> lst;
    if (lst0.is_arr())
        for (auto &x : lst0.items()) lst.push_back(py_str(x));
    if (lst.empty() || !std::all_of(lst.begin(), lst.end(), layout_id)) return Json::obj({{"ok", false}});
    // VariantList goes by position (kr + kr104): keep each layout's own variant
    std::vector<std::string> old, oldv;
    current_layouts(old, oldv);
    std::vector<std::pair<std::string, std::string>> vmap;
    for (size_t k = 0; k < old.size(); k++) {
        bool in = false;
        for (auto &kv : vmap) if (kv.first == old[k]) in = true;
        if (!in) vmap.emplace_back(old[k], k < oldv.size() ? oldv[k] : "");
    }
    std::vector<std::string> vars;
    for (auto &x : lst) {
        std::string v;
        for (auto &kv : vmap) if (kv.first == x) { v = kv.second; break; }
        vars.push_back(v);
    }
    kwrite("kxkbrc", "Layout", "LayoutList", join(lst, ","));
    kwrite("kxkbrc", "Layout", "VariantList", join(vars, ","));
    kwrite("kxkbrc", "Layout", "Use", "true");
    reload_layouts();
    // fcitx5 (KWin's input method) is what decides the layouts that can be typed: the list goes into its group
    // as well, or the switch did nothing and was back at the next login (2026.12.24 bug check)
    sh({"/usr/lib/delayos/delay-layout-sync", join(lst, ","), join(vars, ",")}, 15);
    return Json::obj({{"ok", true}});
}

static bool digits(std::string_view s, size_t a, size_t n) {
    if (a + n > s.size()) return false;
    for (size_t k = a; k < a + n; k++) if (s[k] < '0' || s[k] > '9') return false;
    return true;
}
static int num(std::string_view s, size_t a, size_t n) {
    int v = 0;
    for (size_t k = a; k < a + n; k++) v = v * 10 + (s[k] - '0');
    return v;
}

Json set_time(const std::string &date, const std::string &hm) {
    Json bad = Json::obj({{"ok", false}, {"msg", "format"}});
    // ^\d{4}-\d{2}-\d{2}$ and ^\d{1,2}:\d{2}$
    if (date.size() != 10 || !digits(date, 0, 4) || date[4] != '-' || !digits(date, 5, 2) || date[7] != '-' || !digits(date, 8, 2))
        return bad;
    size_t colon = hm.find(':');
    if (colon == std::string::npos || colon < 1 || colon > 2 || !digits(hm, 0, colon) || hm.size() != colon + 3 ||
        !digits(hm, colon + 1, 2))
        return bad;
    int y = num(date, 0, 4), mo = num(date, 5, 2), d = num(date, 8, 2), h = num(hm, 0, colon), mi = num(hm, colon + 1, 2);
    // strptime + datetime: real calendar dates, 0-23 h, 0-59 min
    static const int mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (y < 1 || mo < 1 || mo > 12 || d < 1 || d > mdays[mo - 1] + (mo == 2 && leap) || h > 23 || mi > 59) return bad;
    if (y < 2000 || y > 2099) return bad;
    int rc = sh({"timedatectl", "set-time", fmt("%04d-%02d-%02d %02d:%02d:00", y, mo, d, h, mi)}, 600).rc;
    return Json::obj({{"ok", rc == 0}});
}

// ---- 지역 형식: plasma-localerc [Formats]
static std::string sample(const std::string &loc) {
    // the format in double quotes, so its ' (thousands grouping) needs no shell quoting trick
    static const std::string script = R"sh(printf "%s  ·  %'.2f  ·  %s" "$(date "+%x %X")" 1234567.89 "$(locale currency_symbol)")sh";
    Run r = sh({"bash", "-c", script}, 5, {{"LC_ALL", loc}});
    return r.rc == 0 ? strip(r.out) : "";
}

Json formats() {
    std::vector<std::pair<std::string, std::string>> names;   // later lines win, as a dict
    for (auto &p : table()) {
        bool found = false;
        for (auto &kv : names) if (kv.first == p[0]) { kv.second = p[4]; found = true; }
        if (!found) names.emplace_back(p[0], p[4]);
    }
    auto name = [&](const std::string &id) -> std::string {
        for (auto &kv : names) if (kv.first == id) return kv.second;
        return "";
    };
    std::string sl = sys_lang();
    std::string lang = norm(!sl.empty() ? sl : env("LANG", "en_US.UTF-8"));
    std::string base = norm(kread("plasma-localerc", "Formats", "LANG", ""));
    if (base.empty()) base = lang;
    // in effect per category: plasma-localerc, else the LC_* line of /etc/locale.conf, else LANG
    bool detailed = false;
    std::string cur;
    for (auto *k : FMT_KEYS) {
        std::string e = norm(kread("plasma-localerc", "Formats", k, ""));
        if (e.empty()) e = sys_cat(k);
        if (e.empty()) e = base;
        if (cur.empty()) cur = e;
        else if (e != cur) detailed = true;
    }
    if (detailed) cur = base;
    else if (cur == lang) cur = "";
    auto locs = generated();
    if (!cur.empty() && std::find(locs.begin(), locs.end(), cur) == locs.end()) locs.insert(locs.begin(), cur);
    std::vector<std::pair<std::string, std::string>> keyed;
    for (auto &l : locs) { std::string n = name(l); keyed.emplace_back(u8lower(n.empty() ? l : n), l); }
    std::stable_sort(keyed.begin(), keyed.end(), [](auto &a, auto &b) { return a.first < b.first; });
    locs.clear();
    for (auto &k : keyed) locs.push_back(k.second);
    // samples run a shell per locale: side by side
    std::vector<std::function<std::string()>> calls;
    calls.push_back([lang] { return sample(lang); });
    for (auto &l : locs) calls.push_back([l] { return sample(l); });
    auto samples = run_parallel(calls);
    Json lst = Json::arr();
    lst.push(Json::obj({{"id", ""}, {"label", tr("표시 언어와 같게")}, {"sample", samples[0]}}));
    for (size_t k = 0; k < locs.size(); k++) {
        const std::string &l = locs[k];
        std::string code = split(l, '.')[0], n = name(l);
        lst.push(Json::obj({{"id", l}, {"label", !n.empty() ? n + " (" + code + ")" : code}, {"sample", samples[k + 1]}}));
    }
    return Json::obj({{"cur", cur}, {"detailed", detailed}, {"list", lst}});
}

Json set_formats(const std::string &loc0) {
    std::string loc = loc0;
    if (!loc.empty()) {
        auto g = generated();
        if (std::find(g.begin(), g.end(), loc) == g.end()) return Json::obj({{"ok", false}});
    }
    if (loc.empty()) {
        std::string sl = sys_lang();
        loc = norm(!sl.empty() ? sl : "en_US.UTF-8");
    }
    bool okw = kwrite("plasma-localerc", "Formats", "LANG", loc);
    for (auto *k : LC_KEYS) {
        std::string s = sys_cat(k);
        if (!s.empty() && s != loc) kwrite("plasma-localerc", "Formats", k, loc);   // /etc/locale.conf sets it: said here too
        else sh({"kwriteconfig6", "--file", "plasma-localerc", "--group", "Formats", "--key", k, "--delete"});
    }
    return Json::obj({{"ok", okw}});
}

// ---- CLI table (Python positional args; a missing one is a TypeError there)
static Json missing(const char *f) { return err(std::string("TypeError: ") + f + "() missing a required argument"); }
// non-str argv for subprocess: TypeError inside sh -> rc 127
static Json not_str() { return Json::obj({{"ok", false}}); }

SB_FN("timelang.state", [](const Json &) -> Json { return state(); });
SB_FN("timelang.timezones", [](const Json &) -> Json { return timezones(); });
SB_FN("timelang.set_timezone", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_timezone");
    return a[size_t{0}].is_str() ? set_timezone(a[size_t{0}].s()) : not_str();
});
SB_FN("timelang.set_ntp", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_ntp");
    return set_ntp(a[size_t{0}].truthy());
});
SB_FN("timelang.set_lang", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_lang");
    return a[size_t{0}].is_str() ? set_lang(a[size_t{0}].s()) : not_str();
});
SB_FN("timelang.set_hangul", [](const Json &a) -> Json { return set_hangul(a.size() >= 1 && a[size_t{0}].truthy()); });
SB_FN("timelang.set_layouts", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_layouts");
    return set_layouts(a[size_t{0}]);
});
SB_FN("timelang.set_time", [](const Json &a) -> Json {
    if (a.size() < 2) return missing("set_time");
    return set_time(py_str(a[size_t{0}]), py_str(a[1]));
});
SB_FN("timelang.formats", [](const Json &) -> Json { return formats(); });
SB_FN("timelang.set_formats", [](const Json &a) -> Json {
    if (a.size() < 1) return missing("set_formats");
    return set_formats(py_str(a[size_t{0}]));
});

} // namespace ds::settings::sb::timelang
