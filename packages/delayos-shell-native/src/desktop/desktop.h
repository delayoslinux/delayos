// 하는 일: 바탕 화면 (네이티브 셸에서는 plasmashell 이 없어서 여기서 그려요):
//          모니터마다 배경 그림(맨 아래 층), 주 모니터에는 바탕 화면 아이콘(바탕 화면 폴더), 빈 곳 오른쪽 클릭 메뉴,
//          빈 바탕 화면에서 글자를 치면 검색 창(commandbar)으로 넘기기.
// 부르는 곳: 시작 훅(init phase 1). 배경 고르기·그리기는 wallpaper.cpp, 아이콘과 메뉴는 icons.cpp.
#pragma once
#include <string>
#include <pixman.h>
#include "gfx/canvas.h"
#include "wl/wl.h"

namespace ds { class TextField; }
namespace ds::desktop {
void start();
// wallpaper.cpp: the image to show on a screen of this size (DT-01/02), "" when none is installed
std::string wallpaper_file(int device_w, int device_h, bool dark);
// decode `path` (JPEG or PNG) and draw it scaled and cropped (fill mode 2) over the w x h target
bool draw_cover(const std::string &path, pixman_image_t *dst, int w, int h);
// DT-03 preview of a JPEG/PNG file in a px x px square (device pixels), nullptr when it is not one
pixman_image_t *thumbnail(const std::string &path, int px);
// icons.cpp
void icons_start();
void desktop_menu(Output *o, float x, float y);   // CM-50: right-click on the empty desktop
void type_to_search(const char *utf8);             // DT-08: typing on the empty desktop
void deselect();                                   // left click on the empty desktop
// the left button on the empty wallpaper of `o`: a click clears the selection, a drag draws the selection box
// (Ctrl/Shift held: the icons in the box are added to the selection). Coordinates: output-logical
void empty_press(Output *o, float x, float y);
void empty_motion(float x, float y);
void empty_release();
// band.cpp: the selection box itself (a 1x1 buffer stretched to r; no screen-sized buffer)
namespace band {
void show(Output *o, const Rect &r);
void hide();
}
// a desktop surface got the keyboard: right after a window closed that is KWin handing it back instead of to the
// window used before (Alt+F4 then did nothing, global retest M13): that window is activated
void keyboard_back();
void backdrop_drop(Surface *s, bool on);           // DT-09: register / unregister a wallpaper as a drop target
// G18: a rename started from the wallpaper's New menu: the wallpaper has the keyboard, the icon strip the field
bool icons_key(const KeyEvent &e);                // true: an open rename took the key
TextField *icons_edit_field();              // the open rename field, nullptr when none
void backdrop_ime_update();                       // the field changed: tell the IME of each wallpaper
}
