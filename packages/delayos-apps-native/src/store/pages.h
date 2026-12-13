// 하는 일: 스토어의 화면(홈, 앱, 검색, 라이브러리, 앱 정보, Windows 앱, 게임, Mac 앱, 리눅스 앱)을 만들어요.
// 부르는 곳: store/app.cpp
#pragma once
#include "widgets.h"

namespace ds::store::ui {
Page *make_home();
Page *make_browse();
Page *make_search();
Page *make_installed();
Page *make_app();
Page *make_windows();
Page *make_games();
Page *make_mac();
Page *make_linux();

const char *cat_icon(const std::string &id);
const char *cat_tone(const std::string &id);
} // namespace ds::store::ui
