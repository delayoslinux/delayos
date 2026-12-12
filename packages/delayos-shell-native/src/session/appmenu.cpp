// 하는 일: appmenu.h 구현.
#include "session/appmenu.h"
#include "bar/tasks.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "power/menu.h"
#include "ui/surface.h"
#include "plasma-window-management-client-protocol.h"
#include <algorithm>
#include <memory>

namespace ds::s3 {
namespace {
std::unique_ptr<Menu> g_menu;
int g_conn = -1;

bool removable(const std::string &id) {
    // CM-25: not the system's own apps (DelayStrap is an app like any other)
    if (!id.compare(0, 12, "org.delayos.") && id.compare(0, 22, "org.delayos.delaystrap")) return false;
    if (!id.compare(0, 6, "delay-")) return false;
    return !id.empty();
}
}

void app_menu(const AppMenuReq &r) {
    if (!g_menu) g_menu = std::make_unique<Menu>();
    if (g_menu->visible()) { g_menu->dismiss(); return; }
    std::vector<MenuItem> v;
    auto add = [&v](std::string t, const char *g, std::function<void()> f) {
        MenuItem m; m.text = std::move(t); m.glyph = g; m.act = std::move(f); v.push_back(std::move(m)); return &v.back();
    };
    if (r.has_launcher && r.toggle_pin)
        add(r.pinned ? _("Unpin from taskbar") : _("Pin to taskbar"), r.pinned ? "pin-off" : "pin", r.toggle_pin);
    if (r.has_launcher && removable(r.app_id)) {
        std::string id = r.app_id;
        add(_("Uninstall"), "trash", [id] { launch::run({"delay-shell-activate", "uninstall", id}); });
    }
    if (!r.wins.empty()) {
        tasks::Window *w0 = r.wins[0];
        bool above = w0->state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE;
        MenuItem *m = add(_("Always on top"), "", [w0, above] {
            for (auto *w : tasks::all())
                if (w == w0) {
                    org_kde_plasma_window_set_state(w->w, ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE,
                                                    above ? 0 : ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE);
                    return;
                }
        });
        m->checkable = true;
        m->checked = above;
        std::vector<tasks::Window *> wins = r.wins;
        add(_("Close window"), "x", [wins] {
            for (auto *w : tasks::all()) if (std::find(wins.begin(), wins.end(), w) != wins.end()) tasks::close(w);
        });
#ifdef DS_TASKS_HAVE_PID
        std::vector<std::string> pids;
        for (auto *w : r.wins) if (w->pid > 1) { std::string p = std::to_string(w->pid); if (std::find(pids.begin(), pids.end(), p) == pids.end()) pids.push_back(p); }
        if (!pids.empty())
            add(_("End task"), "ban", [pids] { std::vector<std::string> a{"delay-endtask"}; a.insert(a.end(), pids.begin(), pids.end()); launch::run(a); });
#endif
    }
    if (v.empty()) return;
    MenuStyle st = MenuStyle::dock_app(r.name, r.icon);
    int left = int(std::max(8.f, std::min(r.x, r.bar_w - st.width - 8)));
    g_menu->popup(std::move(v), st, LayerSpec::AnchorBottom | LayerSpec::AnchorLeft, left, 6);
    // CM-30: rows inserted/removed while open → close (never act on a stale row)
    // (tasks::changed also fires for title changes: compare the window list itself)
    static std::vector<tasks::Window *> snap;
    snap = tasks::all();
    if (g_conn < 0) g_conn = tasks::changed.connect([] {
        if (g_menu && g_menu->visible() && tasks::all() != snap) g_menu->dismiss();
    });
}
}
