// 하는 일: 입력기(fcitx5: 한글, 일본어, 중국어 … 모든 엔진) 연결. text-input-v3 로 조합 중인 글자(preedit)를
//          입력 칸에 그대로 보여 주고, 확정 글자(commit)를 넣어요. 입력 칸이 있는 팝업이 키보드를 받을 때만 켜요.
// 부르는 곳: 입력 칸이 있는 팝업 (start, commandbar, clipemoji, allapps) 의 생성자/소멸자.
#pragma once
#include <functional>
#include "search/field.h"
#include "ui/surface.h"

namespace ds::ime {
// while `s` has keyboard focus, the IME writes into the field `field()` returns (nullptr = IME off for now)
void attach(Surface *s, std::function<TextField *()> field, std::function<void()> on_input = {});
void detach(Surface *s);
// the field changed (text, caret, focus): tell the IME (surrounding text, caret rectangle)
void update(Surface *s);
// own composition (CB-16): switch the IME off/on for that surface without losing the attachment
void suspend(Surface *s, bool off);
}
