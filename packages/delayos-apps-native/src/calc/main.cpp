// 하는 일: 계산기 (delay-calc) 의 C++ 판이에요. 표준·공학용·프로그래머·날짜 계산·단위 변환 화면과 기록 패널,
//          왼쪽 메뉴를 그려요. 계산은 engine.cpp 가 해요. 파이썬/QML 판(apps/calc)과 모양·동작이 같아요.
// 부르는 곳: /usr/bin/delay-calc 가 /usr/lib/delayos/delay-calc-native 를 실행해요 (DELAY_APPS_PY=1 이면 파이썬 판).
// Checklist: notes/apps-cpp-S2-calc.md (CAL-*).
#include "engine.h"
#include "../common/syskit.h"
#include "core/loop.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
using calc::Val;
using calc::Tok;
using TT = ds::theme::T;

namespace {

constexpr int BTN_LEFT = 0x110;
const TT &th() { return theme::get(); }

// ============================================================ small drawing helpers
struct Line {
    TextLayout l;
    const TextLayout &get(const std::string &s, float size, Weight w, float sc, float maxw = 0) {
        if (!l.same(s, size, w, sc, maxw)) l.set(s, size, w, sc, maxw);
        return l;
    }
};
// draw t with its middle at cy; x = left edge
void draw_mid(Canvas &c, const TextLayout &t, float x, float cy, Color col) {
    c.text(t, x, std::round(cy - t.height() / 2 + t.ascent()), col);
}
// code points of s (UTF-8)
std::vector<std::string> cps(const std::string &s) {
    std::vector<std::string> r;
    for (size_t i = 0; i < s.size();) {
        size_t n = 1;
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (ch >= 0xF0) n = 4; else if (ch >= 0xE0) n = 3; else if (ch >= 0xC0) n = 2;
        r.push_back(s.substr(i, n));
        i += n;
    }
    return r;
}
// a line that shrinks to fit (QML fontSizeMode HorizontalFit) and, when even min_size is too wide, is cut at
// the start with "…" (Text.ElideLeft) or at the end
struct FitLine {
    Line ln;
    void draw(Canvas &c, const std::string &s, Rect r, float size, float min_size, Weight w, Color col,
              bool right, bool elide_left = false) {
        float sc = c.scale();
        float sz = size;
        const TextLayout *t = &ln.get(s, sz, w, sc);
        while (t->width() > r.w && sz > min_size) { sz = std::max(min_size, sz - 1); t = &ln.get(s, sz, w, sc); }
        if (t->width() > r.w) {
            if (elide_left) {
                auto cp = cps(s);
                size_t a = 0;
                while (a < cp.size()) {
                    std::string rest = "…";
                    for (size_t i = a; i < cp.size(); i++) rest += cp[i];
                    t = &ln.get(rest, sz, w, sc);
                    if (t->width() <= r.w) break;
                    a++;
                }
            } else {
                t = &ln.get(s, sz, w, sc, r.w);
            }
        }
        float x = right ? r.x + r.w - t->width() : r.x;
        draw_mid(c, *t, x, r.y + r.h / 2, col);
    }
};

Color scale_rgb(Color c, float k) {
    auto f = [k](uint8_t v) { return uint8_t(std::clamp(v * k + .5f, 0.f, 255.f)); };
    return {f(c.r), f(c.g), f(c.b), c.a};
}
Color mul_alpha(Color c, float o) { return c.with_alpha(o); }

// ============================================================ shared window state
struct HistItem { std::string expr, result; };
struct State {
    std::string mode = "standard";       // standard | scientific | programmer | date | conv:<category>
    // kept while another mode is shown, as Windows does: memory, angle unit, programmer base and word size
    std::vector<double> calc_memory;
    std::string calc_angle = "DEG";
    std::vector<std::string> prog_memory;
    int prog_base = 10;
    std::string prog_word = "QWORD";
    std::vector<HistItem> history;
    std::function<void()> history_changed;
};
State g;
Window *g_win = nullptr;

void record(const std::string &expr, const std::string &result) {
    g.history.insert(g.history.begin(), {expr, result});
    if (g.history_changed) g.history_changed();
}
// a click on a button must not leave the keyboard focus there: Enter/Space are calculator keys
void unfocus() { if (g_win) g_win->set_focus(nullptr); }

// ============================================================ keypad key (Key.qml)
struct KeyDef {
    KeyDef(std::string t_, std::string a_, std::string k_ = "", std::string i_ = "", float s_ = 0, bool clr_ = false, bool hidden_ = false)
        : t(std::move(t_)), a(std::move(a_)), k(std::move(k_)), i(std::move(i_)), s(s_), clr(clr_), hidden(hidden_) {}
    std::string t, a, k, i;
    float s;
    bool clr, hidden;
};

class Key : public Widget {
public:
    explicit Key(const KeyDef &d) : def(d), label(d.t) {}
    KeyDef def;
    std::string label;
    bool second_on = false;              // the "2nd" key while the second set is shown
    std::function<void()> clicked;
    float font_size() const { return def.k == "num" ? 17 : (def.s > 0 ? def.s : 15); }
    float size_override = 0;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == BTN_LEFT; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override { if (b == BTN_LEFT && clicked) clicked(); }
    void paint(Canvas &c, const Rect &) override {
        const TT &t = th();
        float o = enabled ? op() : Window::paint_opacity * .35f;
        bool down = pressed() && hovered(), hov = hovered();
        Color bg;
        if (def.k == "eq") bg = down ? scale_rgb(t.accent, 1 / 1.12f) : hov ? scale_rgb(t.accent, 1.07f) : t.accent;
        else if (def.k == "num") bg = t.dark ? (down ? t.key() : hov ? Color::rgb(0x2E323C) : Color::rgb(0x353539))
                                             : (down ? Color::rgb(0xEAEAED) : hov ? Color::rgb(0xF6F7F9) : Color::rgb(0xFFFFFF));
        else bg = t.dark ? (down ? Color::rgb(0x2A2E37) : hov ? t.keyHover() : t.key())
                         : (down ? Color::rgb(0xDFE1E6) : hov ? Color::rgb(0xE9E9EC) : Color::rgb(0xEAEAED));
        c.round(rect, TT::rSm, mul_alpha(bg, o));
        if (second_on) {
            c.round(rect, TT::rSm, mul_alpha(t.accentSoft(), o));
            c.border(rect, TT::rSm, 1, mul_alpha(t.accentBorder(), o));
        }
        float cx = rect.x + rect.w / 2, cy = rect.y + rect.h / 2;
        if (!def.i.empty()) { draw_glyph(c, def.i, cx, cy, 17, mul_alpha(t.text1(), o)); return; }
        Color col = mul_alpha(def.k == "eq" ? t.textOnAccent() : t.text1(), o);
        paint_label(c, cx, cy, col);
    }

private:
    // the label with <sup>, <sub> and <i> runs (QML rich text): raised/lowered runs at 2/3 size
    struct Run { std::string s; int level; TextLayout l; };
    std::vector<Run> runs_;
    std::string parsed_;
    float parsed_size_ = 0, parsed_scale_ = 0;
    void paint_label(Canvas &c, float cx, float cy, Color col) {
        float size = size_override > 0 ? size_override : font_size();
        Weight w = def.k == "num" ? Weight::SemiBold : Weight::Normal;
        if (parsed_ != label || parsed_size_ != size || parsed_scale_ != c.scale()) {
            parsed_ = label;
            parsed_size_ = size;
            parsed_scale_ = c.scale();
            runs_.clear();
            int level = 0;
            std::string cur;
            auto flush = [&] { if (!cur.empty()) { runs_.push_back({cur, level, {}}); cur.clear(); } };
            for (size_t i = 0; i < label.size();) {
                if (label[i] == '<') {
                    size_t e = label.find('>', i);
                    if (e != std::string::npos) {
                        std::string tag = label.substr(i + 1, e - i - 1);
                        flush();
                        if (tag == "sup") level = 1; else if (tag == "sub") level = -1;
                        else if (tag == "/sup" || tag == "/sub") level = 0;
                        i = e + 1;
                        continue;
                    }
                }
                cur += label[i++];
            }
            flush();
            for (auto &r : runs_) r.l.set(r.s, r.level ? std::round(size * .66f) : size, w, c.scale());
        }
        float total = 0;
        for (auto &r : runs_) total += r.l.width();
        float x = std::round(cx - total / 2);
        // the base line of a normal run when it is centred
        float h = size * 1.0f;
        float base = std::round(cy + h * .36f);
        for (auto &r : runs_) {
            float b = r.level > 0 ? base - size * .42f : r.level < 0 ? base + size * .18f : base;
            c.text(r.l, x, std::round(b), col);
            x += r.l.width();
        }
    }
};

// TIconButton with iconColor (the header icons use Theme.text1; IconButton draws text2)
class IconBtn : public IconButton {
public:
    using IconButton::IconButton;
    bool primary = false;                      // iconColor: Theme.text1 (read at paint: the theme may change)
    void paint(Canvas &c, const Rect &dirty) override {
        if (!primary || checked) { IconButton::paint(c, dirty); return; }
        const TT &t = th();
        float o = op(), h = hov_.v();
        bool down = pressed() && hovered();
        Rect r{rect.x + (rect.w - box) / 2, rect.y + (rect.h - box) / 2, box, box};
        Color bg = down ? t.pressedSoft() : t.hoverStrong().with_alpha(h);
        if (bg.a) c.round(r, TT::rSm, bg.with_alpha(o));
        if (focus_visible()) c.border(r, TT::rSm, 1, t.accent.with_alpha(o));
        draw_glyph(c, glyph, r.x + box / 2, r.y + box / 2, icon_size, t.text1().with_alpha(o));
    }
};

// keys laid out in a grid of equal cells
void grid_place(const std::vector<Key *> &keys, Rect area, int cols, int rows, float spacing) {
    float kw = (area.w - (cols - 1) * spacing) / cols, kh = (area.h - (rows - 1) * spacing) / rows;
    for (size_t i = 0; i < keys.size(); i++) {
        int r = int(i) / cols, col = int(i) % cols;
        keys[i]->place({area.x + col * (kw + spacing), area.y + r * (kh + spacing), kw, kh});
    }
}

Button *ghost(Widget *parent, const std::string &text, float h, std::function<void()> fn) {
    auto *b = parent->add<Button>(text);
    b->variant = Button::Ghost;
    b->font_size = 12;
    b->semibold = true;
    b->fixed_h = h;
    b->clicked = [fn] { fn(); unfocus(); };
    return b;
}

// ============================================================ a page of the window
class Page : public Widget {
public:
    virtual bool key(const KeyEvent &, const std::string &) { return false; }
    virtual bool copy(std::string &) { return false; }                    // Ctrl+C: the entry
    virtual void load(const std::string &, const std::string &) {}        // a history row was picked
    virtual bool is_calc() const { return false; }
};

// ============================================================ standard / scientific (CalcPage.qml)
class CalcPage : public Page {
public:
    explicit CalcPage(bool sci) : sci_(sci) {
        static const char *mem[][2] = {{"MC", "mc"}, {"MR", "mr"}, {"M+", "m+"}, {"M−", "m-"}, {"MS", "ms"}, {"M˅", "mv"}};
        for (auto &m : mem) {
            std::string a = m[1];
            Button *b = ghost(this, m[0], 28, [this, a] { mem_button(a); });
            mem_.push_back(b);
        }
        angle_ = ghost(this, g.calc_angle, 28, [this] {
            g.calc_angle = g.calc_angle == "DEG" ? "RAD" : g.calc_angle == "RAD" ? "GRAD" : "DEG";
            angle_->set_text(g.calc_angle);
            update();
        });
        fe_btn_ = ghost(this, "F-E", 28, [this] {
            fe_ = !fe_;
            fe_btn_->checked = fe_;
            set_entry(value(), entry_label);
        });
        fe_btn_->checkable = true;
        build_keys();
        sync();
    }
    bool is_calc() const override { return true; }
    void set_sci(bool s) {
        if (s == sci_) return;
        sci_ = s;
        second_ = false;
        clear_all();
        build_keys();
        relayout();
        sync();
    }

