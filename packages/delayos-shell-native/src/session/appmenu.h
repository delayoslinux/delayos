// 하는 일: 독/작업 표시줄의 앱 오른쪽 클릭 메뉴 (CM-20..30): 머리(앱 아이콘 + 이름), 고정/고정 해제, 제거,
//          항상 위에 표시, 창 닫기, 작업 끝내기. 메뉴가 열린 동안 창 목록이 바뀌면 스스로 닫혀요 (오래된 줄에 행동 안 함).
// 부르는 곳: bar/bar.cpp (S1) 이 bar::app_menu 로 불러요 (appmenu.cpp 가 시작할 때 걸어 둬요).
#pragma once
#include "bar/bar.h"

namespace ds::s3 {
void app_menu(const bar::AppMenuReq &r);
}
