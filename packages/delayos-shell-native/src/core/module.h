// 하는 일: 모듈 시작 고리. 각 모듈이 정적 초기화로 함수를 등록하면 main 이 정해진 단계에서 불러요
//          (main.cpp 를 모듈마다 고치지 않으려고).
// 부르는 곳: core/main.cpp (init::run), 모듈들 (static ds::init::Reg r{phase, fn};).
//   phase 0: after D-Bus is up, before the bars (settings watcher, perf mode, language)
//   phase 1: one loop turn after READY=1 (desktop wallpaper/icons, game status …): never delays the bar
#pragma once
namespace ds::init {
struct Reg { Reg(int phase, void (*fn)()); };
void run(int phase);
}
