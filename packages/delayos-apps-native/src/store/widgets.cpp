// 하는 일: 스토어 화면 부품의 구현이에요 (AppCard.qml, InstallAction.qml, TabStrip.qml, Hero.qml, LiteBanner.qml, RecommendedRow.qml).
// 부르는 곳: store/pages.cpp 등
#include "widgets.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "gfx/picture.h"
#include "ui/theme.h"
#include "uikit.h"

namespace ds::store::ui {

using ds::Canvas;
using ds::Color;
using ds::Rect;
static const ds::theme::T &th() { return ds::theme::get(); }

Color darker(Color c, float f) { return {uint8_t(c.r / f), uint8_t(c.g / f), uint8_t(c.b / f), c.a}; }
Color lighter(Color c, float f) {
    auto k = [f](uint8_t v) { return uint8_t(std::min(255.f, v * f)); };
    return {k(c.r), k(c.g), k(c.b), c.a};
}
Color mixc(Color a, Color b, float t) {
    auto k = [t](uint8_t x, uint8_t y) { return uint8_t(x + (y - x) * t + .5f); };
    return {k(a.r, b.r), k(a.g, b.g), k(a.b, b.b), k(a.a, b.a)};
}

void glyph(Canvas &c, const std::string &name, float cx, float cy, float size, Color col, float stroke) {
    if (name == "delayos-logo-symbolic") { u::draw_icon(c, "/usr/share/delayos/logo/delayos.svg", {cx - size / 2, cy - size / 2, size, size}); return; }
    u::draw_glyph(c, gn(name), cx, cy, size, col, stroke);
}

float draw_text(Canvas &c, u::Text &t, float x, float top, float max_w, Color col) {
    const ds::TextLayout &l = t.at(c.scale(), max_w);
    c.text(l, x, top + l.ascent(), col);
    return l.height();
}

// ---- images (icons that are web addresses, screenshots) ----
static std::set<std::string> g_loading;
std::string cached_image(const std::string &s) {
    if (s.empty()) return "";
    if (s[0] == '/') return s;
    if (!sk::starts(s, "http")) return "";
    std::string dir = sk::config_home() + "/../.cache/delayos/store/img";
    const char *xc = getenv("XDG_CACHE_HOME");
    dir = (xc && *xc ? std::string(xc) : sk::home() + "/.cache") + "/delayos/store/img";
    char name[32];
    snprintf(name, sizeof name, "%016zx", std::hash<std::string>{}(s));
    std::string path = dir + "/" + name;
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && st.st_size > 0) return path;
    if (g_loading.size() >= 6 || g_loading.count(s)) return "";
    g_loading.insert(s);
    sk::sh({"mkdir", "-p", dir}, 5);
    std::string tmp = path + ".part";
    sk::work::spawn({"curl", "-fsSL", "--max-time", "30", "-o", tmp, s}, [](std::string_view) {}, [s, tmp, path](int rc) {
        g_loading.erase(s);
        if (rc == 0) std::rename(tmp.c_str(), path.c_str()); else std::remove(tmp.c_str());
        S().changed();
    });
    return "";
}

void draw_app_icon(Canvas &c, u::Widget *, const std::string &icon, const Rect &r, const std::string &fallback) {
    std::string path = cached_image(icon);
    if (!path.empty()) {
        int px = std::max(1, c.px(std::min(r.w, r.h)));
        auto img = ds::picture::cached(path, px, px, ds::picture::Fit::Fit, [] { S().changed(); });
        if (img && img->img) {
            float w = float(img->w()) / c.scale(), h = float(img->h()) / c.scale();
            c.image_scaled(img->img, {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h});
            return;
        }
        if (img) return;
    } else if (!icon.empty() && icon[0] != '/' && !sk::starts(icon, "http")) {
        // a stock theme icon name
        u::draw_icon(c, icon, r);
        return;
    }
    u::draw_icon(c, fallback, r);
}

const ds::TextBlock &Block::at(const std::string &text, float w, float scale) {
    std::string k = text + "|" + std::to_string(int(w * 4)) + "|" + std::to_string(int(scale * 100));
    if (k != key) { b.set(text, size, weight, scale, w, max_lines); key = std::move(k); }
    return b;
}

