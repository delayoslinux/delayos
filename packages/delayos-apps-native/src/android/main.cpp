// 하는 일: 'Android 앱' 창(delay-android-apps)의 C++ 판이에요. Android 설정, F-Droid·.apk 설치, 설치한 앱 목록과
//          실행/제거, 켜짐·꺼짐 상태를 보여 줘요. Android를 켜고 끄는 일은 지금처럼 delay-android-app(파이썬 CLI)이 해요.
// 부르는 곳: /usr/bin/delay-android-apps 가 /usr/lib/delayos/delay-android-apps-native 를 실행해요
//          (DELAY_APPS_PY=1 이면 파이썬/QML 판 apps/android/qml/main.qml).
// Checklist: notes/apps-cpp-S2-android.md (AND-*). Game controls (GameControls.qml) are another session's.
#include "../common/syskit.h"
#include "../common/uikit.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "ui/app.h"
#include "ui/controls.h"
#include "ui/portal.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wl/wl.h"
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <regex>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace ds;
using namespace ds::ui;
using TT = ds::theme::T;
using sk::tr;

namespace {

constexpr int BTN_LEFT = 0x110, BTN_RIGHT = 0x111;
constexpr uint32_t CURSOR_POINTER = 4;     // wp_cursor_shape_device_v1 "pointer"
const char *kAppId = "org.delayos.AndroidApps";
const char *CLI = "delay-android-app";
const char *GLYPHS = "/usr/share/delayos/apps/syskit/qml/DelaySys/glyphs/";
const TT &th() { return theme::get(); }

struct Line {
    TextLayout l;
    const TextLayout &get(const std::string &s, float size, Weight w, float sc, float maxw = 0) {
        if (!l.same(s, size, w, sc, maxw)) l.set(s, size, w, sc, maxw);
        return l;
    }
};
void draw_mid(Canvas &c, const TextLayout &t, float x, float cy, Color col) {
    c.text(t, x, std::round(cy - t.height() / 2 + t.ascent()), col);
}
// SIcon "g:<name>": a DelaySys line glyph file drawn as a mask of col
void draw_g(Canvas &c, const std::string &g, float x, float y, float size, Color col) {
    int px = int(std::lround(size * c.scale()));
    if (pixman_image_t *img = icon::get(std::string(GLYPHS) + g + ".svg", px))
        c.mask(img, int(std::lround(x * c.scale())), int(std::lround(y * c.scale())), col);
}
// a block that appears fades in over the window background (TPageIn without the scale)
void fade_cover(Canvas &c, const Rect &r, float v) {
    if (v < 1) c.fill(r, th().windowBg().with_alpha(1 - v));
}

// ============================================================ SSpinner: a ring with a 0.6 π arc, 900 ms a turn
class Spinner : public Widget {
public:
    explicit Spinner(float size, Color col = {}) : col_(col) { fixed_w = fixed_h = size; }
    ~Spinner() override { if (timer_ >= 0) Loop::get().cancel(timer_); }
    Color col_;
    void paint(Canvas &c, const Rect &) override {
        Color col = col_.a ? col_ : th().accent;
        float s = rect.w, lw = std::max(1.5f, s / 10), r = s / 2 - lw;
        float cx = rect.x + s / 2, cy = rect.y + s / 2;
        // the faint ring: a border of the circle through the stroke's middle
        c.border({cx - r - lw / 2, cy - r - lw / 2, 2 * r + lw, 2 * r + lw}, r + lw / 2, lw, col.with_alpha(.2f));
        float a0 = float(phase_) / 900.f * 6.2831853f;
        int n = std::max(8, int(s * 1.2f));
        for (int k = 0; k <= n; k++) {
            float a = a0 + 1.8849556f * k / n;
            c.round({cx + r * std::cos(a) - lw / 2, cy + r * std::sin(a) - lw / 2, lw, lw}, lw / 2, col);
        }
        if (timer_ < 0) timer_ = Loop::get().after(16, [this] {
            timer_ = -1;
            phase_ = (phase_ + 16) % 900;
            if (visible) update();
        });
    }
private:
    int timer_ = -1, phase_ = 0;
};

// ============================================================ SButton (DelaySys): a pill, accent or soft
class SBtn : public Widget {
public:
    SBtn(std::string text, std::string glyph, bool accent, std::function<void()> fn)
        : text(std::move(text)), glyph(std::move(glyph)), accent(accent), clicked(std::move(fn)) { fixed_h = 28; }
    ~SBtn() override { if (timer_ >= 0) Loop::get().cancel(timer_); }
    std::string text, glyph;
    bool accent;
    bool busy = false;
    std::function<void()> clicked;
    void set_text(const std::string &t) { if (t != text) { text = t; relayout(); } }
    void set_busy(bool b) { if (b != busy) { busy = b; relayout(); } }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return CURSOR_POINTER; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { update(); return b == BTN_LEFT; }
    void on_release(float, float, int) override { update(); }
    void on_click(float, float, int b) override { if (b == BTN_LEFT && enabled && !busy && clicked) clicked(); }
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter || e.sym == XKB_KEY_space) {
            if (!busy && clicked) clicked();
            return true;
        }
        return false;
    }
    Size measure(float) override {
        const auto &t = lay_.get(text, 12.5f, accent ? Weight::SemiBold : Weight::Medium, 1);
        float w = t.width() + ((busy || !glyph.empty()) ? 13 + 6 : 0);
        return {std::max(60.f, std::ceil(w) + 24), fixed_h};
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &T = th();
        bool hov = hovered(), down = pressed() && hov;
        Color bg = accent ? (down ? Color{uint8_t(T.accent.r / 1.15f), uint8_t(T.accent.g / 1.15f), uint8_t(T.accent.b / 1.15f), 255}
                                  : hov ? lighter(T.accent) : T.accent)
                          : (T.dark ? Color::white(hov ? .13f : .08f) : Color::black(hov ? .09f : .05f));
        float o = enabled ? 1.f : .45f;
        c.round(rect, rect.h / 2, bg.with_alpha(o));
        Color fg = accent ? T.textOnAccent() : T.text1();
        fg = fg.with_alpha(o);
        const auto &t = lay_.get(text, 12.5f, accent ? Weight::SemiBold : Weight::Medium, c.scale());
        bool lead = busy || !glyph.empty();
        float w = t.width() + (lead ? 13 + 6 : 0);
        float x = std::round(rect.x + (rect.w - w) / 2), cy = rect.y + rect.h / 2;
        if (busy) paint_spin(c, x, cy, fg);
        else if (!glyph.empty()) draw_g(c, glyph, x, std::round(cy - 6.5f), 13, fg);
        draw_mid(c, t, x + (lead ? 19 : 0), cy, fg);
        if (focus_visible()) theme::focus_ring(c, rect, rect.h / 2);
    }
