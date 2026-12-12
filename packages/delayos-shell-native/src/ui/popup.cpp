// 하는 일: popup.h 구현 + 이름 → 팝업 등록부.
#include "ui/popup.h"
#include "core/log.h"
#include "ui/theme.h"
#include "ui/tooltip.h"
#include <memory>
#include <string>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {

Popup::Popup(const LayerSpec &s) : Surface(s) {
    if (spec_.keyboard == LayerSpec::KbNone) spec_.keyboard = LayerSpec::KbOnDemand;
}

void Popup::open() {
    if (visible()) return;
    tooltip::hide();   // a bar tooltip never stays over a popup
    opened();
    show();
    if (on_visible) on_visible(true);
}

void Popup::close() {
    if (!visible()) return;
    about_to_hide();
    hide();
    if (on_visible) on_visible(false);
}

void Popup::key(const KeyEvent &e) {
    if (e.pressed && e.sym == XKB_KEY_Escape) close();
}

void Popup::map_changed() { popups::changed.emit(); }
void Popup::output_changed() { Surface::output_changed(); popups::changed.emit(); }

void Popup::keyboard_leave() {
    if (close_on_focus_loss) close();
}

namespace popups {
Signal<> changed;
namespace {
struct Entry { std::string name; Factory f; std::unique_ptr<Popup> p; };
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
    return p && p->visible() && (!o || p->shown_on() == o);
}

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
        if (p->visible() && p->shown_as == name) return;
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
    if (p->visible() && p->shown_as == name) p->close(); else show(name);
}
void query(std::string_view name, std::string_view text) {
    if (!exists(name)) { LOGD("query for unknown %.*s", int(name.size()), name.data()); return; }
    Popup *p = get(name);
    if (!p->visible()) show(name);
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
