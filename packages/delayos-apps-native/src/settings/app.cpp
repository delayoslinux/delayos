// 하는 일: DelayOS 설정 (org.delayos.Settings) C++ 판의 뼈대: 창, 왼쪽 (사용자 카드, 검색, 범주), 페이지 자리와 경로,
//          delay-settings page#row 바로가기, 한 개만 켜기, 뒷단 부르기(call)와 명령 실행(spawn).
// 부르는 곳: /usr/lib/delayos/delay-settings-native (delay-settings 가 실행해요). 페이지는 pages/*.cpp.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "core/loop.h"
#include "wl/wl.h"
#include "page.h"
#include "registry.h"
#include "sb/sbkit.h"
#include "ui/app.h"
#include "ui/edit.h"
#include "ui/theme.h"

using namespace ds;
using namespace ds::ui;

namespace ds::settings {

// ---------------------------------------------------------------- Page base
static bool in_tree(Widget *root, Widget *w) {
    if (!root) return false;
    if (root == w) return true;
    for (Widget *k : root->children()) if (in_tree(k, w)) return true;
    return false;
}
Page::~Page() = default;
Widget *Page::find_key(std::string_view k) {
    for (auto it = keys_.rbegin(); it != keys_.rend(); ++it)
        if (it->k == k && in_tree(body, it->w)) return it->w;
    return nullptr;
}
void Page::flash(Widget *w) {
    for (auto it = keys_.rbegin(); it != keys_.rend(); ++it)
        if (it->w == w) { if (it->flash) it->flash(); return; }
}
void Page::forget_keys(std::string_view prefix) {
    keys_.erase(std::remove_if(keys_.begin(), keys_.end(), [&](const Key &k) { return sk::starts(k.k, prefix); }), keys_.end());
}

static std::vector<std::pair<std::string, PageFactory>> &factories() {
    static std::vector<std::pair<std::string, PageFactory>> v;
    return v;
}
PageReg::PageReg(const char *id, PageFactory f) { factories().emplace_back(id, f); }
PageFactory page_factory(std::string_view id) {
    for (auto &[k, f] : factories()) if (k == id) return f;
    return nullptr;
}

namespace {
const char *kAppId = "org.delayos.Settings";
const char *kIconDir = "/usr/share/delayos/apps/settings/qml/glyphs/";   // nav-<category>.svg

// ---------------------------------------------------------------- a column at most max_w wide (SPage maxWidth 1000)
class Cap : public Widget {
public:
    explicit Cap(float max_w) : max_w_(max_w) {}
    Size measure(float avail_w) override {
        Widget *c = kids_.empty() ? nullptr : kids_[0];
        if (!c) return {};
        Size s = preferred(c, std::min(avail_w, max_w_));
        return {std::min(avail_w, max_w_), s.h};
    }
    void arrange() override {
        if (!kids_.empty()) kids_[0]->place({rect.x, rect.y, std::min(rect.w, max_w_), rect.h});
    }
private:
    float max_w_;
};

// ---------------------------------------------------------------- sidebar user card (SET-APP-26)
class UserCard : public Widget {
public:
    std::function<void()> clicked;
    void set(const std::string &name, const std::string &kind, const std::string &avatar) {
        name_.str = name; kind_.str = kind; avatar_ = avatar; update();
    }
    UserCard() { fixed_h = 66; name_.size = 14; name_.weight = Weight::SemiBold; kind_.size = 12; }
    uint32_t cursor_shape() const override { return 9; }   // WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110 && clicked) clicked(); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        Rect av{rect.x + 8, rect.y + (rect.h - 56) / 2, 56, 56};
        c.round(av, 28, t.dark ? Color::rgb(0x3A3A3F) : Color::rgb(0xDADDE3));
        if (!avatar_.empty() && access(avatar_.c_str(), R_OK) == 0) draw_icon(c, avatar_, av);
        else {
            std::string first = name_.str.empty() ? "?" : name_.str.substr(0, utf8_len(name_.str[0]));
            if (first.size() == 1) first[0] = char(toupper(first[0]));
            Text l; l.str = first; l.size = 21; l.weight = Weight::SemiBold;
            const TextLayout &tl = l.at(c.scale());
            c.text(tl, av.x + (56 - tl.width()) / 2, av.y + (56 - tl.height()) / 2 + tl.ascent(),
                   t.dark ? Color::rgb(0xC9CCD3) : t.text2());
        }
        float x = rect.x + 82, w = std::min(196.0f, rect.w - 82 - 8);   // narrow sidebar: stay inside the card
        const TextLayout &n = name_.at(c.scale(), w);
        const TextLayout &k = kind_.at(c.scale(), w);
        float h = n.height() + 2 + (kind_.str.empty() ? 0 : k.height());
        float y = rect.y + (rect.h - h) / 2;
        c.text(n, x, y + n.ascent(), t.text1());
        if (!kind_.str.empty()) c.text(k, x, y + n.height() + 2 + k.ascent(), t.text2());
    }
private:
    Text name_, kind_;
    std::string avatar_;
    static size_t utf8_len(char c) { unsigned u = uint8_t(c); return u < 0x80 ? 1 : u < 0xE0 ? 2 : u < 0xF0 ? 3 : 4; }
};

// ---------------------------------------------------------------- search results (SET-NAV-14..17)
class Results : public Overlay {
public:
    Widget *field = nullptr;
    // the field keeps typing while the list is open: an open overlay gets the keys first (Window::key)
    std::function<bool(const KeyEvent &)> keys;
    bool key(const KeyEvent &e) override { if (keys && keys(e)) return true; return Overlay::key(e); }
    std::vector<reg::Hit> hits;
    std::string query;
    int cur = -1, hot = -1;
    std::function<void(int)> pick;
    Size measure(float) override { return {field ? field->rect.w * 1.3f : 360, hits.empty() ? 54.f : hits.size() * 46.f + 12}; }
    void position(const Rect &win) override {
        Size s = measure(win.w);
        float y = field->rect.y + field->rect.h + 6;
        rect = {field->rect.x, y, s.w, std::min(s.h, win.h - y - 12)};
    }
    int at(float y) const { int i = int((y - rect.y - 6) / 46); return i >= 0 && i < int(hits.size()) ? i : -1; }
    void on_move(float, float y) override { int h = at(y); if (h != hot) { hot = h; update(); } }
    void on_hover(bool on) override { if (!on) { hot = -1; update(); } }
    bool on_press(float, float, int) override { return true; }
    void on_click(float, float y, int b) override { int i = at(y); if (b == 0x110 && i >= 0 && pick) pick(i); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = theme::get();
        float o = show_anim.v();
        c.round(rect.inset(-1), theme::T::rMd + 1, Color::black(t.dark ? .35f : .12f).with_alpha(o));
        c.round(rect, theme::T::rMd, t.popupBg().with_alpha(o));
        c.border(rect, theme::T::rMd, 1, t.popupRim().with_alpha(o));
        if (hits.empty()) {
            Text l; l.str = tr("결과 없음"); l.size = 13;
            const TextLayout &tl = l.at(c.scale());
            c.text(tl, rect.x + 16, rect.y + (rect.h - tl.height()) / 2 + tl.ascent(), t.text2().with_alpha(o));
            return;
        }
        c.push_clip(rect);
        for (size_t i = 0; i < hits.size(); i++) {
            Rect r{rect.x + 6, rect.y + 6 + i * 46.f, rect.w - 12, 46};
            if (int(i) == cur || int(i) == hot) c.round(r, theme::T::rSm, (int(i) == cur ? t.hoverStrong() : t.hoverSoft()).with_alpha(o));
            const reg::PageDef *p = reg::page(hits[i].page);
            Rect tile{r.x + 8, r.y + 10, 26, 26};
            c.round(tile, 8, (t.dark ? Color::rgb(0x2C2F37) : Color::rgb(0xFFFFFF)).with_alpha(o));
            std::string ic = p && *p->icon ? p->icon : "";
            if (sk::starts(ic, "g:")) draw_glyph(c, ic.substr(2), tile.x + 13, tile.y + 13, 15, (p->tint ? t.accent : t.text2()).with_alpha(o));
            else if (!ic.empty()) draw_icon(c, ic, tile.inset(4));
            else draw_icon(c, std::string(kIconDir) + "nav-" + reg::top_of(hits[i].page) + ".svg", tile.inset(4));
            // title, the matched part in the accent colour
            float x = r.x + 44, w = r.w - 52;
            std::string ttl = hits[i].title;
            size_t m = sk::lower(ttl).find(query);
            Text a, b, d;
            a.size = b.size = d.size = 13;
            if (m == std::string::npos) a.str = ttl;
            else { a.str = ttl.substr(0, m); b.str = ttl.substr(m, query.size()); d.str = ttl.substr(m + query.size()); }
            float by = r.y + 20;
            float xx = x;
            const TextLayout &la = a.at(c.scale());
            if (!a.str.empty()) { c.text(la, xx, by, t.text1().with_alpha(o)); xx += la.width(); }
            if (!b.str.empty()) { const TextLayout &lb = b.at(c.scale()); c.text(lb, xx, by, t.accent.with_alpha(o)); xx += lb.width(); }
            if (!d.str.empty()) { const TextLayout &ld = d.at(c.scale(), std::max(1.f, x + w - xx)); c.text(ld, xx, by, t.text1().with_alpha(o)); }
            Text cr; cr.str = reg::crumb(hits[i].page); cr.size = 12;
            const TextLayout &lc = cr.at(c.scale(), w);
            c.text(lc, x, r.y + 37, t.text3().with_alpha(o));
        }
        c.pop_clip();
    }
};

class SearchField : public TextField {
public:
    using TextField::TextField;
    Results *popup = nullptr;
    std::function<void(int)> pick;
    std::function<void()> clear;
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && popup && !popup->closing) {
            int n = int(popup->hits.size());
            if (e.sym == XKB_KEY_Down) { popup->cur = std::min(n - 1, popup->cur + 1); popup->update(); return true; }
            if (e.sym == XKB_KEY_Up) { popup->cur = std::max(0, popup->cur - 1); popup->update(); return true; }
            if ((e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter) && n > 0) { pick(std::max(0, popup->cur)); return true; }
        }
        if (e.pressed && e.sym == XKB_KEY_Escape && !text().empty()) { clear(); return true; }
        return TextField::on_key(e);
    }
};

