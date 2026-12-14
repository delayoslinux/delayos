// 하는 일: 열린 창 목록 (KWin org_kde_plasma_window_management). 예전 DelayShell.WindowTasks 의 대신이에요.
//          제목, 앱 ID, 아이콘 이름, 활성/최소화 상태를 들고 있고, 바뀌면 tasks::changed 를 내보내요.
// 부르는 곳: bar (작업 표시줄), S3/S4 가 필요하면 (예: 상단 바 앱 이름, 게임 창 감지).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/signal.h"

struct org_kde_plasma_window;

struct wl_surface;
namespace ds::tasks {
struct Window {
    org_kde_plasma_window *w = nullptr;
    std::string uuid, title, app_id, icon;
    uint32_t state = 0;
    uint32_t pid = 0;        // pid_changed (0 until known)
    bool ready = false;      // initial_state arrived
    uint64_t last_active = 0;   // when it last became active (Loop::now_us), for recent()
    bool active() const;
    bool minimized() const;
    bool skip_taskbar() const;
    bool keep_above() const;
    bool fullscreen() const;
};
void init();
const std::vector<Window *> &all();        // in creation order
void activate(Window *w);                   // raise + focus (un-minimize)
void minimize(Window *w);
void close(Window *w);
// the most recently active shown window (not minimised, on the taskbar), nullptr if none (M13)
Window *recent();
// when a window last went away (Loop::now_us): KWin gives the keyboard back to a desktop surface right after
uint64_t last_unmap();
void set_keep_above(Window *w, bool on);   // dock app menu "always on top" (CM-26/28)
// SA-21 / "Show desktop": minimise every task window; the next call (with none restored in between) brings them back.
// KWin's own Show Desktop mode also hides our layer-shell surfaces (background, bar), so the shell does it itself.
void toggle_show_desktop();
// B-45: where the window minimises to (the dock tile), relative to the bar surface `panel`, logical px
void set_minimized_geometry(Window *w, ::wl_surface *panel, int x, int y, int width, int height);
extern Signal<> changed;
}
