// 하는 일: libdelayui 파일 선택 창 연결. xdg-desktop-portal(FileChooser)에 열기/저장 창을 부탁하고,
//          고른 파일 주소(file://…)를 비동기로 돌려줘요. 창 모양은 데스크톱의 파일 선택 창이에요.
// 부르는 곳: libdelayui 를 쓰는 앱 (메모장 열기/저장, 설정 배경 고르기 …).
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace ds::ui::portal {
struct Filter { std::string name; std::vector<std::string> patterns; };   // {"이미지", {"*.png", "*.jpg"}}
struct ChooserOptions {
    std::string title;
    bool save = false, multiple = false, directory = false;
    std::string current_name;      // save: the suggested file name
    std::string current_folder;    // a folder path to start in
    std::vector<Filter> filters;
};
// done(uris): file:// URIs; empty when cancelled or the portal is missing
void choose_file(const ChooserOptions &o, std::function<void(std::vector<std::string>)> done);
std::string uri_to_path(const std::string &uri);   // file:///a%20b -> /a b ("" when not a local file)
}