// ---------------------------------------------------------------- the category list (SET-NAV-02..04)
// sidebar: 302 px in a full-size window, about 30 % of the window below that (150-200 % scale on a small screen)
class SideBox : public ui::Box {
public:
    ui::Widget *fit = nullptr;
    SideBox() : ui::Box(ui::Box::Column, 0) {}
    ui::Size measure(float avail) override {
        ui::Size s = ui::Box::measure(avail);
        s.w = std::clamp(avail * 0.3f, 200.0f, 302.0f);
        if (fit) fit->fixed_w = std::min(280.0f, s.w - 22);   // the search field keeps 280 px at full size
        return s;
    }
};

class NavBox : public Box {
public:
    NavBox() : Box(Column, 3) {}
    std::function<void(int)> step;            // -1 / +1
    std::function<void()> enter;
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Up || e.sym == XKB_KEY_Down) { step(e.sym == XKB_KEY_Down ? 1 : -1); return true; }
        if (e.sym == XKB_KEY_Right) { enter(); return true; }
        return false;
    }
};

// ---------------------------------------------------------------- the app
class App : public Ctx {
public:
    Window *win = nullptr;
    UserCard *card = nullptr;
    SearchField *search = nullptr;
    NavBox *navbox = nullptr;
    std::vector<NavItem *> navs;
    Stack *stack = nullptr;

