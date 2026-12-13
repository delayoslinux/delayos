// 하는 일: 스토어 "게임" 화면의 게임 목록(games.json)을 읽고, 게임마다 이 PC에서 어떻게 실행되는지와 버튼이 할 일을 정해요.
//          파이썬 store/storegames.py 를 그대로 옮겼어요 (같은 검증, 같은 결과 모양).
// 부르는 곳: src/store/ 의 게임 화면, 시험 도구 delay-store-sbcli (storegames.view / .search / .stats).
#pragma once
#include "syskit.h"

namespace ds::store::games {
sk::Json view();                                  // {categories, games, checked, counts, steam}
sk::Json search(const std::string &q, int limit = 24);
sk::Json stats();
// paths can be moved for tests (env DELAY_STORE_GAMES / DELAY_STORE_GAMES_D / DELAY_STORE_ART)
} // namespace ds::store::games
