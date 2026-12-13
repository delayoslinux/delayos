// 하는 일: 계산기의 계산 부분이에요 (engine.h 설명 참고). 숫자를 보여 주는 모양은 자바스크립트와 똑같이 만들어요.
// 부르는 곳: calc/main.cpp, tests/calc-engine-test.cpp.
#include "engine.h"
#include "../common/syskit.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace calc {

using i128 = __int128;
using u128 = unsigned __int128;

// ============================================================ numbers
bool Val::finite() const { return !div0 && std::isfinite(v); }

namespace {
// shortest round-trip digits of |x| (x finite, != 0) and the JS exponent n: |x| = 0.d1d2…dk × 10^n
void shortest(double x, std::string &digits, int &n) {
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof buf, std::fabs(x), std::chars_format::scientific);
    std::string s(buf, r.ptr);
    size_t e = s.find('e');
    std::string mant = s.substr(0, e);
    int ex = std::atoi(s.c_str() + e + 1);
    digits.clear();
    for (char c : mant) if (c != '.') digits += c;
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    n = ex + 1;
}
std::string exp_suffix(int e) { return std::string("e") + (e < 0 ? "-" : "+") + std::to_string(std::abs(e)); }
// |x| (finite, != 0) rounded to n significant digits as JS toPrecision / toExponential do: from the exact value,
// and a tie goes to the larger number (printf would round it to even). |x| ≈ d[0].d[1..] × 10^e
void round_sig(double x, int n, std::string &d, int &e) {
    static char buf[1200];
    std::snprintf(buf, sizeof buf, "%.800e", std::fabs(x));   // glibc prints the exact expansion
    std::string s(buf);
    size_t ep = s.find('e');
    e = std::atoi(s.c_str() + ep + 1);
    std::string dig;
    for (size_t i = 0; i < ep; i++) if (s[i] != '.') dig += s[i];
    d = dig.substr(0, size_t(n));
    if (dig.size() > size_t(n) && dig[size_t(n)] >= '5') {
        int i = n - 1;
        while (i >= 0 && d[size_t(i)] == '9') d[size_t(i--)] = '0';
        if (i >= 0) d[size_t(i)]++;
        else { d = "1" + std::string(size_t(n - 1), '0'); e++; }
    }
}
}  // namespace

std::string js_str(double x) {
    if (std::isnan(x)) return "NaN";
    if (std::isinf(x)) return x < 0 ? "-Infinity" : "Infinity";
    if (x == 0) return "0";
    std::string sign = x < 0 ? "-" : "";
    std::string d;
    int n;
    shortest(x, d, n);
    int k = int(d.size());
    if (k <= n && n <= 21) return sign + d + std::string(size_t(n - k), '0');
    if (0 < n && n <= 21) return sign + d.substr(0, size_t(n)) + "." + d.substr(size_t(n));
    if (-6 < n && n <= 0) return sign + "0." + std::string(size_t(-n), '0') + d;
    std::string m = k == 1 ? d : d.substr(0, 1) + "." + d.substr(1);
    return sign + m + exp_suffix(n - 1);
}

std::string js_exp(double x, int digits) {
    if (!std::isfinite(x)) return js_str(x);
    if (digits < 0) {
        if (x == 0) return "0e+0";
        std::string d;
        int n;
        shortest(x, d, n);
        std::string m = d.size() == 1 ? d : d.substr(0, 1) + "." + d.substr(1);
        return (x < 0 ? "-" : "") + m + exp_suffix(n - 1);
    }
    if (x == 0) return "0" + (digits ? "." + std::string(size_t(digits), '0') : std::string()) + "e+0";
    std::string d;
    int e;
    round_sig(x, digits + 1, d, e);
    return (x < 0 ? "-" : "") + d.substr(0, 1) + (digits ? "." + d.substr(1) : std::string()) + exp_suffix(e);
}

