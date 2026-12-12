// 하는 일: bar.h 구현. 치수와 색은 체크리스트 B-xx (shell-native-parity.md) 를 따라요.
//          작업 표시줄 배치: 전체 너비 바 하나(앱 줄 가운데 + 오른쪽 StatusRow).
//          split 배치(기본): 가운데 떠 있는 독(앱만) + 오른쪽 아래 떠 있는 SysGroup(StatusRow 만).
#include "bar/bar.h"
#include "bar/tasks.h"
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
#include <ctime>
#include <linux/input-event-codes.h>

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
void (*app_menu)(const AppMenuReq &) = nullptr;
}

static constexpr float kPitch = 50, kTile = 40, kBtnH = 36;
static const Color kPanelDark = Color::rgb(0x1C1C1F), kPanelLight = Color::rgb(0xEEEEF1);

static Color panel_colour() { return theme::get().dark ? kPanelDark : kPanelLight; }

// Delay Light edge (B-06): 1 px accent line, alpha 0 → peak → 0, inset `inset` from both ends
static void light_edge(Canvas &c, float w, float inset) {
    const auto &t = theme::get();
    float peak = t.dark ? .45f : .35f;
    float len = w - 2 * inset;
    if (len <= 0) return;
    int steps = 64;
    for (int i = 0; i < steps; i++) {
        float u = (i + .5f) / steps;
        float a = peak * (1 - std::fabs(u * 2 - 1));
        c.fill(Rect{inset + len * float(i) / steps, 0, len / float(steps) + .5f, 1}, t.accent.with_alpha(a));
    }
}

void paint_panel(Canvas &c, float w, float h, float radius) {
    c.clear(Rect{0, 0, w, h});
    c.round(Rect{0, 0, w, h}, radius, panel_colour());
    light_edge(c, w, radius * .8f);
}

bool Bar::split_layout() {
    return config::get("delayosrc", "Shell", "layout", "split") != "taskbar";
}

// ---------------------------------------------------------------- StatusRow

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
    char a[32], b[32];
    strftime(a, sizeof a, "%H:%M", &t);
    strftime(b, sizeof b, "%Y-%m-%d", &t);
    time_.set(a, theme::T::fsSmall, Weight::Medium, scale_);
    date_.set(b, theme::T::fsSmall, Weight::Normal, scale_);
    float w = std::max(time_.width(), date_.width()) + 16;
    if (clock_w_ > 0 && std::fabs(w - clock_w_) > .5f) { relayout_(); return; }   // width changed (rare)
    inval_(Rect{clock_x_, 0, clock_w_, h_});
}

float StatusRow::measure(float h, float scale) {
    h_ = h;
    if (scale != scale_) { scale_ = scale; time_ = TextLayout(); }
    if (time_.str().empty()) { clock_w_ = 0; update_clock(); }
    clock_w_ = std::max(time_.width(), date_.width()) + 16;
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
    ent_.clear();
    float x = x_;
    for (auto &s : items_) {
        if (s.first >= 1000) continue;
        float w = s.second->width(h_);
        ent_.push_back({s.second.get(), x, w});
        x += w;
    }
    clock_x_ = x;
    x += clock_w_;
    for (auto &s : items_) {
        if (s.first < 1000) continue;
        float w = s.second->width(h_);
        ent_.push_back({s.second.get(), x, w});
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
        e.s->paint(c, Rect{e.x + 1, (h_ - kBtnH) / 2, e.w - 2, kBtnH}, int(i) == hover_, int(i) == press_);
    }
    if (clock_x_ > dirty.x + dirty.w || clock_x_ + clock_w_ < dirty.x) return;
    // clock: time over date, right aligned; the date one step quieter than the time
    bool open = false;
    open = popups::open_on("calendar", out);
    Color bg = press_ == kClock ? t.pressed() : (hover_ == kClock || open) ? t.hover() : Color{};
    if (bg.a) c.round(Rect{clock_x_ + 1, (h_ - kBtnH) / 2, clock_w_ - 2, kBtnH}, theme::T::rSm, bg);
    Color fg = t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F);
    float lh = time_.height();
    float top = (h_ - lh * 2) / 2;
    c.text(time_, clock_x_ + clock_w_ - 8 - time_.width(), top + time_.ascent(), fg);
    c.text(date_, clock_x_ + clock_w_ - 8 - date_.width(), top + lh + date_.ascent(), fg.with_alpha(.72f));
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
    if (h == kClock) { if (button == BTN_LEFT) popups::toggle("calendar"); return; }
    ent_[size_t(h)].s->click(button);
}

