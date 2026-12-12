// 하는 일: calc.h 구현. 재귀 하강 계산기 + 단위 표 + ECB 환율(비동기 curl).
#include "search/calc.h"
#include "core/loop.h"
#include "search/kit.h"
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <spawn.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

namespace ds::calc {
Signal<> rates_changed;

std::string fmt(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v > 0 ? "∞" : "-∞";
    if (v == 0) return "0";
    char b[64];
    double a = std::fabs(v);
    if (a >= 1e15 || a < 1e-9) snprintf(b, sizeof b, "%.9e", v);
    else snprintf(b, sizeof b, "%.10g", v);
    std::string s = b;
    // "%.10g" may still give an exponent; trim zeros of the mantissa either way
    size_t e = s.find('e');
    std::string mant = s.substr(0, e), ex = e == std::string::npos ? "" : s.substr(e);
    if (mant.find('.') != std::string::npos) {
        while (!mant.empty() && mant.back() == '0') mant.pop_back();
        if (!mant.empty() && mant.back() == '.') mant.pop_back();
    }
    if (!ex.empty()) {   // e+05 -> e5
        std::string sign = ex[1] == '-' ? "-" : "";
        size_t k = 2;
        while (k < ex.size() && ex[k] == '0') k++;
        ex = "e" + sign + ex.substr(k);
    }
    return mant + ex;
}

// ===================================================================== calculator
namespace {
struct P {
    std::string_view s;
    size_t i = 0;
    int ops = 0;        // binary operators / functions / postfix seen
    bool err = false;
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++; }
    bool eat(std::string_view t) {
        ws();
        if (s.substr(i, t.size()) == t) { i += t.size(); return true; }
        return false;
    }
    int peek() { ws(); return i < s.size() ? uint8_t(s[i]) : 0; }
    bool starts_primary() {
        int c = peek();
        return c == '(' || isalpha(c) || isdigit(c) || c == '.' || s.substr(i, 2) == "π" || s.substr(i, 3) == "√";
    }

