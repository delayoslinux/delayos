// 하는 일: 로그와 지연 시간 측정 매크로예요. DELAY_SHELL_DEBUG=1 일 때만 자세히 찍고,
//          DELAY_SHELL_PERF=1 이면 입력→커밋 시간(µs)을 찍어요 (성능 표 측정용).
// 부르는 곳: 모든 모듈.
#pragma once
#include <cstdio>
#include <cstdint>

namespace ds {
extern bool g_debug, g_perf;
// time of the input event that started the work now being drawn (0 = none)
extern uint64_t g_input_us;
// true while a key or button handler runs: damage it causes is committed without waiting for the frame callback
extern bool g_input_urgent;
void perf_mark_input();               // call at the top of an input/D-Bus handler
void perf_report(const char *what);   // call right after wl_surface.commit
}

#define LOGE(...) do { std::fprintf(stderr, "delay-shell-native: " __VA_ARGS__); std::fputc('\n', stderr); } while (0)
#define LOGD(...) do { if (ds::g_debug) { std::fprintf(stderr, "[d] " __VA_ARGS__); std::fputc('\n', stderr); } } while (0)
