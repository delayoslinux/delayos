// 하는 일: '앱 지원' 창(delay-welcome)과 라이브 첫 창(delay-welcome --live)의 C++ 판이에요.
//          앱 지원: 0 소개(처음 한 번) → 1 고르기(Windows·Android·Linux·Mac) → 2 적용 중 → 3 완료. 고른 것은 설치하고
//          고르지 않은 것은 지워요 (설치·제거는 스토어 뒷단의 Installer, 선택은 common/support.cpp).
//          라이브: [DelayOS 설치] (delay-install-start) / [먼저 체험하기].
// 부르는 곳: /usr/bin/delay-welcome 이 /usr/lib/delayos/delay-welcome-native 를 실행해요 (DELAY_APPS_PY=1 이면 파이썬/QML 판).
//          --autostart: 끝냈거나 건너뛰었거나 라이브면 바로 끝나요 (delay-welcome-session 이 로그인마다 불러요).
#include <unistd.h>
#include <sys/stat.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include "../common/support.h"
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "../settings/widgets.h"
#include "../store/installer.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"

using namespace ds;
using namespace ds::ui;
using sk::Json;
using sk::tr;

namespace {
Window *g_win = nullptr;
const theme::T &th() { return theme::get(); }
std::string arg(std::string s, const std::string &a) { return sk::replace_all(std::move(s), "%1", a); }
const char *LOGO = "/usr/share/delayos/logo/delayos.svg";
Color hover_light(Color c) { return Color{uint8_t(std::min(255.f, c.r * 1.06f)), uint8_t(std::min(255.f, c.g * 1.06f)), uint8_t(std::min(255.f, c.b * 1.06f)), c.a}; }

// window background: #1C1C1F / #F3F3F5 (not Theme.windowBg)
class Bg : public Box {
public:
    Bg() : Box(Column, 0) {}
    void paint(Canvas &c, const Rect &dirty) override { c.fill(rect, th().dark ? Color::rgb(0x1C1C1F) : Color::rgb(0xF3F3F5)); Box::paint(c, dirty); }
};

// an image file (the logo) or a theme icon, full colour
class Pic : public Widget {
public:
    Pic(std::string n, float size, std::string fb = {}) : n_(std::move(n)), fb_(std::move(fb)) { fixed_w = fixed_h = size; halign = Align::Center; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        struct stat st{};
        draw_icon(c, n_[0] == '/' && stat(n_.c_str(), &st) != 0 && !fb_.empty() ? fb_ : n_, rect);
    }
private:
    std::string n_, fb_;
};

// STile: 40 px tile, a glyph tinted with the kind's colour
class Tile : public Widget {
public:
    Tile(std::string icon, Color col, float size = 40) : icon_(std::move(icon)), col_(col) { fixed_w = fixed_h = size; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        bool d = th().dark;
        c.round(rect, theme::T::rSm, d ? Color::rgb(0x2B2E37) : Color::rgb(0xEAEAED));
        if (d) c.border(rect, theme::T::rSm, 1, Color::white(.045f));
        float g = std::round(rect.w * .54f);
        settings::draw_tinted(c, icon_, rect.x + (rect.w - g) / 2, rect.y + (rect.h - g) / 2, g, col_);
    }
private:
    std::string icon_;
    Color col_;
};

// a big accent / soft button with an optional tinted icon (the Rectangles of the QML)
class BigBtn : public Widget {
public:
    BigBtn(std::string text, std::string icon, bool accent, std::function<void()> fn) : text_(std::move(text)), icon_(std::move(icon)), accent_(accent), fn_(std::move(fn)) { fixed_h = 40; }
    bool ready = true;
    Size measure(float) override {
        const auto &l = lay_.get(text_, 14, accent_ ? Weight::SemiBold : Weight::Normal, 1);
        return {fixed_w > 0 ? fixed_w : l.width() + (icon_.empty() ? 0 : 23) + 36, fixed_h};
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        bool h = hovered() && ready;
        Color bg = accent_ ? (h ? hover_light(t.accent) : t.accent) : Color::white(h ? .1f : .06f);
        if (!accent_ && !t.dark) bg = Color::black(h ? .08f : .05f);
        float op = ready ? 1.f : .5f;
        c.round(rect, theme::T::rSm, bg.with_alpha(bg.a / 255.f * op));
        Color fg = (accent_ ? t.textOnAccent() : t.text1()).with_alpha(op);
        const auto &l = lay_.get(text_, 14, accent_ ? Weight::SemiBold : Weight::Normal, c.scale());
        float w = l.width() + (icon_.empty() ? 0 : 23);
        float x = rect.x + (rect.w - w) / 2, cy = rect.y + rect.h / 2;
        if (!icon_.empty()) { settings::draw_tinted(c, icon_, x, cy - 7.5f, 15, fg); x += 23; }
        c.text(l, x, std::round(cy - l.height() / 2 + l.ascent()), fg);
    }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110 && ready; }
    void on_click(float, float, int) override { if (ready && fn_) fn_(); }
    uint32_t cursor_shape() const override { return accent_ ? 4 : 0; }
    bool focusable() const override { return true; }
    bool on_key(const KeyEvent &e) override {
        if (e.pressed && (e.sym == 0xff0d || e.sym == 0x20)) { on_click(0, 0, 0); return true; }   // Return, space
        return false;
    }
private:
    std::string text_, icon_;
    bool accent_;
    std::function<void()> fn_;
    struct { TextLayout l; const TextLayout &get(const std::string &s, float sz, Weight w, float sc) { if (!l.same(s, sz, w, sc, 0)) l.set(s, sz, w, sc, 0); return l; } } lay_;
};

