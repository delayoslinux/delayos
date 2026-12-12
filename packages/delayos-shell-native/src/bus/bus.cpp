// 하는 일: bus.h 구현.
#include "bus/bus.h"
#include "core/log.h"
#include "core/loop.h"
#include "ui/popup.h"
#include <cstring>
#include <string>
#include <vector>
#include <poll.h>
#include <sys/epoll.h>

namespace ds::bus {
namespace {
// ev/due: what the loop is armed with now. before_sleep re-arms every iteration, and Loop::cancel queues a
// defer, so re-creating an unchanged timer kept run() from ever reaching epoll_wait (100 % CPU, no replies).
struct Conn { sd_bus *b = nullptr; int watch = -1; int timer = -1; uint64_t due = 0; uint32_t ev = EPOLLIN; };
Conn g_user, g_sys;
std::vector<std::pair<std::string, std::function<void(std::string_view)>>> g_query;

void pump(Conn &c);
void rearm(Conn &c) {
    int ev = sd_bus_get_events(c.b);
    uint32_t e = 0;
    if (ev & POLLIN) e |= EPOLLIN;
    if (ev & POLLOUT) e |= EPOLLOUT;
    if (e != c.ev) { Loop::get().modify(c.watch, e); c.ev = e; }
    uint64_t usec;
    // a timeout exists only while a method call waits for its reply
    if (sd_bus_get_timeout(c.b, &usec) < 0) usec = UINT64_MAX;
    if (c.timer >= 0 && usec == c.due) return;
    if (c.timer >= 0) { Loop::get().cancel(c.timer); c.timer = -1; }
    c.due = usec;
    if (usec != UINT64_MAX) {
        uint64_t now = Loop::now_us();
        int ms = usec > now ? int((usec - now) / 1000) + 1 : 0;
        c.timer = Loop::get().after(ms, [&c] { c.timer = -1; c.due = 0; pump(c); });
    }
}
void pump(Conn &c) {
    while (sd_bus_process(c.b, nullptr) > 0) {}
    rearm(c);
}
bool attach(Conn &c) {
    c.watch = Loop::get().watch(sd_bus_get_fd(c.b), EPOLLIN, [&c](uint32_t) { pump(c); });
    // replies to calls made during a handler are flushed before the loop sleeps
    Loop::get().before_sleep([&c] { sd_bus_flush(c.b); rearm(c); });
    pump(c);
    return true;
}

int on_shell_signal(sd_bus_message *m, void *, sd_bus_error *) {
    perf_mark_input();
    const char *member = sd_bus_message_get_member(m);
    const char *a = nullptr, *b = nullptr;
    if (!strcmp(member, "Query")) {
        if (sd_bus_message_read(m, "ss", &a, &b) < 0) return 0;
        for (auto &q : g_query) if (q.first == a) { q.second(b); return 0; }
        popups::query(a, b);
        return 0;
    }
    if (sd_bus_message_read(m, "s", &a) < 0) return 0;
    if (!strcmp(member, "Toggle")) popups::toggle(a);
    else if (!strcmp(member, "Show")) popups::show(a);
    else if (!strcmp(member, "Hide")) popups::hide(a);
    return 0;
}
} // namespace

bool init() {
    if (sd_bus_open_user(&g_user.b) < 0) { LOGE("no session bus"); return false; }
    // only the delay-shell command (which owns org.delayos.Shell for a moment) may drive popups
    sd_bus_match_signal(g_user.b, nullptr, "org.delayos.Shell", "/org/delayos/Shell", "org.delayos.Shell", nullptr,
                        on_shell_signal, nullptr);
    return attach(g_user);
}

sd_bus *session() { return g_user.b; }
sd_bus *system() {
    if (!g_sys.b) {
        if (sd_bus_open_system(&g_sys.b) < 0) return nullptr;
        attach(g_sys);
    }
    return g_sys.b;
}
void on_query(const char *name, std::function<void(std::string_view)> fn) { g_query.push_back({name, std::move(fn)}); }
}
