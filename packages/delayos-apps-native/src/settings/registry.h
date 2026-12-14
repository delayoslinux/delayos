// 하는 일: 설정 앱 목차: 왼쪽 범주, 페이지(부모, 아이콘), 줄임 이름(alias), 검색 줄. registry.js 와 같은 표예요.
// 부르는 곳: app.cpp (이동, 경로 표시, 검색).
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace ds::settings::reg {
struct NavDef { const char *id, *label; };
struct PageDef { const char *id, *file, *title, *parent, *icon; bool tint; };
struct AliasDef { const char *name, *target; };
struct RowDef { const char *title; bool translate; const char *page, *key, *keywords; };

const std::vector<NavDef> &nav();
const PageDef *page(std::string_view id);
std::string title(std::string_view id);                 // translated
std::vector<std::string> chain(std::string_view id);   // page ids from the top-level page down to id
std::string top_of(std::string_view id);                // the category of a page (its parent, or itself)
std::string crumb(std::string_view id);                 // "Parent › Title"
// "wifi", "time#kbd", "delay-settings:/network/", "kcm_kscreen" -> page + row key. Unknown -> "system".
struct Target { std::string page, key; };
Target resolve(std::string_view arg);
// search: trimmed, lower-cased substring of the title or the keywords, table order, at most 12
struct Hit { std::string title, page, key; };
std::vector<Hit> search(std::string_view query);
} // namespace ds::settings::reg
