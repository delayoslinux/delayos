// 하는 일: 바 오른쪽 그룹(트레이 · 상태 · 입력기 · 시계)의 S3 칸들 (SA-01..29, 독/작업 표시줄 모드):
//            270 Delay Engine 표시 (Windows 앱이 떠 있을 때만), 280 소리 · 배터리, (300.. 트레이, 한/A 맨 끝), 990 네트워크,
//            100 종 (맨 왼쪽) (방해 금지면 강조색). 누르면 제어 센터, 오른쪽 클릭은 작은 바 메뉴(CM-40).
//          독 레이아웃(위 막대)은 QML 순서: 940 Delay Engine, 950 ⚡ 전원 프로필, 960 종·블루투스(켜졌을 때만),
//            970 [네트워크 소리 배터리]. 각 칸은 한쪽 레이아웃에만 보이고 다른 쪽에선 폭 0.
//          처음 만들어질 때 S3 의 모든 백엔드(알림 서버, OSD, 상태 구독)를 켜요 (s3::boot).
// 부르는 곳: bar (StatusReg 로 등록, 모니터마다 하나씩 만들어져요).
#include "bar/bar.h"
#include "bar/tasks.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "bus/bus.h"
#include "notify/server.h"
#include "power/menu.h"
#include "session/kit.h"
#include "session/session.h"
#include "tray/state.h"
#include "ui/popup.h"
#include <cmath>
#include <ctime>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <linux/input-event-codes.h>
#include <memory>

