// 하는 일: 번역 문자열(gettext)과 언어 방향(RTL)을 다뤄요. 화면에 보이는 모든 글자는 _("English") 로 써요.
//          번역은 po/<언어>/<모듈>.po 에 넣어요 (모듈마다 파일이 따로라 세션끼리 안 부딪혀요).
// 부르는 곳: 모든 모듈.
#pragma once
#include <libintl.h>

namespace ds::i18n {
void init();                 // setlocale + bindtextdomain("delay-shell-native")
void reload();               // language changed in Settings: re-read LANGUAGE/LANG from the environment
bool rtl();                  // the UI language is written right to left (ar, he, fa, ur, ...)
const char *lang();          // "ko", "en", ...
}
#define _(s) dgettext("delay-shell-native", s)
#define N_(s) s
