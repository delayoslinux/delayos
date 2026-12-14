// 하는 일: 딜레이스토어 (C++/libdelayui) 의 창 — 사이드바, 위 줄(뒤로, 검색, 진행 알약), 오프라인 줄, 화면 전환, 한 개만 켜기.
// 부르는 곳: /usr/lib/delayos/delay-store-native (delay-store 시작 파일이 있으면 이걸 켜요).
#include <algorithm>
#include <cmath>
#include <map>
#include <unistd.h>
#include <malloc.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "core/loop.h"
#include "ui/app.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "uikit.h"
#include "pages2.h"

using namespace ds::store::ui;
using ds::Canvas;
using ds::Color;
using ds::Rect;

namespace {
const char *kAppId = "org.delayos.Store";
const ds::theme::T &th() { return ds::theme::get(); }

struct NavDef { View v; const char *ko, *hint, *icon; const char *run; };
const NavDef kMain[] = {
    {View::Home, "홈", "추천 앱과 게임", "go-home", nullptr},
    {View::Browse, "DelayOS 앱", "이 PC에서 바로 실행", "view-app-grid-symbolic", nullptr},
    {View::Games, "게임", "PC 게임과 실행 방식", "g:gamepad", nullptr},
    {View::Windows, "Windows 앱", ".exe 앱, 딜레이엔진으로 실행", "window-duplicate", nullptr},
    {View::Installed, "라이브러리", "설치한 앱과 업데이트", "view-list-details", nullptr},
};
const NavDef kMore[] = {
    {View::Mac, "Mac 앱", "Mac 앱 대신 쓸 앱 찾기", "g:mac", nullptr},
    {View::Linux, "리눅스 앱", "Ubuntu, Fedora용 (.deb, .rpm)", "g:terminal", nullptr},
    {View::Home, "Android 앱", "별도 앱에서 열림", "smartphone", "delay-android-apps"},
};
bool shown(const NavDef &d) {
    const auto &c = S().chosen;
    if (d.v == View::Windows) return c.windows;
    if (d.v == View::Mac) return c.mac;
    if (d.v == View::Linux) return c.linuxapps;
    if (d.run) return c.android;
    return true;
}

class NavPill : public u::Widget {
public:
    NavPill(const NavDef &d) : def(d) { t_.size = 13; hb_.size = 11; fixed_w = 196; }
    NavDef def;
    bool compact = false;      // a short window: one line per section, no hint
    bool sel() const { return !def.run && S().view == def.v; }
    u::Size measure(float) override {
        if (compact) return {196, 36.f};
        if (!def.hint) return {196, 42.f};
        // the hint wraps under the name instead of being cut off
        t_.str = T(def.ko);
        float h = t_.at(scale(), 150).height() + hb_.at(T(def.hint), 148, scale()).height() + 14;
        return {196, std::max(50.f, h)};
    }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override { if (b == 0x110) go(); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_space) { go(); return true; }
        return false;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        bool s = sel();
        float r = rect.h / 2;
        if (s) hgrad_round(c, rect, r, {{0, darker(t.accent, 1.45f)}, {1, t.accent}});
        else if (pressed()) c.round(rect, r, t.pressed());
        else if (hovered()) c.round(rect, r, t.hover());
        Color fg = s ? Color::rgb(0xFFFFFF) : t.text2();
        glyph(c, def.icon, rect.x + 16 + 8, rect.y + rect.h / 2, 16, fg);
        t_.str = T(def.ko); t_.weight = s ? ds::Weight::SemiBold : ds::Weight::Normal;
        const ds::TextLayout &tl = t_.at(c.scale(), 150);
        float x = rect.x + 16 + 16 + 12;
        if (def.hint && !compact) {
            const ds::TextBlock &hl = hb_.at(T(def.hint), 148, c.scale());
            float top = rect.y + (rect.h - tl.height() - hl.height()) / 2;
            c.text(tl, x, top + tl.ascent(), s ? Color::rgb(0xFFFFFF) : t.text1());
            hl.draw(c, x, top + tl.height(), s ? Color::white(.8f) : t.text3());
        } else c.text(tl, x, rect.y + (rect.h - tl.height()) / 2 + tl.ascent(), s ? Color::rgb(0xFFFFFF) : t.text1());
        if (focus_visible()) ds::theme::focus_ring(c, rect, r);
    }
private:
    u::Text t_;
    Block hb_;
    void go() {
        if (def.run) sk::detach({def.run});
        else S().pick(def.v);
    }
};