private:
    Line lay_;
    int timer_ = -1, phase_ = 0;
    static Color lighter(Color a) {   // Qt.lighter(c, 1.08): HSV value × 1.08
        float k = 1.08f;
        uint8_t mx = std::max({a.r, a.g, a.b});
        if (mx * k > 255) k = 255.f / std::max<uint8_t>(mx, 1);
        auto f = [k](uint8_t v) { return uint8_t(std::min(255.f, v * k + .5f)); };
        return {f(a.r), f(a.g), f(a.b), a.a};
    }
    // the 12 px SSpinner in the text colour
    void paint_spin(Canvas &c, float x, float cy, Color col) {
        float s = 12, lw = 1.5f, r = s / 2 - lw, cx = x + s / 2 + .5f;
        c.border({cx - r - lw / 2, cy - r - lw / 2, 2 * r + lw, 2 * r + lw}, r + lw / 2, lw, col.with_alpha(.2f));
        float a0 = float(phase_) / 900.f * 6.2831853f;
        for (int k = 0; k <= 14; k++) {
            float a = a0 + 1.8849556f * k / 14;
            c.round({cx + r * std::cos(a) - lw / 2, cy + r * std::sin(a) - lw / 2, lw, lw}, lw / 2, col);
        }
        if (timer_ < 0) timer_ = Loop::get().after(16, [this] { timer_ = -1; phase_ = (phase_ + 16) % 900; if (busy && visible) update(); });
    }
};

// ============================================================ text helpers
// one line, cut at the end with "…"
class ElideLabel : public Widget {
public:
    ElideLabel(float size, Tone tone) : size_(size), tone_(tone) {}
    void set_text(const std::string &t) { if (t != text_) { text_ = t; update(); } }
    Color color{};
    Size measure(float avail_w) override { return {avail_w, std::ceil(lay_.get("Ag", size_, Weight::Normal, 1).height())}; }
    void paint(Canvas &c, const Rect &) override {
        const auto &t = lay_.get(text_, size_, Weight::Normal, c.scale(), rect.w);
        Color col = color.a ? color : tone_ == Tone::Secondary ? th().text2() : th().text1();
        draw_mid(c, t, rect.x, rect.y + rect.h / 2, col);
    }
private:
    std::string text_;
    float size_;
    Tone tone_;
    Line lay_;
};