    double expr() {
        bool pct;
        double v = term(pct);
        for (;;) {
            int sgn;
            if (eat("+")) sgn = 1;
            else if (eat("-") || eat("−")) sgn = -1;
            else break;
            ops++;
            double r = term(pct);
            // 100 + 10% = 110 (a percentage applies to the left side, as calculators do)
            v = pct ? v + sgn * v * r : v + sgn * r;
        }
        return v;
    }
    double term(bool &pct) {
        double v = unary(pct);
        for (;;) {
            if (eat("*") || eat("×") || eat("·")) { ops++; bool p; v *= unary(p); pct = false; }
            else if (eat("/") || eat("÷")) { ops++; bool p; double d = unary(p); v /= d; pct = false; }
            else if (eat("mod")) { ops++; bool p; v = std::fmod(v, unary(p)); pct = false; }
            else if (starts_primary()) { bool p; v *= unary(p); pct = false; }   // implicit: 2pi, 3(4)
            else break;
        }
        return v;
    }
    double unary(bool &pct) {
        if (eat("-") || eat("−")) return -unary(pct);
        if (eat("+")) return unary(pct);
        return power(pct);
    }
    double power(bool &pct) {
        double b = postfix(pct);
        if (eat("^") || eat("**")) { ops++; bool p; pct = false; return std::pow(b, unary(p)); }
        if (eat("²")) { ops++; pct = false; return b * b; }
        if (eat("³")) { ops++; pct = false; return b * b * b; }
        return b;
    }
    double postfix(bool &pct) {
        double v = primary();
        pct = false;
        for (;;) {
            if (eat("!")) {
                ops++;
                if (v < 0 || v > 170 || v != std::floor(v)) { err = true; return 0; }
                double f = 1;
                for (int k = 2; k <= int(v); k++) f *= k;
                v = f;
            } else if (eat("%")) { ops++; v /= 100; pct = true; }
            else break;
        }
        return v;
    }
    double number() {
        std::string n;
        while (i < s.size()) {
            char c = s[i];
            if (isdigit(uint8_t(c)) || c == '.') { n += c; i++; continue; }
            // thousands separator: "1,000" (exactly three digits follow)
            if (c == ',' && !n.empty() && i + 3 < s.size() && isdigit(uint8_t(s[i + 1])) &&
                isdigit(uint8_t(s[i + 2])) && isdigit(uint8_t(s[i + 3])) && (i + 4 >= s.size() || !isdigit(uint8_t(s[i + 4])))) { i++; continue; }
            if ((c == 'e' || c == 'E') && i + 1 < s.size() &&
                (isdigit(uint8_t(s[i + 1])) || ((s[i + 1] == '-' || s[i + 1] == '+') && i + 2 < s.size() && isdigit(uint8_t(s[i + 2]))))) {
                n += 'e'; n += s[i + 1]; i += 2;
                while (i < s.size() && isdigit(uint8_t(s[i]))) n += s[i++];
                break;
            }
            break;
        }
        if (n.empty() || n == ".") { err = true; return 0; }
        char *end;
        double v = strtod(n.c_str(), &end);
        if (*end) err = true;
        return v;
    }
    double primary() {
        ws();
        if (i >= s.size()) { err = true; return 0; }
        if (eat("(")) {
            double v = expr();
            if (!eat(")")) { if (peek() != 0) err = true; }   // a missing last ")" is forgiven
            return v;
        }
        if (eat("π")) return M_PI;
        if (eat("√")) { ops++; bool p; return std::sqrt(postfix(p)); }
        char c = s[i];
        if (isdigit(uint8_t(c)) || c == '.') return number();
        if (isalpha(uint8_t(c))) {
            size_t a = i;
            while (i < s.size() && (isalnum(uint8_t(s[i])) || s[i] == '_')) i++;
            std::string w(s.substr(a, i - a));
            for (auto &ch : w) ch = char(tolower(uint8_t(ch)));
            if (w == "pi") return M_PI;
            if (w == "e") return M_E;
            if (w == "tau") return 2 * M_PI;
            static const struct { const char *n; double (*f)(double); } fns[] = {
                {"sqrt", [](double x) { return std::sqrt(x); }}, {"cbrt", [](double x) { return std::cbrt(x); }},
                {"abs", [](double x) { return std::fabs(x); }}, {"sin", [](double x) { return std::sin(x); }},
                {"cos", [](double x) { return std::cos(x); }}, {"tan", [](double x) { return std::tan(x); }},
                {"asin", [](double x) { return std::asin(x); }}, {"acos", [](double x) { return std::acos(x); }},
                {"atan", [](double x) { return std::atan(x); }}, {"sinh", [](double x) { return std::sinh(x); }},
                {"cosh", [](double x) { return std::cosh(x); }}, {"tanh", [](double x) { return std::tanh(x); }},
                {"ln", [](double x) { return std::log(x); }}, {"log", [](double x) { return std::log10(x); }},
                {"log10", [](double x) { return std::log10(x); }}, {"log2", [](double x) { return std::log2(x); }},
                {"exp", [](double x) { return std::exp(x); }}, {"round", [](double x) { return std::round(x); }},
                {"floor", [](double x) { return std::floor(x); }}, {"ceil", [](double x) { return std::ceil(x); }},
            };
            for (auto &f : fns)
                if (w == f.n) {
                    ops++;
                    bool p;
                    double x = eat("(") ? ([&] { double v = expr(); eat(")"); return v; })() : power(p);
                    return f.f(x);
                }
            err = true;
            return 0;
        }
        err = true;
        return 0;
    }
};
} // namespace

