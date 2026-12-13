// 하는 일: dbus.h 구현 (sd-bus 를 Loop 에 붙이기, KWin 스크립트).
#include "core/dbus.h"
#include "core/loop.h"
#include <cstdio>
#include <memory>
#include <poll.h>
#include <sys/epoll.h>
#include <unistd.h>

namespace ds::bus {
namespace {
// ev/due: what the loop is armed with now. before_sleep re-arms every iteration, and Loop::cancel queues a
// defer, so re-creating an unchanged timer kept run() from ever reaching epoll_wait (100 % CPU, no replies).
struct Conn { sd_bus *b = nullptr; int watch = -1; int timer = -1; uint64_t due = 0; uint32_t ev = EPOLLIN; bool tried = false; };
Conn g_user, g_sys;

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
void attach(Conn &c) {
    c.watch = Loop::get().watch(sd_bus_get_fd(c.b), EPOLLIN, [&c](uint32_t) { pump(c); });
    // replies to calls made during a handler are flushed before the loop sleeps
    Loop::get().before_sleep([&c] { sd_bus_flush(c.b); rearm(c); });
    pump(c);
}
sd_bus *open(Conn &c, bool user) {
    if (c.b || c.tried) return c.b;
    c.tried = true;
    if ((user ? sd_bus_open_user(&c.b) : sd_bus_open_system(&c.b)) < 0) { c.b = nullptr; return nullptr; }
    attach(c);
    return c.b;
}

struct ScriptJob { std::string name, path; std::function<void(bool)> done; };
void finish(ScriptJob *j, bool ok) {
    // KWin 6 reads the file after run() has answered (S3: the task manager tracker came up empty): a loaded
    // script's file stays 10 s; a failed one goes now. Left behind only if the app exits first (runtime dir).
    if (!j->path.empty()) {
        if (ok) Loop::get().after(10000, [p = j->path] { unlink(p.c_str()); });
        else unlink(j->path.c_str());
    }
    if (j->done) j->done(ok);
    delete j;
}
int on_run(sd_bus_message *m, void *ud, sd_bus_error *) {
    finish(static_cast<ScriptJob *>(ud), !sd_bus_message_is_method_error(m, nullptr));
    return 0;
}
int on_loaded(sd_bus_message *m, void *ud, sd_bus_error *) {
    auto *j = static_cast<ScriptJob *>(ud);
    int32_t id = -1;
    if (sd_bus_message_is_method_error(m, nullptr) || sd_bus_message_read(m, "i", &id) < 0 || id < 0) { finish(j, false); return 0; }
    // Plasma 6: /Scripting/Script<id> (older: /<id>)
    std::string path = "/Scripting/Script" + std::to_string(id);
    if (sd_bus_call_method_async(session(), nullptr, "org.kde.KWin", path.c_str(), "org.kde.kwin.Script", "run", on_run, j, "") < 0)
        finish(j, false);
    return 0;
}
int on_unloaded(sd_bus_message *, void *ud, sd_bus_error *) {
    auto *j = static_cast<ScriptJob *>(ud);
    if (sd_bus_call_method_async(session(), nullptr, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "loadScript",
                                 on_loaded, j, "ss", j->path.c_str(), j->name.c_str()) < 0)
        finish(j, false);
    return 0;
}
} // namespace

sd_bus *session() { return open(g_user, true); }
sd_bus *system() { return open(g_sys, false); }

void kwin_script(const std::string &name, const std::string &source, std::function<void(bool)> done) {
    sd_bus *b = session();
    auto *j = new ScriptJob{name, {}, std::move(done)};
    if (!b) { finish(j, false); return; }
    // KWin reads the script from a file: a private one in the runtime dir, removed 10 s after it ran
    const char *rt = getenv("XDG_RUNTIME_DIR");
    std::string tmpl = std::string(rt && *rt ? rt : "/tmp") + "/delayui-kwin-XXXXXX.js";
    int fd = mkstemps(tmpl.data(), 3);
    if (fd < 0) { finish(j, false); return; }
    bool ok = write(fd, source.data(), source.size()) == ssize_t(source.size());
    close(fd);
    j->path = tmpl;
    if (!ok) { finish(j, false); return; }
    if (sd_bus_call_method_async(b, nullptr, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript",
                                 on_unloaded, j, "s", name.c_str()) < 0)
        finish(j, false);
}

void kwin_script_unload(const std::string &name) {
    if (sd_bus *b = session())
        sd_bus_call_method_async(b, nullptr, "org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript",
                                 nullptr, nullptr, "s", name.c_str());
}
} // namespace ds::bus
