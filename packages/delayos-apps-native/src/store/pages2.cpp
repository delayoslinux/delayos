// 하는 일: 스토어의 게임 화면, Windows 앱 화면, 검색의 게임 줄 (GameStore / GameCard / GameArt / GamesPage / GameResults).
// 부르는 곳: store/app.cpp (make_games, make_windows), store/pages.cpp (검색 화면의 게임 줄)
#include "pages2.h"
#include <algorithm>
#include <cmath>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "core/loop.h"
#include "core/proc.h"
#include "gfx/picture.h"
#include "storegames.h"
#include "ui/theme.h"
#include "uikit.h"

namespace ds::store::ui {

using ds::Canvas;
using ds::Color;
using ds::Rect;
static const ds::theme::T &th() { return ds::theme::get(); }

// ---------------------------------------------------------------- the catalog state (GameStore.qml)
GameStore &gstore() { static GameStore g; return g; }

void GameStore::reload() {
    if (loading) { again = true; return; }
    loading = true; again = false;
    call([] { return ds::store::games::view(); }, [this](const Json &r) {
        loading = false;
        if (r["games"].is_arr() && !(r == cat)) { cat = r; S().emit("games"); }
        if (again) reload();
    });
}
void GameStore::ensure() { if (!cat.is_obj()) reload(); }
Json GameStore::game(const std::string &id) const {
    for (auto &g : cat["games"].items()) if (g["id"].s() == id) return g;
    return Json();
}
std::string GameStore::job_key(const Json &g) const {
    const Json &a = g["act"];
    const std::string &k = a["kind"].s();
    return k == "dep" ? a["dep"]["id"].s() : k == "flatpak" ? a["app"]["id"].s() : "";
}
void GameStore::open(const Json &g) {
    S().game_id = g["id"].s();
    S().emit("game", S().game_id);
    if (S().view != View::Games) S().go(View::Games);
}
void GameStore::act(const Json &g) {
    const Json &a = g["act"];
    const std::string &k = a["kind"].s();
    if (k == "run") {
        busy_id = g["id"].s();
        if (unlock >= 0) ds::Loop::get().cancel(unlock);
        unlock = ds::Loop::get().after(5000, [this] { unlock = -1; busy_id.clear(); reload(); S().changed(); });
        std::vector<std::string> argv;
        for (auto &x : a["argv"].items()) argv.push_back(x.s());
        sk::detach(argv);
        if (a["toast"].truthy()) S().toast(a["toast"].s(), "g:check");
        S().changed();
    } else if (k == "dep") {
        after[a["dep"]["id"].s()] = Json::obj({{"argv", a["argv"]}, {"name", g["nameKo"]}});
        S().install(a["dep"]);
        if (a["toast"].truthy()) S().toast(a["toast"].s(), "g:check");
    } else if (k == "flatpak") S().install(a["app"]);
    else if (k == "manual") open(g);
}
static bool g_gs_hooked = false;
void gstore_hook() {
    if (g_gs_hooked) return;
    g_gs_hooked = true;
    S().on_event("finished", [](const std::string &key) {
        GameStore &gs = gstore();
        auto it = gs.after.find(key);
        if (it != gs.after.end()) {
            Json p = it->second;
            gs.after.erase(it);
            bool ok = !S().jobs.count(key) && (S().override_.count(key) ? S().override_[key] : true);
            if (ok) { std::vector<std::string> argv; for (auto &x : p["argv"].items()) argv.push_back(x.s()); sk::detach(argv); }
        }
        if (gs.cat.is_obj()) gs.reload();
    });
}

// ---------------------------------------------------------------- GameArt
static Color tone_of(const std::string &p) { return p == "native" ? th().success() : p == "windows" ? hex_color("#9A5CD0") : hex_color("#8E8E95"); }

void draw_game_art(Canvas &c, const Json &g, const Rect &r, float radius, float logo_scale) {
    const auto &t = th();
    std::string pic = g["hero"].truthy() ? g["hero"].s() : g["cover"].truthy() ? g["cover"].s() : "";
    std::string src = !pic.empty() ? pic : g["image"].s();
    bool ready = false;
    ds::picture::Ptr img;
    std::string path = cached_image(src);
    if (!path.empty()) {
        int w = c.px(r.w), h = c.px(r.h);
        img = ds::picture::cached(path, w, h, ds::picture::Fit::Cover, [] { S().changed(); });
        ready = img && img->img;
    }
    if (ready) {
        c.image_round(img->img, r.x, r.y, radius);
    } else {
        static const std::map<std::string, std::pair<const char *, const char *>> pal = {
            {"fps", {"#E0464E", "#6B2430"}}, {"moba", {"#6B5BD6", "#2B2560"}}, {"rpg", {"#1E9E9A", "#123E44"}}, {"racing", {"#F07A2E", "#5A2A12"}},
            {"action", {"#D0583A", "#4A1E16"}}, {"sim", {"#3F8FD0", "#16324A"}}, {"indie", {"#2FA66A", "#143A26"}}, {"korea", {"#4D6BFE", "#1C2A66"}},
            {"free", {"#2D8CD8", "#123450"}}};
        std::string c0;
        static const char *pref[] = {"fps", "moba", "rpg", "action", "sim", "racing", "indie"};
        for (auto &x : g["cats"].items())
            for (auto *p : pref) if (x.s() == p) { c0 = x.s(); goto found; }
        if (g["cats"].size()) c0 = g["cats"][g["cats"].size() - 1].s();
    found:
        auto it = pal.find(c0);
        Color a = hex_color(it != pal.end() ? it->second.first : "#5A5F6B"), b = hex_color(it != pal.end() ? it->second.second : "#26282E");
        hgrad_round(c, r, radius, {{0, b}, {1, a}});
        glyph(c, "g:gamepad", r.x + 18, r.y + 18, 16, Color::white(.55f));
        static u::Text ch;
        std::string nm = g["nameKo"].s();
        size_t n = 1;
        while (n < nm.size() && (nm[n] & 0xC0) == 0x80) n++;
        ch.str = nm.substr(0, n); ch.size = std::round(r.h * 0.4f); ch.weight = ds::Weight::Bold;
        const ds::TextLayout &l = ch.at(c.scale());
        c.text(l, r.x + (r.w - l.width()) / 2, r.y + (r.h - l.height()) / 2 + l.ascent(), Color::white(.92f));
    }
    // the logo on a hero image, over a dark fade
    if (ready && g["hero"].truthy() && g["logo"].truthy()) {
        std::string lp = g["logo"].s();
        float lw = std::round(r.w * 0.5f * logo_scale), lh = std::round(r.h * 0.42f * logo_scale);
        auto li = ds::picture::cached(lp, c.px(lw), c.px(lh), ds::picture::Fit::Fit, [] { S().changed(); });
        if (li && li->img) {
            c.push_clip(r);
            float fh = r.h * 0.7f;
            for (int i = 0; i < 14; i++) {
                float f = float(i + 1) / 14;
                c.fill({r.x, r.y + r.h - fh + fh * i / 14.f, r.w, fh / 14.f + 1}, Color::black(.62f * f * f / 6.f));
            }
            c.pop_clip();
            float iw = float(li->w()) / c.scale(), ih = float(li->h()) / c.scale();
            c.image_scaled(li->img, {r.x + std::round(r.w * .05f), r.y + r.h - std::round(r.h * .08f) - ih, iw, ih});
        }
    }
    (void)t;
}

// ---------------------------------------------------------------- GameCard
GameCard::GameCard(Json g_) : game(std::move(g_)) { name_.size = 14; name_.weight = ds::Weight::SemiBold; pub_.size = 11; }
Rect GameCard::act_rect() const { return {rect.x + 14, rect.y + rect.h - 46, rect.w - 28, 32}; }

static void draw_badge(Canvas &c, float x, float y, const std::string &label, Color tone) {
    static u::Text tx;
    const auto &t = th();
    tx.str = label; tx.size = 11; tx.weight = ds::Weight::SemiBold;
    const ds::TextLayout &l = tx.at(c.scale());
    float w = l.width() + 14;
    c.round({x, y, w, 20}, t.rXs, tone.with_alpha(t.dark ? .18f : .14f));
    c.text(l, x + 7, y + (20 - l.height()) / 2 + l.ascent(), t.dark ? lighter(tone, 1.25f) : darker(tone, 1.35f));
}
static float badge_w(Canvas &c, const std::string &label) {
    static u::Text tx;
    tx.str = label; tx.size = 11; tx.weight = ds::Weight::SemiBold;
    return tx.at(c.scale()).width() + 14;
}

void draw_game_action(Canvas &c, const Rect &r, const Json &g, bool hover) {
    const auto &t = th();
    GameStore &gs = gstore();
    const Json &a = g["act"];
    std::string key = gs.job_key(g);
    auto j = key.empty() ? S().jobs.end() : S().jobs.find(key);
    static u::Text tx;
    float rad = r.h / 2;
    if (j != S().jobs.end()) {
        double f = j->second.frac > 0 ? std::min(1.0, j->second.frac) : 0;
        c.round(r, rad, t.dark ? Color::white(.06f) : Color::black(.05f));
        c.push_clip(r);
        if (f > 0) c.round({r.x, r.y, std::max(r.h, float(r.w * f)), r.h}, rad, t.accentSoft());
        c.pop_clip();
        c.border(r, rad, 1, t.accentBorder());
        std::string s = (a["kind"].s() == "dep" ? a["dep"]["name"].s() + " " : "") +
            (f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : (j->second.text.empty() ? T("대기 중") : j->second.text));
        tx.str = s; tx.size = 12; tx.weight = ds::Weight::SemiBold;
        const ds::TextLayout &l = tx.at(c.scale(), r.w - 16);
        c.text(l, r.x + (r.w - l.width()) / 2, r.y + (r.h - l.height()) / 2 + l.ascent(), t.text1());
        return;
    }
    const std::string &k = a["kind"].s();
    bool enabled = gs.busy_id.empty() && k != "none";
    bool accent = k == "run" || k == "dep" || k == "flatpak";
    float o = enabled ? 1.f : .4f;
    Color bg = accent ? (hover && enabled ? lighter(t.accent, 1.06f) : t.accent) : (hover && enabled ? t.hoverStrong() : Color{0, 0, 0, 0});
    if (bg.a) c.round(r, rad, bg.with_alpha(o));
    if (!accent) c.border(r, rad, 1, t.rim());
    Color fg = (accent ? t.textOnAccent() : t.text1()).with_alpha(o);
    tx.str = a["label"].s(); tx.size = 12; tx.weight = ds::Weight::Medium;
    const ds::TextLayout &l = tx.at(c.scale(), r.w - 16);
    std::string ic = a["icon"].s();
    float cw = l.width() + (ic.empty() ? 0 : 22);
    float x0 = r.x + (r.w - cw) / 2;
    if (!ic.empty()) { glyph(c, ic, x0 + 8, r.y + r.h / 2, 16, fg); x0 += 22; }
    c.text(l, x0, r.y + (r.h - l.height()) / 2 + l.ascent(), fg);
}

void GameCard::on_move(float x, float y) {
    bool h = act_rect().contains(x, y);
    if (h != act_hov_) { act_hov_ = h; update(); }
}
void GameCard::on_click(float x, float y, int b) {
    if (b != 0x110) return;
    GameStore &gs = gstore();
    const std::string &k = game["act"]["kind"].s();
    if (act_rect().contains(x, y) && k != "none" && gs.busy_id.empty() && !S().jobs.count(gs.job_key(game))) gs.act(game);
    else if (!act_rect().contains(x, y) || k == "none") { if (open) open(game); else gs.open(game); }
}
bool GameCard::on_key(const ds::KeyEvent &e) {
    if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
    if (open) open(game); else gstore().open(game);
    return true;
}
void GameCard::paint(Canvas &c, const Rect &) {
    const auto &t = th();
    c.round(rect, t.rMd, pressed() ? t.card2() : hovered() ? t.cardHover() : t.card());
    c.border(rect, t.rMd, 1, t.rim());
    float aw = rect.w - 12, ah = std::round(aw * 215 / 460);
    draw_game_art(c, game, {rect.x + 6, rect.y + 6, aw, ah}, t.rSm, 1.15f);
    float x = rect.x + 14, y = rect.y + 6 + ah + 10, w = rect.w - 28;
    name_.str = game["nameKo"].s();
    draw_text(c, name_, x, y, w, t.text1());
    pub_.str = game["pub"].s() + (game["free"].b() ? T(" · 무료") : "");
    draw_text(c, pub_, x, y + 20 + 3, w, t.text2());
    float bx = x, by = y + 20 + 3 + 16 + 3 + 3;
    c.push_clip({x, by, w, 20});
    auto badge = [&](const std::string &l, Color tone) { draw_badge(c, bx, by, l, tone); bx += badge_w(c, l) + 5; };
    badge(game["badge"].s(), tone_of(game["platform"].s()));
    if (S().need_proton() && game["howType"].s() == "steam") badge(T("Proton 권장"), hex_color("#E0A030"));
    if (game["verify"].type() == Json::Bool && game["verify"].b()) badge(T("확인 필요"), hex_color("#E0A030"));
    if (game["installed"].type() == Json::Bool && game["installed"].b()) badge(T("설치됨"), t.accent);
    c.pop_clip();
    draw_game_action(c, act_rect(), game, act_hov_);
    if (focus_visible()) ds::theme::focus_ring(c, rect, t.rMd);
}

// ---------------------------------------------------------------- search: games first
GameResults::GameResults() : u::Box(u::Box::Column, 10) {
    set_visible(false);
    head_ = add<u::Label>(T("게임"), 18, ds::Weight::SemiBold);
    grid_ = add<Flow>();
    grid_->cell_min = 220; grid_->cell_h = 256;
    e1_ = S().on_event("games", [this](const std::string &) { load(); });
}
GameResults::~GameResults() { S().off_event(e1_); }
void GameResults::set_query(const std::string &q) {
    if (q == query_) return;
    query_ = q;
    load();
}
void GameResults::load() {
    std::string q = query_;
    if (q.empty()) return;
    call(alive_, [q] { return ds::store::games::search(q); }, [this, q](const Json &r) {
        if (q != query_) return;
        Json v = r.is_arr() ? r : Json::arr();
        if (v == res_) return;
        res_ = v;
        grid_->clear();
        for (auto &g : v.items()) grid_->add<GameCard>(g);
        set_visible(v.size() > 0);
        if (count_changed) count_changed((int)v.size());
        relayout();
    });
}

// ---------------------------------------------------------------- the detail panel
namespace {
class Poster : public u::Widget {
public:
    explicit Poster(std::string p) : path(std::move(p)) { fixed_w = 56; fixed_h = 84; }
    std::string path;
    u::Size measure(float) override { return {56, 84}; }
    void paint(Canvas &c, const Rect &) override {
        auto im = ds::picture::cached(path, c.px(56), c.px(84), ds::picture::Fit::Cover, [] { S().changed(); });
        if (im && im->img) c.image_round(im->img, rect.x, rect.y, th().rXs);
        else c.round(rect, th().rXs, th().card());
    }
};
class ArtW : public u::Widget {
public:
    ArtW(Json g, float ratio, float radius) : game(std::move(g)), ratio(ratio), radius(radius) {}
    Json game; float ratio, radius;
    u::Size measure(float w) override { return {w, std::round(w * ratio)}; }
    void paint(Canvas &c, const Rect &) override { draw_game_art(c, game, rect, radius, 1.f); }
};
class BadgeW : public u::Widget {
public:
    BadgeW(std::string t, Color tone, bool plain = false) : text(std::move(t)), tone(tone), plain(plain) { tx.size = 12; tx.weight = plain ? ds::Weight::Normal : ds::Weight::SemiBold; }
    std::string text; Color tone; bool plain;
    u::Size measure(float) override { tx.str = text; return {std::ceil(tx.at(scale()).width() + 18), 22}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        tx.str = text;
        c.round(rect, 11, plain ? t.card() : tone.with_alpha(.18f));
        const ds::TextLayout &l = tx.at(c.scale());
        c.text(l, rect.x + 9, rect.y + (rect.h - l.height()) / 2 + l.ascent(), plain ? t.text1() : (t.dark ? lighter(tone, 1.25f) : darker(tone, 1.35f)));
    }
private:
    u::Text tx;
};
class ActionRow : public u::Widget {
public:
    explicit ActionRow(Json g) : game(std::move(g)) { fixed_h = 36; hint_.size = 12; }
    Json game;
    u::Size measure(float w) override { return {w, 36}; }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float x, float y, int b) override {
        if (b != 0x110) return;
        Rect r{rect.x, rect.y, 200, 36};
        GameStore &gs = gstore();
        if (r.contains(x, y) && gs.busy_id.empty() && !S().jobs.count(gs.job_key(game))) gs.act(game);
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        GameStore &gs = gstore();
        std::string key = gs.job_key(game);
        auto j = key.empty() ? S().jobs.end() : S().jobs.find(key);
        static u::Text tx;
        if (j == S().jobs.end()) {
            Rect r{rect.x, rect.y, 200, 36};
            bool en = gs.busy_id.empty();
            c.round(r, t.rSm, (hovered() && en ? lighter(t.accent, 1.06f) : t.accent).with_alpha(en ? 1.f : .4f));
            const Json &a = game["act"];
            tx.str = a["label"].s(); tx.size = 13; tx.weight = ds::Weight::Medium;
            const ds::TextLayout &l = tx.at(c.scale(), 180);
            std::string ic = a["icon"].s();
            float cw = l.width() + (ic.empty() ? 0 : 22), x0 = r.x + (r.w - cw) / 2;
            if (!ic.empty()) { glyph(c, ic, x0 + 8, r.y + 18, 16, t.textOnAccent()); x0 += 22; }
            c.text(l, x0, r.y + (36 - l.height()) / 2 + l.ascent(), t.textOnAccent());
            if (a["kind"].s() == "dep") {
                hint_.str = T("Steam이 없으면 먼저 설치합니다.");
                const ds::TextLayout &h = hint_.at(c.scale(), rect.w - 214);
                c.text(h, rect.x + 214, rect.y + (36 - h.height()) / 2 + h.ascent(), t.text2());
            }
        } else {
            double f = j->second.frac > 0 ? std::min(1.0, j->second.frac) : 0;
            const Json &a = game["act"];
            tx.str = (a["kind"].s() == "dep" ? a["dep"]["name"].s() + " " : "") +
                (f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : j->second.text);
            tx.size = 12; tx.weight = ds::Weight::Normal;
            const ds::TextLayout &l = tx.at(c.scale(), 260);
            c.text(l, rect.x, rect.y + 6 + l.ascent(), t.text2());
            Rect b{rect.x, rect.y + 6 + l.height() + 6, 260, 2};
            c.round(b, 1, t.dark ? Color::white(.1f) : Color::black(.08f));
            c.round({b.x, b.y, f > 0 ? float(260 * f) : 70.f, 2}, 1, t.accent);
        }
        if (focus_visible()) ds::theme::focus_ring(c, {rect.x, rect.y, 200, 36}, t.rSm);
    }
private:
    u::Text hint_;
};
class FactBox : public u::Widget {
public:
    FactBox(std::vector<std::pair<std::string, std::string>> r) : rows(std::move(r)) {}
    std::vector<std::pair<std::string, std::string>> rows;
    std::vector<Block> blocks;
    u::Size measure(float w) override {
        float h = 24, sc = scale();
        blocks.resize(rows.size());
        for (size_t i = 0; i < rows.size(); i++) { blocks[i].size = 12; h += blocks[i].at(rows[i].second, std::max(40.f, w - 28 - 80), sc).height() + (i ? 6 : 0); }
        return {w, h};
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        c.round(rect, t.rSm, t.card());
        float y = rect.y + 12;
        static u::Text k;
        blocks.resize(rows.size());
        for (size_t i = 0; i < rows.size(); i++) {
            k.str = rows[i].first; k.size = 12;
            const ds::TextLayout &kl = k.at(c.scale(), 70);
            c.text(kl, rect.x + 14, y + kl.ascent(), t.text2());
            const ds::TextBlock &b = blocks[i].at(rows[i].second, rect.w - 28 - 80, c.scale());
            b.draw(c, rect.x + 14 + 80, y, t.text1());
            y += b.height() + 6;
        }
    }
};

class GameDetail : public u::Box {
public:
    explicit GameDetail(Json g) : u::Box(u::Box::Column, 10), game(std::move(g)) {
        const auto &t = th();
        add<ArtW>(game, 413.f / 1280.f, t.rMd);
        auto *top = new u::Box(u::Box::Row, 12);
        adopt(top);
        if (game["cover"].truthy()) top->add<Poster>(game["cover"].s())->valign = u::Align::Center;
        auto *tc = new u::Box(u::Box::Column, 2);
        tc->stretch = 1; tc->valign = u::Align::Center;
        top->adopt(tc);
        auto *nm = tc->add<u::Label>(game["nameKo"].s(), 20, ds::Weight::SemiBold);
        nm->wrap = true;
        std::vector<std::string> sub;
        if (game["name"].s() != game["nameKo"].s()) sub.push_back(game["name"].s());
        sub.push_back(game["pub"].s());
        if (game["free"].b()) sub.push_back(T("무료"));
        auto *sl = tc->add<u::Label>(join_nonempty(sub, " · "), 12);
        sl->tone = u::Tone::Secondary;
        auto *badges = new u::Box(u::Box::Row, 6);
        adopt(badges);
        badges->add<BadgeW>(game["badge"].s(), tone_of(game["platform"].s()));
        if (game["verify"].type() == Json::Bool && game["verify"].b()) badges->add<BadgeW>(T("확인 필요"), hex_color("#E0A030"));
        if (game["installed"].type() == Json::Bool && game["installed"].b()) badges->add<BadgeW>(T("설치됨"), t.text1(), true);
        std::vector<std::pair<std::string, std::string>> rows = {{T("실행 방식"), game["howText"].s()},
                                                                 {T("안티치트"), game["ac"].truthy() ? game["ac"].s() : T("없음 / 해당 없음")}};
        if (game["requires"].is_arr() && game["requires"].size()) {
            std::vector<std::string> r;
            for (auto &x : game["requires"].items()) r.push_back(x["label"].s() + " " + onoff(x["ok"]));
            rows.push_back({T("요구 사항"), join_nonempty(r, " · ")});
        }
        adopt(new FactBox(rows));
        if (game["note"].truthy()) { auto *n = add<u::Label>(game["note"].s(), 13); n->wrap = true; }
        if (game["howType"].s() == "steam") add<ProtonCard>(true, true);
        const std::string &k = game["act"]["kind"].s();
        if (k == "manual") {
            auto *m = new u::Box(u::Box::Column, 8);
            m->padding(12, 14); m->bg = t.card(); m->radius = t.rSm;
            adopt(m);
            m->add<u::Label>(T("Windows용 설치 파일로 시도해 보세요"), 13, ds::Weight::SemiBold);
            auto *d = m->add<u::Label>(T("공식 사이트에서 Windows용 설치 파일(.exe)을 내려받아 두 번 클릭하면 딜레이엔진에서 실행됩니다. 런처나 보안 프로그램 때문에 실행되지 않을 수 있습니다."), 12);
            d->wrap = true; d->tone = u::Tone::Secondary;
            if (game["page"].truthy()) {
                std::string url = game["page"].s();
                auto *b = m->add<u::Button>(T("공식 사이트"), [url] { ds::proc::open_uri(url); });
                b->variant = u::Button::Accent; b->glyph = gn("g:web"); b->radius = t.rSm; b->halign = u::Align::Start; b->min_h = 32;
            }
        }
        if (k == "run" || k == "dep" || k == "flatpak") add<ActionRow>(game);
        if (game["source"].truthy()) {
            auto *s = add<u::Label>(T("확인 출처: ") + game["source"].s(), 11);
            s->wrap = true; s->tone = u::Tone::Secondary;
        }
        cid_ = S().on_change([this] { update(); });
    }
    ~GameDetail() override { S().off_change(cid_); }
    Json game;
private:
    int cid_ = 0;
    static std::string onoff(const Json &v) {
        if (v.type() == Json::Bool) return v.b() ? T("켜짐") : T("꺼짐");
        return T("확인 불가");
    }
};
} // namespace