// a Box that fades in when it becomes visible (TPageIn)
class FadeBox : public Box {
public:
    explicit FadeBox(bool horizontal, float spacing) : Box(horizontal ? Box::Row : Box::Column, spacing) {}
    Anim in{1};
    void show(bool on) {
        if (on == visible) return;
        visible = on;
        if (on && th().motion > 0) { in.set(0); in.go(this, 1, TT::pageMs); }
        relayout();
    }
    void paint(Canvas &c, const Rect &d) override {
        Box::paint(c, d);
        fade_cover(c, rect, in.v());
    }
};

// the power sentence: a new text settles in (opacity 0.35 -> 1, 6 px up, swapMs)
class SwapLabel : public Label {
public:
    SwapLabel() : Label({}, 12) { tone = Tone::Secondary; wrap = true; }
    Anim in{1};
    void swap(const std::string &t) {
        if (t == text()) return;
        bool first = text().empty();
        set_text(t);
        if (!first && th().motion > 0) { in.set(0); in.go(this, 1, TT::swapMs); }
    }
    void paint(Canvas &c, const Rect &d) override {
        float v = in.v();
        Rect keep = rect;
        rect.y += std::round(6 * (1 - v));
        Label::paint(c, d);
        rect = keep;
        if (v < 1) c.fill(rect, th().windowBg().with_alpha(.65f * (1 - v)));
    }
};

// ============================================================ the green logo (52 px, gradient, phone outline)
class Logo : public Widget {
public:
    Logo() { fixed_w = fixed_h = 52; }
    void paint(Canvas &c, const Rect &) override {
        Color top = Color::rgb(0x3DCB83), bot = Color::rgb(0x1B8C4F);
        // the anti-aliased shape in the middle colour, then the gradient row by row inside the rounded corners
        c.round(rect, 12, {uint8_t((top.r + bot.r) / 2), uint8_t((top.g + bot.g) / 2), uint8_t((top.b + bot.b) / 2), 255});
        float step = 1.f / c.scale();
        for (float y = 0; y < 52; y += step) {
            float k = (y + step / 2) / 52;
            auto mix = [k](uint8_t a, uint8_t b) { return uint8_t(a + (b - a) * k + .5f); };
            float d = y + step / 2 < 12 ? 12 - (y + step / 2) : y + step / 2 > 40 ? y + step / 2 - 40 : 0;
            float in = d > 0 ? 12 - std::sqrt(std::max(0.f, 144 - d * d)) : 0;
            in = std::ceil(in * c.scale()) / c.scale();
            c.fill({rect.x + in, rect.y + y, 52 - 2 * in, step}, {mix(top.r, bot.r), mix(top.g, bot.g), mix(top.b, bot.b), 255});
        }
        c.border(rect, 12, 1, Color::white(.18f));
        Rect ph{rect.x + 15, rect.y + 9, 22, 34};
        c.border(ph, 5, 2, Color::rgb(0x0F4D2B));
        // 2 x 3 grid of 6 px dots, spacing 2, centred
        float gx = ph.x + (22 - 14) / 2, gy = ph.y + (34 - 22) / 2;
        for (int i = 0; i < 6; i++)
            c.round({gx + (i % 2) * 8, gy + (i / 2) * 8, 6, 6}, 1.5f, Color::rgb(0xB9F5D0));
    }
};

// ============================================================ data
struct St { bool installed = true, initialized = true, running = false, keep = false, fdroid = false; };
struct AppE {
    std::string pkg, name, icon;
    bool system = false, layout = false;
    bool operator==(const AppE &o) const {
        return pkg == o.pkg && name == o.name && icon == o.icon && system == o.system && layout == o.layout;
    }
};
std::string apps_dir() { return sk::data_home() + "/applications"; }
std::string conf_path() { return sk::config_home() + "/delayos/android.json"; }