    // ---- state (CalcPage.qml)
    bool sci_ = false;
    std::vector<Tok> tokens;
    std::vector<std::string> token_text;
    std::string entry = "0", entry_label;
    bool fresh = true, entry_committed = false;
    std::string last_op;
    Val last_operand = 0.0;
    std::string done_expr;
    bool error = false, second_ = false, fe_ = false;

    double value() const { std::string s; for (char ch : entry) if (ch != ',') s += ch; return calc::parse_float(s); }
    std::string expr_text() const {
        if (!done_expr.empty()) return done_expr;
        std::string s;
        for (size_t i = 0; i < token_text.size(); i++) s += (i ? " " : "") + token_text[i];
        if (!entry_label.empty()) s += " " + entry_label;
        return s;
    }
    void set_entry(const Val &x, const std::string &label) {
        error = !x.finite();
        entry = error ? calc::fmt(x) : (fe_ ? calc::js_exp(x.v, -1) : strip_commas(calc::fmt(x)));
        entry_label = label;
        fresh = true;
        sync();
    }
    static std::string strip_commas(const std::string &s) { std::string r; for (char ch : s) if (ch != ',') r += ch; return r; }
    std::string display_entry() const {
        if (error) return entry;
        if (entry.find('e') != std::string::npos) return entry;
        return calc::group(entry);
    }
    void clear_all() {
        tokens.clear(); token_text.clear(); entry = "0"; entry_label.clear(); fresh = true; done_expr.clear();
        error = false; entry_committed = false; last_op.clear();
        sync();
    }
    void clear_entry() {
        if (error) { clear_all(); return; }
        entry = "0"; entry_label.clear(); fresh = true; entry_committed = false;
        sync();
    }
    void backspace() {
        if (error) { clear_all(); return; }
        if (fresh || !done_expr.empty()) { done_expr.clear(); sync(); return; }
        entry = entry.size() > 1 ? entry.substr(0, entry.size() - 1) : "0";
        if (entry == "-") entry = "0";
        sync();
    }
    void digit(const std::string &d) {
        if (error) clear_all();
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        if (entry_committed) { sync(); return; }
        if (fresh) { entry = d == "." ? "0." : d; fresh = false; entry_label.clear(); sync(); return; }
        if (d == "." && entry.find('.') != std::string::npos) return;
        size_t n = 0;
        for (char ch : entry) if (ch != '-' && ch != '.') n++;
        if (n >= 16) return;
        entry = (entry == "0" && d != ".") ? d : entry + d;
        sync();
    }
    void negate() {
        if (error) return;
        if (fresh && done_expr.empty() && entry_label.empty()) { set_entry(-value(), ""); fresh = true; return; }
        if (!entry.empty() && entry[0] == '-') entry = entry.substr(1); else if (entry != "0") entry = "-" + entry;
        sync();
    }
    void push_entry() {
        if (!entry_committed) {
            tokens.push_back(Tok::num(value()));
            token_text.push_back(!entry_label.empty() ? entry_label : display_entry());
        }
        entry_committed = false;
        entry_label.clear();
    }
    static bool is_op(const Tok &t) { return t.kind == Tok::Op; }
    void oper(const std::string &o) {
        if (error) return;
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        // replace a trailing operator
        if (fresh && !entry_committed && !tokens.empty() && is_op(tokens.back()) && entry_label.empty()) {
            tokens.back() = Tok::oper(o);
            token_text.back() = o;
            sync();
            return;
        }
        push_entry();
        if (!sci_) {
            Val r = calc::evaluate(tokens);       // left-to-right: at most "a op b" here
            tokens = {Tok::num(r)};
            token_text = {calc::fmt(r)};
            set_entry(r, "");
        } else {
            auto t = tokens;
            if (!t.empty() && (t.back().kind == Tok::Op || t.back().kind == Tok::Open)) t.push_back(Tok::num(0.0));
            set_entry(calc::evaluate(t), "");
        }
        tokens.push_back(Tok::oper(o));
        token_text.push_back(o);
        fresh = true;
        sync();
    }
    int open_count() const {
        int n = 0;
        for (auto &t : tokens) n += t.kind == Tok::Open ? 1 : t.kind == Tok::Close ? -1 : 0;
        return n;
    }
    void paren(const std::string &p) {
        if (error) return;
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        if (p == "(") { tokens.push_back(Tok::open()); token_text.push_back("("); fresh = true; sync(); return; }
        if (open_count() <= 0) return;
        push_entry();
        tokens.push_back(Tok::close());
        token_text.push_back(")");
        entry_committed = true;
        // show the value of the closed group
        int depth = 0, i = int(tokens.size()) - 1;
        for (; i >= 0; --i) {
            if (tokens[size_t(i)].kind == Tok::Close) depth++;
            else if (tokens[size_t(i)].kind == Tok::Open) { depth--; if (depth == 0) break; }
        }
        std::vector<Tok> inner(tokens.begin() + (i + 1), tokens.end() - 1);
        set_entry(calc::evaluate(inner), "");
        entry_committed = true;
    }
    void equals() {
        if (error) { clear_all(); return; }
        if (!done_expr.empty() && !last_op.empty()) {           // repeat the last operation
            Val r = calc::apply(last_op, value(), last_operand);
            done_expr = calc::fmt(value()) + " " + last_op + " " + calc::fmt(last_operand) + " =";
            rec(done_expr, r);
            set_entry(r, "");
            return;
        }
        if (tokens.empty()) { done_expr = display_entry() + " ="; sync(); return; }
        push_entry();
        auto t = tokens;
        int open = open_count();
        for (int i = 0; i < open; ++i) { t.push_back(Tok::close()); token_text.push_back(")"); }
        Val r = calc::evaluate(t);
        if (t.size() >= 3 && t.back().kind == Tok::Num && t[t.size() - 2].kind == Tok::Op) {
            last_op = t[t.size() - 2].op;
            last_operand = t.back().n;
        }
        std::string s;
        for (size_t k = 0; k < token_text.size(); k++) s += (k ? " " : "") + token_text[k];
        done_expr = s + " =";
        rec(done_expr, r);
        tokens.clear();
        token_text.clear();
        set_entry(r, "");
    }
    void rec(const std::string &expr, const Val &r) { if (r.finite()) record(expr, calc::fmt(r)); }
    void fn(const std::string &name) {
        if (error) return;
        double x = value();
        std::string lbl = !entry_label.empty() ? entry_label : display_entry();
        const std::string &angle = g.calc_angle;
        double to_rad = angle == "DEG" ? M_PI / 180 : angle == "GRAD" ? M_PI / 200 : 1;
        Val r;
        std::string L;
        if (name == "sqr") { r = x * x; L = "sqr(" + lbl + ")"; }
        else if (name == "cube") { r = x * x * x; L = "cube(" + lbl + ")"; }
        else if (name == "sqrt") { r = x < 0 ? NAN : std::sqrt(x); L = "√(" + lbl + ")"; }
        else if (name == "cbrt") { r = std::cbrt(x); L = "cuberoot(" + lbl + ")"; }
        else if (name == "inv") { r = x == 0 ? Val::d0() : Val(1 / x); L = "1/(" + lbl + ")"; }
        else if (name == "abs") { r = std::fabs(x); L = "abs(" + lbl + ")"; }
        else if (name == "fact") { r = calc::factorial(x); L = "fact(" + lbl + ")"; }
        else if (name == "pow10") { r = std::pow(10, x); L = "10^(" + lbl + ")"; }
        else if (name == "pow2") { r = std::pow(2, x); L = "2^(" + lbl + ")"; }
        else if (name == "exp") { r = std::exp(x); L = "e^(" + lbl + ")"; }
        else if (name == "log") { r = x > 0 ? std::log10(x) : NAN; L = "log(" + lbl + ")"; }
        else if (name == "ln") { r = x > 0 ? std::log(x) : NAN; L = "ln(" + lbl + ")"; }
        else if (name == "sin") { r = std::sin(x * to_rad); L = "sin(" + lbl + ")"; }
        else if (name == "cos") { r = std::cos(x * to_rad); L = "cos(" + lbl + ")"; }
        else if (name == "tan") { r = std::tan(x * to_rad); L = "tan(" + lbl + ")"; }
        else if (name == "asin") { r = std::asin(x) / to_rad; L = "sin⁻¹(" + lbl + ")"; }
        else if (name == "acos") { r = std::acos(x) / to_rad; L = "cos⁻¹(" + lbl + ")"; }
        else if (name == "atan") { r = std::atan(x) / to_rad; L = "tan⁻¹(" + lbl + ")"; }
        else if (name == "pi") { r = M_PI; L = "π"; }
        else if (name == "e") { r = M_E; L = "e"; }
        else if (name == "percent") {
            bool has = tokens.size() >= 2;
            const Tok *last = has ? &tokens.back() : nullptr;
            const Tok *base = has ? &tokens[tokens.size() - 2] : nullptr;
            bool add = last && last->kind == Tok::Op && (last->op == "+" || last->op == "−");
            double bv = !has ? 0 : base->kind == Tok::Num ? base->n.v : NAN;
            if (has && base->kind == Tok::Num && base->n.div0) bv = NAN;
            r = add ? bv * x / 100 : x / 100;
            L = calc::fmt(r);
        } else return;
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        if (!r.div0 && std::fabs(r.v) < 1e-15 && name != "pi") r.v = std::round(r.v * 1e15) / 1e15;
        set_entry(r, L);
        entry_committed = false;
    }
    void mem_add(int sign) {
        if (g.calc_memory.empty()) g.calc_memory.push_back(0);
        g.calc_memory[0] += sign * value();
        fresh = true;
        sync();
    }
    void mem_store() { g.calc_memory.insert(g.calc_memory.begin(), value()); fresh = true; sync(); }
    void mem_recall() { if (!g.calc_memory.empty()) set_entry(g.calc_memory[0], ""); }
    void mem_clear() { g.calc_memory.clear(); sync(); }
    void load(const std::string &expr, const std::string &result) override {
        clear_all();
        entry = strip_commas(result);
        done_expr = expr;
        sync();
    }
    bool copy(std::string &out) override { out = entry; return true; }

