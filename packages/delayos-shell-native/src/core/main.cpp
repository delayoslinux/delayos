// 하는 일: 네이티브 Delay Shell 의 시작점. 이벤트 루프, Wayland, D-Bus 를 켜고 모니터마다 바를 띄워요.
//          systemd 사용자 유닛(delay-shell-native.service)이 실행하고, 죽으면 다시 띄워요.
// 부르는 곳: data/delay-shell-native.service.
#include "bar/bar.h"
#include "bar/tasks.h"
#include "bus/bus.h"
#include "core/config.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/loop.h"
#include "core/module.h"
#include "gfx/image.h"
#include "gfx/text.h"
#include "ui/popup.h"
#include "ui/theme.h"
#include "wl/wl.h"
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <memory>
#include <sys/epoll.h>
#include <sys/signalfd.h>
#include <systemd/sd-daemon.h>
#include <unistd.h>
#include <vector>

using namespace ds;

int main(int argc, char **argv) {
    uint64_t t0 = Loop::now_us();
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--version")) { puts("delay-shell-native 0.1.0"); return 0; }
    g_debug = getenv("DELAY_SHELL_DEBUG") != nullptr;
    g_perf = getenv("DELAY_SHELL_PERF") != nullptr;
    // small heap: one arena (single thread), return freed memory early
    mallopt(M_ARENA_MAX, 1);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
    signal(SIGCHLD, SIG_IGN);   // launched apps are never waited for
    signal(SIGPIPE, SIG_IGN);

    i18n::init();
    text::init_async();   // after setlocale(); see gfx/text.cpp
    Loop &loop = Loop::get();
    if (!loop.init()) return 1;
    Wl &wl = Wl::get();
    tasks::init();   // before connect: see tasks.cpp
    if (!wl.connect()) return 1;
    theme::reload();
    bus::init();
    init::run(0);

    // SIGTERM/SIGINT end the loop cleanly; SIGUSR1 = re-read settings (theme, language)
    sigset_t m;
    sigemptyset(&m);
    sigaddset(&m, SIGTERM); sigaddset(&m, SIGINT); sigaddset(&m, SIGUSR1);
    sigprocmask(SIG_BLOCK, &m, nullptr);
    int sfd = signalfd(-1, &m, SFD_CLOEXEC | SFD_NONBLOCK);
    loop.watch(sfd, EPOLLIN, [sfd, &loop](uint32_t) {
        signalfd_siginfo si;
        while (read(sfd, &si, sizeof si) == sizeof si) {
            if (si.ssi_signo == SIGUSR1) {
                i18n::reload(); theme::reload(); icon::reset(); theme::changed.emit();
                config::forget("delayosrc");   // LY-03: delay-shell-layout / Settings changed the bar options
                bar::config_changed.emit();
            }
            else loop.quit(0);
        }
    });

    // one bar per monitor, following hotplug
    std::vector<std::unique_ptr<Bar>> bars;
    auto add = [&bars](Output *o) { bars.emplace_back(std::make_unique<Bar>(o)); };
    wl.on_output_added.push_back(add);
    wl.on_output_removed.push_back([&bars](Output *o) {
        for (size_t i = 0; i < bars.size(); i++) if (bars[i]->output() == o) { bars.erase(bars.begin() + long(i)); break; }
    });
    for (auto *o : wl.outputs) if (o->done) add(o);
    wl.on_output_changed.push_back([&bars](Output *o) {
        for (auto &b : bars) if (b->output() == o) b->output_changed();
    });
    // LY-03: another layout (taskbar / split / dock) rebuilds every bar, from the loop (not inside the signal)
    bar::config_changed.connect([&bars, add, &wl] {
        if (bars.empty() || bars[0]->layout_kind() == bar::layout_name()) return;
        Loop::get().defer([&bars, add, &wl] {
            if (bars.empty() || bars[0]->layout_kind() == bar::layout_name()) return;
            bars.clear();
            for (auto *o : wl.outputs) if (o->done) add(o);
        });
    });
    wl_display_roundtrip(wl.display);   // configure → first frame of every bar
    wl_display_flush(wl.display);
    if (g_perf) fprintf(stderr, "perf start->bar %llu us\n", (unsigned long long)(Loop::now_us() - t0));
    sd_notify(1, "READY=1");   // unset NOTIFY_SOCKET: apps the shell launches must not inherit it (UI-test 36)

    // after the bar is on screen: rasterize the glyphs the first popup will need, so its first
    // open pays only for layout (one loop turn later, still before any input can arrive)
    loop.defer([] {
        float s = 1.f;
        text::prewarm("0123456789:- abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ", theme::T::fsBody, Weight::Normal, s);
        text::prewarm(_("Search apps, settings and the web"), theme::T::fsBody, Weight::Normal, s);
        init::run(1);
        malloc_trim(0);
    });
    int rc = loop.run();
    bars.clear();
    return rc;
}
