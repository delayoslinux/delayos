// 하는 일: '앱 지원' 선택(Windows·Android·Linux·Mac)을 읽고 쓰는 공용 코드예요 (syskit/pkgs.py support / set_support /
//          support_add / online 을 옮긴 것). 고른 것은 delayosrc [AppChoice] 에 쓰고, 고르지 않은 지원의 시작 메뉴 항목은 숨겨요.
// 부르는 곳: src/welcome (앱 지원 창), src/settings/sb/appstatus.cpp (pkgs.support_add).
#pragma once
#include <string>
#include "syskit.h"

namespace sk::support {
extern const char *const KEYS[4];                                 // Windows, Android, Linux, Mac
std::vector<std::string> pkgs_of(const std::string &kind);        // SUPPORT_PKGS (the first one decides "present")
Json status();                                                    // {Windows: {chosen, asked, installed: [...], present}, ...}
Json set(const Json &choice);                                     // {Windows: bool, ...} -> [AppChoice] + Start menu entries
Json add(const std::string &kind);                                // support_add
bool online();                                                    // a TCP connection to dl.flathub.org:443 within 2 s
} // namespace sk::support