namespace ds::s3 {
void boot();   // s3.cpp

namespace {
Color fg() { return theme::get().dark ? text1() : Color::rgb(0x1F1F23); }
Color btn_bg(bool active, bool hover, bool press) {
    bool d = theme::get().dark;
    if (active) return d ? Color::white(.12f) : Color::black(.08f);
    if (press) return d ? Color::white(.10f) : Color::black(.08f);
    if (hover) return d ? Color::white(.06f) : Color::black(.05f);
    return {};
}
// dock layout (top bar, SA-05/09/10): the QML top-bar order [tray 한/A] [Engine] [zap] [bell/BT when on] [network volume battery]
// [date time]; taskbar and split keep [bell] [volume battery] [tray 한/A] [network] [clock]. Each item is registered for
// one of the two orders and is 0 wide in the other.
bool dock_layout() { return bar::layout_name() == "dock"; }
// QML: the status applet starts 12 px further from the tray than our row (applet gap): the first dock item carries it
constexpr float kLead = 12;
constexpr float kG = 15;   // QML top bar glyphSize
int g_win_n = 0;   // Windows apps shown by the dock Engine item (it is first when > 0)
bool popup_open(const char *n) {
    Popup *p = popups::get(n, false);
    return p && p->visible();
}
// opened by Win+A: the whole group lit; by Win+N: the bell only (global retest M19); by a button: that button
bool cc_lit(const void *who, bool bell = false) {
    if (!popup_open("controlcenter")) return false;
    const void *op = cc_opener();
    if (op == cc_notes_opener()) return bell;
    return !op || op == who;
}

// ---- CM-40: the small bar menu of the status area
std::unique_ptr<Menu> g_bar_menu;
void bar_menu(float x, float bar_w) {
    if (g_bar_menu && g_bar_menu->visible()) { g_bar_menu->dismiss(); return; }
    if (!g_bar_menu) g_bar_menu = std::make_unique<Menu>();
    BarEdge e = bar_edge();
    std::vector<MenuItem> v;
    auto add = [&v](const char *t, const char *g, std::function<void()> f) {
        MenuItem m; m.text = t; m.glyph = g; m.act = std::move(f); v.push_back(std::move(m));
    };
    add(_("Task Manager"), "activity", [] { launch::app("org.delayos.TaskManager"); });
    add(_("Show desktop"), "monitor", [] { tasks::toggle_show_desktop(); });
    MenuItem sep; sep.separator = true; v.push_back(sep);
    bool taskbar = !e.split;
    add(taskbar ? _("Switch to dock") : _("Switch to taskbar"), "arrow-left-right",
        [taskbar] { launch::run({"setsid", "-f", "delay-shell-layout", taskbar ? "split" : "taskbar"}); });
    add(_("Settings"), "settings", [] { launch::app("org.delayos.Settings"); });
    MenuStyle st = MenuStyle::tray();
    st.width = 216;
    float h = 12 + 34 * 4 + 9;
    (void)h;
    // CM-41: above the bar / system group, left edge at the pointer, kept on screen (x is bar-surface relative)
    float ox = e.split ? out_lw() - float(e.right) - bar_w + x : x;
    int left = int(std::min(ox, out_lw() - st.width - 8));
    g_bar_menu->popup(std::move(v), st, LayerSpec::AnchorBottom | LayerSpec::AnchorLeft, std::max(8, left), e.bottom, nullptr, nullptr, true);
}

// common base: hover/press colours, CC/calendar toggle, right-click menu
class Btn : public StatusItem {
public:
    float bar_w = 1920, x = 0, scale = 1;
    void note(Canvas &c, const Rect &r) {
        bar_w = float(pixman_image_get_width(c.image())) / c.scale();
        x = r.x;
        if (c.scale() != scale) { scale = c.scale(); rescale(); }
    }
    virtual void rescale() {}
    void click(uint32_t b) override {
        if (b == BTN_RIGHT) { bar_menu(x, bar_w); return; }
        if (b == BTN_LEFT) left();
    }
    // G24: the panel remembers which button opened it, only that one is lit; another button while it is open
    // takes the highlight over instead of closing it. The bell opens it at the notification list.
    virtual bool notes_first() const { return false; }
    virtual void left() {
        if (popup_open("controlcenter") && cc_opener() && cc_opener() != this) { cc_set_opener(this, false); popups::changed.emit(); return; }
        cc_set_opener(this, notes_first());
        popups::toggle("controlcenter");
    }
    const char *popup() override { return "controlcenter"; }
};

// ---- 270: Delay Engine indicator (SA-07/08)
bool win_app(const std::string &a) {
    // the Engine's own windows are not Windows programs (G15: tray "Windows 1" while nothing ran)
    if (!strncasecmp(a.c_str(), "delay-winengine", 15) || !strncasecmp(a.c_str(), "org.delayos.winengine", 21)) return false;
    static const char *pre[] = {"delay-win", "delaywin", "org.delayos.win", "winapps", "xfreerdp", "wlfreerdp", "sdl-freerdp", "sdl3-freerdp", "freerdp"};
    for (const char *p : pre) if (!strncasecmp(a.c_str(), p, strlen(p))) return true;
    return false;
}
class Engine : public Btn {
public:
    bool dock;
    int n = 0;
    TextLayout num;
    int conn;
    explicit Engine(bool d) : dock(d) {
        boot();
        conn = tasks::changed.connect([this] { recount(); });
        recount();
    }
    ~Engine() override { tasks::changed.disconnect(conn); }
    void recount() {
        std::vector<const std::string *> ids;
        for (auto *w : tasks::all()) {
            if (!win_app(w->app_id)) continue;
            bool seen = false;
            for (auto *s : ids) if (*s == w->app_id) seen = true;
            if (!seen) ids.push_back(&w->app_id);
        }
        int k = int(ids.size());
        if (k == n) return;   // titles change all the time: nothing to do unless the count changed
        bool vis_change = (k > 0) != (n > 0);
        n = k;
        g_win_n = k;
        rescale();
        if (vis_change && relayout) relayout(); else if (invalidate) invalidate();
    }
    void rescale() override { char b[8]; snprintf(b, sizeof b, "%d", n); num.set(b, theme::T::fsBody, Weight::Medium, scale); }
    float width(float) override {
        if (dock != dock_layout() || n <= 0) return 0;
        return dock ? kLead + 8 + 13 + 4 + num.width() + 8 - 2 : 8 + 13 + 5 + num.width() + 8;
    }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        note(c, r);
        if (!n) return;
        float x0 = r.x + (dock ? kLead : 0);
        Color bg = btn_bg(false, hover, press);
        if (bg.a) c.round(Rect{x0, r.y, r.w - (x0 - r.x), r.h}, theme::T::rSm, bg);
        glyph_at(c, "windows", x0 + 8, r.y + (r.h - 13) / 2, 13, theme::get().accent);
        c.text(num, x0 + 8 + 13 + (dock ? 4 : 5), baseline_mid(num, r.y, r.h), fg());
    }
    void left() override { launch::run({"delay-winengine", "--settings"}); }
    const char *popup() override { return nullptr; }
};

const char *net_glyph() {
    const auto &n = st::net();
    if (n.wired) return "wired";            // SA-12: the QML shell's glyph (a monitor)
    if (!n.connected) return n.wifi_hw ? "wifi-off" : "wired";
    return "wifi";
}
const char *vol_glyph() {
    const auto &a = st::audio();
    if (!a.sink || a.muted || a.vol <= 0.f) return "volume-x";
    return a.vol < .34f ? "volume-low" : "volume";
}

// ---- 280: volume and battery, right of the bell (12-13 order: [bell] [volume battery] [tray, 한/A] [network clock])
class Power : public Btn {
public:
    TextLayout pct;
    int c1, c2, c3;
    float last_w = -1;
    Power() {
        boot();
        auto inv = [this] { update(); };
        c1 = st::audio_changed.connect(inv);
        c2 = st::bat_changed.connect(inv);
        c3 = theme::changed.connect(inv);
        update();
    }
    ~Power() override { st::audio_changed.disconnect(c1); st::bat_changed.disconnect(c2); theme::changed.disconnect(c3); }
    void rescale() override {
        char b[8];
        snprintf(b, sizeof b, "%d%%", st::bat().pct);
        pct.set(st::bat().present ? b : "", theme::T::fsSmall, Weight::Normal, scale);
    }
    void update() {
        rescale();
        float w = width(0);
        if (w != last_w && relayout) { last_w = w; relayout(); }
        else if (invalidate) invalidate();
    }
    float width(float) override {
        if (dock_layout()) return 0;
        float w = 8 + 14;
        if (st::bat().present) w += 14 + 16 + 5 + pct.width();
        return w + 8;
    }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        if (bg.a) c.round(r, theme::T::rSm, bg);
        Color f = fg();
        float x = r.x + 8;
        glyph(c, vol_glyph(), Rect{x, r.y, 14, r.h}, 14, f); x += 14;
        const auto &b = st::bat();
        if (b.present) {
            x += 14;
            // SA-14: battery outline, plus the small bolt while on AC
            glyph(c, "battery", Rect{x, r.y, 16, r.h}, 16, f);
            if (b.ac) glyph(c, "bolt-small", Rect{x, r.y, 16, r.h}, 16, f, 1.3f);
            x += 16 + 5;
            c.text(pct, x, baseline_mid(pct, r.y, r.h), f);
        }
    }
    void scroll(float dy) override {   // wheel on the speaker: ±5 %
        const auto &a = st::audio();
        if (!a.sink || dy == 0) return;
        st::vol_set(std::clamp(a.vol + (dy < 0 ? .05f : -.05f), 0.f, 1.f));
    }
};