std::string group(std::string s) {
    bool neg = !s.empty() && s[0] == '-';
    if (neg) s = s.substr(1);
    size_t dot = s.find('.');
    std::string ip = dot == std::string::npos ? s : s.substr(0, dot);
    std::string fp = dot == std::string::npos ? "" : s.substr(dot);
    std::string out;
    // \B(?=(\d{3})+(?!\d)): a comma before every group of three digits that ends the integer part
    size_t digits = 0;
    while (digits < ip.size() && ip[digits] >= '0' && ip[digits] <= '9') digits++;
    for (size_t i = 0; i < ip.size(); i++) {
        if (i > 0 && i < digits && (digits - i) % 3 == 0) out += ',';
        out += ip[i];
    }
    return (neg ? "-" : "") + out + fp;
}

std::string fmt(const Val &x) {
    if (x.div0) return sk::tr("0으로 나눌 수 없음");
    if (!std::isfinite(x.v)) return std::isnan(x.v) ? sk::tr("결과가 정의되지 않음") : sk::tr("오버플로");
    if (x.v == 0) return "0";
    double ax = std::fabs(x.v);
    if (ax >= 1e16 || ax < 1e-15) {
        std::string s = js_exp(x.v, 15);
        size_t e = s.find('e');
        size_t z = e;
        while (z > 0 && s[z - 1] == '0') z--;
        if (z < e) {                                // /\.?0+e/ -> "e"
            if (z > 0 && s[z - 1] == '.') z--;
            s = s.substr(0, z) + s.substr(e);
        }
        return s;
    }
    std::string s = js_str(std::strtod(js_exp(x.v, 15).c_str(), nullptr));   // parseFloat(x.toPrecision(16))
    if (s.find('e') != std::string::npos) return s;
    return group(s);
}