// ---------------------------------------------------------------- Flow
std::vector<Flow::Pos> Flow::lay(float w, float &total) const {
    std::vector<Pos> out;
    total = 0;
    if (cell_min > 0) {
        int n = cols(w);
        float cw = std::floor((w - (n - 1) * gap_x) / n);
        int i = 0;
        for (auto *k : kids_) {
            if (!k->visible) { out.push_back({0, 0, 0, 0}); continue; }
            int cx = i % n, cy = i / n;
            out.push_back({cx * (cw + gap_x), cy * (cell_h + gap_y), cw, cell_h});
            total = std::max(total, cy * (cell_h + gap_y) + cell_h);
            i++;
        }
        return out;
    }
    float x = 0, y = 0, rowh = 0;
    for (auto *k : kids_) {
        if (!k->visible) { out.push_back({0, 0, 0, 0}); continue; }
        u::Size s = u::preferred(k, w);
        float kw = std::min(s.w, w);
        if (x > 0 && x + kw > w + 0.5f) { x = 0; y += rowh + gap_y; rowh = 0; }
        out.push_back({x, y, kw, s.h});
        x += kw + gap_x;
        rowh = std::max(rowh, s.h);
        total = y + rowh;
    }
    return out;
}
int Flow::cols(float w) const {
    int n = std::max(1, int(std::floor((w + gap_x) / (cell_min + gap_x))));
    if (max_cols > 0) n = std::min(n, max_cols);
    return n;
}
u::Size Flow::measure(float avail_w) {
    float w = avail_w > 0 ? avail_w : 600, h = 0;
    lay(w, h);
    return {w, h};
}
void Flow::arrange() {
    float h = 0;
    auto p = lay(rect.w, h);
    for (size_t i = 0; i < kids_.size() && i < p.size(); i++)
        if (kids_[i]->visible) kids_[i]->place({rect.x + p[i].x, rect.y + p[i].y, p[i].w, p[i].h});
}

// ---------------------------------------------------------------- the install control
static double job_frac(const JobState &j) { return j.frac > 0 ? std::min(1.0, j.frac) : 0; }

void draw_action(Canvas &c, const Rect &r, const Json &app, bool big, bool hover) {
    const auto &t = th();
    State &st = S();
    const std::string id = app["id"].s();
    auto jit = id.empty() ? st.jobs.end() : st.jobs.find(id);
    bool busy = jit != st.jobs.end();
    bool installed = st.is_installed(app);
    const std::string &src = app["source"].s();
    float rad = r.h / 2;
    static u::Text label;
    if (busy) {
        double f = job_frac(jit->second);
        c.round(r, rad, t.dark ? Color::white(.06f) : Color::black(.05f));
        c.push_clip(r);
        if (f > 0) c.round({r.x, r.y, std::max(r.h, float(r.w * f)), r.h}, rad, t.accentSoft());
        else {
            // waiting / preparing: a soft band sweeps across
            float bw = r.w * .35f;
            double ph = std::fmod(double(ds::Loop::now_us() / 1000) / 1400.0, 1.0);
            c.round({r.x - bw + float(ph) * (r.w + bw), r.y, bw, r.h}, rad, t.accentSoft());
        }
        c.pop_clip();
        c.border(r, rad, 1, t.accentBorder());
        std::string txt = st.removing.count(id) ? T("제거 중")
            : f > 0 ? (big ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : std::to_string(int(std::lround(f * 100))) + "%")
            : (jit->second.text.empty() ? T("대기 중") : jit->second.text);
        label.str = txt; label.size = big ? 13 : 11; label.weight = ds::Weight::SemiBold;
        const ds::TextLayout &l = label.at(c.scale(), r.w - 16);
        c.text(l, r.x + (r.w - l.width()) / 2, r.y + (r.h - l.height()) / 2 + l.ascent(), t.text1());
        return;
    }
    if (installed && app["cli"].truthy()) {
        label.str = T("설치됨"); label.size = big ? 13 : 12; label.weight = ds::Weight::Normal;
        const ds::TextLayout &l = label.at(c.scale());
        float tw = l.width() + 18;
        float x0 = r.x + (r.w - tw) / 2;
        glyph(c, "g:check", x0 + 6.5f, r.y + r.h / 2, 13, t.success());
        c.text(l, x0 + 18, r.y + (r.h - l.height()) / 2 + l.ascent(), t.text2());
        return;
    }
    bool ghost = installed && !big;
    Color bg = ghost ? (hover ? t.hoverStrong() : Color{0, 0, 0, 0}) : (hover ? lighter(t.accent, 1.06f) : t.accent);
    if (bg.a) c.round(r, rad, bg);
    if (ghost) c.border(r, rad, 1, t.rim());
    Color fg = ghost ? t.text1() : t.textOnAccent();
    std::string txt;
    if (installed) txt = T("열기");
    else if (src == "engine") txt = big ? T("딜레이엔진으로 설치") : T("받기");
    else if (src == "web") txt = big ? T("웹에서 열기") : T("열기");
    else if (src == "aur") txt = big ? T("터미널에서 설치") : T("설치");
    else txt = T("설치");
    std::string ic = installed ? "window-new" : src == "web" ? "g:web" : big ? "download" : "";
    label.str = txt; label.size = big ? 14 : 12; label.weight = ds::Weight::Medium;
    const ds::TextLayout &l = label.at(c.scale(), r.w - 16);
    float cw = l.width() + (ic.empty() ? 0 : 22);
    float x0 = r.x + (r.w - cw) / 2;
    if (!ic.empty()) { glyph(c, ic, x0 + 8, r.y + r.h / 2, 16, fg); x0 += 22; }
    c.text(l, x0, r.y + (r.h - l.height()) / 2 + l.ascent(), fg);
}

