// 하는 일: libdelayui 앱의 시작과 실행 (ui/app.h).
// 부르는 곳: libdelayui 를 쓰는 앱의 main().
#include "ui/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/loop.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "ui/theme.h"
#include "ui/surface.h"
#include "ui/window.h"
#include <clocale>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <libintl.h>
#include <malloc.h>
#include <string>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/signalfd.h>
#include <unistd.h>

namespace ds::ui::app {
bool quit_on_last_window = true;
std::function<void()> on_settings_changed;

static void reread() {
    i18n::reload();
    theme::reload();
    icon::reset();
    theme::changed.emit();
    if (on_settings_changed) on_settings_changed();
}

bool init(int, char **, const char *domain) {
    g_debug = getenv("DELAY_SHELL_DEBUG") != nullptr;
    mallopt(M_ARENA_MAX, 1);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
    signal(SIGPIPE, SIG_IGN);
    i18n::init();
    text::init_async();   // after setlocale(); see gfx/text.cpp
    if (domain && *domain) {
        bindtextdomain(domain, "/usr/share/locale");
        bind_textdomain_codeset(domain, "UTF-8");
        textdomain(domain);
    }
    theme::app_mode = true;
    Loop &loop = Loop::get();
    if (!loop.init()) return false;
    Wl &wl = Wl::get();
    wl.need_layer_shell = false;
    if (!wl.connect()) return false;
    theme::reload();

    // SIGTERM/SIGINT: leave the loop; SIGUSR1: re-read theme and language
    sigset_t m;
    sigemptyset(&m);
    sigaddset(&m, SIGTERM); sigaddset(&m, SIGINT); sigaddset(&m, SIGUSR1);
    sigprocmask(SIG_BLOCK, &m, nullptr);
    int sfd = signalfd(-1, &m, SFD_CLOEXEC | SFD_NONBLOCK);
    if (sfd >= 0)
        loop.watch(sfd, EPOLLIN, [sfd](uint32_t) {
            signalfd_siginfo si;
            while (read(sfd, &si, sizeof si) == sizeof si) {
                if (si.ssi_signo == SIGUSR1) reread();
                else Loop::get().quit(0);
            }
        });

    // the colour scheme / accent / animation speed live in ~/.config/kdeglobals: follow it like Qt apps do.
    // Watch the folder (KConfig replaces the file by rename), and re-read once after a burst of events.
    int in = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    const char *xdg = getenv("XDG_CONFIG_HOME");
    std::string dir = xdg && *xdg ? xdg : std::string(getenv("HOME") ? getenv("HOME") : "") + "/.config";
    if (in >= 0 && inotify_add_watch(in, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO) >= 0) {
        static int pending = -1;
        loop.watch(in, EPOLLIN, [in](uint32_t) {
            alignas(inotify_event) char buf[4096];
            bool hit = false;
            ssize_t n;
            while ((n = read(in, buf, sizeof buf)) > 0)
                for (char *p = buf; p < buf + n;) {
                    auto *ev = reinterpret_cast<inotify_event *>(p);
                    if (ev->len && !strcmp(ev->name, "kdeglobals")) hit = true;
                    p += sizeof(inotify_event) + ev->len;
                }
            if (!hit || pending >= 0) return;
            // 50 ms (was 150): a light/dark switch writes kdeglobals three or four times within 90 ms; a second
            // re-read for the last of them costs under a millisecond, 100 ms more of the old colours is visible
            pending = Loop::get().after(50, [] { pending = -1; reread(); });
        });
    } else if (in >= 0) close(in);
    return true;
}

int run() {
    Loop &loop = Loop::get();
    Surface::after_first_frame([] { malloc_trim(0); });
    int rc = loop.run();
    // windows the app still owns are its own business; the Wayland objects go with the process
    return rc;
}

void quit(int code) { Loop::get().quit(code); }

void window_closed() {
    if (!quit_on_last_window) return;
    for (auto *w : Window::all()) if (w->visible()) return;
    Loop::get().quit(0);
}
} // namespace ds::ui::app