// ---------------------------------------------------------------- the games page
namespace {
class Shelf : public u::Widget {
public:
    Json games = Json::arr();
    float off = 0;
    u::Size measure(float w) override { return {w, 236}; }
    bool clips() const override { return true; }
    bool focusable() const override { return false; }
    float total() const { return std::max(0.f, float(games.size()) * 152.f - 12.f); }
    bool on_scroll(float dx, float dy) override {
        bool shift = u::mod_active("Shift");
        float d = std::abs(dx) > 0.1f ? dx : (shift ? dy : 0.f);
        if (d == 0) return false;
        float m = std::max(0.f, total() - rect.w);
        off = std::clamp(off + d, 0.f, m);
        update();
        return true;
    }
    int at(float x, float y) const {
        if (y < rect.y || y > rect.y + 210) return -1;
        float rx = x - rect.x + off;
        int i = int(rx / 152.f);
        if (i < 0 || i >= (int)games.size() || std::fmod(rx, 152.f) > 140) return -1;
        return i;
    }
    void on_move(float x, float y) override { int h = at(x, y); if (h != hov_) { hov_ = h; update(); } }
    void on_hover(bool on) override { if (!on) { hov_ = -1; update(); } }
    bool on_press(float x, float y, int b) override { return b == 0x110 && at(x, y) >= 0; }
    void on_click(float x, float y, int b) override {
        int i = at(x, y);
        if (b == 0x110 && i >= 0) gstore().open(games[(size_t)i]);
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        static u::Text nm;
        float x = rect.x - off;
        for (size_t i = 0; i < games.size(); i++, x += 152) {
            if (x + 140 < rect.x || x > rect.x + rect.w) continue;
            Rect r{x, rect.y, 140, 210};
            c.round(r, t.rMd, t.card());
            auto im = ds::picture::cached(games[i]["cover"].s(), c.px(138), c.px(208), ds::picture::Fit::Cover, [] { S().changed(); });
            if (im && im->img) c.image_round(im->img, r.x + 1, r.y + 1, t.rMd - 1);
            c.border(r, t.rMd, 1, t.rim());
            if ((int)i == hov_) c.border(r, t.rMd, 2, t.accentBorder());
            nm.str = games[i]["nameKo"].s(); nm.size = 12;
            const ds::TextLayout &l = nm.at(c.scale(), 140);
            c.text(l, x, rect.y + 216 + l.ascent(), t.text1());
        }
    }
private:
    int hov_ = -1;
};

class GamesPage : public Page {
public:
    GamesPage() {
        gstore_hook();
        heading(T("게임"));
        sub_label(T("게임마다 이 PC에서 어떻게 실행되는지 그대로 알려 드립니다."));
        auto *legend = put<Flow>();
        legend->gap_x = 18; legend->gap_y = 6;
        legend->adopt(legend_item(T("DelayOS에서 바로"), T("Steam·Flatpak으로 바로 실행"), th().success()));
        legend->adopt(legend_item(T("딜레이엔진으로 시도"), T("Windows용 설치 파일만 있음, 실행 보장 없음"), hex_color("#9A5CD0")));
        legend->adopt(legend_item(T("확인 필요"), T("직접 확인하지 못했거나 자주 바뀜"), hex_color("#E0A030")));
        put<ProtonCard>();
        tabs_ = put<PillTabs>();
        tabs_->current = cat_;
        tabs_->picked = [this](const std::string &id) { cat_ = id; tabs_->set_current(id); refill(); };
        auto *bar = new u::Box(u::Box::Row, 10);
        col->adopt(bar);
        seg_ = bar->add<u::Segmented>(std::vector<u::Segmented::Item>{{T("전체"), ""}, {T("DelayOS에서 바로"), ""}, {T("딜레이엔진으로 시도"), ""}}, 0,
                                      [this](int i) { plat_ = i == 0 ? "" : i == 1 ? "native" : "windows"; refill(); });
        seg_->valign = u::Align::Center;
        bar->add<u::Spacer>(0, 1);
        count_ = bar->add<u::Label>("", 12);
        count_->tone = u::Tone::Secondary; count_->valign = u::Align::Center;
        shelf_ = put<Shelf>();
        busy_ = busy();
        grid_ = put<Flow>();
        grid_->cell_min = 210; grid_->cell_h = 256;
        empty_ = sub_label(T("이 조건에 맞는 게임이 없습니다."));
        foot_ = sub_label("", 11);
        e1_ = S().on_event("games", [this](const std::string &) { refill(); });
        e2_ = S().on_event("game", [this](const std::string &) { sync_panel(); });
        refill();
        gstore().reload();
    }
    ~GamesPage() override { S().off_event(e1_); S().off_event(e2_); close_panel(); }
    void reshow() override { scroll_to(0, false); gstore().reload(); sync_panel(); }
    void sync_panel() {
        const std::string id = S().game_id;
        if (id.empty()) { close_panel(); return; }
        Json g = gstore().game(id);
        if (!g.is_obj()) { if (gstore().cat.is_obj()) close_panel(); return; }
        if (panel_ && panel_id_ == id) return;
        open_panel(g);
    }
private:
    std::string cat_ = "popular", plat_, panel_id_;
    PillTabs *tabs_ = nullptr;
    u::Segmented *seg_ = nullptr;
    u::Label *count_ = nullptr, *empty_ = nullptr, *foot_ = nullptr;
    Shelf *shelf_ = nullptr;
    u::Widget *busy_ = nullptr;
    Flow *grid_ = nullptr;
    u::Dialog *panel_ = nullptr;
    int e1_ = 0, e2_ = 0;
    bool switching_ = false;
    Json shown_ = Json::arr();