void action_click(const Json &app) {
    State &st = S();
    if (st.jobs.count(app["id"].s())) return;
    if (st.is_installed(app)) { if (!app["cli"].truthy()) st.launch(app); }
    else st.install(app);
}

void ActionPill::paint(Canvas &c, const Rect &) {
    draw_action(c, rect, app, big, hovered());
    if (focus_visible()) ds::theme::focus_ring(c, rect, rect.h / 2);
}
bool ActionPill::on_key(const ds::KeyEvent &e) {
    if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_KP_Enter && e.sym != XKB_KEY_space)) return false;
    action_click(app);
    return true;
}

// ---------------------------------------------------------------- AppCard
AppCard::AppCard(Json a, bool dev) : app(std::move(a)), show_dev(dev) {
    name_.size = 14; name_.weight = ds::Weight::SemiBold;
    line_.size = 11;
    sum_.size = 12; sum_.max_lines = 2;
}
void AppCard::on_move(float x, float y) {
    bool h = act_rect().contains(x, y);
    if (h != act_hov_) { act_hov_ = h; update(); }
}
void AppCard::on_click(float x, float y, int b) {
    if (b != 0x110) return;
    if (act_rect().contains(x, y)) action_click(app);
    else if (open) open(app);
}
bool AppCard::on_key(const ds::KeyEvent &e) {
    if (!e.pressed) return false;
    if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter || e.sym == XKB_KEY_space) { if (open) open(app); return true; }
    return false;
}
void AppCard::paint(Canvas &c, const Rect &) {
    const auto &t = th();
    State &st = S();
    const std::string id = app["id"].s();
    bool busy = !id.empty() && st.jobs.count(id);
    bool installed = st.is_installed(app);
    bool hov = hovered();
    Color bg = pressed() ? t.card2() : hov ? t.cardHover() : t.card();
    c.round(rect, t.rLg, bg);
    c.border(rect, t.rLg, 1, busy ? t.accentBorder() : t.rim());
    if (hov || busy || focus_visible()) ds::theme::light_edge(c, rect.x, rect.y, rect.w, 1, hov ? 1.f : .6f);
    if (installed && !busy) c.round({rect.x + rect.w - 23, rect.y + 14, 9, 9}, 4.5f, t.success());
    draw_app_icon(c, this, app["icon"].s(), {rect.x + 16, rect.y + 16, 52, 52});
    float x = rect.x + 16, w = rect.w - 32;
    name_.str = app["name"].s();
    draw_text(c, name_, x, rect.y + 78, w, t.text1());
    const ds::TextBlock &b = sum_.at(app["summary"].s(), w, c.scale());
    b.draw(c, x, rect.y + 78 + 20, t.text2());
    std::string line = join_nonempty({st.wants_proton(id) ? T("Proton 권장") : "", fmt_size(app["size"].d()), src_short(app["source"].s(), app["pkg"].s()),
                                      show_dev ? app["dev"].s() : ""}, " · ");
    line_.str = line;
    if (!line.empty()) {
        const ds::TextLayout &l = line_.at(c.scale(), w);
        c.text(l, x, rect.y + rect.h - 46 - 8 - l.height() + l.ascent(), t.text3());
    }
    draw_action(c, act_rect(), app, false, act_hov_);
    if (focus_visible()) ds::theme::focus_ring(c, rect, t.rLg);
}

void TileGrid::set_apps(const Json &apps) {
    clear();
    count = apps.size();
    for (auto &a : apps.items()) {
        auto *card = add<AppCard>(a, show_dev);
        card->open = [this](const Json &j) { if (open) open(j); else S().open_app(j["id"].s()); };
    }
    relayout();
}