    void mem_button(const std::string &a) {
        if (a == "mc") mem_clear();
        else if (a == "mr") mem_recall();
        else if (a == "m+") mem_add(1);
        else if (a == "m-") mem_add(-1);
        else if (a == "ms") mem_store();
        else if (a == "mv") {
            std::vector<MenuItem> items;
            for (double m : g.calc_memory) {
                MenuItem it;
                it.text = calc::fmt(m);
                it.fn = [this, m] { set_entry(m, ""); };
                items.push_back(it);
            }
            Button *b = mem_[5];
            Menu::popup(window(), b->rect.x, b->rect.y + b->rect.h, items);
        }
    }

    void press(const std::string &a) {
        if (a.size() == 1 && std::string("0123456789.").find(a) != std::string::npos) { digit(a); return; }
        if (a == "+" || a == "−" || a == "×" || a == "÷" || a == "^" || a == "mod" || a == "yroot" || a == "log_y") oper(a);
        else if (a == "=") equals();
        else if (a == "C") clear_all();
        else if (a == "CE") clear_entry();
        else if (a == "bs") backspace();
        else if (a == "neg") negate();
        else if (a == "(" || a == ")") paren(a);
        else if (a == "2nd") { second_ = !second_; build_keys(); relayout(); sync(); }
        else fn(a);
    }
    bool key(const KeyEvent &e, const std::string &t) override {
        if (t.size() == 1 && t[0] >= '0' && t[0] <= '9') digit(t);
        else if (t == "." || t == ",") digit(".");
        else if (t == "+") oper("+");
        else if (t == "-") oper("−");
        else if (t == "*" || t == "x") oper("×");
        else if (t == "/") oper("÷");
        else if (t == "%") fn("percent");
        else if (t == "^" && sci_) oper("^");
        else if (t == "(" && sci_) paren("(");
        else if (t == ")" && sci_) paren(")");
        else if (t == "!" && sci_) fn("fact");
        else if (t == "=" || e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) equals();
        else if (e.sym == XKB_KEY_BackSpace) backspace();
        else if (e.sym == XKB_KEY_Escape) clear_all();
        else if (e.sym == XKB_KEY_Delete) clear_entry();
        else if (e.sym == XKB_KEY_F9) negate();
        else if (t == "r") fn("inv");
        else if (t == "q") fn("sqr");
        else if (t == "@") fn("sqrt");
        else return false;
        return true;
    }

