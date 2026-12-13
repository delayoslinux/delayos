// 하는 일: S2 가 쓴 옆 창들(홈·세부 정보·빠른 보기·속성)이 부르는 작은 연결부예요. 화면 상태는 main.cpp 의 FilesApp 가 가져요.
// 부르는 곳: src/files/uiparts.h, panes.cpp, model.cpp.
#pragma once
#include "core/drives.h"
#include "core/thumbs.h"
#include "core/util.h"
#include <functional>
#include <string>
#include <vector>

namespace dsf {
struct QuickItem { std::string name, path, glyph, sub; };
struct RecentItem { std::string name, path, mtimeText, icon; bool isImage = false; };
struct Backend {
    core::thumbs::Thumbs *thumbs = nullptr;
    struct { bool showHidden = false; } conf;
    std::vector<core::drives::Drive> drives;
    core::drives::Home home_drive;
    std::function<void(const std::string &)> copy_text, trash_one;
    std::function<void(const std::vector<std::string> &, bool)> set_clipboard;
    static std::string display_name(const std::string &p) { return core::display_name(p); }
    std::vector<QuickItem> quick_access() const;
    std::vector<RecentItem> recent() const;
    std::string greeting() const;
    std::string date_line() const;
};
} // namespace dsf