class Sidebar : public u::Widget {
public:
    Sidebar() { more_.size = 11; more_.weight = ds::Weight::SemiBold; foot_.size = 12; fb_.size = 12; }
    void build() {
        clear();
        mains_.clear(); mores_.clear();
        for (auto &d : kMain) if (shown(d)) mains_.push_back(add<NavPill>(d));
        for (auto &d : kMore) if (shown(d)) mores_.push_back(add<NavPill>(d));
        relayout();
    }
    void arrange() override {
        float x = rect.x + 10, y = 0;
        // the sections with their hints; when they do not fit under the header, one line each
        for (int pass = 0; pass < 2; ++pass) {
            for (auto *p : mains_) p->compact = pass == 1;
            for (auto *p : mores_) p->compact = pass == 1;
            y = rect.y + 78;
            for (auto *p : mains_) { u::Size s = p->measure(196); p->place({x, y, 196, s.h}); y += s.h + 4; }
            if (!mores_.empty()) y += 14 + 14 + 6;
            for (auto *p : mores_) { u::Size s = p->measure(196); p->place({x, y, 196, s.h}); y += s.h + 4; }
            if (y - 4 <= rect.y + rect.h - 8) break;
        }
        nav_bottom_ = y - 4;
    }
    void paint(Canvas &c, const Rect &d) override {
        const auto &t = th();
        c.round(rect, t.rXl, t.sidebar());
        c.border(rect, t.rXl, 1, t.rim());
        ds::theme::light_edge(c, rect.x, rect.y, rect.w, 1, 0);
        // the mark: the DelayOS logo on a round accent tile, then the name
        Rect tile{rect.x + 16, rect.y + 18, 40, 40};
        hgrad_round(c, tile, 20, {{0, lighter(t.accent, 1.15f)}, {1, darker(t.accent, 1.5f)}});
        glyph(c, "delayos-logo-symbolic", tile.x + 20, tile.y + 20, 24, Color::rgb(0xFFFFFF));
        name_.str = T("딜레이스토어"); name_.size = 15; name_.weight = ds::Weight::SemiBold;
        sub_.str = "DelayOS"; sub_.size = 12;
        const ds::TextLayout &nl = name_.at(c.scale()), &sl = sub_.at(c.scale());
        float top = tile.y + (40 - nl.height() - sl.height()) / 2;
        c.text(nl, tile.x + 51, top + nl.ascent(), t.text1());
        c.text(sl, tile.x + 51, top + nl.height() + sl.ascent(), t.text2());
        if (!mores_.empty()) {
            more_.str = T("다른 운영 체제의 앱");
            const ds::TextLayout &ml = more_.at(c.scale());
            c.text(ml, rect.x + 16 + 10, mores_[0]->rect.y - 6 - ml.height() + ml.ascent(), t.text3());
        }
        // a short window: the sections first, this note only when it fits under them
        foot_.str = T("Flathub, DelayOS 저장소, 제작사 공식 설치 파일에서 가져오는 앱입니다.");
        const ds::TextBlock &fb = fb_.at(foot_.str, rect.w - 20 - 28, c.scale());
        float fh = fb.height() + 26, fy = rect.y + rect.h - 10 - fh;
        if (fy >= nav_bottom_ + 10) {
            Rect fr{rect.x + 10, fy, rect.w - 20, fh};
            c.round(fr, t.rLg, t.card());
            c.border(fr, t.rLg, 1, t.rim());
            fb.draw(c, fr.x + 14, fr.y + 13, t.text2());
        }
        paint_children(c, d);
    }
private:
    std::vector<NavPill *> mains_, mores_;
    float nav_bottom_ = 0;
    u::Text name_, sub_, more_, foot_;
    Block fb_;
};

// the activity pill at the right end of the top bar
class ActivityPill : public u::Widget {
public:
    ActivityPill() { t_.size = 12; t_.weight = ds::Weight::SemiBold; }
    std::string text() const {
        int n = S().n_installs();
        return n > 0 ? T1("설치 %1개 진행 중", std::to_string(n)) : T("제거 중");
    }
    u::Size measure(float) override { t_.str = text(); return {std::ceil(t_.at(scale()).width() + 30 + 22), 40}; }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110) S().pick(View::Installed); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
        S().pick(View::Installed);
        return true;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        c.round(rect, 20, hovered() ? t.cardHover() : t.card());
        c.border(rect, 20, 1, t.accentBorder());
        // the little spinner
        float cx = rect.x + 15 + 7, cy = rect.y + rect.h / 2;
        double ph = std::fmod(double(ds::Loop::now_us() / 1000) / 900.0, 1.0) * 6.2831853;
        std::vector<ds::Pt> arc;
        for (int i = 0; i <= 10; i++) { double a = ph + i * 0.45; arc.push_back({float(cx + 6 * std::cos(a)), float(cy + 6 * std::sin(a))}); }
        c.stroke(arc, 2, t.accentText());
        t_.str = text();
        const ds::TextLayout &l = t_.at(c.scale());
        c.text(l, rect.x + 15 + 14 + 8, rect.y + (rect.h - l.height()) / 2 + l.ascent(), t.text1());
        if (focus_visible()) ds::theme::focus_ring(c, rect, 20);
        if (S().n_activity() > 0) ds::Loop::get().after(60, [this] { if (visible) update(); });
    }