    // ---- view
    void sync() {
        bool has = !g.calc_memory.empty();
        mem_[0]->set_enabled(has);
        mem_[1]->set_enabled(has);
        mem_[5]->set_enabled(has);
        angle_->set_visible(sci_);
        fe_btn_->set_visible(sci_);
        update();
    }
    void build_keys() {
        for (Key *k : keys_) remove(k);
        keys_.clear();
        static const std::vector<KeyDef> std_keys = {
            {"%", "percent"}, {"CE", "CE"}, {"C", "C"}, {"", "bs", "", "backspace"},
            {"<sup>1</sup>/<i>x</i>", "inv"}, {"<i>x</i>²", "sqr"}, {"²√<i>x</i>", "sqrt"}, {"÷", "÷", "", "", 19},
            {"7", "7", "num"}, {"8", "8", "num"}, {"9", "9", "num"}, {"×", "×", "", "", 19},
            {"4", "4", "num"}, {"5", "5", "num"}, {"6", "6", "num"}, {"−", "−", "", "", 19},
            {"1", "1", "num"}, {"2", "2", "num"}, {"3", "3", "num"}, {"+", "+", "", "", 19},
            {"+/−", "neg", "num"}, {"0", "0", "num"}, {".", ".", "num"}, {"=", "=", "eq", "", 19}};
        static const std::vector<KeyDef> sci_keys = {
            {"2<sup>nd</sup>", "2nd"}, {"π", "pi"}, {"e", "e"}, {"C", "C"}, {"", "bs", "", "backspace"},
            {"<i>x</i>²", "sqr"}, {"<sup>1</sup>/<i>x</i>", "inv"}, {"|<i>x</i>|", "abs"}, {"exp", "exp"}, {"mod", "mod"},
            {"²√<i>x</i>", "sqrt"}, {"(", "("}, {")", ")"}, {"<i>n</i>!", "fact"}, {"÷", "÷", "", "", 19},
            {"<i>x</i><sup>y</sup>", "^"}, {"7", "7", "num"}, {"8", "8", "num"}, {"9", "9", "num"}, {"×", "×", "", "", 19},
            {"10<sup><i>x</i></sup>", "pow10"}, {"4", "4", "num"}, {"5", "5", "num"}, {"6", "6", "num"}, {"−", "−", "", "", 19},
            {"log", "log"}, {"1", "1", "num"}, {"2", "2", "num"}, {"3", "3", "num"}, {"+", "+", "", "", 19},
            {"ln", "ln"}, {"+/−", "neg", "num"}, {"0", "0", "num"}, {".", ".", "num"}, {"=", "=", "eq", "", 19}};
        static const std::vector<KeyDef> sci_keys2 = {
            {"2<sup>nd</sup>", "2nd"}, {"sin", "sin"}, {"cos", "cos"}, {"tan", "tan"}, {"", "bs", "", "backspace"},
            {"<i>x</i>³", "cube"}, {"sin⁻¹", "asin"}, {"cos⁻¹", "acos"}, {"tan⁻¹", "atan"}, {"C", "C"},
            {"³√<i>x</i>", "cbrt"}, {"(", "("}, {")", ")"}, {"<i>n</i>!", "fact"}, {"÷", "÷", "", "", 19},
            {"<sup>y</sup>√<i>x</i>", "yroot"}, {"7", "7", "num"}, {"8", "8", "num"}, {"9", "9", "num"}, {"×", "×", "", "", 19},
            {"2<sup><i>x</i></sup>", "pow2"}, {"4", "4", "num"}, {"5", "5", "num"}, {"6", "6", "num"}, {"−", "−", "", "", 19},
            {"log<sub>y</sub>x", "log_y"}, {"1", "1", "num"}, {"2", "2", "num"}, {"3", "3", "num"}, {"+", "+", "", "", 19},
            {"e<sup><i>x</i></sup>", "exp"}, {"+/−", "neg", "num"}, {"0", "0", "num"}, {".", ".", "num"}, {"=", "=", "eq", "", 19}};
        const auto &model = sci_ ? (second_ ? sci_keys2 : sci_keys) : std_keys;
        for (const auto &d : model) {
            Key *k = add<Key>(d);
            k->second_on = d.a == "2nd" && second_;
            std::string a = d.a;
            k->clicked = [this, a] { press(a); };
            keys_.push_back(k);
        }
    }
    float disp_h() const { return (sci_ ? 6 : 34) + 20 + 60 + 30 + (sci_ ? 30 : 0); }
    void arrange() override {
        float y = rect.y + (sci_ ? 6 : 34) + 20 + 60;
        float bw = (rect.w - 16) / 6;
        for (size_t i = 0; i < mem_.size(); i++) mem_[i]->place({rect.x + 8 + i * bw, y, bw, 28});
        y += 30;
        float x = rect.x + 8;
        for (Button *b : {angle_, fe_btn_}) {
            Size s = preferred(b, rect.w);
            b->place({x, y, s.w, 28});
            x += s.w;
        }
        float top = rect.y + disp_h() + 4;
        grid_place(keys_, {rect.x + 4, top, rect.w - 8, rect.y + rect.h - 4 - top}, sci_ ? 5 : 4, sci_ ? 7 : 6, 3);
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const TT &t = th();
        float o = op();
        float y = rect.y + (sci_ ? 6 : 34);
        expr_.draw(c, expr_text(), {rect.x + 12, y, rect.w - 24, 20}, 13, 13, Weight::Normal, mul_alpha(t.text2(), o), true, true);
        big_.draw(c, display_entry(), {rect.x + 12, y + 20, rect.w - 24, 60}, error ? 26 : 44, 18, Weight::SemiBold,
                  mul_alpha(t.text1(), o), true);
        paint_children(c, dirty);
    }

private:
    std::vector<Button *> mem_;
    Button *angle_ = nullptr, *fe_btn_ = nullptr;
    std::vector<Key *> keys_;
    FitLine expr_, big_;
};

// ============================================================ programmer (ProgPage.qml)
class BaseRow : public Widget {
public:
    BaseRow(int b, std::function<void()> f) : base(b), clicked(std::move(f)) {}
    int base;
    bool active = false;
    std::string name, value;
    std::function<void()> clicked;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == BTN_LEFT; }
    void on_click(float, float, int b) override { if (b == BTN_LEFT && clicked) clicked(); }
    void paint(Canvas &c, const Rect &) override {
        const TT &t = th();
        float o = op(), s = c.scale();
        if (hovered()) c.round(rect, 4, mul_alpha(t.hoverSoft(), o));
        float cy = rect.y + rect.h / 2;
        if (active) c.round({rect.x + 2, std::round(cy - 7), 3, 14}, 1.5f, mul_alpha(t.accent, o));
        draw_mid(c, name_.get(name, 12, Weight::SemiBold, s), rect.x + 12, cy, mul_alpha(t.text1(), o));
        val_.draw(c, value, {rect.x + 48, rect.y, rect.w - 56, rect.h}, 12, 12, Weight::Normal,
                  mul_alpha(active ? t.accentText() : t.text1(), o), false, true);
    }
private:
    Line name_;
    FitLine val_;
};

class ProgPage : public Page {
public:
    ProgPage() {
        static const int bases[] = {16, 10, 8, 2};
        for (int b : bases) rows_.push_back(add<BaseRow>(b, [this, b] { set_base(b); }));
        auto *kp = add<IconButton>("keypad", [] { unfocus(); }, sk::tr("전체 키패드"));
        kp->box = 30;
        kp->checked = true;
        bar_.push_back(kp);
        auto *bitsb = add<IconButton>("bits", nullptr, sk::tr("비트 전환 키패드"));
        bitsb->box = 30;
        bitsb->set_enabled(false);
        bar_.push_back(bitsb);
        word_ = ghost(this, g.prog_word, 30, [this] {
            const std::string &w = g.prog_word;
            g.prog_word = w == "QWORD" ? "DWORD" : w == "DWORD" ? "WORD" : w == "WORD" ? "BYTE" : "QWORD";
            word_->set_text(g.prog_word);
            sync();
        });
        word_->fixed_w = 74;
        bar_.push_back(word_);
        bar_.push_back(ghost(this, "MS", 30, [this] { g.prog_memory.insert(g.prog_memory.begin(), dec()); sync(); }));
        mv_ = ghost(this, "M˅", 30, [this] {
            std::vector<MenuItem> items;
            for (const auto &m : g.prog_memory) {
                MenuItem it;
                it.text = view(calc::prog_format(m, bits()), g.prog_base);
                it.fn = [this, m] { set_dec(m); };
                items.push_back(it);
            }
            Menu::popup(window(), mv_->rect.x, mv_->rect.y + mv_->rect.h, items);
        });
        bar_.push_back(mv_);
        auto menu_btn = [this](const std::string &glyph, const std::string &text, std::function<std::vector<MenuItem>()> items,
                               float min_w) {
            auto *b = add<Button>(text);
            b->variant = Button::Ghost;
            b->glyph = glyph;
            b->chevron = true;
            b->font_size = 12;
            b->fixed_h = 30;
            b->clicked = [this, b, items, min_w] { unfocus(); Menu::popup(window(), b->rect.x, b->rect.y + b->rect.h, items(), min_w); };
            ops_.push_back(b);
        };
        auto item = [this](const std::string &text, std::function<void()> f) { MenuItem m; m.text = text; m.fn = std::move(f); return m; };
        menu_btn("sliders", sk::tr("비트 연산"), [this, item] {
            return std::vector<MenuItem>{item("AND", [this] { press("&"); }), item("OR", [this] { press("|"); }),
                                         item("NOT", [this] { press("not"); }), item("NAND", [this] { press("nand"); }),
                                         item("NOR", [this] { press("nor"); }), item("XOR", [this] { press("^x"); })};
        }, 150);
        menu_btn("arrow-up-down", sk::tr("비트 시프트"), [this, item] {
            return std::vector<MenuItem>{item(sk::tr("산술 시프트 (왼쪽)"), [this] { press("<<"); }),
                                         item(sk::tr("산술 시프트 (오른쪽)"), [this] { press(">>"); }),
                                         item(sk::tr("순환 시프트 (왼쪽)"), [this] { oper("rol", "RoL"); }),
                                         item(sk::tr("순환 시프트 (오른쪽)"), [this] { oper("ror", "RoR"); })};
        }, 170);
        static const std::vector<KeyDef> model = {
            {"A", "A"}, {"«", "<<"}, {"»", ">>"}, {"CE", "CE", "", "", 0, true}, {"", "bs", "", "backspace"},
            {"B", "B"}, {"(", "("}, {")", ")"}, {"%", "%"}, {"÷", "÷", "", "", 19},
            {"C", "C"}, {"7", "7", "num"}, {"8", "8", "num"}, {"9", "9", "num"}, {"×", "×", "", "", 19},
            {"D", "D"}, {"4", "4", "num"}, {"5", "5", "num"}, {"6", "6", "num"}, {"−", "−", "", "", 19},
            {"E", "E"}, {"1", "1", "num"}, {"2", "2", "num"}, {"3", "3", "num"}, {"+", "+", "", "", 19},
            {"F", "F"}, {"+/−", "neg", "num"}, {"0", "0", "num"}, {".", ".", "num"}, {"=", "=", "eq", "", 19}};
        for (const auto &d : model) {
            Key *k = add<Key>(d);
            k->size_override = d.k == "num" ? 16 : (d.s > 0 ? d.s : 14);
            std::string a = d.a;
            k->clicked = [this, a] { press(a); };
            keys_.push_back(k);
        }
        sync();
    }

    std::vector<std::string> tokens, token_text;
    std::string entry = "0";
    bool fresh = true, committed = false, error = false;
    std::string done_expr, error_text;