// plain text that acts as a link (나중에)
class Link : public Label {
public:
    Link(std::string text, float size, std::function<void()> fn) : Label(std::move(text), size), fn_(std::move(fn)) { tone = Tone::Secondary; }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int) override { if (fn_) fn_(); }
    uint32_t cursor_shape() const override { return 4; }
    bool focusable() const override { return true; }
    bool on_key(const KeyEvent &e) override { if (e.pressed && (e.sym == 0xff0d || e.sym == 0x20)) { on_click(0, 0, 0); return true; } return false; }
private:
    std::function<void()> fn_;
};

// ================================================================ 앱 지원 (org.delayos.Welcome)
struct Kind { const char *key; std::string title, icon; Color col; std::string desc; };
std::vector<Kind> kinds() {
    return {{"Windows", tr("Windows 앱"), "window-duplicate", Color::rgb(0x24A77A), tr("Windows 프로그램(.exe, .msi)과 게임을 두 번 클릭해서 실행합니다. 딜레이엔진(Wine)을 사용합니다.")},
            {"Android", tr("Android 앱"), "g:apk", Color::rgb(0x3DDC84), tr("Android 앱과 .apk 파일을 각각의 창에서 실행합니다. 처음 열 때 Android를 내려받습니다(약 1 GB).")},
            {"Linux", tr("Linux 앱"), "g:terminal", Color::rgb(0xE9A23B), tr("Debian, Ubuntu, Fedora용 앱과 .deb, .rpm 파일을 설치합니다. 배포판마다 처음 쓸 때 한 번 내려받습니다.")},
            {"Mac", tr("Mac 앱"), "g:mac", Color::rgb(0x8E8E93), tr("Mac 앱 이름으로 찾으면 DelayOS에서 대신 쓸 수 있는 앱을 알려 줍니다. 설치되는 것은 없습니다.")}};
}
// the packages 고르기 installs for a kind (QML pkgsOf: Android only its main package)
std::vector<std::string> pkgs_of(const std::string &k) {
    if (k == "Windows") return {"wine-staging", "wine-mono", "wine-gecko", "winetricks"};
    if (k == "Android") return {"waydroid"};
    if (k == "Linux") return {"distrobox", "podman", "fuse-overlayfs"};
    return {};
}