    struct Slot {
        Page *page = nullptr;
        Box *holder = nullptr;
        Scroll *scroll = nullptr;
        uint64_t used = 0;
    };
    std::map<std::string, Slot> slots;
    std::string cur;
    size_t keep = 64;
    std::map<std::string, int> procs;
    uint64_t clock = 0;

    // ---- Ctx
    void navigate(std::string_view page, std::string_view row) override {
        reg::Target t = reg::resolve(page);
        if (!row.empty()) t.key = std::string(row);
        go(t);
    }
    void toast(const std::string &text, const std::string &icon) override {
        win->toast(text, sk::starts(icon, "g:") ? icon.substr(2) : icon);
    }
    Window *window() override { return win; }
    void call(const std::string &fn, Json args, std::function<void(const Json &)> cb) override {
        auto f = sb::find_fn(fn);
        if (!f) {
            fprintf(stderr, "[settings] %s: not ported\n", fn.c_str());
            if (cb) Loop::get().defer([cb, fn] { cb(sk::err("unknown " + fn)); });
            return;
        }
        auto res = std::make_shared<Json>();
        auto a = std::make_shared<Json>(std::move(args));
        sk::work::run([f, a, res] { *res = f(*a); },
                      [res, cb, fn] {
                          if (res->has("error")) fprintf(stderr, "[settings] %s %s\n", fn.c_str(), (*res)["error"].dump().c_str());
                          if (cb) cb(*res);
                      });
    }
    bool spawn(const std::string &id, std::vector<std::string> argv, std::function<void(std::string_view)> line,
               std::function<void(int)> done) override {
        if (busy(id)) return false;
        int pid = sk::work::spawn(argv, std::move(line), [this, id, done](int rc) { procs.erase(id); if (done) done(rc); });
        if (pid < 0) { if (done) Loop::get().defer([done] { done(127); }); return true; }
        procs[id] = pid;
        return true;
    }
    bool busy(const std::string &id) const override {
        auto it = procs.find(id);
        return it != procs.end() && sk::work::running(it->second);
    }
    void me_changed() override { load_me(); }

