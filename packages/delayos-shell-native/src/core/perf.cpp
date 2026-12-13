// 하는 일: log.h 의 성능 측정 변수와 함수.
#include "core/log.h"
#include "core/loop.h"
namespace ds {
bool g_debug = false, g_perf = false;
uint64_t g_input_us = 0;
bool g_input_urgent = false;
void perf_mark_input() { if (g_perf) g_input_us = Loop::now_us(); }
void perf_report(const char *what) {
    if (!g_perf || !g_input_us) return;
    std::fprintf(stderr, "perf %s %llu us\n", what, (unsigned long long)(Loop::now_us() - g_input_us));
    g_input_us = 0;
}
}
