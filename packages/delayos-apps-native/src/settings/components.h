// 하는 일: 여러 설정 페이지가 같이 쓰는 그림 부품의 자리예요 (S6 의 Appearance / PreviewThumb 가 여기 들어와요).
// 부르는 곳: pages/system.cpp (시스템 머리 그림), S6 의 개인 설정·배경·색 페이지.
// The functions are weak here: until components/*.cpp defines them, the pages draw a plain stand-in.
#pragma once
#include "page.h"

namespace ds::settings {
// a desktop preview (wallpaper, mini window, dock or taskbar) for the current appearance; it loads the state itself
// (appearance.state / wallpapers) and follows changes. w x h in logical px.
ui::Widget *make_preview_thumb(Ctx *ctx, float w, float h) __attribute__((weak));
} // namespace ds::settings
