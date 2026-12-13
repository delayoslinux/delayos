// 하는 일: popup.h 구현 + 이름 → 팝업 등록부.
#include "ui/popup.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/theme.h"
#include "ui/tooltip.h"
#include <malloc.h>
#include <memory>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {

Popup::Popup(const LayerSpec &s) : Surface(s) {
    if (spec_.keyboard == LayerSpec::KbNone) spec_.keyboard = LayerSpec::KbOnDemand;
    home_ = spec_.output;
    spec_.shadow = true;   // PW-02
    // TH-18: a light/dark or accent change recolours an open popup at once
    theme_conn_ = theme::changed.connect([this] { if (visible()) { resized(); invalidate(); } });
}
Popup::~Popup() { theme::changed.disconnect(theme_conn_); }

namespace popups { namespace { struct Click { Output *o = nullptr; float x = 0, y = 0; uint64_t t = 0; } g_click; } }

void Popup::open() {
    if (visible() && !closing_) return;
    tooltip::hide();   // a bar tooltip never stays over a popup
    opened();
    // PW-05: opened by a bar click < 600 ms ago on this screen: grow from that button
    float ox = -1, oy = -1;
    auto &c = popups::g_click;
    bool by_click = c.t && Loop::now_us() - c.t < 600000 && (!c.o || !home_ || c.o == home_);
    // PW-12 / LY-08: opened from a bar: on that bar's screen; otherwise where the compositor puts it (active screen)
    // (a subclass that chose an output itself, like a menu at the pointer, keeps it)
    if (!visible() && !home_ && (!spec_.output || click_out_)) { spec_.output = by_click ? c.o : nullptr; click_out_ = by_click; }
    if (by_click) {
        Rect pl = placed();
        ox = c.x - pl.x; oy = c.y - pl.y;
        c.t = 0;
    }
    bool reopen = closing_;   // opened again during the close motion: turn back from where it is
    closing_ = false;
    if (!reopen) show();
    animate(anim_kind, false, ox, oy);
    if (on_visible) on_visible(true);
    if (reopen) popups::changed.emit();
}

void Popup::close() {
    if (!visible() || closing_) return;
    about_to_hide();
    if (anim_kind != Motion::None && theme::get().motion > 0) {
        // PW-04: buttons go dark at once (shown() is false), the surface goes after the motion
        closing_ = true;
        if (on_visible) on_visible(false);
        popups::changed.emit();
        animate(anim_kind, true, -1, -1, [this] { closing_ = false; hide(); });
        after_close();
        return;
    }
    hide();
    if (on_visible) on_visible(false);
    after_close();
}

void Popup::key(const KeyEvent &e) {
    if (e.pressed && e.sym == XKB_KEY_Escape) close();
}

void Popup::map_changed() {
    if (!visible()) closing_ = false;   // hidden some other way during the close motion
    popups::changed.emit();
}
void Popup::output_changed() { Surface::output_changed(); popups::changed.emit(); }

void Popup::keyboard_leave() {
    if (close_on_focus_loss && shown()) { focus_hidden_us_ = Loop::now_us(); close(); }
}

namespace popups {
Signal<> changed;
namespace {
struct Entry { std::string name; Factory f; std::unique_ptr<Popup> p; int unload = -1; };
std::vector<Entry> &reg() { static std::vector<Entry> r; return r; }
std::vector<std::pair<std::string, std::string>> &aliases() { static std::vector<std::pair<std::string, std::string>> a; return a; }
Entry *find(std::string_view n) {
    for (auto &a : aliases()) if (a.first == n) { n = a.second; break; }
    for (auto &e : reg()) if (e.name == n) return &e;
    return nullptr;
}
}

bool any_open() {
    for (auto &e : reg()) if (e.p && e.p->visible()) return true;
    return false;
}

bool open_on(std::string_view name, Output *o) {
    Popup *p = get(name, false);
    return p && p->shown() && (!o || p->shown_on() == o);
}

void note_click(Output *o, float x, float y) { g_click = {o, x, y, Loop::now_us()}; }

void alias(const char *a, const char *target) { aliases().push_back({a, target}); }

Reg::Reg(const char *name, Factory f) { reg().push_back({name, f, nullptr}); }

Popup *get(std::string_view name, bool create) {
    Entry *e = find(name);
    if (!e) return nullptr;
    if (!e->p && create) e->p.reset(e->f());
    return e->p.get();
}
bool exists(std::string_view name) { return find(name) != nullptr; }

void show(std::string_view name) {
    if (Popup *p = get(name)) {
        // one popup at a time, like the QML shell
        for (auto &e : reg()) if (e.p && e.p.get() != p) e.p->close();
        if (p->shown() && p->shown_as == name) return;
        p->shown_as.assign(name);
        p->opened_as(name);   // before open(): the first frame already shows the right tab
        p->open();
    } else LOGD("no popup %.*s", int(name.size()), name.data());
}
void hide(std::string_view name) {
    if (name == "all") { for (auto &e : reg()) if (e.p) e.p->close(); return; }
    if (Popup *p = get(name, false)) p->close();
}
void toggle(std::string_view name) {
    Popup *p = get(name);
    if (!p) return;
    if (p->shown() && p->shown_as == name) { p->close(); return; }
    // PW-07: the click that took the focus away (and so closed it) must not open it again
    if (p->focus_hidden_us() && Loop::now_us() - p->focus_hidden_us() < 350000) return;
    show(name);
}
void query(std::string_view name, std::string_view text) {
    if (!exists(name)) { LOGD("query for unknown %.*s", int(name.size()), name.data()); return; }
    if (name != "start" && name != "commandbar") return;   // SB-04: only Start and the command bar take a text
    Popup *p = get(name);
    if (!p->shown()) show(name);
    p->query(text);
}
void trim() {
    const auto &t = theme::get();
    bool low = t.tier == "low" || t.tier == "potato";
    for (auto &e : reg())
        if (e.p && !e.p->visible()) { if (low) e.p.reset(); else e.p->release_buffers(); }
}
}
} // namespace ds

// LZ-02 / LZ-03 / TH-11 / TH-12: what a closed popup keeps
namespace ds {
void Popup::after_close() {
    using namespace popups;
    Entry *e = nullptr;
    for (auto &x : reg()) if (x.p.get() == this) e = &x;
    // 3 s after a close: give freed memory back to the system, unless something opened meanwhile
    static int trim_timer = -1;
    if (trim_timer >= 0) Loop::get().cancel(trim_timer);
    trim_timer = Loop::get().after(3000, [] { trim_timer = -1; if (!any_open()) malloc_trim(0); });
    if (!e) return;
    if (e->unload >= 0) Loop::get().cancel(e->unload);
    // kept warm: Start, the command bar and all apps (they release their buffers themselves, ST-38);
    // Control Center and the calendar only on big-memory PCs; every other popup is rebuilt on its next open.
    // Low-memory mode keeps nothing.
    const std::string &n = e->name;
    bool keep = !theme::low_memory() &&
                (n == "start" || n == "commandbar" || n == "allapps" ||
                 ((n == "controlcenter" || n == "calendar") && theme::big_memory()));
    std::string name = n;
    e->unload = Loop::get().after(20000, [name, keep] {
        for (auto &x : reg()) {
            if (x.name != name) continue;
            x.unload = -1;
            if (!x.p || x.p->visible()) return;
            if (keep) x.p->release_buffers(); else x.p.reset();
            malloc_trim(0);
            return;
        }
    });
}
} // namespace ds