// ---------------------------------------------------------------- pills
namespace {
class Pill : public u::Widget {
public:
    Pill(Json it, PillTabs *o) : item(std::move(it)), owner(o) { t_.size = 13; cnt_.size = 11; }
    Json item;
    PillTabs *owner;
    u::Size measure(float) override {
        float s = scale();
        t_.str = item["label"].s(); t_.weight = sel() ? ds::Weight::SemiBold : ds::Weight::Normal;
        float w = t_.at(s).width();
        if (!item["icon"].s().empty()) w += 21;
        if (item["count"].d() > 0) { cnt_.str = std::to_string(int(item["count"].i())); w += 7 + cnt_.at(s).width(); }
        return {std::ceil(w + 30), 34};
    }
    bool sel() const { return owner->current == item["id"].s(); }
    Color tone() const { return item["tone"].s().empty() ? th().accent : hex_color(item["tone"].s().c_str()); }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        bool s = sel();
        float r = rect.h / 2;
        if (s) hgrad_round(c, rect, r, {{0, darker(t.accent, 1.45f)}, {1, t.accent}});
        else {
            c.round(rect, r, pressed() ? t.card2() : hovered() ? t.cardHover() : t.card());
            c.border(rect, r, 1, t.rim());
        }
        t_.str = item["label"].s(); t_.weight = s ? ds::Weight::SemiBold : ds::Weight::Normal;
        float x = rect.x + 15;
        if (!item["icon"].s().empty()) {
            Color ic = s ? Color::rgb(0xFFFFFF) : t.dark ? lighter(tone(), 1.3f) : darker(tone(), 1.1f);
            glyph(c, item["icon"].s(), x + 7, rect.y + rect.h / 2, 14, ic);
            x += 21;
        }
        const ds::TextLayout &l = t_.at(c.scale());
        c.text(l, x, rect.y + (rect.h - l.height()) / 2 + l.ascent(), s ? Color::rgb(0xFFFFFF) : t.text1());
        x += l.width();
        if (item["count"].d() > 0) {
            cnt_.str = std::to_string(int(item["count"].i()));
            const ds::TextLayout &cl = cnt_.at(c.scale());
            c.text(cl, x + 7, rect.y + (rect.h - cl.height()) / 2 + cl.ascent(), s ? Color::white(.75f) : t.text3());
        }
        if (focus_visible()) ds::theme::focus_ring(c, rect, r);
    }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == 0x110; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override { if (b == 0x110 && owner->picked) owner->picked(item["id"].s()); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
        if (owner->picked) owner->picked(item["id"].s());
        return true;
    }
private:
    u::Text t_, cnt_;
};
} // namespace

void PillTabs::set_items(const std::vector<Json> &items) {
    clear();
    for (auto &it : items) add<Pill>(it, this);
    relayout();
}
void PillTabs::set_current(const std::string &id) { current = id; relayout(); update(); }

// ---------------------------------------------------------------- section head
u::Widget *section_head(const std::string &title, const std::string &sub, std::function<void()> more) {
    auto *r = u::row(10);
    r->min_h = 36;
    auto *col = new u::Box(u::Box::Column, 2);
    col->stretch = 1;
    col->valign = u::Align::End;
    auto *t = col->add<u::Label>(title, 18, ds::Weight::SemiBold);
    (void)t;
    if (!sub.empty()) {
        auto *s = col->add<u::Label>(sub, 12);
        s->tone = u::Tone::Secondary; s->wrap = true;
    }
    r->adopt(col);
    if (more) {
        auto *b = r->add<u::Button>(T("모두 보기"), more);
        b->variant = u::Button::Ghost; b->glyph = gn("go-next"); b->valign = u::Align::End; b->font_size = 12;
    }
    return r;
}

// ---------------------------------------------------------------- Hero
void Hero::paint(Canvas &c, const Rect &) {
    const auto &t = th();
    Color a = t.accent;
    hgrad_round(c, rect, t.rXl, {{0, darker(a, 7.5f)}, {.55f, darker(a, 4.6f)}, {1, darker(a, 2.2f)}});
    // tiles on the right
    static const float D[12][4] = {{.05f, .62f, 44, 5}, {.22f, .30f, 40, 9}, {.38f, .06f, 38, 2}, {.40f, .52f, 62, 4}, {.58f, .24f, 42, 6},
                                   {.64f, .70f, 40, 3}, {.72f, .04f, 44, 10}, {.80f, .40f, 50, 1}, {.92f, .16f, 40, 7}, {.90f, .72f, 44, 8},
                                   {.10f, .08f, 36, 11}, {.28f, .82f, 34, 12}};
    static const char *HERO_IDS[8] = {"com.valvesoftware.Steam", "com.discordapp.Discord", "org.libreoffice.LibreOffice", "org.gimp.GIMP",
                                      "org.mozilla.firefox", "com.google.Chrome", "org.telegram.desktop", "com.spotify.Client"};
    float rx = rect.x + rect.w * 0.60f, rw = rect.w * 0.40f;
    c.push_clip(rect);
    for (int i = 0; i < 12; i++) {
        int k = int(D[i][3]);
        float s = D[i][2];
        Rect r{rx + D[i][0] * (rw - s - 8), rect.y + 8 + D[i][1] * (rect.h - s - 16), s, s};
        bool lit = k >= 1 && k <= 4;
        c.round(r, s * .34f, lit ? mixc(lighter(a, 1.1f), darker(a, 1.6f), .5f) : mixc(darker(a, 4.2f), darker(a, 6.5f), .5f));
        c.border(r, s * .34f, 1, Color::white(lit ? .25f : .07f));
        float cx = r.x + s / 2, cy = r.y + s / 2;
        static const char *G[] = {"", "view-app-grid-symbolic", "media-playback-start", "g:gamepad"};
        if (k >= 1 && k <= 3) glyph(c, G[k], cx, cy, std::round(s * .45f), Color::rgb(0xFFFFFF));
        else if (k == 4) glyph(c, "delayos-logo-symbolic", cx, cy, std::round(s * .62f), Color::rgb(0xFFFFFF));
        else if (k >= 5) {
            float is = std::round(s * .58f);
            draw_app_icon(c, this, icons[HERO_IDS[k - 5]].s(), {cx - is / 2, cy - is / 2, is, is});
        }
    }
    c.pop_clip();
    // the words
    float x = rect.x + 28, y = rect.y + 26, w = rect.w * 0.60f - 28;
    brand_.str = T("딜레이스토어"); brand_.size = 12; brand_.weight = ds::Weight::SemiBold;
    y += draw_text(c, brand_, x, y, w, lighter(a, 1.35f)) + 6;
    title_.str = T("필요한 모든 일을 위한 앱"); title_.size = 28; title_.weight = ds::Weight::SemiBold;
    y += draw_text(c, title_, x, y, w, Color::rgb(0xFFFFFF)) + 6;
    sub_.size = 13; sub_.max_lines = 2;
    const ds::TextBlock &b = sub_.at(T("Flathub, DelayOS 저장소, 제작사가 제공하는 앱을 한곳에서 설치하고 업데이트하세요."), w, c.scale());
    b.draw(c, x, y, Color::rgb(0xB9BFD2));
    y += b.height() + 10;
    std::vector<It> items = feats();
    float colw = (w - 36) / 2, iy = y;
    for (int r = 0; r < 2; r++) {
        for (int k = 0; k < 2; k++) {
            int i = r * 2 + k;
            float ix = x + k * (colw + 36);
            c.round({ix, iy, 28, 28}, 14, Color::white(.08f));
            glyph(c, items[i].g, ix + 14, iy + 14, 14, lighter(a, 1.35f));
            const ds::TextBlock &t1 = bl_[i][0].at(items[i].a, colw - 37, c.scale());
            t1.draw(c, ix + 37, iy - 1, Color::rgb(0xFFFFFF));
            bl_[i][1].at(items[i].b, colw - 37, c.scale()).draw(c, ix + 37, iy - 1 + t1.height(), Color::rgb(0xAEB5C9));
        }
        iy += row_h(r, colw, c.scale());
    }
}

