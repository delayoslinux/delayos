// 하는 일: powermenu.h 구현.
#include "power/powermenu.h"
#include "core/i18n.h"
#include "core/loop.h"
#include "power/menu.h"
#include "session/session.h"
#include <memory>

namespace ds::s3 {
namespace {
std::unique_ptr<Menu> g_menu;

std::vector<MenuItem> items(Popup *owner) {
    const auto &c = session::caps();
    auto act = [owner](void (*f)()) {
        return [owner, f] {
            if (owner) owner->close();   // PM-06: the owner closes with the menu
            f();
        };
    };
    std::vector<MenuItem> v;
    auto add = [&](const char *text, const char *g, bool vis, void (*f)()) {
        MenuItem m;
        m.text = text; m.glyph = g; m.visible = vis; m.act = act(f);
        v.push_back(std::move(m));
    };
    add(_("Lock"), "lock", c.lock, session::lock);
    add(_("Sign out"), "log-out", c.logout, session::logout);
    MenuItem sep;
    sep.separator = true;
    sep.visible = (c.lock || c.logout) && (c.suspend || c.reboot || c.shutdown);
    v.push_back(sep);
    add(_("Sleep"), "moon", c.suspend, session::suspend);
    add(_("Restart"), "rotate-cw", c.reboot, session::reboot);
    add(_("Shut down"), "power", c.shutdown, session::shutdown);
    return v;
}
}

float power_menu_height() {
    const auto &c = session::caps();
    int n = c.lock + c.logout + c.suspend + c.reboot + c.shutdown;
    bool sep = (c.lock || c.logout) && (c.suspend || c.reboot || c.shutdown);
    return 12 + (sep ? 9 : 0) + 32.f * n;
}

void power_menu(uint32_t anchor, int mx, int my, Popup *owner) {
    session::refresh();   // logind answers before a human can move to a row; the menu follows changed
    if (!g_menu) g_menu = std::make_unique<Menu>();
    // capabilities were fetched at shell start (status area), so the rows are right on the first open
    g_menu->popup(items(owner), MenuStyle::power(), anchor, mx, my, owner);
}
bool power_menu_open() { return g_menu && g_menu->visible(); }
bool power_menu_key(const KeyEvent &e) { return g_menu && g_menu->forward_key(e); }
void power_menu_close() { if (g_menu) g_menu->dismiss(); }
}
