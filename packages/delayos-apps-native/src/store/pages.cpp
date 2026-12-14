// 하는 일: 스토어 화면 — 홈, 앱(분류), 검색, 라이브러리, 앱 정보 (main.qml 의 homePage … AppPage.qml).
// 부르는 곳: store/app.cpp 가 make_*() 로 처음 들어갈 때 만들어요.
#include "pages2.h"
#include <algorithm>
#include <cmath>
#include "core/proc.h"
#include "gfx/picture.h"
#include "ui/theme.h"
#include "uikit.h"

namespace ds::store::ui {

using ds::Canvas;
using ds::Color;
using ds::Rect;
static const ds::theme::T &th() { return ds::theme::get(); }

const char *cat_icon(const std::string &id) {
    static const std::map<std::string, const char *> m = {
        {"Browsers", "g:web"}, {"Chat", "g:chat"}, {"Media", "media-playback-start"}, {"Office", "document-edit"}, {"Creative", "insert-image"},
        {"Development", "g:terminal"}, {"Utilities", "configure"}, {"Gaming", "g:gamepad"}, {"Education", "g:lang"}, {"Hardware", "computer"},
        {"@games", "g:gamepad"}, {"@windows", "window-duplicate"}, {"popular", "starred-symbolic"}};
    auto it = m.find(id);
    return it == m.end() ? "tag" : it->second;
}
const char *cat_tone(const std::string &id) {
    static const std::map<std::string, const char *> m = {
        {"Browsers", "#2D8CD8"}, {"Chat", "#4D6BFE"}, {"Media", "#E0464E"}, {"Office", "#F07A2E"}, {"Creative", "#D9488B"},
        {"Development", "#6B5BD6"}, {"Utilities", "#7A7F8A"}, {"Gaming", "#2FA66A"}, {"Education", "#E6A817"}, {"Hardware", "#16A3B8"},
        {"@games", "#1E9E9A"}, {"@windows", "#9A5CD0"}, {"popular", "#4D6BFE"}};
    auto it = m.find(id);
    return it == m.end() ? "" : it->second;
}

static Json tab_item(const std::string &id, const std::string &label, double count = -1) {
    Json j = Json::obj({{"id", id}, {"label", label}, {"icon", cat_icon(id)}, {"tone", cat_tone(id)}});
    if (count >= 0) j.set("count", count);
    return j;
}

// ---------------------------------------------------------------- home
namespace {
class HomePage : public Page {
public:
    HomePage() {
        rebuild();
        e1_ = S().on_event("home", [this](const std::string &) { rebuild(); });
        e2_ = S().on_event("choice", [this](const std::string &) { rebuild(); });
    }
    ~HomePage() override { S().off_event(e1_); S().off_event(e2_); }
    void reshow() override { scroll_to(0, false); }
private:
    int e1_ = 0, e2_ = 0;
    void rebuild() {
        State &st = S();
        col->clear();
        auto *hero = put<Hero>();
        hero->windows = st.chosen.windows;
        if (st.home_data["icons"].is_obj()) hero->icons = st.home_data["icons"];
        put<LiteBanner>();
        put<RecommendedRow>();
        col->adopt(section_head(T("카테고리")));
        auto *tabs = put<PillTabs>();
        std::vector<Json> items;
        for (auto &c : st.home_data["categories"].items())
            if (c["id"].s() != "popular") items.push_back(tab_item(c["id"].s(), c["label"].s()));
        items.push_back(tab_item("@games", T("게임")));
        if (st.chosen.windows) items.push_back(tab_item("@windows", T("Windows 앱")));
        tabs->set_items(items);
        tabs->picked = [](const std::string &id) {
            if (id == "@games") S().go(View::Games);
            else if (id == "@windows") S().go(View::Windows);
            else { S().category = id; S().emit("category"); S().go(View::Browse); }
        };
        col->adopt(section_head(T("전 세계에서 많이 쓰는 앱"), T("Flathub, DelayOS 저장소, 제작사 공식 설치 파일에서 클릭 한 번으로"), [] {
            S().category = "popular"; S().emit("category"); S().go(View::Browse);
        }));
        if (!st.home_data["categories"].truthy()) busy();
        auto *pop = put<TileGrid>();
        pop->set_apps(st.home_data["popular"].is_arr() ? st.home_data["popular"] : Json::arr());
        for (auto &row : st.home_data["rows"].items()) {
            auto *b = new u::Box(u::Box::Column, 12);
            col->adopt(b);
            std::string id = row["id"].s();
            b->adopt(section_head(row["label"].s(), {}, [id] { S().category = id; S().emit("category"); S().go(View::Browse); }));
            auto *g = b->add<TileGrid>();
            g->set_apps(row["apps"]);
        }
        relayout();
    }
};

// ---------------------------------------------------------------- browse
class BrowsePage : public Page {
public:
    BrowsePage() {
        heading(T("DelayOS 앱"));
        tabs_ = put<PillTabs>();
        tabs_->picked = [](const std::string &id) { S().category = id; S().emit("category"); };
        busy_ = busy();
        grid_ = put<TileGrid>(true);
        fill_tabs();
        e1_ = S().on_event("category", [this](const std::string &) {
            tabs_->set_current(S().category);
            if (!visible) { apps_ = Json::arr(); grid_->set_apps(apps_); }
            load();
        });
        e2_ = S().on_event("home", [this](const std::string &) { fill_tabs(); });
        load();
    }
    ~BrowsePage() override { S().off_event(e1_); S().off_event(e2_); }
    void reshow() override {
        scroll_to(0, false);
        if (loading_) return;
        std::string c = S().category;
        if (c != loaded_) { load(); return; }
        call(alive_, [c] { return ds::store::back::category(c); }, [this, c](const Json &r) {
            if (c == S().category && r["apps"].is_arr() && !(r["apps"] == apps_)) { apps_ = r["apps"]; grid_->set_apps(apps_); }
        });
    }
private:
    Json apps_ = Json::arr();
    bool loading_ = true;
    std::string loaded_;
    PillTabs *tabs_ = nullptr;
    TileGrid *grid_ = nullptr;
    u::Widget *busy_ = nullptr;
    int e1_ = 0, e2_ = 0;
    void fill_tabs() {
        std::vector<Json> items;
        for (auto &c : S().home_data["categories"].items()) items.push_back(tab_item(c["id"].s(), c["label"].s(), c["count"].d()));
        tabs_->set_items(items);
        tabs_->set_current(S().category);
    }
    void load() {
        loading_ = true;
        busy_->set_visible(true);
        std::string c = S().category;
        call(alive_, [c] { return ds::store::back::category(c); }, [this, c](const Json &r) {
            if (c != S().category) return;
            loading_ = false; loaded_ = c;
            busy_->set_visible(false);
            if (r["apps"].is_arr() && !(r["apps"] == apps_)) { apps_ = r["apps"]; grid_->set_apps(apps_); }
            relayout();
        });
    }
};

// ---------------------------------------------------------------- search
class SearchPage : public Page {
public:
    SearchPage() {
        head_ = heading("");
        gres_ = put<GameResults>();
        gres_->count_changed = [this](int n) { set_games(n); };
        apps_lbl_ = col->add<u::Label>(T("앱"), 18, ds::Weight::SemiBold);
        apps_lbl_->set_visible(false);
        wait_ = sub_label(T("불러오는 중…"));
        none_ = sub_label(T("찾는 앱이 없습니다. 다른 이름으로 검색해 보세요."));
        none_->set_visible(false);
        grid_ = put<TileGrid>(true);
        e1_ = S().on_event("query", [this](const std::string &) { load(); });
        load();
    }
    ~SearchPage() override { S().off_event(e1_); }
    Json res_ = Json::arr();
    int games_ = 0;
    void set_games(int n) { games_ = n; sync(); }
private:
    u::Label *head_ = nullptr, *apps_lbl_ = nullptr, *wait_ = nullptr, *none_ = nullptr;
    GameResults *gres_ = nullptr;
    TileGrid *grid_ = nullptr;
    bool loading_ = true;
    int e1_ = 0;
    void sync() {
        apps_lbl_->set_visible(games_ > 0 && res_.size() > 0);
        wait_->set_visible(loading_);
        none_->set_visible(!loading_ && res_.size() == 0 && games_ == 0);
        relayout();
    }
    void load() {
        loading_ = true;
        std::string q = S().query;
        head_->set_text(T1("“%1” 검색 결과", q));
        gres_->set_query(q);
        sync();
        call(alive_, [q] { return ds::store::back::search(q); }, [this, q](const Json &r) {
            if (q != S().query) return;
            loading_ = false;
            Json v = r.is_arr() ? r : Json::arr();
            if (!(v == res_)) { res_ = v; grid_->set_apps(res_); }
            sync();
        });
    }
};

// ---------------------------------------------------------------- library
class InstRow : public u::Box {
public:
    InstRow(const Json &a, bool first) : u::Box(u::Box::Row, 14), app(a), first(first) {
        pad[1] = pad[3] = 18; min_h = 62;
        auto *ic = add<AppIconW>(a["icon"].s(), 34);
        ic->valign = u::Align::Center;
        auto *c = new u::Box(u::Box::Column, 0);
        c->stretch = 1; c->valign = u::Align::Center;
        adopt(c);
        c->add<u::Label>(a["name"].s(), 14, ds::Weight::SemiBold);
        auto *sub = c->add<u::Label>(src_short(a["source"].s(), a["pkg"].s()) + (a["dev"].truthy() ? " · " + a["dev"].s() : ""), 12);
        sub->tone = u::Tone::Secondary;
        job_ = add<u::Label>("", 12);
        job_->tone = u::Tone::Secondary; job_->fixed_w = 150; job_->valign = u::Align::Center;
        open_ = add<u::Button>(T("열기"), [a] { S().launch(a); });
        open_->glyph = gn("window-new"); open_->font_size = 12; open_->valign = u::Align::Center; open_->min_h = 30;
        rm_ = add<u::Button>(T("제거"), [a] { confirm_remove(a["name"].s().empty() ? a["id"].s() : a["name"].s(), [a] { S().remove(a); }); });
        rm_->glyph = gn("edit-delete"); rm_->font_size = 12; rm_->valign = u::Align::Center; rm_->min_h = 30;
        rm_->set_visible(a["removable"].s() != "false" && !(a["removable"].type() == Json::Bool && !a["removable"].b()));
        cid_ = S().on_change([this] { sync(); });
        sync();
    }
    ~InstRow() override { S().off_change(cid_); }
    Json app;
    bool first;
    void paint(Canvas &c, const Rect &d) override {
        const auto &t = th();
        if (hovered()) c.round(rect.inset(4), t.rSm, t.hover());
        if (!first) c.fill({rect.x + 16, rect.y, rect.w - 32, 1}, t.divider());
        Box::paint(c, d);
    }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110) S().open_app(app["id"].s()); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed || (e.sym != 0xff0d && e.sym != 0x20)) return false;
        S().open_app(app["id"].s());
        return true;
    }