// the "설치됨" pill
class Pill : public Widget {
public:
    Pill() { valign = Align::Center; }
    Size measure(float) override { return {lay_.get(tr("설치됨"), 1).width() + 14, 20}; }
    void paint(Canvas &c, const Rect &) override {
        c.round(rect, 10, th().accentSoft());
        const auto &l = lay_.get(tr("설치됨"), c.scale());
        c.text(l, rect.x + (rect.w - l.width()) / 2, std::round(rect.y + (rect.h - l.height()) / 2 + l.ascent()), th().accent);
    }
private:
    struct { TextLayout l; const TextLayout &get(const std::string &s, float sc) { if (!l.same(s, 11, Weight::Normal, sc, 0)) l.set(s, 11, Weight::Normal, sc, 0); return l; } } lay_;
};

class Card : public Box {
public:
    Card(std::function<void()> toggle) : Box(Row, 16), toggle_(std::move(toggle)) { fixed_h = 92; pad[1] = pad[3] = 20; }
    bool sel = false;
    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = th();
        c.round(rect, theme::T::rMd, hovered() && !sel ? t.cardHover() : t.card());
        if (sel) c.border(rect, theme::T::rMd, 1.5f, t.accent);
        Box::paint(c, dirty);
    }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int) override { if (toggle_) toggle_(); }
private:
    std::function<void()> toggle_;
};

// the progress ring of page 2: 104 px, 6 px stroke, % in the middle
class Ring : public Widget {
public:
    Ring() { fixed_w = fixed_h = 104; halign = Align::Center; }
    float frac = 0;
    void paint(Canvas &c, const Rect &) override {
        float cx = rect.x + 52, cy = rect.y + 52, r = 47;
        auto arc = [&](float a0, float a1, Color col) {
            std::vector<Pt> pts;
            int n = std::max(2, int(std::ceil((a1 - a0) / 0.05f)));
            for (int i = 0; i <= n; i++) { float a = a0 + (a1 - a0) * i / n; pts.push_back({cx + r * std::cos(a), cy + r * std::sin(a)}); }
            c.stroke(pts, 6, col);
        };
        arc(0, 6.2832f, Color::rgb(0x3A3A3F));
        if (frac > 0) arc(-1.5708f, -1.5708f + 6.2832f * frac, th().accent);
        std::string s = std::to_string(int(std::lround(frac * 100))) + "%";
        if (!l_.same(s, 30, Weight::Normal, c.scale(), 0)) l_.set(s, 30, Weight::Normal, c.scale(), 0);   // QML Font.Light: lightest weight here
        c.text(l_, cx - l_.width() / 2, std::round(cy - l_.height() / 2 + l_.ascent()), th().text1());
    }
private:
    TextLayout l_;
};

// a step row's 22 px state mark: wait = ring, run = spinner, ok / fail / skip = check / cross
class StepMark : public Widget {
public:
    explicit StepMark(std::string st) : st_(std::move(st)) { fixed_w = fixed_h = 22; valign = Align::Center; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = th();
        if (st_ == "ok") c.round(rect, 11, t.accentSoft());
        else if (st_ == "fail" || st_ == "skip") c.round(rect, 11, Color{230, 77, 77, 51});
        else if (st_ == "wait") c.border(rect, 11, 1.5f, Color::rgb(0x505056));
        if (st_ == "ok" || st_ == "fail" || st_ == "skip")
            settings::draw_tinted(c, st_ == "ok" ? "g:check" : "g:cross", rect.x + 5, rect.y + 5, 12, st_ == "ok" ? t.accent : Color::rgb(0xE5484D));
    }
private:
    std::string st_;
};

class Welcome {
public:
    Bg *root = nullptr;
    bool first_run = true;
    int page = 0;
    bool online = true, have_sup = false;
    bool compact = false;   // N21: a short window (150 % on 1280x800): less margin and a smaller heading, so the option list gets the room
    Json sup;
    std::map<std::string, bool> want{{"Windows", true}, {"Android", false}, {"Linux", true}, {"Mac", false}};
    struct Step { std::string label, key, kind, pkgs, state; };
    std::vector<Step> steps;
    int step_idx = -1;
    float step_frac = 0;
    bool any_fail = false;
    std::unique_ptr<ds::store::Installer> inst;
    std::vector<Kind> K = kinds();
    Ring *ring = nullptr;
    BigBtn *apply_btn = nullptr;