    // ---- build
    void build() {
        // QML: min(1091, available - 40) x min(731, available - 68), min width min(1000, available - 40); the min
        // height 520 is also kept inside a small screen (150 % on 1280x800 = 853x533 logical)
        int aw = 1280, ah = 800 - 48;
        for (auto *o : Wl::get().outputs)
            if (o->lw > 0) { aw = o->lw; ah = o->lh - 48; break; }
        win = new Window(tr("설정"), kAppId, std::min(1091, aw - 40), std::min(731, ah - 68));
        win->set_min_size(std::min(1000, aw - 40), std::min(520, ah - 68));
        auto *root = row(0);
        auto *side = root->add<SideBox>();
        side->pad[0] = 30; side->pad[1] = 3; side->pad[2] = 12; side->pad[3] = 13;
        card = side->add<UserCard>();
        card->clicked = [this] { go({"accounts", ""}); };
        side->add<Spacer>(24, 0);
        search = side->add<SearchField>(tr("설정 찾기"));
        search->halign = Align::Start;
        side->fit = search;
        search->glyph = "search";
        search->changed = [this](const std::string &q) { query(q); };
        search->pick = [this](int i) { pick(i); };
        search->clear = [this] { close_results(); search->set_text(""); };
        search->submitted = [this] { if (search->popup && !search->popup->hits.empty()) pick(std::max(0, search->popup->cur)); };
        side->add<Spacer>(11, 0);
        auto *sc = side->add<Scroll>();
        sc->stretch = 1;
        navbox = new NavBox;
        sc->set_content(navbox);
        for (auto &n : reg::nav()) {
            std::string id = n.id;
            auto *it = navbox->add<NavItem>(tr(n.label), "", [this, id] { go({id, ""}); });
            it->settings_style = true;
            it->icon = std::string(kIconDir) + "nav-" + id + ".svg";
            it->icon_size = 18;
            it->fixed_h = 37;
            navs.push_back(it);
        }
        navbox->step = [this](int d) {
            int i = sel_index();
            int j = std::clamp(i + d, 0, int(navs.size()) - 1);
            if (j != i) { go({reg::nav()[size_t(j)].id, ""}); navs[size_t(j)]->focus(); }
        };
        navbox->enter = [this] { win->focus_next(true); };
        stack = root->add<Stack>();
        stack->stretch = 1;
        win->set_root(root);
        win->on_key = [this](const KeyEvent &e) {
            // Ctrl+F: the search field (no QML equivalent; harmless) — Escape with the field empty: nothing
            if (e.pressed && e.ctrl && (e.sym == XKB_KEY_f || e.sym == XKB_KEY_F)) { win->set_focus(search, true); return true; }
            return false;
        };
        win->on_close = [] { sk::instance::release(); return true; };
        load_me();
        // memory tier (SET-APP-28): < 3.9 GB keep only 4 pages
        long pages = sysconf(_SC_PHYS_PAGES), psz = sysconf(_SC_PAGE_SIZE);
        double gb = double(pages) * double(psz) / 1e9;
        if (gb < 3.9) keep = 4;
    }

