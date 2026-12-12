// 하는 일: 한글 도우미. 영문 글쇠 → 두벌식 조합(dkssud → 안녕, CB-17), 초성 뽑기(계산기 → ㄱㅅㄱ, 초성 검색),
//          모든 앱 목록의 묶음 글자(#, A–Z, ㄱ–ㅎ; 된소리는 예사소리로, AA-04).
// 부르는 곳: search/engine.cpp, search/commandbar.cpp, start/start.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace ds::hangul {
// Latin keys typed with the 2-set layout -> composed Hangul ("dkssud" -> "안녕"); other characters stay
std::string from_keys(std::string_view latin);
// syllables -> their initial consonant jamo, everything else kept ("계산기 Calc" -> "ㄱㅅㄱ Calc")
std::string initials(std::string_view s);
// true when s is made only of Hangul compatibility consonants (ㄱ..ㅎ) and spaces
bool only_consonants(std::string_view s);
// All-apps group of a name: 0 "#", 1..26 A–Z, 27..40 ㄱ ㄴ ㄷ ㄹ ㅁ ㅂ ㅅ ㅇ ㅈ ㅊ ㅋ ㅌ ㅍ ㅎ
int group_of(std::string_view name);
constexpr int kGroups = 41;
const char *group_label(int g);      // "#", "A", …, "ㅎ"
}