// androidctl.session_pid(): a `python3 /usr/bin/waydroid session start` of this user (a /proc walk, nothing spawned)
bool session_running() {
    uid_t me = getuid();
    DIR *d = opendir("/proc");
    if (!d) return false;
    bool found = false;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        std::string p = std::string("/proc/") + e->d_name;
        struct stat s;
        if (stat(p.c_str(), &s) != 0 || s.st_uid != me) continue;
        std::string cl;
        if (!sk::read_file(p + "/cmdline", cl, 4096)) continue;
        auto a = sk::split(cl, '\0');
        if (a.size() > 3 && (sk::ends(a[0], "python3") || sk::ends(a[0], "python")) && sk::ends(a[1], "waydroid") &&
            a[2] == "session" && a[3] == "start") { found = true; break; }
    }
    closedir(d);
    return found;
}
St read_status() {
    St s;
    s.installed = sk::have("waydroid");
    s.initialized = sk::exists("/var/lib/waydroid/images/system.img") && sk::exists("/var/lib/waydroid/images/vendor.img");
    s.running = session_running();
    s.keep = sk::Json::parse(sk::read_file(conf_path()))["keepRunning"].truthy();
    s.fdroid = sk::exists(apps_dir() + "/waydroid.org.fdroid.fdroid.desktop");
    return s;
}
std::vector<AppE> read_apps() {
    std::vector<AppE> res;
    std::string gc = sk::config_home() + "/delayos/gamecontrols/";
    for (const auto &path : sk::glob_ext(apps_dir(), ".desktop")) {
        std::string base = sk::basename(path);
        if (!sk::starts(base, "waydroid.")) continue;
        bool ok = false;
        auto ini = sk::read_ini(path, &ok);
        if (!ok || !ini.group("Desktop Entry")) continue;
        AppE a;
        a.pkg = base.substr(9, base.size() - 9 - 8);
        a.name = ini.get("Desktop Entry", "Name");
        if (a.name.empty()) a.name = a.pkg;
        a.system = sk::lower(ini.get("Desktop Entry", "NoDisplay")) == "true";
        a.icon = ini.get("Desktop Entry", "Icon");
        if (a.icon.empty()) a.icon = "android";
        a.layout = sk::exists(gc + a.pkg + ".json");
        res.push_back(std::move(a));
    }
    std::stable_sort(res.begin(), res.end(), [](const AppE &x, const AppE &y) {
        if (x.system != y.system) return !x.system;
        return sk::lower(x.name) < sk::lower(y.name);
    });
    return res;
}
void set_keep(bool on) {
    bool ok = false;
    auto j = sk::Json::parse(sk::read_file(conf_path()), &ok);
    if (!ok || !j.is_obj()) j = sk::Json::obj();
    j.set("keepRunning", on);
    sk::mkdirs(sk::dirname(conf_path()));
    sk::write_file(conf_path(), j.dump() + "\n");
}

class Root;
Root *g_root = nullptr;
Window *g_win = nullptr;