// ---- 990: network, directly left of the clock. Ethernet when wired (dimmed when a wired-only PC has no
// cable), Wi-Fi otherwise. The hover text has name and speed only, never the IP.
class Net : public Btn {
public:
    int c1, c2;
    Net() {
        boot();
        c1 = st::net_changed.connect([this] { if (invalidate) invalidate(); });
        c2 = theme::changed.connect([this] { if (invalidate) invalidate(); });
    }
    ~Net() override { st::net_changed.disconnect(c1); theme::changed.disconnect(c2); }
    const char *glyph_name() const { return net_glyph(); }
    std::string tooltip() override {
        const auto &n = st::net();
        if (!n.connected) return n.wifi_hw ? _("Not connected") : _("Network cable unplugged");
        std::string t = n.name.empty() ? (n.wired ? std::string(_("Ethernet")) : std::string("Wi-Fi")) : n.name;
        if (n.mbps) { char b[32]; snprintf(b, sizeof b, " · %u Mb/s", n.mbps); t += b; }
        return t;
    }
    float width(float) override { return dock_layout() ? 0 : 6 + 14 + 6; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        if (bg.a) c.round(r, theme::T::rSm, bg);
        const auto &n = st::net();
        Color f = fg();
        glyph(c, glyph_name(), r, 14, !n.connected && !n.wifi_hw ? f.with_alpha(.4f) : f);
    }
};