double parse_float(const std::string &s) {
    const char *p = s.c_str();
    while (*p == ' ' || *p == '\t' || *p == '\n') p++;
    if (!((*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '+')) return 0;
    char *end = nullptr;
    double v = std::strtod(p, &end);
    if (end == p || std::isnan(v)) return 0;
    return v;
}

// ============================================================ precedence evaluation
namespace {
int prec(const std::string &o) {
    if (o == "+" || o == "−") return 1;
    if (o == "×" || o == "÷" || o == "mod") return 2;
    if (o == "^" || o == "yroot" || o == "log_y") return 3;
    return 0;
}
}  // namespace

Val apply(const std::string &op, const Val &a, const Val &b) {
    if (a.div0) return a;
    if (b.div0) return b;
    double x = a.v, y = b.v;
    if (op == "+") return x + y;
    if (op == "−") return x - y;
    if (op == "×") return x * y;
    if (op == "÷") return y == 0 ? (x == 0 ? Val(NAN) : Val::d0()) : Val(x / y);
    if (op == "mod") return x - y * std::floor(x / y);
    if (op == "^") return std::pow(x, y);
    if (op == "yroot") return std::pow(x, 1 / y);
    if (op == "log_y") return std::log(x) / std::log(y);
    return NAN;
}

Val evaluate(const std::vector<Tok> &tokens) {
    std::vector<Val> out;
    std::vector<std::string> ops;   // "(" or an operator
    auto reduce = [&] {
        std::string op = ops.back();
        ops.pop_back();
        Val b = NAN, a = NAN;       // a missing operand is undefined in JS: NaN
        if (!out.empty()) { b = out.back(); out.pop_back(); }
        if (!out.empty()) { a = out.back(); out.pop_back(); }
        out.push_back(apply(op, a, b));
    };
    for (const Tok &t : tokens) {
        if (t.kind == Tok::Num) out.push_back(t.n);
        else if (t.kind == Tok::Open) ops.push_back("(");
        else if (t.kind == Tok::Close) {
            while (!ops.empty() && ops.back() != "(") reduce();
            if (!ops.empty()) ops.pop_back();
        } else {
            while (!ops.empty() && ops.back() != "(" &&
                   (prec(ops.back()) > prec(t.op) || (prec(ops.back()) == prec(t.op) && t.op != "^"))) reduce();
            ops.push_back(t.op);
        }
    }
    while (!ops.empty()) { if (ops.back() == "(") ops.pop_back(); else reduce(); }
    return out.empty() ? Val(0) : out.back();
}

namespace {
double gamma_fn(double z) {      // Lanczos approximation
    if (z < 0.5) return M_PI / (std::sin(M_PI * z) * gamma_fn(1 - z));
    z -= 1;
    static const double c[] = {0.99999999999980993, 676.5203681218851, -1259.1392167224028, 771.32342877765313,
                               -176.61502916214059, 12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6,
                               1.5056327351493116e-7};
    double x = c[0];
    for (int i = 1; i < 7 + 2; i++) x += c[i] / (z + i);
    double t = z + 7 + 0.5;
    return std::sqrt(2 * M_PI) * std::pow(t, z + 0.5) * std::exp(-t) * x;
}
}  // namespace

double factorial(double n) {
    if (n < 0 || n != std::floor(n)) return gamma_fn(n + 1);
    if (n > 170) return INFINITY;
    double r = 1;
    for (int i = 2; i <= n; ++i) r *= i;
    return r;
}

// ============================================================ programmer mode
namespace {
i128 wrap(i128 v, int bits) {
    u128 m = u128(1) << bits;
    u128 u = u128(v) & (m - 1);
    return u >= (m >> 1) ? i128(u) - i128(m) : i128(u);
}
u128 uns(i128 v, int bits) { return u128(v) & ((u128(1) << bits) - 1); }

std::string to_dec(i128 v) {
    if (v == 0) return "0";
    bool neg = v < 0;
    u128 u = neg ? u128(0) - u128(v) : u128(v);
    std::string s;
    while (u) { s += char('0' + int(u % 10)); u /= 10; }
    if (neg) s += '-';
    return {s.rbegin(), s.rend()};
}
std::string to_base(u128 u, int base) {
    if (u == 0) return "0";
    std::string s;
    while (u) { s += "0123456789ABCDEF"[int(u % unsigned(base))]; u /= unsigned(base); }
    return {s.rbegin(), s.rend()};
}
// Python int(s, base) for our own text: optional sign, digits of the base; the value modulo 2^128 (only its low
// bits matter after wrap). false when it cannot be read.
bool parse_int(const std::string &s, int base, i128 &out, bool *overflow = nullptr) {
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; i++; }
    if (i >= s.size()) return false;
    u128 u = 0;
    bool of = false;
    for (; i < s.size(); i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
        if (d >= base) return false;
        if (u > (~u128(0) - unsigned(d)) / unsigned(base)) of = true;   // past 2^128: keeps the low bits
        u = u * unsigned(base) + unsigned(d);
    }
    if (overflow) *overflow = of || u > (u128(1) << 127);
    out = neg ? i128(u128(0) - u) : i128(u);
    return true;
}
std::string grp(const std::string &s, size_t n) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (i > 0 && (s.size() - i) % n == 0) out += ' ';
        out += s[i];
    }
    return out;
}
int pprec(const std::string &o) {
    if (o == "|" || o == "nor") return 1;
    if (o == "^x") return 2;
    if (o == "&" || o == "nand") return 3;
    if (o == "<<" || o == ">>" || o == "rol" || o == "ror") return 4;
    if (o == "+" || o == "−") return 5;
    if (o == "×" || o == "÷" || o == "%") return 6;
    return 0;
}
// err: 1 = division by zero ("E:div0"), 2 = undefined ("E:undef"); the app is built without exceptions
i128 papply(const std::string &op, i128 a, i128 b, int bits, int &err) {
    if (op == "+") return i128(u128(a) + u128(b));
    if (op == "−") return i128(u128(a) - u128(b));
    if (op == "×") return i128(u128(a) * u128(b));
    if (op == "÷" || op == "%") {
        if (b == 0) { err = 1; return 0; }
        u128 ua = a < 0 ? u128(0) - u128(a) : u128(a), ub = b < 0 ? u128(0) - u128(b) : u128(b);
        i128 q = i128(ua / ub);
        if ((a >= 0) != (b >= 0)) q = -q;     // truncate like C
        return op == "÷" ? q : i128(u128(a) - u128(q) * u128(b));
    }
    if (op == "&") return a & b;
    if (op == "|") return a | b;
    if (op == "^x") return a ^ b;
    if (op == "nand") return ~(a & b);
    if (op == "nor") return ~(a | b);
    if ((op == "<<" || op == ">>") && b < 0) { err = 2; return 0; }   // undefined, as in C
    if (op == "<<") return i128(u128(a) << int(std::min<i128>(b, bits)));
    if (op == ">>") return a >> int(std::min<i128>(b, bits));
    if (op == "rol" || op == "ror") {
        u128 u = uns(a, bits);
        int n = int(((b % bits) + bits) % bits);
        if (op == "ror") n = (bits - n) % bits;
        u128 mask = (u128(1) << bits) - 1;
        return i128(((u << n) | (n ? u >> (bits - n) : 0)) & mask);
    }
    return 0;
}
}  // namespace

