// 하는 일: 바탕 화면 파일 작업 (예전 Folder View 의 KIO 부분 대신).
//          - 클립보드: 잘라내기/복사(text/uri-list + KDE/GNOME 잘라내기 표시)와 붙여넣기. ext-data-control 로
//            지금 클립보드에 파일이 있는지 늘 알아서 메뉴의 "붙여넣기"를 켜고 꺼요 (Dolphin 에서 복사한 것도).
//          - 실행 취소: 바탕 화면에서 한 이름 바꾸기, 휴지통으로 보내기, 붙여넣기, 끌어다 놓기를 거꾸로 되돌려요.
//          - 끌어다 놓기(DT-09): wl_data_device 로 다른 앱(파일 관리자, 브라우저)에서 끌어 온 파일을 받아요.
//            Ctrl/Shift 없이 놓으면 Folder View 처럼 "여기에 복사/이동/링크" 메뉴를 띄워요.
//          바탕 화면 아이콘을 끌어 다른 앱(파일 관리자, 앱, 독)으로 내보내기도 해요.
//          파일 복사·이동은 kioclient 가 해요 (이름 충돌 창, 진행 표시는 KIO 그대로).
// 부르는 곳: desktop/icons.cpp (아이콘 메뉴, 바탕 화면 메뉴, 키), desktop/wallpaper.cpp (배경에 놓기).
#pragma once
#include <pixman.h>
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

// ---- a drop place that takes the file list itself (the dock: open with the app under the pointer)
// dropped(x, y, uris): the drop (file:// and other URLs); its result is not needed after the drop.
// motion(x, y): may it be dropped here (hover); called again as the drag moves, and with (-1, -1) once it
// leaves or ends (clear the hover). No motion = anywhere on s. Same removal: drop_target_remove(s).
void drop_uris(Surface *s, std::function<bool(float, float, const std::vector<std::string> &)> dropped,
               std::function<bool(float, float)> motion = {});

// ---- dragging files out (to Dolphin, apps, the dock): a real drag of text/uri-list with copy/move/link.
// Called while the left button of the press `serial` is held on `origin`. img = drag image (any size, drawn
// lsize x lsize logical at buffer scale bs, grabbed at hx/hy logical). self(s, x, y): dropped back on a desktop surface of this shell showing
// the same folder (only a new place). ended(): the drag is over, however it ended.
bool start_drag(Surface *origin, uint32_t serial, const std::vector<std::string> &paths, pixman_image_t *img, int lsize, int bs,
                int hx, int hy, std::function<void(Surface *, float, float)> self, std::function<void()> ended);
void drag_forget();                                 // the caller goes away: no self/ended calls any more

// helpers
std::string uri_of(const std::string &path);        // file:// URL with %-escapes
std::string path_of(const std::string &uri);        // "" when not a local file URL
std::string base_name(const std::string &path_or_uri);
}