// ============================================================ app tile (128 x 120)
class Tile : public Widget {
public:
    AppE a;
    bool launching = false;
    Anim in{1};
    std::function<void(const AppE &)> launch;
    std::function<void(const AppE &, float, float)> context;
    explicit Tile(AppE e) : a(std::move(e)) { fixed_w = 128; fixed_h = 120; }
    bool focusable() const override { return true; }
    uint32_t cursor_shape() const override { return CURSOR_POINTER; }
    void on_hover(bool) override { update(); }
    bool on_press(float, float, int b) override { return b == BTN_LEFT || b == BTN_RIGHT; }
    void on_click(float x, float y, int b) override {
        if (b == BTN_RIGHT) { if (context) context(a, x, y); return; }
        if (b == BTN_LEFT && launch) launch(a);
    }
    bool on_key(const KeyEvent &e) override {
        if (!e.pressed) return false;
        if (e.sym == XKB_KEY_Return || e.sym == XKB_KEY_KP_Enter || e.sym == XKB_KEY_space) { if (launch) launch(a); return true; }
        if (e.sym == XKB_KEY_Menu && context) { context(a, rect.x + rect.w / 2, rect.y + rect.h / 2); return true; }
        return false;
    }
    void rise(int index) {   // first list: 35 % and 8 px down, then up one after the other
        if (th().motion <= 0) return;
        in.set(0);
        Loop::get().after(std::min(index, 12) * TT::staggerMs, [this] { in.go(this, 1, TT::listMs); });
    }
    void paint(Canvas &c, const Rect &) override {
        const auto &T = th();
        float v = in.v();
        float o = (a.system ? .75f : 1.f) * (.35f + .65f * v);
        Rect r = rect;
        r.y += std::round(8 * (1 - v));
        Color bg = hovered() ? T.cardHover() : T.card();
        c.round(r, 10, bg.with_alpha(o));
        // SAppIcon 48 px at y 16; fallback theme icon "android"
        int px = int(std::lround(48 * c.scale()));
        pixman_image_t *img = icon::get(a.icon, px);
        if (!img) img = icon::get("android", px);
        if (img) c.image(img, std::round(r.x + 40), r.y + 16, o);
        const auto &t = name_.get(a.name, 12, Weight::Normal, c.scale(), 128 - 16);
        c.text(t, std::round(r.x + (128 - t.width()) / 2), std::round(r.y + 74 + t.ascent()), T.text1().with_alpha(o));
        if (a.layout) {
            const auto &g = badge_.get(tr("게임 컨트롤"), 10, Weight::Normal, c.scale());
            c.text(g, std::round(r.x + (128 - g.width()) / 2), std::round(r.y + 92 + g.ascent()), T.accent.with_alpha(o));
        }
        if (launching) paint_spin(c, r.x + 128 - 8 - 14, r.y + 8);
        if (focus_visible()) theme::focus_ring(c, r, 10);
    }
private:
    Line name_, badge_;
    int timer_ = -1, phase_ = 0;
    void paint_spin(Canvas &c, float x, float y) {
        const auto &T = th();
        float s = 14, lw = 1.5f, r = s / 2 - lw, cx = x + s / 2, cy = y + s / 2;
        c.border({cx - r - lw / 2, cy - r - lw / 2, 2 * r + lw, 2 * r + lw}, r + lw / 2, lw, T.accent.with_alpha(.2f));
        float a0 = float(phase_) / 900.f * 6.2831853f;
        for (int k = 0; k <= 16; k++) {
            float an = a0 + 1.8849556f * k / 16;
            c.round({cx + r * std::cos(an) - lw / 2, cy + r * std::sin(an) - lw / 2, lw, lw}, lw / 2, T.accent);
        }
        if (timer_ < 0) timer_ = Loop::get().after(16, [this] { timer_ = -1; phase_ = (phase_ + 16) % 900; if (launching && visible) update(); });
    }
public:
    ~Tile() override { if (timer_ >= 0) Loop::get().cancel(timer_); }
};

// Flow: tiles left to right, wrapped, spacing 10
class Flow : public Widget {
public:
    float gap = 10;
    Size measure(float avail_w) override {
        int n = 0;
        for (auto *k : kids_) if (k->visible) n++;
        if (!n) return {avail_w, 0};
        int cols = std::max(1, int((avail_w + gap) / (128 + gap)));
        int rows = (n + cols - 1) / cols;
        return {avail_w, rows * 120 + (rows - 1) * gap};
    }
    void arrange() override {
        int cols = std::max(1, int((rect.w + gap) / (128 + gap))), i = 0;
        for (auto *k : kids_) {
            if (!k->visible) continue;
            k->place({rect.x + (i % cols) * (128 + gap), rect.y + (i / cols) * (120 + gap), 128, 120});
            i++;
        }
    }
};

// ============================================================ the window content
class Root : public Box {
public:
    St st;
    std::vector<AppE> apps;
    bool loading = true;
    std::string job, line;
    float frac = -1;
    std::string launching;
    int job_id = -1;

