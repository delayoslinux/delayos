// 하는 일: 스토어의 Mac 앱 화면, 리눅스 앱 화면, .deb/.rpm 설치 창 (MacPage.qml, LinuxPage.qml, LinuxFileDialog.qml).
// 부르는 곳: store/app.cpp (make_mac, make_linux, pages3_init)
#include <algorithm>
#include <cmath>
#include <regex>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "core/loop.h"
#include "core/proc.h"
#include "linuxapps.h"
#include "macback.h"
#include "pages2.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "uikit.h"

namespace ds::store::ui {

using ds::Canvas;
using ds::Color;
using ds::Rect;
static const ds::theme::T &th() { return ds::theme::get(); }

namespace {
std::string rep3(std::string s, const std::string &a, const std::string &b, const std::string &c) {
    const char *k[3] = {"%1", "%2", "%3"};
    const std::string *v[3] = {&a, &b, &c};
    for (int i = 0; i < 3; i++) { size_t p = s.find(k[i]); if (p != std::string::npos) s.replace(p, 2, *v[i]); }
    return s;
}
std::string fmt_b(double b) {
    return b >= 1073741824.0 ? sk::fmt("%.1f GB", b / 1073741824.0) : sk::fmt("%ld MB", std::max(1L, (long)std::lround(b / 1048576.0)));
}
size_t ulen(const std::string &s) { size_t n = 0; for (unsigned char ch : s) if ((ch & 0xC0) != 0x80) n++; return n; }

// a Box that reacts to the pointer (a row you can click)
class ClickBox : public u::Box {
public:
    ClickBox(Dir d, float sp) : u::Box(d, sp) {}
    std::function<void()> clicked;
    bool hover_bg = true;
    float hover_radius = 16;
    bool focusable() const override { return (bool)clicked; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return clicked && b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!clicked || !e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
        clicked();
        return true;
    }
    void paint(Canvas &c, const Rect &d) override {
        if (hover_bg && hovered() && clicked) c.round(rect, hover_radius, th().cardHover());
        Box::paint(c, d);
        if (focus_visible()) ds::theme::focus_ring(c, rect, hover_radius);
    }
};

// the install / open control of one candidate (a Mac page row) — Act in MacPage.qml
class CandAct : public u::Widget {
public:
    CandAct(Json c, bool accent, std::string label) : cand(std::move(c)), accent(accent), label(std::move(label)) { fixed_w = 150; fixed_h = 32; }
    Json cand;
    bool accent;
    std::string label;
    u::Size measure(float) override { return {150, 32}; }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
        go();
        return true;
    }
    void on_click(float, float, int b) override { if (b == 0x110) go(); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        State &st = S();
        auto j = st.jobs.find(cand["id"].s());
        bool inst = st.is_installed(cand);
        static u::Text tx;
        if (j != st.jobs.end()) {
            double f = j->second.frac > 0 ? std::min(1.0, j->second.frac) : 0;
            tx.str = f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : j->second.text;
            tx.size = 12; tx.weight = ds::Weight::Normal;
            const ds::TextLayout &l = tx.at(c.scale(), rect.w);
            float y = rect.y + (rect.h - l.height() - 7) / 2;
            c.text(l, rect.x, y + l.ascent(), t.text2());
            Rect b{rect.x, y + l.height() + 5, rect.w, 2};
            c.round(b, 1, t.dark ? Color::white(.1f) : Color::black(.08f));
            c.round({b.x, b.y, f > 0 ? float(b.w * f) : 50.f, 2}, 1, t.accent);
            return;
        }
        if (inst && cand["nogui"].truthy()) {
            tx.str = T("설치됨 · 터미널용"); tx.size = 12; tx.weight = ds::Weight::Normal;
            const ds::TextLayout &l = tx.at(c.scale());
            c.text(l, rect.x + rect.w - l.width(), rect.y + (rect.h - l.height()) / 2 + l.ascent(), t.text2());
            return;
        }
        bool acc = accent && !inst;
        Color bg = acc ? (hovered() ? lighter(t.accent, 1.06f) : t.accent) : (hovered() ? t.hoverStrong() : Color{0, 0, 0, 0});
        if (bg.a) c.round(rect, t.rSm, bg);
        if (!acc) c.border(rect, t.rSm, 1, t.rim());
        Color fg = acc ? t.textOnAccent() : t.text1();
        tx.str = inst ? T("열기") : cand["source"].s() == "aur" ? T("터미널에서 설치") : label;
        tx.size = 13; tx.weight = ds::Weight::Medium;
        const ds::TextLayout &l = tx.at(c.scale(), rect.w - 30);
        float cw = l.width() + 22, x0 = rect.x + (rect.w - cw) / 2;
        glyph(c, inst ? "window-new" : "download", x0 + 8, rect.y + rect.h / 2, 16, fg);
        c.text(l, x0 + 22, rect.y + (rect.h - l.height()) / 2 + l.ascent(), fg);
        if (focus_visible()) ds::theme::focus_ring(c, rect, t.rSm);
    }
private:
    void go() {
        State &st = S();
        if (st.jobs.count(cand["id"].s())) return;
        if (st.is_installed(cand)) { if (!cand["nogui"].truthy()) st.launch(cand); return; }
        if (cand["source"].s() == "aur") { sk::detach({"konsole", "--hold", "-e", "/usr/lib/delayos/delay-aur", cand["pkg"].s()}); return; }
        st.install(cand);
    }
};

u::Button *small_button(u::Box *to, const std::string &text, const std::string &glyph_, std::function<void()> f, u::Button::Variant v = u::Button::Default) {
    auto *b = to->add<u::Button>(text, std::move(f));
    b->variant = v; b->glyph = gn(glyph_); b->radius = th().rSm; b->font_size = 12; b->min_h = 30;
    return b;
}

// ---------------------------------------------------------------- Mac apps
class MacPage : public Page {
public:
    MacPage() {
        heading(T("Mac 앱"));
        auto *info = new u::Box(u::Box::Row, 16);
        info->padding(14, 16); info->bg = th().card(); info->radius = th().rMd;
        col->adopt(info);
        auto *ic = new u::Box(u::Box::Column, 6);
        ic->stretch = 1; ic->valign = u::Align::Center;
        info->adopt(ic);
        ic->add<u::Label>(T("Mac에서 쓰던 앱 찾기"), 14, ds::Weight::SemiBold);
        auto *d = ic->add<u::Label>(T("Mac용 앱(.dmg, .pkg, .app)은 DelayOS에서 그대로 실행되지 않습니다. 대신 같은 앱의 Linux 버전을 한 번에 설치하거나, Linux 버전이 없으면 대신 쓸 앱·Windows 버전·웹 버전을 안내합니다. 내려받은 Mac 앱 파일을 두 번 클릭해도 같은 안내가 나옵니다."), 12);
        d->wrap = true; d->tone = u::Tone::Secondary;
        auto *pick = info->add<u::Button>(T("Mac 앱 파일 확인…"), [] {
            ds::ui::portal::ChooserOptions o;
            o.title = T("Mac 앱 파일 선택");
            o.filters = {{T("Mac 앱 파일 (*.dmg *.pkg *.mpkg *.zip)"), {"*.dmg", "*.pkg", "*.mpkg", "*.zip"}}, {T("모든 파일 (*)"), {"*"}}};
            const char *h = getenv("HOME");
            o.current_folder = std::string(h ? h : "") + "/Downloads";
            ds::ui::portal::choose_file(o, [](std::vector<std::string> f) { if (!f.empty()) sk::detach({"delay-macapps", f[0]}); });
        });
        pick->glyph = gn("document-open"); pick->radius = th().rSm; pick->valign = u::Align::Center; pick->min_h = 32; pick->min_w = 170;
        filter_ = put<u::TextField>(T("Mac 앱 이름으로 찾기 (예: Photoshop, 카카오톡)"));
        filter_->radius = th().rSm; filter_->min_h = 34;
        filter_->changed = [this](const std::string &t) { filter_text_ = sk::lower(sk::strip(t)); apply_filter(); };
        wait_ = busy();
        list_ = put<u::Box>(u::Box::Column, 12);
        none_ = sub_label(T("목록에 없는 앱입니다. 위의 검색창에서 같은 이름으로 딜레이스토어 전체를 검색해 보세요. Linux 버전이 있는 앱이 많습니다."));
        none_->set_visible(false);
        foot_ = sub_label("", 12);
        foot_->tone = u::Tone::Muted; foot_->set_visible(false);
        e1_ = S().on_event("finished", [this](const std::string &) { /* installed state is read at paint */ });
        load();
    }
    ~MacPage() override { S().off_event(e1_); }
    void reshow() override { scroll_to(0, false); filter_->set_text(""); filter_text_.clear(); open_.clear(); load(); }
private:
    struct Row { Json a; u::Box *card = nullptr; u::Box *cat = nullptr; u::Box *extra = nullptr; };
    std::vector<Row> rows_;
    Json d_;
    std::string filter_text_, open_;
    u::TextField *filter_ = nullptr;
    u::Widget *wait_ = nullptr;
    u::Box *list_ = nullptr;
    u::Label *none_ = nullptr, *foot_ = nullptr;
    int e1_ = 0;

