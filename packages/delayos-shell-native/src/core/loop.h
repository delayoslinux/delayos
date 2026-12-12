// 하는 일: 셸의 이벤트 루프예요. epoll 하나로 Wayland, D-Bus, 시그널, 파일 감시를 기다리고,
//          할 일이 없으면 잠들어 있어요 (유휴 깨어남 0/초가 목표).
// 부르는 곳: 모든 모듈 (core/main.cpp 가 만들고 run() 해요).
//
// Rules for every module (shell-native-split.md, "perf rules"):
//  - no periodic timers. A timer is one-shot and exists only while something is going on
//    (key repeat while a key is held, an animation, a notification's expiry). The only standing
//    timer is the clock's minute tick (Loop::on_minute, one wakeup a minute, shared by everyone).
//  - callbacks run on the one thread; never block in them (no sync D-Bus calls, no file scans
//    bigger than a few KiB: read those lazily or on first use).
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace ds {

using Fn = std::function<void()>;

class Loop {
public:
    static Loop &get();
    bool init();
    // fd watch: events are EPOLLIN/EPOLLOUT bits; cb gets the ready events. Returns an id.
    int watch(int fd, uint32_t events, std::function<void(uint32_t)> cb);
    void modify(int id, uint32_t events);
    void unwatch(int id);
    // one-shot timer, ms from now (CLOCK_MONOTONIC). Returns an id usable with cancel().
    int after(int ms, Fn cb);
    void cancel(int timer_id);
    // called once each wall-clock minute, aligned to :00, and again when the clock jumps
    // (suspend/resume, NTP, time zone). Shared timerfd; armed only while someone listens.
    int on_minute(Fn cb);
    void off_minute(int id);
    // run before the loop goes to sleep (flush Wayland, commit pending frames).
    void before_sleep(Fn cb) { idle_.push_back(std::move(cb)); }
    // run fn on the next loop turn (coalesces work from several events in one turn)
    void defer(Fn cb) { deferred_.push_back(std::move(cb)); }
    int run();
    void quit(int code = 0) { quit_ = true; code_ = code; }
    static uint64_t now_us();

private:
    struct W { int fd; std::function<void(uint32_t)> cb; bool live; };
    struct T { int fd; int wid; Fn cb; bool live; };
    int ep_ = -1;
    std::vector<W> w_;
    std::vector<T> t_;
    int minute_fd_ = -1, minute_w_ = -1;
    std::vector<std::pair<int, Fn>> minute_;
    int minute_next_ = 1;
    std::vector<Fn> idle_, deferred_;
    bool quit_ = false;
    int code_ = 0;
    void arm_minute();
};

} // namespace ds
