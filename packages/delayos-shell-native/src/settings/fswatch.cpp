// 하는 일: fswatch.h 구현. inotify fd 하나, 폴더마다 감시 하나. 이벤트가 오면 해당 항목의 짧은 1회 타이머만
//          다시 걸어요 (변화가 없으면 타이머도 없음: 유휴 깨어남 0).
#include "settings/fswatch.h"
#include "core/loop.h"
#include <cstring>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <unistd.h>
#include <vector>

namespace ds::fswatch {
namespace {
struct Entry { int id; std::string dir, name; std::function<void()> fn; int delay, timer = -1; bool live = true; };
struct Dir { std::string path; int wd = -1; int parent_wd = -1; };
int g_fd = -1, g_next = 1;
std::vector<Entry> g_e;
std::vector<Dir> g_d;

constexpr uint32_t kDirMask = IN_CLOSE_WRITE | IN_MOVED_TO | IN_MOVED_FROM | IN_CREATE | IN_DELETE |
                              IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;

std::string parent_of(const std::string &p) {
    size_t s = p.find_last_of('/');
    return s == 0 ? "/" : s == std::string::npos ? "" : p.substr(0, s);
}
std::string base_of(const std::string &p) {
    size_t s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

void fire(const std::string &dir, const char *name) {
    for (auto &e : g_e) {
        if (!e.live || e.dir != dir || (!e.name.empty() && name && e.name != name)) continue;
        if (e.timer >= 0) Loop::get().cancel(e.timer);
        int id = e.id;
        e.timer = Loop::get().after(e.delay, [id] {
            for (auto &x : g_e) if (x.id == id && x.live) { x.timer = -1; auto f = x.fn; f(); return; }
        });
    }
}

// IN_MASK_ADD everywhere: ~/.config can be both a watched folder and the parent ~/.config/delayos waits on,
// and inotify keeps one watch per inode (a plain add would replace the other's mask)
bool shared(int wd, const Dir *self) {
    for (auto &o : g_d) if (&o != self && (o.wd == wd || o.parent_wd == wd)) return true;
    return false;
}
void drop(int wd, const Dir *self) { if (wd >= 0 && !shared(wd, self)) inotify_rm_watch(g_fd, wd); }

void arm(Dir &d) {
    d.wd = inotify_add_watch(g_fd, d.path.c_str(), kDirMask | IN_MASK_ADD);
    if (d.wd >= 0) { d.parent_wd = -1; return; }
    // not there yet: wait for the parent to announce it
    d.parent_wd = inotify_add_watch(g_fd, parent_of(d.path).c_str(), IN_CREATE | IN_MOVED_TO | IN_ONLYDIR | IN_MASK_ADD);
}

void on_events(uint32_t) {
    alignas(inotify_event) char buf[4096];
    ssize_t n;
    while ((n = read(g_fd, buf, sizeof buf)) > 0) {
        for (char *p = buf; p < buf + n;) {
            auto *ev = reinterpret_cast<inotify_event *>(p);
            p += sizeof(inotify_event) + ev->len;
            const char *name = ev->len ? ev->name : nullptr;
            for (auto &d : g_d) {
                if (d.wd == ev->wd) {
                    if (ev->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED)) {
                        // the folder itself went away (desktop folder renamed, /run/delay cleaned): wait for it again
                        if (!(ev->mask & IN_IGNORED)) drop(d.wd, &d);
                        d.wd = -1;
                        arm(d);
                        fire(d.path, nullptr);
                    } else {
                        fire(d.path, name);
                    }
                } else if (d.parent_wd == ev->wd && name && base_of(d.path) == name) {
                    drop(d.parent_wd, &d);
                    arm(d);
                    if (d.wd >= 0) fire(d.path, nullptr);   // created: everything in it is new
                }
            }
        }
    }
}
} // namespace

int add(const std::string &dir, const std::string &name, std::function<void()> fn, int delay_ms) {
    if (g_fd < 0) {
        g_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (g_fd < 0) return -1;
        Loop::get().watch(g_fd, EPOLLIN, on_events);
    }
    bool have = false;
    for (auto &d : g_d) have |= d.path == dir;
    if (!have) { g_d.push_back({dir}); arm(g_d.back()); }
    g_e.push_back({g_next, dir, name, std::move(fn), delay_ms});
    return g_next++;
}

void remove(int id) {
    for (size_t i = 0; i < g_e.size(); i++) {
        if (g_e[i].id != id) continue;
        if (g_e[i].timer >= 0) Loop::get().cancel(g_e[i].timer);
        std::string dir = g_e[i].dir;
        g_e.erase(g_e.begin() + long(i));
        bool used = false;
        for (auto &e : g_e) used |= e.dir == dir;
        if (!used)
            for (size_t k = 0; k < g_d.size(); k++)
                if (g_d[k].path == dir) {
                    drop(g_d[k].wd, &g_d[k]);
                    drop(g_d[k].parent_wd, &g_d[k]);
                    g_d.erase(g_d.begin() + long(k));
                    break;
                }
        return;
    }
}
}
