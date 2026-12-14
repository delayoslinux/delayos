// 하는 일: appmenu.h 구현.
#include "session/appmenu.h"
#include "bar/tasks.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "power/menu.h"
#include "wl/wl.h"
#include <algorithm>
#include <memory>

namespace ds::s3 {
namespace {
std::unique_ptr<Menu> g_menu;
int g_conn = -1;
std::vector<tasks::Window *> g_snap;

bool removable(const std::string &id) {
    // CM-25: not the system's own apps (DelayStrap is an app like any other)
    if (!id.compare(0, 12, "org.delayos.") && id.compare(0, 22, "org.delayos.delaystrap")) return false;
    if (!id.compare(0, 6, "delay-")) return false;
    return !id.empty();
}
bool alive(tasks::Window *w) { auto a = tasks::all(); return std::find(a.begin(), a.end(), w) != a.end(); }

// the bar calls through bar::app_menu; set before main() runs (bar::app_menu is constant-initialised)
struct Hook { Hook() { bar::app_menu = &app_menu; } } g_hook;
}

void app_menu(const bar::AppMenuReq &r) {
    if (!g_menu) g_menu = std::make_unique<Menu>();
    if (g_menu->visible()) { g_menu->dismiss(); return; }
    std::vector<MenuItem> v;
    auto add = [&v](std::string t, const char *g, std::function<void()> f) {
        MenuItem m; m.text = std::move(t); m.glyph = g; m.act = std::move(f); v.push_back(std::move(m)); return &v.back();
    };
    if (r.has_launcher && r.toggle_pin)
        add(r.pinned ? _("Unpin from taskbar") : _("Pin to taskbar"), r.pinned ? "pin-off" : "pin", r.toggle_pin);
    if (r.has_launcher && removable(r.app)) {
        std::string id = r.app;
        add(_("Remove"), "trash", [id] { launch::run({"delay-shell-activate", "uninstall", id}); });
    }
    if (!r.wins.empty()) {
        tasks::Window *w0 = r.wins[0];
        bool above = w0->keep_above();
        MenuItem *m = add(_("Keep on top"), "window", [w0, above] { if (alive(w0)) tasks::set_keep_above(w0, !above); });
        m->checkable = true;
        m->checked = above;
        std::vector<tasks::Window *> wins = r.wins;
        add(_("Close window"), "x", [wins] { for (auto *w : wins) if (alive(w)) tasks::close(w); });
        std::vector<std::string> pids;
        for (auto *w : r.wins)
            if (w->pid > 1) {
                std::string p = std::to_string(w->pid);
                if (std::find(pids.begin(), pids.end(), p) == pids.end()) pids.push_back(p);
            }
        if (!pids.empty())
            add(_("End task"), "ban", [pids] { std::vector<std::string> a{"delay-endtask"}; a.insert(a.end(), pids.begin(), pids.end()); launch::run(a); });
    }
    if (v.empty()) return;
    MenuStyle st = MenuStyle::dock_app(r.name, r.icon);
    // centred over the tile, kept on the output; 6 px above the bar (margins from the output edge)
    float ow = r.output && r.output->lw ? float(r.output->lw) : 1920.f;
    float left = std::max(8.f, std::min(r.x + r.w / 2 - st.width / 2, ow - st.width - 8));
    g_menu->popup(std::move(v), st, LayerSpec::AnchorBottom | LayerSpec::AnchorLeft, int(left), int(r.bar_top + 6.5f),
                  nullptr, r.output, true);
    // CM-30: rows inserted/removed while open → close (never act on a stale row)
    // (tasks::changed also fires for title changes: compare the window list itself)
    g_snap = tasks::all();
    if (g_conn < 0) g_conn = tasks::changed.connect([] {
        if (g_menu && g_menu->visible() && tasks::all() != g_snap) g_menu->dismiss();
    });
}
}