    void load_me() {
        call("accounts.me", Json::arr(), [this](const Json &r) {
            std::string name = r["name"].str(), kind = r["kind"].str(), av = r["avatar"].str();
            if (r.has("error") || name.empty()) {   // accounts backend not there: the login name
                const char *u = getenv("USER");
                name = u ? u : "?";
            }
            card->set(name, kind, av);
        });
    }

    int sel_index() const {
        std::string top = reg::top_of(cur);
        for (size_t i = 0; i < navs.size(); i++) if (reg::nav()[i].id == top) return int(i);
        return -1;
    }

    // ---- search
    void query(const std::string &q) {
        std::string s = sk::strip(q);
        if (s.empty()) { close_results(); return; }
        if (!search->popup || search->popup->closing) {
            auto *r = new Results;
            r->field = search;
            r->keys = [this](const KeyEvent &e) { return search->on_key(e); };
            r->pick = [this](int i) { pick(i); };
            r->closed = [this, r] { if (search->popup == r) search->popup = nullptr; };
            search->popup = r;
            win->push_overlay(r);
        }
        search->popup->hits = reg::search(s);
        search->popup->query = sk::lower(s);
        search->popup->cur = -1;
        search->popup->relayout();
        search->popup->update();
        win->request_layout();
    }
    void close_results() {
        if (search->popup && !search->popup->closing) search->popup->dismiss();
        search->popup = nullptr;
    }
    void pick(int i) {
        if (!search->popup || i < 0 || i >= int(search->popup->hits.size())) return;
        reg::Hit h = search->popup->hits[size_t(i)];
        close_results();
        search->set_text("");
        go({h.page, h.key});
    }

    // ---- pages
    void go(reg::Target t) {
        if (!reg::page(t.page)) t = reg::resolve(t.page);
        if (t.page == cur && !t.key.empty()) { highlight(t.key); return; }
        show(t.page);
        if (!t.key.empty()) {
            std::string k = t.key;
            Loop::get().defer([this, k] { highlight(k); });   // after the first layout of the page
        }
    }

    void show(const std::string &id) {
        if (!cur.empty() && cur != id) {
            auto it = slots.find(cur);
            if (it != slots.end()) { it->second.holder->set_visible(false); if (it->second.page) it->second.page->hidden(); }
        }
        cur = id;
        Slot &s = slots[id];
        bool fresh = !s.holder;
        if (fresh) make(id, s);
        s.used = ++clock;
        s.holder->set_visible(true);
        s.scroll->scroll_to(0, false);
        if (s.page) s.page->shown();
        int sel = sel_index();
        for (size_t i = 0; i < navs.size(); i++) navs[i]->set_selected(int(i) == sel);
        trim();
        win->request_layout();
    }

