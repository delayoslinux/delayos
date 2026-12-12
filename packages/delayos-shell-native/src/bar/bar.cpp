// 하는 일: bar.h 구현. 치수와 색은 체크리스트 B-xx (shell-native-parity.md) 를 따라요.
#include "bar/bar.h"
#include "bar/tasks.h"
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
}

static constexpr float kPitch = 50, kTile = 40;
static const Color kPanelDark = Color::rgb(0x1C1C1F), kPanelLight = Color::rgb(0xEEEEF1);

bool Bar::Item::active() const {
    for (auto *w : wins) if (w->active()) return true;
    return false;
}

Bar::Bar(Output *o) : Surface([o] {
    LayerSpec s;
    s.layer = LayerSpec::Top;
    s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft | LayerSpec::AnchorRight;
    s.height = kHeight;
    s.exclusive = kHeight;
    s.ns = "delayos-bar";
    s.output = o;
    return s;
}()) {
    pins_ = config::get_list("delayosrc", "Dock", "launchers");
    if (pins_.empty()) pins_ = {"applications:org.delayos.Files.desktop", "applications:org.delayos.TaskManager.desktop", "applications:org.delayos.Store.desktop"};
    for (auto &p : pins_) {
        if (!p.compare(0, 13, "applications:")) p = p.substr(13);
        if (p.size() > 8 && !p.compare(p.size() - 8, 8, ".desktop")) p.resize(p.size() - 8);
    }
    auto regs = bar::status_reg();
    std::sort(regs.begin(), regs.end(), [](auto &a, auto &b) { return a.first < b.first; });
    for (auto &r : regs) {
        StatusItem *s = r.second();
        s->invalidate = [this] { invalidate(); };
        s->relayout = [this] { layout(); invalidate(); };
        status_.emplace_back(s);
    }
    task_conn_ = tasks::changed.connect([this] { rebuild(); });
    minute_id_ = Loop::get().on_minute([this] { update_clock(); });
    theme_conn_ = theme::changed.connect([this] { invalidate(); });
    rebuild();
    show();
}

Bar::~Bar() {
    tasks::changed.disconnect(task_conn_);
    theme::changed.disconnect(theme_conn_);
    Loop::get().off_minute(minute_id_);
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

void Bar::update_clock() {
    time_t now = time(nullptr);
    tm t;
    localtime_r(&now, &t);
    char a[32], b[32];
    strftime(a, sizeof a, "%H:%M", &t);
    strftime(b, sizeof b, "%Y-%m-%d", &t);
    float s = scale();
    time_.set(a, theme::T::fsSmall, Weight::Normal, s);
    date_.set(b, theme::T::fsSmall, Weight::Normal, s);
    invalidate(Rect{clock_x_, 0, clock_w_, float(h_)});
}

void Bar::layout() {
    // centred row (B-10): Start, Search, Task View, apps, trailing slot (B-12/B-13)
    bool unpinned = false;
    for (auto &i : items_) if (i.kind == App && !i.pinned) unpinned = true;
    float row = 1;
    for (auto &i : items_) {
        if (i.kind == Trailing) i.w = unpinned ? 5 : 55;
        else if (i.kind != Status) i.w = kPitch;
        row += i.w;
    }
    if (unpinned) row += 8;
    float x = std::round((w_ - row) / 2) + 1;
    bool gap_done = false;
    for (auto &i : items_) {
        if (i.kind == App && !i.pinned && !gap_done) { x += 8; gap_done = true; }
        i.x = x;
        x += i.w;
    }
    // right side: status items then the clock, 8 px from the edge
    float s = scale();
    if (time_.str().empty()) update_clock();
    clock_w_ = std::max(time_.width(), date_.width()) + 16;
    clock_x_ = w_ - 8 - clock_w_;
    float rx = clock_x_;
    for (auto it = status_.rbegin(); it != status_.rend(); ++it) rx -= (*it)->width(float(h_));
    // status items are appended as Status entries for hit testing (kept after Trailing)
    items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Item &i) { return i.kind == Status; }), items_.end());
    for (auto &st : status_) {
        Item i{Status};
        i.status = st.get();
        i.x = rx;
        i.w = st->width(float(h_));
        rx += i.w;
        items_.push_back(i);
    }
}

void Bar::resized() {
    time_ = TextLayout();
    layout();
}

bool Bar::animating() { return false; }

Rect Bar::tile(const Item &it) const {
    if (it.kind == Status) return {it.x, (h_ - 36) / 2.f, it.w, 36};
    return {it.x + (it.w - kTile) / 2, (h_ - kTile) / 2.f, kTile, kTile};
}