std::string prog_eval(const std::vector<std::string> &tokens, int bits) {
    std::vector<i128> out;
    std::vector<std::string> ops;
    int err = 0;
    auto reduce = [&] {
        std::string op = ops.back();
        ops.pop_back();
        i128 b = 0, a = 0;
        if (!out.empty()) { b = out.back(); out.pop_back(); }
        if (!out.empty()) { a = out.back(); out.pop_back(); }
        out.push_back(wrap(papply(op, a, b, bits, err), bits));
    };
    for (const auto &t : tokens) {
        if (t == "(") ops.push_back(t);
        else if (t == ")") {
            while (!err && !ops.empty() && ops.back() != "(") reduce();
            if (!ops.empty()) ops.pop_back();
        } else if (pprec(t)) {
            while (!err && !ops.empty() && ops.back() != "(" && pprec(ops.back()) >= pprec(t)) reduce();
            ops.push_back(t);
        } else {
            i128 v;
            if (!parse_int(t, 10, v)) err = 2;
            else out.push_back(wrap(v, bits));
        }
        if (err) break;
    }
    while (!err && !ops.empty()) { if (ops.back() == "(") ops.pop_back(); else reduce(); }
    if (err) return err == 1 ? "E:div0" : "E:undef";
    return to_dec(out.empty() ? 0 : out.back());
}

ProgViews prog_format(const std::string &dec, int bits) {
    i128 v = 0;
    if (!parse_int(dec.empty() ? "0" : dec, 10, v)) v = 0;
    v = wrap(v, bits);
    u128 u = uns(v, bits);
    ProgViews r;
    r.hex = grp(to_base(u, 16), 4);
    std::string d = to_dec(v);
    r.dec_grouped = group(d);
    r.oct = grp(to_base(u, 8), 3);
    r.bin = grp(to_base(u, 2), 4);
    r.dec = d;
    return r;
}

std::string prog_parse(const std::string &text, int base, int bits) {
    std::string s;
    for (char c : text) if (c != ' ' && c != ',') s += c;
    if (s.empty() || s == "-") return "0";
    i128 v;
    if (!parse_int(s, base, v)) return "0";
    return to_dec(wrap(v, bits));
}

std::string prog_not(const std::string &dec, int bits) {
    i128 v = 0;
    parse_int(dec.empty() ? "0" : dec, 10, v);
    return to_dec(wrap(~v, bits));
}
std::string prog_neg(const std::string &dec, int bits) {
    i128 v = 0;
    parse_int(dec.empty() ? "0" : dec, 10, v);
    return to_dec(wrap(i128(u128(0) - u128(v)), bits));
}

