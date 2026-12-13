// 하는 일: 하드웨어별 드라이버 추천 (drivers.cpp). 부르는 곳: 설정 sb/updates.cpp, 드라이버 앱.
#pragma once
#include "syskit.h"

namespace sk::drivers {
// syskit/drivers.py detect(): [{slot, name, driver, kind, icon, packages, note, recommended, action, missing, ok}]
Json detect();
}