// ---- 100: bell (SA-19), accent while DND; the pill's left end (12-13: clock rightmost)
class Bell : public Btn {
public:
    int conn, c_add, c_rm, c_pop;
    time_t seen = time(nullptr);   // notifications after this one are unread (the dot, G24)
    Bell() {
        boot();
        auto inv = [this] { if (invalidate) invalidate(); };
        conn = notify::dnd_changed.connect(inv);
        c_add = notify::added.connect([inv](uint32_t) { inv(); });
        c_rm = notify::removed.connect([inv](uint32_t) { inv(); });
        c_pop = popups::changed.connect([this, inv] { if (popup_open("controlcenter")) { seen = time(nullptr); inv(); } });
    }
    ~Bell() override { notify::dnd_changed.disconnect(conn); notify::added.disconnect(c_add); notify::removed.disconnect(c_rm); popups::changed.disconnect(c_pop); }
    bool notes_first() const override { return true; }
    bool unread() const {
        for (auto *n : notify::all()) if (!n->transient && n->when > seen) return true;
        return false;
    }
    float width(float) override { return dock_layout() ? 0 : 6 + 14 + 6; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;   // a hidden (0 wide) item: the row insets 1 px a side, never draw a dot
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        if (bg.a) c.round(r, theme::T::rSm, bg);
        bool d = notify::dnd();
        glyph(c, d ? "bell-filled" : "bell", r, 14, d ? theme::get().accent : fg());
        // an accent dot at the top right while there are notifications not seen in the Control Center yet
        if (unread() && !popup_open("controlcenter")) {
            float cx = r.x + r.w / 2 + 5.5f, cy = r.y + r.h / 2 - 6;
            c.round(Rect{cx - 3.5f, cy - 3.5f, 7, 7}, 3.5f, theme::get().accent);
        }
    }
};