    int bits() const { const auto &w = g.prog_word; return w == "QWORD" ? 64 : w == "DWORD" ? 32 : w == "WORD" ? 16 : 8; }
    std::string dec() const { return calc::prog_parse(entry, g.prog_base, bits()); }
    static std::string base_name(int b) { return b == 16 ? "HEX" : b == 10 ? "DEC" : b == 8 ? "OCT" : "BIN"; }
    static std::string view(const calc::ProgViews &v, int b) { return b == 16 ? v.hex : b == 10 ? v.dec_grouped : b == 8 ? v.oct : v.bin; }
    std::string shown() const { return error ? error_text : view(calc::prog_format(dec(), bits()), g.prog_base); }
    void fail(const std::string &r) { error_text = r == "E:div0" ? sk::tr("0으로 나눌 수 없음") : sk::tr("결과가 정의되지 않음"); error = true; }
    static bool bad(const std::string &r) { return r.empty() || r[0] == 'E'; }
    void set_dec(const std::string &d) {
        if (g.prog_base == 10) entry = d;
        else { entry.clear(); for (char ch : view(calc::prog_format(d, bits()), g.prog_base)) if (ch != ' ') entry += ch; }
        fresh = true;
        sync();
    }
    void set_base(int b) { std::string d = dec(); g.prog_base = b; set_dec(d); fresh = true; sync(); }
    void clear_all() { tokens.clear(); token_text.clear(); entry = "0"; fresh = true; committed = false; done_expr.clear(); error = false; sync(); }
    void digit(const std::string &ch) {
        if (error) clear_all();
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        if (committed) { sync(); return; }
        if (fresh) { entry = ch; fresh = false; sync(); return; }
        std::string test = entry == "0" ? ch : entry + ch;
        // stop when the value would not fit the word size (DEC asks the engine: HEX / OCT / BIN count digits)
        if (g.prog_base == 10) { if (!calc::prog_fits_dec(test, bits())) return; }
        else {
            size_t z = 0;
            while (z < test.size() && test[z] == '0') z++;
            if (double(test.size() - z) * std::log2(double(g.prog_base)) > bits()) return;
        }
        entry = test;
        sync();
    }
    void push_entry() {
        if (!committed) { tokens.push_back(dec()); token_text.push_back(shown()); }
        committed = false;
    }
    static bool is_number(const std::string &t) {
        size_t i = t[0] == '-' || t[0] == '+' ? 1 : 0;
        return i < t.size() && t[i] >= '0' && t[i] <= '9';
    }
    void oper(const std::string &o, const std::string &label = "") {
        if (error) return;
        if (!done_expr.empty()) { done_expr.clear(); tokens.clear(); token_text.clear(); }
        if (fresh && !committed && !tokens.empty() && tokens.back() != "(" && tokens.back() != ")" && !is_number(tokens.back())) {
            tokens.back() = o;
            token_text.back() = label.empty() ? o : label;
            sync();
            return;
        }
        push_entry();
        std::string r = calc::prog_eval(tokens, bits());
        if (bad(r)) { fail(r); sync(); return; }
        set_dec(r);
        tokens.push_back(o);
        token_text.push_back(label.empty() ? o : label);
        sync();
    }
    void paren(const std::string &p) {
        if (p == "(") { tokens.push_back("("); token_text.push_back("("); fresh = true; sync(); return; }
        int open = 0;
        for (auto &t : tokens) open += t == "(" ? 1 : t == ")" ? -1 : 0;
        if (open <= 0) return;
        push_entry();
        tokens.push_back(")");
        token_text.push_back(")");
        committed = true;
        sync();
    }
    void equals() {
        if (error) { clear_all(); return; }
        if (tokens.empty()) return;
        push_entry();
        std::string r = calc::prog_eval(tokens, bits());
        std::string s;
        for (size_t k = 0; k < token_text.size(); k++) s += (k ? " " : "") + token_text[k];
        done_expr = s + " =";
        tokens.clear();
        token_text.clear();
        if (bad(r)) { fail(r); sync(); return; }
        record(done_expr, view(calc::prog_format(r, bits()), g.prog_base));
        set_dec(r);
    }
    static int hexval(const std::string &a) {
        if (a.size() != 1) return -1;
        char ch = a[0];
        return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
    }
    void press(const std::string &a) {
        int hv = hexval(a);
        if (hv >= 0) { if (hv < g.prog_base) digit(a); return; }
        if (a == "CLR") clear_all();
        else if (a == "CE") {
            if (fresh && entry == "0") clear_all();
            else { entry = "0"; fresh = true; committed = false; error = false; sync(); }
        } else if (a == "bs") {
            if (!fresh && !committed) { entry = entry.size() > 1 ? entry.substr(0, entry.size() - 1) : "0"; sync(); }
        } else if (a == "neg") { if (!error) set_dec(calc::prog_neg(dec(), bits())); }
        else if (a == "not") { if (!error) set_dec(calc::prog_not(dec(), bits())); }
        else if (a == "(" || a == ")") paren(a);
        else if (a == "=") equals();
        else if (a == "<<") oper("<<", "Lsh");
        else if (a == ">>") oper(">>", "Rsh");
        else if (a == "%") oper("%", "%");
        else oper(a);
    }
    bool key(const KeyEvent &e, const std::string &t) override {
        std::string u = t;
        if (u.size() == 1 && u[0] >= 'a' && u[0] <= 'f') u[0] = char(u[0] - 32);
        if (hexval(u) >= 0) { press(u); return true; }
        static const std::pair<const char *, const char *> map[] = {
            {"+", "+"}, {"-", "−"}, {"*", "×"}, {"/", "÷"}, {"%", "%"}, {"(", "("}, {")", ")"}, {"&", "&"},
            {"|", "|"}, {"^", "^x"}, {"~", "not"}, {"<", "<<"}, {">", ">>"}, {"=", "="}};
        for (auto &[k, v] : map) if (t == k) { press(v); return true; }
        if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) { equals(); return true; }
        if (e.sym == XKB_KEY_BackSpace) { press("bs"); return true; }
        if (e.sym == XKB_KEY_Escape) { clear_all(); return true; }
        return false;
    }
    bool copy(std::string &out) override { out = entry; return true; }

    void sync() {
        auto views = calc::prog_format(dec(), bits());
        for (BaseRow *r : rows_) {
            r->active = r->base == g.prog_base;
            r->name = base_name(r->base);
            r->value = view(views, r->base);
        }
        mv_->set_enabled(!g.prog_memory.empty());
        for (Key *k : keys_) {
            const auto &d = k->def;
            // the hex digit C takes the usual clear key's place: CE shows CLR once the entry is empty, so a
            // second press visibly clears everything (Esc does the same)
            k->label = d.clr && fresh && entry == "0" && !error ? "CLR" : d.t;
            int hv = hexval(d.a);
            k->set_enabled(d.a == "." ? false : hv >= 0 ? hv < g.prog_base : true);
        }
        update();
    }
    void arrange() override {
        float y = rect.y + 22 + 50;
        for (BaseRow *r : rows_) { r->place({rect.x + 4, y, rect.w - 8, 24}); y += 24; }
        y += 4;
        float x = rect.x + 4;
        for (Widget *b : bar_) {
            Size s = preferred(b, rect.w);
            b->place({x, y, s.w, 30});
            x += s.w + 2;
        }
        y += 30;
        x = rect.x + 4;
        for (Widget *b : ops_) {
            Size s = preferred(b, rect.w);
            b->place({x, y, s.w, 30});
            x += s.w + 4;
        }
        y += 34;
        float top = y + 2;
        grid_place(keys_, {rect.x + 4, top, rect.w - 8, rect.y + rect.h - 4 - top}, 5, 6, 3);
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const TT &t = th();
        float o = op();
        std::string ex;
        if (!done_expr.empty()) ex = done_expr;
        else for (size_t k = 0; k < token_text.size(); k++) ex += (k ? " " : "") + token_text[k];
        expr_.draw(c, ex, {rect.x + 12, rect.y, rect.w - 24, 22}, 13, 13, Weight::Normal, mul_alpha(t.text2(), o), true, true);
        big_.draw(c, shown(), {rect.x + 12, rect.y + 22, rect.w - 24, 50}, error ? 24 : 36, 14, Weight::SemiBold,
                  mul_alpha(t.text1(), o), true);
        paint_children(c, dirty);
    }

private:
    std::vector<BaseRow *> rows_;
    std::vector<Widget *> bar_, ops_;
    Button *word_ = nullptr, *mv_ = nullptr;
    std::vector<Key *> keys_;
    FitLine expr_, big_;
};