private:
    u::Label *job_ = nullptr;
    u::Button *open_ = nullptr, *rm_ = nullptr;
    int cid_ = 0;
    void sync() {
        auto it = S().jobs.find(app["id"].s());
        job_->set_text(it == S().jobs.end() ? "" : it->second.text);
        rm_->set_enabled(it == S().jobs.end());
    }
};

class InstalledPage : public Page {
public:
    InstalledPage() {
        auto *top = new u::Box(u::Box::Row, 10);
        top->min_h = 44;
        col->adopt(top);
        auto *t = top->add<u::Label>(T("라이브러리"), 28, ds::Weight::SemiBold);
        t->valign = u::Align::Center; t->stretch = 1;
        upd_all_ = top->add<u::Button>("", [] { S().update_all(); });
        upd_all_->variant = u::Button::Accent; upd_all_->glyph = gn("view-refresh"); upd_all_->valign = u::Align::Center; upd_all_->font_size = 13; upd_all_->min_h = 34;
        check_ = top->add<u::Button>(T("업데이트 확인"), [this] { check_updates(); });
        check_->variant = u::Button::Ghost; check_->glyph = gn("view-refresh"); check_->valign = u::Align::Center; check_->min_h = 34;
        auto *line = new u::Box(u::Box::Row, 8);
        col->adopt(line);
        st_icon_ = line->add<u::Icon>(gn("view-refresh"), 14);
        st_icon_->valign = u::Align::Center;
        st_text_ = line->add<u::Label>("", 13);
        st_text_->tone = u::Tone::Secondary; st_text_->valign = u::Align::Center;
        count_ = col->add<u::Label>("", 18, ds::Weight::SemiBold);
        panel_ = new u::Box(u::Box::Column, 0);
        panel_->bg = th().card(); panel_->radius = th().rMd;
        col->adopt(panel_);
        cid_ = S().on_change([this] { sync(); });
        e1_ = S().on_event("finished", [this](const std::string &) {
            if (visible) { load(false); if (upd_state_ == "ok") check_updates(); }
        });
        load(false);
        sync();
    }
    ~InstalledPage() override { S().off_change(cid_); S().off_event(e1_); }
    void reshow() override { scroll_to(0, false); load(true); }
private:
    Json apps_ = Json::arr(), upd_ = Json::arr();
    std::string upd_state_ = "idle";   // idle | checking | ok | failed
    bool loading_ = true;
    u::Button *upd_all_ = nullptr, *check_ = nullptr;
    u::Icon *st_icon_ = nullptr;
    u::Label *st_text_ = nullptr, *count_ = nullptr;
    u::Box *panel_ = nullptr;
    int cid_ = 0, e1_ = 0;
    void load(bool quiet) {
        if (!quiet) loading_ = true;
        call(alive_, [] { return ds::store::back::installed_apps(); }, [this, quiet](const Json &r) {
            loading_ = false;
            if (r.is_arr() && !(r == apps_)) { apps_ = r; fill(); }
            sync();
            (void)quiet;
        });
    }
    void check_updates() {
        upd_state_ = "checking";
        sync();
        call(alive_, [] { return ds::store::back::updates(); }, [this](const Json &r) {
            upd_state_ = r.is_arr() ? "ok" : "failed";
            if (r.is_arr() && !(r == upd_)) upd_ = r;
            sync();
        });
    }
    void fill() {
        panel_->clear();
        int i = 0;
        for (auto &a : apps_.items()) panel_->adopt(new InstRow(a, i++ == 0));
        panel_->set_visible(apps_.size() > 0);
        relayout();
    }
    void sync() {
        bool has_upd = upd_.size() > 0;
        upd_all_->set_visible(has_upd);
        check_->set_visible(!has_upd);
        if (has_upd) {
            upd_all_->set_text(T("모두 업데이트 (") + std::to_string(upd_.size()) + ")");
            upd_all_->set_enabled(!S().jobs.count("__update__"));
        }
        check_->set_enabled(upd_state_ != "checking");
        std::string n = std::to_string(upd_.size());
        st_text_->set_text(loading_ ? T("불러오는 중…") : has_upd ? T1("업데이트 %1개를 사용할 수 있습니다", n)
            : upd_state_ == "idle" ? T("업데이트는 [업데이트 확인]을 누를 때만 확인합니다")
            : upd_state_ == "checking" ? T("업데이트를 확인하는 중…")
            : upd_state_ == "failed" ? T("업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요.") : T("모든 앱이 최신 상태입니다"));
        st_icon_->set(gn(has_upd ? "view-refresh" : upd_state_ == "failed" ? "network-offline" : upd_state_ == "idle" ? "view-refresh" : "g:check"));
        st_icon_->color = has_upd ? th().accentText() : upd_state_ == "ok" ? th().success() : th().text3();
        count_->set_visible(!loading_);
        count_->set_text(T1("설치된 앱 %1개", std::to_string(apps_.size())));
        relayout();
    }
};