    void start() {
        first_run = sk::kread("delayosrc", "Welcome", "Done", "") != "true";
        page = first_run ? 0 : 1;
        inst = std::make_unique<ds::store::Installer>(
            [this](const std::string &key, double frac, const std::string &) {
                sk::work::run([] {}, [this, key, frac] {
                    if (step_idx >= 0 && step_idx < int(steps.size()) && steps[step_idx].key == key) {
                        step_frac = float(std::max(0.0, frac));
                        if (ring) { ring->frac = ring_frac(); ring->update(); }
                    }
                });
            },
            [this](const std::string &key, bool ok, const std::string &) {
                sk::work::run([] {}, [this, key, ok] {
                    if (step_idx < 0 || step_idx >= int(steps.size()) || steps[step_idx].key != key) return;
                    set_state(step_idx, ok ? "ok" : "fail");
                    run_step(step_idx + 1);
                });
            },
            [] {});
        // the network and package checks (pacman, gpg: about 0.1 s more before the first frame on a cold cache) after it
        Surface::after_first_frame([this] {
            auto on = std::make_shared<bool>(true);
            sk::work::run([on] { *on = sk::support::online(); }, [this, on] { online = *on; if (page == 1) rebuild(); });
            auto s = std::make_shared<Json>();
            sk::work::run([s] { *s = sk::support::status(); }, [this, s] {
                if (!(*s)["Windows"].is_obj()) return;
                sup = *s;
                have_sup = true;
                // a choice made before is shown as it was; the first time: what this installation already has
                for (auto &k : K) {
                    const Json &x = sup[k.key];
                    want[k.key] = x["asked"].b() ? x["chosen"].b() : (std::string(k.key) == "Mac" ? false : x["present"].b());
                }
                if (page == 1) rebuild();
            });
        });
        rebuild();
    }

    float ring_frac() const { return steps.empty() ? 0.f : (std::max(0, step_idx) + step_frac) / float(steps.size()); }
    void go(int p) { page = p; Loop::get().after(0, [this] { rebuild(); }); }

    void apply() {
        std::vector<std::string> add, drop, names, gone;
        for (auto &k : K) {
            if (!have_sup) continue;
            const Json &s = sup[k.key];
            auto pk = pkgs_of(k.key);
            if (want[k.key] && !s["present"].b() && !pk.empty()) { add.insert(add.end(), pk.begin(), pk.end()); names.push_back(k.title); }
            if (!want[k.key] && s["installed"].size()) { for (size_t i = 0; i < s["installed"].size(); i++) drop.push_back(s["installed"][i].s()); gone.push_back(k.title); }
        }
        steps.clear();
        if (!add.empty()) steps.push_back({arg(tr("%1 지원 설치"), sk::join(names, ", ")), "sup-add", "install", sk::join(add, " "), online ? "wait" : "skip"});
        if (!drop.empty()) steps.push_back({arg(tr("%1 지원 제거"), sk::join(gone, ", ")), "sup-drop", "remove", sk::join(drop, " "), "wait"});
        steps.push_back({tr("스토어와 시작 메뉴에 반영"), "sup-apply", "apply", "", "wait"});
        any_fail = false;
        page = 2;
        rebuild();
        run_step(0);
    }
    void set_state(int i, const std::string &st) {
        steps[i].state = st;
        if (st == "fail" || st == "skip") any_fail = true;
        if (page == 2) rebuild();
    }
    void run_step(int i) {
        step_idx = i;
        step_frac = 0;
        if (i >= int(steps.size())) { finish(); return; }
        if (steps[i].state == "skip") { set_state(i, "skip"); run_step(i + 1); return; }   // no network: nothing to download
        set_state(i, "run");
        if (steps[i].kind == "apply") {
            // what really is on the system now: a support whose install failed is not shown as chosen
            auto w = want;
            sk::work::run([w] {
                Json r = sk::support::status(), c = Json::obj();
                for (auto k : sk::support::KEYS) {
                    auto it = w.find(k);
                    bool on = it != w.end() && it->second;
                    c.set(k, on && (!r[k].is_obj() || std::string(k) == "Mac" || r[k]["present"].b()));
                }
                sk::support::set(c);
            }, [this, i] { set_state(i, "ok"); run_step(i + 1); });
            return;
        }
        if (steps[i].kind == "install") inst->install(steps[i].key, "repo", steps[i].pkgs);
        else inst->remove(steps[i].key, "repo", steps[i].pkgs);
    }
    void finish() {
        // Welcome/Done = true: the window no longer opens by itself (delay-welcome --autostart checks it)
        sk::kwrite("delayosrc", "Welcome", "Done", "true");
        page = 3;
        rebuild();
    }