    void load() {
        call(alive_, [] { return ds::store::macback::store_view(); }, [this](const Json &r) {
            if (r["cats"].is_arr() && !(r == d_)) { d_ = r; build(); }
            wait_->set_visible(!d_.is_obj());
            relayout();
        });
    }
    bool match(const Json &a) const {
        if (filter_text_.empty()) return true;
        if (sk::contains(sk::lower(a["name"].s()), filter_text_)) return true;
        for (auto *l : {&a["linux"], &a["alt"]})
            for (auto &c : l->items()) if (sk::contains(sk::lower(c["name"].s()), filter_text_)) return true;
        return false;
    }
    static Json primary(const Json &a) { return a["linux"].size() ? a["linux"][(size_t)0] : a["alt"].size() ? a["alt"][(size_t)0] : Json(); }
    static std::string src_name(const Json &c) {
        return c["source"].s() == "flathub" ? "Flathub" : c["source"].s() == "aur" ? "AUR" : T("DelayOS 저장소");
    }
    static std::string summary(const Json &a) {
        const std::string &v = a["verdict"].s();
        if (v == "linux") return T("Linux 버전 있음 · ") + src_name(a["linux"][(size_t)0]);
        if (v == "builtin") return T("DelayOS 기본 기능");
        if (v == "link") return T("제작사가 Linux 버전 제공");
        if (v == "alt") { std::string o; for (auto &c : a["alt"].items()) { if (!o.empty()) o += ", "; o += c["name"].s(); } return T("Linux 버전 없음 · 대신 쓸 앱: ") + o; }
        if (v == "win") return T("Linux 버전 없음 · Windows 버전으로 실행");
        if (v == "web") return T("Linux 버전 없음 · 웹 버전 사용");
        return T("macOS 전용");
    }
    void apply_filter() {
        bool any = false;
        std::set<u::Box *> cats_shown;
        for (auto &r : rows_) {
            bool m = match(r.a);
            r.card->set_visible(m);
            if (m) { any = true; cats_shown.insert(r.cat); }
        }
        for (auto &r : rows_) r.cat->set_visible(cats_shown.count(r.cat) > 0 || filter_text_.empty());
        none_->set_visible(d_.is_obj() && !filter_text_.empty() && !any);
        relayout();
    }
    void build() {
        list_->clear();
        rows_.clear();
        for (auto &c : d_["cats"].items()) {
            auto *cb = new u::Box(u::Box::Column, 6);
            list_->adopt(cb);
            auto *h = cb->add<u::Label>(c["label"].s(), 17, ds::Weight::SemiBold);
            h->tone = u::Tone::Primary;
            for (auto &a : c["apps"].items()) {
                Row r; r.a = a; r.cat = cb;
                r.card = new u::Box(u::Box::Column, 0);
                r.card->bg = th().card(); r.card->radius = th().rMd;
                cb->adopt(r.card);
                fill_row(r);
                rows_.push_back(r);
            }
        }
        foot_->set_visible(true);
        foot_->set_text(T1("앱 %1개 · macOS 자체를 가상 머신으로 실행하는 기능은 Apple 사용권 계약상 Apple 하드웨어에서만 허용되므로 DelayOS는 제공하지 않습니다. 명령줄 Mac 프로그램은 실험적인 Darling(AUR darling-bin)으로 시도할 수 있습니다.", std::to_string(d_["count"].i())));
        apply_filter();
    }
    void fill_row(Row &r) {
        const Json &a = r.a;
        r.card->clear();
        bool expanded = open_ == a["name"].s();
        Json p = primary(a);
        auto *head = new ClickBox(u::Box::Row, 14);
        head->padding(0, 14); head->min_h = 64;
        head->hover_bg = !expanded;
        head->clicked = [this, &r] { };   // replaced below (needs the row index)
        std::string nm = a["name"].s();
        head->clicked = [this, nm] { open_ = open_ == nm ? "" : nm; for (auto &x : rows_) fill_row(x); relayout(); };
        r.card->adopt(head);
        if (p.is_obj()) { auto *ic = head->add<AppIconW>(p["icon"].s(), 36); ic->valign = u::Align::Center; }
        else {
            struct Tile : u::Widget { std::string g; u::Size measure(float) override { return {36, 36}; }
                void paint(Canvas &c, const Rect &) override { const auto &t = th(); c.round(rect, t.rSm, t.dark ? Color::white(.07f) : Color::black(.05f)); glyph(c, g, rect.x + 18, rect.y + 18, 18, t.text2()); } };
            auto *tl = new Tile();
            const std::string &v = a["verdict"].s();
            tl->g = v == "builtin" ? "g:check" : v == "win" ? "window-duplicate" : v == "none" ? "g:cross" : "g:web";
            tl->valign = u::Align::Center;
            head->adopt(tl);
        }
        auto *tc = new u::Box(u::Box::Column, 0);
        tc->stretch = 1; tc->valign = u::Align::Center;
        head->adopt(tc);
        tc->add<u::Label>(nm, 14, ds::Weight::SemiBold);
        auto *sl = tc->add<u::Label>(summary(a), 12);
        sl->tone = u::Tone::Secondary;
        // the action at the right
        auto *act = new u::Box(u::Box::Row, 0);
        act->fixed_w = 150; act->valign = u::Align::Center;
        head->adopt(act);
        const std::string &v = a["verdict"].s();
        if (p.is_obj()) {
            std::string label = (v != "linux" && ulen(p["name"].s()) <= 12) ? T1("%1 설치", p["name"].s()) : T("설치");
            act->add<CandAct>(p, v == "linux", label);
        } else if (v == "builtin" && a["builtin"]["label"].truthy()) {
            Json argv = a["builtin"]["argv"];
            auto *b = small_button(act, a["builtin"]["label"].s(), "", [argv] { std::vector<std::string> v2; for (auto &x : argv.items()) v2.push_back(x.s()); sk::detach(v2); });
            b->min_h = 32; b->fixed_w = 150;
        } else if (v == "builtin") {
            auto *l = act->add<u::Label>(T("기본 기능"), 12);
            l->tone = u::Tone::Secondary; l->text_align = u::Align::End; l->stretch = 1;
        } else if (v == "link" || v == "win" || v == "web") {
            std::string url = v == "link" ? a["link"].s() : v == "win" ? a["win"].s() : a["web"].s();
            auto *b = small_button(act, v == "link" ? T("공식 페이지") : v == "win" ? T("Windows 버전") : T("웹 버전 열기"), v == "win" ? "download" : "g:web",
                                   [url] { ds::proc::open_uri(url); });
            b->min_h = 32; b->fixed_w = 150;
        }
        if (!expanded) return;
        // ---- the expanded part
        auto *ex = new u::Box(u::Box::Column, 8);
        ex->pad[3] = 62; ex->pad[1] = 16; ex->pad[2] = 14;
        r.card->adopt(ex);
        std::string note = a["note"].truthy() ? a["note"].s() : (v == "linux" ? T("Mac용 파일 대신 Linux 버전을 설치하세요. 계정과 동기화된 자료는 로그인하면 그대로 쓸 수 있습니다.") : "");
        if (!note.empty()) { auto *n = ex->add<u::Label>(note, 12); n->wrap = true; n->tone = u::Tone::Secondary; }
        std::vector<Json> others;
        for (auto *l : {&a["linux"], &a["alt"]})
            for (auto &c : l->items()) if (!p.is_obj() || c["pkg"].s() != p["pkg"].s()) others.push_back(c);
        for (auto &c : others) {
            auto *row = new u::Box(u::Box::Row, 10);
            row->min_h = 36;
            ex->adopt(row);
            row->add<AppIconW>(c["icon"].s(), 24)->valign = u::Align::Center;
            auto *l = row->add<u::Label>(c["name"].s() + "  ·  " + src_name(c), 13);
            l->stretch = 1; l->valign = u::Align::Center;
            row->add<CandAct>(c, false, T("설치"))->valign = u::Align::Center;
        }
        auto *btns = new u::Box(u::Box::Row, 8);
        ex->adopt(btns);
        if (a["link"].truthy() && p.is_obj()) { std::string u0 = a["link"].s(); small_button(btns, T("공식 다운로드 페이지"), "g:web", [u0] { ds::proc::open_uri(u0); }); }
        if (a["win"].truthy() && (p.is_obj() || v != "win")) { std::string u0 = a["win"].s(); small_button(btns, T("Windows 버전 내려받기"), "download", [u0] { ds::proc::open_uri(u0); }); }
        if (a["web"].truthy() && (p.is_obj() || v != "web")) { std::string u0 = a["web"].s(); small_button(btns, T("웹 버전 열기"), "g:web", [u0] { ds::proc::open_uri(u0); }); }
        if (p.is_obj() && v == "builtin" && a["builtin"]["label"].truthy()) {
            Json argv = a["builtin"]["argv"];
            small_button(btns, a["builtin"]["label"].s(), "", [argv] { std::vector<std::string> v2; for (auto &x : argv.items()) v2.push_back(x.s()); sk::detach(v2); });
        }
        if (a["win"].truthy()) {
            auto *w = ex->add<u::Label>(T("Windows용 설치 파일(.exe)을 내려받아 두 번 클릭하면 딜레이엔진에서 실행됩니다. 모든 프로그램이 동작하는 것은 아닙니다."), 12);
            w->wrap = true; w->tone = u::Tone::Muted;
        }
    }
};

// ---------------------------------------------------------------- Linux apps
class PkgRow;
class LinuxPage;

struct LxJob { std::string kind, text, last; double frac = 0; };

class LinuxPage : public Page {
public:
    LinuxPage();
    ~LinuxPage() override { S().off_event(e1_); S().off_change(cid_); if (timer_ >= 0) ds::Loop::get().cancel(timer_); }
    void reshow() override { scroll_to(0, false); filter_->set_text(""); found_ = Json::arr(); q_.clear(); load(false); }
    // PkgRow access
    std::map<std::string, LxJob> jobs;
    std::string distro = "debian";
    Json st;
    Json mine() const;
    std::string label() const;
    bool tools() const { return !st.is_obj() || st["tools"].truthy(); }
    void run(const std::string &kind, const std::string &pkg);
    void open_app(const Json &a);
    std::string key(const std::string &pkg) const { return distro + ":" + pkg; }
private:
    Json cat_ = Json::arr(), found_ = Json::arr(), usage_;
    std::string q_;
    bool searching_ = false;
    int e1_ = 0, cid_ = 0, timer_ = -1;
    u::Box *sup_ = nullptr, *dyn_ = nullptr;
    u::Label *sup_title_ = nullptr, *sup_text_ = nullptr, *sup_prog_ = nullptr;
    u::ProgressBar *sup_bar_ = nullptr;
    u::Button *sup_btn_ = nullptr;
    PillTabs *tabs_ = nullptr;
    u::TextField *filter_ = nullptr;
    std::vector<PkgRow *> rows_;
    bool adv_open_ = false;
    friend class PkgRow;
    void load(bool keep_usage);
    void pick(const std::string &id);
    void sync_support();
    void fill_tabs();
    void rebuild();
    void refresh_rows();
    void install_support();
    void on_query();
};

class PkgRow : public u::Box {
public:
    PkgRow(LinuxPage *pg, Json a) : u::Box(u::Box::Row, 12), page(pg), app(std::move(a)) {
        padding(0, 14); min_h = 64; bg = th().card(); radius = 8;
        struct Letter : u::Widget { std::string ch; u::Text t; u::Size measure(float) override { return {36, 36}; }
            void paint(Canvas &c, const Rect &) override {
                const auto &th_ = th();
                c.round(rect, 9, th_.dark ? Color::white(.07f) : Color::black(.05f));
                t.str = ch; t.size = 16; t.weight = ds::Weight::SemiBold;
                const ds::TextLayout &l = t.at(c.scale());
                c.text(l, rect.x + (rect.w - l.width()) / 2, rect.y + (rect.h - l.height()) / 2 + l.ascent(), th_.accent);
            } };
        auto *lt = new Letter();
        std::string nm = app["name"].s();
        size_t n = 1; while (n < nm.size() && (nm[n] & 0xC0) == 0x80) n++;
        lt->ch = nm.empty() ? "?" : nm.substr(0, n);
        for (auto &ch : lt->ch) ch = (char)toupper((unsigned char)ch);
        lt->valign = u::Align::Center;
        adopt(lt);
        auto *tc = new u::Box(u::Box::Column, 0);
        tc->stretch = 1; tc->valign = u::Align::Center;
        adopt(tc);
        tc->add<u::Label>(nm, 14, ds::Weight::SemiBold);
        sub_ = tc->add<u::Label>("", 12);
        sub_->tone = u::Tone::Secondary;
        auto *act = new u::Box(u::Box::Row, 8);
        act->fixed_w = 200; act->valign = u::Align::Center;
        adopt(act);
        gap_ = act->add<u::Box>(u::Box::Row, 0); gap_->stretch = 1;     // pushes the buttons to the right edge
        prog_ = act->add<u::Label>("", 11); prog_->tone = u::Tone::Secondary; prog_->stretch = 1;
        bar_ = act->add<u::ProgressBar>(0); bar_->thickness = 2; bar_->stretch = 1;
        install_ = act->add<u::Button>(T("설치"), [this] { page->run("install", app["pkg"].s()); });
        install_->variant = u::Button::Accent; install_->glyph = gn("download"); install_->radius = 8; install_->min_h = 32; install_->min_w = 110;
        open_ = act->add<u::Button>(T("열기"), [this] { page->open_app(inst_); });
        open_->variant = u::Button::Accent; open_->glyph = gn("window-new"); open_->radius = 8; open_->min_h = 32; open_->min_w = 84;
        rm_ = act->add<u::Button>(T("제거"), [this] { confirm_remove(app["name"].s().empty() ? app["pkg"].s() : app["name"].s(), [pg = page, al = page->alive_.flag, pkg = app["pkg"].s()] { if (*al) pg->run("remove", pkg); }); });
        rm_->glyph = gn("edit-delete"); rm_->radius = 8; rm_->min_h = 32; rm_->min_w = 100;
        sync();
    }
    LinuxPage *page;
    Json app;
    void sync() {
        const std::string pkg = app["pkg"].s();
        inst_ = Json();
        const Json mine = page->mine();     // (a named copy: the temporary of a range-for would be gone before the loop body)
        for (auto &x : mine.items()) if (x["pkg"].s() == pkg) inst_ = x;
        auto j = page->jobs.find(page->key(pkg));
        bool job = j != page->jobs.end(), inst = inst_.is_obj();
        sub_->set_text(inst ? T1("설치됨 · %1용 앱", page->label()) : app["summary"].s());
        prog_->set_visible(job); bar_->set_visible(job); gap_->set_visible(!job);
        if (job) {
            prog_->set_text((j->second.frac > 0 ? std::to_string(int(std::lround(j->second.frac * 100))) + "% · " : "") + j->second.text);
            bar_->indeterminate = j->second.frac <= 0; bar_->set_value(float(j->second.frac));
        }
        install_->set_visible(!job && !inst);
        install_->set_enabled(page->tools());
        open_->set_visible(!job && inst && inst_["files"].is_arr() && inst_["files"].size() > 0);
        rm_->set_visible(!job && inst);
    }
private:
    Json inst_;
    u::Label *sub_ = nullptr, *prog_ = nullptr;
    u::Box *gap_ = nullptr;
    u::ProgressBar *bar_ = nullptr;
    u::Button *install_ = nullptr, *open_ = nullptr, *rm_ = nullptr;
};

LinuxPage::LinuxPage() {
    heading(T("리눅스 앱"));
    auto *info = new u::Box(u::Box::Column, 6);
    info->padding(14, 16); info->bg = th().card(); info->radius = 10;
    col->adopt(info);
    info->add<u::Label>(T("Debian, Ubuntu, Fedora의 앱을 그대로"), 14, ds::Weight::SemiBold);
    auto *d = info->add<u::Label>(T("다른 Linux 시스템의 앱을 설치하면 시작 메뉴에 나타나고 다른 앱처럼 열 수 있습니다. 앱을 쓰는 동안에만 켜지고 마지막 앱을 닫으면 꺼져서 평소에는 메모리를 쓰지 않습니다. 시스템마다 처음 설치할 때는 필요한 파일을 내려받느라 1~2분 걸리고, 그 시스템의 앱을 모두 제거하면 쓰던 공간도 돌아옵니다."), 12);
    d->wrap = true; d->tone = u::Tone::Secondary;
    sup_ = new u::Box(u::Box::Column, 8);
    sup_->padding(14, 16); sup_->bg = th().card(); sup_->radius = 10;
    col->adopt(sup_);
    sup_title_ = sup_->add<u::Label>("", 14, ds::Weight::SemiBold); sup_title_->wrap = true;
    sup_text_ = sup_->add<u::Label>(T("이 화면의 앱과 .deb, .rpm 파일을 쓰려면 한 번 설치해야 합니다. 인터넷 연결이 필요합니다."), 12);
    sup_text_->wrap = true; sup_text_->tone = u::Tone::Secondary;
    sup_btn_ = sup_->add<u::Button>(T("설치 (한 번 클릭)"), [this] { install_support(); });
    sup_btn_->variant = u::Button::Accent; sup_btn_->glyph = gn("download"); sup_btn_->min_h = 34; sup_btn_->halign = u::Align::End;
    sup_prog_ = sup_->add<u::Label>("", 12); sup_prog_->tone = u::Tone::Secondary;
    sup_bar_ = sup_->add<u::ProgressBar>(0); sup_bar_->thickness = 3;
    sup_->set_visible(false);
    tabs_ = put<PillTabs>();
    tabs_->current = distro;
    tabs_->picked = [this](const std::string &id) { pick(id); };
    filter_ = put<u::TextField>(T("패키지 이름으로 찾기"));
    filter_->radius = 8; filter_->min_h = 34;
    filter_->changed = [this](const std::string &t) { q_ = sk::lower(sk::strip(t)); on_query(); };
    dyn_ = put<u::Box>(u::Box::Column, 12);
    cid_ = S().on_change([this] { sync_support(); });
    e1_ = S().on_event("finished", [this](const std::string &key) {
        if (key != "__linuxsupport__") return;
        load(false);
        if (S().last_ok) S().toast(T("Linux 앱 지원을 설치했습니다"), "g:check");
    });
    load(false);
}
Json LinuxPage::mine() const {
    for (auto &d : st["distros"].items()) if (d["id"].s() == distro) return d["apps"];
    return Json::arr();
}
std::string LinuxPage::label() const {
    for (auto &d : st["distros"].items()) if (d["id"].s() == distro) return d["label"].s();
    return "";
}
void LinuxPage::load(bool keep_usage) {
    call(alive_, [] { return ds::store::linuxapps::status(); }, [this, keep_usage](const Json &r) {
        if (r["distros"].is_arr() && !(r == st)) { st = r; fill_tabs(); }
        sync_support();
        if (!keep_usage) {
            bool any = false;
            for (auto &d : r["distros"].items()) if (d["exists"].truthy()) any = true;
            if (any) call(alive_, [] { return ds::store::linuxapps::usage(); }, [this](const Json &u) { if (u["distros"].is_arr() && !(u == usage_)) { usage_ = u; rebuild(); } });
            else if (usage_.is_obj()) { usage_ = Json(); }
        }
        rebuild();
    });
    std::string dist = distro;
    call(alive_, [dist] { return ds::store::linuxapps::catalog(dist); }, [this, dist](const Json &r) {
        if (dist == distro && r.is_arr() && !(r == cat_)) { cat_ = r; rebuild(); }
    });
}
void LinuxPage::fill_tabs() {
    std::vector<Json> items;
    for (auto &d : st["distros"].items()) items.push_back(Json::obj({{"id", d["id"]}, {"label", d["label"]}, {"count", (double)d["apps"].size()}}));
    tabs_->set_items(items);
    tabs_->set_current(distro);
    filter_->placeholder = label().empty() ? T("패키지 이름으로 찾기") : T1("%1 패키지 이름으로 찾기 (예: gimp, inkscape, geany)", label());
    filter_->update();
}
void LinuxPage::pick(const std::string &id) {
    distro = id; found_ = Json::arr(); q_.clear();
    filter_->set_text("");
    tabs_->set_current(id);
    filter_->placeholder = T1("%1 패키지 이름으로 찾기 (예: gimp, inkscape, geany)", label());
    cat_ = Json::arr();
    load(true);
    rebuild();
}
void LinuxPage::sync_support() {
    auto it = S().jobs.find("__linuxsupport__");
    bool job = it != S().jobs.end();
    bool vis = st.is_obj() && !st["tools"].truthy();
    sup_title_->set_text(job ? T("Linux 앱 지원을 설치하는 중입니다") : T("'Linux 앱 지원'이 설치되어 있지 않습니다"));
    sup_text_->set_visible(!job); sup_btn_->set_visible(!job);
    sup_prog_->set_visible(job); sup_bar_->set_visible(job);
    if (job) {
        double f = std::max(0.0, it->second.frac);
        sup_prog_->set_text(f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : T("준비하는 중…"));
        sup_bar_->indeterminate = f <= 0; sup_bar_->set_value(float(f));
    }
    if (sup_->visible != vis) { sup_->set_visible(vis); relayout(); }
    refresh_rows();
}
void LinuxPage::install_support() {
    if (S().jobs.count("__linuxsupport__")) return;
    JobState j{0, T("대기 중")};
    S().set_job("__linuxsupport__", &j);
    S().installer()->install("__linuxsupport__", "repo", "distrobox podman fuse-overlayfs");
}
void LinuxPage::refresh_rows() { for (auto *r : rows_) r->sync(); }
void LinuxPage::open_app(const Json &a) {
    if (a["files"].is_arr() && a["files"].size()) {
        std::string f = a["files"][(size_t)0].s();
        if (sk::ends(f, ".desktop")) f = f.substr(0, f.size() - 8);
        sk::detach({"gtk-launch", f});
    }
}
void LinuxPage::run(const std::string &kind, const std::string &pkg) {
    std::string k = key(pkg), dist = distro;
    jobs[k] = {kind, kind == "install" ? T("준비하는 중…") : T("제거하는 중…"), "", 0};
    S().lx_busy = true;
    refresh_rows();
    sk::work::spawn(ds::store::linuxapps::job_argv(kind, dist, pkg), [this, k](std::string_view line) {
        int pct; std::string text;
        if (ds::store::linuxapps::parse_progress(std::string(line), pct, text) && jobs.count(k)) {
            LxJob &j = jobs[k]; j.frac = pct / 100.0; j.text = text; j.last = text;
            refresh_rows();
        }
    }, [this, k, kind](int rc) {
        std::string last = jobs.count(k) ? jobs[k].last : "";
        jobs.erase(k);
        S().lx_busy = !jobs.empty();
        S().toast(rc == 0 ? (kind == "install" ? T("설치했습니다. 시작 메뉴에서 열 수 있습니다.") : T("제거했습니다")) : (last.empty() ? T("완료하지 못했습니다") : last),
                  rc == 0 ? "g:check" : "g:cross");
        load(false);
        S().quit_if_idle();
    });
}
void LinuxPage::on_query() {
    if (timer_ >= 0) ds::Loop::get().cancel(timer_);
    timer_ = ds::Loop::get().after(450, [this] {
        timer_ = -1;
        std::string t = q_;
        if (t.size() < 2) { found_ = Json::arr(); searching_ = false; rebuild(); return; }
        searching_ = true;
        rebuild();
        std::string dist = distro;
        call(alive_, [dist, t] { return ds::store::linuxapps::search(dist, t); }, [this, t](const Json &r) {
            if (t != q_) return;
            searching_ = false;
            found_ = r.is_arr() ? r : Json::arr();
            rebuild();
        });
    });
    if (q_.empty()) { found_ = Json::arr(); searching_ = false; rebuild(); }
}
void LinuxPage::rebuild() {
    dyn_->clear();
    rows_.clear();
    auto add_row = [&](u::Box *to, Json a) { auto *r = new PkgRow(this, std::move(a)); to->adopt(r); rows_.push_back(r); };
    Json m = mine();
    if (m.size() > 0 && q_.empty()) {
        auto *h = dyn_->add<u::Label>(T1("%1에서 설치한 앱", label()), 17, ds::Weight::SemiBold);
        (void)h;
        for (auto &a : m.items()) add_row(dyn_, Json::obj({{"pkg", a["pkg"]}, {"name", a["name"].truthy() ? a["name"] : a["pkg"]}, {"summary", ""}}));
    }
    dyn_->add<u::Label>(q_.empty() ? T("추천 앱") : T("검색 결과"), 17, ds::Weight::SemiBold);
    if (searching_) { auto *b = dyn_->add<u::ProgressBar>(0); b->indeterminate = true; b->fixed_w = 120; b->halign = u::Align::Start; }
    auto *lst = new u::Box(u::Box::Column, 12);
    dyn_->adopt(lst);
    const Json &src = q_.empty() ? cat_ : found_;
    for (auto &a : src.items()) {
        if (q_.empty()) { bool mineHas = false; for (auto &x : m.items()) if (x["pkg"].s() == a["pkg"].s()) mineHas = true; if (mineHas) continue; }
        add_row(lst, a);
    }
    static const std::regex ok("^[a-z0-9][a-z0-9+.\\-]*$");
    bool inFound = false;
    for (auto &f : found_.items()) if (f["pkg"].s() == q_) inFound = true;
    if (!q_.empty() && std::regex_match(q_, ok) && !inFound)
        add_row(dyn_, Json::obj({{"pkg", q_}, {"name", q_}, {"summary", T1("이 이름의 %1 패키지를 직접 설치합니다", label())}}));
    if (!q_.empty() && !searching_ && found_.size() == 0) {
        auto *l = dyn_->add<u::Label>(T("목록에서 찾지 못했습니다. 패키지 이름을 알면 위의 '직접 설치'로 설치할 수 있습니다. 인터넷에 연결되어 있지 않으면 추천 앱만 검색됩니다."), 12);
        l->wrap = true; l->tone = u::Tone::Secondary;
    }
    // ---- disk use
    if (usage_.is_obj() && usage_["distros"].is_arr() && usage_["distros"].size() > 0) {
        dyn_->add<u::Label>(T("디스크 사용량"), 17, ds::Weight::SemiBold);
        auto *card = new u::Box(u::Box::Column, 8);
        card->padding(14, 16); card->bg = th().card(); card->radius = 10;
        dyn_->adopt(card);
        for (auto &d : usage_["distros"].items()) {
            auto *r = new u::Box(u::Box::Row, 8);
            card->adopt(r);
            auto *a = r->add<u::Label>(d["label"].s(), 13, ds::Weight::SemiBold); a->stretch = 1;
            auto *b = r->add<u::Label>(fmt_b(d["total"].d()), 12); b->tone = u::Tone::Secondary;
        }
        auto *tl = card->add<u::Label>(T1("합계 %1. 한 시스템의 앱을 모두 제거하면 그 시스템이 쓰던 공간이 돌아옵니다.", fmt_b(usage_["total"].d())), 12);
        tl->wrap = true; tl->tone = u::Tone::Secondary;
    }
    // ---- advanced
    auto *adv = new u::Box(u::Box::Column, 0);
    adv->bg = th().card(); adv->radius = th().rMd;
    dyn_->adopt(adv);
    auto *hd = new ClickBox(u::Box::Row, 12);
    hd->padding(12, 16); hd->min_h = 56;
    hd->clicked = [this] { adv_open_ = !adv_open_; rebuild(); };
    adv->adopt(hd);
    hd->add<u::Icon>(gn("configure"), 18)->valign = u::Align::Center;
    auto *hc = new u::Box(u::Box::Column, 0);
    hc->stretch = 1; hd->adopt(hc);
    hc->add<u::Label>(T("고급"), 14, ds::Weight::SemiBold);
    auto *hs = hc->add<u::Label>(T("기술 정보와 문제 해결"), 12); hs->tone = u::Tone::Secondary;
    hd->add<u::Icon>(adv_open_ ? "chevron-up" : "chevron-down", 16)->valign = u::Align::Center;
    if (adv_open_) {
        auto *body = new u::Box(u::Box::Column, 8);
        body->padding(0, 16); body->pad[2] = 14;
        adv->adopt(body);
        auto lab = [&](const std::string &t) { auto *l = body->add<u::Label>(t, 12); l->wrap = true; l->tone = u::Tone::Secondary; };
        lab(T("Linux 앱 지원은 Distrobox와 Podman으로 동작합니다. 시스템마다 컨테이너가 하나씩 만들어지고(이름: delay-debian, delay-ubuntu, delay-fedora), 앱을 실행하는 동안만 켜집니다. 그 시스템의 앱을 모두 제거하면 컨테이너와 이미지도 함께 지워집니다."));
        for (auto &d : usage_["distros"].items())
            lab(d["label"].s() + ": " + rep3(T("이미지 %1 + 앱 %2 = %3"), fmt_b(d["image"].d()), fmt_b(d["container"].d()), fmt_b(d["total"].d())));
        lab(T("'저장 공간이 손상되었습니다'라고 나오면 터미널에서 'podman system reset'으로 Podman 저장소를 초기화한 뒤 앱을 다시 설치하세요. 직접 만든 컨테이너도 함께 지워집니다."));
        lab(T1("설치 기록: %1", "~/.cache/delayos/linuxapps.log"));
    }
    relayout();
}

// ---------------------------------------------------------------- .deb / .rpm dialog
class FileRow : public u::Widget {
public:
    explicit FileRow(std::string n) : name(std::move(n)) { t_.size = 13; t_.weight = ds::Weight::SemiBold; }
    std::string name;
    u::Size measure(float w) override { return {w, 48}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        c.round(rect, t.rSm, t.dark ? Color::white(.06f) : Color::black(.04f));
        glyph(c, "package", rect.x + 23, rect.y + 24, 22, t.text2());
        t_.str = name;
        const ds::TextLayout &l = t_.at(c.scale(), rect.w - 56);
        c.text(l, rect.x + 44, rect.y + (rect.h - l.height()) / 2 + l.ascent(), t.text1());
    }
private:
    u::Text t_;
};

struct FileFlow {
    std::string file, phase = "ask", status, err;
    double frac = 0;
    u::Dialog *dlg = nullptr;
    bool switching = false;
    u::Label *line = nullptr;
    u::ProgressBar *bar = nullptr;
    int eid = 0;
    std::string fname() const { size_t p = file.rfind('/'); return p == std::string::npos ? file : file.substr(p + 1); }
    bool working() const { return phase == "support" || phase == "install"; }
    void show();
    void sync();
    void start(const std::string &f);
    void install_support();
    void install_file();
    void accepted();
};
FileFlow &ff() { static FileFlow f; return f; }

void FileFlow::sync() {
    if (!dlg || !line || !bar) return;
    State &st = S();
    auto sj = st.jobs.find("__linuxsupport__");
    if (phase == "support") {
        double f = sj != st.jobs.end() ? std::max(0.0, sj->second.frac) : 0;
        line->set_text(f > 0 ? T1("Linux 앱 지원 설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : T("준비하는 중…"));
        bar->indeterminate = f <= 0; bar->set_value(float(f));
    } else {
        line->set_text((frac > 0 ? std::to_string(int(std::lround(frac * 100))) + "% · " : "") + status);
        bar->indeterminate = frac <= 0; bar->set_value(float(frac));
    }
}
void FileFlow::show() {
    u::Window *w = S().win;
    if (!w) return;
    if (dlg) { switching = true; u::Dialog *d = dlg; dlg = nullptr; line = nullptr; bar = nullptr; d->finish(-1); switching = false; }
    std::string title = phase == "need" ? T("이 파일을 열려면 'Linux 앱 지원'이 필요합니다")
        : phase == "support" ? T("Linux 앱 지원을 설치하는 중입니다")
        : phase == "install" ? T("Linux 앱을 설치하는 중입니다")
        : phase == "done" ? T("설치를 마쳤습니다")
        : phase == "failed" ? T("설치하지 못했습니다")
        : T("이 Linux 앱을 설치할까요?");
    std::string text = phase == "need" ? T("다른 Linux 시스템(Debian, Ubuntu, Fedora)용 앱을 쓰려면 이 기능이 한 번 필요합니다. 설치하면 이어서 이 앱을 설치합니다. 인터넷 연결이 필요합니다.")
        : phase == "done" ? T("설치를 마쳤습니다. 시작 메뉴에서 열 수 있습니다.")
        : phase == "failed" ? err
        : phase == "ask" ? T("처음 설치할 때는 필요한 파일을 내려받느라 몇 분 걸릴 수 있습니다.") : "";
    std::string accept = phase == "need" ? T("설치 (한 번 클릭)") : phase == "ask" ? T("설치") : T("닫기");
    std::vector<std::string> buttons;
    if (phase == "ask" || phase == "need") buttons = {T("취소"), accept}; else buttons = {accept};
    int acc = (int)buttons.size() - 1;
    auto *extra = new u::Box(u::Box::Column, 10);
    extra->add<FileRow>(fname());
    if (working()) {
        line = extra->add<u::Label>("", 12);
        line->tone = u::Tone::Secondary;
        bar = extra->add<u::ProgressBar>(0);
        bar->thickness = 3;
    }
    dlg = u::Dialog::open(w, title, text, buttons, [this, acc](int i) {
        if (switching) return;
        dlg = nullptr; line = nullptr; bar = nullptr;
        if (i == acc) accepted();
    }, acc, buttons.size() > 1 ? 0 : -1, extra);
    if (dlg) dlg->width = 460;
    sync();
}
void FileFlow::accepted() {
    if (phase == "ask") { if (S().ed["linux"].type() == Json::Bool && !S().ed["linux"].b()) { phase = "need"; show(); } else install_file(); }
    else if (phase == "need") install_support();
}
void FileFlow::install_support() {
    phase = "support";
    if (!S().jobs.count("__linuxsupport__")) {
        JobState j{0, T("대기 중")};
        S().set_job("__linuxsupport__", &j);
        S().installer()->install("__linuxsupport__", "repo", "distrobox podman fuse-overlayfs");
    }
    show();
}
void FileFlow::install_file() {
    phase = "install"; frac = 0; status = T("준비하는 중…");
    S().lx_file_busy = true;
    std::vector<std::string> argv = {"delay-linuxapp", "install-file", file};
    std::string l = sk::lower(file);
    if (!sk::ends(l, ".rpm")) argv.push_back("debian");
    sk::work::spawn(argv, [this](std::string_view line_) {
        int pct; std::string text;
        if (ds::store::linuxapps::parse_progress(std::string(line_), pct, text)) { frac = pct / 100.0; status = text; sync(); }
    }, [this](int rc) {
        S().lx_file_busy = false;
        if (rc == 0) {
            phase = "done";
            if (!dlg) S().toast(T1("%1 설치를 마쳤습니다. 시작 메뉴에서 열 수 있습니다.", fname()), "g:check");
        } else {
            err = !status.empty() && frac >= 1 ? status : T("이 앱을 설치하지 못했습니다.") + (status.empty() ? "" : " " + status);
            phase = "failed";
            if (!dlg) S().toast(T1("%1을(를) 설치하지 못했습니다", fname()), "g:cross");
        }
        if (dlg) show();
        S().quit_if_idle();
    });
    show();
}
void FileFlow::start(const std::string &f) {
    if (working()) {
        S().toast(T("다른 Linux 앱을 설치하는 중입니다. 끝난 뒤 다시 열어 주세요."), "g:cross");
        show();
        return;
    }
    file = f; err.clear(); status.clear(); frac = 0;
    phase = "ask";
    show();
    call([] { return ds::store::back::edition(); }, [this](const Json &r) {
        if (r["edition"].truthy() && !(r == S().ed)) { S().ed = r; S().emit("edition"); }
        if (phase == "ask" && r["linux"].type() == Json::Bool && !r["linux"].b()) { phase = "need"; show(); }
    });
}
} // namespace

void open_linux_file(const std::string &path) { ff().start(path); }
void pages3_init() {
    static bool done = false;
    if (done) return;
    done = true;
    S().on_event("linuxfile", [](const std::string &f) { open_linux_file(f); });
    S().on_event("finished", [](const std::string &key) {
        FileFlow &f = ff();
        if (key != "__linuxsupport__" || f.phase != "support") return;
        S().load_edition();
        if (S().last_ok) f.install_file();
        else {
            f.err = T("Linux 앱 지원을 설치하지 못했습니다.");
            f.phase = "failed";
            f.show();
        }
    });
    S().on_change([] { FileFlow &f = ff(); if (f.dlg && f.phase == "support") f.sync(); });
}

Page *make_mac() { return new MacPage(); }
Page *make_linux() { return new LinuxPage(); }

} // namespace ds::store::ui