// ---------------------------------------------------------------- app page
class FactChip : public u::Widget {
public:
    explicit FactChip(std::string t) { t_.str = std::move(t); t_.size = 12; }
    u::Size measure(float) override { return {std::ceil(t_.at(scale()).width() + 20), 24}; }
    void paint(Canvas &c, const Rect &) override {
        c.round(rect, 12, th().dark ? Color::white(.07f) : Color::black(.05f));
        const ds::TextLayout &l = t_.at(c.scale());
        c.text(l, rect.x + 10, rect.y + (rect.h - l.height()) / 2 + l.ascent(), th().text1());
    }
private:
    u::Text t_;
};

class InfoRow : public u::Widget {
public:
    InfoRow(std::string k, std::string v, bool first) : first(first) { k_.str = std::move(k); k_.size = 13; v_.str = std::move(v); v_.size = 13; fixed_h = 44; }
    bool first;
    u::Size measure(float w) override { return {w, 44}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        if (!first) c.fill({rect.x + 16, rect.y, rect.w - 32, 1}, t.divider());
        const ds::TextLayout &a = k_.at(c.scale(), 140);
        c.text(a, rect.x + 18, rect.y + (rect.h - a.height()) / 2 + a.ascent(), t.text3());
        const ds::TextLayout &b = v_.at(c.scale(), rect.w - 190);
        c.text(b, rect.x + 170, rect.y + (rect.h - b.height()) / 2 + b.ascent(), t.text1());
    }
private:
    u::Text k_, v_;
};