// ============================================================ unit converter (ConvPage.qml)
class ConvPage : public Page {
public:
    explicit ConvPage(int cat) : cat_(cat) {
        auto n = int(calc::categories()[size_t(cat)].units.size());
        // the first view of 길이 is 미터 → 킬로미터 as before; another category starts at its first two units
        from_ = cat == calc::category_index("길이") ? std::min(4, n - 1) : 0;
        to_ = cat == calc::category_index("길이") ? std::min(5, n - 1) : std::min(1, n - 1);
        from_dd_ = add<Dropdown>(calc::unit_names(cat), from_, [this](int i) { from_ = i; unfocus(); update(); });
        to_dd_ = add<Dropdown>(calc::unit_names(cat), to_, [this](int i) { to_ = i; unfocus(); update(); });
        for (Dropdown *d : {from_dd_, to_dd_}) { d->flat = true; d->font_size = 12; }
        swap_ = add<Button>(sk::tr("단위 바꾸기"));
        swap_->variant = Button::Ghost;
        swap_->glyph = "arrow-up-down";
        swap_->font_size = 12;
        swap_->fixed_h = 28;
        swap_->clicked = [this] {
            std::swap(from_, to_);
            from_dd_->set_current(from_);
            to_dd_->set_current(to_);
            unfocus();
            update();
        };
        static const std::vector<KeyDef> model = {
            {"", "", "", "", 0, false, true}, {"CE", "CE"}, {"", "bs", "", "backspace"},
            {"7", "7", "num"}, {"8", "8", "num"}, {"9", "9", "num"},
            {"4", "4", "num"}, {"5", "5", "num"}, {"6", "6", "num"},
            {"1", "1", "num"}, {"2", "2", "num"}, {"3", "3", "num"},
            {"+/−", "neg", "num"}, {"0", "0", "num"}, {".", ".", "num"}};
        for (const auto &d : model) {
            Key *k = add<Key>(d);
            k->size_override = d.k == "num" ? 17 : 15;
            if (d.hidden) { k->visible = false; k->enabled = false; }
            std::string a = d.a;
            k->clicked = [this, a] { press(a); };
            keys_.push_back(k);
        }
    }
    void press(const std::string &a) {
        if (a == "CE") input_ = "0";
        else if (a == "bs") input_ = input_.size() > 1 ? input_.substr(0, input_.size() - 1) : "0";
        else if (a == "neg") input_ = !input_.empty() && input_[0] == '-' ? input_.substr(1) : (input_ == "0" ? input_ : "-" + input_);
        else if (a == ".") { if (input_.find('.') == std::string::npos) input_ += "."; }
        else {
            size_t n = 0;
            for (char ch : input_) if (ch != '-' && ch != '.') n++;
            if (n < 16) input_ = input_ == "0" ? a : input_ + a;
        }
        if (input_ == "-") input_ = "0";
        update();
    }
    bool key(const KeyEvent &e, const std::string &t) override {
        if ((t.size() == 1 && t[0] >= '0' && t[0] <= '9') || t == ".") { press(t); return true; }
        if (e.sym == XKB_KEY_BackSpace) { press("bs"); return true; }
        if (e.sym == XKB_KEY_Escape || e.sym == XKB_KEY_Delete) { press("CE"); return true; }
        return false;
    }
    void arrange() override {
        float x = rect.x + 12, w = rect.w - 24, y = rect.y + 6;
        y += 46 + 4;
        from_dd_->place({x, y, w, 30});
        y += 30 + 4 + 10 + 4 + 46 + 4;
        to_dd_->place({x, y, w, 30});
        y += 30 + 4;
        Size s = preferred(swap_, w);
        swap_->place({x, y, s.w, 28});
        y += 28;
        float top = y + 8;
        grid_place(keys_, {rect.x + 4, top, rect.w - 8, rect.y + rect.h - 4 - top}, 3, 5, 3);
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const TT &t = th();
        float o = op();
        float x = rect.x + 12, w = rect.w - 24, y = rect.y + 6;
        in_.draw(c, calc::group(input_), {x, y, w, 46}, 34, 14, Weight::SemiBold, mul_alpha(t.text1(), o), false);
        y += 46 + 4 + 30 + 4 + 10 + 4;
        double v = calc::parse_float(input_);
        out_.draw(c, calc::fmt(calc::convert(cat_, v, from_, to_)), {x, y, w, 46}, 34, 14, Weight::SemiBold,
                  mul_alpha(t.text1(), o), false);
        paint_children(c, dirty);
    }

private:
    int cat_, from_, to_;
    std::string input_ = "0";
    Dropdown *from_dd_, *to_dd_;
    Button *swap_;
    std::vector<Key *> keys_;
    FitLine in_, out_;
};

// ============================================================ date calculation (DatePage.qml, DateField.qml)
class DatePop;
class DateField : public Button {
public:
    explicit DateField(std::function<void(calc::Date)> picked_) : picked(std::move(picked_)) {
        variant = Subtle;
        fixed_w = 140;
        fixed_h = 30;
        halign = Align::Start;
        font_size = 12;
        clicked = [this] { open_pop(); };
    }
    calc::Date value = calc::today();
    std::function<void(calc::Date)> picked;
    void paint(Canvas &c, const Rect &dirty) override {
        Button::paint(c, dirty);   // the subtle background (no text of its own)
        const TT &t = th();
        float o = op(), cy = rect.y + rect.h / 2;
        draw_mid(c, text_.get(calc::date_text(value), 12, Weight::Normal, c.scale()), rect.x + 8, cy, mul_alpha(t.text1(), o));
        draw_glyph(c, "calendar-days", rect.x + rect.w - 8 - 6.5f, cy, 13, mul_alpha(t.text2(), o));
    }
    void open_pop();
private:
    Line text_;
};

class DatePop : public Overlay {
public:
    DatePop(DateField *f) : field(f) {
        month = calc::make_date(f->value.y, f->value.m, 1);
        auto *up = add<IconButton>("chevron-up", [this] { month = calc::make_date(month.y, month.m - 1, 1); update(); });
        auto *down = add<IconButton>("chevron-down", [this] { month = calc::make_date(month.y, month.m + 1, 1); update(); });
        for (IconButton *b : {up, down}) b->box = 28;
        nav_ = {up, down};
    }
    DateField *field;
    calc::Date month;
    void position(const Rect &win) override {
        float x = std::min(field->rect.x, win.w - 266 - 4), y = field->rect.y + field->rect.h + 4;
        if (y + 292 > win.h - 4) y = std::max(4.f, field->rect.y - 4 - 292);
        rect = {std::round(std::max(4.f, x)), std::round(y), 266, 292};
    }
    void arrange() override {
        float cx = rect.x + rect.w - 10;
        nav_[1]->place({cx - 28, rect.y + 10 + 1, 28, 28});
        nav_[0]->place({cx - 56, rect.y + 10 + 1, 28, 28});
    }
    calc::Date cell_date(int i) const {
        int first_wd = calc::weekday(month);
        return calc::make_date(month.y, month.m, 1 + i - first_wd);
    }
    int cell_at(float x, float y) const {
        float gx = rect.x + 10, gy = rect.y + 10 + 30 + 6 + 24;
        if (x < gx || y < gy) return -1;
        int col = int((x - gx) / 35), row = int((y - gy) / 32);
        if (col > 6 || row > 5) return -1;
        return row * 7 + col;
    }
    void on_move(float x, float y) override { int h = cell_at(x, y); if (h != hot_) { hot_ = h; update(); } }
    void on_hover(bool on) override { if (!on) { hot_ = -1; update(); } }
    bool on_press(float, float, int) override { return true; }
    void on_click(float x, float y, int b) override {
        int i = cell_at(x, y);
        if (b != BTN_LEFT || i < 0) return;
        calc::Date d = cell_date(i);
        field->value = d;
        field->update();
        if (field->picked) field->picked(d);
        dismiss();
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const TT &t = th();
        float o = op(), s = c.scale();
        float sh = (1 - o) * .04f;   // scale 0.96 -> 1 as in DelayUI popups, drawn as a small inset
        Rect r{rect.x + rect.w * sh / 2, rect.y + rect.h * sh / 2, rect.w * (1 - sh), rect.h * (1 - sh)};
        c.round(r, TT::rMd, mul_alpha(t.popupBg(), o));
        c.border(r, TT::rMd, 1, mul_alpha(t.popupRim(), o));
        float x0 = rect.x + 10, y = rect.y + 10;
        draw_mid(c, title_.get(calc::arg(calc::arg(sk::tr("%1년 %2월"), month.y), month.m + 1), 13, Weight::SemiBold, s),
                 x0 + 6, y + 15, mul_alpha(t.text1(), o));
        y += 36;
        static std::vector<std::string> wd;
        if (wd.empty()) {
            std::string all = sk::tr("일,월,화,수,목,금,토");
            size_t a = 0;
            for (size_t i = 0; i <= all.size(); i++) if (i == all.size() || all[i] == ',') { wd.push_back(all.substr(a, i - a)); a = i + 1; }
            wd.resize(7);
        }
        wd_.resize(7);
        for (int i = 0; i < 7; i++) {
            const auto &l = wd_[size_t(i)].get(wd[size_t(i)], 11, Weight::Normal, s);
            draw_mid(c, l, x0 + i * 35 + (35 - l.width()) / 2, y + 12, mul_alpha(t.text3(), o));
        }
        y += 24;
        calc::Date now = calc::today();
        nums_.resize(42);
        for (int i = 0; i < 42; i++) {
            calc::Date d = cell_date(i);
            bool in_month = d.m == month.m;
            bool sel = d.y == field->value.y && d.m == field->value.m && d.d == field->value.d;
            bool today = d.y == now.y && d.m == now.m && d.d == now.d;
            Rect cr{x0 + (i % 7) * 35, y + (i / 7) * 32, 35, 32};
            Color bg = sel ? t.accent : hot_ == i ? t.hoverStrong() : Color{};
            if (bg.a) c.round(cr, 16, mul_alpha(bg, o));
            if (today && !sel) c.border(cr, 16, 1, mul_alpha(t.accent, o));
            const auto &l = nums_[size_t(i)].get(std::to_string(d.d), 12, Weight::Normal, s);
            Color col = sel ? t.textOnAccent() : in_month ? t.text1() : t.text3();
            draw_mid(c, l, cr.x + (cr.w - l.width()) / 2, cr.y + cr.h / 2, mul_alpha(col, o));
        }
        paint_children(c, dirty);
    }
private:
    std::vector<IconButton *> nav_;
    int hot_ = -1;
    Line title_;
    std::vector<Line> wd_, nums_;
};