int Bar::hit(float x, float y) const {
    for (size_t i = 0; i < items_.size(); i++) {
        const Item &it = items_[i];
        if (it.kind == Trailing) continue;
        if (x >= it.x && x < it.x + it.w && y >= 0 && y < h_) return int(i);
    }
    if (x >= clock_x_ && x < clock_x_ + clock_w_) return 1000;   // clock
    return -1;
}

void Bar::item_rect_invalidate(int i) {
    if (i == 1000) { invalidate(Rect{clock_x_, 0, clock_w_, float(h_)}); return; }
    if (i < 0 || i >= int(items_.size())) return;
    invalidate(Rect{items_[size_t(i)].x - 2, 0, items_[size_t(i)].w + 4, float(h_)});
}

void Bar::paint_item(Canvas &c, const Item &it, int idx) {
    const auto &t = theme::get();
    Rect r = tile(it);
    bool open = false;
    if (it.kind == Start) if (Popup *p = popups::get("start", false)) open = p->visible();
    Color bg = idx == press_ ? t.pressed() : (idx == hover_ || open) ? t.hover() : Color{};
    if (it.kind == Status) {
        it.status->paint(c, r, idx == hover_, idx == press_);
        return;
    }
    if (bg.a) c.round(r, it.kind == App ? theme::T::rSm : 10, bg);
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
    default: break;
    }
}

void Bar::paint(Canvas &c, const Rect &dirty) {
    const auto &t = theme::get();
    c.fill_src(Rect{0, 0, float(w_), float(h_)}, t.dark ? kPanelDark : kPanelLight);
    // Delay Light edge along the top (B-06, radius 0 in taskbar mode): accent, alpha 0 → .45 → 0
    float peak = t.dark ? .45f : .35f;
    int steps = 64;
    for (int i = 0; i < steps; i++) {
        float u = (i + .5f) / steps;
        float a = peak * (1 - std::fabs(u * 2 - 1));
        c.fill(Rect{w_ * float(i) / steps, 0, w_ / float(steps) + .5f, 1}, t.accent.with_alpha(a));
    }
    for (size_t i = 0; i < items_.size(); i++) {
        const Item &it = items_[i];
        if (it.x > dirty.x + dirty.w || it.x + it.w < dirty.x) continue;
        paint_item(c, it, int(i));
    }
    // clock: time over date, right aligned (SA taskbar)
    if (clock_x_ < dirty.x + dirty.w) {
        Color fg = t.dark ? Color::rgb(0xF7F7F8) : Color::rgb(0x1B1B1F);
        if (hover_ == 1000) c.round(Rect{clock_x_, (h_ - 36) / 2.f, clock_w_, 36}, theme::T::rSm, t.hover());
        float lh = time_.height();
        float top = (h_ - lh * 2) / 2;
        c.text(time_, clock_x_ + clock_w_ - 8 - time_.width(), top + time_.ascent(), fg);
        c.text(date_, clock_x_ + clock_w_ - 8 - date_.width(), top + lh + date_.ascent(), fg);
    }
}

void Bar::pointer_motion(float x, float y) {
    int h = hit(x, y);
    if (h == hover_) return;
    item_rect_invalidate(hover_);
    hover_ = h;
    item_rect_invalidate(hover_);
}

void Bar::pointer_leave() {
    item_rect_invalidate(hover_);
    hover_ = -1;
    if (press_ >= 0) { item_rect_invalidate(press_); press_ = -1; }
}

void Bar::pointer_button(uint32_t button, bool pressed, float x, float y) {
    int h = hit(x, y);
    if (pressed) { press_ = h; item_rect_invalidate(h); return; }
    int p = press_;
    press_ = -1;
    item_rect_invalidate(p);
    if (p != h || h < 0) return;
    if (h == 1000) { if (button == BTN_LEFT) popups::toggle("calendar"); return; }
    Item &it = items_[size_t(h)];
    switch (it.kind) {
    case Start: popups::toggle(button == BTN_RIGHT ? "winx" : "start"); break;
    case Search: if (button == BTN_LEFT) popups::toggle("commandbar"); break;
    case TaskView: if (button == BTN_LEFT) launch::run({"delay-shell-activate", "taskview"}); break;
    case App:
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
    case Status: it.status->click(button); break;
    default: break;
    }
}

void Bar::pointer_axis(float, float dy) {
    if (hover_ >= 0 && hover_ < int(items_.size()) && items_[size_t(hover_)].kind == Status) items_[size_t(hover_)].status->scroll(dy);
}

} // namespace ds