// the screenshots: one row, scrolled sideways
class ShotStrip : public u::Widget {
public:
    std::vector<std::string> urls;
    float off = 0;
    u::Size measure(float w) override { return {w, 280}; }
    bool clips() const override { return true; }
    bool on_scroll(float dx, float dy) override {
        float total = total_w();
        float m = std::max(0.f, total - rect.w);
        if (m <= 0) return false;
        float d = std::abs(dx) > std::abs(dy) ? dx : dy;
        off = std::clamp(off + d, 0.f, m);
        update();
        return true;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        float x = rect.x - off;
        for (auto &u0 : urls) {
            std::string p = cached_image(u0);
            ds::picture::Ptr img;
            if (!p.empty()) img = ds::picture::cached(p, c.px(rect.w), c.px(280), ds::picture::Fit::Fit, [] { S().changed(); });
            float w = 480;
            if (img && img->h() > 0) w = std::max(160.f, float(img->w()) / c.scale() * 278.f / (float(img->h()) / c.scale()));
            Rect r{x, rect.y, w, 280};
            if (r.x + r.w >= rect.x && r.x <= rect.x + rect.w) {
                c.round(r, t.rMd, t.card());
                c.border(r, t.rMd, 1, t.rim());
                if (img && img->img) {
                    float iw = float(img->w()) / c.scale(), ih = float(img->h()) / c.scale();
                    float k = std::min((w - 2) / iw, 278.f / ih);
                    c.image_scaled(img->img, {r.x + (w - iw * k) / 2, r.y + (280 - ih * k) / 2, iw * k, ih * k});
                }
            }
            x += w + 14;
        }
    }
private:
    float total_w() const {
        float w = 0;
        for (size_t i = 0; i < urls.size(); i++) w += 480 + 14;
        return w;
    }
};