void DateField::open_pop() {
    if (Window *w = window()) w->push_overlay(new DatePop(this));
}

class DatePage : public Page {
public:
    DatePage() {
        auto *col = column(6);
        col->pad[0] = 4; col->pad[1] = 12; col->pad[3] = 12;
        auto *mode = col->add<Dropdown>(std::vector<std::string>{sk::tr("날짜 간 차이"), sk::tr("날짜 더하기 또는 빼기")}, 0,
                                        [this](int i) { mode_ = i; unfocus(); refresh(); });
        mode->fixed_w = 170;
        mode->fixed_h = 30;
        mode->font_size = 12;
        mode->halign = Align::Start;
        col->add<Spacer>(10, 0);
        auto label = [](Box *b, const std::string &s) { b->add<Label>(s, 12); };

        diff_ = column(6);
        col->adopt(diff_);
        label(diff_, sk::tr("시작"));
        diff_->add<DateField>([this](calc::Date d) { from_ = d; sync_fields(); refresh(); });
        diff_->add<Spacer>(8, 0);
        label(diff_, sk::tr("끝"));
        diff_->add<DateField>([this](calc::Date d) { to_ = d; refresh(); });
        diff_->add<Spacer>(16, 0);
        label(diff_, sk::tr("차이"));
        diff_text_ = diff_->add<Label>("", 20, Weight::SemiBold);
        diff_text_->wrap = true;
        days_ = diff_->add<Label>("", 12);
        days_->tone = Tone::Secondary;

        add_ = column(6);
        col->adopt(add_);
        label(add_, sk::tr("시작"));
        add_->add<DateField>([this](calc::Date d) { from_ = d; sync_fields(); refresh(); });
        add_->add<Spacer>(6, 0);
        auto *seg = add_->add<Segmented>(std::vector<Segmented::Item>{{sk::tr("더하기"), ""}, {sk::tr("빼기"), ""}}, 0,
                                         [this](int i) { plus_ = i == 0; unfocus(); refresh(); });
        seg->halign = Align::Start;
        add_->add<Spacer>(6, 0);
        auto *r = row(8);
        add_->adopt(r);
        static std::vector<std::string> counts;
        if (counts.empty()) for (int i = 0; i < 1000; i++) counts.push_back(std::to_string(i));
        std::string names = sk::tr("년|개월|일");
        std::vector<std::string> nl;
        size_t a = 0;
        for (size_t i = 0; i <= names.size(); i++) if (i == names.size() || names[i] == '|') { nl.push_back(names.substr(a, i - a)); a = i + 1; }
        nl.resize(3);
        for (int k = 0; k < 3; k++) {
            auto *c = column(4);
            r->adopt(c);
            label(c, nl[size_t(k)]);
            auto *dd = c->add<Dropdown>(counts, 0, [this, k](int i) { (k == 0 ? years_ : k == 1 ? months_ : days_n_) = i; unfocus(); refresh(); });
            dd->fixed_w = 80;
            dd->fixed_h = 30;
            dd->font_size = 12;
        }
        add_->add<Spacer>(14, 0);
        label(add_, sk::tr("날짜"));
        result_ = add_->add<Label>("", 20, Weight::SemiBold);
        result_->wrap = true;
        adopt(col);
        fields_ = {static_cast<DateField *>(diff_->children()[1]), static_cast<DateField *>(add_->children()[1])};
        refresh();
    }
    void sync_fields() { for (DateField *f : fields_) { f->value = from_; f->update(); } }
    void refresh() {
        diff_->set_visible(mode_ == 0);
        add_->set_visible(mode_ == 1);
        diff_text_->set_text(calc::diff_text(from_, to_));
        int n = std::abs(calc::days_between(from_, to_));
        days_->set_visible(n >= 7 || n == 0);
        days_->set_text(calc::one(n, calc::arg(sk::tr("%1일"), n)));
        int s = plus_ ? 1 : -1;
        result_->set_text(calc::long_date_text(calc::make_date(from_.y + s * years_, from_.m + s * months_, from_.d + s * days_n_)));
        relayout();
        update();
    }
private:
    int mode_ = 0;
    calc::Date from_ = calc::today(), to_ = calc::today();
    bool plus_ = true;
    int years_ = 0, months_ = 0, days_n_ = 0;
    Box *diff_, *add_;
    Label *diff_text_, *days_, *result_;
    std::vector<DateField *> fields_;
};

// ============================================================ page host: the current mode's page, settling in
class Host : public Widget {
public:
    Page *page = nullptr;
    bool shown_once = false;
    Anim in{1};
    void set_page(Page *p) {
        if (page) remove(page);
        page = p;
        adopt(p);
        if (shown_once && th().motion > 0) { in.set(0); in.go(this, 1, TT::pageMs); }
        shown_once = true;
        relayout();
    }
    void arrange() override { if (page) page->place(shifted()); }
    Rect shifted() const {
        float k = in.v();
        float u = 1 - std::clamp(k, 0.f, 1.f);
        float e = 1 - u * u * u;   // OutCubic
        return {rect.x, rect.y + std::round(10 * (1 - e)), rect.w, rect.h};
    }
    void paint(Canvas &c, const Rect &dirty) override {
        if (!page) return;
        Rect r = shifted();
        if (r.y != page->rect.y) page->place(r);
        paint_children(c, dirty);
        float k = std::clamp(in.v(), 0.f, 1.f);
        float u = 1 - k, e = 1 - u * u * u;
        float opacity = .35f + .65f * e;
        if (opacity < 1) c.fill(rect, th().windowBg().with_alpha(1 - opacity));
    }
};

// ============================================================ history panel and navigation drawer
class HistRow : public Widget {
public:
    HistRow(HistItem it, std::function<void()> f) : item(std::move(it)), clicked(std::move(f)) { fixed_h = 62; }
    HistItem item;
    std::function<void()> clicked;
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == BTN_LEFT; }
    void on_click(float, float, int b) override { if (b == BTN_LEFT && clicked) clicked(); }
    void paint(Canvas &c, const Rect &) override {
        const TT &t = th();
        float o = op(), s = c.scale();
        if (hovered()) c.fill(rect, mul_alpha(t.hoverSoft(), o));
        const auto &e = expr_.get(item.expr, 12, Weight::Normal, s, rect.w - 32);
        const auto &r = res_.get(item.result, 20, Weight::SemiBold, s, rect.w - 32);
        float h = e.height() + r.height(), top = rect.y + (rect.h - h) / 2, right = rect.x + rect.w - 16;
        c.text(e, right - e.width(), std::round(top + e.ascent()), mul_alpha(t.text2(), o));
        c.text(r, right - r.width(), std::round(top + e.height() + r.ascent()), mul_alpha(t.text1(), o));
    }
private:
    Line expr_, res_;
};

class Sheet : public Overlay {   // a panel over a scrim; slides with the overlay's show motion
public:
    bool key(const KeyEvent &e) override {
        if (e.sym == XKB_KEY_Escape && e.pressed) dismiss();
        return true;   // the calculator keys do nothing while the panel is open
    }
    void position(const Rect &win) override { rect = win; }
    bool on_press(float, float, int) override { return true; }
    void on_click(float x, float y, int) override { if (!panel().contains(x, y)) dismiss(); }
    virtual Rect panel() const = 0;
    virtual void layout_panel(const Rect &p) = 0;
    void arrange() override { layout_panel(panel()); }
    float k() const { float v = std::clamp(show_anim.v(), 0.f, 1.f), u = 1 - v; return 1 - u * u * u; }
    void paint(Canvas &c, const Rect &dirty) override {
        float a = Window::paint_opacity;
        c.fill(rect, th().scrim().with_alpha(a));
        Window::paint_opacity = 1;
        Rect p = panel();
        layout_panel(p);
        paint_panel(c, p);
        paint_children(c, dirty);
        Window::paint_opacity = a;
    }
    virtual void paint_panel(Canvas &c, const Rect &p) = 0;
};