    Root() : Box(Box::Column, 6) {
        pad[0] = 24; pad[1] = 32; pad[2] = 24; pad[3] = 32;
        // header
        auto *hdr = add<Box>(Box::Row, 16);
        hdr->pad[2] = 10;
        hdr->add<Logo>();
        auto *hc = hdr->add<Box>(Box::Column, 2);
        hc->stretch = 1;
        hc->valign = Align::Center;
        hc->add<Label>(tr("Android 앱"), 28, Weight::SemiBold);
        auto *sub = hc->add<Label>(tr("DelayOS에서 Android 앱 실행: F-Droid에서 앱을 받거나 .apk 파일을 설치하세요. 앱마다 별도 창으로 열립니다."), 13);
        sub->tone = Tone::Secondary;
        sub->wrap = true;

        // setup card
        setup_ = add<FadeBox>(false, 10);
        setup_->bg = th().card();
        setup_->radius = 10;
        setup_->padding(20);
        setup_title_ = setup_->add<Label>("", 17, Weight::SemiBold);
        auto *body = setup_->add<Label>(tr("Android를 한 번 내려받습니다(약 1 GB, Google 앱 없음). 그다음부터는 Android 앱이 각각 일반 창으로 열리고, 마지막 Android 창을 닫으면 Android도 꺼져 메모리를 쓰지 않습니다."), 13);
        body->tone = Tone::Secondary;
        body->wrap = true;
        setup_prog_ = setup_->add<ProgressBar>();
        setup_line_ = setup_->add<ElideLabel>(11.5f, Tone::Secondary);
        auto *sb = setup_->add<Box>(Box::Row, 0);
        setup_btn_ = sb->add<SBtn>("", "", true, [this] { if (!st.installed) install_waydroid(); else setup(); });
        setup_btn_->fixed_h = 34;
        sb->add<Spacer>(0, 1);

        // actions
        actions_ = add<FadeBox>(true, 8);
        fdroid_btn_ = actions_->add<SBtn>("", "bag", true, [this] {
            if (st.fdroid) launch_app("org.fdroid.fdroid");
            else fdroid();
        });
        auto *apk = actions_->add<SBtn>(tr(".apk 설치"), "apk", false, [this] { pick_apk(); });
        apk_btn_ = apk;
        auto *full = actions_->add<SBtn>(tr("전체 Android 화면"), "monitor", false, [] { sk::detach({CLI, "full-ui"}); });
        auto *gcb = actions_->add<Spacer>(0, 1);
        (void)gcb;
        auto *gc = actions_->add<SBtn>(tr("게임 컨트롤"), "gamepad", false, [] { sk::detach({"delay-settings", "keymapping"}); });
        for (SBtn *b : {fdroid_btn_, apk, full, gc}) b->fixed_h = 34;

        // F-Droid / .apk progress
        jobbox_ = add<FadeBox>(false, 4);
        job_prog_ = jobbox_->add<ProgressBar>();
        job_line_ = jobbox_->add<ElideLabel>(12, Tone::Secondary);

        // power row
        power_ = add<FadeBox>(true, 10);
        power_text_ = power_->add<SwapLabel>();
        power_text_->stretch = 1;
        power_text_->valign = Align::Center;
        stop_btn_ = power_->add<SBtn>(tr("지금 끄기"), "", false, [this] { stop_android(); });
        stop_btn_->valign = Align::Center;
        keep_ = power_->add<Toggle>(false, [this](bool on) {
            sk::work::run([on] { set_keep(on); }, [this] { load(); });
        });
        keep_->valign = Align::Center;
        auto *kl = power_->add<Label>(tr("창을 닫아도 계속 켜 두기"), 12);
        kl->tone = Tone::Secondary;
        kl->valign = Align::Center;

        // app list
        hdr_box_ = add<Box>(Box::Column, 0);
        hdr_box_->pad[0] = 16;
        hdr_box_->pad[2] = 4;
        list_hdr_ = hdr_box_->add<Label>("", 13, Weight::SemiBold);
        empty_ = add<FadeBox>(false, 0);
        empty_text_ = empty_->add<Label>("", 13);
        empty_text_->tone = Tone::Secondary;
        empty_text_->wrap = true;
        spin_ = add<Spinner>(24.f);
        spin_->halign = Align::Center;
        flow_ = add<Flow>();
        sync();
    }

