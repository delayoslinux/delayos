// 하는 일: 독/작업 표시줄의 앱 오른쪽 클릭 메뉴 (CM-20..30): 머리(앱 아이콘 + 이름), 고정/고정 해제, 제거,
//          항상 위에 표시, 창 닫기, 작업 끝내기. 메뉴가 열린 동안 창 목록이 바뀌면 스스로 닫혀요 (오래된 줄에 행동 안 함).
// 부르는 곳: bar/bar.cpp (S1) 의 앱 칸 오른쪽 클릭.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace ds {
namespace tasks { struct Window; }
namespace s3 {
struct AppMenuReq {
    std::string app_id;             // desktop id without ".desktop" ("org.delayos.Files")
    std::string name, icon;         // shown in the header
    bool pinned = false;
    bool has_launcher = false;      // a .desktop file exists (CM-24)
    std::vector<tasks::Window *> wins;
    std::function<void()> toggle_pin;   // the bar writes [Dock] launchers
    float x = 0;                    // logical x of the entry on its bar
    float bar_w = 1920;             // the bar's logical width (keeps the menu on screen)
    float bar_h = 43;
};
void app_menu(const AppMenuReq &r);
}
}