bool eval(std::string_view q, Answer &out) {
    while (!q.empty() && q.front() == ' ') q.remove_prefix(1);
    while (!q.empty() && q.back() == ' ') q.remove_suffix(1);
    bool forced = !q.empty() && q.front() == '=';
    if (forced) q.remove_prefix(1);
    if (q.empty() || q.size() > 200) return false;
    bool digit = false;
    for (char c : q) if (isdigit(uint8_t(c))) { digit = true; break; }
    if (!digit && !forced && q.find("π") == std::string_view::npos) return false;
    P p{q};
    double v = p.expr();
    p.ws();
    if (p.err || p.i != q.size() || (!forced && p.ops == 0) || std::isnan(v)) return false;
    out.unit = false;
    out.value = fmt(v);
    out.left = std::string(q);
    while (!out.left.empty() && out.left.front() == ' ') out.left.erase(0, 1);
    return true;
}

// ===================================================================== units
namespace {
enum Cat { Len, Mass, Area, Vol, Speed, Time, Data, Temp, Cur };
struct U { const char *sym; Cat cat; double f; const char *names; };   // names: '|' separated aliases
// factor = value in the category's base unit (m, kg, m², l, m/s, s, byte, -, EUR)
const U kUnits[] = {
    {"mm", Len, 1e-3, "mm|millimeter|millimeters|밀리미터|밀리"}, {"cm", Len, 1e-2, "cm|centimeter|centimeters|센티미터|센티|센치"},
    {"m", Len, 1, "m|meter|meters|metre|미터"}, {"km", Len, 1e3, "km|kilometer|kilometers|킬로미터|킬로"},
    {"in", Len, .0254, "in|inch|inches|\"|인치"}, {"ft", Len, .3048, "ft|foot|feet|'|피트"},
    {"yd", Len, .9144, "yd|yard|yards|야드"}, {"mi", Len, 1609.344, "mi|mile|miles|마일"},
    {"nmi", Len, 1852, "nmi|nauticalmile|해리"}, {"자", Len, 0.30303, "자|척"},
    {"mg", Mass, 1e-6, "mg|milligram|milligrams|밀리그램"}, {"g", Mass, 1e-3, "g|gram|grams|그램"},
    {"kg", Mass, 1, "kg|kilogram|kilograms|킬로그램|키로"}, {"t", Mass, 1000, "t|ton|tons|tonne|tonnes|톤"},
    {"oz", Mass, .028349523125, "oz|ounce|ounces|온스"}, {"lb", Mass, .45359237, "lb|lbs|pound|pounds|파운드"},
    {"st", Mass, 6.35029318, "stone|stones"}, {"근", Mass, .6, "근"}, {"돈", Mass, .00375, "돈"},
    {"m²", Area, 1, "m2|m²|sqm|제곱미터"}, {"km²", Area, 1e6, "km2|km²|제곱킬로미터"}, {"cm²", Area, 1e-4, "cm2|cm²"},
    {"ha", Area, 1e4, "ha|hectare|hectares|헥타르"}, {"acre", Area, 4046.8564224, "acre|acres|에이커"},
    {"ft²", Area, .09290304, "ft2|ft²|sqft"}, {"평", Area, 400.0 / 121.0, "평|py"},
    {"ml", Vol, 1e-3, "ml|mL|milliliter|milliliters|밀리리터"}, {"l", Vol, 1, "l|L|liter|liters|litre|리터"},
    {"gal", Vol, 3.785411784, "gal|gallon|gallons|갤런"}, {"qt", Vol, .946352946, "qt|quart|quarts"},
    {"pt", Vol, .473176473, "pint|pints"}, {"cup", Vol, .2365882365, "cup|cups|컵"},
    {"fl oz", Vol, .0295735295625, "floz|fl.oz"}, {"m³", Vol, 1000, "m3|m³"},
    {"m/s", Speed, 1, "m/s|mps"}, {"km/h", Speed, 1 / 3.6, "km/h|kmh|kph|시속"}, {"mph", Speed, .44704, "mph"},
    {"kn", Speed, 1852.0 / 3600.0, "kn|knot|knots|노트"},
    {"ms", Time, 1e-3, "ms|millisecond|milliseconds|밀리초"}, {"s", Time, 1, "s|sec|secs|second|seconds|초"},
    {"min", Time, 60, "min|mins|minute|minutes|분"}, {"h", Time, 3600, "h|hr|hrs|hour|hours|시간"},
    {"d", Time, 86400, "d|day|days|일"}, {"wk", Time, 604800, "wk|week|weeks|주"},
    {"yr", Time, 31557600, "yr|year|years|년"},
    {"bit", Data, .125, "bit|bits|b"}, {"B", Data, 1, "B|byte|bytes|바이트"},
    {"kB", Data, 1e3, "kb|kB|KB|kilobyte|kilobytes"}, {"MB", Data, 1e6, "mb|MB|megabyte|megabytes|메가"},
    {"GB", Data, 1e9, "gb|GB|gigabyte|gigabytes|기가"}, {"TB", Data, 1e12, "tb|TB|terabyte|terabytes|테라"},
    {"KiB", Data, 1024.0, "kib|KiB"}, {"MiB", Data, 1048576.0, "mib|MiB"}, {"GiB", Data, 1073741824.0, "gib|GiB"},
    {"TiB", Data, 1099511627776.0, "tib|TiB"},
    {"°C", Temp, 0, "c|°c|℃|celsius|섭씨|도"}, {"°F", Temp, 1, "f|°f|℉|fahrenheit|화씨"}, {"K", Temp, 2, "k|kelvin|켈빈"},
};
// currencies: ECB list + symbols/Korean names
const struct { const char *code; const char *names; } kCur[] = {
    {"EUR", "eur|€|euro|euros|유로"}, {"USD", "usd|$|dollar|dollars|달러|불"}, {"KRW", "krw|₩|won|원"},
    {"JPY", "jpy|¥|yen|엔|円"}, {"CNY", "cny|rmb|yuan|위안|元"}, {"GBP", "gbp|£|pound sterling|파운드화"},
    {"CHF", "chf"}, {"CAD", "cad"}, {"AUD", "aud"}, {"NZD", "nzd"}, {"HKD", "hkd"}, {"SGD", "sgd"}, {"SEK", "sek"},
    {"NOK", "nok"}, {"DKK", "dkk"}, {"PLN", "pln"}, {"CZK", "czk"}, {"HUF", "huf"}, {"RON", "ron"}, {"BGN", "bgn"},
    {"TRY", "try"}, {"ISK", "isk"}, {"INR", "inr|₹|rupee|루피"}, {"IDR", "idr"}, {"MYR", "myr"}, {"PHP", "php"},
    {"THB", "thb|฿|baht|바트"}, {"BRL", "brl"}, {"MXN", "mxn"}, {"ZAR", "zar"}, {"ILS", "ils|₪"},
};

// ---- ECB rates (1 EUR = rate X)
struct Rate { char code[4]; double r; };
std::vector<Rate> g_rates;
std::string g_rate_date;
time_t g_rates_mtime = 0, g_last_fetch = 0;
bool g_fetching = false;

std::string rates_path() {
    const char *x = getenv("XDG_CACHE_HOME");
    std::string base = x && *x ? x : std::string(getenv("HOME") ? getenv("HOME") : "/tmp") + "/.cache";
    std::string d = base + "/delayos";
    if (mkdir(d.c_str(), 0700) == 0 || errno == EEXIST) { if (access(d.c_str(), W_OK) == 0) return d + "/ecb.xml"; }
    const char *rt = getenv("XDG_RUNTIME_DIR");   // read-only home (live USB edge cases)
    d = std::string(rt ? rt : "/tmp") + "/delay-shell";
    mkdir(d.c_str(), 0700);
    return d + "/ecb.xml";
}
void load_rates() {
    std::string p = rates_path();
    struct stat st;
    if (stat(p.c_str(), &st) != 0 || st.st_mtime == g_rates_mtime) return;
    FILE *f = fopen(p.c_str(), "re");
    if (!f) return;
    g_rates_mtime = st.st_mtime;
    g_rates.clear();
    char line[512];
    while (fgets(line, sizeof line, f)) {
        const char *t = strstr(line, "time='");
        if (t) g_rate_date.assign(t + 6, 10);
        const char *c = strstr(line, "currency='"), *r = strstr(line, "rate='");
        if (c && r) { Rate x{}; memcpy(x.code, c + 10, 3); x.r = atof(r + 6); if (x.r > 0) g_rates.push_back(x); }
    }
    fclose(f);
}
void fetch_rates() {
    time_t now = time(nullptr);
    if (g_fetching || now - g_last_fetch < 600) return;
    g_last_fetch = now;
    std::string p = rates_path();
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    const char *argv[] = {"sh", "-c",
        "curl -fsS --max-time 10 -o \"$1.part\" https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml 2>/dev/null && mv \"$1.part\" \"$1\"",
        "sh", p.c_str(), nullptr};
    pid_t pid;
    int rc = posix_spawnp(&pid, "sh", &fa, nullptr, const_cast<char **>(argv), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (rc != 0) { close(fds[0]); return; }
    g_fetching = true;
    int rfd = fds[0];
    auto *id = new int(-1);
    // the pipe closes when the shell exits: no timer, no polling
    *id = Loop::get().watch(rfd, EPOLLIN, [rfd, id](uint32_t) {
        char b[64];
        if (read(rfd, b, sizeof b) > 0) return;
        Loop::get().unwatch(*id);
        delete id;
        close(rfd);
        g_fetching = false;
        load_rates();
        if (!g_rates.empty()) rates_changed.emit();
    });
}
double eur_rate(const char *code) {
    if (!strcmp(code, "EUR")) return 1;
    for (auto &r : g_rates) if (!strcmp(r.code, code)) return r.r;
    return 0;
}

bool ieq(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) if (tolower(uint8_t(a[i])) != tolower(uint8_t(b[i]))) return false;
    return true;
}
bool in_names(const char *names, std::string_view w, bool exact_case) {
    for (const char *a = names; *a;) {
        const char *b = strchr(a, '|');
        size_t n = b ? size_t(b - a) : strlen(a);
        std::string_view nm(a, n);
        if (exact_case ? nm == w : ieq(nm, w)) return true;
        a += n + (b ? 1 : 0);
        if (!b) break;
    }
    return false;
}
// unit lookup: exact case first (B vs b, MB), then case-insensitive
const U *find_unit(std::string_view w) {
    for (auto &u : kUnits) if (in_names(u.names, w, true)) return &u;
    for (auto &u : kUnits) if (in_names(u.names, w, false)) return &u;
    return nullptr;
}
const char *find_cur(std::string_view w) {
    for (auto &c : kCur) if (ieq(c.code, w) || in_names(c.names, w, false)) return c.code;
    return nullptr;
}

double to_base(const U &u, double v) {
    if (u.cat != Temp) return v * u.f;
    if (u.f == 0) return v;                       // °C base
    if (u.f == 1) return (v - 32) * 5.0 / 9.0;
    return v - 273.15;
}
double from_base(const U &u, double v) {
    if (u.cat != Temp) return v / u.f;
    if (u.f == 0) return v;
    if (u.f == 1) return v * 9.0 / 5.0 + 32;
    return v + 273.15;
}

std::string trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return std::string(s);
}
} // namespace