std::vector<Hero::It> Hero::feats() const {
    return {{"g:shield", T("믿을 수 있는 출처"), T("Flathub와 제작사 공식 파일")},
            {"view-refresh", T("한곳에서 업데이트"), T("한 번에 모두 업데이트")},
            {"g:check", T("클릭 한 번"), T("설치 파일을 찾을 필요 없음")},
            windows ? It{"g:gamepad", T("게임과 Windows 앱도"), T("Steam부터 딜레이엔진까지")} : It{"g:gamepad", T("게임"), T("PC 게임과 실행 방식")}};
}
float Hero::row_h(int row, float colw, float scale) {
    std::vector<It> items = feats();
    float h = 28;
    for (int k = 0; k < 2; k++) {
        int i = row * 2 + k;
        bl_[i][0].size = 13; bl_[i][0].weight = ds::Weight::SemiBold; bl_[i][1].size = 12;
        h = std::max(h, bl_[i][0].at(items[i].a, colw - 37, scale).height() + bl_[i][1].at(items[i].b, colw - 37, scale).height());
    }
    return h + 16;
}
float Hero::head_h(float w, float scale) {
    brand_.str = T("딜레이스토어"); brand_.size = 12; brand_.weight = ds::Weight::SemiBold;
    title_.str = T("필요한 모든 일을 위한 앱"); title_.size = 28; title_.weight = ds::Weight::SemiBold;
    sub_.size = 13; sub_.max_lines = 2;
    return 26 + brand_.at(scale, w).height() + 6 + title_.at(scale, w).height() + 6 +
           sub_.at(T("Flathub, DelayOS 저장소, 제작사가 제공하는 앱을 한곳에서 설치하고 업데이트하세요."), w, scale).height() + 10;
}
u::Size Hero::measure(float avail_w) {
    float sc = scale(), w = avail_w * 0.60f - 28, colw = (w - 36) / 2;
    return {avail_w, std::max(232.f, head_h(w, sc) + row_h(0, colw, sc) + row_h(1, colw, sc) + 8)};
}