bool prog_fits_dec(const std::string &text, int bits) {
    // Python: progParse(test, 10, bits) == progParse(test, 10, 128)
    std::string s;
    for (char c : text) if (c != ' ' && c != ',') s += c;
    if (s.empty() || s == "-") return true;
    i128 v;
    bool of = false;
    if (!parse_int(s, 10, v, &of)) return true;   // both "0"
    if (of) return false;
    return wrap(v, bits) == v;
}

// ============================================================ unit converters
const std::vector<Category> &categories() {
    static const std::vector<Category> C = {
        {"부피", {{"밀리리터", 1e-3, 0}, {"세제곱센티미터", 1e-3, 0}, {"리터", 1, 0}, {"세제곱미터", 1000, 0}, {"티스푼(미국)", 0.00492892, 0},
                  {"테이블스푼(미국)", 0.0147868, 0}, {"액량 온스(미국)", 0.0295735, 0}, {"컵(미국)", 0.24, 0}, {"파인트(미국)", 0.473176, 0},
                  {"쿼트(미국)", 0.946353, 0}, {"갤런(미국)", 3.78541, 0}, {"갤런(영국)", 4.54609, 0}},
         "밀리리터|세제곱센티미터|리터|세제곱미터|티스푼(미국)|테이블스푼(미국)|액량 온스(미국)|컵(미국)|파인트(미국)|쿼트(미국)|갤런(미국)|갤런(영국)", "beaker"},
        {"길이", {{"나노미터", 1e-9, 0}, {"마이크로미터", 1e-6, 0}, {"밀리미터", 1e-3, 0}, {"센티미터", 1e-2, 0}, {"미터", 1, 0}, {"킬로미터", 1000, 0},
                  {"인치", 0.0254, 0}, {"피트", 0.3048, 0}, {"야드", 0.9144, 0}, {"마일", 1609.344, 0}, {"해리", 1852, 0}},
         "나노미터|마이크로미터|밀리미터|센티미터|미터|킬로미터|인치|피트|야드|마일|해리", "ruler"},
        {"무게 및 질량", {{"밀리그램", 1e-6, 0}, {"그램", 1e-3, 0}, {"킬로그램", 1, 0}, {"톤(미터법)", 1000, 0}, {"온스", 0.028349523125, 0},
                         {"파운드", 0.45359237, 0}, {"스톤", 6.35029318, 0}, {"근", 0.6, 0}, {"돈", 0.00375, 0}},
         "밀리그램|그램|킬로그램|톤(미터법)|온스|파운드|스톤|근|돈", "scale"},
        {"온도", {{"섭씨", 0, 'C'}, {"화씨", 0, 'F'}, {"켈빈", 0, 'K'}}, "섭씨|화씨|켈빈", "thermometer"},
        {"에너지", {{"줄", 1, 0}, {"킬로줄", 1000, 0}, {"칼로리", 4.184, 0}, {"킬로칼로리", 4184, 0}, {"와트시", 3600, 0}, {"킬로와트시", 3.6e6, 0},
                    {"전자볼트", 1.602176634e-19, 0}, {"BTU", 1055.06, 0}},
         "줄|킬로줄|칼로리|킬로칼로리|와트시|킬로와트시|전자볼트|BTU", "zap"},
        {"면적", {{"제곱밀리미터", 1e-6, 0}, {"제곱센티미터", 1e-4, 0}, {"제곱미터", 1, 0}, {"헥타르", 1e4, 0}, {"제곱킬로미터", 1e6, 0},
                  {"제곱인치", 0.00064516, 0}, {"제곱피트", 0.09290304, 0}, {"에이커", 4046.8564224, 0}, {"평", 3.305785, 0}},
         "제곱밀리미터|제곱센티미터|제곱미터|헥타르|제곱킬로미터|제곱인치|제곱피트|에이커|평", "shapes"},
        {"속도", {{"미터/초", 1, 0}, {"킬로미터/시", 1 / 3.6, 0}, {"마일/시", 0.44704, 0}, {"노트", 0.514444, 0}, {"마하", 340.3, 0}},
         "미터/초|킬로미터/시|마일/시|노트|마하", "gauge"},
        {"시간", {{"밀리초", 1e-3, 0}, {"초", 1, 0}, {"분", 60, 0}, {"시간", 3600, 0}, {"일", 86400, 0}, {"주", 604800, 0}, {"년", 31557600, 0}},
         "밀리초|초|분|시간|일|주|년", "clock"},
        {"전력", {{"와트", 1, 0}, {"킬로와트", 1000, 0}, {"마력", 745.7, 0}, {"BTU/분", 17.584, 0}}, "와트|킬로와트|마력|BTU/분", "power"},
        {"데이터", {{"비트", 1.0 / 8, 0}, {"바이트", 1, 0}, {"킬로바이트", 1e3, 0}, {"메가바이트", 1e6, 0}, {"기가바이트", 1e9, 0},
                    {"테라바이트", 1e12, 0}, {"키비바이트", 1024, 0}, {"메비바이트", 1048576, 0}, {"기비바이트", 1073741824, 0}},
         "비트|바이트|킬로바이트|메가바이트|기가바이트|테라바이트|키비바이트|메비바이트|기비바이트", "drive"},
        {"압력", {{"파스칼", 1, 0}, {"킬로파스칼", 1000, 0}, {"바", 1e5, 0}, {"기압", 101325, 0}, {"mmHg", 133.322, 0}, {"PSI", 6894.757, 0}},
         "파스칼|킬로파스칼|바|기압|mmHg|PSI", "gauge-speed"},
        {"각도", {{"도", M_PI / 180, 0}, {"라디안", 1, 0}, {"그레이드", M_PI / 200, 0}}, "도|라디안|그레이드", "rotate-ccw"},
    };
    return C;
}

