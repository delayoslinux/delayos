// 하는 일: 파일이 바뀌면 알려 줘요 (inotify 하나를 셸 전체가 같이 써요). 주기적으로 들여다보지 않아요:
//          파일이 바뀔 때만 깨어나요. 같은 순간의 여러 번 쓰기(kwriteconfig 여러 번)는 한 번으로 묶어요.
// 부르는 곳: settings (kdeglobals, plasma-localerc, delayosrc, PerfMode.qml, HwTier.qml), game (delay-gaming),
//            desktop (바탕 화면 폴더, 배경 설정).
#pragma once
#include <functional>
#include <string>

namespace ds::fswatch {
// fn runs once, `delay_ms` after the last change of `name` inside `dir` (created, written, renamed in,
// deleted). name "" = any entry of dir. Watching a directory that does not exist yet is allowed: it
// starts when the parent announces it (one level). Returns an id for remove().
int add(const std::string &dir, const std::string &name, std::function<void()> fn, int delay_ms = 40);
void remove(int id);
}
