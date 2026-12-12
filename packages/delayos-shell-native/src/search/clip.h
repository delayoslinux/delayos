// 하는 일: 클립보드 기록 (네이티브 셸에는 Klipper 가 없어서 직접 해요). wlr-data-control 로 복사된 글자를 받아 두고,
//          고른 항목이나 계산 답을 클립보드에 넣어요. 비밀번호 관리자가 표시한 항목은 기록하지 않아요.
//          복사가 일어날 때만 깨어나요 (유휴 0).
// 부르는 곳: search/kit.cpp (copy_text), start/clipemoji.cpp (클립보드 탭), core 시작 때 clip::init (search/register.cpp).
#pragma once
#include <string>
#include <string_view>
#include <vector>
#include "core/signal.h"

namespace ds::clip {
struct Item { std::string text; bool starred = false; };
bool init();                               // binds data-control; false when the compositor has none
bool available();
bool set_text(std::string_view s);         // becomes the clipboard (and moves to the top of the history)
const std::vector<Item> &history();        // newest first
void pick(size_t i);                       // make item i the clipboard
void remove(size_t i);
void toggle_star(size_t i);
void clear();                              // keeps starred items, like Klipper's "clear history"
extern Signal<> changed;
}