namespace {
std::vector<std::string> split(const std::string &s, char sep) {
    std::vector<std::string> r;
    size_t a = 0;
    for (size_t i = 0; i <= s.size(); i++)
        if (i == s.size() || s[i] == sep) { r.push_back(s.substr(a, i - a)); a = i + 1; }
    return r;
}
}  // namespace

int category_index(const std::string &name) {
    const auto &C = categories();
    for (size_t i = 0; i < C.size(); i++) if (name == C[i].name) return int(i);
    return -1;
}
std::string cat_name(const std::string &name) {
    static const auto labels = split(sk::tr("부피|길이|무게 및 질량|온도|에너지|면적|속도|시간|전력|데이터|압력|각도"), '|');
    int i = category_index(name);
    return i >= 0 && size_t(i) < labels.size() && !labels[size_t(i)].empty() ? labels[size_t(i)] : name;
}
std::vector<std::string> unit_names(int cat) {
    const auto &c = categories()[size_t(cat)];
    auto l = split(sk::tr(c.labels), '|');
    std::vector<std::string> r;
    for (size_t i = 0; i < c.units.size(); i++) r.push_back(l.size() == c.units.size() ? l[i] : c.units[i].name);
    return r;
}
double convert(int cat, double v, int from, int to) {
    const auto &u = categories()[size_t(cat)].units;
    const Unit &f = u[size_t(from)], &t = u[size_t(to)];
    if (f.temp) {
        double c = f.temp == 'C' ? v : f.temp == 'F' ? (v - 32) * 5 / 9 : v - 273.15;
        return t.temp == 'C' ? c : t.temp == 'F' ? c * 9 / 5 + 32 : c + 273.15;
    }
    return v * f.factor / t.factor;
}

