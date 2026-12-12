// 하는 일: powermenu.h 구현. 동작은 확인 화면 없이 바로 (PM-05): ksmserver(org.kde.Shutdown) 로 로그아웃/다시 시작/종료,
//          loginctl 로 잠금, systemctl 로 절전.
#include "start/powermenu.h"
#include "core/i18n.h"
#include "core/launch.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
enum Act { Lock, Logout, Sleep, Reboot, Shutdown };
void run(int a) {
    switch (a) {
    case Lock: launch::run({"loginctl", "lock-session"}); break;
    case Logout: launch::run({"qdbus6", "org.kde.Shutdown", "/Shutdown", "org.kde.Shutdown.logout"}); break;
    case Sleep: launch::run({"systemctl", "suspend"}); break;
    case Reboot: launch::run({"qdbus6", "org.kde.Shutdown", "/Shutdown", "org.kde.Shutdown.logoutAndReboot"}); break;
    case Shutdown: launch::run({"qdbus6", "org.kde.Shutdown", "/Shutdown", "org.kde.Shutdown.logoutAndShutdown"}); break;
    }
}
}

PowerMenu::PowerMenu() {
    std::vector<GlassMenu::Item> items{
        {"lock", _("Lock")}, {"log-out", _("Sign out")}, {nullptr, "", false, true},
        {"moon", _("Sleep")}, {"rotate-cw", _("Restart")}, {"power", _("Shut down")}};
    acts_ = {Lock, Logout, -1, Sleep, Reboot, Shutdown};
    menu_.set_items(std::move(items), 32, 200);
    menu_.invalidate = [this](const Rect &r) { if (invalidate) invalidate(r); };
    menu_.activated = [this](int i) {
        int a = acts_[size_t(i)];
        open_ = false;
        if (invalidate) invalidate(menu_.bounds());
        run(a);
        if (on_action) on_action();
    };
}

void PowerMenu::open_at(float right_x, float edge_y, bool above) {
    float h = menu_.height();
    menu_.place(right_x - menu_.width(), above ? edge_y - h : edge_y);
    menu_.reset();   // PM-07 / ST-36: no row preselected
    open_ = true;
    if (invalidate) invalidate(menu_.bounds());
}

void PowerMenu::close() {
    if (!open_) return;
    open_ = false;
    if (invalidate) invalidate(Rect{menu_.bounds().x - 2, menu_.bounds().y - 2, menu_.width() + 4, menu_.height() + 4});
    if (on_closed) on_closed();
}

void PowerMenu::paint(Canvas &c, const Rect &dirty) {
    if (!open_) return;
    const kit::Pal &p = kit::pal();
    Rect b = menu_.bounds();
    if (b.x > dirty.x + dirty.w || b.y > dirty.y + dirty.h || b.x + b.w < dirty.x || b.y + b.h < dirty.y) return;
    c.round(b, theme::T::rMd, p.rim);
    c.round(b.inset(1), theme::T::rMd - 1, p.dark ? Color::rgb(0x2B2B2F) : Color::rgb(0xFFFFFF));
    menu_.paint(c, dirty);
}

bool PowerMenu::key(const KeyEvent &e) {
    if (!open_ || !e.pressed) return false;
    if (e.sym == XKB_KEY_Escape) { close(); return true; }
    menu_.key(e);
    return true;   // the menu has the keys while it is open
}

bool PowerMenu::pointer_button(uint32_t b, bool pressed, float x, float y) {
    if (!open_) return false;
    if (menu_.pointer_button(b, pressed, x, y)) return true;
    if (pressed) close();
    return false;
}

} // namespace ds