// ---------------------------------------------------------------- LiteBanner
LiteBanner::LiteBanner() : u::Box(u::Box::Row, 16) {
    padding(18, 22);
    bg = th().card(); radius = th().rLg;
    auto *tile = add<u::Widget>();
    tile->fixed_w = tile->fixed_h = 44; tile->valign = u::Align::Center;
    auto *col = new u::Box(u::Box::Column, 4);
    col->stretch = 1; col->valign = u::Align::Center;
    adopt(col);
    title_ = col->add<u::Label>("", 15, ds::Weight::SemiBold); title_->wrap = true;
    text_ = col->add<u::Label>("", 12); text_->wrap = true; text_->tone = u::Tone::Secondary;
    prog_ = col->add<u::Label>("", 12); prog_->tone = u::Tone::Secondary;
    bar_ = col->add<u::ProgressBar>(0); bar_->thickness = 3;
    btn_ = add<u::Button>(T("모두 설치 (Full로 전환)"), [] { S().restore_full(); });
    btn_->variant = u::Button::Accent; btn_->glyph = gn("download"); btn_->valign = u::Align::Center; btn_->min_w = 200;
    cid_ = S().on_change([this] { refresh(); });
    eid_ = S().on_event("edition", [this](const std::string &) { refresh(); });
    refresh();
}
LiteBanner::~LiteBanner() { S().off_change(cid_); S().off_event(eid_); }
u::Size LiteBanner::measure(float w) { u::Size s = Box::measure(w); s.h = std::max(92.f, s.h); return s; }
void LiteBanner::refresh() {
    State &st = S();
    auto it = st.jobs.find("__edition__");
    bool run = it != st.jobs.end();
    bool vis = st.lite() || run;
    double f = run ? job_frac(it->second) : 0;
    title_->set_text(run ? T("Full로 전환하는 중입니다") : T("Lite로 설치되어 있습니다"));
    text_->set_text(run ? T("필요한 것을 내려받아 설치하고 있습니다. 창을 닫아도 설치는 끝까지 진행됩니다.")
                        : T("가벼운 구성이라 게임용 Proton, Steam, Android 앱, 다른 Linux 시스템의 앱을 쓰는 기능 등이 빠져 있습니다. 버튼 하나로 모두 설치해 Full로 바꿀 수 있습니다. 인터넷 연결이 필요합니다."));
    prog_->set_text(f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : (run ? (it->second.text == T("대기 중") ? it->second.text : T("준비 중")) : ""));
    prog_->set_visible(run); bar_->set_visible(run);
    bar_->indeterminate = f <= 0; bar_->set_value(float(f));
    btn_->set_visible(!run);
    if (visible != vis) { set_visible(vis); relayout(); }
}
void LiteBanner::paint(Canvas &c, const Rect &d) {
    Box::paint(c, d);
    const auto &t = th();
    c.border(rect, radius, 1, t.accentBorder());
    c.round({rect.x, rect.y + 20, 3, 28}, 1.5f, t.accent);
    bool run = S().jobs.count("__edition__");
    glyph(c, run ? "download" : "g:bag", rect.x + 22 + 22, rect.y + rect.h / 2, 22, t.accentText());
}

// ---------------------------------------------------------------- RecommendedRow
namespace {
class RecChip : public u::Widget {
public:
    explicit RecChip(Json a) : app(std::move(a)) { n_.size = 13; n_.weight = ds::Weight::SemiBold; s_.size = 11; }
    Json app;
    u::Size measure(float w) override { return {w > 0 ? w : 150, 48}; }
    bool focusable() const override { return true; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int b) override { if (b == 0x110) S().open_app(app["id"].s()); }
    bool on_key(const ds::KeyEvent &e) override {
        if (!e.pressed || (e.sym != XKB_KEY_Return && e.sym != XKB_KEY_space)) return false;
        S().open_app(app["id"].s());
        return true;
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        State &st = S();
        const std::string id = app["id"].s();
        auto j = st.jobs.find(id);
        bool has = j != st.jobs.end(), inst = st.is_installed(app);
        double f = has ? job_frac(j->second) : 0;
        c.round(rect, t.rSm, hovered() ? t.hoverStrong() : t.hoverSoft());
        if (has && f > 0) {
            c.push_clip(rect);
            c.round({rect.x, rect.y, float(rect.w * f), rect.h}, t.rSm, t.accentSoft());
            c.pop_clip();
        }
        draw_app_icon(c, this, app["icon"].s(), {rect.x + 10, rect.y + 10, 28, 28});
        n_.str = app["name"].s();
        float w = rect.w - 54;
        const ds::TextLayout &nl = n_.at(c.scale(), w);
        std::string sub = has ? (f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : (j->second.text.empty() ? T("대기 중") : j->second.text))
            : inst ? T("설치됨") : app["source"].s() == "aur" ? T("터미널에서 설치")
            : join_nonempty({fmt_size(app["size"].d()), src_short(app["source"].s(), app["pkg"].s())}, " · ");
        s_.str = sub;
        const ds::TextLayout &sl = s_.at(c.scale(), w);
        float top = rect.y + (rect.h - nl.height() - sl.height()) / 2;
        c.text(nl, rect.x + 46, top + nl.ascent(), t.text1());
        c.text(sl, rect.x + 46, top + nl.height() + sl.ascent(), inst && !has ? t.success() : t.text3());
        if (focus_visible()) ds::theme::focus_ring(c, rect, t.rSm);
    }
private:
    u::Text n_, s_;
};
} // namespace