private:
    u::Text t_;
};

class OfflineStrip : public u::Widget {
public:
    OfflineStrip() { fb_.size = 12; }
    std::string str;
    u::Size measure(float w) override {
        str = T("인터넷에 연결되어 있지 않아요. 저장된 목록을 보여 드리고, 설치와 업데이트는 연결한 뒤에 할 수 있어요.");
        const ds::TextBlock &b = fb_.at(str, std::max(40.f, w - 56), scale());
        return {w, b.height() + 18};
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        c.round(rect, rect.h / 2, Color{230, 168, 23, uint8_t((t.dark ? .16f : .14f) * 255)});
        glyph(c, "network-offline", rect.x + 16 + 7, rect.y + rect.h / 2, 14, t.text2());
        const ds::TextBlock &b = fb_.at(str, rect.w - 56, c.scale());
        b.draw(c, rect.x + 40, rect.y + (rect.h - b.height()) / 2, t.text2());
    }
private:
    Block fb_;
};

class ShellRoot : public u::Widget {
public:
    Sidebar *side = nullptr;
    u::Box *top = nullptr;
    u::IconButton *back = nullptr;
    u::TextField *search = nullptr;
    ActivityPill *act = nullptr;
    OfflineStrip *off = nullptr;
    Rect content{};
    u::Size measure(float w) override { return {w, 400}; }
    void arrange() override {
        side->place({rect.x + 10, rect.y + 10, 216, rect.h - 20});
        float tx = rect.x + 10 + 216 + 14, tw = rect.w - (10 + 216 + 14) - 18;
        top->place({tx, rect.y + 14, tw, 40});
        float y = rect.y + 14 + 40 + 16;
        if (off->visible) {
            u::Size s = off->measure(tw);
            off->place({tx, rect.y + 14 + 40 + 12, tw, s.h});
            y = rect.y + 14 + 40 + 12 + s.h + 14;
        }
        content = {tx, y, tw, rect.y + rect.h - y};
        for (auto *k : kids_)
            if (k != side && k != top && k != off) k->place(content);
        if (auto *w = window()) w->toast_area = content;
    }
    void paint(Canvas &c, const Rect &d) override {
        c.fill(d, th().windowBg());
        paint_children(c, d);
    }
};

struct Shell {
    u::Window *win = nullptr;
    ShellRoot *root = nullptr;
    std::map<View, Page *> pages;
    int search_timer = -1;
    Page *current = nullptr;

