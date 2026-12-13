// 하는 일: 지역 형식을 항목별로 정해요 (기본 지역, 숫자, 시간, 통화, 측정 단위, 용지 크기) — 파이썬 sb/regionfmt.py 를 옮겼어요.
// 부르는 곳: 설정 앱 RegionFormats.qml 이 "sb.regionfmt.<함수>" 로 불러요.
#pragma once
#include <string>

#include "sbkit.h"

namespace ds::settings::sb::regionfmt {

Json state();
Json set_lang(const std::string &loc);
Json set_cat(const std::string &cat, const std::string &loc);

} // namespace ds::settings::sb::regionfmt
