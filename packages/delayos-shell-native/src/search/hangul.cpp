// 하는 일: hangul.h 구현 (예전 commandbar/hangul.js 와 같은 규칙).
#include "search/hangul.h"
#include "search/kit.h"
#include <cstring>

namespace ds::hangul {
namespace {
// compatibility jamo (U+3131..) used by the 2-set layout
constexpr uint32_t CHO[19] = {0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141, 0x3142, 0x3143, 0x3145,
                              0x3146, 0x3147, 0x3148, 0x3149, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E};
// JONG index 0 = none
constexpr uint32_t JONG[28] = {0, 0x3131, 0x3132, 0x3133, 0x3134, 0x3135, 0x3136, 0x3137, 0x3139, 0x313A, 0x313B,
                               0x313C, 0x313D, 0x313E, 0x313F, 0x3140, 0x3141, 0x3142, 0x3144, 0x3145, 0x3146,
                               0x3147, 0x3148, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E};
int cho_idx(uint32_t c) { for (int i = 0; i < 19; i++) if (CHO[i] == c) return i; return -1; }
int jong_idx(uint32_t c) { for (int i = 1; i < 28; i++) if (JONG[i] == c) return i; return -1; }
bool is_vowel(uint32_t c) { return c >= 0x314F && c <= 0x3163; }
bool is_cons(uint32_t c) { return c >= 0x3131 && c <= 0x314E; }

uint32_t key_jamo(char k) {
    switch (k) {
    case 'r': return 0x3131; case 'R': return 0x3132; case 's': return 0x3134; case 'e': return 0x3137;
    case 'E': return 0x3138; case 'f': return 0x3139; case 'a': return 0x3141; case 'q': return 0x3142;
    case 'Q': return 0x3143; case 't': return 0x3145; case 'T': return 0x3146; case 'd': return 0x3147;
    case 'w': return 0x3148; case 'W': return 0x3149; case 'c': return 0x314A; case 'z': return 0x314B;
    case 'x': return 0x314C; case 'v': return 0x314D; case 'g': return 0x314E;
    case 'k': return 0x314F; case 'o': return 0x3150; case 'i': return 0x3151; case 'O': return 0x3152;
    case 'j': return 0x3153; case 'p': return 0x3154; case 'u': return 0x3155; case 'P': return 0x3156;
    case 'h': return 0x3157; case 'y': return 0x315B; case 'n': return 0x315C; case 'b': return 0x3160;
    case 'm': return 0x3161; case 'l': return 0x3163;
    }
    return 0;
}
uint32_t vpair(uint32_t a, uint32_t b) {
    if (a == 0x3157 && b == 0x314F) return 0x3158;   // ㅘ
    if (a == 0x3157 && b == 0x3150) return 0x3159;   // ㅙ
    if (a == 0x3157 && b == 0x3163) return 0x315A;   // ㅚ
    if (a == 0x315C && b == 0x3153) return 0x315D;   // ㅝ
    if (a == 0x315C && b == 0x3154) return 0x315E;   // ㅞ
    if (a == 0x315C && b == 0x3163) return 0x315F;   // ㅟ
    if (a == 0x3161 && b == 0x3163) return 0x3162;   // ㅢ
    return 0;
}
struct CP { uint32_t a, b, r; };
constexpr CP CPAIRS[] = {{0x3131, 0x3145, 0x3133}, {0x3134, 0x3148, 0x3135}, {0x3134, 0x314E, 0x3136},
                         {0x3139, 0x3131, 0x313A}, {0x3139, 0x3141, 0x313B}, {0x3139, 0x3142, 0x313C},
                         {0x3139, 0x3145, 0x313D}, {0x3139, 0x314C, 0x313E}, {0x3139, 0x314D, 0x313F},
                         {0x3139, 0x314E, 0x3140}, {0x3142, 0x3145, 0x3144}};
uint32_t cpair(uint32_t a, uint32_t b) { for (auto &p : CPAIRS) if (p.a == a && p.b == b) return p.r; return 0; }
bool csplit(uint32_t c, uint32_t &a, uint32_t &b) { for (auto &p : CPAIRS) if (p.r == c) { a = p.a; b = p.b; return true; } return false; }
}

std::string from_keys(std::string_view s) {
    std::string out;
    uint32_t cho = 0, jung = 0, jong = 0;
    auto flush = [&] {
        if (cho && jung) {
            int ci = cho_idx(cho), vi = int(jung - 0x314F), ji = jong ? jong_idx(jong) : 0;
            kit::utf8_append(out, 0xAC00 + uint32_t((ci * 21 + vi) * 28 + (ji < 0 ? 0 : ji)));
        } else {
            if (cho) kit::utf8_append(out, cho);
            if (jung) kit::utf8_append(out, jung);
        }
        cho = jung = jong = 0;
    };
    for (size_t i = 0; i < s.size();) {
        size_t at = i;
        uint32_t c = kit::utf8_decode(s, i);
        uint32_t j = c < 0x80 ? key_jamo(char(c)) : 0;
        if (!j && c < 0x80 && c >= 'A' && c <= 'Z') j = key_jamo(char(c + 32));   // Shift on a key without a double
        if (!j && is_cons(c)) j = c;
        if (!j && is_vowel(c)) j = c;
        if (!j) { flush(); out.append(s.substr(at, i - at)); continue; }
        if (is_cons(j)) {
            if (cho && jung) {
                if (!jong && jong_idx(j) > 0) { jong = j; continue; }
                if (jong) { uint32_t p = cpair(jong, j); if (p) { jong = p; continue; } }
            }
            if (cho_idx(j) < 0) { flush(); kit::utf8_append(out, j); continue; }   // ㄳ etc. typed alone
            flush();
            cho = j;
        } else {
            if (cho && jung && jong) {
                uint32_t a, b, next;
                if (csplit(jong, a, b)) { jong = a; next = b; } else { next = jong; jong = 0; }
                flush();
                cho = next; jung = j;
            } else if (jung && !jong && vpair(jung, j)) {
                jung = vpair(jung, j);
            } else if (cho && !jung) {
                jung = j;
            } else {
                flush();
                jung = j;
            }
        }
    }
    flush();
    return out;
}

std::string initials(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        size_t at = i;
        uint32_t c = kit::utf8_decode(s, i);
        if (c >= 0xAC00 && c <= 0xD7A3) kit::utf8_append(out, CHO[(c - 0xAC00) / 588]);
        else out.append(s.substr(at, i - at));
    }
    return out;
}