    struct Dot : u::Widget { Color c; u::Size measure(float) override { return {10, 10}; } void paint(Canvas &cv, const Rect &) override { cv.round({rect.x, rect.y, 10, 10}, 5, c); } };
    static u::Widget *legend_item(const std::string &label, const std::string &text, Color tone) {
        auto *r = u::row(8);
        auto *d = new Dot(); d->c = tone; d->valign = u::Align::Center;
        r->adopt(d);
        r->add<u::Label>(label, 12, ds::Weight::SemiBold)->valign = u::Align::Center;
        auto *s = r->add<u::Label>(text, 12);
        s->tone = u::Tone::Secondary; s->valign = u::Align::Center;
        return r;
    }
    void refill() {
        const Json &d = gstore().cat;
        busy_->set_visible(!d.is_obj());
        if (d.is_obj()) {
            std::vector<Json> items;
            for (auto &c : d["categories"].items()) items.push_back(Json::obj({{"id", c["id"]}, {"label", c["label"]}}));
            tabs_->set_items(items);
            tabs_->set_current(cat_);
        }
        shown_ = Json::arr();
        for (auto &g : d["games"].items()) {
            bool inc = false;
            for (auto &c : g["cats"].items()) if (c.s() == cat_) inc = true;
            if (inc && (plat_.empty() || g["platform"].s() == plat_)) shown_.push(g);
        }
        Json shelf = Json::arr();
        for (auto &g : shown_.items()) { if (g["cover"].truthy()) shelf.push(g); if (shelf.size() >= 24) break; }
        shelf_->games = shelf; shelf_->off = 0; shelf_->set_visible(shelf.size() > 0);
        grid_->clear();
        for (auto &g : shown_.items()) grid_->add<GameCard>(g);
        empty_->set_visible(d.is_obj() && shown_.size() == 0);
        if (d.is_obj()) {
            std::string s = T("게임 %1개 · 전체 %2개 (바로 %3 · 딜레이엔진 %4)");
            auto rep = [&](const char *k, const std::string &v) { size_t p = s.find(k); if (p != std::string::npos) s.replace(p, 2, v); };
            rep("%1", std::to_string(shown_.size())); rep("%2", std::to_string(d["games"].size()));
            rep("%3", std::to_string(d["counts"]["native"].i())); rep("%4", std::to_string(d["counts"]["windows"].i()));
            count_->set_text(s);
        }
        foot_->set_visible(d.is_obj());
        if (d.is_obj()) foot_->set_text(T1("실행 여부는 %1 기준이며(Steam, areweanticheatyet.com, Flathub 확인) 게임 업데이트로 달라질 수 있습니다. 게임 그림과 이름, 상표는 각 소유자의 것입니다.", d["checked"].s()));
        sync_panel();
        relayout();
    }
    void close_panel() {
        if (!panel_) return;
        u::Dialog *p = panel_;
        panel_ = nullptr; panel_id_.clear();
        switching_ = true;
        p->finish(-1);
        switching_ = false;
    }
    void open_panel(const Json &g) {
        if (panel_) close_panel();
        u::Window *w = S().win;
        if (!w) return;
        auto *content = new u::Scroll();
        auto *body = new GameDetail(g);
        content->set_content(body);
        content->fixed_h = std::max(240.f, std::min(w->root() ? w->root()->rect.h - 150 : 520.f, 640.f));
        content->fixed_w = 568;
        std::string id = g["id"].s();
        panel_id_ = id;
        panel_ = u::Dialog::open(w, "", "", {T("닫기")}, [this, id](int) {
            if (switching_) return;
            panel_ = nullptr; panel_id_.clear();
            if (S().game_id == id) S().game_id.clear();
        }, 0, 0, content);
        if (panel_) panel_->width = 600;
    }
};
} // namespace

