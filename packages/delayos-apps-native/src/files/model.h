// 하는 일: S2 가 쓴 옆 창들(세부 정보·빠른 보기·속성)이 부르는 작은 연결부예요. 화면 상태는 main.cpp 의 FilesApp 가 가져요.
// 부르는 곳: src/files/uiparts.h, panes.cpp.
#pragma once
#include "core/thumbs.h"
#include "core/util.h"
#include <functional>
#include <string>
#include <vector>

namespace dsf {
struct Backend {
    core::thumbs::Thumbs *thumbs = nullptr;
    struct { bool showHidden = false; } conf;
    std::function<void(const std::string &)> copy_text, trash_one;
    std::function<void(const std::vector<std::string> &, bool)> set_clipboard;
    static std::string display_name(const std::string &p) { return core::display_name(p); }
};
} // namespace dsf