    void make(const std::string &id, Slot &s) {
        const reg::PageDef *p = reg::page(id);
        s.holder = stack->add<Box>(Box::Column, 0);
        auto *head = s.holder->add<Box>(Box::Column, 0);
        head->pad[0] = 24; head->pad[1] = 32; head->pad[2] = 24; head->pad[3] = 32;   // SPage: crumb at x 32, y 24; list from y 86
        auto *crumbs = head->add<PageTitle>();
        std::vector<std::string> path, ids = reg::chain(id);   // every level, from the top-level page (TM-28)
        for (auto &c : ids) path.push_back(reg::title(c));
        if (path.empty()) path.push_back(reg::title(id));
        crumbs->set_path(path);
        crumbs->fixed_h = 38;
        crumbs->crumb_clicked = [this, ids](int i) { if (i >= 0 && i + 1 < int(ids.size())) go({ids[size_t(i)], ""}); };
        s.scroll = s.holder->add<Scroll>();
        s.scroll->stretch = 1;
        auto *pad = new Box(Box::Column, 0);
        pad->pad[0] = 0; pad->pad[1] = 36; pad->pad[2] = 36; pad->pad[3] = 32;
        auto *cap = pad->add<Cap>(1000);
        auto *body = cap->add<Box>(Box::Column, 4);
        s.scroll->set_content(pad);
        if (PageFactory f = page_factory(id)) {
            s.page = f();
            s.page->ctx = this;
            s.page->id = id;
            s.page->body = body;
            s.page->build(body);
        } else {
            auto *l = body->add<Label>(std::string("(") + (p ? p->file : id.c_str()) + ": not ported yet)", 13);
            l->tone = Tone::Secondary;
        }
    }

    void trim() {
        while (slots.size() > keep) {
            auto old = slots.end();
            for (auto it = slots.begin(); it != slots.end(); ++it)
                if (it->first != cur && (old == slots.end() || it->second.used < old->second.used)) old = it;
            if (old == slots.end()) return;
            delete old->second.page;
            stack->remove(old->second.holder);
            slots.erase(old);
        }
    }

    void highlight(const std::string &k) {
        auto it = slots.find(cur);
        if (it == slots.end() || !it->second.page) return;
        Slot &s = it->second;
        Widget *w = s.page->find_key(k);
        if (!w) return;
        float y = w->rect.y - s.scroll->rect.y + s.scroll->offset();
        s.scroll->scroll_to(std::max(0.f, y - 80));
        s.page->flash(w);
    }

    void handle_args(const std::vector<std::string> &args) {
        std::string a;
        for (auto &x : args) if (!x.empty() && x[0] != '-') { a = x; break; }   // SET-APP-42: options ignored
        go(reg::resolve(a.empty() ? (cur.empty() ? "system" : cur) : a));
    }
};
} // namespace
} // namespace ds::settings

int main(int argc, char **argv) {
    using namespace ds::settings;
    setenv("DELAY_KCM_DIRECT", "1", 1);   // SET-APP-02: KDE modules opened from here stay KDE modules
    std::vector<std::string> args(argv + 1, argv + argc);
    if (sk::instance::forward(kAppId, args)) return 0;
    if (!ui::app::init(argc, argv, nullptr)) return 1;
    static App app;
    app.build();
    sk::instance::listen(kAppId, [](std::vector<std::string> a, std::string token) {
        app.handle_args(a);
        if (app.win) app.win->activate(token);   // SET-APP-05/09: come to the front (the caller's xdg-activation token)
    });
    app.handle_args(args);
    app.win->show();
    int rc = ui::app::run();
    sk::instance::release();
    return rc;
}