void StatusRow::axis(float dy) {
    if (hover_ >= 0 && hover_ < int(ent_.size())) ent_[size_t(hover_)].s->scroll(dy);
}

// ---------------------------------------------------------------- Bar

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
        // floating dock: bottom centre, as wide as its row (set in layout), reserves nothing (B-02/B-03)
        s.anchor = LayerSpec::AnchorBottom;
        s.width = 456;
        s.height = Bar::kDockH;
        s.exclusive = 0;
        s.margin[2] = Bar::kDockGap;
    } else {
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
        s.height = Bar::kHeight;
        s.exclusive = Bar::kHeight;
    }
    return s;
}

Bar::Bar(Output *o) : Bar(o, split_layout()) {}

Bar::Bar(Output *o, bool split) : Surface(bar_spec(o, split)), split_(split) {
    menu::bottom_reserve = float(split ? kDockH + kDockGap : kHeight);   // desktop / app menus stay above the bar
    pins_ = config::get_list("delayosrc", "Dock", "launchers");
    if (pins_.empty()) pins_ = {"applications:org.delayos.Files.desktop", "applications:org.delayos.TaskManager.desktop", "applications:org.delayos.Store.desktop"};
    for (auto &p : pins_) {
        if (!p.compare(0, 13, "applications:")) p = p.substr(13);
        if (p.size() > 8 && !p.compare(p.size() - 8, 8, ".desktop")) p.resize(p.size() - 8);
    }
    if (split_) sys_ = std::make_unique<SysGroup>(o);
    if (sys_) sys_->on_fit = [this] { publish_room(); };
    else row_ = std::make_unique<StatusRow>([this](const Rect &r) { invalidate(r); }, [this] { layout(); invalidate(); });
    // full-width bar: the tip's centre from the right edge, 6 px above the bar
    if (row_) row_->out = o;
    if (row_) row_->tip = [this](float cx, const std::string &t) { tooltip::show(shown_on(), t, float(width()) - cx, float(kHeight) + 6); };
    task_conn_ = tasks::changed.connect([this] { rebuild(); });
    theme_conn_ = theme::changed.connect([this] { invalidate(); });
    rebuild();
    show();
}

Bar::~Bar() {
    bar::drop_room(output());
    tasks::changed.disconnect(task_conn_);
    theme::changed.disconnect(theme_conn_);
}

void Bar::rebuild() {
    std::vector<Item> it;
    it.push_back({Start});
    it.push_back({Search});
    it.push_back({TaskView});
    for (auto &p : pins_) { Item a{App}; a.app = p; a.pinned = true; it.push_back(a); }
    for (auto *w : tasks::all()) {
        if (!w->ready || w->skip_taskbar()) continue;
        Item *slot = nullptr;
        for (auto &x : it) if (x.kind == App && x.app == w->app_id) slot = &x;
        if (!slot) { Item a{App}; a.app = w->app_id; it.push_back(a); slot = &it.back(); }
        slot->wins.push_back(w);
    }
    for (auto &x : it)
        if (x.kind == App) {
            std::string d = launch::desktop_path(x.app);
            x.icon = d.empty() ? x.app : config::get(d, "Desktop Entry", "Icon", x.app);
        }
    it.push_back({Trailing});
    items_.swap(it);
    if (hover_ >= int(items_.size())) hover_ = -1;
    press_ = -1;
    layout();
    invalidate();
}

