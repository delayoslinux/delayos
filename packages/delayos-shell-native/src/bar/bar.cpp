// 하는 일: bar.h 구현. 치수와 색은 체크리스트 B-xx (shell-native-parity.md) 를 따라요.
//          작업 표시줄 배치: 전체 너비 바 하나(앱 줄 가운데 + 오른쪽 StatusRow).
//          split 배치(기본): 가운데 떠 있는 독(앱만) + 오른쪽 아래 떠 있는 SysGroup(StatusRow 만).
#include "bar/bar.h"
#include "bar/tasks.h"
#include "bus/bus.h"
#include "desktop/files.h"
#include "ui/menu.h"
#include "ui/tooltip.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "core/loop.h"
#include "gfx/glyphs.h"
#include "gfx/image.h"
#include "ui/popup.h"
#include "ui/theme.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <linux/input-event-codes.h>
#include <dirent.h>
#include <unordered_map>

namespace ds {

namespace bar {
namespace {
std::vector<std::pair<int, StatusFactory>> &status_reg() { static std::vector<std::pair<int, StatusFactory>> r; return r; }
}
StatusReg::StatusReg(int order, StatusFactory f) { status_reg().push_back({order, f}); }

Signal<> room_changed;
namespace { std::vector<std::pair<Output *, float>> &rooms() { static std::vector<std::pair<Output *, float>> r; return r; } }
float tray_room(Output *o) {
    for (auto &r : rooms()) if (r.first == o) return r.second;
    return -1;
}
static void set_room(Output *o, float v) {
    v = std::floor(v);
    for (auto &r : rooms()) if (r.first == o) {
        if (r.second == v) return;
        r.second = v;
        room_changed.emit();
        return;
    }
    rooms().push_back({o, v});
    room_changed.emit();
}
static void drop_room(Output *o) {
    auto &r = rooms();
    r.erase(std::remove_if(r.begin(), r.end(), [o](auto &e) { return e.first == o; }), r.end());
}

// Win+1..9 (GS-08): delay-shell-activate dock-entry N calls org.kde.plasmashell /org/delayos/Dock
// org.delayos.Dock.ActivateEntry(u N) first (the native shell owns org.kde.plasmashell), the QML dock otherwise.
// The dock of the first screen answers, like the QML one.
namespace { std::vector<Bar *> &all_bars() { static std::vector<Bar *> v; return v; } }
static int on_activate_entry(sd_bus_message *m, void *, sd_bus_error *) {
    uint32_t n = 0;
    sd_bus_message_read(m, "u", &n);
    bool ok = !all_bars().empty() && n > 0 && all_bars().front()->activate_entry(n);
    return sd_bus_reply_method_return(m, "b", int(ok));
}
static const sd_bus_vtable kDockVt[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("ActivateEntry", "u", "b", on_activate_entry, 0),
    SD_BUS_VTABLE_END,
};
static void add_bar(Bar *b) {
    static bool registered = false;
    if (!registered) if (sd_bus *s = bus::session()) {
        sd_bus_add_object_vtable(s, nullptr, "/org/delayos/Dock", "org.delayos.Dock", kDockVt, nullptr);
        registered = true;
    }
    all_bars().push_back(b);
}
static void remove_bar(Bar *b) {
    auto &v = all_bars();
    v.erase(std::remove(v.begin(), v.end(), b), v.end());
}
void (*app_menu)(const AppMenuReq &) = nullptr;
Signal<> config_changed;
// AL-06
bool windows_app(std::string_view id) {
    std::string s(id);
    size_t sl = s.rfind('/');
    if (sl != std::string::npos) s = s.substr(sl + 1);
    for (auto &ch : s) ch = char(tolower(ch));
    // the Engine's own windows (its settings, "Runtime per app") are not Windows programs (G15: tray "Windows 1")
    if (!s.compare(0, 15, "delay-winengine") || !s.compare(0, 21, "org.delayos.winengine")) return false;
    static const char *pre[] = {"delaywin", "delay-win", "org.delayos.win", "winapps", "xfreerdp", "wlfreerdp", "sdl-freerdp", "sdl3-freerdp", "freerdp"};
    for (const char *p : pre) if (!s.compare(0, strlen(p), p)) return true;
    return false;
}
// AL-03
std::string app_for(std::string_view key) {
    static const std::pair<const char *, std::vector<const char *>> apps[] = {
        {"files", {"org.delayos.Files", "org.kde.dolphin"}}, {"store", {"org.delayos.Store", "org.kde.discover"}},
        {"notepad", {"org.delayos.Notepad", "org.kde.kwrite", "org.kde.kate"}}, {"calculator", {"org.delayos.Calculator", "org.kde.kcalc"}},
        {"settings", {"org.delayos.Settings", "systemsettings"}}, {"taskmanager", {"org.delayos.TaskManager", "org.kde.plasma-systemmonitor"}},
        {"android", {"org.delayos.AndroidApps", "delay-android", "waydroid"}}, {"terminal", {"org.delayos.Terminal", "org.kde.konsole"}},
        {"snip", {"org.delayos.Snip", "org.kde.spectacle"}}, {"drivers", {"org.delayos.Drivers"}},
        {"welcome", {"org.delayos.Welcome", "org.kde.plasma-welcome"}}};
    for (auto &a : apps)
        if (key == a.first) {
            for (const char *id : a.second) if (!launch::desktop_path(id).empty()) return id;
            return {};
        }
    return launch::desktop_path(key).empty() ? std::string() : std::string(key);
}
bool launch_key(std::string_view key) {
    std::string id = app_for(key);
    return !id.empty() && launch::app(id);
}
}

// M16 (global retest 3): a System Settings window shows the icon of its module ("Input Method — System Settings":
// the fcitx icon of kcm_fcitx5.desktop), not the gear of DelayOS Settings. Name -> Icon of the kcm_*.desktop files,
// read once.
static std::string kcm_icon(const std::string &title) {
    static std::unordered_map<std::string, std::string> &m = *new std::unordered_map<std::string, std::string>;
    static bool read = false;
    if (!read) {
        read = true;
        std::string lang = i18n::lang();
        if (DIR *d = opendir("/usr/share/applications")) {
            while (dirent *e = readdir(d)) {
                std::string n = e->d_name;
                if (n.compare(0, 4, "kcm_") || n.size() < 9 || n.compare(n.size() - 8, 8, ".desktop")) continue;
                std::string f = "/usr/share/applications/" + n, ic = config::get(f, "Desktop Entry", "Icon");
                if (ic.empty()) continue;
                for (const std::string &k : {std::string("Name"), "Name[" + lang + "]"}) {
                    std::string v = config::get(f, "Desktop Entry", k);
                    if (!v.empty()) m.emplace(v, ic);
                }
                config::forget(f);
            }
            closedir(d);
        }
    }
    size_t p = title.find(" \xE2\x80\x94 ");   // "<module> — System Settings"
    auto it = m.find(p == std::string::npos ? title : title.substr(0, p));
    return it == m.end() ? std::string() : it->second;
}

static constexpr float kPitch = 50, kTile = 40, kBtnH = 36, kTopBtnH = 24;
static constexpr float kTaskbarRight = 12 - 6 + 8;   // SA-20: the taskbar row ends 14 px from the edge (the peek strip is the last 8)
static constexpr float kClockPadTB = 6;              // SA-19: the taskbar clock button pads 6, the top bar one 8
static const Color kPanelDark = Color::rgb(0x1C1C1F), kPanelLight = Color::rgb(0xEEEEF1);

static Color panel_colour() { return theme::get().dark ? kPanelDark : kPanelLight; }

void paint_panel(Canvas &c, float w, float h, float radius) {
    c.clear(Rect{0, 0, w, h});
    c.round(Rect{0, 0, w, h}, radius, panel_colour());
    theme::light_edge(c, 0, .5f, w, radius * .8f);   // B-06
}

std::string bar::layout_name() {
    std::string l = config::get("delayosrc", "Shell", "layout", "taskbar");
    return l == "split" || l == "dock" ? l : "taskbar";
}
bool Bar::split_layout() { return bar::layout_name() != "taskbar"; }

// ---------------------------------------------------------------- StatusRow

// 0..1 of a row motion that started at t0 and lasts ms (scaled already); 1 = done or none
static float row_prog(uint64_t t0, int ms) {
    if (!t0 || ms <= 0) return 1;
    uint64_t now = Loop::now_us();
    return now <= t0 ? 0.f : std::min(1.f, float(now - t0) / (float(ms) * 1000.f));
}

StatusRow::StatusRow(std::function<void(const Rect &)> inval, std::function<void()> relayout)
    : inval_(std::move(inval)), relayout_(std::move(relayout)) {
    auto regs = bar::status_reg();
    std::stable_sort(regs.begin(), regs.end(), [](auto &a, auto &b) { return a.first < b.first; });
    for (auto &r : regs) {
        StatusItem *s = r.second();
        s->invalidate = [this, s] {
            for (auto &e : ent_) if (e.s == s) { inval_(Rect{e.x - 2, 0, e.w + 4, h_}); return; }
        };
        s->relayout = [this] { relayout_(); };
        items_.emplace_back(r.first, s);
    }
    minute_id_ = Loop::get().on_minute([this] { update_clock(); });
    born_ = Loop::now_us();
    // a popup opened or closed: the clock and the buttons that show it as open repaint now, not at the next hover
    pop_conn_ = popups::changed.connect([this] { if (w_ > 0) inval_(Rect{x_, 0, w_, h_}); });
}

StatusRow::~StatusRow() { Loop::get().off_minute(minute_id_); popups::changed.disconnect(pop_conn_); tip_cancel(); }

void StatusRow::tip_cancel() {
    if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
    tooltip::hide();
}

void StatusRow::update_clock() {
    time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char a[32], b[64];
    strftime(a, sizeof a, "%H:%M", &t);
    if (topbar) {   // SA-16: "11월 24일 (화)" in Korean, "Tue, Nov 24" otherwise; one line with the time (SA-15)
        static const char *kw[] = {"일", "월", "화", "수", "목", "금", "토"};
        static const char *ew[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static const char *em[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        if (!strcmp(i18n::lang(), "ko")) snprintf(b, sizeof b, "%d월 %d일 (%s)", t.tm_mon + 1, t.tm_mday, kw[t.tm_wday]);
        else snprintf(b, sizeof b, "%s, %s %d", ew[t.tm_wday], em[t.tm_mon], t.tm_mday);
        time_.set(a, theme::T::fsBody, Weight::Medium, scale_);
        date_.set(b, theme::T::fsBody, Weight::Medium, scale_);   // QML BarText: both Medium, one colour
    } else {
        strftime(b, sizeof b, "%Y-%m-%d", &t);
        time_.set(a, theme::T::fsSmall, Weight::Normal, scale_);   // SA-19: both 12 px regular
        date_.set(b, theme::T::fsSmall, Weight::Normal, scale_);
    }
    float w = clock_text_w() + 2 * (topbar ? 8 : kClockPadTB);
    if (clock_w_ > 0 && std::fabs(w - clock_w_) > .5f) { relayout_(); return; }   // width changed (rare)
    inval_(Rect{clock_x_, 0, clock_w_, h_});
}

float StatusRow::btn_h() const { return topbar ? kTopBtnH : kBtnH; }   // SA-03
float StatusRow::clock_text_w() const { return topbar ? date_.width() + 12 + time_.width() : std::max(time_.width(), date_.width()); }

float StatusRow::measure(float h, float scale) {
    h_ = h;
    if (scale != scale_) { scale_ = scale; time_ = TextLayout(); }
    if (time_.str().empty()) { clock_w_ = 0; update_clock(); }
    clock_w_ = clock_text_w() + 2 * (topbar ? 8 : kClockPadTB);
    float w = clock_w_;
    tray_w_ = 0;
    for (auto &s : items_) {
        float iw = s.second->width(h);
        w += iw;
        if (s.first >= 290 && s.first < 400) tray_w_ += iw;
    }
    w_ = w;
    return w;
}

void StatusRow::arrange() {
    // items below 1000, the clock, then 1000 and up (the bell)
    // SA-23..25: what moved slides from its old place (slideMs 140), what appeared settles in (swapMs 150);
    // not in the first 2.5 s after start, not with motion 0
    const uint64_t now = Loop::now_us();
    const bool armed = now - born_ > 2500000 && theme::get().motion > 0;
    std::vector<E> old;
    old.swap(ent_);
    float old_clock = clock_x_;
    auto carry = [&](E &e) {
        if (!armed || e.w <= 0) return;
        for (auto &o : old)
            if (o.s == e.s) {
                if (o.w <= 0) { e.in_t0 = now; return; }
                float cur = o.x + (o.slide_t0 ? o.from * (1 - theme::ease_out(row_prog(o.slide_t0, theme::get().ms(140)))) : 0);
                if (std::fabs(cur - e.x) > .5f) { e.from = cur - e.x; e.slide_t0 = now; }
                e.in_t0 = o.in_t0;
                return;
            }
        if (!old.empty()) e.in_t0 = now;
    };
    float x = x_;
    for (auto &s : items_) {
        if (s.first >= 1000) continue;
        float w = s.second->width(h_);
        ent_.push_back({s.second.get(), x, w});
        carry(ent_.back());
        x += w;
    }
    clock_x_ = x;
    if (armed && !old.empty() && std::fabs(old_clock - x) > .5f) { clock_from_ = old_clock - x; clock_t0_ = now; }
    x += clock_w_;
    for (auto &s : items_) {
        if (s.first < 1000) continue;
        float w = s.second->width(h_);
        ent_.push_back({s.second.get(), x, w});
        carry(ent_.back());
        x += w;
    }
}

int StatusRow::hit(float x, float y) const {
    if (y < 0 || y >= h_) return -1;
    for (size_t i = 0; i < ent_.size(); i++)
        if (x >= ent_[i].x && x < ent_[i].x + ent_[i].w) return int(i);
    if (x >= clock_x_ && x < clock_x_ + clock_w_) return kClock;
    return -1;
}

void StatusRow::inval(int i) {
    if (i == kClock) inval_(Rect{clock_x_, 0, clock_w_, h_});
    else if (i >= 0 && i < int(ent_.size())) inval_(Rect{ent_[size_t(i)].x - 2, 0, ent_[size_t(i)].w + 4, h_});
}

void StatusRow::paint(Canvas &c, const Rect &dirty) {
    const auto &t = theme::get();
    for (size_t i = 0; i < ent_.size(); i++) {
        const E &e = ent_[i];
        if (e.x > dirty.x + dirty.w || e.x + e.w < dirty.x) continue;
        // 1 px in on both sides: two highlights side by side (hover on one, an open popup on the next) keep a 2 px
        // gap instead of touching, where their rounded corners left a dark notch (S3 "1 px line left of the clock")
        float dx = e.slide_t0 ? e.from * (1 - theme::ease_out(row_prog(e.slide_t0, t.ms(140)))) : 0;
        Rect r{e.x + 1 + dx, (h_ - btn_h()) / 2, e.w - 2, btn_h()};
        float q = e.in_t0 ? row_prog(e.in_t0, t.ms(150)) : 1;
        if (q >= 1) { e.s->paint(c, r, int(i) == hover_, int(i) == press_); continue; }
        // SA-24: a newly shown item comes in from 45 % opacity and scale 0.85 (drawn apart, then composited)
        float s = c.scale();
        int pw = int(std::ceil(r.w * s)), ph = int(std::ceil(r.h * s));
        if (pw <= 0 || ph <= 0) continue;
        pixman_image_t *img = pixman_image_create_bits(PIXMAN_a8r8g8b8, pw, ph, nullptr, 0);
        if (!img) { e.s->paint(c, r, int(i) == hover_, int(i) == press_); continue; }
        {
            Canvas oc(img, s);
            e.s->paint(oc, Rect{0, 0, r.w, r.h}, int(i) == hover_, int(i) == press_);
        }
        float k = theme::ease_out(q), sc = .85f + .15f * k;
        Rect d{r.x + r.w * (1 - sc) / 2, r.y + r.h * (1 - sc) / 2, r.w * sc, r.h * sc};
        c.image_scaled(img, d, .45f + .55f * k);
        pixman_image_unref(img);
    }
    if (clock_x_ > dirty.x + dirty.w || clock_x_ + clock_w_ < dirty.x) return;
    // SA-23: the clock slides with the row too (drawn at its moving place)
    float cdx = clock_t0_ ? clock_from_ * (1 - theme::ease_out(row_prog(clock_t0_, t.ms(140)))) : 0;
    float clock_x = clock_x_ + cdx;
    // clock: time over date, right aligned, one colour (QML BarText)
    bool open = false;
    open = popups::open_on("calendar", out);
    Color bg = press_ == kClock ? t.pressed() : (hover_ == kClock || open) ? t.hover() : Color{};
    if (bg.a) c.round(Rect{clock_x + 1, (h_ - btn_h()) / 2, clock_w_ - 2, btn_h()}, theme::T::rSm, bg);
    Color fg = t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F);
    if (topbar) {   // SA-15: date, 12 px, time on the same baseline
        float base = h_ / 2 + std::max(time_.ascent(), date_.ascent()) / 2 - 1.5f;
        c.text(date_, clock_x + 8, base, fg);
        c.text(time_, clock_x + 8 + date_.width() + 12, base, fg);
        return;
    }
    float lh = time_.height();
    float top = (h_ - lh * 2) / 2;
    c.text(time_, clock_x + clock_w_ - kClockPadTB - time_.width(), top + time_.ascent(), fg);
    c.text(date_, clock_x + clock_w_ - kClockPadTB - date_.width(), top + lh + date_.ascent(), fg);   // same colour as the time (QML BarText)
}

bool StatusRow::animating() const {
    const auto &t = theme::get();
    if (clock_t0_ && row_prog(clock_t0_, t.ms(140)) < 1) return true;
    for (auto &e : ent_)
        if ((e.slide_t0 && row_prog(e.slide_t0, t.ms(140)) < 1) || (e.in_t0 && row_prog(e.in_t0, t.ms(150)) < 1)) return true;
    return false;
}

void StatusRow::motion(float x, float y) {
    int h = hit(x, y);
    if (h == hover_) return;
    inval(hover_);
    hover_ = h;
    inval(hover_);
    // tooltip after the pointer rests 500 ms on an item that has one
    tip_cancel();
    if (tip && h >= 0 && h < int(ent_.size()) && !ent_[size_t(h)].s->tooltip().empty())
        tip_timer_ = Loop::get().after(500, [this, h] {
            tip_timer_ = -1;
            if (hover_ != h || press_ >= 0 || h >= int(ent_.size()) || popups::any_open()) return;   // never over a popup
            const E &e = ent_[size_t(h)];
            tip(e.x + e.w / 2, e.s->tooltip());
        });
}

void StatusRow::leave() {
    tip_cancel();
    inval(hover_);
    hover_ = -1;
    if (press_ >= 0) { inval(press_); press_ = -1; }
}

void StatusRow::button(uint32_t button, bool pressed, float x, float y) {
    int h = hit(x, y);
    tip_cancel();
    if (pressed) { press_ = h; inval(h); return; }
    int p = press_;
    press_ = -1;
    inval(p);
    if (p != h || h < 0) return;
    if (host) {   // PW-05: a popup opened by this click grows from the item's centre
        float cx = h == kClock ? clock_x_ + clock_w_ / 2 : ent_[size_t(h)].x + ent_[size_t(h)].w / 2;
        Rect pl = host->placed();
        popups::note_click(host->shown_on(), pl.x + cx, pl.y + h_ / 2);
    }
    if (h == kClock) {
        if (button == BTN_LEFT) popups::toggle("calendar");
        // SA-26: right-click anywhere on the status area opens the bar menu (the clock's neighbour places it)
        else if (button == BTN_RIGHT && !ent_.empty()) ent_.back().s->click(BTN_RIGHT);
        return;
    }
    ent_[size_t(h)].s->click(button);
}

void StatusRow::axis(float dy) {
    if (hover_ >= 0 && hover_ < int(ent_.size())) ent_[size_t(hover_)].s->scroll(dy);
}

// ---------------------------------------------------------------- Bar

namespace {
float ease_out(float t) { t = std::clamp(t, 0.f, 1.f); float u = 1 - t; return 1 - u * u * u; }
// 0..1 progress of a motion that started at t0 and lasts `ms` (already scaled by theme motion); 1 = done / none
float prog(uint64_t t0, int ms) {
    if (!t0 || ms <= 0) return 1;
    uint64_t now = Loop::now_us();
    return now <= t0 ? 0.f : std::min(1.f, float(now - t0) / (float(ms) * 1000.f));
}
float search_w(const std::string &m) { return m == "hidden" ? 0.f : m == "box" ? 160.f : 50.f; }
std::string lower(std::string s) { for (auto &ch : s) ch = char(tolower(static_cast<unsigned char>(ch))); return s; }
// pin entry (applications:x.desktop, x.desktop, /path/x.desktop, x) → desktop id
std::string pin_id(std::string p) {
    size_t a = p.find_first_not_of(" \t"), b = p.find_last_not_of(" \t");
    if (a == std::string::npos) return {};
    p = p.substr(a, b - a + 1);
    if (!p.compare(0, 13, "applications:")) p = p.substr(13);
    else if (!p.compare(0, 7, "file://")) p = p.substr(7);
    size_t sl = p.rfind('/');
    if (sl != std::string::npos) p = p.substr(sl + 1);
    if (p.size() > 8 && !p.compare(p.size() - 8, 8, ".desktop")) p.resize(p.size() - 8);
    return p;
}
std::string desktop_name(const std::string &d, const std::string &fallback) {
    if (d.empty()) return fallback;
    std::string l = i18n::lang();
    std::string n = l.empty() ? std::string() : config::get(d, "Desktop Entry", "Name[" + l + "]");
    if (n.empty()) n = config::get(d, "Desktop Entry", "Name", fallback);
    return n;
}
void show_desktop() { tasks::toggle_show_desktop(); }
float out_w(Output *o, float fallback) { return o && o->lw > 0 ? float(o->lw) : fallback; }
float out_h(Output *o, float fallback) { return o && o->lh > 0 ? float(o->lh) : fallback; }
}

bool Bar::Item::active() const {
    for (auto *w : wins) if (w->active()) return true;
    return false;
}

static LayerSpec bar_spec(Output *o, bool split) {
    LayerSpec s;
    s.layer = LayerSpec::Top;
    s.output = o;
    s.ns = "delayos-bar";
    if (split) {
        // floating dock: bottom centre, as wide as its row (set in layout). It reserves its height (the compositor
        // adds the bottom margin): maximized windows end above the dock and the tray group instead of under them
        // (final ISO test 3). With auto-hide on it reserves nothing (set_exclusive(0) in the constructor and on a config change).
        s.anchor = LayerSpec::AnchorBottom;
        s.width = 456;
        s.height = Bar::kDockH;
        s.exclusive = Bar::kDockH;
        s.margin[2] = Bar::kDockGap;
    } else {
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
        s.height = Bar::kHeight;
        s.exclusive = Bar::kHeight;
    }
    return s;
}

// auto-hide (B-49): the 1 px strip along the bottom edge that brings the hidden dock back
class EdgeStrip : public Surface {
public:
    EdgeStrip(Output *o, Bar *b) : Surface([o] {
        LayerSpec s;
        s.layer = LayerSpec::Top;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
        s.height = 1;
        s.exclusive = -1;   // the very edge, under nothing's exclusive zone
        s.ns = "delayos-bar-edge";
        s.output = o;
        s.static_content = true;
        return s;
    }()), bar_(b) {}
    void paint(Canvas &c, const Rect &) override { c.clear(Rect{0, 0, float(w_), float(h_)}); }
    void pointer_enter(float, float) override { bar_->reveal(); }
    void pointer_motion(float, float) override {}
    void pointer_leave() override {}
    void pointer_button(uint32_t, bool, float, float) override {}

private:
    Bar *bar_;
};

Bar::Bar(Output *o) : Bar(o, bar::layout_name()) {}

Bar::Bar(Output *o, const std::string &lay) : Surface(bar_spec(o, lay != "taskbar")), layout_(lay), split_(lay != "taskbar") {
    menu::bottom_reserve = float(split_ ? kDockH + kDockGap : kHeight);   // desktop / app menus stay above the bar
    read_config();
    if (layout_ == "split") sys_ = std::make_unique<SysGroup>(o);
    if (layout_ == "dock") top_ = std::make_unique<TopBar>(o);
    if (!split_) row_ = std::make_unique<StatusRow>([this](const Rect &r) { invalidate(r); }, [this] { layout(); invalidate(); });
    if (sys_) {
        sys_->on_fit = [this] { place_dock(); publish_room(); };
        sys_->on_hover = [this](bool in) { sys_hover(in); };
    }
    bar::add_bar(this);
    // full-width bar: the tip's centre from the right edge, 6 px above the bar
    if (row_) row_->out = o;
    if (row_) row_->host = this;
    if (row_) row_->tip = [this](float cx, const std::string &t) { tooltip::show(shown_on(), t, float(width()) - cx, float(kHeight) + 6); };
    // a file dragged onto an app (from the desktop, Dolphin …) opens with that app; .desktop files pin (B-44)
    desktop::files::drop_uris(this, [this](float x, float y, const std::vector<std::string> &uris) {
        if (uris.empty()) return false;
        bool apps = true;
        for (auto &u : uris) if (u.size() < 8 || u.compare(u.size() - 8, 8, ".desktop")) apps = false;
        if (apps) { drop_pins(uris); return true; }
        int h = hit(x, y);
        if (h < 0 || items_[size_t(h)].kind != App) return false;
        std::string d = launch::desktop_path(items_[size_t(h)].app);
        if (d.empty()) return false;
        std::vector<std::string> v{"gio", "launch", d};   // gio fills %f %F %u %U of the .desktop file
        v.insert(v.end(), uris.begin(), uris.end());
        return launch::run(v);
    }, [this](float x, float y) {
        int h = x < 0 ? -1 : hit(x, y);
        if (h >= 0 && items_[size_t(h)].kind != App) h = -1;
        if (h != hover_) { int old = hover_; hover_ = h; retarget(old); retarget(hover_); }
        return x >= 0;   // anywhere on the bar: .desktop files pin (B-44)
    });
    task_conn_ = tasks::changed.connect([this] { rebuild(); });
    theme_conn_ = theme::changed.connect([this] { invalidate(); });
    cfg_conn_ = bar::config_changed.connect([this] {
        bool ah = autohide_;
        read_config();
        if (ah != autohide_) set_exclusive(autohide_ ? 0 : kDockH);
        if (ah && !autohide_) reveal();
        rebuild();
        if (!ah && autohide_) schedule_hide();
    });
    pop_conn_ = popups::changed.connect([this] {
        if (!split_ && !items_.empty() && items_[0].kind == Start) item_rect_invalidate(0);   // B-20
        if (autohide_) {
            if (popups::any_open()) { if (hide_timer_ >= 0) { Loop::get().cancel(hide_timer_); hide_timer_ = -1; } }
            else schedule_hide();
        }
    });
    if (split_ && autohide_) set_exclusive(0);
    rebuild();
    show();
    if (autohide_) schedule_hide();
}

Bar::~Bar() {
    bar::remove_bar(this);
    desktop::files::drop_target_remove(this);
    bar::drop_room(output());
    tasks::changed.disconnect(task_conn_);
    theme::changed.disconnect(theme_conn_);
    bar::config_changed.disconnect(cfg_conn_);
    popups::changed.disconnect(pop_conn_);
    if (tip_timer_ >= 0) tooltip::hide();
    for (int *t : {&tip_timer_, &geo_timer_, &hide_timer_, &bounce_timer_}) if (*t >= 0) Loop::get().cancel(*t);
}

// delayosrc [Dock] (written by this bar's menu, Settings, delay-shell-layout) and [Shell] autohide
void Bar::read_config() {
    auto raw = config::get_list("delayosrc", "Dock", "launchers");
    // B-46: entries with commas split, whitespace trimmed, duplicates removed; written back when it differs
    std::vector<std::string> ids;
    for (auto &e : raw) {
        size_t a = 0;
        while (a <= e.size()) {
            size_t b = e.find(',', a);
            if (b == std::string::npos) b = e.size();
            std::string id = pin_id(e.substr(a, b - a));
            if (!id.empty() && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
            a = b + 1;
        }
    }
    // LY-06: a list that is still exactly one of our old defaults becomes today's default
    static const std::vector<std::string> kOld = {"org.delayos.Files", "org.delayos.Notepad", "org.delayos.Calculator", "org.delayos.TaskManager", "org.delayos.Settings"};
    static const std::vector<std::string> kBare = {"org.delayos.Files", "org.delayos.TaskManager"};
    auto has = [](const char *id) { return !launch::desktop_path(id).empty(); };
    // once per user ([Dock] pinsMigrated): run every time, a list the user cut down to Files + Task Manager got the
    // Store back on each read, so "Unpin from taskbar" on the Store did nothing
    bool migrate = config::get("delayosrc", "Dock", "pinsMigrated", "") != "1";
    if (migrate && !ids.empty()) config::set("delayosrc", "Dock", "pinsMigrated", "1");
    if (migrate && !ids.empty()) {
        std::vector<std::string> rest = ids;
        std::string b;
        if (rest[0] == "google-chrome" || rest[0] == "firefox") { b = rest[0]; rest.erase(rest.begin()); }
        if (rest == kOld) rest = kBare;
        if (rest == kBare) {
            std::vector<std::string> n;
            if (!b.empty()) n.push_back(b);
            else if (has("firefox")) n.push_back("firefox");
            n.insert(n.end(), kBare.begin(), kBare.end());
            if (has("org.delayos.Store")) n.push_back("org.delayos.Store");
            ids = n;
        }
    }
    if (ids.empty()) {
        // LY-04: [browser,] Files, Task Manager, Store (not saved: a browser installed later still shows up)
        pins_.clear();
        if (has("google-chrome")) pins_.push_back("google-chrome");
        else if (has("firefox")) pins_.push_back("firefox");
        for (const char *d : {"org.delayos.Files", "org.delayos.TaskManager", "org.delayos.Store"}) pins_.push_back(d);
    } else {
        pins_ = ids;
        std::vector<std::string> canon;
        for (auto &p : ids) canon.push_back("applications:" + p + ".desktop");
        if (canon != raw) save_pins();
    }
    search_mode_ = config::get("delayosrc", "Dock", "searchMode", "icon");
    if (search_mode_ != "box" && search_mode_ != "hidden") search_mode_ = "icon";
    show_taskview_ = config::get_bool("delayosrc", "Dock", "showTaskView", true);
    locked_ = config::get_bool("delayosrc", "Dock", "locked", false);
    autohide_ = split_ && config::get("delayosrc", "Shell", "autohide", "false") == "true";
}

void Bar::rebuild() {
    if (drag_ >= 0) { rebuild_pending_ = true; return; }   // after the drop
    rebuild_pending_ = false;
    std::vector<Item> old;
    old.swap(items_);
    std::vector<Item> it;
    it.push_back({Start});
    if (search_mode_ != "hidden") it.push_back({Search});
    if (show_taskview_) it.push_back({TaskView});
    size_t first_app = it.size();
    for (auto &p : pins_) { Item a{App}; a.app = p; a.pinned = true; it.push_back(a); }
    // B-29: a window joins the entry of its app: desktop id, its lower-case form or the file's StartupWMClass
    std::vector<std::pair<std::string, std::string>> keys;   // (lower id, lower wm class) per entry
    for (size_t i = first_app; i < it.size(); i++) {
        std::string d = launch::desktop_path(it[i].app);
        keys.push_back({lower(it[i].app), d.empty() ? std::string() : lower(config::get(d, "Desktop Entry", "StartupWMClass"))});
    }
    for (auto *w : tasks::all()) {
        if (!w->ready || w->skip_taskbar()) continue;
        std::string a = lower(w->app_id);
        // G28: KDE's file dialogs (the portal) and the polkit password prompt are dialogs of another app, not apps:
        // no dock entry of their own with a generic icon (both stay on top of the app that asked)
        if (a == "org.freedesktop.impl.portal.desktop.kde" || a == "xdg-desktop-portal-kde" ||
            a.find("polkit-kde-authentication-agent") != std::string::npos) continue;
        long slot = -1;
        for (size_t i = 0; i < keys.size() && slot < 0; i++)
            if (a == keys[i].first || (!keys[i].second.empty() && a == keys[i].second)) slot = long(first_app + i);
        if (slot < 0) {
            Item n{App};
            n.app = w->app_id;
            it.push_back(n);
            slot = long(it.size() - 1);
            std::string d = launch::desktop_path(n.app);
            keys.push_back({a, d.empty() ? std::string() : lower(config::get(d, "Desktop Entry", "StartupWMClass"))});
        }
        it[size_t(slot)].wins.push_back(w);
    }
    uint64_t now = Loop::now_us();
    for (auto &x : it) {
        if (x.kind != App) continue;
        std::string d = launch::desktop_path(x.app);
        x.icon = d.empty() ? x.app : config::get(d, "Desktop Entry", "Icon", x.app);
        if (d.empty()) {
            // no .desktop file (Wine/Proton windows: "notepad.exe", "wine", "steam_app_…"): the icon name the window
            // gives, else the Windows-program icon; the app id itself was no icon name, so the tile was blank (S4)
            std::string la = lower(x.app);
            bool exe = (la.size() > 4 && !la.compare(la.size() - 4, 4, ".exe")) || !la.compare(0, 4, "wine") ||
                       !la.compare(0, 9, "steam_app") || !la.compare(0, 6, "proton");
            // KIO's own message boxes ("Error — KIO Client") took the icon of the program KIO tried to start (a
            // Wine "W" for an .exe; global retest M16): a message icon instead
            if (la.find("kioclient") != std::string::npos) x.icon = "dialog-warning";
            else if (!x.wins.empty() && !x.wins[0]->icon.empty()) x.icon = x.wins[0]->icon;
            else if (exe) x.icon = "application-x-ms-dos-executable";
        } else if (x.app == "systemsettings" && !x.wins.empty()) {
            if (std::string k = kcm_icon(x.wins[0]->title); !k.empty()) x.icon = k;
        }
        x.name = desktop_name(d, !x.wins.empty() && !x.wins[0]->title.empty() ? x.wins[0]->title : x.app);
        x.win_app = bar::windows_app(x.app) || (!d.empty() && bar::windows_app(d));
        // keep the motion state of the same entry (B-31/B-33/B-40)
        for (auto &o : old)
            if (o.kind == App && o.app == x.app) {
                x.sc_from = o.sc_from; x.sc_to = o.sc_to; x.sc_t0 = o.sc_t0;
                x.act_from = o.act_from; x.act_to = o.act_to; x.act_t0 = o.act_t0;
                x.launch_t0 = x.wins.empty() ? o.launch_t0 : 0;
                x.slide_from = o.slide_from; x.slide_t0 = o.slide_t0;
                break;
            }
        float target = x.active() ? 1.f : 0.f;
        if (x.act_to != target) {
            int ms = theme::get().ms(180);
            float cur = x.act_from + (x.act_to - x.act_from) * ease_out(prog(x.act_t0, ms));
            x.act_from = ms > 0 ? cur : target;
            x.act_to = target;
            x.act_t0 = ms > 0 ? now : 0;
        }
    }
    for (auto &o : old)   // the fixed buttons keep their press / hover scale too
        if (o.kind != App)
            for (auto &x : it) if (x.kind == o.kind) { x.sc_from = o.sc_from; x.sc_to = o.sc_to; x.sc_t0 = o.sc_t0; }
    it.push_back({Trailing});
    items_.swap(it);
    if (hover_ >= int(items_.size())) hover_ = -1;
    press_ = -1;
    layout();
    invalidate();
}

void Bar::layout() {
    // row (B-08/B-10): Start, Search (box 160 / icon 50 / hidden), Task View, apps, trailing slot (B-12/B-13)
    bool unpinned = false;
    for (auto &i : items_) if (i.kind == App && !i.pinned) unpinned = true;
    float row = 1;
    for (auto &i : items_) {
        i.w = i.kind == Trailing ? 5 : i.kind == Search ? search_w(search_mode_) : kPitch;   // 5 px end padding (B-12)
        row += i.w;
    }
    if (unpinned) row += 8;
    row_w_ = row;
    // split: the dock window is exactly the row (B-09), items from x = 1; taskbar: row centred on the screen
    if (!split_ && row_ && w_ > 0 && h_ > 0) row_->measure(float(h_), scale());   // taskbar_left needs its width
    float x = split_ ? 1 : taskbar_left() + 1;
    bool gap_done = false;
    for (auto &i : items_) {
        if (i.kind == App && !i.pinned && !gap_done) { x += 8; gap_done = true; }
        i.x = x;
        x += i.w;
    }
    publish_geometry();
    if (split_) {
        int want = int(std::ceil(row));
        if (want != dock_want_) {
            // the dock re-centres under a still pointer: its old hover tile is stale until the next motion
            if (hover_ >= 0 && drag_ < 0) { int o = hover_; hover_ = -1; retarget(o); tip_schedule(); }
            dock_want_ = want;
        }
        place_dock();   // sets the size too (the width, or 0 when the side margins place it)
        publish_room();
        return;
    }
    // taskbar: the status row and the clock at the right, 14 px from the edge (SA-20)
    if (w_ > 0) row_->place(w_ - kTaskbarRight - row_->measure(float(h_), scale()));
    publish_room();
}

void Bar::resized() {
    layout();
}

float Bar::item_scale(const Item &it) const {
    return it.sc_from + (it.sc_to - it.sc_from) * ease_out(prog(it.sc_t0, theme::get().ms(theme::T::fastMs)));
}

bool Bar::animating() {
    if (row_ && row_->animating()) return true;
    if (!visible()) return false;
    const auto &t = theme::get();
    int fast = t.ms(theme::T::fastMs);
    uint64_t now = Loop::now_us();
    for (auto &it : items_) {
        if (it.sc_t0 && prog(it.sc_t0, fast) < 1) return true;
        if (it.act_t0 && prog(it.act_t0, t.ms(180)) < 1) return true;
        if (it.slide_t0 && prog(it.slide_t0, fast) < 1) return true;
        if (it.launch_t0 && now >= it.launch_t0 && now - it.launch_t0 < 8000000 && t.motion > 0) return true;
    }
    return drag_ >= 0 && drag_t0_ && prog(drag_t0_, t.ms(120)) < 1;
}

// hover / press changed on item i: its new scale target (B-15 fixed tiles 0.88 pressed; B-31 app icon 1.1 / 0.86)
void Bar::retarget(int i) {
    if (i < 0 || i >= int(items_.size())) return;
    Item &it = items_[size_t(i)];
    if (it.kind == Trailing) return;
    float t = 1;
    if (it.kind == App) t = i == press_ ? .86f : i == hover_ ? 1.1f : 1.f;
    else t = i == press_ ? .88f : 1.f;
    if (t != it.sc_to) {
        int ms = theme::get().ms(theme::T::fastMs);
        it.sc_from = ms > 0 ? item_scale(it) : t;
        it.sc_to = t;
        it.sc_t0 = ms > 0 ? Loop::now_us() : 0;
    }
    item_rect_invalidate(i);
}

Rect Bar::tile(const Item &it) const {
    if (it.kind == Search && search_mode_ == "box") return {it.x + 5, (h_ - 32) / 2.f, 150, 32};   // B-22
    return {it.x + (it.w - kTile) / 2, (h_ - kTile) / 2.f, kTile, kTile};
}

int Bar::hit(float x, float y) const {
    if (y < 0 || y >= h_) return -1;
    for (size_t i = 0; i < items_.size(); i++) {
        const Item &it = items_[i];
        if (it.kind == Trailing) continue;
        if (x >= it.x && x < it.x + it.w) return int(i);
    }
    return -1;
}

void Bar::item_rect_invalidate(int i) {
    if (i < 0 || i >= int(items_.size())) return;
    invalidate(Rect{items_[size_t(i)].x - 6, 0, items_[size_t(i)].w + 12, float(h_)});
}

void Bar::paint_item(Canvas &c, const Item &it, int idx) {
    const auto &t = theme::get();
    Rect r = tile(it);
    bool dragged = idx == drag_;
    if (dragged) r.x = drag_x_ - grab_dx_ + (it.w - kTile) / 2;
    else if (it.slide_t0) {   // B-42: the others slide to their new slots
        float p = ease_out(prog(it.slide_t0, t.ms(theme::T::fastMs)));
        r.x += it.slide_from * (1 - p);
    }
    bool open = !split_ && it.kind == Start && popups::open_on("start", shown_on());   // B-20: taskbar only
    float sc = item_scale(it);
    bool box = it.kind == Search && search_mode_ == "box";
    if (it.kind == App) {
        Color bg = idx == press_ ? t.pressed() : idx == hover_ && drag_ < 0 ? t.hover() : Color{};
        if (bg.a && !dragged) c.round(r, theme::T::rSm, bg);
    } else if (it.kind != Trailing) {
        Color bg = idx == press_ ? t.pressed() : (idx == hover_ || open) ? t.hover() : Color{};
        if (box) bg = idx == hover_ ? (t.dark ? Color::white(.12f) : Color::black(.09f)) : (t.dark ? Color::white(.08f) : Color::black(.06f));
        Rect br{r.x + r.w * (1 - sc) / 2, r.y + r.h * (1 - sc) / 2, r.w * sc, r.h * sc};
        if (bg.a) c.round(br, box ? 16 : 10, bg);
    }
    float s = c.scale();
    // B-16: glyphs white on the dark bar, #1F1F23 on the light one
    Color gcol = t.dark ? Color::rgb(0xFFFFFF) : Color::rgb(0x1F1F23);
    auto draw_glyph = [&](const char *name, float size, float stroke, float gx, float gy) {
        int px = int(std::lround(size * s));
        if (pixman_image_t *m = glyph::mask(name, px, stroke))
            c.mask(m, c.px(gx), c.px(gy), gcol);
    };
    switch (it.kind) {
    case Start: {
        float sz = 26 * sc;
        int px = int(std::lround(26 * s));
        pixman_image_t *logo = icon::get("/usr/share/delayos/logo/delayos.svg", px);
        Rect d{r.x + (r.w - sz) / 2, r.y + (r.h - sz) / 2, sz, sz};
        if (logo) { if (sc == 1) c.image(logo, d.x, d.y); else c.image_scaled(logo, d); }
        else c.round(d, sz / 2, t.accent);
        break;
    }
    case Search:
        if (box) {   // B-22: glyph 15 at +12, "검색" at +36, fsBody
            draw_glyph("search", 15, 2, r.x + 12, r.y + (r.h - 15) / 2);
            if (!search_label_.same(_("Search"), theme::T::fsBody, Weight::Normal, s))
                search_label_.set(_("Search"), theme::T::fsBody, Weight::Normal, s);
            c.text(search_label_, r.x + 36, r.y + r.h / 2 + search_label_.ascent() / 2 - 1.5f,
                   t.dark ? Color::rgb(0xC9CDD4) : Color::rgb(0x3A3E46));
        } else {
            float sz = 18 * sc;
            draw_glyph("search", sz, 2, r.x + (r.w - sz) / 2, r.y + (r.h - sz) / 2);
        }
        break;
    case TaskView: {
        float sz = 18 * sc;
        draw_glyph("taskview", sz, 1.9f, r.x + (r.w - sz) / 2, r.y + (r.h - sz) / 2);
        break;
    }
    case App: {
        if (dragged) sc = 1 + .08f * ease_out(prog(drag_t0_, t.ms(120)));   // B-42: 1.08 in 120 ms
        float lift = 0;   // B-40 launch bounce: up 7 px in 170 ms, down in 170 ms, 120 ms pause, until a window (8 s)
        uint64_t now = Loop::now_us();
        if (it.launch_t0 && now >= it.launch_t0 && now - it.launch_t0 < 8000000 && t.motion > 0) {
            float ph = float((now - it.launch_t0) % 460000) / 1000.f;
            if (ph < 170) { float u = ph / 170; lift = 7 * (1 - (1 - u) * (1 - u)); }
            else if (ph < 340) { float u = (ph - 170) / 170; lift = 7 * (1 - u * u); }
        }
        float sz = 28 * sc;
        Rect d{r.x + (r.w - sz) / 2, r.y + (r.h - sz) / 2 - lift, sz, sz};
        // M16: the icon of the app (its .desktop file, or what the window gave when it has none); a window icon of its
        // own put the generic gear on Network Connections and System Settings modules
        const std::string &iname = it.icon.empty() && !it.wins.empty() ? it.wins[0]->icon : it.icon;
        // crisp at rest (28 px, or the 31 px hover size); scaled only while the size moves
        bool rest = !dragged && prog(it.sc_t0, t.ms(theme::T::fastMs)) >= 1;
        bool big = std::fabs(sc - 1.1f) < .001f;
        int base = rest && big ? 31 : 28;
        pixman_image_t *im = icon::get(iname, int(std::lround(base * s)));
        float alpha = dragged ? .85f : 1.f;
        if (im) {
            if (rest && (sc == 1 || big)) {
                float ix = std::round((r.x + (r.w - float(base)) / 2) * s) / s, iy = std::round((r.y + (r.h - float(base)) / 2 - lift) * s) / s;
                c.image(im, ix, iy, alpha);
            } else c.image_scaled(im, d, alpha);
        } else c.round(d, 8 * sc, t.hover());
        if (it.win_app) {   // B-34: Windows-engine badge at the icon's bottom right
            float bx = d.x + d.w - 7, by = d.y + d.h - 7;
            c.round(Rect{bx, by, 9, 9}, 4.5f, t.dark ? Color::rgb(0x10202C) : Color::rgb(0xFFFFFF));
            c.round(Rect{bx + 1.5f, by + 1.5f, 6, 6}, 3, Color::rgb(0x3B82F6));
        }
        if (!it.wins.empty() && !dragged) {   // B-33: dot ↔ 12x3 accent bar, the bar grows from x 0.33
            float a = it.act_from + (it.act_to - it.act_from) * ease_out(prog(it.act_t0, t.ms(180)));
            float by = h_ - 3, cx = r.x + r.w / 2;
            if (a > .01f) { float bw = 12 * (.33f + .67f * a); c.round(Rect{cx - bw / 2, by - 3, bw, 3}, 1.5f, t.accent.with_alpha(a)); }
            if (a < .99f) { float dw = 4 * (1 - a); c.round(Rect{cx - dw / 2, by - 2 - dw / 2, dw, dw}, dw / 2, t.glyph().with_alpha(1 - a)); }
        }
        break;
    }
    case Trailing:   // 5 px end padding, nothing drawn (B-12)
        break;
    }
}

void Bar::paint(Canvas &c, const Rect &dirty) {
    if (split_) paint_panel(c, float(w_), float(h_), theme::T::rLg);
    else {
        c.fill_src(Rect{0, 0, float(w_), float(h_)}, panel_colour());
        theme::light_edge(c, 0, 0, float(w_), 0);   // radius 0 in taskbar mode (B-06)
    }
    for (size_t i = 0; i < items_.size(); i++) {
        const Item &it = items_[i];
        if (int(i) == drag_) continue;
        if (it.x - 8 > dirty.x + dirty.w || it.x + it.w + 8 < dirty.x) continue;
        paint_item(c, it, int(i));
    }
    if (drag_ >= 0 && drag_ < int(items_.size())) paint_item(c, items_[size_t(drag_)], drag_);   // above the others
    if (row_) row_->paint(c, dirty);
    if (peek_hover_) {   // SA-21: a 1 px line, 55 % of the bar height, foreground at 45 %
        float lh = std::round(float(h_) * .55f);
        c.fill(Rect{float(w_) - 4, std::round((float(h_) - lh) / 2), 1, lh}, theme::get().text().with_alpha(.45f));
    }
}

void Bar::set_peek_hover(bool on) {
    if (on == peek_hover_) return;
    peek_hover_ = on;
    invalidate(Rect{float(w_) - 8, 0, 8, float(h_)});
}

// B-17/B-21/B-25/B-27: tooltip after the pointer rests 500 ms; never with a menu, a popup or a drag open (B-28)
void Bar::tip_schedule() {
    if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
    tooltip::hide();
    int h = hover_;
    if (h < 0 || drag_ >= 0) return;
    tip_timer_ = Loop::get().after(500, [this, h] {
        tip_timer_ = -1;
        if (hover_ != h || press_ >= 0 || drag_ >= 0 || h >= int(items_.size()) || menu::open() || popups::any_open()) return;
        const Item &it = items_[size_t(h)];
        std::string text = it.kind == Start ? _("Start") : it.kind == Search ? _("Search") : it.kind == TaskView ? _("Task view") : it.name;
        if (text.empty()) return;
        Output *o = shown_on();
        float W = out_w(o, float(w_));
        float left = split_ ? dock_left(W) : 0;
        float cx = left + it.x + it.w / 2;
        tooltip::show(o, text, W - cx, float(h_) + (split_ ? kDockGap : 0) + 6);
    });
}

void Bar::pointer_enter(float x, float y) {
    if (hide_timer_ >= 0) { Loop::get().cancel(hide_timer_); hide_timer_ = -1; }
    over_ = true;
    pointer_motion(x, y);
}

void Bar::pointer_motion(float x, float y) {
    if (row_) row_->motion(x, y);
    set_peek_hover(drag_ < 0 && in_peek(x));
    if (drag_ >= 0) {   // B-42: follow the pointer; the pin moves to the slot under it
        drag_x_ = x;
        size_t first = 0, npin = 0;
        for (size_t i = 0; i < items_.size(); i++)
            if (items_[i].kind == App) { if (!npin && items_[i].pinned) first = i; if (items_[i].pinned) npin++; }
        if (npin) {
            int slot = std::clamp(int(std::floor((x - items_[first].x) / kPitch)), 0, int(npin) - 1);
            int cur = drag_ - int(first);
            if (slot != cur) {
                std::vector<float> oldx;
                for (auto &i : items_) oldx.push_back(i.x);
                Item moved = items_[size_t(drag_)];
                items_.erase(items_.begin() + drag_);
                items_.insert(items_.begin() + long(first) + slot, moved);
                std::string p = pins_[size_t(cur)];
                pins_.erase(pins_.begin() + cur);
                pins_.insert(pins_.begin() + slot, p);
                drag_ = int(first) + slot;
                hover_ = -1;
                layout();
                uint64_t now = theme::get().ms(theme::T::fastMs) > 0 ? Loop::now_us() : 0;
                // the slots in between slide over (B-42): the item now at j was at j + 1 (moved right) or j − 1
                int lo = std::min(cur, slot) + int(first), hi = std::max(cur, slot) + int(first);
                for (int j = lo; j <= hi; j++) {
                    if (j == drag_) continue;
                    float from = slot > cur ? oldx[size_t(j + 1)] : oldx[size_t(j - 1)];
                    items_[size_t(j)].slide_from = from - items_[size_t(j)].x;
                    items_[size_t(j)].slide_t0 = now;
                }
            }
        }
        invalidate();
        return;
    }
    if (lbtn_ && press_ >= 0 && !locked_ && std::fabs(x - press_x_) > 8) {   // B-41/B-50: 8 px, left button, unlocked
        Item &it = items_[size_t(press_)];
        if (it.kind == App && it.pinned) {
            drag_ = press_;
            grab_dx_ = press_x_ - it.x;
            drag_x_ = x;
            drag_t0_ = theme::get().ms(120) > 0 ? Loop::now_us() : 0;
            press_ = -1;
            it.sc_from = it.sc_to = 1;
            it.sc_t0 = 0;
            tip_schedule();
            pointer_motion(x, y);   // now dragging: the slot under the pointer at once
            return;
        }
    }
    int h = hit(x, y);
    if (h == hover_) return;
    int old = hover_;
    hover_ = h;
    retarget(old);
    retarget(hover_);
    tip_schedule();
}

void Bar::pointer_leave() {
    if (row_) row_->leave();
    set_peek_hover(false);
    peek_press_ = false;
    over_ = false;
    int old = hover_;
    hover_ = -1;
    retarget(old);
    if (press_ >= 0 && drag_ < 0) { int p = press_; press_ = -1; retarget(p); }
    tip_schedule();
    if (autohide_) schedule_hide();
}

void Bar::pointer_button(uint32_t button, bool pressed, float x, float y) {
    if (row_) row_->button(button, pressed, x, y);
    if (tip_timer_ >= 0) { Loop::get().cancel(tip_timer_); tip_timer_ = -1; }
    tooltip::hide();
    int h = hit(x, y);
    if (pressed) {
        peek_press_ = button == BTN_LEFT && in_peek(x);
        if (button == BTN_LEFT) { lbtn_ = true; press_x_ = x; }
        if (button == BTN_RIGHT) menu_was_open_ = menu_mine_ && menu::open();
        press_ = h;
        retarget(h);
        return;
    }
    if (button == BTN_LEFT) lbtn_ = false;
    if (drag_ >= 0) {   // B-43: the new order is saved
        if (button != BTN_LEFT) return;
        int d = drag_;
        drag_ = -1;
        items_[size_t(d)].slide_from = drag_x_ - grab_dx_ - items_[size_t(d)].x;
        items_[size_t(d)].slide_t0 = theme::get().ms(theme::T::fastMs) > 0 ? Loop::now_us() : 0;
        save_pins();
        if (rebuild_pending_) rebuild();
        else { layout(); invalidate(); }
        return;
    }
    if (button == BTN_LEFT && peek_press_) {   // SA-21: click puts the windows away / brings them back
        peek_press_ = false;
        if (in_peek(x)) show_desktop();
    }
    int p = press_;
    press_ = -1;
    retarget(p);
    bool in_row = row_ && row_->contains(x);
    if (button == BTN_RIGHT && !in_row && (h < 0 || items_[size_t(h)].kind == Search || items_[size_t(h)].kind == TaskView)) {
        open_bar_menu(x);   // B-24/B-26/B-48
        return;
    }
    if (p != h || h < 0) return;
    Item &it = items_[size_t(h)];
    {   // PW-05: Start / Win+X / the command bar grow out of the clicked button
        Rect pl = placed(), t = tile(it);
        popups::note_click(shown_on(), pl.x + t.x + t.w / 2, pl.y + t.y + t.h / 2);
    }
    switch (it.kind) {
    case Start: popups::toggle(button == BTN_RIGHT ? "winx" : "start"); break;
    case Search: if (button == BTN_LEFT) popups::toggle("commandbar"); break;
    case TaskView: if (button == BTN_LEFT) launch::run({"delay-shell-activate", "taskview"}); break;
    case App:
        if (button == BTN_RIGHT) { open_app_menu(it); break; }
        if (button == BTN_MIDDLE) { launch::app(it.app); it.launch_t0 = Loop::now_us() + 350000; }
        else if (button == BTN_LEFT) click_app(it);
        break;
    default: break;
    }
    for (auto &i : items_)
        if (i.launch_t0 && theme::get().motion > 0) {   // B-40: frames start once the 350 ms have passed
            if (bounce_timer_ >= 0) Loop::get().cancel(bounce_timer_);
            bounce_timer_ = Loop::get().after(360, [this] { bounce_timer_ = -1; invalidate(); });
            break;
        }
}

void Bar::click_app(Item &it) {
    if (it.wins.empty()) {
        launch::app(it.app);
        it.launch_t0 = Loop::now_us() + 350000;   // B-40: bounce when no window came within 350 ms
        return;
    }
    // B-36/B-37: single active window minimises; otherwise cycle to the next window
    if (it.wins.size() == 1 && it.wins[0]->active()) tasks::minimize(it.wins[0]);
    else {
        size_t n = 0;
        for (size_t i = 0; i < it.wins.size(); i++) if (it.wins[i]->active()) n = i + 1;
        tasks::activate(it.wins[n % it.wins.size()]);
    }
}

bool Bar::activate_entry(unsigned n) {
    unsigned k = 0;
    for (auto &it : items_)
        if (it.kind == App && ++k == n) { click_app(it); return true; }
    return false;
}

void Bar::save_pins() {
    // same format as the QML dock: applications:<id>.desktop, comma separated
    std::string v;
    for (auto &p : pins_) { if (!v.empty()) v += ','; v += "applications:" + p + ".desktop"; }
    config::set("delayosrc", "Dock", "launchers", v);
}

// B-44: .desktop files dropped on the bar are pinned (at the end, once)
void Bar::drop_pins(const std::vector<std::string> &uris) {
    bool any = false;
    for (auto &u : uris) {
        std::string id = pin_id(u);
        if (id.empty() || launch::desktop_path(id).empty() || std::find(pins_.begin(), pins_.end(), id) != pins_.end()) continue;
        pins_.push_back(id);
        any = true;
    }
    if (!any) return;
    save_pins();
    bar::config_changed.emit();
}

void Bar::open_app_menu(const Item &it) {
    if (!bar::app_menu) return;
    bar::AppMenuReq r;
    r.app = it.app;
    r.icon = it.icon;
    r.pinned = it.pinned;
    r.wins = it.wins;
    std::string d = launch::desktop_path(it.app);
    r.has_launcher = !d.empty();
    r.name = it.name.empty() ? it.app : it.name;
    std::string app = it.app;
    r.toggle_pin = [this, app] {
        auto p = std::find(pins_.begin(), pins_.end(), app);
        if (p != pins_.end()) pins_.erase(p);
        else pins_.push_back(app);
        save_pins();
        bar::config_changed.emit();   // every screen's dock
    };
    Output *o = output();
    r.output = o;
    float ow = out_w(o, o && o->width ? float(o->width) / scale() : float(w_));
    float left = split_ ? dock_left(ow) : 0;   // the dock is centred on its output (or pushed left, dock_left)
    r.x = left + it.x;
    r.w = it.w;
    r.bar_top = float(h_) + (split_ ? kDockGap : 0);
    bar::app_menu(r);
}

// CM-10/CM-11/CM-12: the bar menu, above the bar with its left edge at the pointer; a second right-click closes it
void Bar::open_bar_menu(float x) {
    if (menu_was_open_) { menu_was_open_ = false; menu::close(); return; }
    auto set = [](const char *group, const char *key, const std::string &v) {
        config::set("delayosrc", group, key, v);
        bar::config_changed.emit();
    };
    std::vector<MenuItem> m;
    MenuItem search;
    search.label = _("Search");
    search.glyph = "search";
    const std::pair<const char *, const char *> modes[] = {{"box", _("Show search box")}, {"icon", _("Icon only")}, {"hidden", _("Hide")}};
    for (auto &md : modes) {
        std::string v = md.first;
        search.sub.push_back({.label = md.second, .checked = search_mode_ == v, .checkable = true, .fn = [set, v] { set("Dock", "searchMode", v); }});
    }
    m.push_back(search);
    bool tv = show_taskview_;
    m.push_back({.label = _("Show Task View button"), .glyph = "s:taskview", .checked = tv, .checkable = true,
                 .fn = [set, tv] { set("Dock", "showTaskView", tv ? "false" : "true"); }});
    m.push_back({.separator = true});
    m.push_back({.label = _("Show desktop"), .glyph = "monitor", .fn = [] { show_desktop(); }});
    m.push_back({.separator = true});
    m.push_back({.label = _("Task Manager"), .glyph = "activity", .fn = [] { bar::launch_key("taskmanager"); }});
    m.push_back({.separator = true});
    bool lk = locked_;
    m.push_back({.label = _("Lock the taskbar"), .glyph = "lock", .checked = lk, .checkable = true,
                 .fn = [set, lk] { set("Dock", "locked", lk ? "false" : "true"); }});
    bool tb = !split_;
    m.push_back({.label = tb ? _("Switch to dock") : _("Switch to taskbar"), .glyph = "arrow-left-right",
                 .fn = [tb] { launch::run({"setsid", "-f", "delay-shell-layout", tb ? "split" : "taskbar"}); }});
    if (split_) {   // CM-12: the current value each time the menu opens
        bool ah = config::get("delayosrc", "Shell", "autohide", "false") == "true";
        m.push_back({.label = _("Auto-hide"), .glyph = "chevron-down", .checked = ah, .checkable = true,
                     .fn = [ah] { launch::run({"setsid", "-f", "delay-shell-layout", "autohide", ah ? "off" : "on"}); }});
    }
    m.push_back({.label = _("Taskbar settings"), .glyph = "settings",
                 .fn = [] { launch::run({"setsid", "-f", "delay-settings", "personalisation#dock"}); }});
    Output *o = shown_on();
    float W = out_w(o, float(w_)), H = out_h(o, 0);
    float left = split_ ? dock_left(W) : 0;
    float top = H - float(h_) - (split_ ? kDockGap : 0);
    menu::popup(o, left + x, top - 8, std::move(m), true);
    menu_mine_ = true;
}

void Bar::pointer_axis(float, float dy) {
    if (row_) row_->axis(dy);
}

// B-45: every task's icon rectangle as KWin's minimise target, 250 ms after the row last moved
void Bar::publish_geometry() {
    if (geo_timer_ >= 0) Loop::get().cancel(geo_timer_);
    geo_timer_ = Loop::get().after(250, [this] {
        geo_timer_ = -1;
        if (!visible()) return;
        for (auto &it : items_) {
            if (it.kind != App) continue;
            Rect r = tile(it);
            for (auto *w : it.wins) tasks::set_minimized_geometry(w, wl(), int(r.x), int(r.y), int(r.w), int(r.h));
        }
    });
}

// ---- auto-hide (B-49): the dock (and the system group) slide down out of sight; the bottom edge brings them back
void Bar::schedule_hide() {
    if (!autohide_ || hidden_) return;
    if (hide_timer_ >= 0) Loop::get().cancel(hide_timer_);
    hide_timer_ = Loop::get().after(800, [this] {
        hide_timer_ = -1;
        if (!autohide_ || hidden_ || over_ || over_sys_ || drag_ >= 0 || popups::any_open() || menu::open()) return;
        hide_dock();
    });
}

void Bar::hide_dock() {
    hidden_ = true;
    tooltip::hide();
    if (!edge_) edge_ = std::make_unique<EdgeStrip>(output(), this);
    edge_->show();
    animate(Motion::Slide, true, -1, -1, [this] { if (hidden_) hide(); });
    if (sys_) sys_->animate(Motion::Slide, true, -1, -1, [this] { if (hidden_ && sys_) sys_->hide(); });
}

void Bar::reveal() {
    if (!hidden_) return;
    hidden_ = false;
    if (edge_) edge_->hide();
    show();
    animate(Motion::Slide, false);
    if (sys_) { sys_->show(); sys_->animate(Motion::Slide, false); }
    schedule_hide();   // goes again unless the pointer moves onto it
}

void Bar::sys_hover(bool in) {
    over_sys_ = in;
    if (in) { if (hide_timer_ >= 0) { Loop::get().cancel(hide_timer_); hide_timer_ = -1; } }
    else if (autohide_) schedule_hide();
}

// ---------------------------------------------------------------- SysGroup

static constexpr float kSysPad = 6;   // inner padding left/right, like the dock's tiles inside their 50 px slots

SysGroup::SysGroup(Output *o) : Surface([o] {
    LayerSpec s;
    s.layer = LayerSpec::Top;
    s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
    s.width = 200;
    s.height = Bar::kDockH;
    s.exclusive = -1;   // its margins count from the screen edge, not from the dock's reserved strip (it sat 64 px up)
    s.margin[1] = Bar::kDockGap;
    s.margin[2] = Bar::kDockGap;
    s.ns = "delayos-system";
    s.output = o;
    return s;
}()), row_([this](const Rect &r) { invalidate(r); }, [this] { fit(); invalidate(); }) {
    // the group floats kDockGap from the right and bottom edges
    row_.out = o;
    row_.host = this;
    row_.tip = [this](float cx, const std::string &t) { tooltip::show(shown_on(), t, float(Bar::kDockGap) + float(width()) - cx, float(Bar::kDockGap + Bar::kDockH) + 6); };
    theme_conn_ = theme::changed.connect([this] { invalidate(); });
    fit();
    show();
}

SysGroup::~SysGroup() { theme::changed.disconnect(theme_conn_); }

void SysGroup::fit() {
    float w = row_.measure(float(Bar::kDockH), scale()) + 2 * kSysPad;
    row_.place(kSysPad);
    int want = int(std::ceil(w));
    if (want != spec_.width) set_size(want, Bar::kDockH);
    if (on_fit) on_fit();
}

void SysGroup::resized() { fit(); }

// bar::tray_room: what is left between the dock / task list (+16 px) and the rest of the status row
void Bar::publish_room() {
    Output *o = output();
    if (!o || top_) return;   // dock layout: the top bar publishes it
    if (split_) {
        if (!sys_) return;
        float W = out_w(o, o->width > 0 ? float(o->width) / scale() : 0.f);
        if (W <= 0) return;
        float dock_right = dock_left(W) + row_w_;
        float pill_fixed = sys_->row().fixed_width() + 2 * kSysPad;
        bar::set_room(o, std::max(0.f, (W - kDockGap - pill_fixed) - (dock_right + 16)));
    } else {
        if (w_ <= 0 || !row_) return;
        float tasks_right = taskbar_left() + row_w_;
        bar::set_room(o, std::max(0.f, (float(w_) - kTaskbarRight - row_->fixed_width()) - (tasks_right + 16)));
    }
}

void SysGroup::paint(Canvas &c, const Rect &dirty) {
    paint_panel(c, float(w_), float(h_), theme::T::rLg);
    row_.paint(c, dirty);
}

// ---------------------------------------------------------------- TopBar (dock layout, TB-01..13)

TopBar::TopBar(Output *o) : Surface([o] {
    LayerSpec s;
    s.layer = LayerSpec::Top;
    s.anchor = LayerSpec::AnchorTop | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
    s.height = Bar::kTopH;
    s.exclusive = Bar::kTopH;   // TB-01: reserves its 28 px
    s.ns = "delayos-topbar";
    s.output = o;
    return s;
}()), row_([this](const Rect &r) { invalidate(r); }, [this] { fit(); invalidate(); }) {
    row_.out = o;
    row_.host = this;
    row_.topbar = true;
    // tips under the top bar (the tooltip module measures from the bottom edge)
    row_.tip = [this](float cx, const std::string &t) {
        Output *so = shown_on();
        float H = out_h(so, 0);
        if (H > 0) tooltip::show(so, t, float(width()) - cx, H - float(Bar::kTopH) - 6 - 28);
    };
    task_conn_ = tasks::changed.connect([this] { update_name(); });
    theme_conn_ = theme::changed.connect([this] { label_ = TextLayout(); update_name(); invalidate(); });
    pop_conn_ = popups::changed.connect([this] { invalidate(logo()); });
    update_name();
    show();
}

TopBar::~TopBar() {
    tasks::changed.disconnect(task_conn_);
    theme::changed.disconnect(theme_conn_);
    popups::changed.disconnect(pop_conn_);
    bar::drop_room(output());
}

Rect TopBar::logo() const { return {27 - 14, (Bar::kTopH - 22) / 2.f, 28, 22}; }   // TB-04

// TB-08/TB-09: the active window's app name, "Windows 앱" for the Windows engine, "바탕 화면" with none
void TopBar::update_name() {
    std::string n = _("Desktop");
    bool found = false;
    for (auto *w : tasks::all())
        if (w->ready && w->active()) {
            found = true;
            if (bar::windows_app(w->app_id)) n = _("Windows apps");
            else n = desktop_name(launch::desktop_path(w->app_id), w->title.empty() ? w->app_id : w->title);
            break;
        }
    // our own menu or popup took the focus: the window it came from stays named (no flash of "바탕 화면")
    if (!found && !name_.empty() && (menu::open() || popups::any_open())) return;
    if (n == name_) return;
    bool first = name_.empty();
    name_ = n;
    name_t0_ = !first && theme::get().ms(160) > 0 ? Loop::now_us() : 0;   // TB-10
    invalidate(Rect{40, 0, std::max(0.f, row_.x() - 40), float(Bar::kTopH)});
}

bool TopBar::animating() { return (name_t0_ && prog(name_t0_, theme::get().ms(160)) < 1) || row_.animating(); }

void TopBar::fit() {
    if (w_ <= 0) return;
    float rw = row_.measure(float(Bar::kTopH), scale());
    row_.place(float(w_) - 8 - rw);   // SA-06: 8 px from the edge
    // tray room: the space left of the row down to the label's minimum (TB-12: 120 px from x 48)
    if (Output *o = output()) bar::set_room(o, std::max(0.f, (float(w_) - 8 - row_.fixed_width()) - (48 + 120 + 16)));
    if (on_fit) on_fit();
}

void TopBar::resized() { fit(); }

void TopBar::paint(Canvas &c, const Rect &dirty) {
    const auto &t = theme::get();
    float W = float(w_), H = float(h_);
    c.fill_src(Rect{0, 0, W, H}, panel_colour());                // TB-03
    theme::light_edge(c, 0, H - 1.5f, W, 0);                     // along the bottom edge
    Rect lg = logo();
    bool open = popups::open_on("start", shown_on());
    Color bg = press_ == 1 ? (t.dark ? Color::white(.16f) : Color::black(.12f))
             : (hover_ == 1 || open) ? (t.dark ? Color::white(.10f) : Color::black(.07f)) : Color{};   // TB-05
    if (bg.a) c.round(lg, theme::T::rSm, bg);
    int px = int(std::lround(16 * c.scale()));
    if (pixman_image_t *im = icon::get("/usr/share/delayos/logo/delayos.svg", px)) c.image(im, lg.x + 6, lg.y + 3);
    else c.round(Rect{lg.x + 6, lg.y + 3, 16, 16}, 8, t.accent);
    // TB-07: label at x 48, fsBody Medium, elided 8 px before the status row
    float maxw = std::max(0.f, row_.x() - 8 - 48);
    if (!label_.same(name_, theme::T::fsBody, Weight::Medium, c.scale(), maxw))
        label_.set(name_, theme::T::fsBody, Weight::Medium, c.scale(), maxw);
    float p = ease_out(prog(name_t0_, t.ms(160)));
    Color lc = t.dark ? Color::rgb(0xBDBDC3) : Color::rgb(0x1F1F23);
    c.push_clip(Rect{40, 0, std::max(0.f, row_.x() - 40), H - 1.5f});
    c.text(label_, 48 - 6 * (1 - p), H / 2 + label_.ascent() / 2 - 1.5f, lc.with_alpha(.25f + .75f * p));
    c.pop_clip();
    row_.paint(c, dirty);
}

void TopBar::pointer_motion(float x, float y) {
    row_.motion(x, y);
    Rect lg = logo();
    int h = x >= lg.x && x < lg.x + lg.w && y >= 0 && y < float(h_) ? 1 : 0;
    if (h != hover_) { hover_ = h; invalidate(lg); }
}

void TopBar::pointer_leave() {
    row_.leave();
    if (hover_ || press_) { hover_ = press_ = 0; invalidate(logo()); }
}

void TopBar::pointer_button(uint32_t button, bool pressed, float x, float y) {
    if (row_.contains(x)) { row_.button(button, pressed, x, y); return; }
    Rect lg = logo();
    bool on_logo = x >= lg.x && x < lg.x + lg.w;
    if (pressed) { press_ = on_logo ? 1 : 0; invalidate(lg); return; }
    bool was = press_ == 1;
    press_ = 0;
    invalidate(lg);
    if (on_logo && was) {   // TB-06: Start grows from the logo; right-click Win+X
        Rect pl = placed();
        popups::note_click(shown_on(), pl.x + lg.x + lg.w / 2, pl.y + lg.y + lg.h / 2);
        popups::toggle(button == BTN_RIGHT ? "winx" : "start");
        return;
    }
    if (!on_logo && button == BTN_RIGHT) {   // TB-11: CM-40 under the bar
        std::vector<MenuItem> m;
        m.push_back({.label = _("Task Manager"), .glyph = "activity", .fn = [] { bar::launch_key("taskmanager"); }});
        m.push_back({.label = _("Show desktop"), .glyph = "monitor", .fn = [] { show_desktop(); }});
        m.push_back({.separator = true});
        m.push_back({.label = _("Switch to taskbar"), .glyph = "arrow-left-right",
                     .fn = [] { launch::run({"setsid", "-f", "delay-shell-layout", "taskbar"}); }});
        m.push_back({.label = _("Settings"), .glyph = "settings", .fn = [] { bar::launch_key("settings"); }});
        menu::popup(shown_on(), x, float(Bar::kTopH) + 6, std::move(m), false, 216);
    }
}

} // namespace ds

namespace ds {
// split layout on a narrow screen (1280 px at 200 %, 640 logical): the centred dock covered the left part
// of the system pill (volume, 한/A). The dock moves left just enough to leave the pill's fixed part, 54 px of
// tray (S3: ^ + 한/A) and 16 px; never closer than kDockGap to the left edge.
float Bar::dock_left(float W) const {
    float w = row_w_ > 0 ? row_w_ : float(w_);
    float centred = (W - w) / 2;
    if (!split_ || !sys_) return centred;
    float pill = sys_->row().fixed_width() + 2 * kSysPad + 54;
    float limit = W - kDockGap - pill - 16 - w;
    return std::max(float(kDockGap), std::min(centred, limit));
}

void Bar::place_dock() {
    Output *o = output();
    if (!split_ || !o) return;
    float W = out_w(o, o->width > 0 ? float(o->width) / scale() : 0.f);
    if (W <= 0) return;
    int want = dock_want_ > 0 ? dock_want_ : int(std::ceil(row_w_ > 0 ? row_w_ : float(w_)));
    float w = float(want);
    float x = dock_left(W);
    if (x >= (W - w) / 2 - 0.5f) {   // centred: anchored to the bottom only, its own width
        set_anchor(LayerSpec::AnchorBottom);
        if (spec_.width != want) set_size(want, kDockH);
        set_margin(0, 0, kDockGap, 0);
    } else {
        // three edges, width 0, placed by the side margins (width = screen - left - right). A corner anchor
        // (bottom + left) makes the compositor ignore the exclusive zone (maximized windows under the dock at
        // 150/200 %); a fixed width with both side margins is centred first and then shrunk by the margins in
        // KWin, which went negative at 200 % and KWin closed the dock as invalid geometry (final ISO retest K4).
        // Order: anchor, size, margins: every commit in between is a valid geometry.
        int l = int(std::lround(x));
        int r = std::max(0, int(std::lround(W)) - l - want);
        set_anchor(LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight);
        if (spec_.width != 0) set_size(0, kDockH);
        set_margin(0, r, kDockGap, l);
    }
}
}

namespace ds {
// taskbar layout on a narrow screen (200 % on 1280x800): the centred task row ran under the status row's
// left end (the bell, 12-13). Same rule as dock_left: centred while the status row's fixed part + 54 px of
// tray + 16 px fit to its right, otherwise pushed left (never past the screen's left edge).
float Bar::taskbar_left() const {
    float centred = std::round((float(w_) - row_w_) / 2);
    if (split_ || top_ || !row_ || w_ <= 0) return centred;
    float limit = float(w_) - kTaskbarRight - (row_->fixed_width() + 54) - 16 - row_w_;
    return std::max(0.f, std::min(centred, std::round(limit)));
}
}

namespace ds {
// scale or resolution of this bar's output changed: the narrow-screen dock position (side margins from the
// logical width) and the tray room are computed again. With the old margins the dock was wider than the
// screen, KWin closed it as invalid geometry and the strip was no longer reserved (retest K4 at 200 %).
void Bar::output_changed() {
    Surface::output_changed();
    layout();
    publish_room();
    invalidate();
}
}

namespace ds {
// KWin closes a layer surface whose geometry does not fit the output ("invalid geometry", e.g. side margins from
// the old width right after a scale change). The bar then stayed dead: no dock, no reserved strip. Made again with
// margins from the current width; a few times only, so a geometry that never fits cannot loop.
void Bar::closed() {
    static int tries = 0;
    if (++tries > 5) return;
    Loop::get().defer([this] {
        hide();
        place_dock();
        show();
        layout();
        publish_room();
    });
}
}