void convert(std::string_view q0, std::vector<Answer> &out, size_t max) {
    std::string q = trim(q0);
    if (q.empty() || q.size() > 80) return;
    // number
    size_t i = 0;
    bool neg = false;
    if (q[i] == '-') { neg = true; i++; }
    size_t ns = i;
    while (i < q.size() && (isdigit(uint8_t(q[i])) || q[i] == '.' || q[i] == ',')) i++;
    if (i == ns) {
        // "$40", "€ 12"
        for (const char *sym : {"$", "€", "£", "¥", "₩"}) {
            size_t n = strlen(sym);
            if (q.compare(0, n, sym) == 0) { std::string rest = trim(q.substr(n)); size_t k = 0;
                while (k < rest.size() && (isdigit(uint8_t(rest[k])) || rest[k] == '.' || rest[k] == ',')) k++;
                if (k == 0) return;
                q = rest.substr(0, k) + " " + std::string(sym) + rest.substr(k);
                return convert(q, out, max); }
        }
        return;
    }
    std::string num;
    for (size_t k = ns; k < i; k++) if (q[k] != ',') num += q[k];
    double v = atof(num.c_str());
    if (neg) v = -v;
    std::string rest = trim(std::string_view(q).substr(i));
    if (rest.empty()) return;
    // split "<unit> <sep> <unit>"
    std::string from = rest, to;
    static const char *seps[] = {" in ", " to ", " as ", " into ", " -> ", "->", " = ", " > ", "에서 ", " → "};
    for (const char *s : seps) {
        size_t p = rest.find(s);
        if (p != std::string::npos) { from = trim(rest.substr(0, p)); to = trim(rest.substr(p + strlen(s))); break; }
    }
    // Korean: "5피트는 몇 cm", "100달러 원" are not tried; "5 ft cm" (two words) is
    if (to.empty()) {
        size_t sp = rest.rfind(' ');
        if (sp != std::string::npos) {
            std::string a = trim(rest.substr(0, sp)), b = trim(rest.substr(sp + 1));
            if ((find_unit(a) && find_unit(b)) || (find_cur(a) && find_cur(b))) { from = a; to = b; }
        }
    }
    std::string left = trim(q0);
    size_t cut = std::string::npos;
    for (const char *s : seps) { size_t p = left.find(s); if (p != std::string::npos && p < cut) cut = p; }
    if (cut != std::string::npos) left = trim(left.substr(0, cut));

    if (const char *fc = find_cur(from)) {
        const char *tc = to.empty() ? nullptr : find_cur(to);
        if (!to.empty() && !tc) return;
        load_rates();
        struct stat st;
        bool stale = g_rates.empty() || (stat(rates_path().c_str(), &st) == 0 && time(nullptr) - st.st_mtime > 86400);
        if (stale) fetch_rates();
        if (g_rates.empty()) return;
        double rf = eur_rate(fc);
        if (rf <= 0) return;
        std::vector<const char *> targets;
        if (tc) targets.push_back(tc);
        else for (const char *d : {"KRW", "USD", "EUR", "JPY"}) if (strcmp(d, fc)) targets.push_back(d);
        for (const char *t : targets) {
            if (out.size() >= max) break;
            double rt = eur_rate(t);
            if (rt <= 0) continue;
            double r = v / rf * rt;
            out.push_back({true, fmt(std::round(r * 100) / 100) + " " + t, left, g_rate_date});
        }
        return;
    }
    const U *fu = find_unit(from);
    if (!fu) return;
    std::vector<const U *> targets;
    if (!to.empty()) {
        const U *tu = find_unit(to);
        if (!tu || tu->cat != fu->cat || tu == fu) return;
        targets.push_back(tu);
    } else {
        // no target: a few common units of the same kind (like KRunner's unit converter)
        static const char *defaults[][4] = {{"m", "cm", "km", "ft"}, {"kg", "g", "lb", "oz"}, {"m²", "평", "ft²", "ha"},
                                            {"l", "ml", "gal", "cup"}, {"km/h", "m/s", "mph", "kn"}, {"s", "min", "h", "d"},
                                            {"MB", "GB", "MiB", "GiB"}, {"°C", "°F", "K", nullptr}};
        for (const char *sym : defaults[fu->cat]) {
            if (!sym) break;
            for (auto &u : kUnits) if (!strcmp(u.sym, sym) && &u != fu) targets.push_back(&u);
        }
        // single-letter units alone ("5 m", "3 s") are too common words: answer only with a target
        if (strlen(fu->sym) == 1 && fu->cat != Temp) return;
    }
    double base = to_base(*fu, v);
    for (const U *t : targets) {
        if (out.size() >= max) break;
        out.push_back({true, fmt(from_base(*t, base)) + " " + t->sym, left, ""});
    }
}
} // namespace ds::calc
