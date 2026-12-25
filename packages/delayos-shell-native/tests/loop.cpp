// Standalone regression test. Compile with src/core/loop.cpp and -Isrc.
#include "core/loop.h"
#include <cassert>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>

int main() {
    auto &loop = ds::Loop::get();
    assert(loop.init());
    alarm(5);
    int work = 0, at_input = -1, fired = 0;
    ds::Fn next = [&] { if (++work < 512) loop.defer(next); else loop.quit(); };
    loop.defer(next);
    int fd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    assert(fd >= 0);
    int watch = loop.watch(fd, EPOLLIN, [&, value = 42](uint32_t) {
        loop.unwatch(watch);
        at_input = work;
        for (int j = 0; j < 256; ++j) {
            int id = loop.after(10000, [] { std::abort(); });
            assert(id > 0);
            loop.cancel(id);
        }
        // Still valid even if adding timers above had to reallocate the watch vector.
        assert(value == 42);
        close(fd);
    });
    assert(watch >= 0);
    assert(loop.watch(fd, EPOLLIN, [](uint32_t) {}) < 0);
    int token = loop.after(0, [&] { ++fired; });
    assert(token > 0);
    loop.cancel(0);
    assert(loop.run() == 0);
    std::printf("ready input after %d/%d tasks; fired %d timer\n", at_input, work, fired);
    assert(at_input == 1 && work == 512 && fired == 1);
}