void Bar::layout() {
    // row (B-08/B-10): Start, Search, Task View, apps, trailing slot (B-12/B-13)
    bool unpinned = false;
    for (auto &i : items_) if (i.kind == App && !i.pinned) unpinned = true;
    float row = 1;
    for (auto &i : items_) {
        i.w = i.kind == Trailing ? 5 : kPitch;   // 5 px end padding (B-12: no empty-slot hint)
        row += i.w;
    }
    if (unpinned) row += 8;
    row_w_ = row;
    // split: the dock window is exactly the row (B-09), items from x = 1; taskbar: row centred on the screen
    float x = split_ ? 1 : std::round((w_ - row) / 2) + 1;
    bool gap_done = false;
    for (auto &i : items_) {
        if (i.kind == App && !i.pinned && !gap_done) { x += 8; gap_done = true; }
        i.x = x;
        x += i.w;
    }
    if (split_) {
        int want = int(std::ceil(row));
        if (want != spec_.width) set_size(want, kDockH);
        publish_room();
        return;
    }
    // taskbar: the status row and the clock at the right, 8 px from the edge
    if (w_ > 0) row_->place(w_ - 8 - row_->measure(float(h_), scale()));
    publish_room();
}

void Bar::resized() {
    layout();
}

bool Bar::animating() { return false; }

Rect Bar::tile(const Item &it) const {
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
    invalidate(Rect{items_[size_t(i)].x - 2, 0, items_[size_t(i)].w + 4, float(h_)});
}