// ============================================================ dates
int64_t days_from_civil(int y, int m, int d) {   // Howard Hinnant's algorithm; m 0..11
    int64_t yy = y - (m < 2);
    int mm = m + 1;
    int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
    int64_t yoe = yy - era * 400;
    int64_t doy = (153 * (mm + (mm > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
namespace {
Date civil_from_days(int64_t z) {
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int d = int(doy - (153 * mp + 2) / 5 + 1);
    int m = int(mp < 10 ? mp + 3 : mp - 9);
    return {int(y + (m <= 2)), m - 1, d};
}
}  // namespace

Date make_date(int y, int m, int d) {
    int fy = y + (m >= 0 ? m / 12 : -((11 - m) / 12));
    int fm = ((m % 12) + 12) % 12;
    return civil_from_days(days_from_civil(fy, fm, 1) + d - 1);
}
Date today() {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    return {lt.tm_year + 1900, lt.tm_mon, lt.tm_mday};
}
int weekday(const Date &a) {
    int64_t z = days_from_civil(a.y, a.m, a.d);
    return int(((z + 4) % 7 + 7) % 7);
}
int days_between(const Date &a, const Date &b) {
    return int(days_from_civil(b.y, b.m, b.d) - days_from_civil(a.y, a.m, a.d));
}
bool before(const Date &a, const Date &b) { return days_between(a, b) > 0; }

std::string one(long n, std::string s) {
    if (std::labs(n) == 1 && !s.empty() && s.back() == 's') s.pop_back();
    return s;
}
std::string arg(std::string s, long n) {
    int lo = 10;
    for (size_t i = 0; i + 1 < s.size(); i++)
        if (s[i] == '%' && s[i + 1] >= '1' && s[i + 1] <= '9') lo = std::min(lo, s[i + 1] - '0');
    if (lo == 10) return s;
    std::string key = "%" + std::to_string(lo), v = std::to_string(n), out;
    for (size_t i = 0; i < s.size();) {
        if (s.compare(i, 2, key) == 0) { out += v; i += 2; } else out += s[i++];
    }
    return out;
}

std::string diff_text(Date a, Date b) {
    if (before(b, a)) std::swap(a, b);
    int total = days_between(a, b);
    if (total == 0) return sk::tr("같은 날짜");
    // whole months from a (a day that does not exist in a month, e.g. Jan 31 + 1 month, counts as its last day)
    auto plus = [&](int n) {
        Date f = make_date(a.y, a.m + n, 1);
        int last = make_date(f.y, f.m + 1, 0).d;
        return Date{f.y, f.m, std::min(a.d, last)};
    };
    int tm = (b.y - a.y) * 12 + b.m - a.m;
    while (tm > 0 && before(b, plus(tm))) tm--;
    int y = tm / 12, m = tm % 12;
    int d = days_between(plus(tm), b);
    int w = d / 7;
    d %= 7;
    std::vector<std::string> parts;
    if (y) parts.push_back(one(y, arg(sk::tr("%1년"), y)));
    if (m) parts.push_back(one(m, arg(sk::tr("%1개월"), m)));
    if (w) parts.push_back(one(w, arg(sk::tr("%1주"), w)));
    if (d) parts.push_back(one(d, arg(sk::tr("%1일"), d)));
    std::string r;
    for (size_t i = 0; i < parts.size(); i++) r += (i ? ", " : "") + parts[i];
    return r;
}
std::string date_text(const Date &d) {
    return arg(arg(arg(sk::tr("%1년 %2월 %3일"), d.y), d.m + 1), d.d);
}
std::string long_date_text(const Date &d) {
    static const auto wd = split(sk::tr("일요일,월요일,화요일,수요일,목요일,금요일,토요일"), ',');
    int i = weekday(d);
    return date_text(d) + " " + (size_t(i) < wd.size() ? wd[size_t(i)] : "");
}

}  // namespace calc