    Label *center_text(Box *b, const std::string &s, float size, Weight w, Tone tone, bool wrap) {
        auto *l = b->add<Label>(s, size, w);
        l->tone = tone;
        l->wrap = wrap;
        l->text_align = Align::Center;
        l->halign = wrap ? Align::Fill : Align::Center;
        return l;
    }

    void rebuild() {
        root->clear();
        ring = nullptr;
        root->add<Spacer>(compact ? 16 : 56, 0);
        // ---- body: 680 wide, centred
        auto *mid = root->add<Box>(Box::Row, 0);
        mid->stretch = 1;
        mid->add<Spacer>(0, 1);
        auto *body = mid->add<Box>(Box::Column, 0);
        body->fixed_w = 680;
        mid->add<Spacer>(0, 1);
        if (page == 1) {
            auto *sc = body->add<Scroll>();
            sc->stretch = 1;
            auto *ch = new Box(Box::Column, 10);
            ch->pad[0] = ch->pad[2] = 6;
            sc->set_content(ch);
            ch->add<Label>(tr("이 PC에서 어떤 앱을 실행할까요?"), compact ? 22 : 28, Weight::SemiBold)->halign = Align::Center;
            auto *subrow = ch->add<Box>(Box::Row, 0);
            subrow->add<Spacer>(0, 1);
            auto *sub = subrow->add<Label>(online ? tr("여러 개를 고를 수 있습니다. 고르지 않은 것은 시스템에서 지워집니다.")
                                                  : tr("인터넷에 연결되어 있지 않습니다. 지우는 것은 지금 할 수 있고, 새로 설치하는 것은 연결된 뒤에 다시 고르세요."), 14);
            sub->tone = Tone::Secondary;
            sub->wrap = true;
            sub->text_align = Align::Center;
            float sw = preferred(sub, 10000).w;
            sub->fixed_w = std::min(600.f, sw);
            subrow->add<Spacer>(0, 1);
            ch->add<Spacer>(4, 0);
            for (auto &k : K) {
                std::string key = k.key;
                auto *card = ch->add<Card>([this, key] { want[key] = !want[key]; rebuild(); });
                card->sel = want[key];
                auto *cb = card->add<CheckBox>("", want[key], [this, key](bool on) { want[key] = on; Loop::get().after(0, [this] { rebuild(); }); });
                cb->valign = Align::Center;
                card->adopt(new Tile(k.icon, k.col));
                auto *col = card->add<Box>(Box::Column, 4);
                col->stretch = 1;
                col->valign = Align::Center;
                auto *tr_ = col->add<Box>(Box::Row, 8);
                tr_->add<Label>(k.title, 15, Weight::SemiBold);
                bool has = have_sup && sup[k.key].is_obj() && (key == "Mac" || sup[k.key]["present"].b());
                if (has && key != "Mac") tr_->adopt(new Pill());
                // P3: "1 GB" stays on one line at 150 % ("(약 1" / "GB)." broke apart)
                std::string desc = k.desc;
                for (size_t p; (p = desc.find("1 GB")) != std::string::npos;) desc.replace(p, 4, "1\u00A0GB");
                auto *d = col->add<Label>(desc, 13);
                d->tone = Tone::Secondary;
                d->wrap = true;
            }
        } else {
            body->add<Spacer>(0, 1);
            if (page == 0) {
                auto *c = body->add<Box>(Box::Column, 14);
                c->adopt(new Pic(LOGO, 84));
                center_text(c, tr("DelayOS에 오신 것을 환영합니다"), 28, Weight::SemiBold, Tone::Primary, false);
                center_text(c, tr("이 PC에서 실행할 앱 종류를 고르세요. 고른 것만 설치되고 나머지는 지워져 시스템이 가벼워집니다. 나중에 시작 메뉴의 '앱 지원'에서 언제든 바꿀 수 있습니다."),
                            14, Weight::Normal, Tone::Secondary, true);
                c->add<Spacer>(8, 0);
                auto *b = new BigBtn(tr("시작하기"), "go-next", true, [this] { go(1); });
                b->fixed_w = 170;
                b->fixed_h = 46;
                b->halign = Align::Center;
                c->adopt(b);
            } else if (page == 2) {
                auto *c = body->add<Box>(Box::Column, 18);
                ring = new Ring();
                ring->frac = ring_frac();
                c->adopt(ring);
                center_text(c, tr("앱 지원을 바꾸고 있습니다"), 18, Weight::SemiBold, Tone::Primary, false);
                auto *list = c->add<Box>(Box::Column, 10);
                list->halign = Align::Center;
                for (auto &s : steps) {
                    auto *r = list->add<Box>(Box::Row, 10);
                    if (s.state == "run") { auto *sp = r->add<settings::Spinner>(18); sp->fixed_w = 22; sp->valign = Align::Center; }
                    else r->adopt(new StepMark(s.state));
                    auto *l = r->add<Label>(s.label + (s.state == "fail" ? tr(" — 하지 못했습니다") : s.state == "skip" ? tr(" — 인터넷 연결이 필요합니다") : ""), 14);
                    l->valign = Align::Center;
                    l->tone = s.state == "wait" ? Tone::Muted : Tone::Primary;
                }
            } else {
                auto *c = body->add<Box>(Box::Column, 14);
                auto *mark = c->add<Box>(Box::Row, 0);
                mark->halign = Align::Center;
                class Big : public Widget {
                public:
                    explicit Big(bool f) : fail(f) { fixed_w = fixed_h = 72; }
                    bool fail;
                    void paint(Canvas &cv, const Rect &) override {
                        cv.round(rect, 36, fail ? Color{230, 77, 77, 46} : th().accentSoft());
                        settings::draw_tinted(cv, fail ? "g:cross" : "g:check", rect.x + 21, rect.y + 21, 30, fail ? Color::rgb(0xE5484D) : th().accent);
                    }
                };
                mark->adopt(new Big(any_fail));
                center_text(c, any_fail ? tr("일부를 바꾸지 못했습니다") : tr("모두 준비되었습니다"), 26, Weight::SemiBold, Tone::Primary, false);
                center_text(c, any_fail ? tr("인터넷 연결을 확인한 뒤 시작 메뉴의 '앱 지원'에서 다시 시도하세요.")
                                        : tr("앱은 딜레이스토어에서 설치하세요. 앱 지원은 시작 메뉴의 '앱 지원'에서 언제든 바꿀 수 있습니다."),
                            14, Weight::Normal, Tone::Secondary, true);
            }
            body->add<Spacer>(0, 1);
        }
        root->add<Spacer>(compact ? 10 : 24, 0);
        // ---- bottom row (32 px from the edges)
        auto *bot = root->add<Box>(Box::Row, 10);
        bot->fixed_h = 40;
        bot->pad[1] = bot->pad[3] = 32;
        if (page <= 1 && first_run) {
            auto *skip = new Link(tr("나중에"), 13, [] { sk::kwrite("delayosrc", "Welcome", "Done", "true"); app::quit(0); });
            skip->valign = Align::End;   // QML: anchored to the bottom margin, not centred on the buttons
            bot->adopt(skip);
        }
        if (page == 3) {
            auto *st = bot->add<Button>(tr("딜레이스토어 열기"), [] { sk::detach({"delay-store"}); });
            st->glyph = "bag";
            st->fixed_h = 36;
            st->valign = Align::Center;
        }
        bot->add<Spacer>(0, 1);
        apply_btn = nullptr;
        if (page == 1 || page == 3) {
            if (page == 1 && first_run) {
                auto *bk = new BigBtn(tr("뒤로"), "", false, [this] { go(0); });
                bk->fixed_w = 96;
                bot->adopt(bk);
            }
            apply_btn = new BigBtn(page == 1 ? tr("적용") : tr("완료"), page == 3 ? "g:check" : "go-next", true,
                                   [this] { if (page == 1) apply(); else app::quit(0); });
            apply_btn->ready = page != 1 || have_sup;
            bot->adopt(apply_btn);
        }
        root->add<Spacer>(compact ? 14 : 32, 0);
    }
};