RecommendedRow::RecommendedRow() : u::Box(u::Box::Column, 14) {
    pad[0] = pad[2] = 20; pad[1] = pad[3] = 22;
    bg = th().card(); radius = th().rLg;
    auto *head = new u::Box(u::Box::Row, 20);
    adopt(head);
    auto *col = new u::Box(u::Box::Column, 3);
    col->stretch = 1; col->valign = u::Align::Center;
    head->adopt(col);
    title_ = col->add<u::Label>(T("추천 앱 한 번에 설치"), 16, ds::Weight::SemiBold);
    sub_ = col->add<u::Label>("", 12); sub_->wrap = true; sub_->tone = u::Tone::Secondary;
    btn_ = head->add<u::Button>("", [this] {
        for (auto &a : apps_.items()) {
            if (!S().is_installed(a) && a["source"].s() != "aur" && !S().jobs.count(a["id"].s())) S().install(a);
        }
    });
    btn_->variant = u::Button::Accent; btn_->min_w = 180; btn_->valign = u::Align::Center; btn_->min_h = 36;
    chips_ = add<Flow>();
    chips_->gap_x = 8; chips_->gap_y = 8; chips_->cell_min = 150; chips_->cell_h = 48; chips_->max_cols = 4;
    cid_ = S().on_change([this] { refresh(); });
    eid_ = S().on_event("finished", [this](const std::string &k) {
        for (auto &a : apps_.items()) if (a["id"].s() == k) { load(); break; }
    });
    set_visible(false);
    load();
}
RecommendedRow::~RecommendedRow() { S().off_change(cid_); S().off_event(eid_); }
bool RecommendedRow::wanted(const Json &a) const {
    std::string k = sk::lower(a["id"].s() + " " + a["pkg"].s());
    const auto &ch = S().chosen;
    return !(!ch.android && k.find("waydroid") != std::string::npos) && !(!ch.windows && k.find("bottles") != std::string::npos);
}
void RecommendedRow::load() {
    call(alive_, [] { return ds::store::back::recommended(); }, [this](const Json &r) {
        if (!r["apps"].is_arr()) return;
        Json l = Json::arr();
        for (auto &a : r["apps"].items()) if (wanted(a)) l.push(a);
        if (!(l == apps_)) { apps_ = l; rebuild(); }
    });
}
void RecommendedRow::rebuild() {
    chips_->clear();
    for (auto &a : apps_.items()) chips_->add<RecChip>(a);
    set_visible(apps_.size() > 0);
    refresh();
    relayout();
}
void RecommendedRow::refresh() {
    State &st = S();
    int todo = 0, running = 0, done = 0;
    for (auto &a : apps_.items()) {
        bool inst = st.is_installed(a);
        if (!inst && a["source"].s() != "aur") todo++;
        if (st.jobs.count(a["id"].s())) running++;
        if (inst) done++;
    }
    sub_->set_text(running > 0 ? T1("앱 %1개를 설치하고 있습니다. 창을 닫아도 설치는 끝까지 진행됩니다.", std::to_string(running))
                               : T1("많이 쓰는 앱 %1개를 한 번에 설치합니다. 이미 설치된 앱은 건너뜁니다.", std::to_string(apps_.size())));
    btn_->set_text(running > 0 ? T2("설치 중 (%1/%2)", std::to_string(done), std::to_string(apps_.size()))
                   : todo == 0 ? T("모두 설치됨") : T("추천 앱 설치"));
    btn_->glyph = gn(todo ? "download" : "g:check");
    btn_->set_enabled(todo > 0 && running == 0);
    chips_->update();
}
void RecommendedRow::paint(Canvas &c, const Rect &d) {
    Box::paint(c, d);
    c.border(rect, radius, 1, th().rim());
    c.round({rect.x, rect.y + 18, 3, 28}, 1.5f, th().accent);
}

// ---------------------------------------------------------------- Page
Page::Page() {
    col = new u::Box(u::Box::Column, 16);
    col->pad[1] = 8; col->pad[2] = 40;
    set_content(col);
}
u::Label *Page::heading(const std::string &t, float size, ds::Weight w) { return col->add<u::Label>(t, size, w); }
u::Label *Page::sub_label(const std::string &t, float size) {
    auto *l = col->add<u::Label>(t, size);
    l->tone = u::Tone::Secondary; l->wrap = true;
    return l;
}
u::Widget *Page::busy() {
    auto *b = col->add<u::ProgressBar>(0);
    b->indeterminate = true; b->fixed_w = 140; b->halign = u::Align::Start;
    return b;
}

} // namespace ds::store::ui