    Page *make(View v) {
        switch (v) {
        case View::Home: return make_home();
        case View::Browse: return make_browse();
        case View::Search: return make_search();
        case View::Installed: return make_installed();
        case View::App: return make_app();
        case View::Windows: return make_windows();
        case View::Games: return make_games();
        case View::Mac: return make_mac();
        case View::Linux: return make_linux();
        }
        return nullptr;
    }
    Page *ensure(View v) {
        auto it = pages.find(v);
        if (it != pages.end()) return it->second;
        Page *p = make(v);
        if (!p) return nullptr;
        root->adopt(p);
        p->set_visible(false);
        pages[v] = p;
        return p;
    }
    void show_view() {
        View v = S().view;
        bool fresh = !pages.count(v);
        Page *p = ensure(v);
        for (auto &kv : pages) if (kv.second != p) kv.second->set_visible(false);
        if (p) {
            bool was = p->visible;
            p->set_visible(true);
            if (!fresh && !was) p->reshow();
        }
        current = p;
        back_sync();
        S().check_net();
        root->relayout();
        root->update();
    }
    void back_sync() {
        bool cb = S().can_back();
        root->back->set_visible(cb);
        root->top->relayout();
    }
    void on_search_changed() {
        if (search_timer >= 0) ds::Loop::get().cancel(search_timer);
        search_timer = ds::Loop::get().after(250, [this] {
            search_timer = -1;
            std::string q = sk::strip(root->search->text());
            if (!q.empty()) {
                S().query = q;
                S().emit("query");
                if (S().view != View::Search) S().go(View::Search);
            } else if (S().view == View::Search) S().back();
        });
    }
};
Shell *g = nullptr;
} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (!args.empty() && args[0] == "--linux-file" && args.size() > 1 && !args[1].empty() && args[1][0] != '/') {
        char buf[4096];
        if (getcwd(buf, sizeof buf)) args[1] = std::string(buf) + "/" + args[1];
    }
    if (sk::instance::forward(kAppId, args)) return 0;
    if (!ds::ui::app::init(argc, argv, nullptr)) return 1;
    ds::ui::app::quit_on_last_window = true;

    State &st = S();
    st.load_choice();
    st.init_installer();
    pages3_init();
    auto *sh = g = new Shell();
    auto *win = sh->win = new u::Window(T("딜레이스토어"), kAppId, 1200, 820);
    st.win = win;
    win->set_min_size(780, 440);   // small enough for a 1280x800 screen at 150 % (853x533 logical)
    win->remember_size(kAppId);

    auto *root = sh->root = new ShellRoot();
    root->side = root->add<Sidebar>();
    root->top = new u::Box(u::Box::Row, 10);
    root->adopt(root->top);
    root->back = root->top->add<u::IconButton>(gn("go-previous"), [] { S().back(); }, "");
    root->back->box = 40; root->back->icon_size = 16; root->back->variant = u::Button::Subtle;
    root->back->set_visible(false);
    root->search = root->top->add<u::TextField>(T("앱, 게임 검색"));
    root->search->glyph = gn("search"); root->search->radius = 20; root->search->clearable = true;
    root->search->stretch = 1; root->search->min_h = 40; root->search->valign = u::Align::Center;
    root->search->changed = [sh](const std::string &) { sh->on_search_changed(); };
    root->act = root->top->add<ActivityPill>();
    root->act->set_visible(false);
    root->off = root->add<OfflineStrip>();
    root->off->set_visible(false);
    root->side->build();
    win->set_root(root);

    st.nav_changed = [sh] { sh->show_view(); };
    st.set_search_text = [root, sh](const std::string &t) { if (root->search->text() != t) { root->search->set_text(t); sh->on_search_changed(); } };
    st.search_text = [root] { return root->search->text(); };
    st.on_change([root, sh] {
        bool a = S().n_activity() > 0;
        if (root->act->visible != a) { root->act->set_visible(a); root->top->relayout(); }
        else if (a) root->act->relayout();
    });
    st.on_event("net", [root](const std::string &) { root->off->set_visible(S().offline); root->relayout(); });
    st.on_event("choice", [root](const std::string &) { root->side->build(); });

    win->on_close = [win]() -> bool {
        if (!S().busy_now()) return true;
        u::Dialog::open(win, T("설치 중인 앱이 있습니다"), T("창을 닫아도 설치는 끝까지 진행되고, 모두 끝나면 딜레이스토어가 저절로 종료됩니다."),
                        {T("창 닫기"), T("계속 보기")}, [win](int i) { if (i == 0) { S().close_when_idle = true; win->hide(); } }, 0, 1);
        return false;
    };
    win->on_active_changed = [](bool on) { if (on) { S().check_net(); S().load_edition(); } };
    win->on_key = [root](const ds::KeyEvent &e) -> bool {
        if (e.pressed && e.sym == XKB_KEY_Escape && root->search->has_focus() && !root->search->text().empty()) { root->search->set_text(""); return true; }
        return false;
    };

    sk::instance::listen(kAppId, [sh, win](std::vector<std::string> a, std::string token) {
        S().close_when_idle = false;
        win->show();
        S().handle_args(a);
        win->activate(token);
    });

    st.refresh_installed();
    st.check_net();
    st.load_edition();
    st.load_home();
    sh->show_view();
    win->show();
    st.handle_args(args);
    for (int ms : {4000, 12000}) ds::Loop::get().after(ms, [] { malloc_trim(0); });
    // an idle Store keeps no app index: it is read back by the next page that needs it
    {
        static std::function<void()> tick;
        tick = [] { sk::work::run([] { if (ds::store::back::release_idle(30)) malloc_trim(0); }, [] { ds::Loop::get().after(10000, [] { tick(); }); }); };
        ds::Loop::get().after(20000, [] { tick(); });
    }
    if (!st.lite() && !getenv("DELAY_STORE_NOPRE")) ds::Loop::get().after(1500, [sh] { if (!th().lite()) { sh->ensure(View::Games); sh->ensure(View::Windows); } });
    int rc = ds::ui::app::run();
    sk::instance::release();
    return rc;
}
