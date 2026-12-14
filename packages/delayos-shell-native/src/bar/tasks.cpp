// 하는 일: tasks.h 구현. 프로토콜 판마다 이벤트가 늘어나서 리스너 구조체 대신 이벤트 이름으로 처리해요
//          (wl_proxy_add_dispatcher). 모르는 이벤트는 그냥 무시돼요.
#include "bar/tasks.h"
#include "core/dbus.h"
#include "core/loop.h"
#include "wl/wl.h"
#include <algorithm>
#include <cstring>
#include "wl/protocols.h"

namespace ds::tasks {
Signal<> changed;
void defer_changed();
namespace {
std::vector<Window *> g_all;
uint64_t g_last_unmap = 0;
bool g_queued;
void notify() {
    // many events arrive together (a new window sends ~10): emit once per loop turn
    if (g_queued) return;
    g_queued = true;
    defer_changed();
}

int win_dispatch(const void *, void *target, uint32_t opcode, const wl_message *msg, wl_argument *a) {
    auto *proxy = static_cast<wl_proxy *>(target);
    auto *w = static_cast<Window *>(wl_proxy_get_user_data(proxy));
    const char *n = msg->name;
    (void)opcode;
    if (!strcmp(n, "title_changed")) w->title = a[0].s ? a[0].s : "";
    else if (!strcmp(n, "app_id_changed")) w->app_id = a[0].s ? a[0].s : "";
    else if (!strcmp(n, "themed_icon_name_changed")) w->icon = a[0].s ? a[0].s : "";
    else if (!strcmp(n, "state_changed")) {
        if ((a[0].u & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_ACTIVE) && !w->active()) w->last_active = Loop::now_us();
        w->state = a[0].u;
    }
    else if (!strcmp(n, "pid_changed")) w->pid = a[0].u;
    else if (!strcmp(n, "initial_state")) w->ready = true;
    else if (!strcmp(n, "unmapped")) {
        g_last_unmap = Loop::now_us();
        for (size_t i = 0; i < g_all.size(); i++) if (g_all[i] == w) { g_all.erase(g_all.begin() + long(i)); break; }
        org_kde_plasma_window_destroy(w->w);
        delete w;
    } else return 0;
    notify();
    return 0;
}

int mgr_dispatch(const void *, void *, uint32_t, const wl_message *msg, wl_argument *a) {
    if (!strcmp(msg->name, "window_with_uuid")) {
        auto *w = new Window;
        w->uuid = a[1].s ? a[1].s : "";
        w->w = org_kde_plasma_window_management_get_window_by_uuid(Wl::get().windows, w->uuid.c_str());
        wl_proxy_add_dispatcher(reinterpret_cast<wl_proxy *>(w->w), win_dispatch, nullptr, w);
        g_all.push_back(w);
    }
    return 0;
}
}
}

namespace ds::tasks {
void defer_changed() {
    Loop::get().defer([] { g_queued = false; changed.emit(); });
}

bool Window::active() const { return state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_ACTIVE; }
bool Window::fullscreen() const { return state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_FULLSCREEN; }
bool Window::minimized() const { return state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_MINIMIZED; }
bool Window::skip_taskbar() const { return state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_SKIPTASKBAR; }
bool Window::keep_above() const { return state & ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE; }

// before Wl::connect: windows open before the shell started (login restore, a restart after a crash) come in
// the connect roundtrips and were lost when the dispatcher went on after them
static void attach() {
    static bool done;
    if (done || !Wl::get().windows) return;
    done = true;
    wl_proxy_add_dispatcher(reinterpret_cast<wl_proxy *>(Wl::get().windows), mgr_dispatch, nullptr, nullptr);
}
namespace {
// Meta+D and other KWin "Show Desktop" triggers: KWin's showing-desktop mode hides our layer surfaces too (black screen
// under the native shell, seen on sbfin), so leave it at once and do the shell's own toggle instead
int on_kwin_showing(sd_bus_message *m, void *, sd_bus_error *) {
    int on = 0;
    if (sd_bus_message_read(m, "b", &on) < 0 || !on) return 0;
    sd_bus_call_method_async(bus::session(), nullptr, "org.kde.KWin", "/KWin", "org.kde.KWin", "showDesktop", nullptr, nullptr, "b", 0);
    Loop::get().defer([] { toggle_show_desktop(); });
    return 0;
}
}
void init() {
    Wl::get().windows_bound = attach;
    attach();
    if (sd_bus *b = bus::session())
        sd_bus_match_signal(b, nullptr, "org.kde.KWin", "/KWin", "org.kde.KWin", "showingDesktopChanged", on_kwin_showing, nullptr);
}
const std::vector<Window *> &all() { return g_all; }
Window *recent() {
    Window *best = nullptr;
    for (auto *w : g_all)
        if (w->ready && !w->skip_taskbar() && !w->minimized() && w->last_active && (!best || w->last_active > best->last_active)) best = w;
    return best;
}
uint64_t last_unmap() { return g_last_unmap; }
void activate(Window *w) {
    org_kde_plasma_window_set_state(w->w, ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_ACTIVE | ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_MINIMIZED,
                                    ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_ACTIVE);
}
void minimize(Window *w) {
    org_kde_plasma_window_set_state(w->w, ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_MINIMIZED, ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_MINIMIZED);
}
void close(Window *w) { org_kde_plasma_window_close(w->w); }
namespace {
std::vector<Window *> g_shown_desk;   // windows put away by toggle_show_desktop, the active one last
}
void toggle_show_desktop() {
    const auto &a = all();
    auto alive = [&a](Window *w) { return std::find(a.begin(), a.end(), w) != a.end(); };
    std::vector<Window *> open;
    Window *act = nullptr;
    for (auto *w : a)
        if (w->ready && !w->skip_taskbar() && !w->minimized()) { if (w->active()) act = w; else open.push_back(w); }
    if (act) open.push_back(act);
    if (!open.empty()) {
        g_shown_desk = open;
        for (auto *w : open) minimize(w);
        return;
    }
    for (auto *w : g_shown_desk) if (alive(w)) activate(w);   // in order: the one that was active ends on top
    g_shown_desk.clear();
}
void set_keep_above(Window *w, bool on) {
    org_kde_plasma_window_set_state(w->w, ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE | ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_BELOW,
                                    on ? ORG_KDE_PLASMA_WINDOW_MANAGEMENT_STATE_KEEP_ABOVE : 0);
}
void set_minimized_geometry(Window *w, wl_surface *panel, int x, int y, int width, int height) {
    if (w && w->w && panel) org_kde_plasma_window_set_minimized_geometry(w->w, panel, uint32_t(std::max(0, x)), uint32_t(std::max(0, y)), uint32_t(width), uint32_t(height));
}
}