    // ---------------------------------------------------------------- state
    void load() {
        loading = true;
        sync();
        auto *res = new std::pair<St, std::vector<AppE>>();
        bool *have_apps = new bool(false);
        sk::work::run([res, have_apps] {
            res->first = read_status();
            if (res->first.initialized) { res->second = read_apps(); *have_apps = true; }
        }, [this, res, have_apps] {
            st = res->first;
            loading = false;
            if (*have_apps && res->second != apps) {
                bool first = apps.empty();
                apps = std::move(res->second);
                build_tiles(first);
            }
            delete res;
            delete have_apps;
            sync();
        });
    }
    void build_tiles(bool rise) {
        flow_->clear();
        int i = 0;
        for (const auto &a : apps) {
            auto *t = flow_->add<Tile>(a);
            t->launching = a.pkg == launching;
            t->launch = [this](const AppE &e) { launch_app(e.pkg); };
            t->context = [this](const AppE &e, float x, float y) { context_menu(e, x, y); };
            if (rise) t->rise(i);
            i++;
        }
        flow_->relayout();
    }
    void set_launching(const std::string &pkg) {
        launching = pkg;
        for (auto *k : flow_->children()) {
            auto *t = static_cast<Tile *>(k);
            bool on = t->a.pkg == pkg;
            if (on != t->launching) { t->launching = on; t->update(); }
        }
    }
    // every visible block and text from the state (the QML bindings)
    void sync() {
        bool job_init = job == "init";
        setup_->show(!st.installed || !st.initialized || job_init);
        setup_title_->set_text(!st.installed ? tr("Android 앱 지원이 설치되어 있지 않습니다") : tr("Android 설정"));
        bool running_job = !job.empty();
        setup_prog_->visible = running_job;
        setup_line_->visible = running_job;
        setup_btn_->visible = !running_job;
        setup_btn_->set_text(!st.installed ? tr("설치") : tr("Android 설정"));
        prog(setup_prog_);
        setup_line_->set_text(line);

        actions_->show(st.initialized && !job_init);
        fdroid_btn_->set_text(st.fdroid ? "F-Droid" : tr("F-Droid 설치"));
        fdroid_btn_->set_busy(job == "fdroid");
        apk_btn_->set_busy(job == "apk");
        jobbox_->show(job == "apk" || job == "fdroid");
        prog(job_prog_);
        job_line_->set_text(line);

        power_->show(st.initialized && job.empty());
        power_text_->swap(st.running ? tr("Android가 켜져 있습니다. 마지막 Android 창을 닫으면 자동으로 꺼집니다.")
                                     : tr("Android는 꺼져 있고 메모리를 쓰지 않습니다. 앱을 열면 자동으로 켜집니다."));
        stop_btn_->visible = st.running;
        if (keep_->checked() != st.keep) keep_->set_checked(st.keep, false);

        hdr_box_->visible = st.initialized;
        int n = 0;
        for (const auto &a : apps) if (!a.system) n++;
        list_hdr_->set_text(tr("내 앱") + (apps.empty() ? std::string() : " (" + std::to_string(n) + ")"));
        empty_->show(st.initialized && !loading && apps.empty());
        empty_text_->set_text(st.running ? tr("아직 설치한 앱이 없습니다. F-Droid에서 설치하거나 .apk 파일을 설치하세요.")
                                         : tr("Android가 꺼져 있습니다. 앱을 열면 자동으로 시작됩니다."));
        spin_->visible = loading;
        relayout();
        update();
    }
    void prog(ProgressBar *p) {
        p->indeterminate = frac < 0;
        p->set_value(std::max(0.f, frac));
        p->update();
    }

    // ---------------------------------------------------------------- jobs (one at a time)
    bool busy() {
        if (job.empty()) return false;
        g_win->toast(tr("다른 작업이 진행 중이에요"), "cross");
        return true;
    }
    void start_job(const std::string &kind, const std::string &first_line, std::vector<std::string> argv) {
        job = kind;
        line = first_line;
        frac = -1;
        sync();
        job_id = sk::work::spawn(argv, [this](std::string_view l) { on_line(std::string(l)); },
                                 [this, kind](int rc) { on_done(kind, rc); });
        if (job_id < 0) on_done(kind, 127);
    }
    void setup() { if (!busy()) start_job("init", tr("Android를 내려받는 중… (약 1 GB)"), {"pkexec", "/usr/lib/delayos/delay-android-helper", "init"}); }
    void fdroid() { if (!busy()) start_job("fdroid", tr("F-Droid를 준비하는 중…"), {CLI, "fdroid"}); }
    void install_apk(const std::string &p) { if (!busy()) start_job("apk", tr("앱을 설치하는 중…"), {CLI, "install", p}); }
    void install_waydroid() { if (!busy()) start_job("pkg", tr("설치를 준비하는 중…"), {"pkexec", "/usr/lib/delayos/delay-sys-helper", "install", "waydroid"}); }
    void on_line(const std::string &l) {
        static const std::regex at(R"(^@@ (\d+) (.*)$)"), mb(R"((\d+(?:\.\d+)?) MB/(\d+(?:\.\d+)?) MB)"), pct(R"((\d{1,3}(?:\.\d+)?)\s*%)");
        std::smatch m;
        if (std::regex_match(l, m, at)) {
            frac = std::min(1.f, float(std::atoi(m[1].str().c_str())) / 100);
            line = m[2].str();
        } else {
            line = l;
            if (std::regex_search(l, m, mb)) frac = std::min(1.f, float(std::atof(m[1].str().c_str()) / std::atof(m[2].str().c_str())));
            else if (std::regex_search(l, m, pct)) frac = std::min(1.f, float(std::atof(m[1].str().c_str())) / 100);
        }
        prog(setup_prog_);
        prog(job_prog_);
        setup_line_->set_text(line);
        job_line_->set_text(line);
    }
    void on_done(const std::string &kind, int code) {
        job.clear();
        job_id = -1;
        if (kind == "init" && code == 0) sk::detach({CLI, "sync"});
        std::string msg = code == 0 ? (kind == "init" ? tr("Android 설정을 마쳤습니다") : kind == "pkg" ? tr("설치했습니다")
                                                       : tr("설치했습니다. 시작 메뉴에도 표시됩니다."))
                                    : (kind == "init" && code == 28 ? tr("저장 공간이 부족합니다. Android에는 약 1.5 GB가 필요합니다.")
                                                                    : tr("완료하지 못했습니다"));
        g_win->toast(msg, code == 0 ? "check" : "cross");
        load();
    }