// ================================================================ live medium (org.delayos.LiveWelcome)
class LiveTile : public Box {
public:
    LiveTile(bool primary, std::function<void()> fn) : Box(Column, 8), primary(primary), fn_(std::move(fn)) { fixed_w = 312; fixed_h = 176; padding(22); }
    bool primary, dim = false;
    void paint(Canvas &c, const Rect &dirty) override {
        const auto &t = th();
        float op = dim ? .5f : 1.f;
        Color bg = primary ? (hovered() ? hover_light(t.accent) : t.accent) : (hovered() ? t.cardHover() : t.card());
        c.round(rect, theme::T::rMd, bg.with_alpha(bg.a / 255.f * op));
        if (!primary) c.border(rect, theme::T::rMd, 1, t.rim());
        Box::paint(c, dirty);
    }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == 0x110; }
    void on_click(float, float, int) override { if (fn_) fn_(); }
    uint32_t cursor_shape() const override { return 4; }
    bool focusable() const override { return true; }
    bool on_key(const KeyEvent &e) override { if (e.pressed && (e.sym == 0xff0d || e.sym == 0x20)) { on_click(0, 0, 0); return true; } return false; }
private:
    std::function<void()> fn_;
};

class Live {
public:
    Bg *root = nullptr;
    bool starting = false;
    LiveTile *inst_tile = nullptr, *try_tile = nullptr;
    Label *inst_desc = nullptr;
    void build() {
        root->add<Spacer>(0, 1);
        auto *mid = root->add<Box>(Box::Row, 0);
        mid->add<Spacer>(0, 1);
        auto *col = mid->add<Box>(Box::Column, 12);
        col->fixed_w = 680;
        mid->add<Spacer>(0, 1);
        root->add<Spacer>(0, 1);
        root->add<Spacer>(20, 0);   // verticalCenterOffset -10
        col->adopt(new Pic(LOGO, 72));
        auto *t = col->add<Label>(tr("DelayOS에 오신 것을 환영합니다"), 28, Weight::SemiBold);
        t->halign = Align::Center;
        auto *s = col->add<Label>(tr("이 PC에 DelayOS를 설치하거나, 아무것도 바꾸지 않고 먼저 체험해 보세요."), 14);
        s->tone = Tone::Secondary; s->wrap = true; s->text_align = Align::Center;
        col->add<Spacer>(10, 0);
        auto *row = col->add<Box>(Box::Row, 16);
        row->halign = Align::Center;
        inst_tile = row->add<LiveTile>(true, [this] { install(); });
        inst_tile->adopt(new Pic("delayos-installer", 40, "system-software-install"));
        inst_tile->children().back()->halign = Align::Start;
        auto *l1 = inst_tile->add<Label>(tr("DelayOS 설치"), 18, Weight::SemiBold);
        l1->color = th().textOnAccent();
        inst_desc = inst_tile->add<Label>(tr("이 PC에 설치합니다. 다음 화면에서 설치할 위치를 고릅니다."), 13);
        inst_desc->wrap = true;
        inst_desc->color = th().textOnAccent().with_alpha(.9f);
        try_tile = row->add<LiveTile>(false, [] { app::quit(0); });
        auto *tl = new Tile("g:cursor", th().accent);
        tl->halign = Align::Start;
        try_tile->adopt(tl);
        try_tile->add<Label>(tr("먼저 체험하기"), 18, Weight::SemiBold);
        auto *d2 = try_tile->add<Label>(tr("설치하지 않고 USB에서 그대로 써 봅니다. 나중에 바탕 화면의 'DelayOS 설치' 아이콘으로 설치할 수 있습니다."), 13);
        d2->wrap = true;
        d2->tone = Tone::Secondary;
        col->add<Spacer>(8, 0);
        auto *n1 = col->add<Label>(tr("DelayOS의 언어는 설치할 때 '지역' 단계에서 고를 수 있습니다. 설치하기 전에는 PC의 파일이 바뀌지 않습니다."), 12);
        n1->wrap = true; n1->text_align = Align::Center; n1->tone = Tone::Muted;
        // A Korean screen needs no hint about the Korean boot entry (deliberately not translated: meant for people who read Korean)
        std::string lang = sk::env("LANGUAGE", "");
        if (lang.empty()) lang = sk::env("LC_ALL", "");
        if (lang.empty()) lang = sk::env("LC_MESSAGES", "");
        if (lang.empty()) lang = sk::env("LANG", "");
        if (!sk::starts(lang, "ko")) {
            auto *n2 = col->add<Label>("한국어로 쓰려면 PC를 다시 시작한 뒤 부팅 메뉴에서 \"Start DelayOS in Korean\"을 고르세요(한국어판 ISO는 첫 항목).", 12);
            n2->wrap = true; n2->text_align = Align::Center; n2->tone = Tone::Muted;
        }
    }
    void install() {
        if (starting) return;   // no second installer on a double click
        starting = true;
        sk::detach({"/usr/lib/delayos/delay-install-start"});
        inst_desc->set_text(tr("설치 프로그램을 여는 중…"));
        try_tile->dim = true;
        try_tile->update();
        Loop::get().after(600, [] { app::quit(0); });   // the installer asks for nothing first: the window gives way to it
    }
};
} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    auto has = [&](const char *a) { return std::find(args.begin(), args.end(), a) != args.end(); };
    if (has("--autostart")) {
        // runs at every login: done / skipped / live session -> nothing to show
        if (access("/run/archiso", F_OK) == 0 || sk::kread("delayosrc", "Welcome", "Done", "false") == "true") return 0;
    }
    bool live = has("--live");
    const char *app_id = live ? "org.delayos.LiveWelcome" : "org.delayos.Welcome";
    if (sk::instance::forward(app_id, {})) return 0;
    if (!app::init(argc, argv, nullptr)) return 1;
    int aw = 1280, ah = 800;
    for (auto *o : Wl::get().outputs)
        if (o->lw > 0) { aw = o->lw; ah = o->lh; break; }
    Window *win;
    auto *root = new Bg();
    static Welcome wel;
    static Live lv;
    if (live) {
        win = new Window(tr("DelayOS 설치"), app_id, std::min(820, aw - 40), std::min(560, ah - 40));
        win->set_min_size(640, 480);
        lv.root = root;
        lv.build();
    } else {
        // 128 px less than the screen: the floating dock reserves no space
        win = new Window(tr("앱 지원"), app_id, std::min(1035, aw - 40), std::min(714, ah - 128));
        win->set_min_size(std::min(760, aw - 40), std::min(560, ah - 128));
        wel.root = root;
        wel.compact = ah - 128 < 600;
    }
    g_win = win;
    win->set_root(root);
    sk::instance::listen(app_id, [](std::vector<std::string>, std::string) {});
    if (!live) wel.start();
    win->show();
    int rc = app::run();
    sk::instance::release();
    wel.inst.reset();
    return rc;
}
