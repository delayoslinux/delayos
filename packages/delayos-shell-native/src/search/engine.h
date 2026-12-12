// 하는 일: 시작 메뉴와 검색 창이 같이 쓰는 검색 (예전 SearchModel.qml + KRunner). 키를 칠 때마다 같은 루프 차례에서
//          바로 답해요 (앱 수백 개를 훑는 데 수십 µs): 앱, 설정 항목, 계산/단위/환율 답, 경로/주소 열기, 웹 검색 줄.
//          답(계산/단위)이 있으면 답만 보여요 (CB-23). DelayOS 앱이 다른 앱보다 먼저예요 (CB-25).
// 부르는 곳: search/rows.cpp (ResultList), search/commandbar.cpp, start/start.cpp.
#pragma once
#include <string>
#include <string_view>
#include <vector>
#include "search/apps.h"

namespace ds::search {
enum class Kind : uint8_t { App, Settings, Calc, Unit, Web, Location, Command, Recent };
struct Row {
    Kind kind = Kind::App;
    std::string title, subtitle;
    std::string icon;            // theme icon (apps, settings, locations)
    const char *glyph = "";      // line glyph on the answer tile (calc, unit, web, command)
    std::string target;          // settings "page#key", url, path, command, copied value
    const apps::App *app = nullptr;
    bool same(const Row &o) const { return kind == o.kind && title == o.title && subtitle == o.subtitle && target == o.target; }
    bool answer() const { return kind == Kind::Calc || kind == Kind::Unit; }
};
// results for q (trimmed inside); max_rows results + the web row when web_row and no answer
void query(std::string_view q, size_t max_rows, bool web_row, std::vector<Row> &out);
// run a row; false when nothing happened
bool activate(const Row &r);
// the URL of the web row (CB-27)
std::string web_url(std::string_view q);
}