    // ---------------------------------------------------------------- actions
    void launch_app(const std::string &pkg) {
        set_launching(pkg);
        sk::work::run([pkg] { sk::sh({CLI, "launch", pkg}, 200); }, [this] { set_launching(""); load(); });
    }
    void uninstall(const std::string &pkg) {
        set_launching(pkg);
        auto *ok = new bool(false);
        sk::work::run([pkg, ok] { *ok = sk::sh({CLI, "remove", pkg}, 150).rc == 0; }, [this, ok] {
            set_launching("");
            g_win->toast(*ok ? tr("제거했습니다") : tr("제거하지 못했습니다"), *ok ? "check" : "cross");
            delete ok;
            load();
        });
    }
    void stop_android() {
        sk::work::run([] { sk::sh({CLI, "stop"}, 90); }, [this] { load(); });
    }
    void context_menu(const AppE &a, float x, float y) {
        std::string pkg = a.pkg;
        MenuItem open, rm;
        open.text = tr("열기");
        open.fn = [this, pkg] { launch_app(pkg); };
        rm.text = tr("제거");
        rm.fn = [this, pkg] { uninstall(pkg); };
        rm.enabled = !a.system;
        Menu::popup(g_win, x, y, {open, rm}, 160);
    }
    void pick_apk() {
        portal::ChooserOptions o;
        o.title = tr("Android 앱 선택");
        o.filters = {{tr("Android 앱 (*.apk)"), {"*.apk"}}};
        portal::choose_file(o, [this](std::vector<std::string> uris) {
            if (uris.empty()) return;
            std::string p = portal::uri_to_path(uris[0]);
            if (!p.empty()) install_apk(p);
        });
    }

private:
    FadeBox *setup_, *actions_, *jobbox_, *power_, *empty_;
    Box *hdr_box_;
    Label *setup_title_, *list_hdr_, *empty_text_;
    ProgressBar *setup_prog_, *job_prog_;
    ElideLabel *setup_line_, *job_line_;
    SBtn *setup_btn_, *fdroid_btn_, *apk_btn_, *stop_btn_;
    SwapLabel *power_text_;
    Toggle *keep_;
    Spinner *spin_;
    Flow *flow_;
};

} // namespace

int main(int argc, char **argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (sk::instance::forward(kAppId, args)) return 0;
    if (!app::init(argc, argv, nullptr)) return 1;
    // 900 x min(640, available height - 40), min 640 x 460
    // kept inside a small screen too (150 % on 1280x800 = 853x533 logical)
    int h = 640, w = 900, avail_h = 800 - 48 - 40, avail_w = 1280 - 40;
    for (auto *o : Wl::get().outputs)
        if (o->lh > 0) { avail_h = o->lh - 48 - 40; avail_w = o->lw - 40; break; }
    h = std::min(640, avail_h);
    w = std::min(w, avail_w);
    h = std::max(std::min(460, avail_h), h);
    auto *win = new Window(tr("Android 앱"), kAppId, w, h);
    g_win = win;
    win->set_min_size(std::min(640, avail_w), std::min(460, avail_h));
    auto *root = new Root();
    g_root = root;
    auto *sc = new Scroll();
    sc->set_content(root);
    win->set_root(sc);
    sk::instance::listen(kAppId, [root](std::vector<std::string>, std::string) {
        // a second launch (start menu, or delay-android-app when Android is not ready): the state may have changed
        // TODO(libdelayui 0.2): Window::activate(token) to raise the window (AND-FIX-01)
        root->load();
    });
    win->show();
    root->load();
    int rc = app::run();
    sk::instance::release();
    return rc;
}
