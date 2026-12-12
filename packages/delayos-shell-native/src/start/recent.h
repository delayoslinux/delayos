// 하는 일: 최근 문서 (시작 메뉴 "추천"). ~/.local/share/recently-used.xbel (KDE/Qt 의 KRecentDocument, GTK 가 같이 씀)에서
//          아직 있는 파일만 최근 순으로 골라요. 시작 메뉴가 닫힐 때만 다시 읽어요 (ST-08).
// 부르는 곳: start/start.cpp.
#pragma once
#include <string>
#include <vector>

namespace ds::recent {
struct Doc {
    std::string path, name, where, icon;   // name: file name; where: folder ("~/문서"); icon: mime icon name
};
std::vector<Doc> load(size_t max);
}
