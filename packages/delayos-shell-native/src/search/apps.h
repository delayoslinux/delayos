// 하는 일: 설치된 앱 목록(.desktop 파일). 처음 필요할 때 한 번 읽고, 앱이 설치/삭제되면(inotify) 다시 읽어요.
//          검색용으로 이름을 미리 소문자/초성으로 바꿔 둬요. 실행 횟수(자주 쓰는 앱)도 여기서 기억해요.
// 부르는 곳: search/engine.cpp, search/commandbar.cpp, start/start.cpp, start/allapps.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "core/signal.h"

namespace ds::apps {
struct App {
    std::string id;          // desktop id without ".desktop" (org.delayos.Files)
    std::string path;        // the .desktop file
    std::string name;        // localized Name
    std::string name_c;      // untranslated Name (search also matches it)
    std::string generic;     // localized GenericName
    std::string comment;     // localized Comment
    std::string icon;
    std::string exec0;       // basename of the first Exec word
    // search keys (folded)
    std::string k_name, k_name_c, k_generic, k_keywords, k_initials, k_exec;
    int group = 0;           // All-apps letter group (hangul::group_of)
    bool own = false;        // a DelayOS app (exec /usr/bin/delay-…, org.delayos.*)
    bool hidden_by_welcome = false;
};
// all visible applications (NoDisplay/Hidden/OnlyShowIn filtered), sorted by group then Korean collation
const std::vector<App> &all();
const App *find(std::string_view id);
// first installed id of a key's candidates (Metrics.apps, AL-03: files, store, …); nullptr when none
const App *resolve_key(std::string_view key, bool respect_hidden = false);
// a stock app (KCalc, Dolphin …) whose DelayOS stand-in is installed: search lists only the DelayOS one (G30)
bool shadowed(std::string_view id);
// a desktop id has a user copy carrying X-DelayOS-HiddenBy=delay-welcome (ST-14)
bool hidden_by_welcome(std::string_view id);
// start the app (kioclient exec, like AppLaunch) and count the launch
bool launch(const App &a);
// launch counts (popular apps for the empty command bar), most used first
std::vector<const App *> popular(size_t max);
// increases each time the set or the names change (All-apps rebuild check, AA-06)
uint32_t generation();
extern Signal<> changed;
// Korean collation (TR-10): Hangul, then Latin case-insensitive, by code point otherwise
bool less_ko(std::string_view a, std::string_view b);
// drop everything (low tiers after the popups unloaded); the next all() reads again
void unload();
}
