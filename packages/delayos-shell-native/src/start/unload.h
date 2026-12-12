// 하는 일: 잠깐 쓰는 팝업(Win+X, 클립보드/이모지, 전체 화면 모든 앱)을 닫힌 뒤 20 초에 내려놓기 (LZ-02, WX-08, CE-29, AA-31).
//          타이머는 닫힌 뒤 한 번만 걸리고, 다시 열리면 취소돼요 (유휴 깨어남은 닫힌 뒤 딱 1 번).
//          내려놓을 때: 표면 버퍼를 놓고, 팝업이 준 drop() 으로 큰 캐시(이모지 표, 아이콘 목록)를 비우고, 힙을 돌려줘요.
// 부르는 곳: start/winx.cpp, start/clipemoji.cpp, start/allapps.cpp.
#pragma once
#include <functional>
#include <string_view>

namespace ds::unload {
void later(std::string_view popup, std::function<void()> drop = {});
void cancel(std::string_view popup);
}
