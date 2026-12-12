// 하는 일: 검색 칸의 즉시 답 (KRunner 계산기/단위 변환 대신). "2450*0.18", "=sqrt(2)", "5 ft in cm", "40 usd to krw", "30평".
//          환율은 유럽중앙은행(ECB) 하루 환율을 처음 쓸 때만 받아 하루 동안 써요 (curl 을 기다리지 않고, 받으면 다시 계산).
// 부르는 곳: search/engine.cpp.
#pragma once
#include <string>
#include <string_view>
#include <vector>
#include "core/signal.h"

namespace ds::calc {
struct Answer {
    bool unit = false;        // unit/currency (else calculator)
    std::string value;        // "152.4 cm", "441"
    std::string left;         // "5 ft", "2450*0.18"
    std::string rate_date;    // "2026-12-11" for currency answers
};
// calculator: true when q is an expression with at least one operator/function (or starts with "=")
bool eval(std::string_view q, Answer &out);
// unit / currency conversions; appends up to max answers
void convert(std::string_view q, std::vector<Answer> &out, size_t max);
// exchange rates arrived (re-run the shown query)
extern Signal<> rates_changed;
// number formatting shared with the rows (up to 10 significant digits, no trailing zeros)
std::string fmt(double v);
}