Page *make_games() { return new GamesPage(); }

// ---------------------------------------------------------------- Windows apps
namespace {
class WindowsPage : public Page {
public:
    WindowsPage() {
        gstore_hook();
        heading(T("Windows 앱"));
        auto *eng = new u::Box(u::Box::Row, 16);
        eng->padding(18, 20); eng->bg = th().card(); eng->radius = th().rLg;
        col->adopt(eng);
        struct Tile : u::Widget { u::Size measure(float) override { return {44, 44}; }
            void paint(Canvas &c, const Rect &) override {
                const auto &t = th();
                c.round(rect, t.rSm, Color{uint8_t(.60f * 255), uint8_t(.36f * 255), uint8_t(.82f * 255), uint8_t((t.dark ? .24f : .14f) * 255)});
                glyph(c, "window-duplicate", rect.x + 22, rect.y + 22, 22, t.dark ? hex_color("#C9A6EC") : hex_color("#7A3FB0"));
            } };
        auto *tile = new Tile(); tile->valign = u::Align::Start;
        eng->adopt(tile);
        auto *tc = new u::Box(u::Box::Column, 4);
        tc->stretch = 1; eng->adopt(tc);
        tc->add<u::Label>(T("딜레이엔진"), 15, ds::Weight::SemiBold);
        auto *d = tc->add<u::Label>(T("Windows 전용 앱은 딜레이엔진에서 실행됩니다. 딜레이스토어는 제작사 공식 사이트의 설치 파일만 내려받아 엽니다. 내려받은 .exe 파일을 두 번 클릭해도 딜레이엔진에서 열립니다. 모든 프로그램이 동작하는 것은 아닙니다."), 12);
        d->wrap = true; d->tone = u::Tone::Secondary;
        auto *b = eng->add<u::Button>(T("딜레이엔진 설정"), [] { sk::detach({"delay-settings", "appsupport#windows"}); });
        b->glyph = gn("configure"); b->valign = u::Align::Center; b->min_h = 34; b->font_size = 12;
        head_apps_ = section_head(T("Windows용 앱"));
        col->adopt(head_apps_);
        grid_ = put<TileGrid>();
        head_games_ = section_head(T("딜레이엔진으로 시도하는 게임"), T("Windows용 설치 파일만 있는 게임입니다. 실행을 보장하지 않습니다."));
        col->adopt(head_games_);
        games_ = put<Flow>();
        games_->cell_min = 220; games_->cell_h = 256;
        e1_ = S().on_event("games", [this](const std::string &) { fill_games(); });
        load();
    }
    ~WindowsPage() override { S().off_event(e1_); }
    void reshow() override { scroll_to(0, false); load(); }
private:
    Json apps_ = Json::arr();
    u::Widget *head_apps_ = nullptr, *head_games_ = nullptr;
    TileGrid *grid_ = nullptr;
    Flow *games_ = nullptr;
    int e1_ = 0;
    void load() {
        call(alive_, [] { return ds::store::back::category("Windows"); }, [this](const Json &r) {
            if (r["apps"].is_arr() && !(r["apps"] == apps_)) { apps_ = r["apps"]; grid_->set_apps(apps_); }
            head_apps_->set_visible(apps_.size() > 0);
            relayout();
        });
        gstore().ensure();
        fill_games();
    }
    void fill_games() {
        games_->clear();
        int n = 0;
        for (auto &g : gstore().cat["games"].items()) if (g["platform"].s() == "windows") { games_->add<GameCard>(g); n++; }
        head_games_->set_visible(n > 0);
        relayout();
    }
};
} // namespace

Page *make_windows() { return new WindowsPage(); }

} // namespace ds::store::ui
