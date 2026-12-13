// 하는 일: 계산기의 계산 부분이에요 (화면 없음). 숫자 표시, 우선순위 계산, 프로그래머 정수 계산, 단위 변환,
//          날짜 계산이 들어 있어요. 파이썬/QML 판의 engine.js 와 main.py(prog*) 를 그대로 옮겼어요.
// 부르는 곳: calc/main.cpp, tests/calc-engine-test.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace calc {

// ---------- numbers (engine.js fmt / group, JS Number formatting) ----------
// A value of the standard/scientific engine: a number, or the "cannot divide by zero" text (E.DIV0), which
// is carried through the rest of an expression like the JS string was.
struct Val {
    double v = 0;
    bool div0 = false;
    Val() = default;
    Val(double d) : v(d) {}
    static Val d0() { Val r; r.div0 = true; return r; }
    bool finite() const;                     // JS isFinite(): false for DIV0, NaN, ±Infinity
};
std::string js_str(double x);                // Number.prototype.toString()
std::string js_exp(double x, int digits);    // toExponential(digits); digits < 0 = toExponential()
std::string group(std::string s);            // "1234567.5" -> "1,234,567.5"
std::string fmt(const Val &x);               // E.fmt
double parse_float(const std::string &s);    // parseFloat(s) || 0 (no grouping commas expected)

// ---------- precedence evaluation (scientific) ----------
struct Tok {
    enum Kind { Num, Op, Open, Close } kind = Num;
    Val n;
    std::string op;                          // "+", "−", "×", "÷", "mod", "^", "yroot", "log_y"
    static Tok num(Val v) { Tok t; t.n = v; return t; }
    static Tok oper(std::string o) { Tok t; t.kind = Op; t.op = std::move(o); return t; }
    static Tok open() { Tok t; t.kind = Open; return t; }
    static Tok close() { Tok t; t.kind = Close; return t; }
};
Val apply(const std::string &op, const Val &a, const Val &b);
Val evaluate(const std::vector<Tok> &tokens);
double factorial(double n);

// ---------- programmer mode (main.py prog*) ----------
// tokens: decimal strings, operators ("+", "−", "×", "÷", "%", "&", "|", "^x", "nand", "nor", "<<", ">>",
// "rol", "ror"), "(" and ")". Returns a decimal string, "E:div0" or "E:undef".
std::string prog_eval(const std::vector<std::string> &tokens, int bits);
struct ProgViews { std::string hex, dec_grouped, oct, bin, dec; };
ProgViews prog_format(const std::string &dec, int bits);
std::string prog_parse(const std::string &text, int base, int bits);   // "0" when it cannot be read
std::string prog_not(const std::string &dec, int bits);
std::string prog_neg(const std::string &dec, int bits);
bool prog_fits_dec(const std::string &text, int bits);                  // DEC entry still fits the word size

// ---------- unit converters ----------
struct Unit { const char *name; double factor; char temp; };   // temp: 'C' 'F' 'K' for temperature, else 0
struct Category { const char *name; std::vector<Unit> units; const char *labels; const char *glyph; };
const std::vector<Category> &categories();
int category_index(const std::string &name);   // -1 = none
std::string cat_name(const std::string &name);  // shown (translated) name
std::vector<std::string> unit_names(int cat);   // shown names
double convert(int cat, double v, int from, int to);

// ---------- dates ----------
struct Date { int y = 1970, m = 0, d = 1; };   // m: 0..11 like JS
Date make_date(int y, int m, int d);           // new Date(y, m, d): month and day overflow roll over
Date today();
int64_t days_from_civil(int y, int m, int d);  // m 0..11
int weekday(const Date &a);                    // 0 = Sunday
int days_between(const Date &a, const Date &b);
bool before(const Date &a, const Date &b);
std::string one(long n, std::string s);        // "1 days" -> "1 day"
std::string arg(std::string s, long n);        // the lowest %N -> n
std::string diff_text(Date a, Date b);
std::string date_text(const Date &d);
std::string long_date_text(const Date &d);

}  // namespace calc