bool only_consonants(std::string_view s) {
    bool any = false;
    for (size_t i = 0; i < s.size();) {
        uint32_t c = kit::utf8_decode(s, i);
        if (c == ' ') continue;
        if (!is_cons(c)) return false;
        any = true;
    }
    return any;
}

int group_of(std::string_view name) {
    if (name.empty()) return 0;
    size_t i = 0;
    uint32_t c = kit::utf8_decode(name, i);
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c >= 'A' && c <= 'Z') return 1 + int(c - 'A');
    int ci = -1;
    if (c >= 0xAC00 && c <= 0xD7A3) ci = int((c - 0xAC00) / 588);
    else if (is_cons(c)) ci = cho_idx(c);
    if (ci < 0) return 0;
    // fold the doubles: ㄲ→ㄱ ㄸ→ㄷ ㅃ→ㅂ ㅆ→ㅅ ㅉ→ㅈ; CHO order: ㄱ ㄲ ㄴ ㄷ ㄸ ㄹ ㅁ ㅂ ㅃ ㅅ ㅆ ㅇ ㅈ ㅉ ㅊ ㅋ ㅌ ㅍ ㅎ
    static constexpr int fold[19] = {0, 0, 1, 2, 2, 3, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13};
    return 27 + fold[ci];
}

const char *group_label(int g) {
    static const char *const L[kGroups] = {"#", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N",
        "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
        "ㄱ", "ㄴ", "ㄷ", "ㄹ", "ㅁ", "ㅂ", "ㅅ", "ㅇ", "ㅈ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ"};
    return g >= 0 && g < kGroups ? L[g] : "#";
}
}
