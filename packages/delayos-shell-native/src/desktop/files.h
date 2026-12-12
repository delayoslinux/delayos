// 하는 일: 바탕 화면 파일 작업 (예전 Folder View 의 KIO 부분 대신).
//          - 클립보드: 잘라내기/복사(text/uri-list + KDE/GNOME 잘라내기 표시)와 붙여넣기. ext-data-control 로
//            지금 클립보드에 파일이 있는지 늘 알아서 메뉴의 "붙여넣기"를 켜고 꺼요 (Dolphin 에서 복사한 것도).
//          - 실행 취소: 바탕 화면에서 한 이름 바꾸기, 휴지통으로 보내기, 붙여넣기, 끌어다 놓기를 거꾸로 되돌려요.
//          - 끌어다 놓기(DT-09): wl_data_device 로 다른 앱(파일 관리자, 브라우저)에서 끌어 온 파일을 받아요.
//            Ctrl/Shift 없이 놓으면 Folder View 처럼 "여기에 복사/이동/링크" 메뉴를 띄워요.
//          파일 복사·이동은 kioclient 가 해요 (이름 충돌 창, 진행 표시는 KIO 그대로).
// 부르는 곳: desktop/icons.cpp (아이콘 메뉴, 바탕 화면 메뉴, 키), desktop/wallpaper.cpp (배경에 놓기).
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "ui/surface.h"

namespace ds::desktop::files {
void init();                                        // binds data-control and wl_data_device_manager (once)

// ---- clipboard
bool can_paste();                                   // the clipboard holds file URLs
void copy(const std::vector<std::string> &paths, bool cut);
// paste into dir; placed(names) gets the base names that will appear (for icon placement)
void paste(const std::string &dir, std::function<void(const std::vector<std::string> &)> placed = {});

// ---- undo (only what the desktop itself did)
bool can_undo();
void undo();
void did_rename(const std::string &from, const std::string &to);
void did_trash(const std::string &path);            // path was moved to the trash just now

// ---- drag and drop onto a surface (DT-09)
// dropped(x, y, names): files will appear in dir under these base names; called after the user chose the action
void drop_target(Surface *s, std::string dir, std::function<void(float, float, const std::vector<std::string> &)> dropped);
void drop_target_remove(Surface *s);

// helpers
std::string uri_of(const std::string &path);        // file:// URL with %-escapes
std::string path_of(const std::string &uri);        // "" when not a local file URL
std::string base_name(const std::string &path_or_uri);
}
