// 하는 일: 전원 메뉴 (PM-01..08): 잠금, 로그아웃, ─, 절전 모드, 다시 시작, 시스템 종료. 할 수 없는 줄은 빠져요.
//          시작(S2), 제어 센터(전원 단추), Win+X(S2) 가 써요. 주인 팝업은 열린 채로 있고 키를 넘겨줘요:
//              bool MyPopup::key(e) { if (s3::power_menu_key(e)) return; ... }
//          행동을 고르면 메뉴와 주인 팝업이 닫혀요 (PM-06).
// 부르는 곳: power/controlcenter.cpp, start(S2), winx(S2).
#pragma once
#include <cstdint>
#include "ui/popup.h"

namespace ds::s3 {
// anchor: LayerSpec::Anchor bits; mx/my: distance of the menu's anchored corner from those screen edges.
// Example (PM-04 openAt(rightX, edgeY, above) with a bottom bar): anchor Bottom|Right, mx = screenW - rightX,
// my = distance of edgeY above the usable area's bottom.
void power_menu(uint32_t anchor, int mx, int my, Popup *owner);
bool power_menu_open();
bool power_menu_key(const KeyEvent &e);   // true when the menu used the key
void power_menu_close();
float power_menu_height();               // PM-02 height for the current capabilities
}
