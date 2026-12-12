// 하는 일: 바 아이콘 위에 뜨는 한 줄 툴팁. 하나만 있고, 마우스가 머물면 StatusRow 가 띄우고 떠나면 닫아요.
// 부르는 곳: bar/bar.cpp (StatusRow → StatusItem::tooltip()).
#pragma once
#include <string>
#include "wl/wl.h"

namespace ds::tooltip {
// one line of text above the bar. `right`: distance of the tip's centre from the output's right edge (logical);
// `bottom`: distance of the tip's lower edge from the output's bottom edge
void show(Output *o, const std::string &text, float right, float bottom);
void hide();
}