class AppPage : public Page {
public:
    AppPage() {
        e1_ = S().on_event("app", [this](const std::string &id) {
            if (!visible) { a_ = Json(); src_idx_ = 0; }
            app_id_ = id;
            load();
        });
        cid_ = S().on_change([this] { sync(); });
        app_id_ = S().app_id;
        load();
    }
    ~AppPage() override { S().off_event(e1_); S().off_change(cid_); }
    void reshow() override {
        scroll_to(0, false);
        src_idx_ = 0;
        if (loading_) return;
        std::string id = app_id_;
        call(alive_, [id] { return ds::store::back::details(id); }, [this, id](const Json &r) {
            if (id != app_id_) return;
            Json v = (r.is_obj() && !r["error"].truthy()) ? r : Json();
            if (!(v == a_)) { a_ = v; build(); }
        });
    }
private:
    Json a_;
    std::string app_id_;
    bool loading_ = true;
    int src_idx_ = 0, e1_ = 0, cid_ = 0;
    ActionPill *pill_ = nullptr;
    u::Dropdown *drop_ = nullptr;
    u::Button *rm_ = nullptr;
    void load() {
        loading_ = true;
        std::string id = app_id_;
        build();
        call(alive_, [id] { return ds::store::back::details(id); }, [this, id](const Json &r) {
            if (id != app_id_) return;
            loading_ = false;
            a_ = (r.is_obj() && !r["error"].truthy()) ? r : Json();
            build();
        });
    }
    Json target() const {
        if (a_.is_obj() && src_idx_ == 1 && a_["alt"].is_obj()) {
            Json t = a_;
            t.set("source", a_["alt"]["source"]); t.set("pkg", a_["alt"]["pkg"]); t.set("pkgs", a_["alt"]["pkg"]);
            return t;
        }
        return a_;
    }
    void sync() {
        if (!a_.is_obj() || !pill_) return;
        bool inst = S().is_installed(a_), job = S().jobs.count(a_["id"].s());
        const std::string &src = a_["source"].s();
        if (drop_) drop_->set_visible(a_["alt"].is_obj() && !inst && !job && src != "engine" && src != "web");
        if (rm_) rm_->set_visible(inst && !job && a_["removable"].b(true));
        relayout();
    }
    void build() {
        col->clear();
        pill_ = nullptr; drop_ = nullptr; rm_ = nullptr;
        if (loading_) { busy(); relayout(); return; }
        if (!a_.is_obj()) { sub_label(T("이 앱을 찾지 못했습니다."), 14); relayout(); return; }
        const auto &t = th();
        Json tg = target();
        // ---- header card
        auto *head = new u::Box(u::Box::Row, 22);
        head->padding(24);
        head->bg = mixc(t.card(), t.accent, t.dark ? .14f : .08f);
        head->radius = t.rLg;
        col->adopt(head);
        auto *tile = new u::Box(u::Box::Column, 0);
        tile->fixed_w = tile->fixed_h = 112; tile->valign = u::Align::Start;
        tile->bg = t.dark ? Color::white(.06f) : Color::white(.8f); tile->radius = t.rLg;
        tile->padding(12);
        tile->add<AppIconW>(a_["icon"].s(), 88);
        head->adopt(tile);
        auto *mid = new u::Box(u::Box::Column, 5);
        mid->stretch = 1; mid->valign = u::Align::Start;
        head->adopt(mid);
        auto *nm = mid->add<u::Label>(a_["name"].s(), 28, ds::Weight::SemiBold);
        nm->wrap = true;
        if (a_["dev"].truthy()) {
            auto *dv = new u::Box(u::Box::Row, 6);
            mid->adopt(dv);
            auto *dl = dv->add<u::Label>(a_["dev"].s(), 13); dl->tone = u::Tone::Secondary;
            if (a_["verified"].truthy()) { auto *ck = dv->add<u::Icon>(gn("g:check"), 13); ck->color = t.accentText(); ck->valign = u::Align::Center; }
        }
        auto *sm = mid->add<u::Label>(a_["summary"].s(), 14);
        sm->wrap = true;
        auto *facts = mid->add<Flow>();
        facts->gap_x = 6; facts->gap_y = 6;
        std::vector<std::string> fl = {src_words(tg["source"].s(), tg["pkg"].s()), fmt_size(a_["size"].d())};
        for (auto &c : a_["catLabels"].items()) fl.push_back(c.s());
        for (auto &f : fl) if (!f.empty()) facts->add<FactChip>(f);
        auto *right = new u::Box(u::Box::Column, 10);
        right->fixed_w = 210; right->valign = u::Align::Start;
        head->adopt(right);
        pill_ = right->add<ActionPill>(tg, true);
        if (a_["alt"].is_obj()) {
            drop_ = right->add<u::Dropdown>(std::vector<std::string>{src_words(a_["source"].s(), a_["pkg"].s()), src_words(a_["alt"]["source"].s(), a_["alt"]["pkg"].s())},
                                            src_idx_, [this](int i) { src_idx_ = i; build(); });
            drop_->min_h = 32;
        }
        rm_ = right->add<u::Button>(T("제거"), [this] { Json a = a_; confirm_remove(a["name"].s().empty() ? a["id"].s() : a["name"].s(), [a] { S().remove_any(a); }); });
        rm_->variant = u::Button::Ghost; rm_->glyph = gn("edit-delete"); rm_->min_h = 32;
        if (a_["source"].s() == "engine") {
            auto *n = right->add<u::Label>(T("제작사의 공식 설치 파일을 내려받아 딜레이엔진에서 엽니다."), 11);
            n->wrap = true; n->tone = u::Tone::Secondary;
        }
        // ---- Proton note
        {
            const std::string &id = a_["id"].s();
            bool pr = id == "com.valvesoftware.Steam" || id == "net.lutris.Lutris" || id == "com.heroicgameslauncher.hgl";
            col->add<ProtonCard>(false, pr);
        }
        // ---- screenshots
        if (a_["shots"].is_arr() && a_["shots"].size() > 0) {
            auto *sh = col->add<ShotStrip>();
            for (auto &s : a_["shots"].items()) sh->urls.push_back(s.s());
        }
        // ---- description
        if (!a_["desc"].s().empty()) {
            auto *b = new u::Box(u::Box::Column, 8);
            col->adopt(b);
            b->add<u::Label>(T("소개"), 17, ds::Weight::SemiBold);
            auto *d = b->add<u::Label>(a_["desc"].s(), 13);
            d->wrap = true;
        }
        // ---- details
        auto *ib = new u::Box(u::Box::Column, 8);
        col->adopt(ib);
        ib->add<u::Label>(T("자세한 정보"), 17, ds::Weight::SemiBold);
        auto *panel = new u::Box(u::Box::Column, 0);
        panel->bg = t.card(); panel->radius = t.rMd;
        ib->adopt(panel);
        std::string srcs = src_words(a_["source"].s(), a_["pkg"].s());
        if (a_["source"].s() == "engine" && a_["url"].truthy()) {
            auto parts = sk::split(a_["url"].s(), '/');
            if (parts.size() > 2) srcs += " · " + parts[2];
        }
        std::vector<std::pair<std::string, std::string>> rows = {
            {T("출처"), srcs},
            {T("크기"), fmt_size(a_["size"].d()).empty() ? T("설치할 때 확인") : fmt_size(a_["size"].d())},
            {T("버전"), a_["version"].truthy() ? a_["version"].s() : "—"},
            {T("라이선스"), a_["license"].truthy() ? a_["license"].s() : "—"},
            {T("분류"), [&] { std::string o; for (auto &c : a_["catLabels"].items()) { if (!o.empty()) o += ", "; o += c.s(); } return o.empty() ? std::string("—") : o; }()}};
        int i = 0;
        for (auto &r : rows) panel->adopt(new InfoRow(r.first, r.second, i++ == 0));
        if (a_["home"].truthy()) {
            std::string url = a_["home"].s();
            auto *w = ib->add<u::Button>(T("웹사이트"), [url] { ds::proc::open_uri(url); });
            w->variant = u::Button::Ghost; w->glyph = gn("g:web"); w->halign = u::Align::Start;
        }
        sync();
        relayout();
    }
};
} // namespace

Page *make_home() { return new HomePage(); }
Page *make_browse() { return new BrowsePage(); }
Page *make_installed() { return new InstalledPage(); }
Page *make_app() { return new AppPage(); }
Page *make_search() { return new SearchPage(); }

} // namespace ds::store::ui