namespace ds::store::ui {
ProtonCard::ProtonCard(bool compact, bool show) : u::Box(u::Box::Row, 14), show_card(show), compact_(compact) {
    padding(compact ? 12 : 16, compact ? 14 : 18);
    radius = th().rMd;
    bg = Color{uint8_t(.88f * 255), uint8_t(.63f * 255), uint8_t(.19f * 255), uint8_t(th().dark ? 30 : 26)};
    if (!compact) {
        auto *ic = add<u::Icon>(gn("g:gamepad"), 22);
        ic->valign = u::Align::Center;
        ic->color = th().dark ? hex_color("#F0C060") : hex_color("#8A5A00");
    }
    auto *col = new u::Box(u::Box::Column, 3);
    col->stretch = 1; col->valign = u::Align::Center;
    adopt(col);
    title_ = col->add<u::Label>("", compact ? 13 : 14, ds::Weight::SemiBold); title_->wrap = true;
    text_ = col->add<u::Label>(T("Lite에는 Proton이 들어 있지 않습니다. Steam의 Windows용 게임을 실행하려면 한 번 설치하세요. 인터넷 연결이 필요합니다."), 12);
    text_->wrap = true; text_->tone = u::Tone::Secondary;
    prog_ = col->add<u::Label>("", 12); prog_->tone = u::Tone::Secondary;
    bar_ = col->add<u::ProgressBar>(0); bar_->thickness = 3;
    btn_ = add<u::Button>(T("Proton 설치 (게임용)"), [] { S().install_proton(); });
    btn_->variant = u::Button::Accent; btn_->glyph = gn("download"); btn_->valign = u::Align::Center; btn_->min_h = 34;
    cid_ = S().on_change([this] { refresh(); });
    eid_ = S().on_event("edition", [this](const std::string &) { refresh(); });
    refresh();
}
ProtonCard::~ProtonCard() { S().off_change(cid_); S().off_event(eid_); }
void ProtonCard::refresh() {
    State &st = S();
    auto it = st.jobs.find("__proton__");
    bool run = it != st.jobs.end();
    double f = run ? job_frac(it->second) : 0;
    bool vis = show_card && (st.need_proton() || run);
    title_->set_text(run ? T("Proton을 설치하는 중입니다") : T("Proton 권장"));
    text_->set_visible(!run);
    prog_->set_visible(run); bar_->set_visible(run); btn_->set_visible(!run);
    prog_->set_text(f > 0 ? T1("설치 중 %1%", std::to_string(int(std::lround(f * 100)))) : T("준비하는 중…"));
    bar_->indeterminate = f <= 0; bar_->set_value(float(f));
    if (visible != vis) { set_visible(vis); relayout(); }
}
void ProtonCard::paint(Canvas &c, const Rect &d) {
    Box::paint(c, d);
    c.border(rect, radius, 1, Color{uint8_t(.88f * 255), uint8_t(.63f * 255), uint8_t(.19f * 255), uint8_t(.35f * 255)});
}
} // namespace ds::store::ui

namespace ds::store::ui {
void hgrad_round(Canvas &c, const Rect &r, float radius, const std::vector<GradStop> &s) {
    if (s.empty()) return;
    int n = std::max(2, int(r.w / 5));
    float sw = r.w / n;
    for (int i = 0; i < n; i++) {
        float p = (i + .5f) / n;
        Color col = s.back().c;
        for (size_t k = 0; k + 1 < s.size(); k++)
            if (p <= s[k + 1].at) { float t = (p - s[k].at) / std::max(.0001f, s[k + 1].at - s[k].at); col = mixc(s[k].c, s[k + 1].c, std::clamp(t, 0.f, 1.f)); break; }
        if (p < s[0].at) col = s[0].c;
        Rect strip{r.x + i * sw, r.y, sw + (i == n - 1 ? 0.f : .6f), r.h};
        c.push_clip(strip);
        c.round(r, radius, col);
        c.pop_clip();
    }
}
} // namespace ds::store::ui

namespace ds::store::ui {
std::string gn(const std::string &n) {
    static const std::map<std::string, const char *> m = {
        {"go-home", "home"}, {"view-app-grid-symbolic", "apps"}, {"window-duplicate", "window"}, {"view-list-details", "list"},
        {"go-previous", "arrow-left"}, {"go-next", "chevron-right"}, {"view-refresh", "refresh"}, {"window-new", "external"},
        {"edit-delete", "trash"}, {"media-playback-start", "play"}, {"document-edit", "edit"}, {"insert-image", "image"},
        {"configure", "sliders"}, {"document-open", "folder-open"}, {"package-x-generic", "package"}, {"computer", "monitor"}, {"starred-symbolic", "star"}, {"tag", "package"},
        {"network-offline", "wifi-off"}, {"g:cross", "x"}};
    auto it = m.find(n);
    if (it != m.end()) return it->second;
    return sk::starts(n, "g:") ? n.substr(2) : n;
}
} // namespace ds::store::ui

// ask before an app is removed: the name first, the administrator prompt only after the answer
namespace ds::store::ui {
void confirm_remove(const std::string &name, std::function<void()> go) {
    u::Dialog::open(S().win, T1("‘%1’을(를) 제거할까요?", name), T("이 PC에서 앱을 지웁니다. 다시 쓰려면 다시 설치해야 합니다."),
                    {T("취소"), T("제거")}, [go = std::move(go)](int i) { if (i == 1) go(); }, 1, 0);
}
}
