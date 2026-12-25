// 하는 일: loop.h 구현 (epoll + timerfd). 설명은 loop.h 에 있어요.
#include "core/loop.h"
#include "core/log.h"
#include <cerrno>
#include <ctime>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <unistd.h>

namespace ds {

// never destroyed: objects in app globals (a Surface, a timer) still call it from exit handlers (G2)
Loop &Loop::get() { static Loop *l = new Loop; return *l; }

uint64_t Loop::now_us() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000u + uint64_t(t.tv_nsec) / 1000u;
}

bool Loop::init() {
    ep_ = epoll_create1(EPOLL_CLOEXEC);
    return ep_ >= 0;
}

int Loop::watch(int fd, uint32_t events, std::function<void(uint32_t)> cb) {
    int id = -1;
    for (size_t i = 0; i < w_.size(); i++) if (!w_[i].live && !w_[i].cb) { id = int(i); break; }
    if (id < 0) { id = int(w_.size()); w_.push_back({}); }
    w_[id] = {fd, std::move(cb), true};
    epoll_event e{};
    e.events = events;
    e.data.u64 = uint64_t(id);
    if (epoll_ctl(ep_, EPOLL_CTL_ADD, fd, &e) < 0) {
        w_[id] = {};
        return -1;
    }
    return id;
}

void Loop::modify(int id, uint32_t events) {
    if (id < 0 || id >= int(w_.size()) || !w_[id].live) return;
    epoll_event e{};
    e.events = events;
    e.data.u64 = uint64_t(id);
    epoll_ctl(ep_, EPOLL_CTL_MOD, w_[id].fd, &e);
}

void Loop::unwatch(int id) {
    if (id < 0 || id >= int(w_.size()) || !w_[id].live) return;
    epoll_ctl(ep_, EPOLL_CTL_DEL, w_[id].fd, nullptr);
    w_[id].live = false;
    // the callback may be running right now: free it on the next turn
    defer([this, id] { if (!w_[id].live) w_[id].cb = nullptr; });
}

int Loop::after(int ms, Fn cb) {
    int fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (fd < 0) return -1;
    itimerspec its{};
    if (ms <= 0) its.it_value.tv_nsec = 1; else { its.it_value.tv_sec = ms / 1000; its.it_value.tv_nsec = long(ms % 1000) * 1000000L; }
    if (timerfd_settime(fd, 0, &its, nullptr) < 0) { close(fd); return -1; }
    // Zero means "no timer" in the shell and in apps.
    if (t_.empty()) t_.push_back({});
    int tid = -1;
    for (size_t i = 1; i < t_.size(); i++) if (!t_[i].live) { tid = int(i); break; }
    if (tid < 0) { tid = int(t_.size()); t_.push_back({}); }
    t_[tid] = {fd, -1, std::move(cb), true};
    int wid = watch(fd, EPOLLIN, nullptr);
    if (wid < 0) { t_[tid] = {}; close(fd); return -1; }
    w_[wid].cb = [this, tid, wid](uint32_t) {
        uint64_t n;
        if (read(t_[tid].fd, &n, sizeof n) < 0 && errno == EAGAIN) return;
        Fn cb = std::move(t_[tid].cb);
        unwatch(wid);
        close(t_[tid].fd);
        t_[tid].live = false;
        if (cb) cb();
    };
    t_[tid].wid = wid;
    return tid;
}

void Loop::cancel(int tid) {
    if (tid < 0 || tid >= int(t_.size()) || !t_[tid].live) return;
    unwatch(t_[tid].wid);
    close(t_[tid].fd);
    t_[tid].live = false;
    t_[tid].cb = nullptr;
}

void Loop::arm_minute() {
    if (minute_.empty()) {
        if (minute_fd_ >= 0) { unwatch(minute_w_); close(minute_fd_); minute_fd_ = -1; }
        return;
    }
    if (minute_fd_ < 0) {
        minute_fd_ = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
        minute_w_ = watch(minute_fd_, EPOLLIN, [this](uint32_t) {
            uint64_t n;
            ssize_t r = read(minute_fd_, &n, sizeof n);   // ECANCELED: the clock jumped
            (void)r;
            arm_minute();
            auto list = minute_;
            for (auto &m : list) m.second();
        });
    }
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    itimerspec its{};
    its.it_value.tv_sec = (now.tv_sec / 60 + 1) * 60;
    timerfd_settime(minute_fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &its, nullptr);
}

int Loop::on_minute(Fn cb) {
    int id = minute_next_++;
    minute_.push_back({id, std::move(cb)});
    if (minute_.size() == 1) arm_minute();
    return id;
}

void Loop::off_minute(int id) {
    for (size_t i = 0; i < minute_.size(); i++) if (minute_[i].first == id) { minute_.erase(minute_.begin() + long(i)); break; }
    if (minute_.empty()) arm_minute();
}

int Loop::run() {
    epoll_event ev[16];
    std::vector<Fn> batch;
    while (!quit_) {
        // One snapshot per turn. Requeued work must yield to input and frame events.
        if (!deferred_.empty()) {
            batch.swap(deferred_);
            for (auto &f : batch) f();
            batch.clear();
            if (batch.capacity() > 256) std::vector<Fn>().swap(batch);
        }
        if (quit_) break;
        for (auto &f : idle_) f();
        if (quit_) break;
        int n = epoll_wait(ep_, ev, 16, deferred_.empty() ? -1 : 0);
        if (n < 0) { if (errno == EINTR) continue; LOGE("epoll_wait failed"); return 1; }
        for (int i = 0; i < n; i++) {
            size_t id = size_t(ev[i].data.u64);
            if (id >= w_.size() || !w_[id].live || !w_[id].cb) continue;
            // A callback may register another fd, reallocating w_. Keep its storage
            // stable and its slot occupied until the current event batch finishes.
            std::function<void(uint32_t)> invoke = [](uint32_t) {};
            invoke.swap(w_[id].cb);
            invoke(ev[i].events);
            invoke.swap(w_[id].cb);
            if (quit_) break;
        }
    }
    return code_;
}

} // namespace ds
