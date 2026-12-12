// 하는 일: Win+X 빠른 메뉴 "winx" (Meta+X, 시작 단추 우클릭). 14 줄 + 구분선 3 개. "종료 또는 로그아웃" 은 오른쪽에
//          전원 메뉴를 같은 표면 안에 열어요 (표면을 그만큼 넓혀요). 처음 쓸 때 만들고 닫힌 뒤 20 초면 내려놔요.
//          WX-03: 예전 창은 13 줄 높이라 마지막 "바탕 화면" 이 잘렸어요. 여기서는 14 줄 모두 보이게 고쳤어요 (543 px).
// 부르는 곳: 팝업 등록부 (DS_POPUP "winx"), delay-shell toggle|show|hide winx.
#include "bus/bus.h"
#include "core/i18n.h"
#include "core/launch.h"
#include "search/apps.h"
#include "search/kit.h"
#include "start/menu.h"
#include "start/powermenu.h"
#include "start/unload.h"
#include "ui/popup.h"
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ds {
namespace {
constexpr float kW = 252;
enum Act { Installed, PowerOpts, System, Drivers, Network, Disks, Term, TermAdmin, TaskMgr, Settings, Files, Search, PowerSub, Desktop };

class WinX : public Popup {
public:
    WinX() : Popup([] {
        LayerSpec s;
        s.anchor = LayerSpec::AnchorBottom | LayerSpec::AnchorLeft;
        s.width = int(kW);
        s.height = 543;
        s.margin[2] = 64 + 17;
        s.exclusive = -1;          // margins count from the screen edge, not from the dock's reserved strip
        s.ns = "delayos-popup";
        return s;
    }()) {
        std::vector<GlassMenu::Item> it{
            {"list", _("Installed apps")}, {"power", _("Power options")}, {"monitor", _("System")}, {"cpu", _("Drivers")},
            {"wifi", _("Network connections")}, {"hard-drive", _("Disk management")}, {"terminal", _("Terminal")},
            {"terminal", _("Terminal (admin)")}, {nullptr, "", false, true},
            {"activity", _("Task Manager")}, {"settings", _("Settings")}, {"folder", _("File Explorer")}, {"search", _("Search")},
            {nullptr, "", false, true}, {"power", _("Shut down or sign out"), true}, {nullptr, "", false, true},
            {"monitor", _("Desktop")}};
        acts_ = {Installed, PowerOpts, System, Drivers, Network, Disks, Term, TermAdmin, -1, TaskMgr, Settings, Files, Search, -1, PowerSub, -1, Desktop};
        menu_.set_items(std::move(it), 36, kW);
        auto inv = [this](const Rect &r) { invalidate(r); };
        menu_.invalidate = inv;
        power_.invalidate = inv;
        menu_.activated = [this](int i) { run(acts_[size_t(i)], i); };
        power_.on_action = [this] { close(); };
        power_.on_closed = [this] { menu_.hold(-1); widen(false); };
    }

    void opened() override {
        unload::cancel("winx");
        menu_.reset();            // WX-07: highlight reset on every open
        power_.close();
        widen(false);
    }
    void about_to_hide() override { power_.close(); unload::later("winx"); }   // WX-08

    void resized() override { menu_.scale_changed(scale()); power_.scale_changed(scale()); if (visible()) place(); }
    bool animating() override { bool a = menu_.tick(); a |= power_.tick(); return a; }

    void paint(Canvas &c, const Rect &dirty) override {
        kit::Prof prof_("paint-winx");
        c.clear(Rect{0, 0, float(w_), float(h_)});
        // the menu surface (PW-02 with radius rMd); the rest of a widened surface stays transparent
        const kit::Pal &p = kit::pal();
        Rect m{0, oy_, kW, base_h()};
        c.round(m, theme::T::rMd, p.rim);
        c.round(m.inset(1), theme::T::rMd - 1, p.glass);
        menu_.paint(c, dirty);
        power_.paint(c, dirty);
    }

    void key(const KeyEvent &e) override {
        if (!e.pressed) return;
        if (power_.visible()) { power_.key(e); return; }
        if (e.sym == XKB_KEY_Escape) { close(); return; }
        if (menu_.key(e)) return;
        Popup::key(e);
    }
    void pointer_motion(float x, float y) override { menu_.pointer_motion(x, y); power_.pointer_motion(x, y); }
    void pointer_leave() override { menu_.pointer_leave(); power_.pointer_leave(); }
    void pointer_button(uint32_t b, bool pressed, float x, float y) override {
        if (power_.visible()) {
            if (power_.pointer_button(b, pressed, x, y)) return;
            if (!power_.visible()) return;
        }
        menu_.pointer_button(b, pressed, x, y);
    }

private:
    GlassMenu menu_;
    PowerMenu power_;
    std::vector<int> acts_;
    float oy_ = 0, extra_ = 0, lift_ = 0;   // oy_: the menu always sits at the top of the surface; lift_: power menu raised on a short screen
    bool wide_ = false;

    float base_h() const { return 543; }

    kit::Placed placed_;
    int base_bottom() {
        kit::Size sc = kit::screen_of(*this);
        // WX-02: centred, bottom 17 px above the dock top (64), never above the top bar + 6
        int bottom = 64 + 17;
        if (sc.h - bottom - base_h() < 34) bottom = int(sc.h - 34 - base_h());
        return std::max(0, bottom);
    }
    void place() {
        kit::Size sc = kit::screen_of(*this);
        int bottom = base_bottom();
        bottom -= int(extra_);                 // the power menu hangs below the last rows (widen)
        if (bottom < 0) bottom = 0;
        if (!placed_.changed(0, 0, 0, 0, bottom, int((sc.w - kW) / 2))) return;
        set_margin(0, 0, bottom, int((sc.w - kW) / 2));
    }

    void widen(bool on) {
        // the power menu opens to the right of its row (x = row right + 4, y = row top - 6): the surface grows
        // right and down around it: the menu stays where it is (its top edge is fixed) and the surface reaches
        // further down by `extra_` (bottom margin smaller by as much); the dock gap below is 81 px, the overhang 77
        wide_ = on;
        float pm_h = 12 + 9 + 32 * 5;
        float want = on ? std::max(0.f, row_y(14) - 6 + pm_h - base_h()) : 0.f;
        // a short screen has no room below: the power menu is raised by the rest instead (stays on screen)
        extra_ = std::min(want, float(base_bottom()));
        lift_ = want - extra_;
        menu_.place(0, 0);
        set_size(on ? int(kW + 4 + 200) : int(kW), int(base_h() + extra_));
        place();
        invalidate();
    }
    float row_y(int i) { menu_.place(0, 0); return menu_.row_rect(i).y; }

    void run(int a, int row) {
        auto launch_key = [this](const char *k) { close(); if (const apps::App *ap = apps::resolve_key(k)) apps::launch(*ap); };
        auto sh = [this](const char *cmd) { close(); launch::run({"sh", "-c", cmd}); };
        switch (a) {
        case Installed: close(); launch::run({"delay-settings", "installed"}); break;
        case PowerOpts: close(); launch::run({"delay-settings", "power"}); break;
        case System: launch_key("settings"); break;
        case Drivers: sh("delay-shell launch drivers || delay-shell launch settings"); break;
        case Network: close(); launch::run({"kcmshell6", "kcm_networkmanagement"}); break;
        case Disks: close(); launch::run({"delay-shell", "launch", "disks"}); break;
        case Term: launch_key("terminal"); break;
        case TermAdmin: close(); launch::run({"delay-terminal", "--admin"}); break;
        case TaskMgr: launch_key("taskmanager"); break;
        case Settings: launch_key("settings"); break;
        case Files: launch_key("files"); break;
        case Search: close(); popups::show("commandbar"); break;
        case PowerSub: {
            // WX-06: to the right of the row; the row stays lit and Win+X stays open while it is
            widen(true);
            Rect r = menu_.row_rect(row);
            menu_.hold(row);
            power_.open_at(r.x + r.w + 4 + 200, r.y - 6 - lift_, false);
            break;
        }
        case Desktop:
            close();
            sd_bus_call_method_async(bus::session(), nullptr, "org.kde.kglobalaccel", "/component/kwin",
                                     "org.kde.kglobalaccel.Component", "invokeShortcut", nullptr, nullptr, "s", "Show Desktop");
            break;
        }
    }
};
} // namespace
DS_POPUP("winx", WinX);
} // namespace ds