void Bar::paint_item(Canvas &c, const Item &it, int idx) {
    const auto &t = theme::get();
    Rect r = tile(it);
    bool open = false;
    if (it.kind == Start) open = popups::open_on("start", shown_on());
    Color bg = idx == press_ ? t.pressed() : (idx == hover_ || open) ? t.hover() : Color{};
    if (bg.a && it.kind != Trailing) c.round(r, it.kind == App ? theme::T::rSm : 10, bg);
    float s = c.scale();
    auto draw_glyph = [&](const char *name, float size, float stroke) {
        int px = int(std::lround(size * s));
        if (pixman_image_t *m = glyph::mask(name, px, stroke))
            c.mask(m, c.px(r.x + (r.w - size) / 2), c.px(r.y + (r.h - size) / 2), t.glyph());
    };
    switch (it.kind) {
    case Start: {
        int px = int(std::lround(26 * s));
        pixman_image_t *logo = icon::get("/usr/share/delayos/logo/delayos.svg", px);
        if (logo) c.image(logo, r.x + (r.w - 26) / 2, r.y + (r.h - 26) / 2);
        else c.round(Rect{r.x + 7, r.y + 7, 26, 26}, 13, t.accent);
        break;
    }
    case Search: draw_glyph("search", 18, 2); break;
    case TaskView: draw_glyph("taskview", 18, 1.9f); break;
    case App: {
        int px = int(std::lround(28 * s));
        const std::string &iname = !it.wins.empty() && !it.wins[0]->icon.empty() ? it.wins[0]->icon : it.icon;
        pixman_image_t *im = icon::get(iname, px);
        if (im) c.image(im, r.x + 6, r.y + 6);
        else c.round(Rect{r.x + 6, r.y + 6, 28, 28}, 8, t.hover());
        if (!it.wins.empty()) {
            float by = h_ - 3;
            if (it.active()) c.round(Rect{r.x + (r.w - 12) / 2, by - 3, 12, 3}, 1.5f, t.accent);
            else c.round(Rect{r.x + (r.w - 4) / 2, by - 4, 4, 4}, 2, t.glyph());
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
        light_edge(c, float(w_), 0);   // radius 0 in taskbar mode (B-06)
    }
    for (size_t i = 0; i < items_.size(); i++) {
        const Item &it = items_[i];
        if (it.x > dirty.x + dirty.w || it.x + it.w < dirty.x) continue;
        paint_item(c, it, int(i));
    }
    if (row_) row_->paint(c, dirty);
}

void Bar::pointer_motion(float x, float y) {
    if (row_) row_->motion(x, y);
    int h = hit(x, y);
    if (h == hover_) return;
    item_rect_invalidate(hover_);
    hover_ = h;
    item_rect_invalidate(hover_);
}

void Bar::pointer_leave() {
    if (row_) row_->leave();
    item_rect_invalidate(hover_);
    hover_ = -1;
    if (press_ >= 0) { item_rect_invalidate(press_); press_ = -1; }
}

void Bar::pointer_button(uint32_t button, bool pressed, float x, float y) {
    if (row_) row_->button(button, pressed, x, y);
    int h = hit(x, y);
    if (pressed) { press_ = h; item_rect_invalidate(h); return; }
    int p = press_;
    press_ = -1;
    item_rect_invalidate(p);
    if (p != h || h < 0) return;
    Item &it = items_[size_t(h)];
    switch (it.kind) {
    case Start: popups::toggle(button == BTN_RIGHT ? "winx" : "start"); break;
    case Search: if (button == BTN_LEFT) popups::toggle("commandbar"); break;
    case TaskView: if (button == BTN_LEFT) launch::run({"delay-shell-activate", "taskview"}); break;
    case App:
        if (button == BTN_RIGHT) { open_app_menu(it); break; }
        if (button == BTN_MIDDLE || (button == BTN_LEFT && it.wins.empty())) launch::app(it.app);
        else if (button == BTN_LEFT) {
            // B-36/B-37: single active window minimises; otherwise cycle to the next window
            if (it.wins.size() == 1 && it.wins[0]->active()) tasks::minimize(it.wins[0]);
            else {
                size_t n = 0;
                for (size_t i = 0; i < it.wins.size(); i++) if (it.wins[i]->active()) n = i + 1;
                tasks::activate(it.wins[n % it.wins.size()]);
            }
        }
        break;
    default: break;
    }
}

void Bar::save_pins() {
    // same format as the QML dock: applications:<id>.desktop, comma separated
    std::string v;
    for (auto &p : pins_) { if (!v.empty()) v += ','; v += "applications:" + p + ".desktop"; }
    config::set("delayosrc", "Dock", "launchers", v);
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
    r.name = d.empty() ? it.app : config::get(d, "Desktop Entry", "Name", it.app);
    std::string app = it.app;
    r.toggle_pin = [this, app] {
        auto p = std::find(pins_.begin(), pins_.end(), app);
        if (p != pins_.end()) pins_.erase(p);
        else pins_.push_back(app);
        save_pins();
        rebuild();
    };
    Output *o = output();
    r.output = o;
    float ow = o && o->lw ? float(o->lw) : o && o->width ? float(o->width) / scale() : float(w_);
    float left = split_ ? (ow - float(w_)) / 2 : 0;   // the dock is centred on its output
    r.x = left + it.x;
    r.w = it.w;
    r.bar_top = float(h_) + (split_ ? kDockGap : 0);
    bar::app_menu(r);
}

void Bar::pointer_axis(float, float dy) {
    if (row_) row_->axis(dy);
}

// ---------------------------------------------------------------- SysGroup

static constexpr float kSysPad = 6;   // inner padding left/right, like the dock's tiles inside their 50 px slots

SysGroup::SysGroup(Output *o) : Surface([o] {
    LayerSpec s;
    s.layer = LayerSpec::Top;
    s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorRight;
    s.width = 200;
    s.height = Bar::kDockH;
    s.exclusive = 0;
    s.margin[1] = Bar::kDockGap;
    s.margin[2] = Bar::kDockGap;
    s.ns = "delayos-system";
    s.output = o;
    return s;
}()), row_([this](const Rect &r) { invalidate(r); }, [this] { fit(); invalidate(); }) {
    // the group floats kDockGap from the right and bottom edges
    row_.out = o;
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
    if (!o) return;
    if (split_) {
        if (!sys_) return;
        float W = o->lw > 0 ? float(o->lw) : (o->width > 0 ? float(o->width) / scale() : 0.f);
        if (W <= 0) return;
        float dock_right = (W + row_w_) / 2;                // the dock is centred on the screen
        float pill_fixed = sys_->row().fixed_width() + 2 * kSysPad;
        bar::set_room(o, std::max(0.f, (W - kDockGap - pill_fixed) - (dock_right + 16)));
    } else {
        if (w_ <= 0 || !row_) return;
        float tasks_right = std::round((w_ - row_w_) / 2) + row_w_;
        bar::set_room(o, std::max(0.f, (float(w_) - 8 - row_->fixed_width()) - (tasks_right + 16)));
    }
}

void SysGroup::paint(Canvas &c, const Rect &dirty) {
    paint_panel(c, float(w_), float(h_), theme::T::rLg);
    row_.paint(c, dirty);
}

} // namespace ds