class HistPanel : public Sheet {
public:
    std::function<void(const HistItem &)> picked;
    HistPanel() {
        scroll_ = add<Scroll>();
        trash_ = add<IconButton>("trash", [this] { g.history.clear(); if (g.history_changed) g.history_changed(); }, sk::tr("기록 지우기"));
        fill();
    }
    void fill() {
        auto *col = column(0);
        for (const auto &it : g.history) col->add<HistRow>(it, [this, it] { if (picked) picked(it); dismiss(); });
        scroll_->set_content(col);
        trash_->set_enabled(!g.history.empty());
        update();
    }
    Rect panel() const override {
        float h = rect.h * .62f;
        return {rect.x, rect.y + rect.h - h * k(), rect.w, h};
    }
    void layout_panel(const Rect &p) override {
        Rect sr{p.x, p.y + 44, p.w, p.h - 44 - 48};
        if (scroll_->rect.y != sr.y || scroll_->rect.h != sr.h || scroll_->rect.w != sr.w) scroll_->place(sr);
        trash_->place({p.x + p.w - 8 - trash_->box, p.y + p.h - 8 - trash_->box, trash_->box, trash_->box});
    }
    void paint_panel(Canvas &c, const Rect &p) override {
        const TT &t = th();
        float s = c.scale();
        c.round(p, 10, t.popupBg());
        c.fill({p.x, p.y + p.h - 10, p.w, 10}, t.popupBg());
        draw_mid(c, title_.get(sk::tr("기록"), 14, Weight::SemiBold, s), p.x + 16, p.y + 14 + 9, t.text1());
        if (g.history.empty()) {
            const auto &l = empty_.get(sk::tr("아직 기록이 없어요"), 13, Weight::Normal, s);
            draw_mid(c, l, p.x + (p.w - l.width()) / 2, p.y + p.h / 2, t.text2());
        }
    }
private:
    Scroll *scroll_;
    IconButton *trash_;
    Line title_, empty_;
};

class Drawer : public Sheet {
public:
    std::function<void(const std::string &)> pick;
    explicit Drawer(const std::string &cur) {
        scroll_ = add<Scroll>();
        auto *col = column(0);
        col->pad[2] = 16;
        // the hamburger row stays at the top of the panel; only the list below it scrolls
        hr_ = row(0);
        hr_->fixed_h = 48;
        hr_->pad[3] = 6;
        auto *menu = hr_->add<IconBtn>("menu", [this] { dismiss(); });
        menu->box = 36;
        menu->icon_size = 18;
        menu->primary = true;
        menu->valign = Align::Center;
        adopt(hr_);
        auto section = [&](const std::string &text) {
            auto *b = column(0);
            b->pad[1] = 12; b->pad[3] = 12;
            b->add<SectionHeader>(text);
            col->adopt(b);
        };
        auto nav = [&](const std::string &text, const std::string &glyph, const std::string &mode) {
            auto *b = column(0);
            b->pad[1] = 6; b->pad[3] = 6;
            auto *n = b->add<NavItem>(text, glyph, [this, mode] { if (pick) pick(mode); dismiss(); });
            n->fixed_h = 36;
            n->selected = mode == cur;
            col->adopt(b);
        };
        section(sk::tr("계산기"));
        nav(sk::tr("표준"), "calculator", "standard");
        nav(sk::tr("공학용"), "function", "scientific");
        nav(sk::tr("프로그래머"), "code", "programmer");
        nav(sk::tr("날짜 계산"), "calendar-days", "date");
        section(sk::tr("변환기"));
        for (const auto &c : calc::categories()) nav(calc::cat_name(c.name), c.glyph, std::string("conv:") + c.name);
        scroll_->set_content(col);
    }
    float width() const { return std::min(rect.w - 40, 280.f); }
    Rect panel() const override {
        float w = width();
        return {rect.x - (w + 2) * (1 - k()), rect.y, w, rect.h};
    }
    void layout_panel(const Rect &p) override {
        Rect h{p.x, p.y, p.w, 48}, s{p.x, p.y + 48, p.w, p.h - 48};
        if (hr_->rect.x != h.x || hr_->rect.w != h.w) hr_->place(h);
        if (scroll_->rect.x != s.x || scroll_->rect.h != s.h || scroll_->rect.w != s.w) scroll_->place(s);
    }
    void paint_panel(Canvas &c, const Rect &p) override {
        const TT &t = th();
        c.fill(p, t.popupBg());
        c.fill({p.x + p.w - 1, p.y, 1, p.h}, t.popupRim());
    }
private:
    Scroll *scroll_;
    Box *hr_;
};

// ============================================================ window
std::string conf_path() { return sk::config_home() + "/delayos-calc.json"; }
bool valid_mode(const std::string &m) {
    if (m == "standard" || m == "scientific" || m == "programmer" || m == "date") return true;
    return m.rfind("conv:", 0) == 0 && calc::category_index(m.substr(5)) >= 0;
}
std::string json_escape(const std::string &s) {
    std::string r;
    for (char ch : s) { if (ch == '"' || ch == '\\') r += '\\'; r += ch; }
    return r;
}

class Root : public Widget {
public:
    Root() {
        menu_ = add<IconBtn>("menu", [this] { open_drawer(); }, sk::tr("탐색 열기"));
        menu_->box = 36;
        menu_->icon_size = 18;
        menu_->primary = true;
        hist_ = add<IconBtn>("history", [this] { open_history(); }, sk::tr("기록 (Ctrl+H)"));
        hist_->box = 36;
        hist_->icon_size = 17;
        hist_->primary = true;
        host_ = add<Host>();
        g.history_changed = [this] { if (panel_) panel_->fill(); };
    }
    std::string title() const {
        const std::string &m = g.mode;
        if (m.rfind("conv:", 0) == 0) return calc::cat_name(m.substr(5));
        if (m == "standard") return sk::tr("표준");
        if (m == "scientific") return sk::tr("공학용");
        if (m == "programmer") return sk::tr("프로그래머");
        return sk::tr("날짜 계산");
    }
    bool has_history() const { return g.mode == "standard" || g.mode == "scientific" || g.mode == "programmer"; }
    Page *page() const { return host_->page; }
    void set_mode(const std::string &m, bool save = true) {
        if (m == g.mode && page()) return;
        bool calc_now = page() && page()->is_calc();
        g.mode = m;
        bool sci = m == "scientific";
        if (calc_now && (m == "standard" || sci)) static_cast<CalcPage *>(page())->set_sci(sci);   // same page: cleared
        else if (m == "standard" || sci) host_->set_page(new CalcPage(sci));
        else if (m == "programmer") host_->set_page(new ProgPage);
        else if (m == "date") host_->set_page(new DatePage);
        else host_->set_page(new ConvPage(calc::category_index(m.substr(5))));
        hist_->set_visible(has_history());
        if (save) sk::write_file(conf_path(), "{\"mode\": \"" + json_escape(m) + "\"}");
        update();
    }
    void open_drawer() {
        unfocus();
        auto *d = new Drawer(g.mode);
        d->pick = [this](const std::string &m) { set_mode(m); };
        window()->push_overlay(d);
    }
    void open_history() {
        unfocus();
        if (panel_) return;
        panel_ = new HistPanel;
        panel_->picked = [this](const HistItem &it) { if (page()) page()->load(it.expr, it.result); };
        panel_->closed = [this] { panel_ = nullptr; };
        window()->push_overlay(panel_);
    }
    bool key(const KeyEvent &e) {
        if (!e.pressed) return false;
        if (e.ctrl && e.sym == XKB_KEY_h) { open_history(); return true; }
        if (e.alt && e.sym >= XKB_KEY_1 && e.sym <= XKB_KEY_4) {
            static const char *m[] = {"standard", "scientific", "programmer", "date"};
            set_mode(m[e.sym - XKB_KEY_1]);
            return true;
        }
        if (e.ctrl && e.sym == XKB_KEY_c) {
            std::string s;
            if (page() && page()->copy(s)) Wl::get().set_clipboard(s);
            return true;
        }
        if (e.ctrl || e.alt || e.super) return false;
        return page() && page()->key(e, e.utf8);
    }
    void arrange() override {
        menu_->place({rect.x + 6, rect.y + 6, 36, 36});
        hist_->place({rect.x + rect.w - 6 - 36, rect.y + 6, 36, 36});
        host_->place({rect.x, rect.y + 48, rect.w, rect.h - 48});
    }
    void paint(Canvas &c, const Rect &dirty) override {
        const TT &t = th();
        draw_mid(c, title_.get(title(), 20, Weight::SemiBold, c.scale(), rect.w - 50 - 48), rect.x + 50, rect.y + 24, t.text1());
        paint_children(c, dirty);
    }
private:
    IconBtn *menu_, *hist_;
    Host *host_;
    HistPanel *panel_ = nullptr;
    Line title_;
};

}  // namespace

int main(int argc, char **argv) {
    if (!app::init(argc, argv, nullptr)) return 1;
    // 328 x 570, kept inside a small screen (150 % on 1280x800 = 853x533 logical; 48 for the panel, 40 for the title bar)
    int avail_h = 800 - 48 - 40;
    for (auto *o : Wl::get().outputs)
        if (o->lh > 0) { avail_h = o->lh - 48 - 40; break; }
    auto *w = new Window(sk::tr("계산기"), "org.delayos.Calculator", 328, std::max(360, std::min(570, avail_h)));
    g_win = w;
    w->set_min_size(300, std::max(360, std::min(480, avail_h)));
    auto *root = new Root;
    w->set_root(root);
    std::string mode = "standard";
    std::string s = sk::read_file(conf_path());
    if (!s.empty()) {
        sk::Json j = sk::Json::parse(s);
        if (j.is_obj() && j["mode"].is_str() && valid_mode(j["mode"].s())) mode = j["mode"].s();
    }
    root->set_mode(mode, false);
    w->on_key = [root](const KeyEvent &e) { return root->key(e); };
    w->show();
    return app::run();
}
