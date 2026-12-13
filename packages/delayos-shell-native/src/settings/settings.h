// 하는 일: 설정이 바뀌면 셸에 바로 반영해요 (다시 시작 없이): 언어(ko/en/…), 밝은/어두운 테마·강조색·글꼴,
//          애니메이션 속도, 성능 모드(PerfModeSync), 하드웨어 등급(delay-hwtier), 바탕 화면 배경.
//          메모리가 적은 PC 판단(TH-11/12)과 라이브 USB 판단도 여기서 해요.
// 부르는 곳: core/main.cpp 의 시작 훅(init phase 0), desktop(배경), game, popups(메모리 판단).
#pragma once
#include <string>
#include "core/signal.h"

namespace ds::settings {
long mem_total_kb();          // /proc/meminfo MemTotal, read once
bool low_memory();            // TH-11: MemTotal < 3,100,000 kB, potato tier, or perf mode saver/minimal
bool big_memory();            // TH-12: MemTotal >= 7,600,000 kB and tier not low/potato
bool live_session();          // booted from the DelayOS live medium (/run/archiso)
std::string config_dir();     // $XDG_CONFIG_HOME or ~/.config
std::string read_mode(const std::string &qml_file);   // `mode: "x"` of PerfMode.qml-style files ("" if none)
// the wallpaper choice or the desktop-icon settings changed (delayosrc, appletsrc)
extern Signal<> desktop_changed;
void start();                 // install the watchers; called once at startup
}