// ---- dock layout only (SA-05/09/10): 950 zap, 960 bell/Bluetooth, 970 the Control Center cluster. Widths follow the
// QML top row: 8 px padding a side and -2 px row spacing (14 between glyphs inside one button).
class Zap : public Btn {   // power profile: accent while "performance"
public:
    int conn;
    Zap() { boot(); conn = theme::changed.connect([this] { if (invalidate) invalidate(); }); }
    ~Zap() override { theme::changed.disconnect(conn); }
    float lead() const { return g_win_n > 0 ? 0 : kLead; }
    float width(float) override { return dock_layout() ? lead() + 8 + 14 + 8 - 2 : 0; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        Rect b{r.x + lead(), r.y, 8 + 14 + 8, r.h};   // QML: the 30 px button, 2 px under its right neighbour
        if (bg.a) c.round(b, theme::T::rSm, bg);
        bool perf = theme::get().perf_mode == "performance";
        glyph(c, "zap", b, 14, perf ? theme::get().accent : fg(), 1.4f);
    }
};
class BellBt : public Btn {   // shown only while Do Not Disturb is on or Bluetooth is operational
public:
    int c1, c2;
    float last_w = -1;
    BellBt() {
        boot();
        auto upd = [this] { float w = width(0); if (w != last_w && relayout) { last_w = w; relayout(); } else if (invalidate) invalidate(); };
        c1 = notify::dnd_changed.connect(upd);
        c2 = st::bt_changed.connect(upd);
    }
    ~BellBt() override { notify::dnd_changed.disconnect(c1); st::bt_changed.disconnect(c2); }
    int count() const { return int(notify::dnd()) + int(st::bt().on); }
    float width(float) override { int k = count(); return dock_layout() && k ? 8 + kG * k + 14 * (k - 1) + 8 - 2 : 0; }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        if (bg.a) c.round(r, theme::T::rSm, bg);
        float x = r.x + 8;
        if (notify::dnd()) { glyph(c, "bell", Rect{x, r.y, kG, r.h}, kG, fg()); x += kG + 14; }
        if (st::bt().on) glyph(c, "bluetooth", Rect{x, r.y, kG, r.h}, kG, fg());
    }
};
class Cluster : public Btn {   // [network volume battery%] -> Control Center
public:
    TextLayout pct;
    int c1, c2, c3, c4;
    float last_w = -1;
    Cluster() {
        boot();
        auto upd = [this] { rescale(); float w = width(0); if (w != last_w && relayout) { last_w = w; relayout(); } else if (invalidate) invalidate(); };
        c1 = st::net_changed.connect(upd);
        c2 = st::audio_changed.connect(upd);
        c3 = st::bat_changed.connect(upd);
        c4 = theme::changed.connect(upd);
        rescale();
    }
    ~Cluster() override {
        st::net_changed.disconnect(c1); st::audio_changed.disconnect(c2); st::bat_changed.disconnect(c3); theme::changed.disconnect(c4);
    }
    void rescale() override {
        char b[8];
        snprintf(b, sizeof b, "%d%%", st::bat().pct);
        pct.set(st::bat().present ? b : "", theme::T::fsBody, Weight::Normal, scale);
    }
    float width(float) override {
        if (!dock_layout()) return 0;
        float w = 8 + kG + 14 + kG;
        if (st::bat().present) w += 14 + kG + 5 + pct.width();
        return w + 8 - 2;
    }
    std::string tooltip() override {
        const auto &n = st::net();
        if (!n.connected) return n.wifi_hw ? _("Not connected") : _("Network cable unplugged");
        return n.name.empty() ? (n.wired ? std::string(_("Ethernet")) : std::string("Wi-Fi")) : n.name;
    }
    void paint(Canvas &c, const Rect &r, bool hover, bool press) override {
        if (r.w <= 2) return;
        note(c, r);
        Color bg = btn_bg(cc_lit(this, notes_first()), hover, press);
        if (bg.a) c.round(r, theme::T::rSm, bg);
        Color f = fg();
        const auto &n = st::net();
        float x = r.x + 8;
        glyph(c, net_glyph(), Rect{x, r.y, kG, r.h}, kG, !n.connected && !n.wifi_hw ? f.with_alpha(.4f) : f); x += kG + 14;
        glyph(c, vol_glyph(), Rect{x, r.y, kG, r.h}, kG, f); x += kG + 14;
        const auto &b = st::bat();
        if (b.present) {
            glyph(c, "battery", Rect{x, r.y, kG, r.h}, kG, f);
            if (b.ac) glyph(c, "bolt-small", Rect{x, r.y, kG, r.h}, kG, f, 1.3f);
            x += kG + 5;
            c.text(pct, x, baseline_mid(pct, r.y, r.h), f);
        }
    }
    void scroll(float dy) override {
        const auto &a = st::audio();
        if (!a.sink || dy == 0) return;
        st::vol_set(std::clamp(a.vol + (dy < 0 ? .05f : -.05f), 0.f, 1.f));
    }
};

bar::StatusReg r_engine(270, [] { return (StatusItem *)new Engine(false); });
bar::StatusReg r_engine_top(940, [] { return (StatusItem *)new Engine(true); });
bar::StatusReg r_zap(950, [] { return (StatusItem *)new Zap; });
bar::StatusReg r_bellbt(960, [] { return (StatusItem *)new BellBt; });
bar::StatusReg r_cluster(970, [] { return (StatusItem *)new Cluster; });
bar::StatusReg r_power(280, [] { return (StatusItem *)new Power; });
bar::StatusReg r_net(990, [] { return (StatusItem *)new Net; });
bar::StatusReg r_bell(100, [] { return (StatusItem *)new Bell; });
}
}
